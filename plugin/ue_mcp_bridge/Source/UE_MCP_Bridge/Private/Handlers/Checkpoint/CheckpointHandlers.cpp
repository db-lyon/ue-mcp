#include "CheckpointHandlers.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "HandlerCheckpoint.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetCompilingManager.h"
#include "ComponentRecreateRenderStateContext.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "LevelEditorViewport.h"
#include "MaterialEditingLibrary.h"
#include "Materials/MaterialFunctionInterface.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInterface.h"
#include "RenderingThread.h"
#include "ShaderCompiler.h"
#include "UObject/PackageReload.h"
#include "UObject/UObjectIterator.h"
#include "HAL/FileManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PackageTools.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/Package.h"
#include "UObject/UObjectHash.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	struct FCheckpointRecorder
	{
		bool bArmed = false;
		FString PendingDir;
		FString ProjectDir;
		/** Lowercased full paths already recorded in this generation. */
		TSet<FString> Seen;
		int32 Count = 0;
		FDelegateHandle PreSaveHandle;
		FDelegateHandle DeletedHandle;
	};

	FCheckpointRecorder& CheckpointRecorder()
	{
		static FCheckpointRecorder Recorder;
		return Recorder;
	}

	FString CheckpointFullPath(const FString& Filename)
	{
		FString Full = FPaths::ConvertRelativePathToFull(Filename);
		FPaths::NormalizeFilename(Full);
		return Full;
	}

	void CheckpointOnPreSave(UPackage* Package, FObjectPreSaveContext Context)
	{
		if (!Package || Context.IsCooking()) return;
		// The package's own file, not the save's target: a save writes to a temp file under Saved and moves it into place.
		const FString& Extension = Package->ContainsMap() ? FPackageName::GetMapPackageExtension() : FPackageName::GetAssetPackageExtension();
		FString File;
		if (!FPackageName::TryConvertLongPackageNameToFilename(Package->GetName(), File, Extension)) return;
		MCPCheckpointRecordBeforeWrite(File);
	}

	void CheckpointOnPackageDeleted(UPackage* Package)
	{
		if (Package) MCPCheckpointRecordPackage(Package->GetName());
	}

	void CheckpointBind()
	{
		FCheckpointRecorder& R = CheckpointRecorder();
		if (!R.PreSaveHandle.IsValid())
		{
			R.PreSaveHandle = UPackage::PreSavePackageWithContextEvent.AddStatic(&CheckpointOnPreSave);
		}
		if (!R.DeletedHandle.IsValid())
		{
			R.DeletedHandle = FEditorDelegates::OnPackageDeleted.AddStatic(&CheckpointOnPackageDeleted);
		}
	}

	void CheckpointUnbind()
	{
		FCheckpointRecorder& R = CheckpointRecorder();
		if (R.PreSaveHandle.IsValid())
		{
			UPackage::PreSavePackageWithContextEvent.Remove(R.PreSaveHandle);
			R.PreSaveHandle.Reset();
		}
		if (R.DeletedHandle.IsValid())
		{
			FEditorDelegates::OnPackageDeleted.Remove(R.DeletedHandle);
			R.DeletedHandle.Reset();
		}
	}

	/** Package name for a file under a mounted content root, or empty. */
	FString CheckpointPackageOf(const FString& File)
	{
		FString PackageName;
		return FPackageName::TryConvertFilenameToLongPackageName(File, PackageName) ? PackageName : FString();
	}

	TArray<UObject*> CheckpointAssetsIn(UPackage* Package)
	{
		TArray<UObject*> Out;
		if (UObject* Asset = Package->FindAssetInPackage()) Out.Add(Asset);
		return Out;
	}

	TArray<TSharedPtr<FJsonValue>> CheckpointStrings(const TArray<FString>& In)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		for (const FString& S : In) Out.Add(MakeShared<FJsonValueString>(S));
		return Out;
	}

	bool CheckpointPlaying()
	{
		return GEditor && (GEditor->PlayWorld != nullptr || GEditor->IsPlaySessionInProgress());
	}

	bool CheckpointHoldsMaterial(UPackage* Package)
	{
		bool bFound = false;
		ForEachObjectWithPackage(Package, [&bFound](UObject* Object)
		{
			bFound = Object->IsA<UMaterialInterface>() || Object->IsA<UMaterialFunctionInterface>();
			return !bFound;
		}, /*bIncludeNestedObjects*/ false);
		return bFound;
	}

	bool CheckpointParentIn(const UMaterialInstance* Instance, const TSet<UMaterialInterface*>& Reloaded)
	{
		// A depth cap guards a parent loop a broken asset could hold.
		UMaterialInterface* Parent = Instance->Parent;
		for (int32 Depth = 0; Parent && Depth < 64; ++Depth)
		{
			if (Reloaded.Contains(Parent)) return true;
			const UMaterialInstance* AsInstance = Cast<UMaterialInstance>(Parent);
			Parent = AsInstance ? AsInstance->Parent.Get() : nullptr;
		}
		return false;
	}

	/**
	 * Reload repoints a material instance's Parent property at the reloaded
	 * material by serialization alone, so the instance's render proxy still
	 * points at the old material's. The garbage collection that ends the reload
	 * frees that, and the next draw of the instance reads freed memory: the
	 * D3D12 access violation after reverting a material (ue-mcp-studio#184).
	 * Re-initialising each dependent instance before that collection moves its
	 * proxy to the new parent. Materials that use a reloaded material function
	 * are recompiled against the new function once the reload is done.
	 */
	struct FCheckpointMaterialReloadFixup
	{
		TSet<UMaterialInterface*> Materials;
		TArray<TWeakObjectPtr<UMaterialFunctionInterface>> Functions;
		int32 InstancesUpdated = 0;
		FDelegateHandle Handle;

		FCheckpointMaterialReloadFixup()
		{
			Handle = FCoreUObjectDelegates::OnPackageReloaded.AddRaw(this, &FCheckpointMaterialReloadFixup::OnReloaded);
		}

		~FCheckpointMaterialReloadFixup()
		{
			FCoreUObjectDelegates::OnPackageReloaded.Remove(Handle);
		}

		void OnReloaded(EPackageReloadPhase Phase, FPackageReloadedEvent* Event)
		{
			if (Phase == EPackageReloadPhase::PostPackageFixup && Event)
			{
				for (const TPair<UObject*, UObject*>& Pair : Event->GetRepointedObjects())
				{
					if (UMaterialInterface* Material = Cast<UMaterialInterface>(Pair.Value)) Materials.Add(Material);
					else if (UMaterialFunctionInterface* Function = Cast<UMaterialFunctionInterface>(Pair.Value)) Functions.AddUnique(Function);
				}
			}
			else if (Phase == EPackageReloadPhase::PostBatchPreGC && Materials.Num() > 0)
			{
				TArray<UMaterialInstance*> Dependents;
				for (TObjectIterator<UMaterialInstance> It; It; ++It)
				{
					UMaterialInstance* Instance = *It;
					if (!IsValid(Instance) || Instance->HasAnyFlags(RF_NewerVersionExists | RF_ClassDefaultObject)) continue;
					if (CheckpointParentIn(Instance, Materials)) Dependents.Add(Instance);
				}
				for (UMaterialInstance* Instance : Dependents)
				{
					Instance->PostEditChange();
					++InstancesUpdated;
				}
				FlushRenderingCommands();
			}
		}

		/**
		 * After the reload: recompile what uses a reloaded function, and redraw
		 * what drew a reloaded material. Components kept the render state built
		 * from the old material's proxy, so the viewport went on drawing the
		 * reverted look until the material was edited again (ue-mcp-studio#180).
		 */
		void Finish()
		{
			for (const TWeakObjectPtr<UMaterialFunctionInterface>& Function : Functions)
			{
				if (Function.IsValid()) UMaterialEditingLibrary::UpdateMaterialFunction(Function.Get(), nullptr);
			}
			if (Materials.Num() == 0 && Functions.Num() == 0) return;
			FAssetCompilingManager::Get().FinishAllCompilation();
			if (GShaderCompilingManager) GShaderCompilingManager->FinishAllCompilation();
			{
				FGlobalComponentRecreateRenderStateContext Recreate;
			}
			if (GEditor) GEditor->RedrawAllViewports();
		}
	};
}

void MCPCheckpointRecordBeforeWrite(const FString& Filename)
{
	FCheckpointRecorder& R = CheckpointRecorder();
	if (!R.bArmed || Filename.IsEmpty()) return;
	const FString Full = CheckpointFullPath(Filename);
	if (!FPaths::IsUnderDirectory(Full, R.ProjectDir)) return;
	const FString Key = Full.ToLower();
	if (R.Seen.Contains(Key)) return;

	IFileManager& FileManager = IFileManager::Get();
	const bool bExisted = FileManager.FileExists(*Full);
	FString Copy;
	if (bExisted)
	{
		Copy = FString::Printf(TEXT("%d.bin"), R.Count);
		if (FileManager.Copy(*FPaths::Combine(R.PendingDir, Copy), *Full) != COPY_OK)
		{
			// Recording the file as absent would make a restore delete it, so record nothing.
			UE_LOG(LogTemp, Warning, TEXT("UE-MCP checkpoints: could not copy %s before it was written"), *Full);
			return;
		}
	}
	R.Seen.Add(Key);
	++R.Count;

	namespace M = UEMCPWire::CheckpointManifest;
	TSharedPtr<FJsonObject> Line = MakeShared<FJsonObject>();
	Line->SetNumberField(M::VersionField, M::Version);
	Line->SetStringField(M::PathField, Full);
	Line->SetBoolField(M::ExistedField, bExisted);
	if (bExisted) Line->SetStringField(M::CopyField, Copy);
	FString Text;
	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
	FJsonSerializer::Serialize(Line.ToSharedRef(), Writer);
	Text += TEXT("\n");
	FFileHelper::SaveStringToFile(Text, *FPaths::Combine(R.PendingDir, M::File),
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &FileManager, FILEWRITE_Append);
}

void MCPCheckpointRecordPackage(const FString& PackageName)
{
	if (!CheckpointRecorder().bArmed) return;
	FString Filename;
	if (FPackageName::DoesPackageExist(PackageName, &Filename))
	{
		MCPCheckpointRecordBeforeWrite(Filename);
	}
}

void FCheckpointHandlers::RegisterHandlers(FMCPHandlerRegistry& Registry)
{
	// Internal to editor(checkpoint) and editor(restore): no spec, no category action of their own.
	Registry.RegisterHandler(TEXT("checkpoint_arm"), &FCheckpointHandlers::Arm);
	Registry.RegisterHandler(TEXT("checkpoint_prepare_restore"), &FCheckpointHandlers::PrepareRestore);
	Registry.RegisterHandlerWithTimeout(TEXT("checkpoint_finish_restore"), &FCheckpointHandlers::FinishRestore, 300.f);
}

void FCheckpointHandlers::Shutdown()
{
	CheckpointUnbind();
	CheckpointRecorder().bArmed = false;
}

TSharedPtr<FJsonValue> FCheckpointHandlers::Arm(const TSharedPtr<FJsonObject>& Params)
{
	const bool bEnabled = OptionalBool(Params, TEXT("enabled"), false);
	FString PendingDir;
	TryGetStringParam(Params, TEXT("pendingDir"), PendingDir);
	MCPReadParamsAhead(Params, { TEXT("projectDir") });

	FCheckpointRecorder& R = CheckpointRecorder();
	TSharedPtr<FJsonObject> Result = MCPSuccess();
	if (!bEnabled)
	{
		R.bArmed = false;
		R.Seen.Empty();
		CheckpointUnbind();
		Result->SetBoolField(TEXT("armed"), false);
		return MCPResult(Result);
	}
	if (PendingDir.IsEmpty()) return MCPError(TEXT("pendingDir is required when enabled is true"));
	{
		FString Resolved;
		if (auto Err = MCPRequireWritablePath(PendingDir, Resolved)) return Err;
		PendingDir = Resolved;
	}

	const FString Previous = R.bArmed ? R.PendingDir : FString();
	R.PendingDir = CheckpointFullPath(PendingDir);
	R.ProjectDir = CheckpointFullPath(FPaths::ProjectDir());
	R.Seen.Empty();
	R.Count = 0;
	IFileManager::Get().MakeDirectory(*R.PendingDir, /*Tree*/ true);
	R.bArmed = true;
	CheckpointBind();

	TArray<UPackage*> Dirty;
	FEditorFileUtils::GetDirtyWorldPackages(Dirty);
	FEditorFileUtils::GetDirtyContentPackages(Dirty);
	TArray<FString> DirtyNames;
	for (const UPackage* Package : Dirty)
	{
		if (Package) DirtyNames.AddUnique(Package->GetName());
	}
	DirtyNames.Sort();

	Result->SetBoolField(TEXT("armed"), true);
	Result->SetStringField(TEXT("pendingDir"), R.PendingDir);
	if (!Previous.IsEmpty()) Result->SetStringField(TEXT("previousDir"), Previous);
	Result->SetArrayField(TEXT("dirtyPackages"), CheckpointStrings(DirtyNames));
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FCheckpointHandlers::PrepareRestore(const TSharedPtr<FJsonObject>& Params)
{
	const bool bCheckOnly = OptionalBool(Params, TEXT("checkOnly"), false);
	const TSharedPtr<FJsonValue> FilesValue = TryGetParam(Params, TEXT("files"));
	if (CheckpointPlaying())
	{
		return MCPErrorWithCode(TEXT("pie_running"), TEXT("Restore is refused while Play In Editor runs. ") + MCPStopPlayInEditorStep());
	}
	TSharedPtr<FJsonObject> Result = MCPSuccess();
	if (bCheckOnly) return MCPResult(Result);

	FlushAsyncLoading();
	UAssetEditorSubsystem* Editors = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	TArray<FString> Closed;
	TArray<FString> Detached;
	if (FilesValue.IsValid() && FilesValue->Type == EJson::Array)
	{
		// A shader compile still running for a material about to be replaced
		// finishes against an object the reload frees; let it land first.
		bool bShadersFinished = false;
		for (const TSharedPtr<FJsonValue>& V : FilesValue->AsArray())
		{
			const FString PackageName = CheckpointPackageOf(V->AsString());
			if (PackageName.IsEmpty()) continue;
			UPackage* Package = FindPackage(nullptr, *PackageName);
			if (!Package) continue;
			if (!bShadersFinished && GShaderCompilingManager && CheckpointHoldsMaterial(Package))
			{
				GShaderCompilingManager->FinishAllCompilation();
				FlushRenderingCommands();
				bShadersFinished = true;
			}
			for (UObject* Asset : CheckpointAssetsIn(Package))
			{
				if (Editors && Editors->FindEditorsForAsset(Asset).Num() > 0)
				{
					Closed.Add(Asset->GetPathName());
					Editors->CloseAllEditorsForAsset(Asset);
				}
			}
			// Loads what the linker still reads lazily and lets go of the file, so it can be rewritten.
			ResetLoaders(Package);
			Detached.Add(PackageName);
		}
	}
	Result->SetArrayField(TEXT("closedEditors"), CheckpointStrings(Closed));
	Result->SetArrayField(TEXT("detached"), CheckpointStrings(Detached));
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FCheckpointHandlers::FinishRestore(const TSharedPtr<FJsonObject>& Params)
{
	const TSharedPtr<FJsonValue> FilesValue = TryGetParam(Params, TEXT("files"));
	const TSharedPtr<FJsonValue> ReopenValue = TryGetParam(Params, TEXT("reopen"));

	TArray<UPackage*> ToReload;
	TArray<UPackage*> ToUnload;
	TArray<FString> Reloaded, Unloaded, ConfigsReloaded, Reopened, Scanned;
	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();

	if (FilesValue.IsValid() && FilesValue->Type == EJson::Array)
	{
		for (const TSharedPtr<FJsonValue>& V : FilesValue->AsArray())
		{
			const TSharedPtr<FJsonObject> Entry = V.IsValid() && V->Type == EJson::Object ? V->AsObject() : nullptr;
			if (!Entry.IsValid()) continue;
			FString File, Kind;
			bool bExists = false;
			Entry->TryGetStringField(TEXT("file"), File);
			Entry->TryGetStringField(TEXT("kind"), Kind);
			Entry->TryGetBoolField(TEXT("exists"), bExists);
			File = CheckpointFullPath(File);

			if (Kind == TEXT("package"))
			{
				const FString PackageName = CheckpointPackageOf(File);
				if (PackageName.IsEmpty()) continue;
				Scanned.Add(File);
				UPackage* Package = FindPackage(nullptr, *PackageName);
				if (!Package) continue;
				if (bExists)
				{
					ToReload.Add(Package);
					Reloaded.Add(PackageName);
				}
				else
				{
					for (UObject* Asset : CheckpointAssetsIn(Package)) FAssetRegistryModule::AssetDeleted(Asset);
					ToUnload.Add(Package);
					Unloaded.Add(PackageName);
				}
			}
			else if (Kind == TEXT("config"))
			{
				// Config/DefaultGame.ini is the Game branch of the hierarchy.
				const FString Base = FPaths::GetBaseFilename(File);
				if (!Base.StartsWith(TEXT("Default"))) continue;
				const FString Branch = Base.RightChop(7);
				FString FinalIni;
				if (!Branch.IsEmpty() && FConfigCacheIni::LoadGlobalIniFile(FinalIni, *Branch, nullptr, /*bForceReload*/ true))
				{
					ConfigsReloaded.Add(Branch);
				}
			}
		}
	}

	FText Error;
	int32 InstancesUpdated = 0;
	if (ToReload.Num() > 0)
	{
		FCheckpointMaterialReloadFixup MaterialFixup;
		// Reloading the open map resets each level viewport's game view (G), which a restore must not change
		// (ue-mcp-studio#181). Kept per viewport, by position where the reload replaced the clients.
		TArray<bool> GameView;
		TArray<FLevelEditorViewportClient*> ViewportsBefore;
		if (GEditor)
		{
			for (FLevelEditorViewportClient* Client : GEditor->GetLevelViewportClients())
			{
				ViewportsBefore.Add(Client);
				GameView.Add(Client && Client->IsInGameView());
			}
		}
		UPackageTools::ReloadPackages(ToReload, Error, UPackageTools::EReloadPackagesInteractionMode::AssumePositive);
		MaterialFixup.Finish();
		if (GEditor)
		{
			const TArray<FLevelEditorViewportClient*>& ViewportsAfter = GEditor->GetLevelViewportClients();
			for (int32 i = 0; i < ViewportsAfter.Num(); ++i)
			{
				FLevelEditorViewportClient* Client = ViewportsAfter[i];
				if (!Client) continue;
				int32 Was = ViewportsBefore.IndexOfByKey(Client);
				if (Was == INDEX_NONE && ViewportsAfter.Num() == ViewportsBefore.Num()) Was = i;
				if (GameView.IsValidIndex(Was) && Client->IsInGameView() != GameView[Was]) Client->SetGameView(GameView[Was]);
			}
		}
		InstancesUpdated = MaterialFixup.InstancesUpdated;
	}
	if (ToUnload.Num() > 0)
	{
		UPackageTools::UnloadPackages(ToUnload, Error, /*bUnloadDirtyPackages*/ true);
	}
	if (Scanned.Num() > 0)
	{
		AssetRegistry.ScanModifiedAssetFiles(Scanned);
	}

	UAssetEditorSubsystem* Editors = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	if (Editors && ReopenValue.IsValid() && ReopenValue->Type == EJson::Array)
	{
		for (const TSharedPtr<FJsonValue>& V : ReopenValue->AsArray())
		{
			const FString AssetPath = V->AsString();
			if (UObject* Asset = LoadObject<UObject>(nullptr, *AssetPath))
			{
				if (Editors->OpenEditorForAsset(Asset)) Reopened.Add(AssetPath);
			}
		}
	}

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	Result->SetArrayField(TEXT("reloaded"), CheckpointStrings(Reloaded));
	Result->SetArrayField(TEXT("unloaded"), CheckpointStrings(Unloaded));
	Result->SetArrayField(TEXT("configsReloaded"), CheckpointStrings(ConfigsReloaded));
	Result->SetArrayField(TEXT("reopened"), CheckpointStrings(Reopened));
	Result->SetNumberField(TEXT("materialInstancesUpdated"), InstancesUpdated);
	if (!Error.IsEmpty()) Result->SetStringField(TEXT("warning"), Error.ToString());
	return MCPResult(Result);
}
