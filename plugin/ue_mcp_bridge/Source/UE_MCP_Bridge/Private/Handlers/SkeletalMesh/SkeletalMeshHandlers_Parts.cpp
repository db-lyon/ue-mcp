// New SkeletalMeshes built from parts of others, on the same Skeleton:
//
//   create_skeletal_mesh_from_parts (#2098)  a source mesh's triangles kept by
//       the bones that carry them, plus static meshes each skinned wholly to
//       one bone.
//   bake_static_mesh_to_bone (#2209)  a StaticMesh as its own SkeletalMesh on
//       a Skeleton, skinned wholly to one bone and placed by a socket's
//       transform (asset(add_socket) makes and places sockets) or an explicit
//       one, optionally reduced to a triangle budget and pushed out of another
//       mesh's surface.
//   split_skeletal_mesh (#2207)  one mesh cut into pieces along existing
//       edges, each triangle labelled by bone-weight share or material slot,
//       with the whole mesh's normals kept so the seams shade alike.
//   copy_skin_weights_from_reference, weld_skeletal_mesh_seams (#2206)
//       finishing a fitted mesh: a region's weights from a reference mesh,
//       feathered into its own, and position-split vertices welded with the
//       normals recomputed.
//
// All of them write the same way: the output is a duplicate of a source mesh
// (so its Skeleton, reference pose, sockets and LOD settings come along) whose
// single LOD is replaced by a MeshDescription built here, triangle by
// triangle, from the source's own vertices and instances. A seam vertex is the
// same source vertex in every piece that uses it, so position and skin
// weights match by construction. The source asset is never written.
// A member of FSkeletalMeshHandlers in its own translation unit; registration
// stays in SkeletalMeshHandlers.cpp.

#include "SkeletalMeshHandlers.h"
#include "HandlerSkinSection.h"
#include "HandlerUtils.h"

#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "BoneWeights.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Engine/StaticMesh.h"
#include "MeshDescription.h"
#include "ObjectTools.h"
#include "ReferenceSkeleton.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#include "RenderingThread.h"
#include "SkeletalMeshAttributes.h"
#include "SkeletalMeshEditorSubsystem.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshOperations.h"
#include "UObject/Package.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "MeshSimplification.h"
#include "MeshQueries.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

// Named, not anonymous: the module is a unity build and anonymous namespaces
// from neighbouring files merge.
namespace MCPSkeletalParts
{
	using UE::AnimationCore::FBoneWeight;
	using UE::AnimationCore::FBoneWeights;

	/** Every raw bone named, with its descendants when asked. Unknown names land in OutUnknown. */
	inline TBitArray<> BoneSet(const FReferenceSkeleton& Ref, const TArray<FString>& Names, bool bDescendants, TArray<FString>& OutUnknown)
	{
		TBitArray<> Set(false, Ref.GetRawBoneNum());
		for (const FString& Name : Names)
		{
			const int32 Bone = Ref.FindRawBoneIndex(FName(*Name));
			if (Bone == INDEX_NONE)
			{
				OutUnknown.Add(Name);
				continue;
			}
			Set[Bone] = true;
		}
		if (bDescendants)
		{
			// Parents precede children in a reference skeleton.
			for (int32 Bone = 0; Bone < Ref.GetRawBoneNum(); ++Bone)
			{
				const int32 Parent = Ref.GetRawParentIndex(Bone);
				if (Parent != INDEX_NONE && Set[Parent]) Set[Bone] = true;
			}
		}
		return Set;
	}

	inline TArray<FString> StringArray(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key)
	{
		TArray<FString> Out;
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (Object.IsValid() && Object->TryGetArrayField(Key, Values))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Values)
			{
				FString S;
				if (Value.IsValid() && Value->TryGetString(S)) Out.Add(S);
			}
		}
		return Out;
	}

	/** Each vertex's bone with the largest weight, by vertex ID; INDEX_NONE when it has none. */
	inline TArray<int32> DominantBones(const FMeshDescription& D)
	{
		FSkeletalMeshConstAttributes A(D);
		const FSkinWeightsVertexAttributesConstRef Weights = A.GetVertexSkinWeights();
		TArray<int32> Out;
		Out.Init(INDEX_NONE, D.Vertices().GetArraySize());
		for (const FVertexID Vertex : D.Vertices().GetElementIDs())
		{
			const FVertexBoneWeightsConst W = Weights.Get(Vertex);
			float Best = 0.0f;
			for (int32 I = 0; I < W.Num(); ++I)
			{
				if (W[I].GetWeight() > Best)
				{
					Best = W[I].GetWeight();
					Out[Vertex.GetValue()] = static_cast<int32>(W[I].GetBoneIndex());
				}
			}
		}
		return Out;
	}

	/** The share of a vertex's weight that lies on a bone set. */
	inline float SetShare(const FVertexBoneWeightsConst& W, const TBitArray<>& Set)
	{
		float On = 0.0f, Total = 0.0f;
		for (int32 I = 0; I < W.Num(); ++I)
		{
			const int32 Bone = static_cast<int32>(W[I].GetBoneIndex());
			Total += W[I].GetWeight();
			if (Set.IsValidIndex(Bone) && Set[Bone]) On += W[I].GetWeight();
		}
		return Total > 0.0f ? On / Total : 0.0f;
	}

	/** A MeshDescription for the output's one LOD, built from selected source triangles and appended parts. */
	struct FBuilder
	{
		FMeshDescription Out;
		TMap<FName, FPolygonGroupID> Groups;
		/** Source vertex ID of each output vertex, INDEX_NONE for an appended part's. */
		TArray<int32> SourceVertexOf;
		int32 UVChannels = 1;
		FBox Bounds = FBox(ForceInit);
		/** Triangles a weld collapsed and AppendTriangles left out. */
		int32 CollapsedTriangles = 0;

		void Init(const FMeshDescription& Source, const FReferenceSkeleton& Ref)
		{
			FSkeletalMeshAttributes A(Out);
			A.Register();
			UVChannels = FMath::Max(1, FSkeletalMeshConstAttributes(Source).GetVertexInstanceUVs().GetNumChannels());
			Out.SetNumUVChannels(UVChannels);
			A.GetVertexInstanceUVs().SetNumChannels(UVChannels);
			if (A.HasBones())
			{
				const TArray<FMeshBoneInfo>& Info = Ref.GetRawRefBoneInfo();
				const TArray<FTransform>& Pose = Ref.GetRawRefBonePose();
				A.ReserveNewBones(Info.Num());
				FSkeletalMeshAttributes::FBoneNameAttributesRef Names = A.GetBoneNames();
				FSkeletalMeshAttributes::FBoneParentIndexAttributesRef Parents = A.GetBoneParentIndices();
				FSkeletalMeshAttributes::FBonePoseAttributesRef Poses = A.GetBonePoses();
				for (int32 Bone = 0; Bone < Info.Num(); ++Bone)
				{
					const FBoneID Id = A.CreateBone();
					Names.Set(Id, Info[Bone].Name);
					Parents.Set(Id, Info[Bone].ParentIndex);
					Poses.Set(Id, Pose[Bone]);
				}
			}
		}

		FPolygonGroupID GroupFor(FName Slot)
		{
			if (const FPolygonGroupID* Found = Groups.Find(Slot)) return *Found;
			const FPolygonGroupID Group = Out.CreatePolygonGroup();
			FSkeletalMeshAttributes(Out).GetPolygonGroupMaterialSlotNames()[Group] = Slot;
			Groups.Add(Slot, Group);
			return Group;
		}

		/** Copy source triangles with their vertices, instances and skin weights. Shared vertices stay shared. */
		void AppendTriangles(const FMeshDescription& Source, TConstArrayView<FTriangleID> Triangles, const TArray<int32>* Canonical = nullptr)
		{
			FSkeletalMeshAttributes A(Out);
			FSkeletalMeshConstAttributes In(Source);
			const TVertexAttributesConstRef<FVector3f> InPositions = In.GetVertexPositions();
			const TVertexInstanceAttributesConstRef<FVector3f> InNormals = In.GetVertexInstanceNormals();
			const TVertexInstanceAttributesConstRef<FVector3f> InTangents = In.GetVertexInstanceTangents();
			const TVertexInstanceAttributesConstRef<float> InSigns = In.GetVertexInstanceBinormalSigns();
			const TVertexInstanceAttributesConstRef<FVector4f> InColors = In.GetVertexInstanceColors();
			const TVertexInstanceAttributesConstRef<FVector2f> InUVs = In.GetVertexInstanceUVs();
			const TPolygonGroupAttributesConstRef<FName> InSlots = In.GetPolygonGroupMaterialSlotNames();
			const FSkinWeightsVertexAttributesConstRef InWeights = In.GetVertexSkinWeights();
			TVertexAttributesRef<FVector3f> Positions = A.GetVertexPositions();
			TVertexInstanceAttributesRef<FVector3f> Normals = A.GetVertexInstanceNormals();
			TVertexInstanceAttributesRef<FVector3f> Tangents = A.GetVertexInstanceTangents();
			TVertexInstanceAttributesRef<float> Signs = A.GetVertexInstanceBinormalSigns();
			TVertexInstanceAttributesRef<FVector4f> Colors = A.GetVertexInstanceColors();
			TVertexInstanceAttributesRef<FVector2f> UVs = A.GetVertexInstanceUVs();
			FSkinWeightsVertexAttributesRef Weights = A.GetVertexSkinWeights();

			TMap<FVertexID, FVertexID> VertexMap;
			TMap<FVertexInstanceID, FVertexInstanceID> InstanceMap;
			for (const FTriangleID Triangle : Triangles)
			{
				const TArrayView<const FVertexInstanceID> Corners = Source.GetTriangleVertexInstances(Triangle);
				if (Corners.Num() != 3) continue;
				if (Canonical)
				{
					int32 Ids[3];
					for (int32 C = 0; C < 3; ++C)
					{
						const int32 Own = Source.GetVertexInstanceVertex(Corners[C]).GetValue();
						Ids[C] = Canonical->IsValidIndex(Own) ? (*Canonical)[Own] : Own;
					}
					// Welding collapsed it to an edge or a point.
					if (Ids[0] == Ids[1] || Ids[1] == Ids[2] || Ids[0] == Ids[2])
					{
						++CollapsedTriangles;
						continue;
					}
				}
				FVertexInstanceID NewCorners[3];
				for (int32 C = 0; C < 3; ++C)
				{
					const FVertexInstanceID Instance = Corners[C];
					if (const FVertexInstanceID* Mapped = InstanceMap.Find(Instance))
					{
						NewCorners[C] = *Mapped;
						continue;
					}
					// A welded vertex stands in for every source vertex at its position.
					const FVertexID Own = Source.GetVertexInstanceVertex(Instance);
					const FVertexID Vertex = Canonical && Canonical->IsValidIndex(Own.GetValue()) ? FVertexID((*Canonical)[Own.GetValue()]) : Own;
					FVertexID NewVertex;
					if (const FVertexID* MappedVertex = VertexMap.Find(Vertex))
					{
						NewVertex = *MappedVertex;
					}
					else
					{
						NewVertex = Out.CreateVertex();
						VertexMap.Add(Vertex, NewVertex);
						const FVector3f P = InPositions[Vertex];
						Positions[NewVertex] = P;
						Bounds += FVector(P);
						// Copied as stored: no renormalizing or pruning, so a seam vertex weighs the same in every piece.
						const FVertexBoneWeightsConst W = InWeights.Get(Vertex);
						if (W.Num() > 0)
						{
							UE::AnimationCore::FBoneWeightsSettings Exact;
							Exact.SetWeightThreshold(0.0f);
							Exact.SetNormalizeType(UE::AnimationCore::EBoneWeightNormalizeType::None);
							Exact.SetMaxWeightCount(W.Num());
							Weights.Set(NewVertex, FBoneWeights::Create(W, Exact));
						}
						if (SourceVertexOf.Num() <= NewVertex.GetValue()) SourceVertexOf.SetNum(NewVertex.GetValue() + 1);
						SourceVertexOf[NewVertex.GetValue()] = Vertex.GetValue();
					}
					const FVertexInstanceID NewInstance = Out.CreateVertexInstance(NewVertex);
					InstanceMap.Add(Instance, NewInstance);
					if (InNormals.IsValid()) Normals[NewInstance] = InNormals[Instance];
					if (InTangents.IsValid()) Tangents[NewInstance] = InTangents[Instance];
					if (InSigns.IsValid()) Signs[NewInstance] = InSigns[Instance];
					if (InColors.IsValid()) Colors[NewInstance] = InColors[Instance];
					if (InUVs.IsValid())
					{
						for (int32 Channel = 0; Channel < FMath::Min(InUVs.GetNumChannels(), UVChannels); ++Channel)
						{
							UVs.Set(NewInstance, Channel, InUVs.Get(Instance, Channel));
						}
					}
					NewCorners[C] = NewInstance;
				}
				const FPolygonGroupID SourceGroup = Source.GetTrianglePolygonGroup(Triangle);
				const FName Slot = InSlots.IsValid() ? InSlots[SourceGroup] : NAME_None;
				Out.CreateTriangle(GroupFor(Slot), NewCorners);
			}
		}

		/**
		 * Append a static mesh's geometry, moved by Xf (part space to component space)
		 * and skinned wholly to Bone. SlotOf names the output slot of each of its groups.
		 * Returns the output vertices it made.
		 */
		TArray<FVertexID> AppendStatic(const FMeshDescription& Static, const FTransform& Xf, int32 Bone, TFunctionRef<FName(FPolygonGroupID)> SlotOf)
		{
			FSkeletalMeshAttributes A(Out);
			FStaticMeshConstAttributes In(Static);
			const TVertexAttributesConstRef<FVector3f> InPositions = In.GetVertexPositions();
			const TVertexInstanceAttributesConstRef<FVector3f> InNormals = In.GetVertexInstanceNormals();
			const TVertexInstanceAttributesConstRef<FVector3f> InTangents = In.GetVertexInstanceTangents();
			const TVertexInstanceAttributesConstRef<float> InSigns = In.GetVertexInstanceBinormalSigns();
			const TVertexInstanceAttributesConstRef<FVector4f> InColors = In.GetVertexInstanceColors();
			const TVertexInstanceAttributesConstRef<FVector2f> InUVs = In.GetVertexInstanceUVs();
			TVertexAttributesRef<FVector3f> Positions = A.GetVertexPositions();
			TVertexInstanceAttributesRef<FVector3f> Normals = A.GetVertexInstanceNormals();
			TVertexInstanceAttributesRef<FVector3f> Tangents = A.GetVertexInstanceTangents();
			TVertexInstanceAttributesRef<float> Signs = A.GetVertexInstanceBinormalSigns();
			TVertexInstanceAttributesRef<FVector4f> Colors = A.GetVertexInstanceColors();
			TVertexInstanceAttributesRef<FVector2f> UVs = A.GetVertexInstanceUVs();
			FSkinWeightsVertexAttributesRef Weights = A.GetVertexSkinWeights();
			const FBoneWeight Whole(static_cast<FBoneIndexType>(Bone), 1.0f);
			const FVector Scale = Xf.GetScale3D();
			const bool bMirrored = Scale.X * Scale.Y * Scale.Z < 0.0;
			// Normals take the inverse scale so a stretched part keeps them perpendicular to its surface.
			auto MoveNormal = [&Xf, &Scale](const FVector& N)
			{
				const FVector Unscaled(N.X / (FMath::Abs(Scale.X) > UE_SMALL_NUMBER ? Scale.X : 1.0),
					N.Y / (FMath::Abs(Scale.Y) > UE_SMALL_NUMBER ? Scale.Y : 1.0),
					N.Z / (FMath::Abs(Scale.Z) > UE_SMALL_NUMBER ? Scale.Z : 1.0));
				return Xf.GetRotation().RotateVector(Unscaled).GetSafeNormal();
			};

			TArray<FVertexID> Made;
			TMap<FVertexID, FVertexID> VertexMap;
			for (const FVertexID Vertex : Static.Vertices().GetElementIDs())
			{
				const FVertexID NewVertex = Out.CreateVertex();
				VertexMap.Add(Vertex, NewVertex);
				const FVector P = Xf.TransformPosition(FVector(InPositions[Vertex]));
				Positions[NewVertex] = FVector3f(P);
				Bounds += P;
				Weights.Set(NewVertex, MakeArrayView(&Whole, 1));
				if (SourceVertexOf.Num() <= NewVertex.GetValue()) SourceVertexOf.SetNum(NewVertex.GetValue() + 1);
				SourceVertexOf[NewVertex.GetValue()] = INDEX_NONE;
				Made.Add(NewVertex);
			}
			TMap<FVertexInstanceID, FVertexInstanceID> InstanceMap;
			for (const FVertexInstanceID Instance : Static.VertexInstances().GetElementIDs())
			{
				const FVertexInstanceID NewInstance = Out.CreateVertexInstance(VertexMap[Static.GetVertexInstanceVertex(Instance)]);
				InstanceMap.Add(Instance, NewInstance);
				if (InNormals.IsValid()) Normals[NewInstance] = FVector3f(MoveNormal(FVector(InNormals[Instance])));
				if (InTangents.IsValid()) Tangents[NewInstance] = FVector3f(Xf.TransformVectorNoScale(FVector(InTangents[Instance])).GetSafeNormal());
				if (InSigns.IsValid()) Signs[NewInstance] = bMirrored ? -InSigns[Instance] : InSigns[Instance];
				if (InColors.IsValid()) Colors[NewInstance] = InColors[Instance];
				if (InUVs.IsValid())
				{
					for (int32 Channel = 0; Channel < FMath::Min(InUVs.GetNumChannels(), UVChannels); ++Channel)
					{
						UVs.Set(NewInstance, Channel, InUVs.Get(Instance, Channel));
					}
				}
			}
			for (const FTriangleID Triangle : Static.Triangles().GetElementIDs())
			{
				const TArrayView<const FVertexInstanceID> Corners = Static.GetTriangleVertexInstances(Triangle);
				if (Corners.Num() != 3) continue;
				FVertexInstanceID NewCorners[3] = { InstanceMap[Corners[0]], InstanceMap[Corners[1]], InstanceMap[Corners[2]] };
				// A mirroring scale flips the winding, which would turn the part inside out.
				if (bMirrored) Swap(NewCorners[1], NewCorners[2]);
				Out.CreateTriangle(GroupFor(SlotOf(Static.GetTrianglePolygonGroup(Triangle))), NewCorners);
			}
			return Made;
		}
	};

	/** A slot that can be added to the output's material list, keyed by its imported slot name. */
	struct FSlots
	{
		TArray<FSkeletalMaterial> Materials;

		explicit FSlots(const USkeletalMesh* Template)
		{
			Materials = Template->GetMaterials();
		}

		/** The slot name a static mesh's material gets: merged with an output slot of the same name and material, else made unique. */
		FName ForStaticMaterial(const FStaticMaterial& Static, FName Requested)
		{
			const FName Base = !Requested.IsNone() ? Requested
				: !Static.ImportedMaterialSlotName.IsNone() ? Static.ImportedMaterialSlotName
				: !Static.MaterialSlotName.IsNone() ? Static.MaterialSlotName
				: FName(TEXT("Part"));
			FName Name = Base;
			for (int32 Suffix = 1;; ++Suffix)
			{
				const FSkeletalMaterial* Same = Materials.FindByPredicate([&Name](const FSkeletalMaterial& M) { return M.ImportedMaterialSlotName == Name; });
				if (!Same) break;
				if (Same->MaterialInterface == Static.MaterialInterface) return Name;
				Name = FName(*FString::Printf(TEXT("%s_%d"), *Base.ToString(), Suffix));
			}
			FSkeletalMaterial Added(Static.MaterialInterface, Name, Name);
			Materials.Add(Added);
			return Name;
		}

		/** The slots some polygon group of Description uses, in their original order. */
		TArray<FSkeletalMaterial> Used(const FMeshDescription& Description) const
		{
			TSet<FName> Names;
			const TPolygonGroupAttributesConstRef<FName> Slots = FSkeletalMeshConstAttributes(Description).GetPolygonGroupMaterialSlotNames();
			for (const FPolygonGroupID Group : Description.PolygonGroups().GetElementIDs())
			{
				if (Description.GetNumPolygonGroupTriangles(Group) > 0) Names.Add(Slots[Group]);
			}
			TArray<FSkeletalMaterial> Out;
			for (const FSkeletalMaterial& M : Materials)
			{
				if (Names.Contains(M.ImportedMaterialSlotName)) Out.Add(M);
			}
			return Out;
		}
	};

	/** Checks an output path; OutExisting is set when replaceExisting will delete a mesh there. */
	inline TSharedPtr<FJsonValue> CheckOutputPath(const FString& Path, bool bReplace, UObject*& OutExisting)
	{
		OutExisting = nullptr;
		if (!FPackageName::IsValidLongPackageName(Path) || Path.Contains(TEXT(".")))
		{
			return MCPError(FString::Printf(TEXT("'%s' is not a valid asset path; pass a package path such as /Game/Characters/SK_New"), *Path));
		}
		UObject* Existing = MCPLoadAssetObject(Path);
		if (!Existing) return nullptr;
		if (!bReplace) return MCPError(FString::Printf(TEXT("'%s' already exists; pass replaceExisting=true or another path. Nothing was created."), *Path));
		if (!Cast<USkeletalMesh>(Existing)) return MCPAssetWrongTypeError(Path, Existing, TEXT("SkeletalMesh"));
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		TArray<FName> Referencers;
		Registry.GetReferencers(Existing->GetOutermost()->GetFName(), Referencers);
		if (Referencers.Num() > 0)
		{
			TArray<FString> Names;
			for (const FName& Name : Referencers) Names.Add(Name.ToString());
			return MCPError(FString::Printf(TEXT("'%s' is referenced by %s, so it is not replaced; delete or rename it first, or pass another path. Nothing was created."),
				*Path, *FString::Join(Names, TEXT(", "))));
		}
		if (auto Blocked = MCPAssetWriteBlockedError(Existing, Path, TEXT("replace with a new mesh"))) return Blocked;
		OutExisting = Existing;
		return nullptr;
	}

	/**
	 * Write Description as the only LOD of a new mesh at Path, duplicated from Template
	 * so it keeps the Skeleton, reference pose and sockets. bKeepNormals turns off the
	 * build's normal and tangent recompute so the description's own are drawn.
	 */
	inline USkeletalMesh* WriteMesh(USkeletalMesh* Template, const FString& Path, FMeshDescription&& Description, const TArray<FSkeletalMaterial>& Materials,
		bool bKeepNormals, const FBox& Bounds, UObject* Existing)
	{
		if (Existing) ObjectTools::ForceDeleteObjects({ Existing }, false);
		FlushRenderingCommands();
		const FString Name = FPackageName::GetShortName(Path);
		UPackage* Package = CreatePackage(*Path);
		USkeletalMesh* Mesh = DuplicateObject<USkeletalMesh>(Template, Package, FName(*Name));
		Mesh->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
		Mesh->ClearFlags(RF_Transient);
		if (Mesh->GetLODNum() > 1)
		{
			TArray<int32> Extra;
			for (int32 Lod = 1; Lod < Mesh->GetLODNum(); ++Lod) Extra.Add(Lod);
			USkeletalMeshEditorSubsystem::RemoveLODs(Mesh, Extra);
		}
		Mesh->GetMaterials() = Materials;
		if (FSkeletalMeshLODInfo* Info = Mesh->GetLODInfo(0))
		{
			Info->LODMaterialMap.Empty();
			if (bKeepNormals)
			{
				Info->BuildSettings.bRecomputeNormals = false;
				Info->BuildSettings.bRecomputeTangents = false;
			}
		}
		// The parts carry none of the source's morph targets, cloth or physics bodies.
		Mesh->GetMorphTargets().Empty();
		Mesh->GetMeshClothingAssets().Empty();
		Mesh->SetPhysicsAsset(nullptr);
		Mesh->CreateMeshDescription(0, MoveTemp(Description));
		USkeletalMesh::FCommitMeshDescriptionParams Commit;
		Commit.bForceUpdate = true;
		Mesh->CommitMeshDescription(0, Commit);
		Mesh->Build();
		if (Bounds.IsValid) Mesh->SetImportedBounds(FBoxSphereBounds(Bounds));
		Mesh->CalculateExtendedBounds();
		Mesh->PostEditChange();
		Mesh->MarkPackageDirty();
		FAssetRegistryModule::AssetCreated(Mesh);
		return Mesh;
	}

	/** Vertices of a built mesh's LOD 0 counted by their dominant bone, named. */
	inline TSharedPtr<FJsonObject> DominantBoneCounts(USkeletalMesh* Mesh)
	{
		TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
		const FMeshDescription* D = Mesh->HasMeshDescription(0) ? Mesh->GetMeshDescription(0) : nullptr;
		if (!D) return Out;
		TMap<int32, int32> Counts;
		for (const int32 Bone : DominantBones(*D))
		{
			if (Bone != INDEX_NONE) ++Counts.FindOrAdd(Bone);
		}
		const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
		for (const TPair<int32, int32>& Pair : Counts)
		{
			Out->SetNumberField(Ref.IsValidIndex(Pair.Key) ? Ref.GetBoneName(Pair.Key).ToString() : FString::FromInt(Pair.Key), Pair.Value);
		}
		return Out;
	}

	/** The common report for a written mesh. */
	inline TSharedPtr<FJsonObject> MeshRow(USkeletalMesh* Mesh)
	{
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("assetPath"), Mesh->GetPathName());
		Row->SetStringField(TEXT("skeleton"), Mesh->GetSkeleton() ? Mesh->GetSkeleton()->GetPathName() : FString());
		const FMeshDescription* D = Mesh->HasMeshDescription(0) ? Mesh->GetMeshDescription(0) : nullptr;
		Row->SetNumberField(TEXT("vertexCount"), D ? D->Vertices().Num() : 0);
		Row->SetNumberField(TEXT("triangleCount"), D ? D->Triangles().Num() : 0);
		Row->SetNumberField(TEXT("sectionCount"), MCPSkinSection::SectionCount(Mesh, 0));
		TArray<TSharedPtr<FJsonValue>> Slots;
		for (const FSkeletalMaterial& M : Mesh->GetMaterials())
		{
			TSharedPtr<FJsonObject> Slot = MakeShared<FJsonObject>();
			Slot->SetStringField(TEXT("slotName"), M.ImportedMaterialSlotName.ToString());
			Slot->SetStringField(TEXT("material"), M.MaterialInterface ? M.MaterialInterface->GetPathName() : FString());
			Slots.Add(MakeShared<FJsonValueObject>(Slot));
		}
		Row->SetArrayField(TEXT("materialSlots"), Slots);
		Row->SetObjectField(TEXT("verticesByDominantBone"), DominantBoneCounts(Mesh));
		return Row;
	}

	inline bool SaveIfAsked(USkeletalMesh* Mesh, bool bSave, TSharedPtr<FJsonObject>& Row)
	{
		if (!bSave)
		{
			Row->SetBoolField(TEXT("saved"), false);
			return true;
		}
		FString Error;
		const bool bSaved = SaveAssetPackageChecked(Mesh, Error);
		Row->SetBoolField(TEXT("saved"), bSaved);
		if (!bSaved) Row->SetStringField(TEXT("saveError"), Error);
		return bSaved;
	}

	/** A part placement: location, rotation (degrees) and scale (number or {x,y,z}) from one JSON object. */
	inline TSharedPtr<FJsonValue> ReadTransform(const TSharedPtr<FJsonObject>& Object, const FString& Where, FTransform& Out)
	{
		FVector Location = FVector::ZeroVector;
		FRotator Rotation = FRotator::ZeroRotator;
		FVector Scale = FVector::OneVector;
		const TSharedPtr<FJsonObject>* Field = nullptr;
		if (Object->TryGetObjectField(TEXT("location"), Field) && (!Field || !ReadVec3FieldsStrict(*Field, Location)))
		{
			return MCPError(FString::Printf(TEXT("%s.location must be {x, y, z} (cm)"), *Where));
		}
		if (Object->TryGetObjectField(TEXT("rotation"), Field) && (!Field || !ReadRotatorFieldsStrict(*Field, Rotation)))
		{
			return MCPError(FString::Printf(TEXT("%s.rotation must be {pitch, yaw, roll} (degrees)"), *Where));
		}
		double Uniform = 0.0;
		if (Object->TryGetNumberField(TEXT("scale"), Uniform))
		{
			Scale = FVector(Uniform);
		}
		else if (Object->TryGetObjectField(TEXT("scale"), Field) && (!Field || !ReadVec3FieldsStrict(*Field, Scale)))
		{
			return MCPError(FString::Printf(TEXT("%s.scale must be a number or {x, y, z}"), *Where));
		}
		if (FMath::Abs(Scale.X) < UE_KINDA_SMALL_NUMBER || FMath::Abs(Scale.Y) < UE_KINDA_SMALL_NUMBER || FMath::Abs(Scale.Z) < UE_KINDA_SMALL_NUMBER)
		{
			return MCPError(FString::Printf(TEXT("%s.scale must not be zero on any axis"), *Where));
		}
		Out = FTransform(Rotation, Location, Scale);
		return nullptr;
	}

	inline TSharedPtr<FJsonObject> TransformJson(const FTransform& T)
	{
		TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
		Out->SetObjectField(TEXT("location"), MCPVec3ToJsonObject(T.GetLocation()));
		Out->SetObjectField(TEXT("rotation"), MCPRotatorToJsonObject(T.Rotator()));
		Out->SetObjectField(TEXT("scale"), MCPVec3ToJsonObject(T.GetScale3D()));
		return Out;
	}

	/** Loads a source mesh's LOD and refuses one with no source geometry. */
	inline TSharedPtr<FJsonValue> LoadSource(const FString& Path, int32 LodIndex, USkeletalMesh*& OutMesh, const FMeshDescription*& OutDescription)
	{
		UObject* Object = MCPLoadAssetObject(Path);
		OutMesh = Cast<USkeletalMesh>(Object);
		if (!Object) return MCPError(FString::Printf(TEXT("SkeletalMesh not found: %s"), *Path));
		if (!OutMesh) return MCPAssetWrongTypeError(Path, Object, TEXT("SkeletalMesh"));
		FMeshDescription* Description = nullptr;
		if (auto Error = MCPSkinSection::SourceLod(OutMesh, LodIndex, Description)) return Error;
		OutDescription = Description;
		return nullptr;
	}

	/** The rigid part's vertices pushed out of a surface to at least GapCm along the surface's normal. */
	inline int32 PushOut(FMeshDescription& Part, const TArray<FVertexID>& Vertices, const FMeshDescription& Surface, double GapCm, double ReachCm)
	{
		UE::Geometry::FDynamicMesh3 Mesh;
		TArray<int32> Ids;
		const TVertexAttributesConstRef<FVector3f> SurfacePositions = FSkeletalMeshConstAttributes(Surface).GetVertexPositions();
		Ids.Init(INDEX_NONE, Surface.Vertices().GetArraySize());
		for (const FVertexID Vertex : Surface.Vertices().GetElementIDs())
		{
			Ids[Vertex.GetValue()] = Mesh.AppendVertex(FVector3d(SurfacePositions[Vertex]));
		}
		for (const FTriangleID Triangle : Surface.Triangles().GetElementIDs())
		{
			const TArrayView<const FVertexID> Corners = Surface.GetTriangleVertices(Triangle);
			if (Corners.Num() == 3) Mesh.AppendTriangle(UE::Geometry::FIndex3i(Ids[Corners[0].GetValue()], Ids[Corners[1].GetValue()], Ids[Corners[2].GetValue()]));
		}
		if (Mesh.TriangleCount() == 0) return 0;
		UE::Geometry::FDynamicMeshAABBTree3 Tree(&Mesh, true);
		TVertexAttributesRef<FVector3f> Positions = FSkeletalMeshAttributes(Part).GetVertexPositions();
		int32 Moved = 0;
		for (const FVertexID Vertex : Vertices)
		{
			const FVector3d P(Positions[Vertex]);
			double DistSqr = 0.0;
			const int32 Tid = Tree.FindNearestTriangle(P, DistSqr);
			if (Tid == IndexConstants::InvalidID || DistSqr > ReachCm * ReachCm) continue;
			const UE::Geometry::FDistPoint3Triangle3d Query = UE::Geometry::TMeshQueries<UE::Geometry::FDynamicMesh3>::TriangleDistance(Mesh, Tid, P);
			const FVector3d Closest = Query.ClosestTrianglePoint;
			const FVector3d Normal = Mesh.GetTriNormal(Tid);
			const double Signed = (P - Closest).Dot(Normal);
			if (Signed >= GapCm) continue;
			Positions[Vertex] = FVector3f(Closest + Normal * GapCm);
			++Moved;
		}
		return Moved;
	}
}

// ─────────────────────────────────────────────────────────────────────────────
// create_skeletal_mesh_from_parts (#2098)
// ─────────────────────────────────────────────────────────────────────────────
TSharedPtr<FJsonValue> FSkeletalMeshHandlers::CreateSkeletalMeshFromParts(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPSkeletalParts;
	// Every parameter is read before anything can fail (#1057).
	MCPReadParamsAhead(Params, { TEXT("sourceMesh"), TEXT("destinationPath"), TEXT("keepBones"), TEXT("keepDescendants"), TEXT("parts"),
		TEXT("lodIndex"), TEXT("replaceExisting"), TEXT("save") });
	FString SourcePath, DestinationPath;
	if (auto Error = RequireString(Params, TEXT("sourceMesh"), SourcePath)) return Error;
	if (auto Error = RequireString(Params, TEXT("destinationPath"), DestinationPath)) return Error;
	const int32 LodIndex = OptionalInt(Params, TEXT("lodIndex"), 0);
	const bool bReplace = OptionalBool(Params, TEXT("replaceExisting"), false);
	const bool bSave = OptionalBool(Params, TEXT("save"), true);
	const bool bDescendants = OptionalBool(Params, TEXT("keepDescendants"), false);

	USkeletalMesh* Source = nullptr;
	const FMeshDescription* Description = nullptr;
	if (auto Error = LoadSource(SourcePath, LodIndex, Source, Description)) return Error;
	const FReferenceSkeleton& Ref = Source->GetRefSkeleton();

	// Which source triangles stay: all of them without keepBones, else those whose three corners are dominated by a kept bone.
	const bool bFilter = HasParam(Params, TEXT("keepBones"));
	TBitArray<> Keep;
	if (bFilter)
	{
		TArray<FString> Unknown;
		Keep = BoneSet(Ref, StringArray(Params, TEXT("keepBones")), bDescendants, Unknown);
		if (Unknown.Num() > 0)
		{
			return MCPError(FString::Printf(TEXT("keepBones names bones '%s' does not have: %s"), *Source->GetPathName(), *FString::Join(Unknown, TEXT(", "))));
		}
	}
	const TArray<int32> Dominant = DominantBones(*Description);
	TArray<FTriangleID> Kept;
	int32 Dropped = 0;
	for (const FTriangleID Triangle : Description->Triangles().GetElementIDs())
	{
		bool bKeep = true;
		if (bFilter)
		{
			for (const FVertexID Corner : Description->GetTriangleVertices(Triangle))
			{
				const int32 Bone = Dominant[Corner.GetValue()];
				if (Bone == INDEX_NONE || !Keep.IsValidIndex(Bone) || !Keep[Bone]) bKeep = false;
			}
		}
		if (bKeep) Kept.Add(Triangle);
		else ++Dropped;
	}

	// Parts, each checked before anything is built.
	struct FPart
	{
		UStaticMesh* Mesh = nullptr;
		const FMeshDescription* Description = nullptr;
		int32 Bone = INDEX_NONE;
		FTransform Xf;
		FName Slot;
	};
	TArray<FPart> Parts;
	const TArray<TSharedPtr<FJsonValue>>* PartValues = nullptr;
	if (TryGetArrayParam(Params, TEXT("parts"), PartValues) && PartValues)
	{
		const TArray<FTransform> Bind = MCPSkinSection::BindPose(Ref);
		for (int32 Index = 0; Index < PartValues->Num(); ++Index)
		{
			const FString Where = FString::Printf(TEXT("parts[%d]"), Index);
			const TSharedPtr<FJsonObject> Entry = (*PartValues)[Index].IsValid() ? (*PartValues)[Index]->AsObject() : nullptr;
			if (!Entry.IsValid()) return MCPError(FString::Printf(TEXT("%s must be an object {staticMesh, boneName, location, rotation, scale}"), *Where));
			FPart Part;
			FString MeshPath, BoneName, Space = TEXT("component"), Slot;
			Entry->TryGetStringField(TEXT("staticMesh"), MeshPath);
			Entry->TryGetStringField(TEXT("boneName"), BoneName);
			Entry->TryGetStringField(TEXT("space"), Space);
			Entry->TryGetStringField(TEXT("materialSlotName"), Slot);
			UObject* Object = MCPLoadAssetObject(MeshPath);
			Part.Mesh = Cast<UStaticMesh>(Object);
			if (!Part.Mesh) return Object ? MCPAssetWrongTypeError(MeshPath, Object, TEXT("StaticMesh")) : MCPError(FString::Printf(TEXT("%s.staticMesh not found: '%s'"), *Where, *MeshPath));
			Part.Description = Part.Mesh->GetMeshDescription(0);
			if (!Part.Description) return MCPError(FString::Printf(TEXT("%s: '%s' has no source geometry for LOD 0"), *Where, *MeshPath));
			Part.Bone = Ref.FindRawBoneIndex(FName(*BoneName));
			if (Part.Bone == INDEX_NONE) return MCPError(FString::Printf(TEXT("%s.boneName '%s' is not a bone of '%s'"), *Where, *BoneName, *Source->GetPathName()));
			if (auto Error = ReadTransform(Entry, Where, Part.Xf)) return Error;
			if (Space == TEXT("bone")) Part.Xf = Part.Xf * Bind[Part.Bone];
			else if (Space != TEXT("component")) return MCPError(FString::Printf(TEXT("%s.space must be 'component' or 'bone'"), *Where));
			Part.Slot = Slot.IsEmpty() ? NAME_None : FName(*Slot);
			Parts.Add(Part);
		}
	}
	if (Kept.Num() == 0 && Parts.Num() == 0)
	{
		return MCPError(TEXT("Nothing would be left: keepBones keeps no triangle and no parts were given. Pass the bones whose triangles to keep, parts, or both."));
	}
	UObject* Existing = nullptr;
	if (auto Error = CheckOutputPath(DestinationPath, bReplace, Existing)) return Error;

	FBuilder Builder;
	Builder.Init(*Description, Ref);
	Builder.AppendTriangles(*Description, Kept);
	FSlots Slots(Source);
	TArray<TSharedPtr<FJsonValue>> PartRows;
	for (const FPart& Part : Parts)
	{
		const TArray<FStaticMaterial>& StaticMaterials = Part.Mesh->GetStaticMaterials();
		const TPolygonGroupAttributesConstRef<FName> StaticSlots = FStaticMeshConstAttributes(*Part.Description).GetPolygonGroupMaterialSlotNames();
		TMap<FPolygonGroupID, FName> SlotOfGroup;
		const bool bOneSlot = Part.Description->PolygonGroups().Num() == 1;
		for (const FPolygonGroupID Group : Part.Description->PolygonGroups().GetElementIDs())
		{
			const FName Imported = StaticSlots.IsValid() ? StaticSlots[Group] : NAME_None;
			const FStaticMaterial* Material = StaticMaterials.FindByPredicate([&Imported](const FStaticMaterial& M) { return M.ImportedMaterialSlotName == Imported; });
			FStaticMaterial Fallback;
			if (!Material) Material = StaticMaterials.IsValidIndex(Group.GetValue()) ? &StaticMaterials[Group.GetValue()] : &Fallback;
			SlotOfGroup.Add(Group, Slots.ForStaticMaterial(*Material, bOneSlot ? Part.Slot : NAME_None));
		}
		const TArray<FVertexID> Made = Builder.AppendStatic(*Part.Description, Part.Xf, Part.Bone, [&SlotOfGroup](FPolygonGroupID Group) { return SlotOfGroup.FindRef(Group); });
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("staticMesh"), Part.Mesh->GetPathName());
		Row->SetStringField(TEXT("boneName"), Ref.GetBoneName(Part.Bone).ToString());
		Row->SetNumberField(TEXT("vertexCount"), Made.Num());
		Row->SetNumberField(TEXT("triangleCount"), Part.Description->Triangles().Num());
		Row->SetObjectField(TEXT("componentTransform"), TransformJson(Part.Xf));
		TArray<TSharedPtr<FJsonValue>> PartSlots;
		for (const TPair<FPolygonGroupID, FName>& Pair : SlotOfGroup) PartSlots.Add(MakeShared<FJsonValueString>(Pair.Value.ToString()));
		Row->SetArrayField(TEXT("materialSlots"), PartSlots);
		PartRows.Add(MakeShared<FJsonValueObject>(Row));
	}

	const TArray<FSkeletalMaterial> Materials = Slots.Used(Builder.Out);
	USkeletalMesh* Mesh = WriteMesh(Source, DestinationPath, MoveTemp(Builder.Out), Materials, false, Builder.Bounds, Existing);

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	MCPSetCreated(Result);
	TSharedPtr<FJsonObject> Row = MeshRow(Mesh);
	for (const auto& Field : Row->Values) Result->SetField(Field.Key, Field.Value);
	Result->SetStringField(TEXT("sourceMesh"), Source->GetPathName());
	Result->SetNumberField(TEXT("keptTriangles"), Kept.Num());
	Result->SetNumberField(TEXT("droppedTriangles"), Dropped);
	Result->SetArrayField(TEXT("parts"), PartRows);
	Result->SetStringField(TEXT("note"), TEXT("Vertices only dropped triangles used are gone, so no bone of the dropped part keeps vertices. The new mesh has one LOD and no physics asset, morph targets or cloth; make a physics asset from it with the bare package path."));
	auto Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), Mesh->GetPathName());
	MCPSetRollback(Result, TEXT("delete_asset"), Payload);
	SaveIfAsked(Mesh, bSave, Result);
	return MCPResult(Result);
}

// ─────────────────────────────────────────────────────────────────────────────
// bake_static_mesh_to_bone (#2209)
// ─────────────────────────────────────────────────────────────────────────────
namespace MCPSkeletalParts
{
	/**
	 * The SkeletalMesh a new mesh on Path's Skeleton is made from: Path itself when
	 * it is a SkeletalMesh, else the Skeleton's preview mesh, else the first
	 * SkeletalMesh the asset registry lists on that Skeleton.
	 */
	inline TSharedPtr<FJsonValue> ResolveTemplate(const FString& Path, USkeletalMesh*& OutMesh, const FMeshDescription*& OutDescription)
	{
		UObject* Object = MCPLoadAssetObject(Path);
		if (!Object) return MCPError(FString::Printf(TEXT("Skeleton or SkeletalMesh not found: %s"), *Path));
		if (Cast<USkeletalMesh>(Object)) return LoadSource(Object->GetPathName(), 0, OutMesh, OutDescription);
		USkeleton* Skeleton = Cast<USkeleton>(Object);
		if (!Skeleton) return MCPAssetWrongTypeError(Path, Object, TEXT("Skeleton or SkeletalMesh"));
		USkeletalMesh* Found = Skeleton->GetPreviewMesh(true);
		if (!Found || Found->GetSkeleton() != Skeleton)
		{
			Found = nullptr;
			TArray<FAssetData> Assets;
			FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get().GetAssetsByClass(USkeletalMesh::StaticClass()->GetClassPathName(), Assets);
			const FString SkeletonPath = Skeleton->GetPathName();
			for (const FAssetData& Asset : Assets)
			{
				FString Tag;
				if (!Asset.GetTagValue(TEXT("Skeleton"), Tag) || !Tag.Contains(SkeletonPath)) continue;
				USkeletalMesh* Candidate = Cast<USkeletalMesh>(Asset.GetAsset());
				if (Candidate && Candidate->GetSkeleton() == Skeleton)
				{
					Found = Candidate;
					break;
				}
			}
		}
		if (!Found)
		{
			return MCPError(FString::Printf(TEXT("No SkeletalMesh uses '%s', so there is no reference pose to place the part in. Pass a SkeletalMesh on that Skeleton as skeleton instead."), *Skeleton->GetPathName()));
		}
		return LoadSource(Found->GetPathName(), 0, OutMesh, OutDescription);
	}

	/**
	 * Static geometry reduced to at most MaxTriangles with the engine's attribute-aware
	 * quadric simplifier. Keeps each corner's normal and first UV and each triangle's
	 * polygon group (and its material slot name); tangents are recomputed.
	 */
	inline bool SimplifyStatic(const FMeshDescription& In, int32 MaxTriangles, FMeshDescription& Out, int32& OutSkipped)
	{
		using namespace UE::Geometry;
		FStaticMeshConstAttributes A(In);
		const TVertexAttributesConstRef<FVector3f> Positions = A.GetVertexPositions();
		const TVertexInstanceAttributesConstRef<FVector3f> Normals = A.GetVertexInstanceNormals();
		const TVertexInstanceAttributesConstRef<FVector2f> UVs = A.GetVertexInstanceUVs();
		const TPolygonGroupAttributesConstRef<FName> SlotNames = A.GetPolygonGroupMaterialSlotNames();
		FDynamicMesh3 Mesh;
		Mesh.EnableTriangleGroups();
		Mesh.EnableAttributes();
		Mesh.Attributes()->SetNumUVLayers(1);
		FDynamicMeshUVOverlay* UV = Mesh.Attributes()->GetUVLayer(0);
		FDynamicMeshNormalOverlay* Normal = Mesh.Attributes()->PrimaryNormals();
		TMap<FVertexID, int32> VertexIds;
		for (const FVertexID Vertex : In.Vertices().GetElementIDs()) VertexIds.Add(Vertex, Mesh.AppendVertex(FVector3d(Positions[Vertex])));
		OutSkipped = 0;
		for (const FTriangleID Triangle : In.Triangles().GetElementIDs())
		{
			const TArrayView<const FVertexInstanceID> Corners = In.GetTriangleVertexInstances(Triangle);
			if (Corners.Num() != 3) continue;
			const FIndex3i Tri(VertexIds[In.GetVertexInstanceVertex(Corners[0])], VertexIds[In.GetVertexInstanceVertex(Corners[1])], VertexIds[In.GetVertexInstanceVertex(Corners[2])]);
			const int32 Tid = Mesh.AppendTriangle(Tri, In.GetTrianglePolygonGroup(Triangle).GetValue());
			if (Tid < 0)
			{
				++OutSkipped;
				continue;
			}
			int32 U[3], N[3];
			for (int32 C = 0; C < 3; ++C)
			{
				U[C] = UV->AppendElement(UVs.IsValid() && UVs.GetNumChannels() > 0 ? UVs.Get(Corners[C], 0) : FVector2f::ZeroVector);
				N[C] = Normal->AppendElement(Normals.IsValid() ? Normals[Corners[C]] : FVector3f::UpVector);
			}
			UV->SetTriangle(Tid, FIndex3i(U[0], U[1], U[2]));
			Normal->SetTriangle(Tid, FIndex3i(N[0], N[1], N[2]));
		}
		if (Mesh.TriangleCount() > MaxTriangles)
		{
			FAttrMeshSimplification Simplifier(&Mesh);
			Simplifier.SimplifyToTriangleCount(MaxTriangles);
		}
		if (Mesh.TriangleCount() > MaxTriangles) return false;

		Out.Empty();
		FStaticMeshAttributes OutAttributes(Out);
		OutAttributes.Register();
		TVertexAttributesRef<FVector3f> OutPositions = OutAttributes.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> OutNormals = OutAttributes.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector2f> OutUVs = OutAttributes.GetVertexInstanceUVs();
		TPolygonGroupAttributesRef<FName> OutSlots = OutAttributes.GetPolygonGroupMaterialSlotNames();
		OutUVs.SetNumChannels(1);
		TMap<int32, FVertexID> NewVertex;
		for (const int32 Vid : Mesh.VertexIndicesItr())
		{
			const FVertexID V = Out.CreateVertex();
			OutPositions[V] = FVector3f(Mesh.GetVertex(Vid));
			NewVertex.Add(Vid, V);
		}
		// Group ids are the input's polygon group ids, so the material slot names carry over.
		TMap<int32, FPolygonGroupID> NewGroup;
		for (const int32 Tid : Mesh.TriangleIndicesItr())
		{
			const int32 Group = Mesh.GetTriangleGroup(Tid);
			FPolygonGroupID* Made = NewGroup.Find(Group);
			if (!Made)
			{
				const FPolygonGroupID G = Out.CreatePolygonGroup();
				OutSlots[G] = SlotNames.IsValid() && In.PolygonGroups().IsValid(FPolygonGroupID(Group)) ? SlotNames[FPolygonGroupID(Group)] : NAME_None;
				Made = &NewGroup.Add(Group, G);
			}
			const FIndex3i Tri = Mesh.GetTriangle(Tid);
			const FIndex3i U = UV->GetTriangle(Tid), N = Normal->GetTriangle(Tid);
			FVertexInstanceID Instances[3];
			for (int32 C = 0; C < 3; ++C)
			{
				Instances[C] = Out.CreateVertexInstance(NewVertex[Tri[C]]);
				OutUVs.Set(Instances[C], 0, U[C] >= 0 ? UV->GetElement(U[C]) : FVector2f::ZeroVector);
				OutNormals[Instances[C]] = N[C] >= 0 ? Normal->GetElement(N[C]).GetSafeNormal() : FVector3f::UpVector;
			}
			Out.CreateTriangle(*Made, Instances);
		}
		FStaticMeshOperations::ComputeTriangleTangentsAndNormals(Out);
		FStaticMeshOperations::ComputeTangentsAndNormals(Out, EComputeNTBsFlags::Tangents | EComputeNTBsFlags::UseMikkTSpace);
		return true;
	}
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::BakeStaticMeshToBone(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPSkeletalParts;
	MCPReadParamsAhead(Params, { TEXT("staticMesh"), TEXT("skeleton"), TEXT("boneName"), TEXT("socketName"), TEXT("relativeTransform"), TEXT("destinationPath"),
		TEXT("pushOutMesh"), TEXT("pushOutGapCm"), TEXT("pushOutReachCm"), TEXT("maxTriangles"), TEXT("materialSlotName"), TEXT("replaceExisting"), TEXT("save") });
	FString PartPath, SkeletonPath, DestinationPath;
	if (auto Error = RequireString(Params, TEXT("staticMesh"), PartPath)) return Error;
	if (auto Error = RequireString(Params, TEXT("skeleton"), SkeletonPath)) return Error;
	if (auto Error = RequireString(Params, TEXT("destinationPath"), DestinationPath)) return Error;
	const bool bReplace = OptionalBool(Params, TEXT("replaceExisting"), false);
	const bool bSave = OptionalBool(Params, TEXT("save"), true);
	const FString PushPath = OptionalString(Params, TEXT("pushOutMesh"), FString());
	const bool bPush = !PushPath.IsEmpty();
	const double Gap = OptionalNumber(Params, TEXT("pushOutGapCm"), 0.2);
	const double Reach = OptionalNumber(Params, TEXT("pushOutReachCm"), 5.0);
	const int32 MaxTriangles = OptionalInt(Params, TEXT("maxTriangles"), 0);
	const FString SlotName = OptionalString(Params, TEXT("materialSlotName"), FString());
	if (bPush && (Gap < 0.0 || Reach <= 0.0)) return MCPError(TEXT("pushOutGapCm must be 0 or more and pushOutReachCm above 0"));
	if (!bPush && (HasParam(Params, TEXT("pushOutGapCm")) || HasParam(Params, TEXT("pushOutReachCm")))) return MCPError(TEXT("pushOutGapCm and pushOutReachCm need pushOutMesh, the SkeletalMesh whose surface the part is pushed out of"));
	if (MaxTriangles < 0) return MCPError(TEXT("maxTriangles must be 0 (no budget) or more"));

	UObject* PartObject = MCPLoadAssetObject(PartPath);
	UStaticMesh* Part = Cast<UStaticMesh>(PartObject);
	if (!Part) return PartObject ? MCPAssetWrongTypeError(PartPath, PartObject, TEXT("StaticMesh")) : MCPError(FString::Printf(TEXT("StaticMesh not found: %s"), *PartPath));
	const FMeshDescription* PartDescription = Part->GetMeshDescription(0);
	if (!PartDescription) return MCPError(FString::Printf(TEXT("'%s' has no source geometry for LOD 0"), *PartPath));
	USkeletalMesh* Template = nullptr;
	const FMeshDescription* TemplateDescription = nullptr;
	if (auto Error = ResolveTemplate(SkeletonPath, Template, TemplateDescription)) return Error;
	const FReferenceSkeleton& Ref = Template->GetRefSkeleton();

	// The placement relative to the bone: a socket's, or given.
	FTransform Relative;
	FString From;
	FString BoneString = OptionalString(Params, TEXT("boneName"), FString());
	const FString SocketName = OptionalString(Params, TEXT("socketName"), FString());
	const TSharedPtr<FJsonObject>* RelativeObject = nullptr;
	const bool bRelative = TryGetObjectParam(Params, TEXT("relativeTransform"), RelativeObject) && RelativeObject;
	if (!SocketName.IsEmpty() == bRelative) return MCPError(TEXT("Pass exactly one of socketName (a socket on the mesh or its Skeleton, as asset(add_socket) makes) and relativeTransform {location, rotation, scale} relative to boneName"));
	if (!SocketName.IsEmpty())
	{
		int32 SocketIndex = INDEX_NONE;
		USkeletalMeshSocket* Socket = Template->FindSocketAndIndex(FName(*SocketName), SocketIndex);
		if (!Socket)
		{
			return MCPError(FString::Printf(TEXT("'%s' has no socket '%s' on it or its Skeleton; add one with asset(add_socket) on the bone, or pass relativeTransform"), *Template->GetPathName(), *SocketName));
		}
		if (!BoneString.IsEmpty() && FName(*BoneString) != Socket->BoneName)
		{
			return MCPError(FString::Printf(TEXT("Socket '%s' is on bone '%s', not boneName '%s'; leave boneName out to use the socket's bone"), *SocketName, *Socket->BoneName.ToString(), *BoneString));
		}
		BoneString = Socket->BoneName.ToString();
		Relative = Socket->GetSocketLocalTransform();
		From = FString::Printf(TEXT("socket %s"), *SocketName);
	}
	else
	{
		if (BoneString.IsEmpty()) return MCPError(TEXT("boneName is required with relativeTransform"));
		if (auto Error = ReadTransform(*RelativeObject, TEXT("relativeTransform"), Relative)) return Error;
		From = TEXT("relativeTransform");
	}
	const int32 Bone = Ref.FindRawBoneIndex(FName(*BoneString));
	if (Bone == INDEX_NONE) return MCPError(FString::Printf(TEXT("'%s' is not a bone of '%s'"), *BoneString, *Template->GetPathName()));
	const FName BoneName = Ref.GetBoneName(Bone);

	const FMeshDescription* PushDescription = nullptr;
	USkeletalMesh* PushMesh = nullptr;
	if (bPush)
	{
		if (auto Error = LoadSource(PushPath, 0, PushMesh, PushDescription)) return Error;
		if (PushMesh->GetSkeleton() != Template->GetSkeleton())
		{
			return MCPError(FString::Printf(TEXT("pushOutMesh '%s' is on another Skeleton than '%s', so their reference poses do not line up"), *PushMesh->GetPathName(), *Template->GetPathName()));
		}
	}

	// The triangle budget, applied before placement.
	FMeshDescription Reduced;
	int32 SourceTriangles = PartDescription->Triangles().Num();
	int32 SkippedTriangles = 0;
	if (MaxTriangles > 0 && SourceTriangles > MaxTriangles)
	{
		if (!SimplifyStatic(*PartDescription, MaxTriangles, Reduced, SkippedTriangles))
		{
			return MCPError(FString::Printf(TEXT("'%s' could not be reduced from %d to %d triangles; raise maxTriangles"), *PartPath, SourceTriangles, MaxTriangles));
		}
		PartDescription = &Reduced;
	}
	UObject* Existing = nullptr;
	if (auto Error = CheckOutputPath(DestinationPath, bReplace, Existing)) return Error;

	const FTransform Component = Relative * MCPSkinSection::BindPose(Ref)[Bone];
	FBuilder Builder;
	Builder.Init(*TemplateDescription, Ref);
	FSlots Slots(Template);
	Slots.Materials.Reset();
	const TArray<FStaticMaterial>& StaticMaterials = Part->GetStaticMaterials();
	const TPolygonGroupAttributesConstRef<FName> StaticSlots = FStaticMeshConstAttributes(*PartDescription).GetPolygonGroupMaterialSlotNames();
	const bool bOneSlot = PartDescription->PolygonGroups().Num() == 1;
	TMap<FPolygonGroupID, FName> SlotOfGroup;
	for (const FPolygonGroupID Group : PartDescription->PolygonGroups().GetElementIDs())
	{
		const FName Imported = StaticSlots.IsValid() ? StaticSlots[Group] : NAME_None;
		const FStaticMaterial* Material = StaticMaterials.FindByPredicate([&Imported](const FStaticMaterial& M) { return M.ImportedMaterialSlotName == Imported; });
		FStaticMaterial Fallback;
		if (!Material) Material = StaticMaterials.IsValidIndex(Group.GetValue()) ? &StaticMaterials[Group.GetValue()] : &Fallback;
		SlotOfGroup.Add(Group, Slots.ForStaticMaterial(*Material, bOneSlot && !SlotName.IsEmpty() ? FName(*SlotName) : NAME_None));
	}
	const TArray<FVertexID> Made = Builder.AppendStatic(*PartDescription, Component, Bone, [&SlotOfGroup](FPolygonGroupID Group) { return SlotOfGroup.FindRef(Group); });
	int32 Pushed = 0;
	if (bPush)
	{
		Pushed = PushOut(Builder.Out, Made, *PushDescription, Gap, Reach);
		Builder.Bounds = FBox(ForceInit);
		const TVertexAttributesConstRef<FVector3f> Positions = FSkeletalMeshConstAttributes(Builder.Out).GetVertexPositions();
		for (const FVertexID Vertex : Made) Builder.Bounds += FVector(Positions[Vertex]);
	}
	const TArray<FSkeletalMaterial> Materials = Slots.Used(Builder.Out);
	USkeletalMesh* Mesh = WriteMesh(Template, DestinationPath, MoveTemp(Builder.Out), Materials, false, Builder.Bounds, Existing);

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	MCPSetCreated(Result);
	TSharedPtr<FJsonObject> Row = MeshRow(Mesh);
	for (const auto& Field : Row->Values) Result->SetField(Field.Key, Field.Value);
	Result->SetStringField(TEXT("skeleton"), Template->GetSkeleton() ? Template->GetSkeleton()->GetPathName() : FString());
	Result->SetStringField(TEXT("templateMesh"), Template->GetPathName());
	Result->SetStringField(TEXT("boneName"), BoneName.ToString());
	Result->SetStringField(TEXT("transformFrom"), From);
	Result->SetObjectField(TEXT("relativeTransform"), TransformJson(Relative));
	Result->SetObjectField(TEXT("componentTransform"), TransformJson(Component));
	Result->SetNumberField(TEXT("sourceTriangles"), SourceTriangles);
	Result->SetNumberField(TEXT("partTriangles"), PartDescription->Triangles().Num());
	if (SkippedTriangles > 0) Result->SetNumberField(TEXT("nonManifoldTrianglesDropped"), SkippedTriangles);
	if (bPush)
	{
		Result->SetStringField(TEXT("pushOutMesh"), PushMesh->GetPathName());
		Result->SetNumberField(TEXT("pushedVertexCount"), Pushed);
		Result->SetNumberField(TEXT("pushOutGapCm"), Gap);
	}
	auto Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), Mesh->GetPathName());
	MCPSetRollback(Result, TEXT("delete_asset"), Payload);
	SaveIfAsked(Mesh, bSave, Result);
	return MCPResult(Result);
}

// ─────────────────────────────────────────────────────────────────────────────
// split_skeletal_mesh (#2207)
// ─────────────────────────────────────────────────────────────────────────────
namespace MCPSkeletalParts
{
	struct FPieceSpec
	{
		FString Name;
		TBitArray<> Bones;
		bool bHasBones = false;
		TSet<FName> Slots;
		float MinShare = -1.0f;
	};

	/** Relabels islands of fewer than Below triangles to the label most of their neighbours carry. */
	inline int32 AbsorbIslands(const FMeshDescription& D, const TArray<FTriangleID>& Triangles, TArray<int32>& Labels, int32 Below)
	{
		if (Below <= 0) return 0;
		// Triangles meet across an edge when they share two vertices.
		TMap<TPair<int32, int32>, TArray<int32, TInlineAllocator<2>>> EdgeTris;
		for (int32 T = 0; T < Triangles.Num(); ++T)
		{
			const TArrayView<const FVertexID> V = D.GetTriangleVertices(Triangles[T]);
			for (int32 E = 0; E < 3; ++E)
			{
				const int32 A = V[E].GetValue(), B = V[(E + 1) % 3].GetValue();
				EdgeTris.FindOrAdd(TPair<int32, int32>(FMath::Min(A, B), FMath::Max(A, B))).Add(T);
			}
		}
		TArray<TArray<int32, TInlineAllocator<3>>> Neighbours;
		Neighbours.SetNum(Triangles.Num());
		for (const auto& Pair : EdgeTris)
		{
			for (const int32 A : Pair.Value)
			{
				for (const int32 B : Pair.Value)
				{
					if (A != B) Neighbours[A].AddUnique(B);
				}
			}
		}
		int32 Relabelled = 0;
		for (int32 Pass = 0; Pass < 3; ++Pass)
		{
			TArray<int32> Island;
			Island.Init(INDEX_NONE, Triangles.Num());
			bool bChanged = false;
			for (int32 Seed = 0; Seed < Triangles.Num(); ++Seed)
			{
				if (Island[Seed] != INDEX_NONE) continue;
				TArray<int32> Members = { Seed };
				Island[Seed] = Seed;
				for (int32 I = 0; I < Members.Num(); ++I)
				{
					for (const int32 N : Neighbours[Members[I]])
					{
						if (Island[N] == INDEX_NONE && Labels[N] == Labels[Seed])
						{
							Island[N] = Seed;
							Members.Add(N);
						}
					}
				}
				if (Members.Num() >= Below) continue;
				TMap<int32, int32> Votes;
				for (const int32 M : Members)
				{
					for (const int32 N : Neighbours[M])
					{
						if (Labels[N] != Labels[Seed]) ++Votes.FindOrAdd(Labels[N]);
					}
				}
				int32 Best = INDEX_NONE, BestVotes = 0;
				for (const TPair<int32, int32>& Vote : Votes)
				{
					if (Vote.Value > BestVotes)
					{
						Best = Vote.Key;
						BestVotes = Vote.Value;
					}
				}
				if (Best == INDEX_NONE) continue;
				for (const int32 M : Members) Labels[M] = Best;
				Relabelled += Members.Num();
				bChanged = true;
			}
			if (!bChanged) break;
		}
		return Relabelled;
	}

	struct FRenderPoint
	{
		FVector Position;
		FVector Normal;
	};

	/** A built LOD 0's render vertices by the source vertex they came from (through the builder's map). */
	inline bool RenderPointsBySource(USkeletalMesh* Mesh, const TArray<int32>& SourceVertexOf, TMultiMap<int32, FRenderPoint>& Out)
	{
		const FSkeletalMeshModel* Model = Mesh->GetImportedModel();
		if (!Model || !Model->LODModels.IsValidIndex(0)) return false;
		const FSkeletalMeshLODModel& Lod = Model->LODModels[0];
		TArray<FSoftSkinVertex> Vertices;
		Lod.GetVertices(Vertices);
		if (Lod.MeshToImportVertexMap.Num() != Vertices.Num()) return false;
		for (int32 I = 0; I < Vertices.Num(); ++I)
		{
			const int32 Import = Lod.MeshToImportVertexMap[I];
			if (!SourceVertexOf.IsValidIndex(Import) || SourceVertexOf[Import] == INDEX_NONE) continue;
			Out.Add(SourceVertexOf[Import], { FVector(Vertices[I].Position), FVector(FVector3f(Vertices[I].TangentZ)).GetSafeNormal() });
		}
		return true;
	}
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::SplitSkeletalMesh(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPSkeletalParts;
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("pieceSpecs"), TEXT("destination"), TEXT("namePrefix"), TEXT("defaultPiece"),
		TEXT("absorbIslandsBelow"), TEXT("keepSeamNormals"), TEXT("lodIndex"), TEXT("dryRun"), TEXT("replaceExisting"), TEXT("save") });
	FString AssetPath, Destination;
	if (auto Error = RequireString(Params, TEXT("assetPath"), AssetPath)) return Error;
	if (auto Error = RequireString(Params, TEXT("destination"), Destination)) return Error;
	const FString Prefix = OptionalString(Params, TEXT("namePrefix"), TEXT("SKM_"));
	const int32 LodIndex = OptionalInt(Params, TEXT("lodIndex"), 0);
	const int32 AbsorbBelow = OptionalInt(Params, TEXT("absorbIslandsBelow"), 0);
	const bool bKeepNormals = OptionalBool(Params, TEXT("keepSeamNormals"), true);
	const bool bDryRun = OptionalBool(Params, TEXT("dryRun"), false);
	const bool bReplace = OptionalBool(Params, TEXT("replaceExisting"), false);
	const bool bSave = OptionalBool(Params, TEXT("save"), true);
	Destination.RemoveFromEnd(TEXT("/"));

	USkeletalMesh* Source = nullptr;
	const FMeshDescription* SourceDescription = nullptr;
	if (auto Error = LoadSource(AssetPath, LodIndex, Source, SourceDescription)) return Error;
	const FReferenceSkeleton& Ref = Source->GetRefSkeleton();

	// Pieces.
	const TArray<TSharedPtr<FJsonValue>>* PieceValues = nullptr;
	if (!TryGetArrayParam(Params, TEXT("pieceSpecs"), PieceValues) || !PieceValues || PieceValues->Num() < 2)
	{
		return MCPError(TEXT("pieceSpecs must list at least two pieces, each {name, bones, includeDescendants, materialSlots, minShare}"));
	}
	TArray<FPieceSpec> Pieces;
	for (int32 Index = 0; Index < PieceValues->Num(); ++Index)
	{
		const TSharedPtr<FJsonObject> Entry = (*PieceValues)[Index].IsValid() ? (*PieceValues)[Index]->AsObject() : nullptr;
		if (!Entry.IsValid()) return MCPError(FString::Printf(TEXT("pieceSpecs[%d] must be an object"), Index));
		FPieceSpec Piece;
		Entry->TryGetStringField(TEXT("name"), Piece.Name);
		if (Piece.Name.IsEmpty() || ObjectTools::SanitizeObjectName(Piece.Name) != Piece.Name)
		{
			return MCPError(FString::Printf(TEXT("pieceSpecs[%d].name must be a non-empty name valid in an asset name"), Index));
		}
		if (Pieces.ContainsByPredicate([&Piece](const FPieceSpec& P) { return P.Name == Piece.Name; }))
		{
			return MCPError(FString::Printf(TEXT("Two pieces are named '%s'"), *Piece.Name));
		}
		bool bDescendants = true;
		Entry->TryGetBoolField(TEXT("includeDescendants"), bDescendants);
		const TArray<FString> BoneNames = StringArray(Entry, TEXT("bones"));
		TArray<FString> Unknown;
		Piece.Bones = BoneSet(Ref, BoneNames, bDescendants, Unknown);
		Piece.bHasBones = BoneNames.Num() > 0;
		if (Unknown.Num() > 0) return MCPError(FString::Printf(TEXT("pieceSpecs[%d].bones names bones '%s' does not have: %s"), Index, *Source->GetPathName(), *FString::Join(Unknown, TEXT(", "))));
		for (const FString& Slot : StringArray(Entry, TEXT("materialSlots"))) Piece.Slots.Add(FName(*Slot));
		double MinShare = -1.0;
		if (Entry->TryGetNumberField(TEXT("minShare"), MinShare))
		{
			if (MinShare <= 0.0 || MinShare > 1.0) return MCPError(FString::Printf(TEXT("pieceSpecs[%d].minShare must be above 0 and at most 1"), Index));
			if (!Piece.bHasBones) return MCPError(FString::Printf(TEXT("pieceSpecs[%d].minShare needs bones"), Index));
			Piece.MinShare = static_cast<float>(MinShare);
		}
		if (!Piece.bHasBones && Piece.Slots.Num() == 0) return MCPError(FString::Printf(TEXT("pieceSpecs[%d] needs bones, materialSlots or both"), Index));
		Pieces.Add(MoveTemp(Piece));
	}
	int32 DefaultPiece = Pieces.Num() - 1;
	const FString DefaultName = OptionalString(Params, TEXT("defaultPiece"), FString());
	if (!DefaultName.IsEmpty())
	{
		DefaultPiece = Pieces.IndexOfByPredicate([&DefaultName](const FPieceSpec& P) { return P.Name == DefaultName; });
		if (DefaultPiece == INDEX_NONE) return MCPError(FString::Printf(TEXT("defaultPiece '%s' is not one of the pieces"), *DefaultName));
	}

	// The whole mesh's normals, so each piece draws its seam with the normals the whole mesh would.
	FMeshDescription Whole = *SourceDescription;
	const FSkeletalMeshLODInfo* SourceInfo = Source->GetLODInfo(LodIndex);
	const bool bSourceRecomputes = SourceInfo && SourceInfo->BuildSettings.bRecomputeNormals;
	if (bKeepNormals && bSourceRecomputes)
	{
		FStaticMeshOperations::ComputeTriangleTangentsAndNormals(Whole);
		FStaticMeshOperations::ComputeTangentsAndNormals(Whole, EComputeNTBsFlags::Normals | EComputeNTBsFlags::Tangents | EComputeNTBsFlags::WeightedNTBs);
	}

	// Label each triangle: a material slot claim, then a minShare claim in piece order, then the largest bone share.
	FSkeletalMeshConstAttributes Attributes(Whole);
	const FSkinWeightsVertexAttributesConstRef Weights = Attributes.GetVertexSkinWeights();
	const TPolygonGroupAttributesConstRef<FName> SlotNames = Attributes.GetPolygonGroupMaterialSlotNames();
	TArray<FTriangleID> Triangles;
	for (const FTriangleID Triangle : Whole.Triangles().GetElementIDs()) Triangles.Add(Triangle);
	TArray<int32> Labels;
	Labels.Init(DefaultPiece, Triangles.Num());
	TArray<int32> ByRule = { 0, 0, 0, 0 };
	for (int32 T = 0; T < Triangles.Num(); ++T)
	{
		const FName Slot = SlotNames.IsValid() ? SlotNames[Whole.GetTrianglePolygonGroup(Triangles[T])] : NAME_None;
		const int32 BySlot = Pieces.IndexOfByPredicate([&Slot](const FPieceSpec& P) { return P.Slots.Contains(Slot); });
		if (BySlot != INDEX_NONE)
		{
			Labels[T] = BySlot;
			++ByRule[0];
			continue;
		}
		TArray<float, TInlineAllocator<8>> Share;
		Share.Init(0.0f, Pieces.Num());
		for (const FVertexID Corner : Whole.GetTriangleVertices(Triangles[T]))
		{
			const FVertexBoneWeightsConst W = Weights.Get(Corner);
			for (int32 P = 0; P < Pieces.Num(); ++P)
			{
				if (Pieces[P].bHasBones) Share[P] += SetShare(W, Pieces[P].Bones) / 3.0f;
			}
		}
		int32 ByMin = INDEX_NONE;
		for (int32 P = 0; P < Pieces.Num() && ByMin == INDEX_NONE; ++P)
		{
			if (Pieces[P].MinShare > 0.0f && Share[P] >= Pieces[P].MinShare) ByMin = P;
		}
		if (ByMin != INDEX_NONE)
		{
			Labels[T] = ByMin;
			++ByRule[1];
			continue;
		}
		int32 Best = INDEX_NONE;
		float BestShare = 0.0f;
		for (int32 P = 0; P < Pieces.Num(); ++P)
		{
			if (Share[P] > BestShare)
			{
				Best = P;
				BestShare = Share[P];
			}
		}
		if (Best != INDEX_NONE)
		{
			Labels[T] = Best;
			++ByRule[2];
		}
		else
		{
			++ByRule[3];
		}
	}
	const int32 Absorbed = AbsorbIslands(Whole, Triangles, Labels, AbsorbBelow);

	// Per piece: its triangles, and the source vertices it shares with each other piece.
	TArray<TArray<FTriangleID>> PieceTriangles;
	PieceTriangles.SetNum(Pieces.Num());
	for (int32 T = 0; T < Triangles.Num(); ++T) PieceTriangles[Labels[T]].Add(Triangles[T]);
	TArray<TSet<int32>> PieceVertices;
	PieceVertices.SetNum(Pieces.Num());
	for (int32 P = 0; P < Pieces.Num(); ++P)
	{
		for (const FTriangleID Triangle : PieceTriangles[P])
		{
			for (const FVertexID Corner : Whole.GetTriangleVertices(Triangle)) PieceVertices[P].Add(Corner.GetValue());
		}
	}

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	Result->SetStringField(TEXT("sourceMesh"), Source->GetPathName());
	Result->SetNumberField(TEXT("triangleCount"), Triangles.Num());
	TSharedPtr<FJsonObject> Rules = MakeShared<FJsonObject>();
	Rules->SetNumberField(TEXT("materialSlot"), ByRule[0]);
	Rules->SetNumberField(TEXT("minShare"), ByRule[1]);
	Rules->SetNumberField(TEXT("largestShare"), ByRule[2]);
	Rules->SetNumberField(TEXT("defaultPiece"), ByRule[3]);
	Rules->SetNumberField(TEXT("absorbedIslandTriangles"), Absorbed);
	Result->SetObjectField(TEXT("labelledBy"), Rules);

	TArray<FString> Empty;
	TArray<FString> Paths;
	TArray<UObject*> Existing;
	Existing.Init(nullptr, Pieces.Num());
	for (int32 P = 0; P < Pieces.Num(); ++P)
	{
		Paths.Add(Destination / (Prefix + Pieces[P].Name));
		if (PieceTriangles[P].Num() == 0) Empty.Add(Pieces[P].Name);
	}

	TArray<TSharedPtr<FJsonValue>> SeamRows;
	auto AddSeams = [&](const TArray<TMultiMap<int32, FRenderPoint>>* Render)
	{
		for (int32 A = 0; A < Pieces.Num(); ++A)
		{
			for (int32 B = A + 1; B < Pieces.Num(); ++B)
			{
				int32 Shared = 0;
				double MaxGap = 0.0, MaxAngle = 0.0;
				for (const int32 Vertex : PieceVertices[A])
				{
					if (!PieceVertices[B].Contains(Vertex)) continue;
					++Shared;
					if (!Render) continue;
					TArray<FRenderPoint> InA, InB;
					(*Render)[A].MultiFind(Vertex, InA);
					(*Render)[B].MultiFind(Vertex, InB);
					for (const FRenderPoint& Pa : InA)
					{
						for (const FRenderPoint& Pb : InB)
						{
							MaxGap = FMath::Max(MaxGap, FVector::Dist(Pa.Position, Pb.Position));
							MaxAngle = FMath::Max(MaxAngle, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Pa.Normal, Pb.Normal), -1.0, 1.0))));
						}
					}
				}
				if (Shared == 0) continue;
				TSharedPtr<FJsonObject> Seam = MakeShared<FJsonObject>();
				Seam->SetStringField(TEXT("a"), Pieces[A].Name);
				Seam->SetStringField(TEXT("b"), Pieces[B].Name);
				Seam->SetNumberField(TEXT("seamVertexCount"), Shared);
				// Same source vertex on both sides: identical position and skin weights in the source geometry.
				Seam->SetNumberField(TEXT("maxWeightDifference"), 0);
				if (Render)
				{
					Seam->SetNumberField(TEXT("maxGapMm"), MaxGap * 10.0);
					Seam->SetNumberField(TEXT("maxNormalAngleDeg"), MaxAngle);
				}
				SeamRows.Add(MakeShared<FJsonValueObject>(Seam));
			}
		}
	};

	if (bDryRun || Empty.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> Rows;
		for (int32 P = 0; P < Pieces.Num(); ++P)
		{
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("piece"), Pieces[P].Name);
			Row->SetStringField(TEXT("assetPath"), Paths[P]);
			Row->SetNumberField(TEXT("triangleCount"), PieceTriangles[P].Num());
			Row->SetNumberField(TEXT("vertexCount"), PieceVertices[P].Num());
			Rows.Add(MakeShared<FJsonValueObject>(Row));
		}
		Result->SetArrayField(TEXT("pieces"), Rows);
		AddSeams(nullptr);
		Result->SetArrayField(TEXT("seams"), SeamRows);
		Result->SetBoolField(TEXT("dryRun"), bDryRun);
		if (Empty.Num() > 0)
		{
			Result->SetBoolField(TEXT("success"), false);
			Result->SetStringField(TEXT("error"), FString::Printf(TEXT("No triangle went to %s, so nothing was written. pieces[].triangleCount shows where they went; change those pieces' bones, materialSlots or minShare."),
				*FString::Join(Empty, TEXT(", "))));
		}
		MCPSetNoRollback(Result, TEXT("Nothing was written."));
		return MCPResult(Result);
	}

	for (int32 P = 0; P < Pieces.Num(); ++P)
	{
		if (auto Error = CheckOutputPath(Paths[P], bReplace, Existing[P])) return Error;
	}

	TArray<TSharedPtr<FJsonValue>> Rows;
	TArray<TMultiMap<int32, FRenderPoint>> Render;
	Render.SetNum(Pieces.Num());
	bool bMeasured = true;
	TArray<TSharedPtr<FJsonValue>> Created;
	for (int32 P = 0; P < Pieces.Num(); ++P)
	{
		FBuilder Builder;
		Builder.Init(Whole, Ref);
		Builder.AppendTriangles(Whole, PieceTriangles[P]);
		const TArray<int32> SourceVertexOf = Builder.SourceVertexOf;
		const TArray<FSkeletalMaterial> Materials = FSlots(Source).Used(Builder.Out);
		USkeletalMesh* Mesh = WriteMesh(Source, Paths[P], MoveTemp(Builder.Out), Materials, bKeepNormals, Builder.Bounds, Existing[P]);
		bMeasured = RenderPointsBySource(Mesh, SourceVertexOf, Render[P]) && bMeasured;
		TSharedPtr<FJsonObject> Row = MeshRow(Mesh);
		Row->SetStringField(TEXT("piece"), Pieces[P].Name);
		SaveIfAsked(Mesh, bSave, Row);
		Rows.Add(MakeShared<FJsonValueObject>(Row));
		Created.Add(MakeShared<FJsonValueString>(Mesh->GetPathName()));
	}
	Result->SetArrayField(TEXT("pieces"), Rows);
	AddSeams(bMeasured ? &Render : nullptr);
	Result->SetArrayField(TEXT("seams"), SeamRows);
	Result->SetBoolField(TEXT("seamsMeasured"), bMeasured);
	Result->SetBoolField(TEXT("keepSeamNormals"), bKeepNormals);
	Result->SetBoolField(TEXT("dryRun"), false);
	MCPSetCreated(Result);
	auto Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("assetPaths"), Created);
	MCPSetRollback(Result, TEXT("delete_asset_batch"), Payload);
	return MCPResult(Result);
}

// ─────────────────────────────────────────────────────────────────────────────
// copy_skin_weights_from_reference and weld_skeletal_mesh_seams (#2206)
// ─────────────────────────────────────────────────────────────────────────────
namespace MCPSkeletalParts
{
	inline float Smoothstep(float From, float To, float X)
	{
		if (To <= From) return X >= To ? 1.0f : 0.0f;
		const float T = FMath::Clamp((X - From) / (To - From), 0.0f, 1.0f);
		return T * T * (3.0f - 2.0f * T);
	}
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::CopySkinWeightsFromReference(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPSkeletalParts;
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("referenceMesh"), TEXT("bones"), TEXT("includeDescendants"), TEXT("featherStart"),
		TEXT("featherEnd"), TEXT("maxDistanceCm"), TEXT("dryRun"), TEXT("save") });
	FString AssetPath, ReferencePath;
	if (auto Error = RequireString(Params, TEXT("assetPath"), AssetPath)) return Error;
	if (auto Error = RequireString(Params, TEXT("referenceMesh"), ReferencePath)) return Error;
	const bool bDescendants = OptionalBool(Params, TEXT("includeDescendants"), false);
	const float FeatherStart = static_cast<float>(OptionalNumber(Params, TEXT("featherStart"), 0.2));
	const float FeatherEnd = static_cast<float>(OptionalNumber(Params, TEXT("featherEnd"), 0.6));
	const double MaxDistance = OptionalNumber(Params, TEXT("maxDistanceCm"), 10.0);
	const bool bDryRun = OptionalBool(Params, TEXT("dryRun"), false);
	const bool bSave = OptionalBool(Params, TEXT("save"), true);
	if (FeatherStart < 0.0f || FeatherEnd > 1.0f || FeatherEnd < FeatherStart) return MCPError(TEXT("featherStart and featherEnd must satisfy 0 <= featherStart <= featherEnd <= 1"));
	if (MaxDistance <= 0.0) return MCPError(TEXT("maxDistanceCm must be above 0"));

	UObject* TargetObject = MCPLoadAssetObject(AssetPath);
	USkeletalMesh* Target = Cast<USkeletalMesh>(TargetObject);
	if (!Target) return TargetObject ? MCPAssetWrongTypeError(AssetPath, TargetObject, TEXT("SkeletalMesh")) : MCPError(FString::Printf(TEXT("SkeletalMesh not found: %s"), *AssetPath));
	FMeshDescription* Description = nullptr;
	if (auto Error = MCPSkinSection::SourceLod(Target, 0, Description)) return Error;
	USkeletalMesh* Reference = nullptr;
	const FMeshDescription* ReferenceDescription = nullptr;
	if (auto Error = LoadSource(ReferencePath, 0, Reference, ReferenceDescription)) return Error;
	if (Reference == Target) return MCPError(TEXT("referenceMesh must be another mesh than assetPath"));

	const FReferenceSkeleton& Ref = Target->GetRefSkeleton();
	const FReferenceSkeleton& RefOther = Reference->GetRefSkeleton();
	const TArray<FString> BoneNames = StringArray(Params, TEXT("bones"));
	if (BoneNames.Num() == 0) return MCPError(TEXT("bones must name the bones of the region whose weights come from the reference, such as [\"spine_03\", \"spine_04\", \"spine_05\"]"));
	TArray<FString> Unknown;
	const TBitArray<> Region = BoneSet(Ref, BoneNames, bDescendants, Unknown);
	if (Unknown.Num() > 0) return MCPError(FString::Printf(TEXT("bones names bones '%s' does not have: %s"), *Target->GetPathName(), *FString::Join(Unknown, TEXT(", "))));

	// Reference bone -> target bone by name, falling back to the nearest ancestor the target has.
	TArray<int32> ToTarget;
	TArray<FName> Unmapped;
	for (int32 Bone = 0; Bone < RefOther.GetRawBoneNum(); ++Bone)
	{
		int32 Mapped = INDEX_NONE;
		for (int32 Walk = Bone; Walk != INDEX_NONE && Mapped == INDEX_NONE; Walk = RefOther.GetRawParentIndex(Walk))
		{
			Mapped = Ref.FindRawBoneIndex(RefOther.GetBoneName(Walk));
		}
		if (Mapped != Bone && Ref.FindRawBoneIndex(RefOther.GetBoneName(Bone)) == INDEX_NONE) Unmapped.Add(RefOther.GetBoneName(Bone));
		ToTarget.Add(Mapped == INDEX_NONE ? 0 : Mapped);
	}
	TArray<FString> RegionNames;
	for (int32 Bone = 0; Bone < Ref.GetRawBoneNum(); ++Bone) if (Region[Bone]) RegionNames.Add(Ref.GetBoneName(Bone).ToString());
	TArray<FString> Ignored;
	const TBitArray<> ReferenceRegion = BoneSet(RefOther, RegionNames, false, Ignored);

	// The reference surface the region snaps to: its triangles with a corner mostly on the region's bones.
	FSkeletalMeshConstAttributes RA(*ReferenceDescription);
	const TVertexAttributesConstRef<FVector3f> RPositions = RA.GetVertexPositions();
	const FSkinWeightsVertexAttributesConstRef RWeights = RA.GetVertexSkinWeights();
	UE::Geometry::FDynamicMesh3 Surface;
	TArray<int32> Ids;
	Ids.Init(INDEX_NONE, ReferenceDescription->Vertices().GetArraySize());
	TArray<int32> SourceOfDynamic;
	TArray<FIntVector> Corners;
	for (const FTriangleID Triangle : ReferenceDescription->Triangles().GetElementIDs())
	{
		const TArrayView<const FVertexID> V = ReferenceDescription->GetTriangleVertices(Triangle);
		if (V.Num() != 3) continue;
		bool bInRegion = false;
		for (const FVertexID Corner : V) if (SetShare(RWeights.Get(Corner), ReferenceRegion) >= 0.5f) bInRegion = true;
		if (!bInRegion) continue;
		int32 D[3];
		for (int32 C = 0; C < 3; ++C)
		{
			int32& Id = Ids[V[C].GetValue()];
			if (Id == INDEX_NONE) Id = Surface.AppendVertex(FVector3d(RPositions[V[C]]));
			D[C] = Id;
		}
		const int32 Tid = Surface.AppendTriangle(UE::Geometry::FIndex3i(D[0], D[1], D[2]));
		if (Tid < 0) continue;
		if (Corners.Num() <= Tid) Corners.SetNum(Tid + 1);
		Corners[Tid] = FIntVector(V[0].GetValue(), V[1].GetValue(), V[2].GetValue());
	}
	if (Surface.TriangleCount() == 0)
	{
		return MCPError(FString::Printf(TEXT("No triangle of '%s' is weighted mostly to those bones, so there is no reference surface to copy from; check that it is skinned to bones with the same names"), *Reference->GetPathName()));
	}
	UE::Geometry::FDynamicMeshAABBTree3 Tree(&Surface, true);

	FSkeletalMeshConstAttributes TA(*Description);
	const TVertexAttributesConstRef<FVector3f> TPositions = TA.GetVertexPositions();
	const FSkinWeightsVertexAttributesConstRef TWeights = TA.GetVertexSkinWeights();
	struct FPlan
	{
		FVertexID Vertex;
		FBoneWeights Desired;
		TArray<TPair<FName, uint16>> Before;
		float Blend = 0.0f;
	};
	TArray<FPlan> Plans;
	int32 TooFar = 0;
	double MaxChange = 0.0;
	for (const FVertexID Vertex : Description->Vertices().GetElementIDs())
	{
		const FVertexBoneWeightsConst Own = TWeights.Get(Vertex);
		const float Blend = Smoothstep(FeatherStart, FeatherEnd, SetShare(Own, Region));
		if (Blend <= 0.0f) continue;
		const FVector3d P(TPositions[Vertex]);
		double DistSqr = 0.0;
		const int32 Tid = Tree.FindNearestTriangle(P, DistSqr);
		if (Tid == IndexConstants::InvalidID || DistSqr > MaxDistance * MaxDistance)
		{
			++TooFar;
			continue;
		}
		const UE::Geometry::FDistPoint3Triangle3d Query = UE::Geometry::TMeshQueries<UE::Geometry::FDynamicMesh3>::TriangleDistance(Surface, Tid, P);
		const FVector3d Bary = Query.TriangleBaryCoords;
		TMap<int32, float> Mixed;
		const int32 Corner[3] = { Corners[Tid].X, Corners[Tid].Y, Corners[Tid].Z };
		for (int32 C = 0; C < 3; ++C)
		{
			const FVertexBoneWeightsConst W = RWeights.Get(FVertexID(Corner[C]));
			float Total = 0.0f;
			for (int32 I = 0; I < W.Num(); ++I) Total += W[I].GetWeight();
			if (Total <= 0.0f) continue;
			for (int32 I = 0; I < W.Num(); ++I)
			{
				const int32 Bone = static_cast<int32>(W[I].GetBoneIndex());
				if (!ToTarget.IsValidIndex(Bone)) continue;
				Mixed.FindOrAdd(ToTarget[Bone]) += static_cast<float>(Bary[C]) * W[I].GetWeight() / Total * Blend;
			}
		}
		FPlan Plan;
		Plan.Vertex = Vertex;
		Plan.Blend = Blend;
		TMap<int32, float> OwnMap;
		for (int32 I = 0; I < Own.Num(); ++I)
		{
			const int32 Bone = static_cast<int32>(Own[I].GetBoneIndex());
			OwnMap.FindOrAdd(Bone) += Own[I].GetWeight();
			Mixed.FindOrAdd(Bone) += Own[I].GetWeight() * (1.0f - Blend);
			Plan.Before.Add(TPair<FName, uint16>(Ref.GetBoneName(Bone), Own[I].GetRawWeight()));
		}
		TArray<FBoneWeight> Weights;
		for (const TPair<int32, float>& Pair : Mixed)
		{
			if (Pair.Value > 0.0f) Weights.Add(FBoneWeight(static_cast<FBoneIndexType>(Pair.Key), Pair.Value));
			MaxChange = FMath::Max(MaxChange, static_cast<double>(FMath::Abs(Pair.Value - OwnMap.FindRef(Pair.Key))));
		}
		if (Weights.Num() == 0) continue;
		Plan.Desired = FBoneWeights::Create(Weights);
		Plans.Add(MoveTemp(Plan));
	}

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), Target->GetPathName());
	Result->SetStringField(TEXT("referenceMesh"), Reference->GetPathName());
	Result->SetNumberField(TEXT("referenceTriangles"), Surface.TriangleCount());
	Result->SetNumberField(TEXT("changedVertices"), Plans.Num());
	Result->SetNumberField(TEXT("fullyCopiedVertices"), Plans.FilterByPredicate([](const FPlan& P) { return P.Blend >= 1.0f; }).Num());
	Result->SetNumberField(TEXT("featheredVertices"), Plans.FilterByPredicate([](const FPlan& P) { return P.Blend < 1.0f; }).Num());
	Result->SetNumberField(TEXT("tooFarVertices"), TooFar);
	Result->SetNumberField(TEXT("maxWeightChange"), MaxChange);
	if (Unmapped.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> Names;
		for (const FName& Name : Unmapped) Names.Add(MakeShared<FJsonValueString>(Name.ToString()));
		Result->SetArrayField(TEXT("referenceBonesMovedToAncestor"), Names);
	}
	if (bDryRun || Plans.Num() == 0)
	{
		Result->SetBoolField(TEXT("dryRun"), bDryRun);
		MCPSetNoRollback(Result, TEXT("Nothing was written."));
		return MCPResult(Result);
	}
	if (auto Blocked = MCPAssetWriteBlockedError(Target, Target->GetPathName(), TEXT("copy skin weights"))) return Blocked;

	MCPSkinSection::FSnapshot Snapshot;
	Snapshot.AssetPath = Target->GetPathName();
	Snapshot.LodIndex = 0;
	Snapshot.CreatedBy = TEXT("copy_skin_weights_from_reference");
	for (const FPlan& Plan : Plans)
	{
		MCPSkinSection::FSnapshotVertex& Row = Snapshot.Vertices.AddDefaulted_GetRef();
		Row.Id = Plan.Vertex.GetValue();
		Row.Weights = Plan.Before;
	}
	FString SnapshotPath, SnapshotError;
	if (!MCPSkinSection::WriteSnapshot(Snapshot, SnapshotPath, SnapshotError))
	{
		return MCPError(FString::Printf(TEXT("The rollback snapshot could not be written, so nothing was changed: %s"), *SnapshotError));
	}
	{
		FScopedTransaction Transaction(NSLOCTEXT("UEMCP", "CopySkinWeightsFromReference", "Copy Skin Weights From Reference"));
		Target->Modify();
		Target->ModifyMeshDescription(0);
		FSkinWeightsVertexAttributesRef Writable = FSkeletalMeshAttributes(*Description).GetVertexSkinWeights();
		for (const FPlan& Plan : Plans) Writable.Set(Plan.Vertex, Plan.Desired);
		if (!MCPSkinSection::CommitAndBuild(Target, 0, false))
		{
			return MCPError(FString::Printf(TEXT("Failed to commit the weights to '%s'; restore_skeletal_mesh_snapshot with %s puts the previous ones back"), *Target->GetPathName(), *SnapshotPath));
		}
	}
	Result->SetBoolField(TEXT("dryRun"), false);
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("snapshotPath"), SnapshotPath);
	auto Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("snapshotPath"), SnapshotPath);
	Payload->SetBoolField(TEXT("save"), bSave);
	MCPSetRollback(Result, TEXT("restore_skeletal_mesh_snapshot"), Payload);
	TSharedPtr<FJsonObject> Saved = Result;
	SaveIfAsked(Target, bSave, Saved);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::WeldSkeletalMeshSeams(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPSkeletalParts;
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("lodIndex"), TEXT("weldToleranceCm"), TEXT("recomputeNormals"), TEXT("dryRun"), TEXT("save") });
	FString AssetPath;
	if (auto Error = RequireString(Params, TEXT("assetPath"), AssetPath)) return Error;
	const int32 LodIndex = OptionalInt(Params, TEXT("lodIndex"), 0);
	const double Tolerance = OptionalNumber(Params, TEXT("weldToleranceCm"), 0.001);
	const bool bNormals = OptionalBool(Params, TEXT("recomputeNormals"), true);
	const bool bDryRun = OptionalBool(Params, TEXT("dryRun"), false);
	const bool bSave = OptionalBool(Params, TEXT("save"), true);
	if (Tolerance < 0.0) return MCPError(TEXT("weldToleranceCm must be 0 or more (0 welds nothing)"));
	UObject* Object = MCPLoadAssetObject(AssetPath);
	USkeletalMesh* Mesh = Cast<USkeletalMesh>(Object);
	if (!Mesh) return Object ? MCPAssetWrongTypeError(AssetPath, Object, TEXT("SkeletalMesh")) : MCPError(FString::Printf(TEXT("SkeletalMesh not found: %s"), *AssetPath));
	FMeshDescription* Description = nullptr;
	if (auto Error = MCPSkinSection::SourceLod(Mesh, LodIndex, Description)) return Error;
	if (Mesh->GetMorphTargets().Num() > 0)
	{
		return MCPError(FString::Printf(TEXT("'%s' has %d morph target(s), which a rebuilt source LOD would lose; nothing was changed. Weld a copy made with create_skeletal_mesh_from_parts (it carries no morph targets), or remove the morph targets first."),
			*Mesh->GetPathName(), Mesh->GetMorphTargets().Num()));
	}

	// Vertices at one position (within the tolerance) become one vertex; the first keeps its weights.
	const TVertexAttributesConstRef<FVector3f> Positions = FSkeletalMeshConstAttributes(*Description).GetVertexPositions();
	TArray<int32> Canonical;
	Canonical.SetNum(Description->Vertices().GetArraySize());
	for (int32 I = 0; I < Canonical.Num(); ++I) Canonical[I] = I;
	int32 Welded = 0;
	if (Tolerance > 0.0)
	{
		TMap<FIntVector, TArray<int32>> Cells;
		const double Cell = Tolerance * 2.0;
		for (const FVertexID Vertex : Description->Vertices().GetElementIDs())
		{
			const FVector P(Positions[Vertex]);
			const FIntVector Key(FMath::FloorToInt(P.X / Cell), FMath::FloorToInt(P.Y / Cell), FMath::FloorToInt(P.Z / Cell));
			int32 Match = INDEX_NONE;
			for (int32 Dx = -1; Dx <= 1 && Match == INDEX_NONE; ++Dx)
				for (int32 Dy = -1; Dy <= 1 && Match == INDEX_NONE; ++Dy)
					for (int32 Dz = -1; Dz <= 1 && Match == INDEX_NONE; ++Dz)
					{
						if (const TArray<int32>* Found = Cells.Find(Key + FIntVector(Dx, Dy, Dz)))
						{
							for (const int32 Other : *Found)
							{
								if (FVector::Dist(P, FVector(Positions[FVertexID(Other)])) <= Tolerance)
								{
									Match = Other;
									break;
								}
							}
						}
					}
			if (Match != INDEX_NONE)
			{
				Canonical[Vertex.GetValue()] = Match;
				++Welded;
			}
			else
			{
				Cells.FindOrAdd(Key).Add(Vertex.GetValue());
			}
		}
	}

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), Mesh->GetPathName());
	Result->SetNumberField(TEXT("lodIndex"), LodIndex);
	Result->SetNumberField(TEXT("verticesBefore"), Description->Vertices().Num());
	Result->SetNumberField(TEXT("weldedVertices"), Welded);
	if (bDryRun)
	{
		Result->SetNumberField(TEXT("verticesAfter"), Description->Vertices().Num() - Welded);
		Result->SetBoolField(TEXT("dryRun"), true);
		MCPSetNoRollback(Result, TEXT("Nothing was written."));
		return MCPResult(Result);
	}
	if (auto Blocked = MCPAssetWriteBlockedError(Mesh, Mesh->GetPathName(), TEXT("weld seams"))) return Blocked;

	TArray<FTriangleID> Triangles;
	for (const FTriangleID Triangle : Description->Triangles().GetElementIDs()) Triangles.Add(Triangle);
	FBuilder Builder;
	Builder.Init(*Description, Mesh->GetRefSkeleton());
	Builder.AppendTriangles(*Description, Triangles, &Canonical);
	if (bNormals)
	{
		FStaticMeshOperations::ComputeTriangleTangentsAndNormals(Builder.Out);
		FStaticMeshOperations::ComputeTangentsAndNormals(Builder.Out, EComputeNTBsFlags::Normals | EComputeNTBsFlags::Tangents | EComputeNTBsFlags::WeightedNTBs | EComputeNTBsFlags::UseMikkTSpace);
	}
	const int32 After = Builder.Out.Vertices().Num();
	{
		FScopedTransaction Transaction(NSLOCTEXT("UEMCP", "WeldSkeletalMeshSeams", "Weld Skeletal Mesh Seams"));
		Mesh->Modify();
		Mesh->ModifyMeshDescription(LodIndex);
		*Description = MoveTemp(Builder.Out);
		if (bNormals)
		{
			if (FSkeletalMeshLODInfo* Info = Mesh->GetLODInfo(LodIndex))
			{
				// The normals computed here over the welded mesh are the ones drawn.
				Info->BuildSettings.bRecomputeNormals = false;
				Info->BuildSettings.bRecomputeTangents = false;
			}
		}
		if (!MCPSkinSection::CommitAndBuild(Mesh, LodIndex, false, true))
		{
			return MCPError(FString::Printf(TEXT("Failed to commit LOD %d of '%s'; undo the transaction to put it back"), LodIndex, *Mesh->GetPathName()));
		}
	}
	Result->SetNumberField(TEXT("verticesAfter"), After);
	Result->SetNumberField(TEXT("collapsedTriangles"), Builder.CollapsedTriangles);
	Result->SetBoolField(TEXT("normalsRecomputed"), bNormals);
	Result->SetBoolField(TEXT("dryRun"), false);
	MCPSetUpdated(Result);
	MCPSetNoRollback(Result, TEXT("The source LOD was rebuilt with welded vertices; editor undo restores it. Skin weight profiles other than the default are not carried over."));
	SaveIfAsked(Mesh, bSave, Result);
	return MCPResult(Result);
}
