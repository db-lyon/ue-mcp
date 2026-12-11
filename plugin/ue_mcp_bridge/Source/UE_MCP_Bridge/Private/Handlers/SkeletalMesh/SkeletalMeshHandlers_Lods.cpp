// generate_skeletal_mesh_lods (#1372): auto-reduced LODs on skeletal meshes through
// USkeletalMeshEditorSubsystem::RegenerateLOD. A member of FSkeletalMeshHandlers in
// its own translation unit; registration stays in SkeletalMeshHandlers.cpp.
//
// regenerate_skeletal_lods (#1816): rebuild every LOD past 0 from LOD 0 when those
// LODs were imported. RegenerateLOD keeps an imported LOD as it is, and reducing
// one needs the SkeletalReduction plugin, which re-reduces engine-made LODs at
// every build once it is on. This path copies LOD 0 into a DynamicMesh,
// simplifies it to each LOD's share of the triangles and writes the result into
// the LOD's own source geometry, skin weights included. Geometry Script is an
// engine plugin, so it is reached by reflection like the static mesh operations
// in AssetHandlers_GeometryScript.cpp.

#include "SkeletalMeshHandlers.h"
#include "../Asset/HandlerGeometryScript.h"
#include "HandlerFunctionCall.h"
#include "HandlerObjectUtils.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "UObject/Package.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "SkeletalMeshEditorSubsystem.h"
#include "Rendering/SkeletalMeshModel.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/ARFilter.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

// Named, not anonymous: the module is a unity build and anonymous namespaces
// from neighbouring files merge.
namespace MCPSkeletalLods
{
	constexpr int32 MaxLods = 8;
	constexpr int32 MaxMeshes = 500;

	/** Triangles and vertices of every LOD the mesh's source model holds. */
	TArray<TSharedPtr<FJsonValue>> DescribeLods(USkeletalMesh* Mesh)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		const FSkeletalMeshModel* Model = Mesh->GetImportedModel();
		for (int32 Index = 0; Index < Mesh->GetLODNum(); ++Index)
		{
			TSharedPtr<FJsonObject> Lod = MakeShared<FJsonObject>();
			Lod->SetNumberField(TEXT("index"), Index);
			if (Model && Model->LODModels.IsValidIndex(Index))
			{
				const FSkeletalMeshLODModel& LodModel = Model->LODModels[Index];
				int32 Triangles = 0;
				for (const FSkelMeshSection& Section : LodModel.Sections) Triangles += Section.NumTriangles;
				Lod->SetNumberField(TEXT("triangles"), Triangles);
				Lod->SetNumberField(TEXT("vertices"), LodModel.NumVertices);
			}
			if (const FSkeletalMeshLODInfo* Info = Mesh->GetLODInfo(Index))
			{
				Lod->SetBoolField(TEXT("generated"), Info->bHasBeenSimplified);
				if (Index > 0) Lod->SetNumberField(TEXT("trianglePercentage"), Info->ReductionSettings.NumOfTrianglesPercentage * 100.0);
			}
			Out.Add(MakeShared<FJsonValueObject>(Lod));
		}
		return Out;
	}
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::GenerateSkeletalMeshLods(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPSkeletalLods;

	// Every parameter is read before anything can fail (#1057).
	FString AssetPath;
	const bool bHasPath = TryGetStringParam(Params, TEXT("assetPath"), AssetPath) && !AssetPath.IsEmpty();
	const TArray<TSharedPtr<FJsonValue>>* PathsArr = nullptr;
	const bool bHasPaths = TryGetArrayParam(Params, TEXT("assetPaths"), PathsArr) && PathsArr;
	FString Directory;
	const bool bHasDirectory = TryGetStringParam(Params, TEXT("directory"), Directory) && !Directory.IsEmpty();
	const bool bRecursive = OptionalBool(Params, TEXT("recursive"), true);
	int32 LodCount = 0;
	const bool bHasLodCount = TryGetNumberParam(Params, TEXT("lodCount"), LodCount);
	const TArray<TSharedPtr<FJsonValue>>* PercentArr = nullptr;
	const bool bHasPercents = TryGetArrayParam(Params, TEXT("trianglePercentages"), PercentArr) && PercentArr;
	const bool bRegenerateImported = OptionalBool(Params, TEXT("regenerateImported"), false);
	const bool bSkipExisting = OptionalBool(Params, TEXT("skipExisting"), true);
	const bool bDryRun = OptionalBool(Params, TEXT("dryRun"), false);
	const bool bSave = OptionalBool(Params, TEXT("save"), true);

	if ((bHasPath ? 1 : 0) + (bHasPaths ? 1 : 0) + (bHasDirectory ? 1 : 0) != 1)
	{
		return MCPError(TEXT("Pass exactly one of assetPath, assetPaths and directory"));
	}
	if (!bHasLodCount || LodCount < 1 || LodCount > MaxLods)
	{
		return MCPError(FString::Printf(TEXT("lodCount must be 1 to %d, counting LOD 0"), MaxLods));
	}
	TArray<float> Percents;
	if (bHasPercents)
	{
		for (int32 Index = 0; Index < PercentArr->Num(); ++Index)
		{
			double Value = 0.0;
			if (!(*PercentArr)[Index].IsValid() || !(*PercentArr)[Index]->TryGetNumber(Value) || Value <= 0.0 || Value > 100.0)
			{
				return MCPError(FString::Printf(TEXT("trianglePercentages[%d] must be above 0 and at most 100"), Index));
			}
			Percents.Add((float)(Value / 100.0));
		}
		if (Percents.Num() != LodCount - 1)
		{
			return MCPError(FString::Printf(TEXT("trianglePercentages lists %d value(s); lodCount %d needs %d, one per LOD after LOD 0"),
				Percents.Num(), LodCount, LodCount - 1));
		}
	}

	TArray<FString> Paths;
	if (bHasPath) Paths.Add(AssetPath);
	else if (bHasPaths) Paths = JsonArrayToStringList(PathsArr);
	else
	{
		FARFilter Filter;
		Filter.PackagePaths.Add(FName(*Directory));
		Filter.bRecursivePaths = bRecursive;
		Filter.ClassPaths.Add(USkeletalMesh::StaticClass()->GetClassPathName());
		TArray<FAssetData> Found;
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get().GetAssets(Filter, Found);
		for (const FAssetData& Data : Found) Paths.Add(Data.GetObjectPathString());
		Paths.Sort();
	}
	if (Paths.Num() == 0) return MCPError(TEXT("No SkeletalMesh to process"));
	if (Paths.Num() > MaxMeshes) return MCPError(FString::Printf(TEXT("%d meshes matched; the limit is %d per call. Split the work into several calls of %d or fewer meshes, each on a narrower directory or an explicit list of paths."), Paths.Num(), MaxMeshes, MaxMeshes));

	TArray<USkeletalMesh*> Meshes;
	for (const FString& Path : Paths)
	{
		UObject* Loaded = MCPLoadAssetObject(Path);
		USkeletalMesh* Mesh = Cast<USkeletalMesh>(Loaded);
		if (!Mesh) return Loaded ? MCPAssetWrongTypeError(Path, Loaded, TEXT("SkeletalMesh")) : MCPAssetNotFoundError(Path);
		if (!bDryRun)
		{
			if (auto Blocked = MCPAssetWriteBlockedError(Mesh, Mesh->GetPathName(), TEXT("generate its LODs"))) return Blocked;
		}
		Meshes.Add(Mesh);
	}

	TArray<TSharedPtr<FJsonValue>> Rows;
	int32 Generated = 0, Skipped = 0, Failed = 0;
	for (USkeletalMesh* Mesh : Meshes)
	{
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("assetPath"), Mesh->GetPathName());
		const int32 Before = Mesh->GetLODNum();
		Row->SetNumberField(TEXT("lodCountBefore"), Before);

		FString SkipReason;
		if (Before > LodCount) SkipReason = TEXT("the mesh already has more LODs than lodCount; nothing is removed");
		else if (Before == LodCount && bSkipExisting) SkipReason = TEXT("already at lodCount; pass skipExisting=false to regenerate");
		if (!SkipReason.IsEmpty() || bDryRun)
		{
			Row->SetStringField(TEXT("status"), SkipReason.IsEmpty() ? TEXT("would_generate") : TEXT("skipped"));
			if (!SkipReason.IsEmpty()) Row->SetStringField(TEXT("reason"), SkipReason);
			Row->SetArrayField(TEXT("lods"), DescribeLods(Mesh));
			if (!SkipReason.IsEmpty()) ++Skipped;
			Rows.Add(MakeShared<FJsonValueObject>(Row));
			continue;
		}

		bool bOk = USkeletalMeshEditorSubsystem::RegenerateLOD(Mesh, LodCount, bRegenerateImported, false);
		if (bOk && Percents.Num() > 0)
		{
			// The first pass creates the LOD entries; the second reduces each to its own percentage.
			for (int32 Index = 1; Index < LodCount; ++Index)
			{
				if (FSkeletalMeshLODInfo* Info = Mesh->GetLODInfo(Index))
				{
					Info->ReductionSettings.TerminationCriterion = SMTC_NumOfTriangles;
					Info->ReductionSettings.NumOfTrianglesPercentage = Percents[Index - 1];
				}
			}
			bOk = USkeletalMeshEditorSubsystem::RegenerateLOD(Mesh, LodCount, true, false);
		}
		Row->SetNumberField(TEXT("lodCountAfter"), Mesh->GetLODNum());
		Row->SetArrayField(TEXT("lods"), DescribeLods(Mesh));
		if (!bOk)
		{
			Row->SetStringField(TEXT("status"), TEXT("failed"));
			Row->SetStringField(TEXT("error"), TEXT("RegenerateLOD returned false; an imported LOD is kept unless regenerateImported is true"));
			++Failed;
			Rows.Add(MakeShared<FJsonValueObject>(Row));
			continue;
		}
		Row->SetStringField(TEXT("status"), TEXT("generated"));
		if (bSave)
		{
			FString SaveError;
			const bool bSaved = SaveAssetPackageChecked(Mesh, SaveError);
			Row->SetBoolField(TEXT("saved"), bSaved);
			if (!bSaved)
			{
				Row->SetStringField(TEXT("saveError"), SaveError);
				++Failed;
			}
		}
		++Generated;
		Rows.Add(MakeShared<FJsonValueObject>(Row));
	}

	auto Result = MCPSuccess();
	if (Generated > 0) MCPSetUpdated(Result);
	Result->SetBoolField(TEXT("dryRun"), bDryRun);
	Result->SetNumberField(TEXT("lodCount"), LodCount);
	Result->SetNumberField(TEXT("generated"), Generated);
	Result->SetNumberField(TEXT("skipped"), Skipped);
	Result->SetNumberField(TEXT("failed"), Failed);
	Result->SetArrayField(TEXT("meshes"), Rows);
	if (Failed > 0)
	{
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), FString::Printf(TEXT("%d mesh(es) failed to generate or save; meshes lists each one"), Failed));
	}
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"), TEXT("Generated LODs replace the previous ones. Remove them with the skeletal mesh editor's LOD removal, or revert the packages."));
	return MCPResult(Result);
}

namespace MCPSkeletalLodRegen
{
	const TCHAR* const SimplifyFunctions = TEXT("/Script/GeometryScriptingCore.GeometryScriptLibrary_MeshSimplifyFunctions");
	const TCHAR* const SimplifyMethodEnum = TEXT("/Script/GeometryScriptingCore.EGeometryScriptRemoveMeshSimplificationType");

	/** Copy the mesh's LOD 0 source geometry, skin weights included, into Dynamic. */
	bool CopyBaseLod(USkeletalMesh* Mesh, UObject* Dynamic, UObject* Debug, TArray<FString>& Messages, FString& OutFailure)
	{
		FMCPReflectedCall Call;
		if (!Call.Bind(MCPGeometryScript::StaticMeshFunctions, TEXT("CopyMeshFromSkeletalMesh"), OutFailure)) return false;
		Call.SetObject(TEXT("FromSkeletalMeshAsset"), Mesh);
		Call.SetObject(TEXT("ToDynamicMesh"), Dynamic);
		Call.SetStructEnum(TEXT("RequestedLOD"), TEXT("LODType"), MCPGeometryScript::EnumValue(MCPGeometryScript::LODTypeEnum, TEXT("SourceModel")));
		Call.SetStructNumber(TEXT("RequestedLOD"), TEXT("LODIndex"), 0);
		Call.SetObject(TEXT("Debug"), Debug);
		Call.Invoke();
		Messages.Append(MCPGeometryScript::DrainDebug(Debug));
		if (Call.GetEnumName(TEXT("Outcome")) != TEXT("Success"))
		{
			OutFailure = TEXT("LOD 0 of the mesh could not be read into a dynamic mesh");
			return false;
		}
		return true;
	}

	/** Write Dynamic into the source geometry of LodIndex, keeping the LOD's
	 *  recompute settings (the copy writes those two fields from its options). */
	bool WriteLod(UObject* Dynamic, USkeletalMesh* Mesh, int32 LodIndex, const FSkeletalMeshBuildSettings& Build,
		UObject* Debug, TArray<FString>& Messages, FString& OutFailure)
	{
		FMCPReflectedCall Call;
		if (!Call.Bind(MCPGeometryScript::StaticMeshFunctions, TEXT("CopyMeshToSkeletalMesh"), OutFailure)) return false;
		Call.SetObject(TEXT("FromDynamicMesh"), Dynamic);
		Call.SetObject(TEXT("ToSkeletalMeshAsset"), Mesh);
		Call.SetStructBool(TEXT("Options"), TEXT("bEnableRecomputeNormals"), Build.bRecomputeNormals);
		Call.SetStructBool(TEXT("Options"), TEXT("bEnableRecomputeTangents"), Build.bRecomputeTangents);
		Call.SetStructNumber(TEXT("TargetLOD"), TEXT("LODIndex"), LodIndex);
		Call.SetObject(TEXT("Debug"), Debug);
		Call.Invoke();
		Messages.Append(MCPGeometryScript::DrainDebug(Debug));
		if (Call.GetEnumName(TEXT("Outcome")) != TEXT("Success"))
		{
			OutFailure = FString::Printf(TEXT("the reduced mesh could not be written into LOD %d"), LodIndex);
			return false;
		}
		return true;
	}
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::RegenerateSkeletalLods(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPSkeletalLodRegen;

	// Every parameter is read before anything can fail (#1057).
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("shares"), TEXT("method"), TEXT("preserveVertexPositions"),
		TEXT("allowSeamCollapse"), TEXT("dryRun"), TEXT("save") });
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	const TArray<TSharedPtr<FJsonValue>>* SharesArr = nullptr;
	const bool bHasShares = TryGetArrayParam(Params, TEXT("shares"), SharesArr) && SharesArr;
	const FString Method = OptionalString(Params, TEXT("method"), TEXT("AttributeAware"));
	const bool bPreserveVertexPositions = OptionalBool(Params, TEXT("preserveVertexPositions"), false);
	const bool bAllowSeamCollapse = OptionalBool(Params, TEXT("allowSeamCollapse"), true);
	const bool bDryRun = OptionalBool(Params, TEXT("dryRun"), false);
	const bool bSave = OptionalBool(Params, TEXT("save"), true);

	UObject* Loaded = MCPLoadAssetObject(AssetPath);
	USkeletalMesh* Mesh = Cast<USkeletalMesh>(Loaded);
	if (!Mesh) return Loaded ? MCPAssetWrongTypeError(AssetPath, Loaded, TEXT("SkeletalMesh")) : MCPAssetNotFoundError(AssetPath);
	if (!bDryRun)
	{
		if (auto Blocked = MCPAssetWriteBlockedError(Mesh, Mesh->GetPathName(), TEXT("regenerate its LODs"))) return Blocked;
	}

	const int32 LodCountBefore = Mesh->GetLODNum();
	TArray<double> Shares;
	if (bHasShares)
	{
		for (int32 Index = 0; Index < SharesArr->Num(); ++Index)
		{
			double Value = 0.0;
			if (!(*SharesArr)[Index].IsValid() || !(*SharesArr)[Index]->TryGetNumber(Value) || !(Value > 0.0) || Value > 1.0)
			{
				return MCPError(FString::Printf(TEXT("shares[%d] must be above 0 and at most 1, the fraction of LOD 0's triangles that LOD %d keeps"), Index, Index + 1));
			}
			Shares.Add(Value);
		}
		if (Shares.Num() == 0 || Shares.Num() > MCPSkeletalLods::MaxLods - 1)
		{
			return MCPError(FString::Printf(TEXT("shares lists one value per LOD after LOD 0: 1 to %d values"), MCPSkeletalLods::MaxLods - 1));
		}
	}
	else
	{
		if (LodCountBefore < 2)
		{
			return MCPError(FString::Printf(TEXT("'%s' has only LOD 0. Pass shares, one fraction of LOD 0's triangles per LOD to create, such as [0.5, 0.25, 0.125]."), *Mesh->GetPathName()));
		}
		for (int32 Lod = 1; Lod < LodCountBefore; ++Lod) Shares.Add(FMath::Pow(0.5, (double)Lod));
	}
	const int32 LodCountAfter = FMath::Max(LodCountBefore, Shares.Num() + 1);

	// The plugin is loaded before the method enumerator is looked up, so a
	// missing plugin is reported as such rather than as an unknown method.
	if (!MCPGeometryScript::EnsureLoaded({ MCPGeometryScript::StaticMeshFunctions, SimplifyFunctions }))
	{
		return MCPGeometryScript::UnavailableError(TEXT("its runtime classes are not registered in this editor."),
			TEXT("generate_skeletal_mesh_lods still regenerates LODs the engine generated."));
	}
	const int64 MethodValue = MCPGeometryScript::EnumValue(SimplifyMethodEnum, Method);
	if (MethodValue == INDEX_NONE)
	{
		return MCPError(FString::Printf(TEXT("Unknown method '%s'. Use StandardQEM, VolumePreserving, AttributeAware or AttributeAwareV2."), *Method));
	}

	UClass* DynamicMeshClass = FindObject<UClass>(nullptr, MCPGeometryScript::DynamicMeshClass);
	UObject* Dynamic = DynamicMeshClass ? NewObject<UObject>(GetTransientPackage(), DynamicMeshClass) : nullptr;
	if (!Dynamic) return MCPGeometryScript::UnavailableError(TEXT("a UDynamicMesh could not be constructed."));
	const FGCRootScope KeepDynamic(Dynamic);
	UObject* Debug = nullptr;
	if (UClass* DebugClass = FindObject<UClass>(nullptr, MCPGeometryScript::DebugClass))
	{
		Debug = NewObject<UObject>(GetTransientPackage(), DebugClass);
	}
	const FGCRootScope KeepDebug(Debug);

	TArray<FString> Messages;
	FString Failure;
	auto Fail = [&](const FString& Message) -> TSharedPtr<FJsonValue>
	{
		TSharedPtr<FJsonObject> Obj = MCPErrorObject(Message);
		Obj->SetStringField(TEXT("assetPath"), Mesh->GetPathName());
		MCPGeometryScript::AttachMessages(Obj, Messages);
		return MakeShared<FJsonValueObject>(Obj);
	};

	if (!CopyBaseLod(Mesh, Dynamic, Debug, Messages, Failure)) return Fail(Failure);
	const int32 BaseTriangles = MCPGeometryScript::QueryMeshInt(Dynamic, TEXT("GetNumTriangleIDs"));
	if (BaseTriangles <= 0) return Fail(TEXT("LOD 0 has no triangles to reduce"));

	// Each LOD's build settings as they are now; the write keeps them.
	TArray<FSkeletalMeshBuildSettings> KeptBuild;
	for (int32 Lod = 0; Lod < LodCountAfter; ++Lod)
	{
		FSkeletalMeshBuildSettings& Build = KeptBuild.AddDefaulted_GetRef();
		if (Lod < LodCountBefore) USkeletalMeshEditorSubsystem::GetLodBuildSettings(Mesh, Lod, Build);
		else USkeletalMeshEditorSubsystem::GetLodBuildSettings(Mesh, 0, Build);
	}

	TArray<TSharedPtr<FJsonValue>> Plan;
	for (int32 Index = 0; Index < Shares.Num(); ++Index)
	{
		const int32 Lod = Index + 1;
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("lodIndex"), Lod);
		Row->SetNumberField(TEXT("share"), Shares[Index]);
		Row->SetNumberField(TEXT("targetTriangles"), FMath::Max(1, FMath::RoundToInt(BaseTriangles * Shares[Index])));
		Row->SetBoolField(TEXT("created"), Lod >= LodCountBefore);
		if (const FSkeletalMeshLODInfo* Info = Mesh->GetLODInfo(Lod))
		{
			Row->SetBoolField(TEXT("wasGenerated"), Info->bHasBeenSimplified);
		}
		Plan.Add(MakeShared<FJsonValueObject>(Row));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), Mesh->GetPathName());
	Result->SetStringField(TEXT("method"), Method);
	Result->SetBoolField(TEXT("dryRun"), bDryRun);
	Result->SetNumberField(TEXT("baseTriangles"), BaseTriangles);
	Result->SetNumberField(TEXT("lodCountBefore"), LodCountBefore);
	if (bDryRun)
	{
		Result->SetNumberField(TEXT("lodCountAfter"), LodCountAfter);
		Result->SetArrayField(TEXT("regenerated"), Plan);
		Result->SetArrayField(TEXT("lods"), MCPSkeletalLods::DescribeLods(Mesh));
		MCPGeometryScript::AttachMessages(Result, Messages);
		return MCPResult(Result);
	}

	for (int32 Index = 0; Index < Shares.Num(); ++Index)
	{
		const int32 Lod = Index + 1;
		const TSharedPtr<FJsonObject> Row = Plan[Index]->AsObject();
		const int32 Target = (int32)Row->GetNumberField(TEXT("targetTriangles"));
		// Every LOD reduces from LOD 0 itself, never from the LOD before it.
		if (Index > 0 && !CopyBaseLod(Mesh, Dynamic, Debug, Messages, Failure)) return Fail(Failure);

		if (Target < BaseTriangles)
		{
			FMCPReflectedCall Simplify;
			if (!Simplify.Bind(SimplifyFunctions, TEXT("ApplySimplifyToTriangleCount"), Failure)) return Fail(Failure);
			Simplify.SetObject(TEXT("TargetMesh"), Dynamic);
			Simplify.SetNumber(TEXT("TriangleCount"), Target);
			Simplify.SetStructEnum(TEXT("Options"), TEXT("Method"), MethodValue);
			Simplify.SetStructBool(TEXT("Options"), TEXT("bAllowSeamCollapse"), bAllowSeamCollapse);
			Simplify.SetStructBool(TEXT("Options"), TEXT("bPreserveVertexPositions"), bPreserveVertexPositions);
			Simplify.SetStructBool(TEXT("Options"), TEXT("bAutoCompact"), true);
			Simplify.SetObject(TEXT("Debug"), Debug);
			Simplify.Invoke();
			Messages.Append(MCPGeometryScript::DrainDebug(Debug));
		}
		Row->SetNumberField(TEXT("reducedTriangles"), MCPGeometryScript::QueryMeshInt(Dynamic, TEXT("GetNumTriangleIDs")));

		if (!WriteLod(Dynamic, Mesh, Lod, KeptBuild[Lod], Debug, Messages, Failure))
		{
			return Fail(FString::Printf(TEXT("%s; LODs 1 to %d were already rewritten, so revert the package to undo them"), *Failure, Lod - 1));
		}
	}

	// The copy writes only the two recompute flags from its options, which were
	// the LOD's own; anything else that moved is put back here.
	TArray<TSharedPtr<FJsonValue>> RestoredBuild;
	for (int32 Lod = 1; Lod < LodCountAfter && Lod < Mesh->GetLODNum(); ++Lod)
	{
		FSkeletalMeshBuildSettings Current;
		USkeletalMeshEditorSubsystem::GetLodBuildSettings(Mesh, Lod, Current);
		if (FSkeletalMeshBuildSettings::StaticStruct()->CompareScriptStruct(&Current, &KeptBuild[Lod], PPF_None)) continue;
		USkeletalMeshEditorSubsystem::SetLodBuildSettings(Mesh, Lod, KeptBuild[Lod]);
		RestoredBuild.Add(MakeShared<FJsonValueNumber>(Lod));
	}

	// A LOD this call created gets a screen size from its share: triangles
	// needed scale with screen area, so the size is the share's square root of
	// LOD 0's. An existing LOD keeps the screen size it had.
	const FSkeletalMeshLODInfo* BaseInfo = Mesh->GetLODInfo(0);
	const float BaseScreenSize = BaseInfo ? BaseInfo->ScreenSize.Default : 1.0f;
	for (int32 Index = 0; Index < Shares.Num(); ++Index)
	{
		const int32 Lod = Index + 1;
		if (Lod < LodCountBefore) continue;
		if (FSkeletalMeshLODInfo* Info = Mesh->GetLODInfo(Lod))
		{
			Info->ScreenSize.Default = BaseScreenSize * (float)FMath::Sqrt(Shares[Index]);
			Plan[Index]->AsObject()->SetNumberField(TEXT("screenSize"), Info->ScreenSize.Default);
		}
	}
	Mesh->MarkPackageDirty();

	MCPSetUpdated(Result);
	Result->SetNumberField(TEXT("lodCountAfter"), Mesh->GetLODNum());
	Result->SetArrayField(TEXT("regenerated"), Plan);
	Result->SetArrayField(TEXT("restoredLodBuildSettings"), RestoredBuild);
	Result->SetArrayField(TEXT("lods"), MCPSkeletalLods::DescribeLods(Mesh));
	MCPGeometryScript::AttachMessages(Result, Messages);
	if (bSave)
	{
		FString SaveError;
		const bool bSaved = SaveAssetPackageChecked(Mesh, SaveError);
		Result->SetBoolField(TEXT("saved"), bSaved);
		if (!bSaved)
		{
			Result->SetBoolField(TEXT("success"), false);
			Result->SetStringField(TEXT("error"), FString::Printf(TEXT("The LODs were rewritten but the package did not save: %s"), *SaveError));
		}
	}
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"), TEXT("Each LOD past 0 is rewritten from LOD 0, so its previous geometry is gone. Revert the package to undo it, or re-import the LODs."));
	return MCPResult(Result);
}
