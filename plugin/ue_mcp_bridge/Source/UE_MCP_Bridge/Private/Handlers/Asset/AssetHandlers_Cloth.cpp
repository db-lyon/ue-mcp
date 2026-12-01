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
#include "Engine/SkeletalMeshSocket.h"
#include "ReferenceSkeleton.h"
#include "ClothPhysicalMeshData.h"
#include "ClothVertBoneData.h"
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
		Out->SetNumberField(TEXT("lodCount"), MCPCloth::ClothingLodCount(Base));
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

// ─── #2174 weight map helpers ───────────────────────────────────────
namespace
{
	/** One point weight map target: its enum value, its name and the values it accepts. */
	struct FClothWeightTarget
	{
		uint8 Value = 0;
		FString Name;
		double Min = 0.0;
		double Max = 1.0;
	};

	/** The targets the simulation lists: Chaos Cloth's own enum when its plugin is loaded, the common set otherwise. */
	const UEnum* ClothWeightTargetEnum()
	{
		if (const UEnum* Chaos = FindObject<UEnum>(nullptr, TEXT("/Script/ChaosCloth.EChaosWeightMapTarget"))) return Chaos;
		return StaticEnum<EWeightMapTargetCommon>();
	}

	/** Distances (MaxDistance, BackstopRadius) are centimetres from zero up, BackstopDistance may be negative, and every other map is a 0-1 blend between a config's low and high values. */
	void ClothWeightRange(const FString& Name, double& OutMin, double& OutMax)
	{
		OutMin = 0.0;
		OutMax = 1.0;
		if (Name == TEXT("MaxDistance") || Name == TEXT("BackstopRadius"))
		{
			OutMax = TNumericLimits<float>::Max();
		}
		else if (Name == TEXT("BackstopDistance"))
		{
			OutMin = -TNumericLimits<float>::Max();
			OutMax = TNumericLimits<float>::Max();
		}
	}

	bool ResolveClothWeightTarget(const FString& Requested, FClothWeightTarget& Out, FString& OutError)
	{
		const UEnum* Enum = ClothWeightTargetEnum();
		const FString Wanted = Requested.Replace(TEXT(" "), TEXT(""));
		TArray<FString> Valid;
		for (int32 Index = 0; Enum && Index < Enum->NumEnums(); ++Index)
		{
			if (Enum->HasMetaData(TEXT("Hidden"), Index)) continue;
			const FString Name = Enum->GetNameStringByIndex(Index);
			const int64 Value = Enum->GetValueByIndex(Index);
			if (Value <= 0 || Value > 255 || Name == TEXT("None") || Name.Contains(TEXT("_DEPRECATED"))
				|| Name.EndsWith(TEXT("MAX")) || Name == TEXT("FirstUserTarget") || Name == TEXT("LastUserTarget"))
			{
				continue;
			}
			Valid.Add(Name);
			if (Wanted.Equals(Name, ESearchCase::IgnoreCase) || Wanted.Equals(Name + TEXT("s"), ESearchCase::IgnoreCase))
			{
				Out.Value = static_cast<uint8>(Value);
				Out.Name = Name;
				ClothWeightRange(Name, Out.Min, Out.Max);
				return true;
			}
		}
		OutError = FString::Printf(TEXT("Unknown cloth weight map '%s'. Valid maps: %s"), *Requested, *FString::Join(Valid, TEXT(", ")));
		return false;
	}

	/** The mesh, clothing asset, asset LOD and target a weight map action addresses. */
	struct FClothWeightContext
	{
		USkeletalMesh* Mesh = nullptr;
		UClothingAssetCommon* Cloth = nullptr;
		int32 AssetLod = 0;
		FClothWeightTarget Target;
	};

	TSharedPtr<FJsonValue> ResolveClothWeightContext(const TSharedPtr<FJsonObject>& Params, FClothWeightContext& Out)
	{
		FString MeshPath;
		if (auto Err = RequireString(Params, TEXT("skeletalMeshPath"), MeshPath)) return Err;
		FString MapName;
		if (auto Err = RequireString(Params, TEXT("mapName"), MapName)) return Err;
		const FString ClothName = OptionalString(Params, TEXT("clothingAsset"));
		Out.AssetLod = OptionalInt(Params, TEXT("assetLodIndex"), 0);

		Out.Mesh = LoadAssetByPath<USkeletalMesh>(MeshPath);
		if (!Out.Mesh) return MCPError(FString::Printf(TEXT("SkeletalMesh not found: %s"), *MeshPath));
		FString Error;
		Out.Cloth = MCPCloth::FindMeshClothingAsset(Out.Mesh, ClothName, Error);
		if (!Out.Cloth) return MCPError(Error);
		if (!Out.Cloth->LodData.IsValidIndex(Out.AssetLod))
		{
			return MCPError(FString::Printf(TEXT("assetLodIndex %d out of range for '%s' (%d LODs)"), Out.AssetLod, *Out.Cloth->GetName(), Out.Cloth->LodData.Num()));
		}
		if (!ResolveClothWeightTarget(MapName, Out.Target, Error)) return MCPError(Error);
		return nullptr;
	}

	/** The painting mask for a target: the enabled one, else the first disabled one. */
	FPointWeightMap* FindTargetMask(FClothLODDataCommon& Lod, uint8 Target)
	{
		FPointWeightMap* Disabled = nullptr;
		for (FPointWeightMap& Map : Lod.PointWeightMaps)
		{
			if (Map.CurrentTarget != Target) continue;
			if (Map.bEnabled) return &Map;
			if (!Disabled) Disabled = &Map;
		}
		return Disabled;
	}

	/** A bone's reference-pose transform in component space. */
	FTransform RefBoneComponentTransform(const FReferenceSkeleton& Ref, int32 BoneIndex)
	{
		FTransform Out = FTransform::Identity;
		for (int32 Bone = BoneIndex; Bone != INDEX_NONE; Bone = Ref.GetParentIndex(Bone))
		{
			Out = Out * Ref.GetRefBonePose()[Bone];
		}
		return Out;
	}

	bool ReadVector3(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key, FVector& Out, FString& OutError)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Obj->TryGetArrayField(Key, Arr)) return false;
		if (Arr->Num() != 3)
		{
			OutError = FString::Printf(TEXT("'%s' must be [x, y, z]"), Key);
			return false;
		}
		Out = FVector((*Arr)[0]->AsNumber(), (*Arr)[1]->AsNumber(), (*Arr)[2]->AsNumber());
		return true;
	}

	/** One region of a set_cloth_weight_map call. Its selectors combine: a vertex must meet every one given. */
	struct FClothWeightRegion
	{
		double Value = 0.0;
		double Falloff = 0.0;
		TSet<FName> Bones;
		double MinWeight = 0.5;
		int32 Axis = INDEX_NONE;
		TOptional<double> Above;
		TOptional<double> Below;
		TOptional<FBox> Box;
		TOptional<FVector> Center;
		double Radius = 0.0;
	};

	bool ParseClothWeightRegion(const TSharedPtr<FJsonObject>& Obj, int32 Index, USkeletalMesh* Mesh, FClothWeightRegion& Out, FString& OutError)
	{
		const FString Where = FString::Printf(TEXT("regions[%d]"), Index);
		if (!Obj->TryGetNumberField(TEXT("value"), Out.Value))
		{
			OutError = Where + TEXT(" needs a numeric value");
			return false;
		}
		Obj->TryGetNumberField(TEXT("falloff"), Out.Falloff);
		if (Out.Falloff < 0.0)
		{
			OutError = Where + TEXT(".falloff must be 0 or more");
			return false;
		}
		bool bAnySelector = false;
		const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();

		const TArray<TSharedPtr<FJsonValue>>* Bones = nullptr;
		if (Obj->TryGetArrayField(TEXT("bones"), Bones) && Bones->Num() > 0)
		{
			TArray<FString> Missing;
			for (const TSharedPtr<FJsonValue>& Bone : *Bones)
			{
				const FName BoneName(*Bone->AsString());
				if (Ref.FindBoneIndex(BoneName) == INDEX_NONE) Missing.Add(Bone->AsString());
				Out.Bones.Add(BoneName);
			}
			if (Missing.Num() > 0)
			{
				OutError = FString::Printf(TEXT("%s.bones names bones the mesh does not have: %s. asset(list_skeleton_bones) lists them."), *Where, *FString::Join(Missing, TEXT(", ")));
				return false;
			}
			Obj->TryGetNumberField(TEXT("minWeight"), Out.MinWeight);
			bAnySelector = true;
		}

		FString AxisName;
		if (Obj->TryGetStringField(TEXT("axis"), AxisName))
		{
			Out.Axis = AxisName.Equals(TEXT("x"), ESearchCase::IgnoreCase) ? 0
				: AxisName.Equals(TEXT("y"), ESearchCase::IgnoreCase) ? 1
				: AxisName.Equals(TEXT("z"), ESearchCase::IgnoreCase) ? 2 : INDEX_NONE;
			if (Out.Axis == INDEX_NONE)
			{
				OutError = Where + TEXT(".axis must be x, y or z");
				return false;
			}
			double Threshold = 0.0;
			if (Obj->TryGetNumberField(TEXT("above"), Threshold)) Out.Above = Threshold;
			if (Obj->TryGetNumberField(TEXT("below"), Threshold)) Out.Below = Threshold;
			if (!Out.Above.IsSet() && !Out.Below.IsSet())
			{
				OutError = Where + TEXT(".axis needs above, below or both");
				return false;
			}
			bAnySelector = true;
		}

		FVector BoxMin, BoxMax;
		const bool bMin = ReadVector3(Obj, TEXT("boxMin"), BoxMin, OutError);
		const bool bMax = ReadVector3(Obj, TEXT("boxMax"), BoxMax, OutError);
		if (!OutError.IsEmpty()) { OutError = Where + TEXT(".") + OutError; return false; }
		if (bMin != bMax)
		{
			OutError = Where + TEXT(" needs both boxMin and boxMax");
			return false;
		}
		if (bMin)
		{
			Out.Box = FBox(BoxMin.ComponentMin(BoxMax), BoxMin.ComponentMax(BoxMax));
			bAnySelector = true;
		}

		FVector Center;
		FString NearBone, NearSocket;
		const bool bCenter = ReadVector3(Obj, TEXT("center"), Center, OutError);
		if (!OutError.IsEmpty()) { OutError = Where + TEXT(".") + OutError; return false; }
		Obj->TryGetStringField(TEXT("nearBone"), NearBone);
		Obj->TryGetStringField(TEXT("nearSocket"), NearSocket);
		const int32 CenterCount = (bCenter ? 1 : 0) + (NearBone.IsEmpty() ? 0 : 1) + (NearSocket.IsEmpty() ? 0 : 1);
		if (CenterCount > 1)
		{
			OutError = Where + TEXT(" takes one of center, nearBone or nearSocket");
			return false;
		}
		if (CenterCount == 1)
		{
			if (!Obj->TryGetNumberField(TEXT("radius"), Out.Radius) || Out.Radius < 0.0)
			{
				OutError = Where + TEXT(" needs a radius of 0 or more with center, nearBone or nearSocket");
				return false;
			}
			if (!NearBone.IsEmpty())
			{
				const int32 BoneIndex = Ref.FindBoneIndex(FName(*NearBone));
				if (BoneIndex == INDEX_NONE)
				{
					OutError = FString::Printf(TEXT("%s.nearBone '%s' is not a bone of the mesh"), *Where, *NearBone);
					return false;
				}
				Center = RefBoneComponentTransform(Ref, BoneIndex).GetLocation();
			}
			else if (!NearSocket.IsEmpty())
			{
				const USkeletalMeshSocket* Socket = Mesh->FindSocket(FName(*NearSocket));
				const int32 BoneIndex = Socket ? Ref.FindBoneIndex(Socket->BoneName) : INDEX_NONE;
				if (BoneIndex == INDEX_NONE)
				{
					OutError = FString::Printf(TEXT("%s.nearSocket '%s' is not a socket of the mesh"), *Where, *NearSocket);
					return false;
				}
				Center = RefBoneComponentTransform(Ref, BoneIndex).TransformPosition(Socket->RelativeLocation);
			}
			Out.Center = Center;
			bAnySelector = true;
		}

		if (!bAnySelector)
		{
			OutError = Where + TEXT(" selects nothing: give bones, axis with above/below, boxMin/boxMax, or center/nearBone/nearSocket with radius. Use fill to set every vertex");
			return false;
		}
		return true;
	}

	/** How much of the region's value a vertex takes: 1 inside, a linear ramp over falloff outside, 0 beyond it. */
	double ClothWeightRegionMembership(
		const FClothWeightRegion& Region, const FVector& Position, const FClothVertBoneData* BoneData, const TArray<FName>& UsedBoneNames)
	{
		auto Ramp = [&Region](double Outside)
		{
			if (Outside <= 0.0) return 1.0;
			return Region.Falloff > 0.0 ? FMath::Clamp(1.0 - Outside / Region.Falloff, 0.0, 1.0) : 0.0;
		};
		double Weight = 1.0;
		if (Region.Bones.Num() > 0)
		{
			double Sum = 0.0;
			if (BoneData)
			{
				const int32 Count = FMath::Clamp(BoneData->NumInfluences, 0, (int32)FClothVertBoneData::MaxTotalInfluences);
				for (int32 Influence = 0; Influence < Count; ++Influence)
				{
					const int32 BoneIndex = BoneData->BoneIndices[Influence];
					if (UsedBoneNames.IsValidIndex(BoneIndex) && Region.Bones.Contains(UsedBoneNames[BoneIndex]))
					{
						Sum += BoneData->BoneWeights[Influence];
					}
				}
			}
			if (Sum < Region.MinWeight) return 0.0;
		}
		if (Region.Axis != INDEX_NONE)
		{
			const double Coordinate = Position[Region.Axis];
			if (Region.Above.IsSet()) Weight *= Ramp(Region.Above.GetValue() - Coordinate);
			if (Region.Below.IsSet()) Weight *= Ramp(Coordinate - Region.Below.GetValue());
		}
		if (Region.Box.IsSet()) Weight *= Ramp(FMath::Sqrt(Region.Box->ComputeSquaredDistanceToPoint(Position)));
		if (Region.Center.IsSet()) Weight *= Ramp(FVector::Dist(Position, Region.Center.GetValue()) - Region.Radius);
		return Weight;
	}

	bool ClothWeightInRange(const FClothWeightTarget& Target, double Value)
	{
		return FMath::IsFinite(Value) && Value >= Target.Min && Value <= Target.Max;
	}

	FString ClothWeightRangeText(const FClothWeightTarget& Target)
	{
		if (Target.Min < -1.0e30) return TEXT("any finite number");
		if (Target.Max > 1.0e30) return FString::Printf(TEXT("%g or more"), Target.Min);
		return FString::Printf(TEXT("%g to %g"), Target.Min, Target.Max);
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
		return MCPError(TEXT("bind and removeFromMesh cannot both be true: removeFromMesh disables the section the clothing would bind to. Bind it to another section with bind_cloth_to_section afterwards, or leave removeFromMesh false."));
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
		Result->SetStringField(TEXT("rollbackNote"), TEXT("The rollback removes the clothing asset. The source section removeFromMesh disabled stays disabled, and the engine's rebuild can drop that section from lower LODs; reimport the mesh to restore them."));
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

// ─── #2174 set_cloth_weight_map ─────────────────────────────────────
// Write one point weight map the way painting does: the value goes into the
// clothing asset's mask for the target, ApplyParameterMasks pushes the masks
// into the simulation mesh, and the simulation mesh's map is read back.
TSharedPtr<FJsonValue> FAssetClothHandlers::SetClothWeightMap(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	MCPReadParamsAhead(Params, {
		TEXT("skeletalMeshPath"), TEXT("clothingAsset"), TEXT("assetLodIndex"), TEXT("mapName"),
		TEXT("fill"), TEXT("weights"), TEXT("vertexWeights"), TEXT("regions"),
	});
	FClothWeightContext Ctx;
	if (auto Err = ResolveClothWeightContext(Params, Ctx)) return Err;
	double Fill = 0.0;
	const bool bFill = TryGetNumberParam(Params, TEXT("fill"), Fill);
	const TArray<TSharedPtr<FJsonValue>>* Weights = nullptr;
	const bool bWeights = TryGetArrayParam(Params, TEXT("weights"), Weights);
	const TArray<TSharedPtr<FJsonValue>>* VertexWeights = nullptr;
	const bool bVertexWeights = TryGetArrayParam(Params, TEXT("vertexWeights"), VertexWeights);
	const TArray<TSharedPtr<FJsonValue>>* RegionsJson = nullptr;
	const bool bRegions = TryGetArrayParam(Params, TEXT("regions"), RegionsJson);
	if (!bFill && !bWeights && !bVertexWeights && !bRegions)
	{
		return MCPError(TEXT("Pass at least one of fill, weights, vertexWeights or regions. They apply in that order, so fill then regions sets a base value and overrides parts of it."));
	}

	USkeletalMesh* Mesh = Ctx.Mesh;
	UClothingAssetCommon* Cloth = Ctx.Cloth;
	const FClothWeightTarget& Target = Ctx.Target;
	if (MCPIsProtectedAssetPath(Mesh->GetPathName())) return MCPProtectedPathError(Mesh->GetPathName());
	FClothLODDataCommon& Lod = Cloth->LodData[Ctx.AssetLod];
	const int32 NumVerts = Lod.PhysicalMeshData.Vertices.Num();
	if (NumVerts == 0)
	{
		return MCPError(FString::Printf(TEXT("LOD %d of '%s' has no simulation vertices to weight"), Ctx.AssetLod, *Cloth->GetName()));
	}
	const FString Range = ClothWeightRangeText(Target);

	// Everything is validated before the first write.
	if (bFill && !ClothWeightInRange(Target, Fill))
	{
		return MCPError(FString::Printf(TEXT("fill %g is out of range for %s (%s)"), Fill, *Target.Name, *Range));
	}
	if (bWeights)
	{
		if (Weights->Num() != NumVerts)
		{
			return MCPError(FString::Printf(TEXT("weights has %d values; LOD %d of '%s' has %d simulation vertices. Use vertexWeights to set some of them."), Weights->Num(), Ctx.AssetLod, *Cloth->GetName(), NumVerts));
		}
		for (int32 Index = 0; Index < NumVerts; ++Index)
		{
			double Value = 0.0;
			if (!(*Weights)[Index]->TryGetNumber(Value) || !ClothWeightInRange(Target, Value))
			{
				return MCPError(FString::Printf(TEXT("weights[%d] is not a number in range for %s (%s)"), Index, *Target.Name, *Range));
			}
		}
	}
	TArray<TPair<int32, float>> Explicit;
	if (bVertexWeights)
	{
		for (int32 Entry = 0; Entry < VertexWeights->Num(); ++Entry)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			double Index = -1.0, Value = 0.0;
			if (!(*VertexWeights)[Entry]->TryGetObject(Obj) || !(*Obj)->TryGetNumberField(TEXT("index"), Index) || !(*Obj)->TryGetNumberField(TEXT("value"), Value))
			{
				return MCPError(FString::Printf(TEXT("vertexWeights[%d] must be {index, value}"), Entry));
			}
			const int32 Vertex = static_cast<int32>(Index);
			if (Vertex < 0 || Vertex >= NumVerts || Vertex != Index)
			{
				return MCPError(FString::Printf(TEXT("vertexWeights[%d].index %g is not a vertex of LOD %d (0-%d)"), Entry, Index, Ctx.AssetLod, NumVerts - 1));
			}
			if (!ClothWeightInRange(Target, Value))
			{
				return MCPError(FString::Printf(TEXT("vertexWeights[%d].value %g is out of range for %s (%s)"), Entry, Value, *Target.Name, *Range));
			}
			Explicit.Emplace(Vertex, static_cast<float>(Value));
		}
	}
	TArray<FClothWeightRegion> Regions;
	if (bRegions)
	{
		for (int32 Entry = 0; Entry < RegionsJson->Num(); ++Entry)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			if (!(*RegionsJson)[Entry]->TryGetObject(Obj))
			{
				return MCPError(FString::Printf(TEXT("regions[%d] must be an object"), Entry));
			}
			FClothWeightRegion Region;
			FString Error;
			if (!ParseClothWeightRegion(*Obj, Entry, Mesh, Region, Error)) return MCPError(Error);
			if (!ClothWeightInRange(Target, Region.Value))
			{
				return MCPError(FString::Printf(TEXT("regions[%d].value %g is out of range for %s (%s)"), Entry, Region.Value, *Target.Name, *Range));
			}
			Regions.Add(MoveTemp(Region));
		}
	}
	if (auto Blocked = MCPAssetWriteBlockedError(Mesh, Mesh->GetPathName(), TEXT("write a cloth weight map on this mesh"))) return Blocked;

	// The values the map holds now: the painting mask when there is one, else
	// the simulation mesh's own map, padded or cut to the vertex count.
	FPointWeightMap* Mask = FindTargetMask(Lod, Target.Value);
	TArray<float> Previous;
	if (Mask) Previous = Mask->Values;
	else if (const FPointWeightMap* Simulated = Lod.PhysicalMeshData.WeightMaps.Find(static_cast<uint32>(Target.Value))) Previous = Simulated->Values;
	Previous.SetNumZeroed(NumVerts);

	TArray<float> Next = Previous;
	if (bFill)
	{
		for (float& Value : Next) Value = static_cast<float>(Fill);
	}
	if (bWeights)
	{
		for (int32 Index = 0; Index < NumVerts; ++Index) Next[Index] = static_cast<float>((*Weights)[Index]->AsNumber());
	}
	for (const TPair<int32, float>& Pair : Explicit) Next[Pair.Key] = Pair.Value;
	TArray<TSharedPtr<FJsonValue>> RegionCounts;
	for (const FClothWeightRegion& Region : Regions)
	{
		int32 Touched = 0;
		for (int32 Index = 0; Index < NumVerts; ++Index)
		{
			const FClothVertBoneData* BoneData = Lod.PhysicalMeshData.BoneData.IsValidIndex(Index) ? &Lod.PhysicalMeshData.BoneData[Index] : nullptr;
			const double Membership = ClothWeightRegionMembership(Region, FVector(Lod.PhysicalMeshData.Vertices[Index]), BoneData, Cloth->UsedBoneNames);
			if (Membership <= 0.0) continue;
			Next[Index] = FMath::Lerp(Next[Index], static_cast<float>(Region.Value), static_cast<float>(Membership));
			++Touched;
		}
		RegionCounts.Add(MakeShared<FJsonValueNumber>(Touched));
	}
	int32 Changed = 0;
	for (int32 Index = 0; Index < NumVerts; ++Index)
	{
		if (!FMath::IsNearlyEqual(Next[Index], Previous[Index], 1.0e-6f)) ++Changed;
	}

	Cloth->Modify();
	bool bCreatedMask = false;
	if (!Mask)
	{
		Mask = &Lod.PointWeightMaps.AddDefaulted_GetRef();
		Mask->Name = FName(*Target.Name);
		Mask->CurrentTarget = Target.Value;
		bCreatedMask = true;
	}
	Mask->Values = Next;
	Mask->bEnabled = true;
	// One enabled mask per target: a second would overwrite this one when the masks are pushed.
	TArray<TSharedPtr<FJsonValue>> Disabled;
	for (FPointWeightMap& Other : Lod.PointWeightMaps)
	{
		if (&Other != Mask && Other.CurrentTarget == Target.Value && Other.bEnabled)
		{
			Other.bEnabled = false;
			Disabled.Add(MakeShared<FJsonValueString>(Other.Name.ToString()));
		}
	}
	Cloth->ApplyParameterMasks();

	// Read back what the simulation will use.
	const FPointWeightMap* Simulated = Lod.PhysicalMeshData.WeightMaps.Find(static_cast<uint32>(Target.Value));
	int32 Mismatched = 0;
	float MinValue = TNumericLimits<float>::Max(), MaxValue = -TNumericLimits<float>::Max();
	if (Simulated && Simulated->Values.Num() == NumVerts)
	{
		for (int32 Index = 0; Index < NumVerts; ++Index)
		{
			const float Value = Simulated->Values[Index];
			MinValue = FMath::Min(MinValue, Value);
			MaxValue = FMath::Max(MaxValue, Value);
			if (!FMath::IsNearlyEqual(Value, Next[Index], 1.0e-4f)) ++Mismatched;
		}
	}
	if (!Simulated || Simulated->Values.Num() != NumVerts || Mismatched > 0)
	{
		TSharedPtr<FJsonObject> Err = MCPErrorObject(FString::Printf(
			TEXT("The %s mask on '%s' was written, but the simulation mesh does not carry it: %s. The mask stays edited and unsaved; call again, or check the clothing asset in the skeletal mesh editor."),
			*Target.Name, *Cloth->GetName(),
			!Simulated ? TEXT("it has no map for that target")
				: Simulated->Values.Num() != NumVerts ? *FString::Printf(TEXT("its map has %d values for %d vertices"), Simulated->Values.Num(), NumVerts)
				: *FString::Printf(TEXT("%d values differ from what was written"), Mismatched)));
		Err->SetStringField(TEXT("errorCode"), TEXT("cloth_weight_map_not_applied"));
		return MakeShared<FJsonValueObject>(Err);
	}

	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("skeletalMesh"), Mesh->GetPathName());
	Result->SetStringField(TEXT("clothingAsset"), Cloth->GetName());
	Result->SetNumberField(TEXT("assetLodIndex"), Ctx.AssetLod);
	Result->SetStringField(TEXT("mapName"), Target.Name);
	Result->SetNumberField(TEXT("vertexCount"), NumVerts);
	Result->SetNumberField(TEXT("changedCount"), Changed);
	Result->SetNumberField(TEXT("min"), MinValue);
	Result->SetNumberField(TEXT("max"), MaxValue);
	if (RegionCounts.Num() > 0) Result->SetArrayField(TEXT("regionVertexCounts"), RegionCounts);
	Result->SetBoolField(TEXT("createdMask"), bCreatedMask);
	if (Disabled.Num() > 0) Result->SetArrayField(TEXT("disabledDuplicateMasks"), Disabled);
	TSharedPtr<FJsonObject> ReadBack = MakeShared<FJsonObject>();
	ReadBack->SetBoolField(TEXT("verified"), true);
	ReadBack->SetStringField(TEXT("source"), TEXT("simulationMesh"));
	Result->SetObjectField(TEXT("readBack"), ReadBack);
	{
		FString SaveReason;
		const bool bSaved = SaveAssetPackageChecked(Mesh, SaveReason);
		MCPNoteSaveOutcome(Result, Mesh->GetPathName(), bSaved, SaveReason);
	}

	TArray<TSharedPtr<FJsonValue>> PreviousJson;
	PreviousJson.Reserve(NumVerts);
	for (float Value : Previous) PreviousJson.Add(MakeShared<FJsonValueNumber>(Value));
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("skeletalMeshPath"), Mesh->GetPathName());
	Payload->SetStringField(TEXT("clothingAsset"), Cloth->GetName());
	Payload->SetNumberField(TEXT("assetLodIndex"), Ctx.AssetLod);
	Payload->SetStringField(TEXT("mapName"), Target.Name);
	Payload->SetArrayField(TEXT("weights"), PreviousJson);
	MCPSetRollback(Result, TEXT("set_cloth_weight_map"), Payload);
	Result->SetBoolField(TEXT("rollbackLossy"), bCreatedMask || Disabled.Num() > 0);
	if (bCreatedMask || Disabled.Num() > 0)
	{
		Result->SetStringField(TEXT("rollbackNote"), TEXT("The rollback restores the values. A mask this call created stays (holding them), and masks it disabled stay disabled."));
	}
	return MCPResult(Result);
}

// ─── #2174 read_cloth_weight_map ────────────────────────────────────
// Page through one weight map's per-vertex values, so a mask can be checked
// without opening the editor.
TSharedPtr<FJsonValue> FAssetClothHandlers::ReadClothWeightMap(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, {
		TEXT("skeletalMeshPath"), TEXT("clothingAsset"), TEXT("assetLodIndex"), TEXT("mapName"),
		TEXT("offset"), TEXT("limit"), TEXT("includePositions"),
	});
	FClothWeightContext Ctx;
	if (auto Err = ResolveClothWeightContext(Params, Ctx)) return Err;
	const int32 Offset = FMath::Max(0, static_cast<int32>(OptionalNumber(Params, TEXT("offset"), 0.0)));
	const int32 Limit = FMath::Clamp(OptionalInt(Params, TEXT("limit"), 1000), 1, 10000);
	const bool bPositions = OptionalBool(Params, TEXT("includePositions"), false);

	FClothLODDataCommon& Lod = Ctx.Cloth->LodData[Ctx.AssetLod];
	const int32 NumVerts = Lod.PhysicalMeshData.Vertices.Num();
	const FPointWeightMap* Simulated = Lod.PhysicalMeshData.WeightMaps.Find(static_cast<uint32>(Ctx.Target.Value));
	const FPointWeightMap* Mask = FindTargetMask(Lod, Ctx.Target.Value);
	const FPointWeightMap* Source = Simulated && Simulated->Values.Num() > 0 ? Simulated : Mask;
	if (!Source || Source->Values.Num() == 0)
	{
		return MCPError(FString::Printf(TEXT("'%s' LOD %d has no %s map yet. asset(set_cloth_weight_map) creates it."), *Ctx.Cloth->GetName(), Ctx.AssetLod, *Ctx.Target.Name));
	}

	float MinValue = TNumericLimits<float>::Max(), MaxValue = -TNumericLimits<float>::Max();
	double Sum = 0.0;
	int32 Zero = 0;
	for (float Value : Source->Values)
	{
		MinValue = FMath::Min(MinValue, Value);
		MaxValue = FMath::Max(MaxValue, Value);
		Sum += Value;
		if (Value == 0.0f) ++Zero;
	}
	TArray<TSharedPtr<FJsonValue>> Values, Positions;
	const int32 End = FMath::Min(Source->Values.Num(), Offset + Limit);
	for (int32 Index = Offset; Index < End; ++Index)
	{
		Values.Add(MakeShared<FJsonValueNumber>(Source->Values[Index]));
		if (bPositions && Lod.PhysicalMeshData.Vertices.IsValidIndex(Index))
		{
			const FVector3f& P = Lod.PhysicalMeshData.Vertices[Index];
			Positions.Add(MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{
				MakeShared<FJsonValueNumber>(P.X), MakeShared<FJsonValueNumber>(P.Y), MakeShared<FJsonValueNumber>(P.Z) }));
		}
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("skeletalMesh"), Ctx.Mesh->GetPathName());
	Result->SetStringField(TEXT("clothingAsset"), Ctx.Cloth->GetName());
	Result->SetNumberField(TEXT("assetLodIndex"), Ctx.AssetLod);
	Result->SetStringField(TEXT("mapName"), Ctx.Target.Name);
	Result->SetStringField(TEXT("source"), Source == Simulated ? TEXT("simulationMesh") : TEXT("mask"));
	Result->SetNumberField(TEXT("vertexCount"), NumVerts);
	Result->SetNumberField(TEXT("min"), MinValue);
	Result->SetNumberField(TEXT("max"), MaxValue);
	Result->SetNumberField(TEXT("mean"), Sum / FMath::Max(1, Source->Values.Num()));
	Result->SetNumberField(TEXT("zeroCount"), Zero);
	if (Mask && Simulated)
	{
		bool bInSync = Mask->bEnabled && Mask->Values.Num() == Simulated->Values.Num();
		for (int32 Index = 0; bInSync && Index < Mask->Values.Num(); ++Index)
		{
			bInSync = FMath::IsNearlyEqual(Mask->Values[Index], Simulated->Values[Index], 1.0e-4f);
		}
		Result->SetBoolField(TEXT("maskInSync"), bInSync);
	}
	Result->SetNumberField(TEXT("offset"), Offset);
	Result->SetArrayField(TEXT("weights"), Values);
	if (bPositions) Result->SetArrayField(TEXT("positions"), Positions);
	if (End < Source->Values.Num()) Result->SetNumberField(TEXT("nextOffset"), End);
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
		MCPParam::Optional(TEXT("physicsAssetPath"), EType::String, TEXT("PhysicsAsset whose spheres and capsules become the cloth's collision")).Alias(TEXT("physicsAsset")),
		MCPParam::Optional(TEXT("removeFromMesh"), EType::Boolean, TEXT("The editor's Remove from Mesh: disable the source section so it stops rendering, for a proxy section that drives another one (default false)")).Default(false),
		MCPParam::Optional(TEXT("bind"), EType::Boolean, TEXT("Bind the new asset to the same section through the verified bind (default false)")).Default(false),
	});
	Registry.RegisterHandler(TEXT("remove_clothing_asset"), &RemoveClothingAsset, {
		MCPParam::Required(TEXT("skeletalMeshPath"), EType::String, TEXT("SkeletalMesh asset path")).Alias(TEXT("assetPath")),
		MCPParam::Required(TEXT("clothingAsset"), EType::String, TEXT("Clothing asset to unbind from every section and remove")),
	});

	const FMCPParamSpec SpecWeightMesh = MCPParam::Required(TEXT("skeletalMeshPath"), EType::String, TEXT("SkeletalMesh asset path")).Alias(TEXT("assetPath"));
	const FMCPParamSpec SpecWeightCloth = MCPParam::Optional(TEXT("clothingAsset"), EType::String, TEXT("Clothing asset by name (optional when the mesh has one)"));
	const FMCPParamSpec SpecWeightLod = MCPParam::Optional(TEXT("assetLodIndex"), EType::Integer, TEXT("LOD inside the clothing asset (default 0)"));
	const FMCPParamSpec SpecWeightMap = MCPParam::Required(TEXT("mapName"), EType::String, TEXT("Weight map target: MaxDistance, BackstopDistance, BackstopRadius, AnimDriveStiffness, AnimDriveDamping, TetherEndsMask, or a Chaos target such as EdgeStiffness, Drag or Lift; an unknown name lists the valid ones"));
	Registry.RegisterHandler(TEXT("set_cloth_weight_map"), &SetClothWeightMap, {
		SpecWeightMesh,
		SpecWeightCloth,
		SpecWeightLod,
		SpecWeightMap,
		MCPParam::Optional(TEXT("fill"), EType::Number, TEXT("Set every vertex to this value first")),
		MCPParam::Optional(TEXT("weights"), EType::Array, TEXT("One value per simulation vertex, in vertex order")).Items(EType::Number),
		MCPParam::Optional(TEXT("vertexWeights"), EType::Array, TEXT("Values for chosen vertices")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("index"), EType::Integer, TEXT("Simulation vertex index")),
			MCPParam::RequiredField(TEXT("value"), EType::Number, TEXT("Value for that vertex")),
		}),
		MCPParam::Optional(TEXT("regions"), EType::Array, TEXT("Regions applied in order after fill, weights and vertexWeights; a vertex must meet every selector a region gives")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("value"), EType::Number, TEXT("Value the region's vertices take")),
			MCPParam::OptionalField(TEXT("falloff"), EType::Number, TEXT("Distance in cm over which the value blends into the existing one outside an axis, box or sphere boundary (default 0, a hard edge)")).Min(0),
			MCPParam::OptionalField(TEXT("bones"), EType::Array, TEXT("Vertices skinned to these bones")).Items(EType::String),
			MCPParam::OptionalField(TEXT("minWeight"), EType::Number, TEXT("With bones: the summed skin weight on them a vertex needs (default 0.5)")).Range(0, 1),
			MCPParam::OptionalField(TEXT("axis"), EType::String, TEXT("Component-space axis for above and below")).Enum({ TEXT("x"), TEXT("y"), TEXT("z") }),
			MCPParam::OptionalField(TEXT("above"), EType::Number, TEXT("With axis: vertices at or above this coordinate")),
			MCPParam::OptionalField(TEXT("below"), EType::Number, TEXT("With axis: vertices at or below this coordinate")),
			MCPParam::OptionalField(TEXT("boxMin"), EType::Array, TEXT("Component-space box corner [x, y, z], with boxMax")).Items(EType::Number),
			MCPParam::OptionalField(TEXT("boxMax"), EType::Array, TEXT("Component-space box corner [x, y, z], with boxMin")).Items(EType::Number),
			MCPParam::OptionalField(TEXT("center"), EType::Array, TEXT("Component-space sphere centre [x, y, z], with radius")).Items(EType::Number),
			MCPParam::OptionalField(TEXT("nearBone"), EType::String, TEXT("Sphere centred on this bone's reference pose, with radius")),
			MCPParam::OptionalField(TEXT("nearSocket"), EType::String, TEXT("Sphere centred on this socket, with radius")),
			MCPParam::OptionalField(TEXT("radius"), EType::Number, TEXT("Sphere radius in cm, with center, nearBone or nearSocket")).Min(0),
		}),
	});
	Registry.RegisterHandler(TEXT("read_cloth_weight_map"), &ReadClothWeightMap, {
		SpecWeightMesh,
		SpecWeightCloth,
		SpecWeightLod,
		SpecWeightMap,
		MCPParam::Optional(TEXT("offset"), EType::Number, TEXT("First vertex of the page (default 0)")),
		MCPParam::Optional(TEXT("limit"), EType::Integer, TEXT("Values per page (default 1000, at most 10000)")),
		MCPParam::Optional(TEXT("includePositions"), EType::Boolean, TEXT("Also return each vertex's component-space position (default false)")).Default(false),
	});
}
