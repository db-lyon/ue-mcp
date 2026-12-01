// Clothing authoring on a skeletal mesh (#2173).
//
// create_clothing_from_section is the skeletal mesh editor's "Create Clothing
// Data from Section": the engine's clothing asset factory builds a simulation
// mesh from one render section's geometry and the mesh gains a new clothing
// asset. remove_clothing_asset takes one away again, which is also the
// create action's rollback.

#include "AssetHandlers_Cloth.h"

#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "AssetClothShared.h"

#include "Engine/SkeletalMesh.h"
#include "ClothingAsset.h"
#include "ClothingAssetBase.h"
#include "ClothLODData.h"
#include "PointWeightMap.h"
#include "ClothingAssetFactoryInterface.h"
#include "ClothingSystemEditorInterfaceModule.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "Rendering/SkeletalMeshModel.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Modules/ModuleManager.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

namespace
{
	UClothingAssetBase* FindClothingAssetByName(USkeletalMesh* Mesh, const FString& Name)
	{
		for (UClothingAssetBase* Base : Mesh->GetMeshClothingAssets())
		{
			if (Base && Base->GetName() == Name) return Base;
		}
		return nullptr;
	}

	/** Every (lod, section) of the mesh whose ClothingData names the asset. */
	TArray<TPair<int32, int32>> SectionsBoundTo(USkeletalMesh* Mesh, const FGuid& AssetGuid)
	{
		TArray<TPair<int32, int32>> Out;
		const FSkeletalMeshModel* Model = Mesh->GetImportedModel();
		if (!Model) return Out;
		for (int32 Lod = 0; Lod < Model->LODModels.Num(); ++Lod)
		{
			const TArray<FSkelMeshSection>& Sections = Model->LODModels[Lod].Sections;
			for (int32 Section = 0; Section < Sections.Num(); ++Section)
			{
				if (Sections[Section].ClothingData.IsValid() && Sections[Section].ClothingData.AssetGuid == AssetGuid)
				{
					Out.Emplace(Lod, Section);
				}
			}
		}
		return Out;
	}

	TArray<TSharedPtr<FJsonValue>> SectionPairsToJson(const TArray<TPair<int32, int32>>& Pairs)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		for (const TPair<int32, int32>& Pair : Pairs)
		{
			TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
			Obj->SetNumberField(TEXT("lodIndex"), Pair.Key);
			Obj->SetNumberField(TEXT("sectionIndex"), Pair.Value);
			Out.Add(MakeShared<FJsonValueObject>(Obj));
		}
		return Out;
	}

	/** Name, class, LOD count, simulation vertex count and weight map names of a clothing asset. */
	void DescribeClothingAsset(UClothingAssetBase* Base, const TSharedPtr<FJsonObject>& Out)
	{
		Out->SetStringField(TEXT("clothingAsset"), Base->GetName());
		Out->SetStringField(TEXT("className"), Base->GetClass()->GetName());
		Out->SetNumberField(TEXT("lodCount"), Base->GetNumLods());
		if (UClothingAssetCommon* Cloth = Cast<UClothingAssetCommon>(Base))
		{
			Out->SetNumberField(TEXT("vertexCount"), Cloth->LodData.Num() > 0 ? Cloth->LodData[0].PhysicalMeshData.Vertices.Num() : 0);
			TArray<TSharedPtr<FJsonValue>> Maps;
			if (Cloth->LodData.Num() > 0)
			{
				for (const FPointWeightMap& Map : Cloth->LodData[0].PointWeightMaps)
				{
					Maps.Add(MakeShared<FJsonValueString>(Map.Name.ToString()));
				}
			}
			Out->SetArrayField(TEXT("pointWeightMaps"), Maps);
			Out->SetArrayField(TEXT("lodMap"), MCPCloth::LodMapToJson(Cloth));
		}
	}
}

// ─── #2173 create_clothing_from_section ─────────────────────────────
TSharedPtr<FJsonValue> FAssetClothHandlers::CreateClothingFromSection(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	MCPReadParamsAhead(Params, {
		TEXT("skeletalMeshPath"), TEXT("lodIndex"), TEXT("sectionIndex"), TEXT("clothingAsset"),
		TEXT("physicsAssetPath"), TEXT("removeFromMesh"), TEXT("bind"),
	});
	FString MeshPath;
	if (auto Err = RequireString(Params, TEXT("skeletalMeshPath"), MeshPath)) return Err;
	int32 LodIndex = 0;
	if (auto Err = RequireNumber(Params, TEXT("lodIndex"), LodIndex)) return Err;
	int32 SectionIndex = 0;
	if (auto Err = RequireNumber(Params, TEXT("sectionIndex"), SectionIndex)) return Err;
	FString Name = OptionalString(Params, TEXT("clothingAsset"));
	const FString PhysicsAssetPath = OptionalString(Params, TEXT("physicsAssetPath"));
	const bool bRemoveFromMesh = OptionalBool(Params, TEXT("removeFromMesh"), false);
	const bool bBind = OptionalBool(Params, TEXT("bind"), false);

	if (bBind && bRemoveFromMesh)
	{
		return MCPError(TEXT("bind and removeFromMesh cannot both be true: removeFromMesh deletes the section the clothing would bind to. Bind it to another section with bind_cloth_to_section afterwards, or leave removeFromMesh false."));
	}

	USkeletalMesh* Mesh = LoadAssetByPath<USkeletalMesh>(MeshPath);
	if (!Mesh) return MCPError(FString::Printf(TEXT("SkeletalMesh not found: %s"), *MeshPath));
	if (MCPIsProtectedAssetPath(Mesh->GetPathName())) return MCPProtectedPathError(Mesh->GetPathName());
	if (auto Blocked = MCPAssetWriteBlockedError(Mesh, Mesh->GetPathName(), TEXT("create clothing data on this mesh"))) return Blocked;

	FString Error;
	FSkelMeshSection* Section = MCPCloth::FindClothSection(Mesh, LodIndex, SectionIndex, Error);
	if (!Section) return MCPError(Error);
	if (Section->bDisabled)
	{
		return MCPError(FString::Printf(TEXT("Section %d of LOD %d is disabled and has no geometry to build clothing from"), SectionIndex, LodIndex));
	}

	if (Name.IsEmpty()) Name = FString::Printf(TEXT("%s_Cloth_L%d_S%d"), *Mesh->GetName(), LodIndex, SectionIndex);
	{
		FText Reason;
		if (!FName(*Name).IsValidObjectName(Reason))
		{
			return MCPError(FString::Printf(TEXT("clothingAsset '%s' is not a valid object name: %s"), *Name, *Reason.ToString()));
		}
	}

	// The name is the natural key on this mesh: a second call returns the first one's asset.
	if (UClothingAssetBase* Existing = FindClothingAssetByName(Mesh, Name))
	{
		auto Result = MCPSuccess();
		MCPSetExisted(Result);
		Result->SetStringField(TEXT("skeletalMesh"), Mesh->GetPathName());
		DescribeClothingAsset(Existing, Result);
		Result->SetArrayField(TEXT("boundSections"), SectionPairsToJson(SectionsBoundTo(Mesh, Existing->GetAssetGuid())));
		if (bBind) Result->SetStringField(TEXT("note"), TEXT("The clothing asset already existed, so nothing was created or bound. Bind it with bind_cloth_to_section."));
		return MCPResult(Result);
	}

	if (Section->ClothingData.IsValid())
	{
		UClothingAssetBase* Driving = Mesh->GetClothingAsset(Section->ClothingData.AssetGuid);
		return MCPError(FString::Printf(
			TEXT("Section %d of LOD %d is bound to clothing asset '%s', so its geometry is driven by the simulation. Unbind it with unbind_cloth_from_section first, then create clothing data from it."),
			SectionIndex, LodIndex, Driving ? *Driving->GetName() : TEXT("(unknown)")));
	}

	UPhysicsAsset* PhysicsAsset = nullptr;
	if (!PhysicsAssetPath.IsEmpty())
	{
		PhysicsAsset = LoadAssetByPath<UPhysicsAsset>(PhysicsAssetPath);
		if (!PhysicsAsset) return MCPError(FString::Printf(TEXT("PhysicsAsset not found: %s"), *PhysicsAssetPath));
	}

	FClothingSystemEditorInterfaceModule& ClothingEditorModule =
		FModuleManager::LoadModuleChecked<FClothingSystemEditorInterfaceModule>(TEXT("ClothingSystemEditorInterface"));
	UClothingAssetFactoryBase* Factory = ClothingEditorModule.GetClothingAssetFactory();
	if (!Factory)
	{
		// The factory is a modular feature the Chaos Cloth editor module
		// registers; it loads with the skeletal mesh editor, which an agent
		// driving the bridge may never have opened.
		FModuleManager::Get().LoadModule(TEXT("ClothingSystemEditor"));
		FModuleManager::Get().LoadModule(TEXT("ChaosClothEditor"));
		Factory = ClothingEditorModule.GetClothingAssetFactory();
	}
	if (!Factory)
	{
		return MCPError(TEXT("No clothing asset factory is registered. The ClothingSystemEditor module provides it; enable the Chaos Cloth plugin and restart the editor."));
	}

	FSkeletalMeshClothBuildParams BuildParams;
	BuildParams.AssetName = Name;
	BuildParams.LodIndex = LodIndex;
	BuildParams.SourceSection = SectionIndex;
	BuildParams.bRemoveFromMesh = bRemoveFromMesh;
	if (PhysicsAsset) BuildParams.PhysicsAsset = PhysicsAsset;

	Mesh->Modify();
	UClothingAssetBase* NewAsset = Factory->CreateFromSkeletalMesh(Mesh, BuildParams);
	if (!NewAsset)
	{
		return MCPError(FString::Printf(
			TEXT("The clothing asset factory built nothing from section %d of LOD %d. The Output Log names the reason, usually a section with no triangles or one the factory cannot weld into a simulation mesh."),
			SectionIndex, LodIndex));
	}
	Mesh->AddClothingAsset(NewAsset);

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("skeletalMesh"), Mesh->GetPathName());
	Result->SetNumberField(TEXT("lodIndex"), LodIndex);
	Result->SetNumberField(TEXT("sectionIndex"), SectionIndex);
	Result->SetBoolField(TEXT("removedFromMesh"), bRemoveFromMesh);
	if (PhysicsAsset) Result->SetStringField(TEXT("physicsAsset"), PhysicsAsset->GetPathName());
	DescribeClothingAsset(NewAsset, Result);
	if (NewAsset->GetName() != Name)
	{
		Result->SetStringField(TEXT("nameNote"), FString::Printf(TEXT("'%s' was taken by another object under the mesh, so the factory named it '%s'."), *Name, *NewAsset->GetName()));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("skeletalMeshPath"), Mesh->GetPathName());
	Payload->SetStringField(TEXT("clothingAsset"), NewAsset->GetName());
	MCPSetRollback(Result, TEXT("remove_clothing_asset"), Payload);
	Result->SetBoolField(TEXT("rollbackLossy"), bRemoveFromMesh);
	if (bRemoveFromMesh)
	{
		Result->SetStringField(TEXT("rollbackNote"), TEXT("The rollback removes the clothing asset. The render section removeFromMesh deleted is not restored; reimport the mesh to get it back."));
	}

	if (bBind)
	{
		UClothingAssetCommon* Cloth = Cast<UClothingAssetCommon>(NewAsset);
		TSharedPtr<FJsonObject> Verify;
		FString BindError = Cloth ? FString() : FString::Printf(TEXT("The factory made a %s, which bind cannot drive"), *NewAsset->GetClass()->GetName());
		const bool bBound = Cloth && MCPCloth::BindVerified(Mesh, Cloth, LodIndex, SectionIndex, 0, nullptr, Verify, BindError);
		if (Verify.IsValid()) Result->SetObjectField(TEXT("verification"), Verify);
		Result->SetBoolField(TEXT("bound"), bBound);
		if (!bBound)
		{
			FString SaveReason;
			const bool bSaved = SaveAssetPackageChecked(Mesh, SaveReason);
			MCPNoteSaveOutcome(Result, Mesh->GetPathName(), bSaved, SaveReason);
			Result->SetBoolField(TEXT("success"), false);
			Result->SetStringField(TEXT("errorCode"), TEXT("cloth_bind_not_applied"));
			Result->SetStringField(TEXT("error"), FString::Printf(
				TEXT("Clothing asset '%s' was created, but binding it did not take: %s It stays on the mesh; bind it with bind_cloth_to_section, or remove it with remove_clothing_asset."),
				*NewAsset->GetName(), *BindError));
			return MCPResult(Result);
		}
		if (FSkelMeshSection* After = MCPCloth::FindClothSection(Mesh, LodIndex, SectionIndex, Error))
		{
			Result->SetObjectField(TEXT("section"), MCPCloth::DescribeClothSection(Mesh, *After));
		}
		Result->SetArrayField(TEXT("lodMap"), MCPCloth::LodMapToJson(Cloth));
	}

	FString SaveReason;
	const bool bSaved = SaveAssetPackageChecked(Mesh, SaveReason);
	MCPNoteSaveOutcome(Result, Mesh->GetPathName(), bSaved, SaveReason);
	return MCPResult(Result);
}

// ─── #2173 remove_clothing_asset ────────────────────────────────────
// Unbind a clothing asset from every section and take it off the mesh. The
// object moves to the transient package, so the name is free for a new one and
// the next save does not write it.
TSharedPtr<FJsonValue> FAssetClothHandlers::RemoveClothingAsset(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("skeletalMeshPath"), TEXT("clothingAsset") });
	FString MeshPath;
	if (auto Err = RequireString(Params, TEXT("skeletalMeshPath"), MeshPath)) return Err;
	FString Name;
	if (auto Err = RequireString(Params, TEXT("clothingAsset"), Name)) return Err;

	USkeletalMesh* Mesh = LoadAssetByPath<USkeletalMesh>(MeshPath);
	if (!Mesh) return MCPError(FString::Printf(TEXT("SkeletalMesh not found: %s"), *MeshPath));
	if (MCPIsProtectedAssetPath(Mesh->GetPathName())) return MCPProtectedPathError(Mesh->GetPathName());

	UClothingAssetBase* Asset = FindClothingAssetByName(Mesh, Name);
	if (!Asset)
	{
		auto Noop = MCPSuccess();
		MCPSetExisted(Noop);
		Noop->SetBoolField(TEXT("unchanged"), true);
		Noop->SetStringField(TEXT("skeletalMesh"), Mesh->GetPathName());
		Noop->SetStringField(TEXT("note"), FString::Printf(TEXT("The mesh has no clothing asset named '%s'; nothing to remove."), *Name));
		return MCPResult(Noop);
	}
	if (auto Blocked = MCPAssetWriteBlockedError(Mesh, Mesh->GetPathName(), TEXT("remove a clothing asset from this mesh"))) return Blocked;

	const TArray<TPair<int32, int32>> Bound = SectionsBoundTo(Mesh, Asset->GetAssetGuid());
	{
		Mesh->Modify();
		FScopedSkeletalMeshPostEditChange ScopedPostEditChange(Mesh);
		// Highest section first: on engines that rebuild the section list, an
		// earlier index stays valid while later ones are released.
		for (int32 Index = Bound.Num() - 1; Index >= 0; --Index)
		{
			MCPCloth::UnbindSection(Asset, Mesh, Bound[Index].Key, Bound[Index].Value);
		}
		Mesh->GetMeshClothingAssets().Remove(Asset);
	}
	const FName Parked = MakeUniqueObjectName(GetTransientPackage(), Asset->GetClass(), FName(*FString::Printf(TEXT("%s_Removed"), *Name)));
	Asset->Rename(*Parked.ToString(), GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);

	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("skeletalMesh"), Mesh->GetPathName());
	Result->SetStringField(TEXT("clothingAsset"), Name);
	Result->SetArrayField(TEXT("unboundSections"), SectionPairsToJson(Bound));
	Result->SetNumberField(TEXT("clothingAssetCount"), Mesh->GetMeshClothingAssets().Num());
	FString SaveReason;
	const bool bSaved = SaveAssetPackageChecked(Mesh, SaveReason);
	MCPNoteSaveOutcome(Result, Mesh->GetPathName(), bSaved, SaveReason);
	MCPSetNoRollback(Result, TEXT("The removed clothing asset's simulation mesh, configs and weight maps are not kept. Recreate it with create_clothing_from_section and rebind it with bind_cloth_to_section."));
	return MCPResult(Result);
}

void FAssetClothHandlers::RegisterHandlers(FMCPHandlerRegistry& Registry)
{
	FMCPHandlerRegistry::FCategoryScope CategoryScope(Registry, TEXT("asset"));
	using EType = EMCPParamType;

	Registry.RegisterHandler(TEXT("create_clothing_from_section"), &CreateClothingFromSection, {
		MCPParam::Required(TEXT("skeletalMeshPath"), EType::String, TEXT("SkeletalMesh asset path")).Alias(TEXT("assetPath")),
		MCPParam::Required(TEXT("lodIndex"), EType::Integer, TEXT("Mesh LOD holding the section")),
		MCPParam::Required(TEXT("sectionIndex"), EType::Integer, TEXT("Render section whose geometry becomes the simulation mesh")),
		MCPParam::Optional(TEXT("clothingAsset"), EType::String, TEXT("Name of the new clothing asset (default <Mesh>_Cloth_L<lod>_S<section>); an existing one of that name is returned unchanged")),
		MCPParam::Optional(TEXT("physicsAssetPath"), EType::String, TEXT("PhysicsAsset whose spheres and capsules become the cloth's collision")),
		MCPParam::Optional(TEXT("removeFromMesh"), EType::Boolean, TEXT("Delete the render section after building, for a low-poly section that drives another (default false)")).Default(false),
		MCPParam::Optional(TEXT("bind"), EType::Boolean, TEXT("Bind the new asset to the same section through the verified bind (default false)")).Default(false),
	});
	Registry.RegisterHandler(TEXT("remove_clothing_asset"), &RemoveClothingAsset, {
		MCPParam::Required(TEXT("skeletalMeshPath"), EType::String, TEXT("SkeletalMesh asset path")).Alias(TEXT("assetPath")),
		MCPParam::Required(TEXT("clothingAsset"), EType::String, TEXT("Clothing asset to unbind from every section and remove")),
	});
}
