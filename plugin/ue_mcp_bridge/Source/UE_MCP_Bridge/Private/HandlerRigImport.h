#pragma once

// A rigged model file (.glb, .gltf, .fbx) imported through Interchange into a
// scratch folder for animation(compare_rigs) and
// asset(fit_rigged_mesh_to_skeleton) (#2190, #2191), and removed again when the
// scope ends, so reading a file's rig leaves no assets behind. Nothing is saved:
// the imported packages exist only in memory until they are deleted.
//
// Interchange is reached by class path rather than a Build.cs dependency, the
// way asset(import_skeletal_mesh) reaches it, so a project without the plugin
// gets a clear error instead of a module that fails to load.

#include "CoreMinimal.h"
#include "HandlerUtils.h"
#include "HandlerJsonProperty.h"
#include "HandlerRigCompare.h"

#include "AssetImportTask.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/SkeletalMesh.h"
#include "ObjectTools.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"

namespace MCPRigImport
{
	inline bool IsModelFile(const FString& Input)
	{
		const FString Ext = FPaths::GetExtension(Input).ToLower();
		return Ext == TEXT("glb") || Ext == TEXT("gltf") || Ext == TEXT("fbx");
	}

	/** Every asset object under Folder, loading what the registry lists there. */
	inline TArray<UObject*> AssetsUnder(const FString& Folder)
	{
		TArray<UObject*> Out;
		TArray<FAssetData> Assets;
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		Registry.GetAssetsByPath(FName(*Folder), Assets, /*bRecursive*/ true, /*bIncludeOnlyOnDiskAssets*/ false);
		for (const FAssetData& Asset : Assets)
		{
			if (UObject* Object = Asset.GetAsset()) Out.AddUnique(Object);
		}
		return Out;
	}

	/** Deletes every asset under Folder and the folder itself, in memory and on disk. */
	inline void DeleteFolder(const FString& Folder)
	{
		TArray<UObject*> Objects = AssetsUnder(Folder);
		if (Objects.Num() > 0)
		{
			ObjectTools::ForceDeleteObjects(Objects, /*bShowConfirmation*/ false);
		}
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		Registry.RemovePath(Folder);
		FString Directory;
		if (FPackageName::TryConvertLongPackageNameToFilename(Folder + TEXT("/"), Directory))
		{
			IFileManager::Get().DeleteDirectory(*Directory, /*RequireExists*/ false, /*Tree*/ true);
		}
	}

	/** The meshes a file imported to, and the folder it imported into. */
	struct FImport
	{
		FString Folder;
		TArray<USkeletalMesh*> Meshes;
	};

	/**
	 * Imports File into Folder as skeletal meshes through Interchange: no
	 * animations, no physics asset, no automatic skeleton match. bCombine joins
	 * every mesh node into one SkeletalMesh; without it each mesh node is its own.
	 * bMaterials brings materials and textures in beside the meshes.
	 */
	inline TSharedPtr<FJsonValue> Import(const FString& File, const FString& Folder, bool bCombine, bool bMaterials, FImport& Out)
	{
		Out = FImport();
		Out.Folder = Folder;
		if (!FPaths::FileExists(File)) return MCPError(FString::Printf(TEXT("File not found: %s"), *File));
		if (!IsModelFile(File)) return MCPError(FString::Printf(TEXT("'%s' is not a .glb, .gltf or .fbx file"), *File));

		UClass* PipelineClass = LoadClass<UObject>(nullptr, TEXT("/Script/InterchangePipelines.InterchangeGenericAssetsPipeline"));
		UClass* OverrideClass = LoadClass<UObject>(nullptr, TEXT("/Script/InterchangeEngine.InterchangePipelineStackOverride"));
		if (!PipelineClass || !OverrideClass) return MCPPluginUnavailableError(TEXT("Interchange import"), TEXT("InterchangeEditor"));
		UObject* Pipeline = NewObject<UObject>(GetTransientPackage(), PipelineClass);
		UObject* Stack = NewObject<UObject>(GetTransientPackage(), OverrideClass);
		FGCRootScope PipelineRoot(Pipeline);
		FGCRootScope StackRoot(Stack);

		TArray<TPair<FString, TSharedPtr<FJsonValue>>> Settings = {
			{ TEXT("bUseSourceNameForAsset"), MakeShared<FJsonValueBoolean>(true) },
			{ TEXT("CommonMeshesProperties.ForceAllMeshAsType"), MakeShared<FJsonValueString>(TEXT("SkeletalMesh")) },
			{ TEXT("MeshPipeline.bImportSkeletalMeshes"), MakeShared<FJsonValueBoolean>(true) },
			{ TEXT("MeshPipeline.bImportStaticMeshes"), MakeShared<FJsonValueBoolean>(false) },
			{ TEXT("MeshPipeline.bCreatePhysicsAsset"), MakeShared<FJsonValueBoolean>(false) },
			{ TEXT("AnimationPipeline.bImportAnimations"), MakeShared<FJsonValueBoolean>(false) },
			{ TEXT("MaterialPipeline.bImportMaterials"), MakeShared<FJsonValueBoolean>(bMaterials) },
			{ TEXT("MaterialPipeline.TexturePipeline.bImportTextures"), MakeShared<FJsonValueBoolean>(bMaterials) },
			{ TEXT("CommonSkeletalMeshesAndAnimationsProperties.Skeleton"), MakeShared<FJsonValueString>(TEXT("None")) },
		};
		FString Error;
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Setting : Settings)
		{
			if (!MCPJsonProperty::SetDottedPropertyFromJson(Pipeline, Setting.Key, Setting.Value, Error))
			{
				return MCPError(FString::Printf(TEXT("Interchange pipeline setting '%s' failed: %s"), *Setting.Key, *Error));
			}
		}
		// Meshes on one skeleton combine by default. 5.9 names the switch CombineSkeletalMeshesBehavior; earlier
		// engines either have bCombineSkeletalMeshes or always combine, which a caller sees as one mesh.
		if (!bCombine && !MCPJsonProperty::SetDottedPropertyFromJson(
			Pipeline, TEXT("MeshPipeline.CombineSkeletalMeshesBehavior"), MakeShared<FJsonValueString>(TEXT("DoNotCombine")), Error))
		{
			MCPJsonProperty::SetDottedPropertyFromJson(Pipeline, TEXT("MeshPipeline.bCombineSkeletalMeshes"), MakeShared<FJsonValueBoolean>(false), Error);
		}
		// Older engines have no automatic skeleton selection.
		MCPJsonProperty::SetDottedPropertyFromJson(
			Pipeline, TEXT("CommonSkeletalMeshesAndAnimationsProperties.bTryAutoSelectSkeleton"), MakeShared<FJsonValueBoolean>(false), Error);

		TArray<TSharedPtr<FJsonValue>> StackPipelines = { MakeShared<FJsonValueString>(Pipeline->GetPathName()) };
		UObject* GltfPipeline = nullptr;
		const FString Ext = FPaths::GetExtension(File).ToLower();
		if (bMaterials && (Ext == TEXT("glb") || Ext == TEXT("gltf")))
		{
			// The glTF pipeline turns glTF materials into instances of the predefined glTF
			// materials with their textures connected, as the project's glTF stack does.
			if (UObject* Default = LoadObject<UObject>(nullptr, TEXT("/Interchange/Pipelines/DefaultGLTFPipeline.DefaultGLTFPipeline")))
			{
				GltfPipeline = DuplicateObject<UObject>(Default, GetTransientPackage());
			}
			else if (UClass* GltfClass = LoadClass<UObject>(nullptr, TEXT("/Script/InterchangePipelines.InterchangeGLTFPipeline")))
			{
				GltfPipeline = NewObject<UObject>(GetTransientPackage(), GltfClass);
			}
			if (GltfPipeline) StackPipelines.Add(MakeShared<FJsonValueString>(GltfPipeline->GetPathName()));
		}
		FGCRootScope GltfRoot(GltfPipeline);
		if (!MCPJsonProperty::SetDottedPropertyFromJson(Stack, TEXT("OverridePipelines"), MakeShared<FJsonValueArray>(StackPipelines), Error))
		{
			return MCPError(FString::Printf(TEXT("Interchange pipeline stack setting failed: %s"), *Error));
		}

		UAssetImportTask* Task = NewObject<UAssetImportTask>();
		FGCRootScope TaskRoot(Task);
		Task->bAutomated = true;
		Task->bAsync = false;
		Task->bReplaceExisting = true;
		Task->bSave = false;
		Task->Filename = File;
		Task->DestinationPath = Folder;
		Task->Options = Stack;
		FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get().ImportAssetTasks({ Task });

		for (UObject* Object : Task->GetObjects())
		{
			if (USkeletalMesh* Mesh = Cast<USkeletalMesh>(Object)) Out.Meshes.AddUnique(Mesh);
		}
		for (UObject* Object : AssetsUnder(Folder))
		{
			if (USkeletalMesh* Mesh = Cast<USkeletalMesh>(Object)) Out.Meshes.AddUnique(Mesh);
		}
		if (Out.Meshes.IsEmpty())
		{
			return MCPError(FString::Printf(TEXT("Importing '%s' produced no skeletal mesh; the file needs a skinned mesh with a skeleton"), *File));
		}
		return nullptr;
	}

	/** A scratch folder that is deleted, with everything in it, when the scope ends. */
	struct FScratchFolder
	{
		FString Folder;
		bool bSharedParent = true;
		/** A folder under the shared /Game/__UEMCP_Scratch, which goes too once it is empty. */
		explicit FScratchFolder(const TCHAR* Purpose)
			: Folder(FString::Printf(TEXT("/Game/__UEMCP_Scratch/%s_%s"), Purpose, *FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(12)))
		{
		}
		/** A folder of the caller's choosing; its parent is left alone. */
		FScratchFolder(const FString& InFolder, bool bInSharedParent)
			: Folder(InFolder), bSharedParent(bInSharedParent)
		{
		}
		~FScratchFolder()
		{
			DeleteFolder(Folder);
			if (!bSharedParent) return;
			// Remove the shared parent too once nothing else is in it.
			const FString Parent = FPaths::GetPath(Folder);
			if (AssetsUnder(Parent).IsEmpty())
			{
				TArray<FString> SubPaths;
				FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get().GetSubPaths(Parent, SubPaths, false);
				if (SubPaths.IsEmpty()) DeleteFolder(Parent);
			}
		}
		FScratchFolder(const FScratchFolder&) = delete;
		FScratchFolder& operator=(const FScratchFolder&) = delete;
	};

	/** Bounds of every mesh's imported skin together. */
	inline FBox CombinedBounds(const TArray<USkeletalMesh*>& Meshes)
	{
		FBox Box(ForceInit);
		for (const USkeletalMesh* Mesh : Meshes) Box += Mesh->GetImportedBounds().GetBox();
		return Box;
	}

	/** The mesh whose reference skeleton has the most bones: with combined meshes, the only one. */
	inline USkeletalMesh* FullestMesh(const TArray<USkeletalMesh*>& Meshes)
	{
		USkeletalMesh* Best = nullptr;
		for (USkeletalMesh* Mesh : Meshes)
		{
			if (!Best || Mesh->GetRefSkeleton().GetRawBoneNum() > Best->GetRefSkeleton().GetRawBoneNum()) Best = Mesh;
		}
		return Best;
	}

	/**
	 * A rig from Input: a SkeletalMesh or Skeleton asset path, or a model file
	 * imported into Scratch. A Skeleton's height comes from its preview mesh when it
	 * has one, else from its joints.
	 */
	inline TSharedPtr<FJsonValue> LoadRig(const FString& Input, const TCHAR* ParamName, FScratchFolder& Scratch, MCPRigCompare::FRig& Out)
	{
		if (IsModelFile(Input))
		{
			FImport Imported;
			if (auto Err = Import(Input, Scratch.Folder / FPaths::GetBaseFilename(Input).Replace(TEXT(" "), TEXT("_")), true, false, Imported)) return Err;
			const FBox Box = CombinedBounds(Imported.Meshes);
			Out = MCPRigCompare::MakeRig(FullestMesh(Imported.Meshes)->GetRefSkeleton(), &Box, Input, TEXT("file"));
			return nullptr;
		}
		TSharedPtr<FJsonValue> LoadError;
		UObject* Asset = MCPRequireAssetObject(Input, LoadError);
		if (!Asset)
		{
			return MCPError(FString::Printf(TEXT("%s: '%s' is neither a .glb, .gltf or .fbx file nor a loadable asset"), ParamName, *Input));
		}
		if (USkeletalMesh* Mesh = Cast<USkeletalMesh>(Asset))
		{
			Out = MCPRigCompare::MakeRig(Mesh, Mesh->GetPathName(), TEXT("SkeletalMesh"));
			return nullptr;
		}
		if (USkeleton* Skeleton = Cast<USkeleton>(Asset))
		{
			const USkeletalMesh* Preview = Skeleton->GetPreviewMesh();
			FBox Box(ForceInit);
			if (Preview) Box = Preview->GetImportedBounds().GetBox();
			Out = MCPRigCompare::MakeRig(Skeleton->GetReferenceSkeleton(), Preview ? &Box : nullptr, Skeleton->GetPathName(), TEXT("Skeleton"));
			return nullptr;
		}
		return MCPAssetWrongTypeError(Input, Asset, TEXT("SkeletalMesh or Skeleton"));
	}
}
