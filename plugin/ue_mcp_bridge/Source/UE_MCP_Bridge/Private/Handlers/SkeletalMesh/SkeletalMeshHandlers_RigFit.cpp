// fit_rigged_mesh_to_skeleton (#2191): put a rigged character whose bone names
// match a project skeleton onto that skeleton, so the project's animation
// blueprints, montages and sockets work on it unchanged. A member of
// FSkeletalMeshHandlers in its own translation unit; registration stays in
// SkeletalMeshHandlers.cpp.
//
// The fit runs in the editor, in these steps:
//   1. Import the source file through Interchange into a scratch folder.
//   2. Turn and scale the source onto the reference: forward and up axes and the
//      height are read from both rigs (HandlerRigCompare.h), never assumed.
//   3. Pose the source so each bone points where the reference's does: every
//      matched bone turns so the offsets to its matched children line up with the
//      reference's (a best-fit rotation when it has several children, which also
//      turns a hand to its fingers), and the pose is baked into the geometry by
//      linear blend skinning.
//   4. Copy the reference skeleton and put each matched bone's joint on the posed
//      source joint, keeping the reference's bone frame and roll. A bone the source
//      lacks is placed: an IK bone on the bone it names, a twist or corrective
//      bone at the same fraction along the source limb, any other at its
//      reference offset from its parent scaled by the parent's length ratio.
//   5. Skin the baked geometry to that skeleton by bone name; a weight group with
//      no bone of that name moves to its nearest ancestor that has one.
//   6. Write one SkeletalMesh per piece on the target skeleton, move the imported
//      materials and textures beside them, and delete the rest of the import.

#include "SkeletalMeshHandlers.h"
#include "HandlerUtils.h"
#include "HandlerRigCompare.h"
#include "HandlerRigImport.h"

#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "BoneWeights.h"
#include "MeshDescription.h"
#include "ObjectTools.h"
#include "ReferenceSkeleton.h"
#include "RenderingThread.h"
#include "SkeletalMeshAttributes.h"
#include "UObject/Package.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

// Named, not anonymous: the module is a unity build and anonymous namespaces
// from neighbouring files merge.
namespace MCPRigFit
{
	using MCPRigCompare::FRig;

	/**
	 * The rotation that best turns the From directions onto the To directions
	 * (Horn's quaternion method, the largest eigenvector found by power iteration).
	 * One direction, or directions that are all parallel, give the shortest turn.
	 */
	inline FQuat BestRotation(const TArray<FVector>& From, const TArray<FVector>& To)
	{
		TArray<FVector> A, B;
		for (int32 Index = 0; Index < From.Num(); ++Index)
		{
			const FVector FromDir = From[Index].GetSafeNormal();
			const FVector ToDir = To[Index].GetSafeNormal();
			if (FromDir.IsNearlyZero() || ToDir.IsNearlyZero()) continue;
			A.Add(FromDir);
			B.Add(ToDir);
		}
		if (A.IsEmpty()) return FQuat::Identity;
		FVector MeanA = FVector::ZeroVector, MeanB = FVector::ZeroVector;
		for (int32 Index = 0; Index < A.Num(); ++Index) { MeanA += A[Index]; MeanB += B[Index]; }
		const FQuat Shortest = (!MeanA.IsNearlyZero() && !MeanB.IsNearlyZero())
			? FQuat::FindBetweenNormals(MeanA.GetSafeNormal(), MeanB.GetSafeNormal())
			: FQuat::FindBetweenNormals(A[0], B[0]);
		bool bParallel = true;
		for (const FVector& Dir : A) bParallel &= FVector::DotProduct(Dir, A[0]) > 0.996;
		if (A.Num() == 1 || bParallel) return FQuat::FindBetweenNormals(A[0], B[0]);

		double S[3][3] = {};
		for (int32 Index = 0; Index < A.Num(); ++Index)
		{
			for (int32 Row = 0; Row < 3; ++Row)
			{
				for (int32 Col = 0; Col < 3; ++Col) S[Row][Col] += A[Index][Row] * B[Index][Col];
			}
		}
		const double N[4][4] = {
			{ S[0][0] + S[1][1] + S[2][2], S[1][2] - S[2][1], S[2][0] - S[0][2], S[0][1] - S[1][0] },
			{ S[1][2] - S[2][1], S[0][0] - S[1][1] - S[2][2], S[0][1] + S[1][0], S[2][0] + S[0][2] },
			{ S[2][0] - S[0][2], S[0][1] + S[1][0], -S[0][0] + S[1][1] - S[2][2], S[1][2] + S[2][1] },
			{ S[0][1] - S[1][0], S[2][0] + S[0][2], S[1][2] + S[2][1], -S[0][0] - S[1][1] + S[2][2] },
		};
		double Shift = 0.0;
		for (int32 Row = 0; Row < 4; ++Row) for (int32 Col = 0; Col < 4; ++Col) Shift += FMath::Abs(N[Row][Col]);
		// Start from the shortest turn between the means: power iteration converges from any start with
		// a component along the answer, and this one is usually close to it.
		double Q[4] = { Shortest.W, Shortest.X, Shortest.Y, Shortest.Z };
		for (int32 Iteration = 0; Iteration < 200; ++Iteration)
		{
			double Next[4];
			for (int32 Row = 0; Row < 4; ++Row)
			{
				Next[Row] = Shift * Q[Row];
				for (int32 Col = 0; Col < 4; ++Col) Next[Row] += N[Row][Col] * Q[Col];
			}
			const double Length = FMath::Sqrt(Next[0] * Next[0] + Next[1] * Next[1] + Next[2] * Next[2] + Next[3] * Next[3]);
			if (Length < UE_DOUBLE_SMALL_NUMBER) break;
			for (int32 Row = 0; Row < 4; ++Row) Q[Row] = Next[Row] / Length;
		}
		return FQuat(Q[1], Q[2], Q[3], Q[0]).GetNormalized();
	}

	/** The source posed onto the reference, in the reference's component space. */
	struct FPose
	{
		/** Source bind joint after the turn and scale onto the reference. */
		TArray<FVector> Bind;
		/** Source joint once posed. */
		TArray<FVector> Posed;
		/** Component-space rotation each bone carries its vertices through. */
		TArray<FQuat> Turn;
		/** Source bone frame after the turn onto the reference, before posing. */
		TArray<FQuat> BindFrame;

		/** Where a bind-pose point skinned rigidly to Bone goes. */
		FVector Skin(int32 Bone, const FVector& P) const { return Posed[Bone] + Turn[Bone].RotateVector(P - Bind[Bone]); }
	};

	/** Poses Source (aligned by Align) so every matched bone points where its Reference counterpart does. */
	inline FPose PoseOnto(const FRig& Source, const FRig& Reference, const MCPRigCompare::FAlign& Align)
	{
		FPose Pose;
		const int32 Count = Source.Num();
		Pose.Bind.SetNum(Count);
		Pose.Posed.SetNum(Count);
		Pose.Turn.SetNum(Count);
		Pose.BindFrame.SetNum(Count);
		for (int32 Bone = 0; Bone < Count; ++Bone)
		{
			Pose.Bind[Bone] = Align.Point(Source.Joint(Bone));
			Pose.BindFrame[Bone] = Align.Frame(Source.Component[Bone].GetRotation());
		}
		for (int32 Bone = 0; Bone < Count; ++Bone)
		{
			const int32 Parent = Source.Parents[Bone];
			const FQuat Inherited = Parent == INDEX_NONE ? FQuat::Identity : Pose.Turn[Parent];
			Pose.Posed[Bone] = Parent == INDEX_NONE
				? Pose.Bind[Bone]
				: Pose.Posed[Parent] + Inherited.RotateVector(Pose.Bind[Bone] - Pose.Bind[Parent]);

			FQuat Local = FQuat::Identity;
			const int32 RefBone = Reference.Find(Source.Names[Bone]);
			if (RefBone != INDEX_NONE)
			{
				TArray<FVector> From, To;
				for (const int32 Child : Source.Children[Bone])
				{
					const int32 RefChild = Reference.Find(Source.Names[Child]);
					if (RefChild == INDEX_NONE) continue;
					From.Add(Inherited.RotateVector(Pose.Bind[Child] - Pose.Bind[Bone]));
					To.Add(Reference.Joint(RefChild) - Reference.Joint(RefBone));
				}
				if (!From.IsEmpty()) Local = BestRotation(From, To);
			}
			Pose.Turn[Bone] = (Local * Inherited).GetNormalized();
		}
		return Pose;
	}

	/** How each reference bone was placed in the fitted skeleton. */
	struct FPlacement
	{
		TArray<FTransform> Component;
		TArray<FString> Rule; // "kept" for a matched bone, else "ik", "limb" or "parentOffset"
		TArray<double> Ratio;
	};

	inline bool IsIkBone(const FName Name)
	{
		return Name.ToString().StartsWith(TEXT("ik_"), ESearchCase::IgnoreCase);
	}

	/** The fitted reference skeleton: reference frames, joints on the posed source. */
	inline FPlacement PlaceSkeleton(const FRig& Reference, const FRig& Source, const FPose& Pose, double OverallRatio)
	{
		const int32 Count = Reference.Num();
		FPlacement Out;
		Out.Component.SetNum(Count);
		Out.Rule.SetNum(Count);
		Out.Ratio.Init(OverallRatio, Count);
		TArray<bool> Placed;
		Placed.Init(false, Count);
		TArray<int32> SourceOf;
		SourceOf.Init(INDEX_NONE, Count);
		for (int32 Bone = 0; Bone < Count; ++Bone)
		{
			SourceOf[Bone] = Source.Find(Reference.Names[Bone]);
			Out.Component[Bone].SetRotation(Reference.Component[Bone].GetRotation());
			if (SourceOf[Bone] != INDEX_NONE)
			{
				Out.Component[Bone].SetLocation(Pose.Posed[SourceOf[Bone]]);
				Out.Rule[Bone] = TEXT("kept");
				Placed[Bone] = true;
			}
		}
		// Length ratio of each matched bone: its fitted span to its matched children over the reference's.
		for (int32 Bone = 0; Bone < Count; ++Bone)
		{
			const int32 Parent = Reference.Parents[Bone];
			double Fitted = 0.0, Original = 0.0;
			if (Placed[Bone])
			{
				for (const int32 Child : Reference.Children[Bone])
				{
					if (!Placed[Child]) continue;
					Fitted += FVector::Dist(Out.Component[Child].GetLocation(), Out.Component[Bone].GetLocation());
					Original += FVector::Dist(Reference.Joint(Child), Reference.Joint(Bone));
				}
			}
			Out.Ratio[Bone] = Original > KINDA_SMALL_NUMBER ? Fitted / Original : (Parent == INDEX_NONE ? OverallRatio : Out.Ratio[Parent]);
		}
		auto PlaceFromParent = [&](int32 Bone)
		{
			const int32 Parent = Reference.Parents[Bone];
			const FVector Offset = Reference.Joint(Bone) - (Parent == INDEX_NONE ? FVector::ZeroVector : Reference.Joint(Parent));
			if (Parent == INDEX_NONE)
			{
				Out.Component[Bone].SetLocation(Offset * OverallRatio);
				Out.Rule[Bone] = TEXT("parentOffset");
				return;
			}
			const FVector ParentFit = Out.Component[Parent].GetLocation();
			// Along the parent's limb: the fraction along the segment to the parent's matched child, with the
			// sideways offset scaled. This is where twist and corrective bones sit.
			for (const int32 Sibling : Reference.Children[Parent])
			{
				if (Sibling == Bone || SourceOf[Sibling] == INDEX_NONE) continue;
				const FVector Segment = Reference.Joint(Sibling) - Reference.Joint(Parent);
				const double LengthSq = Segment.SizeSquared();
				if (LengthSq < KINDA_SMALL_NUMBER) continue;
				const double T = FVector::DotProduct(Offset, Segment) / LengthSq;
				const FVector Side = Offset - T * Segment;
				if (T < -0.05 || T > 1.2 || Side.Size() > 0.35 * FMath::Sqrt(LengthSq)) continue;
				const FVector FitSegment = Out.Component[Sibling].GetLocation() - ParentFit;
				Out.Component[Bone].SetLocation(ParentFit + T * FitSegment + Side * Out.Ratio[Parent]);
				Out.Rule[Bone] = TEXT("limb");
				Out.Ratio[Bone] = Out.Ratio[Parent];
				return;
			}
			Out.Component[Bone].SetLocation(ParentFit + Offset * Out.Ratio[Parent]);
			Out.Rule[Bone] = TEXT("parentOffset");
			Out.Ratio[Bone] = Out.Ratio[Parent];
		};
		// Bones the source lacks, parents first; IK bones last, once what they follow is placed.
		for (int32 Bone = 0; Bone < Count; ++Bone)
		{
			if (Placed[Bone] || IsIkBone(Reference.Names[Bone])) continue;
			PlaceFromParent(Bone);
			Placed[Bone] = true;
		}
		for (int32 Bone = 0; Bone < Count; ++Bone)
		{
			if (Placed[Bone]) continue;
			const FString Name = Reference.Names[Bone].ToString();
			FString Followed = Name.RightChop(3);
			if (Followed.Contains(TEXT("gun"), ESearchCase::IgnoreCase)) Followed = TEXT("hand_r");
			const int32 Target = Reference.Find(FName(*Followed));
			if (Target != INDEX_NONE && Target != Bone && Placed[Target] && !IsIkBone(Reference.Names[Target]))
			{
				Out.Component[Bone].SetLocation(Out.Component[Target].GetLocation());
				Out.Rule[Bone] = TEXT("ik");
				const int32 Parent = Reference.Parents[Bone];
				Out.Ratio[Bone] = Parent == INDEX_NONE ? OverallRatio : Out.Ratio[Parent];
			}
			else
			{
				PlaceFromParent(Bone);
			}
			Placed[Bone] = true;
		}
		return Out;
	}

	/** One output mesh: its name, the imported meshes it is built from and their node names. */
	struct FPiece
	{
		FString Name;
		FString AssetName;
		TArray<USkeletalMesh*> Meshes;
		TArray<FString> Nodes;
		/** Material slots to take from a mesh, when a node was matched by slot; absent or empty takes the whole mesh. */
		TMap<USkeletalMesh*, TSet<FName>> Slots;
	};

	/** The weight one source bone group carried, and the reference bone it went to. */
	struct FUnmatched
	{
		FName MovedTo;
		int32 Vertices = 0;
		double Weight = 0.0;
	};

	/**
	 * The baked, reskinned geometry of every mesh in a piece, in one MeshDescription
	 * on the fitted skeleton. Polygon groups merge by material slot name.
	 */
	inline FMeshDescription BuildPiece(
		const FPiece& Piece,
		const FRig& Source,
		const FRig& Reference,
		const FPose& Pose,
		const MCPRigCompare::FAlign& Align,
		const FPlacement& Placement,
		TMap<FName, FUnmatched>& Unmatched,
		FBox& OutBounds)
	{
		FMeshDescription Out;
		FSkeletalMeshAttributes Attributes(Out);
		Attributes.Register();
		int32 UVChannels = 1;
		for (USkeletalMesh* Mesh : Piece.Meshes)
		{
			if (const FMeshDescription* Description = Mesh->GetMeshDescription(0))
			{
				UVChannels = FMath::Max(UVChannels, FSkeletalMeshConstAttributes(*Description).GetVertexInstanceUVs().GetNumChannels());
			}
		}
		Out.SetNumUVChannels(UVChannels);
		Attributes.GetVertexInstanceUVs().SetNumChannels(UVChannels);

		TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector3f> Tangents = Attributes.GetVertexInstanceTangents();
		TVertexInstanceAttributesRef<float> Signs = Attributes.GetVertexInstanceBinormalSigns();
		TVertexInstanceAttributesRef<FVector4f> Colors = Attributes.GetVertexInstanceColors();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
		TPolygonGroupAttributesRef<FName> SlotNames = Attributes.GetPolygonGroupMaterialSlotNames();
		FSkinWeightsVertexAttributesRef Weights = Attributes.GetVertexSkinWeights();
		TMap<FName, FPolygonGroupID> Groups;
		OutBounds = FBox(ForceInit);

		for (USkeletalMesh* Mesh : Piece.Meshes)
		{
			const FMeshDescription* Description = Mesh->GetMeshDescription(0);
			if (!Description) continue;
			FSkeletalMeshConstAttributes In(*Description);
			const TVertexAttributesConstRef<FVector3f> InPositions = In.GetVertexPositions();
			const TVertexInstanceAttributesConstRef<FVector3f> InNormals = In.GetVertexInstanceNormals();
			const TVertexInstanceAttributesConstRef<FVector3f> InTangents = In.GetVertexInstanceTangents();
			const TVertexInstanceAttributesConstRef<float> InSigns = In.GetVertexInstanceBinormalSigns();
			const TVertexInstanceAttributesConstRef<FVector4f> InColors = In.GetVertexInstanceColors();
			const TVertexInstanceAttributesConstRef<FVector2f> InUVs = In.GetVertexInstanceUVs();
			const TPolygonGroupAttributesConstRef<FName> InSlots = In.GetPolygonGroupMaterialSlotNames();
			const FSkinWeightsVertexAttributesConstRef InWeights = In.GetVertexSkinWeights();

			// This mesh's bone indices, by name, into the shared source rig, and the reference bone each
			// source bone's weight lands on: its own name, else its nearest ancestor's that the reference has.
			const FReferenceSkeleton& MeshRef = Mesh->GetRefSkeleton();
			TArray<int32> ToSource, ToReference;
			for (int32 Bone = 0; Bone < MeshRef.GetRawBoneNum(); ++Bone)
			{
				const int32 SourceBone = Source.Find(MeshRef.GetBoneName(Bone));
				ToSource.Add(SourceBone);
				int32 Target = INDEX_NONE;
				for (int32 Walk = SourceBone; Walk != INDEX_NONE && Target == INDEX_NONE; Walk = Source.Parents[Walk])
				{
					Target = Reference.Find(Source.Names[Walk]);
				}
				ToReference.Add(Target == INDEX_NONE ? 0 : Target);
			}

			// A piece named by material slot takes only those polygon groups and the vertices they use.
			const TSet<FName>* Filter = Piece.Slots.Find(Mesh);
			if (Filter && Filter->IsEmpty()) Filter = nullptr;
			auto Wanted = [&](const FPolygonGroupID Group) { return !Filter || (InSlots.IsValid() && Filter->Contains(InSlots[Group])); };
			TSet<FVertexID> Used;
			if (Filter)
			{
				for (const FPolygonGroupID Group : Description->PolygonGroups().GetElementIDs())
				{
					if (!Wanted(Group)) continue;
					for (const FTriangleID Triangle : Description->GetPolygonGroupTriangles(Group))
					{
						for (const FVertexID Corner : Description->GetTriangleVertices(Triangle)) Used.Add(Corner);
					}
				}
			}

			TMap<FVertexID, FVertexID> VertexMap;
			for (const FVertexID Vertex : Description->Vertices().GetElementIDs())
			{
				if (Filter && !Used.Contains(Vertex)) continue;
				const FVector Aligned = Align.Point(FVector(InPositions[Vertex]));
				FVector Baked = FVector::ZeroVector;
				double Total = 0.0;
				TMap<int32, float> Combined;
				const FVertexBoneWeightsConst Influences = InWeights.Get(Vertex);
				for (int32 Influence = 0; Influence < Influences.Num(); ++Influence)
				{
					const int32 MeshBone = static_cast<int32>(Influences[Influence].GetBoneIndex());
					const float Weight = Influences[Influence].GetWeight();
					if (Weight <= 0.0f || !ToSource.IsValidIndex(MeshBone)) continue;
					const int32 SourceBone = ToSource[MeshBone];
					if (SourceBone != INDEX_NONE)
					{
						Baked += Pose.Skin(SourceBone, Aligned) * Weight;
						Total += Weight;
					}
					const FName Name = MeshRef.GetBoneName(MeshBone);
					if (Reference.Find(Name) == INDEX_NONE)
					{
						FUnmatched& Entry = Unmatched.FindOrAdd(Name);
						Entry.MovedTo = Reference.Names[ToReference[MeshBone]];
						++Entry.Vertices;
						Entry.Weight += Weight;
					}
					Combined.FindOrAdd(ToReference[MeshBone]) += Weight;
				}
				Baked = Total > 0.0 ? Baked / Total : Aligned;

				const FVertexID NewVertex = Out.CreateVertex();
				VertexMap.Add(Vertex, NewVertex);
				Positions[NewVertex] = FVector3f(Baked);
				OutBounds += Baked;
				TArray<UE::AnimationCore::FBoneWeight> NewWeights;
				for (const TPair<int32, float>& Pair : Combined)
				{
					NewWeights.Add(UE::AnimationCore::FBoneWeight(static_cast<FBoneIndexType>(Pair.Key), Pair.Value));
				}
				if (NewWeights.IsEmpty()) NewWeights.Add(UE::AnimationCore::FBoneWeight(0, 1.0f));
				Weights.Set(NewVertex, UE::AnimationCore::FBoneWeights::Create(NewWeights));
			}

			TMap<FVertexInstanceID, FVertexInstanceID> InstanceMap;
			for (const FVertexInstanceID Instance : Description->VertexInstances().GetElementIDs())
			{
				const FVertexID Vertex = Description->GetVertexInstanceVertex(Instance);
				const FVertexID* NewVertex = VertexMap.Find(Vertex);
				if (!NewVertex) continue;
				// The turn each instance's frame takes is its vertex's blended bone turn after the alignment.
				FQuat Blend(0.0, 0.0, 0.0, 0.0);
				const FVertexBoneWeightsConst Influences = InWeights.Get(Vertex);
				for (int32 Influence = 0; Influence < Influences.Num(); ++Influence)
				{
					const int32 MeshBone = static_cast<int32>(Influences[Influence].GetBoneIndex());
					if (!ToSource.IsValidIndex(MeshBone) || ToSource[MeshBone] == INDEX_NONE) continue;
					FQuat Turn = Pose.Turn[ToSource[MeshBone]];
					if ((Blend | Turn) < 0.0) Turn = -Turn;
					Blend = Blend + Turn * Influences[Influence].GetWeight();
				}
				Blend = Blend.SizeSquared() > UE_SMALL_NUMBER ? Blend.GetNormalized() : FQuat::Identity;
				const FQuat Frame = (Blend * Align.Rotation).GetNormalized();

				const FVertexInstanceID NewInstance = Out.CreateVertexInstance(*NewVertex);
				InstanceMap.Add(Instance, NewInstance);
				if (InNormals.IsValid()) Normals[NewInstance] = FVector3f(Frame.RotateVector(FVector(InNormals[Instance])));
				if (InTangents.IsValid()) Tangents[NewInstance] = FVector3f(Frame.RotateVector(FVector(InTangents[Instance])));
				if (InSigns.IsValid()) Signs[NewInstance] = InSigns[Instance];
				if (InColors.IsValid()) Colors[NewInstance] = InColors[Instance];
				if (InUVs.IsValid())
				{
					for (int32 Channel = 0; Channel < FMath::Min(InUVs.GetNumChannels(), UVChannels); ++Channel)
					{
						UVs.Set(NewInstance, Channel, InUVs.Get(Instance, Channel));
					}
				}
			}

			for (const FPolygonGroupID Group : Description->PolygonGroups().GetElementIDs())
			{
				if (!Wanted(Group)) continue;
				const FName Slot = InSlots.IsValid() ? InSlots[Group] : NAME_None;
				FPolygonGroupID* Found = Groups.Find(Slot);
				FPolygonGroupID Target;
				if (Found)
				{
					Target = *Found;
				}
				else
				{
					Target = Out.CreatePolygonGroup();
					SlotNames[Target] = Slot;
					Groups.Add(Slot, Target);
				}
				for (const FTriangleID Triangle : Description->GetPolygonGroupTriangles(Group))
				{
					const TArrayView<const FVertexInstanceID> Corners = Description->GetTriangleVertexInstances(Triangle);
					if (Corners.Num() != 3) continue;
					TArray<FVertexInstanceID, TInlineAllocator<3>> NewCorners;
					for (const FVertexInstanceID Corner : Corners)
					{
						if (const FVertexInstanceID* Mapped = InstanceMap.Find(Corner)) NewCorners.Add(*Mapped);
					}
					if (NewCorners.Num() == 3) Out.CreateTriangle(Target, NewCorners);
				}
			}
		}

		if (Attributes.HasBones())
		{
			Attributes.ReserveNewBones(Reference.Num());
			FSkeletalMeshAttributes::FBoneNameAttributesRef BoneNames = Attributes.GetBoneNames();
			FSkeletalMeshAttributes::FBoneParentIndexAttributesRef BoneParents = Attributes.GetBoneParentIndices();
			FSkeletalMeshAttributes::FBonePoseAttributesRef BonePoses = Attributes.GetBonePoses();
			for (int32 Bone = 0; Bone < Reference.Num(); ++Bone)
			{
				const FBoneID Id = Attributes.CreateBone();
				const int32 Parent = Reference.Parents[Bone];
				BoneNames.Set(Id, Reference.Names[Bone]);
				BoneParents.Set(Id, Parent);
				BonePoses.Set(Id, Parent == INDEX_NONE
					? Placement.Component[Bone]
					: Placement.Component[Bone].GetRelativeTransform(Placement.Component[Parent]));
			}
		}
		return Out;
	}

	/** Reads one piece's node names from Params.pieceNodes. */
	inline TSharedPtr<FJsonValue> ParsePieces(const TSharedPtr<FJsonObject>& Params, TArray<TPair<FString, TArray<FString>>>& Out)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Params->TryGetObjectField(TEXT("pieceNodes"), Object) || !Object || !Object->IsValid())
		{
			return MCPError(TEXT("pieceNodes must be an object mapping each piece name to an array of node names"));
		}
		for (const auto& Pair : (*Object)->Values)
		{
			const FString Piece(*Pair.Key);
			if (Piece.IsEmpty() || ObjectTools::SanitizeObjectName(Piece) != Piece)
			{
				return MCPError(FString::Printf(TEXT("pieceNodes key '%s' is not a valid asset name"), *Piece));
			}
			const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
			if (!Pair.Value.IsValid() || !Pair.Value->TryGetArray(Values) || !Values || Values->IsEmpty())
			{
				return MCPError(FString::Printf(TEXT("pieceNodes.%s must be a non-empty array of node names"), *Piece));
			}
			TArray<FString> Nodes;
			for (const TSharedPtr<FJsonValue>& Value : *Values)
			{
				FString Node;
				if (!Value.IsValid() || !Value->TryGetString(Node) || Node.IsEmpty())
				{
					return MCPError(FString::Printf(TEXT("pieceNodes.%s must hold node names as strings"), *Piece));
				}
				Nodes.Add(Node);
			}
			Out.Add(TPair<FString, TArray<FString>>(Piece, Nodes));
		}
		if (Out.IsEmpty()) return MCPError(TEXT("pieceNodes must name at least one piece; omit it for one mesh"));
		return nullptr;
	}

	/** The imported mesh a node name refers to: the mesh named after it, alone or after a prefix. */
	inline USkeletalMesh* FindNodeMesh(const TArray<USkeletalMesh*>& Meshes, const FString& Node)
	{
		const FString Wanted = ObjectTools::SanitizeObjectName(Node);
		for (USkeletalMesh* Mesh : Meshes)
		{
			const FString Name = Mesh->GetName();
			if (Name.Equals(Wanted, ESearchCase::IgnoreCase) || Name.EndsWith(TEXT("_") + Wanted, ESearchCase::IgnoreCase)) return Mesh;
		}
		return nullptr;
	}
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::FitRiggedMeshToSkeleton(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	MCPReadParamsAhead(Params, {
		TEXT("sourceFile"), TEXT("referenceMesh"), TEXT("targetSkeleton"), TEXT("targetHeight"), TEXT("pieceNodes"),
		TEXT("destination"), TEXT("namePrefix"), TEXT("replaceExisting"), TEXT("save") });
	using namespace MCPRigFit;

	FString SourceFile, ReferencePath, SkeletonPath, Destination;
	if (auto Err = RequireString(Params, TEXT("sourceFile"), SourceFile)) return Err;
	if (auto Err = RequireString(Params, TEXT("referenceMesh"), ReferencePath)) return Err;
	if (auto Err = RequireString(Params, TEXT("targetSkeleton"), SkeletonPath)) return Err;
	if (auto Err = RequireString(Params, TEXT("destination"), Destination)) return Err;
	Destination.RemoveFromEnd(TEXT("/"));
	const FString NamePrefix = OptionalString(Params, TEXT("namePrefix"), TEXT("SKM_"));
	const bool bReplace = OptionalBool(Params, TEXT("replaceExisting"), false);
	const bool bSave = OptionalBool(Params, TEXT("save"), true);

	FString HeightMode = TEXT("match");
	double HeightCm = 0.0;
	if (HasParam(Params, TEXT("targetHeight")))
	{
		const TSharedPtr<FJsonValue> Value = Params->TryGetField(TEXT("targetHeight"));
		double Number = 0.0;
		FString Text;
		if (Value.IsValid() && Value->Type == EJson::Number && Value->TryGetNumber(Number))
		{
			if (!FMath::IsFinite(Number) || Number <= 0.0) return MCPError(TEXT("targetHeight in cm must be a finite number above 0"));
			HeightMode = TEXT("cm");
			HeightCm = Number;
		}
		else if (Value.IsValid() && Value->TryGetString(Text) && (Text == TEXT("match") || Text == TEXT("source")))
		{
			HeightMode = Text;
		}
		else
		{
			return MCPError(TEXT("targetHeight must be \"match\" (the reference mesh's), \"source\" (the file's own) or a number of cm"));
		}
	}
	TArray<TPair<FString, TArray<FString>>> PieceNodes;
	const bool bPieces = HasParam(Params, TEXT("pieceNodes"));
	if (bPieces)
	{
		if (auto Err = ParsePieces(Params, PieceNodes)) return Err;
	}

	if (!FPaths::FileExists(SourceFile)) return MCPError(FString::Printf(TEXT("sourceFile not found: %s"), *SourceFile));
	if (!MCPRigImport::IsModelFile(SourceFile)) return MCPError(TEXT("sourceFile must be a .glb, .gltf or .fbx file"));
	if (!FPackageName::IsValidLongPackageName(Destination)) return MCPError(FString::Printf(TEXT("destination '%s' is not a content folder such as /Game/Characters"), *Destination));
	if (MCPIsProtectedAssetPath(Destination + TEXT("/"))) return MCPError(TEXT("Cannot write to a protected mount. Write into /Game or a plugin content folder."));
	if (!NamePrefix.IsEmpty() && ObjectTools::SanitizeObjectName(NamePrefix) != NamePrefix) return MCPError(TEXT("namePrefix may only hold characters valid in an asset name"));

	USkeletalMesh* ReferenceMesh = LoadAssetByPath<USkeletalMesh>(ReferencePath);
	if (!ReferenceMesh) return MCPAssetLoadError(ReferencePath, TEXT("SkeletalMesh"));
	USkeleton* TargetSkeleton = LoadAssetByPath<USkeleton>(SkeletonPath);
	if (!TargetSkeleton) return MCPAssetLoadError(SkeletonPath, TEXT("Skeleton"));

	// The output takes the reference mesh's bone hierarchy, so the target skeleton must hold every one of
	// its bones under the same parent.
	const FReferenceSkeleton& SkeletonRef = TargetSkeleton->GetReferenceSkeleton();
	const FReferenceSkeleton& ReferenceRef = ReferenceMesh->GetRefSkeleton();
	for (int32 Bone = 0; Bone < ReferenceRef.GetRawBoneNum(); ++Bone)
	{
		const FName Name = ReferenceRef.GetBoneName(Bone);
		const int32 InSkeleton = SkeletonRef.FindBoneIndex(Name);
		const int32 Parent = ReferenceRef.GetParentIndex(Bone);
		const FName ParentName = Parent == INDEX_NONE ? NAME_None : ReferenceRef.GetBoneName(Parent);
		const int32 SkeletonParent = InSkeleton == INDEX_NONE ? INDEX_NONE : SkeletonRef.GetParentIndex(InSkeleton);
		const FName SkeletonParentName = SkeletonParent == INDEX_NONE ? NAME_None : SkeletonRef.GetBoneName(SkeletonParent);
		if (InSkeleton == INDEX_NONE || ParentName != SkeletonParentName)
		{
			return MCPError(FString::Printf(
				TEXT("referenceMesh bone '%s' %s in targetSkeleton '%s'; pass the skeleton referenceMesh is built on"),
				*Name.ToString(), InSkeleton == INDEX_NONE ? TEXT("is missing") : TEXT("has a different parent"), *TargetSkeleton->GetPathName()));
		}
	}

	const FString BaseName = ObjectTools::SanitizeObjectName(FPaths::GetBaseFilename(SourceFile));
	const MCPRigCompare::FRig Reference = MCPRigCompare::MakeRig(ReferenceMesh, ReferenceMesh->GetPathName(), TEXT("SkeletalMesh"));

	// ── 1. Import ───────────────────────────────────────────────────────────
	MCPRigImport::FScratchFolder Scratch(Destination / FString::Printf(TEXT("_FitImport_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8)), false);
	MCPRigImport::FImport Imported;
	if (auto Err = MCPRigImport::Import(SourceFile, Scratch.Folder, !bPieces, true, Imported)) return Err;
	for (USkeletalMesh* Mesh : Imported.Meshes)
	{
		if (Mesh->GetLODNum() != 1 || !Mesh->HasMeshDescription(0))
		{
			return MCPError(FString::Printf(TEXT("Imported mesh '%s' has %d LODs; the fit handles a source with one LOD of source geometry. Nothing was created."),
				*Mesh->GetName(), Mesh->GetLODNum()));
		}
	}
	USkeletalMesh* Fullest = MCPRigImport::FullestMesh(Imported.Meshes);
	const FBox SourceBox = MCPRigImport::CombinedBounds(Imported.Meshes);
	const MCPRigCompare::FRig Source = MCPRigCompare::MakeRig(Fullest->GetRefSkeleton(), &SourceBox, SourceFile, TEXT("file"));

	// Pieces resolve to imported meshes before anything is written.
	TArray<FPiece> Pieces;
	TArray<FString> UnusedNodes;
	if (bPieces)
	{
		TSet<USkeletalMesh*> Used;
		for (const TPair<FString, TArray<FString>>& Entry : PieceNodes)
		{
			FPiece& Piece = Pieces.AddDefaulted_GetRef();
			Piece.Name = Entry.Key;
			Piece.AssetName = NamePrefix + Entry.Key;
			Piece.Nodes = Entry.Value;
			for (const FString& Node : Entry.Value)
			{
				USkeletalMesh* Mesh = FindNodeMesh(Imported.Meshes, Node);
				if (Mesh)
				{
					Piece.Meshes.AddUnique(Mesh);
					Piece.Slots.FindOrAdd(Mesh).Empty();
					Used.Add(Mesh);
					continue;
				}
				// An engine that combines every mesh node into one mesh keeps each node's material slot, so a
				// node can also be named by its material slot.
				bool bFound = false;
				for (USkeletalMesh* Candidate : Imported.Meshes)
				{
					for (const FSkeletalMaterial& Material : Candidate->GetMaterials())
					{
						if (!Material.ImportedMaterialSlotName.ToString().Equals(Node, ESearchCase::IgnoreCase)
							&& !Material.MaterialSlotName.ToString().Equals(Node, ESearchCase::IgnoreCase)) continue;
						const bool bWhole = Piece.Slots.Contains(Candidate) && Piece.Slots[Candidate].IsEmpty();
						if (!bWhole) Piece.Slots.FindOrAdd(Candidate).Add(Material.ImportedMaterialSlotName);
						Piece.Meshes.AddUnique(Candidate);
						Used.Add(Candidate);
						bFound = true;
					}
				}
				if (!bFound)
				{
					TArray<FString> Available;
					for (USkeletalMesh* Candidate : Imported.Meshes)
					{
						Available.Add(Candidate->GetName());
						for (const FSkeletalMaterial& Material : Candidate->GetMaterials()) Available.Add(Material.ImportedMaterialSlotName.ToString());
					}
					return MCPError(FString::Printf(TEXT("pieceNodes.%s names '%s', which is neither a mesh node nor a material slot of the file; it has %s. Nothing was created."),
						*Entry.Key, *Node, *FString::Join(Available, TEXT(", "))));
				}
			}
		}
		for (USkeletalMesh* Mesh : Imported.Meshes)
		{
			if (!Used.Contains(Mesh)) UnusedNodes.Add(Mesh->GetName());
		}
	}
	else
	{
		FPiece& Piece = Pieces.AddDefaulted_GetRef();
		Piece.Name = BaseName;
		Piece.AssetName = NamePrefix + BaseName;
		Piece.Meshes = Imported.Meshes;
	}

	// Outputs are checked before anything is written.
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	TArray<UObject*> ToReplace;
	for (const FPiece& Piece : Pieces)
	{
		const FString Path = Destination / Piece.AssetName;
		if (!FPackageName::IsValidLongPackageName(Path)) return MCPError(FString::Printf(TEXT("'%s' is not a valid asset path"), *Path));
		UObject* Existing = MCPLoadAssetObject(Path);
		if (!Existing) continue;
		if (!bReplace) return MCPError(FString::Printf(TEXT("'%s' already exists; pass replaceExisting=true or another namePrefix. Nothing was created."), *Path));
		if (!Cast<USkeletalMesh>(Existing)) return MCPAssetWrongTypeError(Path, Existing, TEXT("SkeletalMesh"));
		TArray<FName> Referencers;
		Registry.GetReferencers(Existing->GetOutermost()->GetFName(), Referencers);
		if (Referencers.Num() > 0)
		{
			TArray<FString> Names;
			for (const FName& Name : Referencers) Names.Add(Name.ToString());
			return MCPError(FString::Printf(TEXT("'%s' is referenced by %s, so it is not replaced; delete or rename it first, or pass another namePrefix. Nothing was created."),
				*Path, *FString::Join(Names, TEXT(", "))));
		}
		if (auto Blocked = MCPAssetWriteBlockedError(Existing, Path, TEXT("replace with a fitted mesh"))) return Blocked;
		ToReplace.Add(Existing);
	}

	// ── 2. Turn and scale ───────────────────────────────────────────────────
	const MCPRigCompare::FComparison Before = MCPRigCompare::Compare(Reference, Source, 5.0, 2.0);
	if (Before.Verdict == TEXT("retargetNeeded"))
	{
		return MCPError(FString::Printf(
			TEXT("Only %d of the source's %d bones share a name with referenceMesh, so the skeleton cannot be fitted by name. Retarget instead: animation(create_ik_retargeter), then animation(batch_retarget_animations). Nothing was created."),
			Before.Bones.Num(), Source.Num()));
	}
	const double TargetHeight = HeightMode == TEXT("match") ? Reference.Height : HeightMode == TEXT("source") ? Source.Height : HeightCm;
	if (Source.Height <= KINDA_SMALL_NUMBER) return MCPError(TEXT("The source mesh has no height to scale from"));
	const double Scale = TargetHeight / Source.Height;
	const MCPRigCompare::FAlign Align = MCPRigCompare::AlignTo(Source, Reference, Scale);

	// ── 3. Pose and 4. place the skeleton ───────────────────────────────────
	const FPose Pose = PoseOnto(Source, Reference, Align);
	const double OverallRatio = Reference.Height > KINDA_SMALL_NUMBER ? TargetHeight / Reference.Height : 1.0;
	const FPlacement Placement = PlaceSkeleton(Reference, Source, Pose, OverallRatio);
	FReferenceSkeleton Fitted = ReferenceRef;
	{
		FReferenceSkeletonModifier Modifier(Fitted, TargetSkeleton);
		for (int32 Bone = 0; Bone < Reference.Num(); ++Bone)
		{
			const int32 Parent = Reference.Parents[Bone];
			Modifier.UpdateRefPoseTransform(Bone, Parent == INDEX_NONE
				? Placement.Component[Bone]
				: Placement.Component[Bone].GetRelativeTransform(Placement.Component[Parent]));
		}
	}

	// ── 5. Skin and 6. write each piece ─────────────────────────────────────
	for (UObject* Existing : ToReplace) ObjectTools::ForceDeleteObjects({ Existing }, false);
	TMap<FName, FUnmatched> Unmatched;
	TArray<USkeletalMesh*> Outputs;
	TArray<TSharedPtr<FJsonValue>> AssetRows;
	FBox AllBounds(ForceInit);
	FlushRenderingCommands();
	for (const FPiece& Piece : Pieces)
	{
		FBox Bounds;
		FMeshDescription Description = BuildPiece(Piece, Source, Reference, Pose, Align, Placement, Unmatched, Bounds);
		const int32 VertexCount = Description.Vertices().Num();
		const FString Path = Destination / Piece.AssetName;
		UPackage* Package = CreatePackage(*Path);
		USkeletalMesh* Mesh = DuplicateObject<USkeletalMesh>(Piece.Meshes[0], Package, FName(*Piece.AssetName));
		Mesh->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
		Mesh->ClearFlags(RF_Transient);

		// Material slots of every mesh in the piece, once per imported slot name.
		TArray<FSkeletalMaterial> Materials;
		for (USkeletalMesh* Part : Piece.Meshes)
		{
			const TSet<FName>* Filter = Piece.Slots.Find(Part);
			for (const FSkeletalMaterial& Material : Part->GetMaterials())
			{
				if (Filter && !Filter->IsEmpty() && !Filter->Contains(Material.ImportedMaterialSlotName)) continue;
				const bool bHave = Materials.ContainsByPredicate([&](const FSkeletalMaterial& M) { return M.ImportedMaterialSlotName == Material.ImportedMaterialSlotName; });
				if (!bHave) Materials.Add(Material);
			}
		}
		Mesh->GetMaterials() = Materials;
		Mesh->SetSkeleton(TargetSkeleton);
		Mesh->SetPhysicsAsset(nullptr);
		Mesh->GetMeshOnlySocketList().Empty();
		Mesh->SetRefSkeleton(Fitted);
		Mesh->GetRefBasesInvMatrix().Reset();
		Mesh->CalculateInvRefMatrices();
		Mesh->CreateMeshDescription(0, MoveTemp(Description));
		USkeletalMesh::FCommitMeshDescriptionParams Commit;
		Commit.bForceUpdate = true;
		Mesh->CommitMeshDescription(0, Commit);
		Mesh->Build();
		Mesh->SetImportedBounds(FBoxSphereBounds(Bounds));
		Mesh->CalculateExtendedBounds();
		Mesh->PostEditChange();
		Mesh->MarkPackageDirty();
		FAssetRegistryModule::AssetCreated(Mesh);
		Outputs.Add(Mesh);
		AllBounds += Bounds;

		auto Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("piece"), Piece.Name);
		Row->SetStringField(TEXT("assetPath"), Mesh->GetPathName());
		TArray<TSharedPtr<FJsonValue>> Nodes;
		for (const FString& Node : Piece.Nodes) Nodes.Add(MakeShared<FJsonValueString>(Node));
		Row->SetArrayField(TEXT("nodes"), Nodes);
		Row->SetNumberField(TEXT("vertexCount"), VertexCount);
		Row->SetNumberField(TEXT("heightCm"), FVector::DotProduct(Bounds.GetSize(), Reference.Up.GetAbs()));
		Row->SetStringField(TEXT("skeleton"), Mesh->GetSkeleton() ? Mesh->GetSkeleton()->GetPathName() : FString());
		AssetRows.Add(MakeShared<FJsonValueObject>(Row));
	}

	// Materials and textures the import made move out of the scratch folder, beside the meshes.
	TArray<FAssetRenameData> Moves;
	TArray<TSharedPtr<FJsonValue>> MovedAssets;
	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
	for (UObject* Asset : MCPRigImport::AssetsUnder(Scratch.Folder))
	{
		if (Asset->IsA<USkeletalMesh>() || Asset->IsA<USkeleton>() || Asset->GetClass()->GetName() == TEXT("PhysicsAsset")) continue;
		FString UniquePackage, UniqueName;
		AssetTools.CreateUniqueAssetName(Destination / Asset->GetName(), TEXT(""), UniquePackage, UniqueName);
		Moves.Add(FAssetRenameData(Asset, Destination, UniqueName));
		MovedAssets.Add(MakeShared<FJsonValueString>(Destination / UniqueName));
	}
	if (Moves.Num() > 0) AssetTools.RenameAssets(Moves);

	// ── Report ──────────────────────────────────────────────────────────────
	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetArrayField(TEXT("assets"), AssetRows);
	Result->SetArrayField(TEXT("materials"), MovedAssets);
	Result->SetNumberField(TEXT("finalHeightCm"), FVector::DotProduct(AllBounds.GetSize(), Reference.Up.GetAbs()));
	Result->SetNumberField(TEXT("targetHeightCm"), TargetHeight);
	Result->SetStringField(TEXT("heightMode"), HeightMode);
	Result->SetObjectField(TEXT("source"), MCPRigCompare::RigToJson(Source));
	Result->SetObjectField(TEXT("reference"), MCPRigCompare::RigToJson(Reference));
	auto Alignment = MakeShared<FJsonObject>();
	Alignment->SetNumberField(TEXT("scale"), Scale);
	Alignment->SetObjectField(TEXT("rotation"), MCPRotatorToJsonObject(Align.Rotation.Rotator()));
	Result->SetObjectField(TEXT("alignment"), Alignment);
	Result->SetStringField(TEXT("verdictBefore"), Before.Verdict);

	TArray<TSharedPtr<FJsonValue>> UnmatchedRows;
	for (const TPair<FName, FUnmatched>& Pair : Unmatched)
	{
		auto Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("bone"), Pair.Key.ToString());
		Row->SetStringField(TEXT("movedTo"), Pair.Value.MovedTo.ToString());
		Row->SetNumberField(TEXT("vertexCount"), Pair.Value.Vertices);
		Row->SetNumberField(TEXT("totalWeight"), Pair.Value.Weight);
		UnmatchedRows.Add(MakeShared<FJsonValueObject>(Row));
	}
	Result->SetArrayField(TEXT("unmatchedWeightGroups"), UnmatchedRows);

	TArray<TSharedPtr<FJsonValue>> Kept, PlacedRows;
	for (int32 Bone = 0; Bone < Reference.Num(); ++Bone)
	{
		if (Placement.Rule[Bone] == TEXT("kept"))
		{
			Kept.Add(MakeShared<FJsonValueString>(Reference.Names[Bone].ToString()));
			continue;
		}
		auto Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("bone"), Reference.Names[Bone].ToString());
		Row->SetStringField(TEXT("rule"), Placement.Rule[Bone]);
		PlacedRows.Add(MakeShared<FJsonValueObject>(Row));
	}
	Result->SetArrayField(TEXT("keptBones"), Kept);
	Result->SetArrayField(TEXT("placedBones"), PlacedRows);

	// Joint error: the built mesh's joints against the posed source joints they were put on, and its bone
	// frames against the reference's, both read back from the asset through the compare_rigs code.
	if (Outputs.Num() > 0)
	{
		const MCPRigCompare::FRig Built = MCPRigCompare::MakeRig(Outputs[0], Outputs[0]->GetPathName(), TEXT("SkeletalMesh"));
		TArray<FTransform> PosedLocal;
		TArray<FTransform> PosedComponent;
		for (int32 Bone = 0; Bone < Source.Num(); ++Bone)
		{
			PosedComponent.Add(FTransform((Pose.Turn[Bone] * Pose.BindFrame[Bone]).GetNormalized(), Pose.Posed[Bone]));
			const int32 Parent = Source.Parents[Bone];
			PosedLocal.Add(Parent == INDEX_NONE ? PosedComponent[Bone] : PosedComponent[Bone].GetRelativeTransform(PosedComponent[Parent]));
		}
		const MCPRigCompare::FRig Posed = MCPRigCompare::MakeRig(Source.Names, Source.Parents, PosedLocal, nullptr, SourceFile, TEXT("posedSource"));
		const MCPRigCompare::FComparison Joints = MCPRigCompare::Compare(Built, Posed, 180.0, 0.5, false);
		TArray<TSharedPtr<FJsonValue>> JointRows;
		for (const MCPRigCompare::FBoneDiff& Diff : Joints.Bones)
		{
			auto Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("bone"), Diff.Name.ToString());
			Row->SetNumberField(TEXT("errorCm"), Diff.DistanceCm);
			JointRows.Add(MakeShared<FJsonValueObject>(Row));
		}
		Result->SetArrayField(TEXT("jointError"), JointRows);
		auto JointSummary = MakeShared<FJsonObject>();
		JointSummary->SetNumberField(TEXT("maxErrorCm"), Joints.MaxDistance);
		JointSummary->SetNumberField(TEXT("meanErrorCm"), Joints.MeanDistance);
		JointSummary->SetStringField(TEXT("maxErrorBone"), Joints.WorstDistanceBone.IsNone() ? FString() : Joints.WorstDistanceBone.ToString());
		const MCPRigCompare::FComparison Frames = MCPRigCompare::Compare(Built, Reference, 180.0, 1.0e9, false);
		JointSummary->SetNumberField(TEXT("maxFrameAngleToReferenceDegrees"), Frames.MaxFrameAngle);
		Result->SetObjectField(TEXT("jointErrorSummary"), JointSummary);
	}
	if (UnusedNodes.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> Rows;
		for (const FString& Node : UnusedNodes) Rows.Add(MakeShared<FJsonValueString>(Node));
		Result->SetArrayField(TEXT("unusedNodes"), Rows);
	}

	TArray<TSharedPtr<FJsonValue>> Created;
	for (USkeletalMesh* Mesh : Outputs) Created.Add(MakeShared<FJsonValueString>(Mesh->GetPathName()));
	Created.Append(MovedAssets);
	auto Rollback = MakeShared<FJsonObject>();
	Rollback->SetArrayField(TEXT("assetPaths"), Created);
	MCPSetRollback(Result, TEXT("delete_asset_batch"), Rollback);
	if (ToReplace.Num() > 0)
	{
		Result->SetBoolField(TEXT("rollbackLossy"), true);
		Result->SetStringField(TEXT("rollbackNote"), TEXT("The rollback deletes what this call created; the meshes it replaced are gone."));
	}

	bool bAllSaved = bSave;
	if (bSave)
	{
		TArray<UObject*> ToSave(Outputs);
		for (const FAssetRenameData& Move : Moves) if (Move.Asset.IsValid()) ToSave.Add(Move.Asset.Get());
		for (UObject* Asset : ToSave)
		{
			FString SaveError;
			const bool bSaved = SaveAssetPackageChecked(Asset, SaveError);
			bAllSaved &= bSaved;
			MCPNoteSaveOutcome(Result, Asset->GetPathName(), bSaved, SaveError);
		}
	}
	Result->SetBoolField(TEXT("saved"), bAllSaved);
	return MCPResult(Result);
}
