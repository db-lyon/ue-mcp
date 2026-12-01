#pragma once

// Clothing helpers shared by the cloth handlers in AssetHandlers_Mesh.cpp and
// AssetHandlers_Cloth.cpp. They live in a header rather than in either file's
// anonymous namespace: the module is a unity build, and a file-local copy in
// two .cpp files is a redefinition once both land in one blob.

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HandlerEngineVersion.h"
#include "Engine/SkeletalMesh.h"
#include "ClothingAsset.h"
#include "ClothingAssetBase.h"
#include "Rendering/SkeletalMeshModel.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Engine/SkinnedAsset.h"
#include "SkinnedAssetCompiler.h"

namespace MCPCloth
{
	/** LODs a skinned asset has: a skeletal mesh, or a dataflow Chaos Cloth Asset. */
	inline int32 SkinnedAssetLodCount(const USkinnedAsset* Asset)
	{
		if (!Asset) return 0;
#if UE_MCP_HAS_5_5_API
		return Asset->GetLODNum();
#else
		const FSkeletalMeshRenderData* RenderData = Asset->GetResourceForRendering();
		return RenderData ? RenderData->LODRenderData.Num() : 0;
#endif
	}

	/**
	 * LODs a clothing asset of any class carries (#2170). UClothingAssetBase's
	 * own GetNumLods is deprecated from 5.7 and answers 0 for clothing made
	 * from a Chaos Cloth Asset, which is where the "0 clothing LODs" reports
	 * came from; from 5.8 that clothing names the asset its LODs come from.
	 */
	inline int32 ClothingLodCount(const UClothingAssetBase* Base)
	{
		if (!Base) return 0;
		if (const UClothingAssetCommon* Common = Cast<UClothingAssetCommon>(Base)) return Common->LodData.Num();
#if UE_MCP_HAS_5_8_API
		return SkinnedAssetLodCount(Base->GetSkinnedAssetDependency());
#else
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		return Base->GetNumLods();
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
#endif
	}

	/** The mesh's clothing asset by name, or its only one when Name is empty. */
	inline UClothingAssetCommon* FindMeshClothingAsset(USkeletalMesh* Mesh, const FString& Name, FString& OutError)
	{
		TArray<UClothingAssetCommon*> All;
		TArray<FString> Others;
		for (UClothingAssetBase* Base : Mesh->GetMeshClothingAssets())
		{
			if (UClothingAssetCommon* Cloth = Cast<UClothingAssetCommon>(Base)) All.Add(Cloth);
			else if (Base) Others.Add(FString::Printf(TEXT("%s (%s)"), *Base->GetName(), *Base->GetClass()->GetName()));
		}
		TArray<FString> Names;
		for (UClothingAssetCommon* Cloth : All)
		{
			if (!Name.IsEmpty() && Cloth->GetName() == Name) return Cloth;
			Names.Add(Cloth->GetName());
		}
		if (Name.IsEmpty() && All.Num() == 1) return All[0];
		OutError = All.Num() == 0
			? FString::Printf(TEXT("SkeletalMesh %s has no clothing assets"), *Mesh->GetPathName())
			: Name.IsEmpty()
				? FString::Printf(TEXT("SkeletalMesh has %d clothing assets; pass clothingAsset as one of [%s]"), All.Num(), *FString::Join(Names, TEXT(", ")))
				: FString::Printf(TEXT("Clothing asset '%s' not found; available: [%s]"), *Name, *FString::Join(Names, TEXT(", ")));
		if (Others.Num() > 0)
		{
			OutError += FString::Printf(TEXT(". The mesh also carries clothing this action cannot edit (not a UClothingAssetCommon): [%s]"), *FString::Join(Others, TEXT(", ")));
		}
		return nullptr;
	}

	/** The mesh's clothing asset of any class by name, or its only one when Name is empty: dataflow-backed clothing included (#2170). */
	inline UClothingAssetBase* FindMeshClothingAssetAny(USkeletalMesh* Mesh, const FString& Name, FString& OutError)
	{
		TArray<UClothingAssetBase*> All;
		TArray<FString> Names;
		for (UClothingAssetBase* Base : Mesh->GetMeshClothingAssets())
		{
			if (!Base) continue;
			if (!Name.IsEmpty() && Base->GetName() == Name) return Base;
			All.Add(Base);
			Names.Add(Base->GetName());
		}
		if (Name.IsEmpty() && All.Num() == 1) return All[0];
		OutError = All.Num() == 0
			? FString::Printf(TEXT("SkeletalMesh %s has no clothing assets"), *Mesh->GetPathName())
			: Name.IsEmpty()
				? FString::Printf(TEXT("SkeletalMesh has %d clothing assets; pass clothingAsset as one of [%s]"), All.Num(), *FString::Join(Names, TEXT(", ")))
				: FString::Printf(TEXT("Clothing asset '%s' not found; available: [%s]"), *Name, *FString::Join(Names, TEXT(", ")));
		return nullptr;
	}

	/** Validate lodIndex/sectionIndex against the imported model. */
	inline FSkelMeshSection* FindClothSection(USkeletalMesh* Mesh, int32 LodIndex, int32 SectionIndex, FString& OutError)
	{
		FSkeletalMeshModel* Model = Mesh->GetImportedModel();
		if (!Model || Model->LODModels.Num() == 0)
		{
			OutError = TEXT("SkeletalMesh has no imported model data");
			return nullptr;
		}
		if (LodIndex < 0 || LodIndex >= Model->LODModels.Num())
		{
			OutError = FString::Printf(TEXT("lodIndex %d out of range (0-%d)"), LodIndex, Model->LODModels.Num() - 1);
			return nullptr;
		}
		FSkeletalMeshLODModel& LodModel = Model->LODModels[LodIndex];
		if (SectionIndex < 0 || SectionIndex >= LodModel.Sections.Num())
		{
			OutError = FString::Printf(TEXT("sectionIndex %d out of range for LOD %d (0-%d)"), SectionIndex, LodIndex, LodModel.Sections.Num() - 1);
			return nullptr;
		}
		return &LodModel.Sections[SectionIndex];
	}

	inline TSharedPtr<FJsonObject> DescribeClothSection(USkeletalMesh* Mesh, const FSkelMeshSection& Section)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		const bool bBound = Section.ClothingData.IsValid();
		Obj->SetBoolField(TEXT("usesCloth"), bBound);
		UClothingAssetBase* Asset = bBound ? Mesh->GetClothingAsset(Section.ClothingData.AssetGuid) : nullptr;
		if (Asset) Obj->SetStringField(TEXT("clothingAsset"), Asset->GetName());
		else Obj->SetField(TEXT("clothingAsset"), MakeShared<FJsonValueNull>());
		if (bBound) Obj->SetNumberField(TEXT("assetLodIndex"), Section.ClothingData.AssetLodIndex);
		Obj->SetNumberField(TEXT("renderVertexCount"), Section.NumVertices);
#if UE_MCP_HAS_5_5_API
		// The mesh-to-mesh data the engine computes at bind time: one entry per
		// render vertex the simulation mesh drives (#2179, the proxy route).
		if (bBound) Obj->SetNumberField(TEXT("clothMappingVertexCount"), Section.ClothMappingDataLODs.Num() > 0 ? Section.ClothMappingDataLODs[0].Num() : 0);
#endif
		return Obj;
	}

	/** LodMap[meshLod] = clothing LOD, or -1 for a mesh LOD the asset is not bound on. */
	inline TArray<TSharedPtr<FJsonValue>> LodMapToJson(const UClothingAssetCommon* Cloth)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		for (int32 Entry : Cloth->LodMap) Out.Add(MakeShared<FJsonValueNumber>(Entry));
		return Out;
	}

	/** Whether any section of the mesh LOD names the clothing asset. */
	inline bool AnySectionBoundTo(USkeletalMesh* Mesh, int32 LodIndex, const FGuid& AssetGuid)
	{
		const FSkeletalMeshModel* Model = Mesh->GetImportedModel();
		if (!Model || !Model->LODModels.IsValidIndex(LodIndex)) return false;
		for (const FSkelMeshSection& Section : Model->LODModels[LodIndex].Sections)
		{
			if (Section.ClothingData.IsValid() && Section.ClothingData.AssetGuid == AssetGuid) return true;
		}
		return false;
	}

	/**
	 * Copy every section's clothing binding of one LOD into the LOD's user
	 * section data (#2169). The engine's bind and unbind write the section, but
	 * the rebuild PostEditChange runs regenerates the sections from the user
	 * section data, so a binding only there is lost: the bind reported success
	 * and the section read back unbound. The skeletal mesh editor writes both.
	 */
	inline void SyncUserSectionClothing(USkeletalMesh* Mesh, int32 LodIndex)
	{
		FSkeletalMeshModel* Model = Mesh->GetImportedModel();
		if (!Model || !Model->LODModels.IsValidIndex(LodIndex)) return;
		FSkeletalMeshLODModel& LodModel = Model->LODModels[LodIndex];
		for (const FSkelMeshSection& Section : LodModel.Sections)
		{
			// A bone-chunked section shares its parent's user data.
			if (Section.ChunkedParentSectionIndex != INDEX_NONE || Section.OriginalDataSectionIndex == INDEX_NONE) continue;
			FSkelMeshSourceSectionUserData& User = FSkelMeshSourceSectionUserData::GetSourceSectionUserData(LodModel.UserSectionsData, Section);
			User.CorrespondClothAssetIndex = Section.CorrespondClothAssetIndex;
			User.ClothingData = Section.ClothingData;
		}
	}

	inline void UnbindSection(UClothingAssetBase* Asset, USkeletalMesh* Mesh, int32 LodIndex, int32 SectionIndex)
	{
#if UE_MCP_HAS_5_8_API
		Asset->UnbindFromSkeletalMesh(Mesh, LodIndex, SectionIndex);
#else
		Asset->UnbindFromSkeletalMesh(Mesh, LodIndex);
#endif
		SyncUserSectionClothing(Mesh, LodIndex);
	}

	/**
	 * Bind Cloth to one render section and check that it took (#2169). The
	 * sequence is the one that binds reliably: unbind whatever the section held,
	 * clear a stale LodMap entry (the mesh LOD mapped to a clothing LOD while no
	 * section of it names the asset, which makes the engine refuse or skip the
	 * bind), then bind. The section is read back afterwards: success means it
	 * names Cloth at AssetLodIndex. Returns false with OutError and OutDetail
	 * describing what the section and the asset's LodMap hold instead.
	 */
	inline bool BindVerified(
		USkeletalMesh* Mesh,
		UClothingAssetBase* Cloth,
		int32 LodIndex,
		int32 SectionIndex,
		int32 AssetLodIndex,
		UClothingAssetBase* PreviousAsset,
		TSharedPtr<FJsonObject>& OutDetail,
		FString& OutError)
	{
		OutDetail = MakeShared<FJsonObject>();
		// LodMap belongs to UClothingAssetCommon; dataflow-backed clothing has none.
		UClothingAssetCommon* Common = Cast<UClothingAssetCommon>(Cloth);
		bool bEngineBound = false;
		int32 StaleLodMapEntry = INDEX_NONE;
		{
			Mesh->Modify();
			Cloth->Modify();
			FScopedSkeletalMeshPostEditChange ScopedPostEditChange(Mesh);
			if (PreviousAsset) UnbindSection(PreviousAsset, Mesh, LodIndex, SectionIndex);
			if (Common && Common->LodMap.IsValidIndex(LodIndex) && Common->LodMap[LodIndex] != INDEX_NONE
				&& !AnySectionBoundTo(Mesh, LodIndex, Cloth->GetAssetGuid()))
			{
				StaleLodMapEntry = Common->LodMap[LodIndex];
				Common->LodMap[LodIndex] = INDEX_NONE;
			}
			bEngineBound = Cloth->BindToSkeletalMesh(Mesh, LodIndex, SectionIndex, AssetLodIndex);
			FString ImmediateError;
			if (FSkelMeshSection* Immediate = FindClothSection(Mesh, LodIndex, SectionIndex, ImmediateError))
			{
				OutDetail->SetBoolField(TEXT("sectionBoundBeforeRebuild"), Immediate->ClothingData.IsValid());
			}
			if (bEngineBound) SyncUserSectionClothing(Mesh, LodIndex);
		}
		// The rebuild PostEditChange starts can run as an async compile; read the
		// result, not the model as it was before the build.
		{
			USkinnedAsset* const Assets[] = { Mesh };
			FSkinnedAssetCompilingManager::Get().FinishCompilation(Assets);
		}
		{
			FString AfterError;
			if (FSkelMeshSection* After = FindClothSection(Mesh, LodIndex, SectionIndex, AfterError))
			{
				const FSkelMeshSourceSectionUserData* User = Mesh->GetImportedModel()->LODModels[LodIndex].UserSectionsData.Find(After->OriginalDataSectionIndex);
				OutDetail->SetBoolField(TEXT("userSectionBound"), User && User->ClothingData.IsValid());
			}
		}

		OutDetail->SetBoolField(TEXT("engineReturned"), bEngineBound);
		OutDetail->SetBoolField(TEXT("lodMapReset"), StaleLodMapEntry != INDEX_NONE);
		if (StaleLodMapEntry != INDEX_NONE) OutDetail->SetNumberField(TEXT("staleLodMapEntry"), StaleLodMapEntry);
		if (Common) OutDetail->SetArrayField(TEXT("lodMap"), LodMapToJson(Common));

		// Sections are re-read: binding can rebuild the LOD's section array.
		FString Error;
		FSkelMeshSection* Section = FindClothSection(Mesh, LodIndex, SectionIndex, Error);
		if (!Section)
		{
			OutError = FString::Printf(TEXT("After binding '%s', section %d of LOD %d could not be read back: %s"), *Cloth->GetName(), SectionIndex, LodIndex, *Error);
			return false;
		}
		TSharedPtr<FJsonObject> Found = DescribeClothSection(Mesh, *Section);
		OutDetail->SetObjectField(TEXT("section"), Found);
		const bool bVerified = Section->ClothingData.IsValid()
			&& Section->ClothingData.AssetGuid == Cloth->GetAssetGuid()
			&& Section->ClothingData.AssetLodIndex == AssetLodIndex;
		OutDetail->SetBoolField(TEXT("verified"), bVerified);
		if (bVerified) return true;

		UClothingAssetBase* BoundNow = Section->ClothingData.IsValid() ? Mesh->GetClothingAsset(Section->ClothingData.AssetGuid) : nullptr;
		FString LodMapText;
		if (Common)
		{
			for (int32 Entry : Common->LodMap) LodMapText += (LodMapText.IsEmpty() ? TEXT("") : TEXT(",")) + FString::FromInt(Entry);
			LodMapText = FString::Printf(TEXT("LodMap=(%s)"), *LodMapText);
		}
		else
		{
			LodMapText = FString::Printf(TEXT("%d LODs (dataflow clothing binds clothing LOD = mesh LOD)"), ClothingLodCount(Cloth));
		}
		OutError = FString::Printf(
			TEXT("Binding '%s' to LOD %d section %d (asset LOD %d) did not take: the section reads usesCloth=%s, clothingAsset=%s, and '%s' has %s. The engine bind returned %s.%s%s"),
			*Cloth->GetName(), LodIndex, SectionIndex, AssetLodIndex,
			Section->ClothingData.IsValid() ? TEXT("true") : TEXT("false"),
			BoundNow ? *BoundNow->GetName() : TEXT("none"),
			*Cloth->GetName(), *LodMapText,
			bEngineBound ? TEXT("true") : TEXT("false (the Output Log names the reason, usually a mesh and cloth vertex mismatch)"),
			StaleLodMapEntry != INDEX_NONE ? *FString::Printf(TEXT(" A stale LodMap entry (%d) was cleared before the bind."), StaleLodMapEntry) : TEXT(""),
			PreviousAsset ? TEXT(" The section's previous clothing asset was already unbound.") : TEXT(""));
		return false;
	}
}
