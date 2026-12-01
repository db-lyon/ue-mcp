// measure_section_penetration and offset_section_outward (#2176): which garment
// vertices of a SkeletalMesh lie inside its body, and moving them out.
// Members of FSkeletalMeshHandlers in their own translation unit; registration
// stays in SkeletalMeshHandlers.cpp.
//
// Both sections are read from the same source LOD. The body is the union of
// the triangles of bodySections; a garment vertex is inside when the vector
// from its closest body point to it points against the body's surface normal
// there. The normal at the closest point is the angle-weighted pseudo-normal of
// the face, edge or corner it lands on, which gives the right side for a closed
// surface and a sensible one near an open edge. The offset edits the source
// geometry, so the rebuild and every later one keep it.

#include "SkeletalMeshHandlers.h"
#include "HandlerUtils.h"
#include "HandlerSkinSection.h"
#include "SkeletalMeshVertexRead.h"

#include "AnimPose.h"
#include "Animation/AnimSequence.h"
#include "BoneWeights.h"
#include "Engine/SkeletalMesh.h"
#include "MeshDescription.h"
#include "ScopedTransaction.h"
#include "SkeletalMeshAttributes.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

// Named, not anonymous: the module is a unity build and anonymous namespaces
// from neighbouring files merge.
namespace MCPSectionPenetration
{
	constexpr int32 MaxGridDim = 96;
	constexpr int32 DefaultListLimit = 100;
	constexpr int32 MaxListLimit = 20000;

	/** The body surface with what a closest-point query and an inside test need. */
	struct FSurface
	{
		TArray<FVector> Points;
		TArray<FIntVector> Triangles;
		TArray<FVector> FaceNormals;
		TArray<FVector> VertexNormals;
		TMap<uint64, FVector> EdgeNormals;
		FBox Bounds = FBox(ForceInit);
		double Cell = 1.0;
		FIntVector Dims = FIntVector(1, 1, 1);
		TArray<TArray<int32>> Cells;
		mutable TArray<uint32> Stamp;
		mutable uint32 Query = 0;
	};

	uint64 EdgeKey(int32 A, int32 B)
	{
		if (A > B) Swap(A, B);
		return (static_cast<uint64>(static_cast<uint32>(A)) << 32) | static_cast<uint32>(B);
	}

	FIntVector CellOf(const FSurface& S, const FVector& P)
	{
		const FVector Local = (P - S.Bounds.Min) / S.Cell;
		return FIntVector(
			FMath::Clamp(FMath::FloorToInt(Local.X), 0, S.Dims.X - 1),
			FMath::Clamp(FMath::FloorToInt(Local.Y), 0, S.Dims.Y - 1),
			FMath::Clamp(FMath::FloorToInt(Local.Z), 0, S.Dims.Z - 1));
	}

	int32 CellIndex(const FSurface& S, int32 X, int32 Y, int32 Z) { return (Z * S.Dims.Y + Y) * S.Dims.X + X; }

	void Build(FSurface& S)
	{
		const int32 TriangleCount = S.Triangles.Num();
		S.FaceNormals.SetNum(TriangleCount);
		S.VertexNormals.Init(FVector::ZeroVector, S.Points.Num());
		double DiagonalSum = 0.0;
		for (int32 T = 0; T < TriangleCount; ++T)
		{
			const FIntVector& Tri = S.Triangles[T];
			const FVector& A = S.Points[Tri.X];
			const FVector& B = S.Points[Tri.Y];
			const FVector& C = S.Points[Tri.Z];
			// Unreal winds front faces clockwise, so the outward normal is (C - A) x (B - A).
			const FVector Normal = FVector::CrossProduct(C - A, B - A).GetSafeNormal();
			S.FaceNormals[T] = Normal;
			const int32 Corners[3] = { Tri.X, Tri.Y, Tri.Z };
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				const FVector& P = S.Points[Corners[Corner]];
				const FVector E1 = (S.Points[Corners[(Corner + 1) % 3]] - P).GetSafeNormal();
				const FVector E2 = (S.Points[Corners[(Corner + 2) % 3]] - P).GetSafeNormal();
				const double Angle = FMath::Acos(FMath::Clamp(FVector::DotProduct(E1, E2), -1.0, 1.0));
				S.VertexNormals[Corners[Corner]] += Normal * Angle;
				S.EdgeNormals.FindOrAdd(EdgeKey(Corners[Corner], Corners[(Corner + 1) % 3])) += Normal;
			}
			FBox Box(ForceInit);
			Box += A; Box += B; Box += C;
			DiagonalSum += Box.GetSize().Size();
			S.Bounds += Box;
		}
		for (FVector& Normal : S.VertexNormals) Normal = Normal.GetSafeNormal();
		for (TPair<uint64, FVector>& Edge : S.EdgeNormals) Edge.Value = Edge.Value.GetSafeNormal();

		S.Bounds = S.Bounds.ExpandBy(0.01);
		const FVector Size = S.Bounds.GetSize();
		const double Average = TriangleCount > 0 ? DiagonalSum / TriangleCount : 1.0;
		S.Cell = FMath::Max3(Average, Size.GetMax() / MaxGridDim, 0.01);
		S.Dims = FIntVector(
			FMath::Clamp(FMath::CeilToInt(Size.X / S.Cell), 1, MaxGridDim),
			FMath::Clamp(FMath::CeilToInt(Size.Y / S.Cell), 1, MaxGridDim),
			FMath::Clamp(FMath::CeilToInt(Size.Z / S.Cell), 1, MaxGridDim));
		S.Cells.SetNum(S.Dims.X * S.Dims.Y * S.Dims.Z);
		for (int32 T = 0; T < TriangleCount; ++T)
		{
			const FIntVector& Tri = S.Triangles[T];
			FBox Box(ForceInit);
			Box += S.Points[Tri.X]; Box += S.Points[Tri.Y]; Box += S.Points[Tri.Z];
			const FIntVector Lo = CellOf(S, Box.Min);
			const FIntVector Hi = CellOf(S, Box.Max);
			for (int32 Z = Lo.Z; Z <= Hi.Z; ++Z)
				for (int32 Y = Lo.Y; Y <= Hi.Y; ++Y)
					for (int32 X = Lo.X; X <= Hi.X; ++X)
						S.Cells[CellIndex(S, X, Y, Z)].Add(T);
		}
		S.Stamp.Init(0, TriangleCount);
		S.Query = 0;
	}

	/**
	 * Closest point on triangle ABC to P (Ericson, Real-Time Collision Detection
	 * 5.1.5). Region: 0 face, 1..3 corner A..C, 4 edge AB, 5 edge BC, 6 edge CA.
	 */
	FVector ClosestOnTriangle(const FVector& P, const FVector& A, const FVector& B, const FVector& C, int32& Region)
	{
		const FVector AB = B - A, AC = C - A, AP = P - A;
		const double D1 = FVector::DotProduct(AB, AP), D2 = FVector::DotProduct(AC, AP);
		if (D1 <= 0.0 && D2 <= 0.0) { Region = 1; return A; }
		const FVector BP = P - B;
		const double D3 = FVector::DotProduct(AB, BP), D4 = FVector::DotProduct(AC, BP);
		if (D3 >= 0.0 && D4 <= D3) { Region = 2; return B; }
		const double VC = D1 * D4 - D3 * D2;
		if (VC <= 0.0 && D1 >= 0.0 && D3 <= 0.0) { Region = 4; return A + AB * (D1 / (D1 - D3)); }
		const FVector CP = P - C;
		const double D5 = FVector::DotProduct(AB, CP), D6 = FVector::DotProduct(AC, CP);
		if (D6 >= 0.0 && D5 <= D6) { Region = 3; return C; }
		const double VB = D5 * D2 - D1 * D6;
		if (VB <= 0.0 && D2 >= 0.0 && D6 <= 0.0) { Region = 6; return A + AC * (D2 / (D2 - D6)); }
		const double VA = D3 * D6 - D5 * D4;
		if (VA <= 0.0 && (D4 - D3) >= 0.0 && (D5 - D6) >= 0.0)
		{
			Region = 5;
			return B + (C - B) * ((D4 - D3) / ((D4 - D3) + (D5 - D6)));
		}
		const double Denominator = VA + VB + VC;
		if (FMath::Abs(Denominator) < UE_DOUBLE_SMALL_NUMBER) { Region = 1; return A; }
		const double V = VB / Denominator, W = VC / Denominator;
		Region = 0;
		return A + AB * V + AC * W;
	}

	struct FHit
	{
		bool bFound = false;
		double Distance = TNumericLimits<double>::Max();
		FVector Closest = FVector::ZeroVector;
		FVector Normal = FVector::ZAxisVector;
		bool bInside = false;
	};

	FHit Nearest(const FSurface& S, const FVector& P)
	{
		FHit Hit;
		if (S.Triangles.IsEmpty()) return Hit;
		if (++S.Query == 0)
		{
			for (uint32& Value : S.Stamp) Value = 0;
			S.Query = 1;
		}
		const FIntVector Center = CellOf(S, P);
		// How far P sits outside the grid; every cell is at least that far away.
		const double Outside = FMath::Sqrt(S.Bounds.ComputeSquaredDistanceToPoint(P));
		const int32 MaxRing = FMath::Max3(S.Dims.X, S.Dims.Y, S.Dims.Z);
		int32 BestTriangle = INDEX_NONE;
		int32 BestRegion = 0;
		for (int32 Ring = 0; Ring <= MaxRing; ++Ring)
		{
			for (int32 Z = Center.Z - Ring; Z <= Center.Z + Ring; ++Z)
			{
				if (Z < 0 || Z >= S.Dims.Z) continue;
				for (int32 Y = Center.Y - Ring; Y <= Center.Y + Ring; ++Y)
				{
					if (Y < 0 || Y >= S.Dims.Y) continue;
					for (int32 X = Center.X - Ring; X <= Center.X + Ring; ++X)
					{
						if (X < 0 || X >= S.Dims.X) continue;
						const bool bShell = FMath::Abs(X - Center.X) == Ring || FMath::Abs(Y - Center.Y) == Ring || FMath::Abs(Z - Center.Z) == Ring;
						if (!bShell) continue;
						for (const int32 T : S.Cells[CellIndex(S, X, Y, Z)])
						{
							if (S.Stamp[T] == S.Query) continue;
							S.Stamp[T] = S.Query;
							const FIntVector& Tri = S.Triangles[T];
							int32 Region = 0;
							const FVector Closest = ClosestOnTriangle(P, S.Points[Tri.X], S.Points[Tri.Y], S.Points[Tri.Z], Region);
							const double Distance = FVector::Dist(P, Closest);
							if (Distance < Hit.Distance)
							{
								Hit.Distance = Distance;
								Hit.Closest = Closest;
								BestTriangle = T;
								BestRegion = Region;
							}
						}
					}
				}
			}
			// Every cell on the next ring is at least Ring cells (plus the outside gap) away.
			if (BestTriangle != INDEX_NONE && Hit.Distance <= Outside + Ring * S.Cell) break;
		}
		if (BestTriangle == INDEX_NONE) return Hit;
		const FIntVector& Tri = S.Triangles[BestTriangle];
		switch (BestRegion)
		{
		case 1: Hit.Normal = S.VertexNormals[Tri.X]; break;
		case 2: Hit.Normal = S.VertexNormals[Tri.Y]; break;
		case 3: Hit.Normal = S.VertexNormals[Tri.Z]; break;
		case 4: Hit.Normal = S.EdgeNormals.FindRef(EdgeKey(Tri.X, Tri.Y)); break;
		case 5: Hit.Normal = S.EdgeNormals.FindRef(EdgeKey(Tri.Y, Tri.Z)); break;
		case 6: Hit.Normal = S.EdgeNormals.FindRef(EdgeKey(Tri.Z, Tri.X)); break;
		default: Hit.Normal = S.FaceNormals[BestTriangle]; break;
		}
		if (Hit.Normal.IsNearlyZero()) Hit.Normal = S.FaceNormals[BestTriangle];
		Hit.bFound = true;
		Hit.bInside = FVector::DotProduct(P - Hit.Closest, Hit.Normal) < 0.0;
		return Hit;
	}

	/** The mesh, LOD, garment and body sections one call works on. */
	struct FTarget
	{
		USkeletalMesh* Mesh = nullptr;
		FMeshDescription* Description = nullptr;
		int32 LodIndex = 0;
		MCPSkinSection::FSection Garment;
		TArray<MCPSkinSection::FSection> Bodies;
		/** Garment vertices that are not also body vertices. */
		TArray<FVertexID> GarmentVertices;
		/** Body vertex IDs in surface order, and the surface over them. */
		TArray<FVertexID> BodyVertices;
		TArray<FIntVector> BodyTriangles;
		TArray<TSharedPtr<FJsonValue>> BodySectionsJson;
	};

	TSharedPtr<FJsonValue> Resolve(const TSharedPtr<FJsonObject>& Params, FTarget& Out)
	{
		FString MeshPath;
		if (auto Error = RequireString(Params, TEXT("skeletalMeshPath"), MeshPath)) return Error;
		Out.Mesh = LoadAssetByPath<USkeletalMesh>(MeshPath);
		if (!Out.Mesh) return MCPError(FString::Printf(TEXT("SkeletalMesh not found: %s"), *MeshPath));
		if (HasParam(Params, TEXT("lodIndex")))
		{
			if (auto Error = MCPParseFiniteInteger(Params, TEXT("lodIndex"), Out.LodIndex, TEXT("params"))) return Error;
		}
		if (auto Error = MCPSkinSection::SourceLod(Out.Mesh, Out.LodIndex, Out.Description)) return Error;

		int32 GarmentSection = 0;
		if (auto Error = MCPParseFiniteInteger(Params, TEXT("garmentSection"), GarmentSection, TEXT("params"))) return Error;
		if (auto Error = MCPSkinSection::ResolveSection(Out.Mesh, Out.LodIndex, *Out.Description, GarmentSection, TEXT("garmentSection"), Out.Garment)) return Error;

		const TArray<TSharedPtr<FJsonValue>>* BodyValues = nullptr;
		if (!TryGetArrayParam(Params, TEXT("bodySections"), BodyValues) || !BodyValues || BodyValues->IsEmpty())
		{
			return MCPError(TEXT("bodySections must be a non-empty array of render section indices"));
		}
		TSet<int32> SeenSections;
		for (int32 Index = 0; Index < BodyValues->Num(); ++Index)
		{
			double Number = -1.0;
			if (!(*BodyValues)[Index].IsValid() || !(*BodyValues)[Index]->TryGetNumber(Number)
				|| !FMath::IsNearlyEqual(Number, FMath::RoundToDouble(Number)) || Number < 0.0)
			{
				return MCPError(FString::Printf(TEXT("bodySections[%d] must be a render section index"), Index));
			}
			const int32 Section = static_cast<int32>(Number);
			if (Section == GarmentSection) return MCPError(TEXT("bodySections must not include garmentSection"));
			bool bRepeated = false;
			SeenSections.Add(Section, &bRepeated);
			if (bRepeated) return MCPError(FString::Printf(TEXT("bodySections names section %d twice"), Section));
			MCPSkinSection::FSection& Body = Out.Bodies.AddDefaulted_GetRef();
			if (auto Error = MCPSkinSection::ResolveSection(Out.Mesh, Out.LodIndex, *Out.Description, Section, TEXT("bodySections"), Body)) return Error;
			for (const FPolygonGroupID Group : Body.Groups)
			{
				if (Out.Garment.Groups.Contains(Group))
				{
					return MCPError(FString::Printf(TEXT("bodySections %d and garmentSection %d are built from the same source polygon group, so one cannot be measured against the other"),
						Section, GarmentSection));
				}
			}
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetNumberField(TEXT("sectionIndex"), Section);
			Row->SetStringField(TEXT("materialSlotName"), Body.MaterialSlotName);
			Row->SetNumberField(TEXT("triangleCount"), Body.Triangles.Num());
			Out.BodySectionsJson.Add(MakeShared<FJsonValueObject>(Row));
		}

		// One compact vertex list for the body surface.
		TMap<int32, int32> Local;
		for (const MCPSkinSection::FSection& Body : Out.Bodies)
		{
			for (const FIntVector& Tri : Body.Triangles)
			{
				int32 Corners[3] = { Tri.X, Tri.Y, Tri.Z };
				for (int32& Corner : Corners)
				{
					if (const int32* Found = Local.Find(Corner)) { Corner = *Found; continue; }
					const int32 Next = Out.BodyVertices.Add(FVertexID(Corner));
					Local.Add(Corner, Next);
					Corner = Next;
				}
				Out.BodyTriangles.Add(FIntVector(Corners[0], Corners[1], Corners[2]));
			}
		}
		for (const FVertexID Vertex : Out.Garment.Vertices)
		{
			if (!Local.Contains(Vertex.GetValue())) Out.GarmentVertices.Add(Vertex);
		}
		if (Out.GarmentVertices.IsEmpty()) return MCPError(TEXT("Every garment vertex is also a body vertex, so there is nothing to measure"));
		return nullptr;
	}

	/** Bind-pose positions, or positions skinned on the CPU with an animation's pose. */
	struct FPose
	{
		bool bAnimated = false;
		FString AnimationPath;
		double Time = 0.0;
		/** Per raw bone: bind-pose component space to posed component space. */
		TArray<FTransform> BindToPose;
	};

	TSharedPtr<FJsonValue> ResolvePose(const TSharedPtr<FJsonObject>& Params, const FTarget& Target, FPose& Out)
	{
		const FString AnimationPath = OptionalString(Params, TEXT("animationPath"));
		if (AnimationPath.IsEmpty())
		{
			if (HasParam(Params, TEXT("time"))) return MCPError(TEXT("time needs animationPath"));
			return nullptr;
		}
		UAnimSequence* Sequence = LoadAssetByPath<UAnimSequence>(AnimationPath);
		if (!Sequence) return MCPError(FString::Printf(TEXT("AnimSequence not found: %s"), *AnimationPath));
		Out.Time = OptionalNumber(Params, TEXT("time"), 0.0);
		if (!FMath::IsFinite(Out.Time) || Out.Time < 0.0 || Out.Time > Sequence->GetPlayLength() + UE_KINDA_SMALL_NUMBER)
		{
			return MCPError(FString::Printf(TEXT("time must be between 0 and the animation's length, %gs"), Sequence->GetPlayLength()));
		}
		FAnimPoseEvaluationOptions Options;
		Options.EvaluationType = EAnimDataEvalType::Raw;
		Options.bShouldRetarget = true;
		Options.bExtractRootMotion = false;
		Options.OptionalSkeletalMesh = Target.Mesh;
		FAnimPose Pose;
		UAnimPoseExtensions::GetAnimPoseAtTime(Sequence, Out.Time, Options, Pose);
		if (!UAnimPoseExtensions::IsValid(Pose))
		{
			return MCPError(FString::Printf(TEXT("Evaluating '%s' at %gs produced no pose"), *Sequence->GetPathName(), Out.Time));
		}
		const FReferenceSkeleton& Ref = Target.Mesh->GetRefSkeleton();
		const TArray<FTransform> Bind = MCPSkinSection::BindPose(Ref);
		TArray<FName> Posed;
		UAnimPoseExtensions::GetBoneNames(Pose, Posed);
		TSet<FName> PosedSet;
		PosedSet.Append(Posed);
		Out.BindToPose.SetNum(Bind.Num());
		for (int32 Bone = 0; Bone < Bind.Num(); ++Bone)
		{
			const FName Name = Ref.GetBoneName(Bone);
			// "World" in an FAnimPose is the pose's component space.
			const FTransform PoseCS = PosedSet.Contains(Name) ? UAnimPoseExtensions::GetBonePose(Pose, Name, EAnimPoseSpaces::World) : Bind[Bone];
			Out.BindToPose[Bone] = Bind[Bone].Inverse() * PoseCS;
		}
		Out.bAnimated = true;
		Out.AnimationPath = Sequence->GetPathName();
		return nullptr;
	}

	FVector PositionOf(const FTarget& Target, const FPose& Pose, const TVertexAttributesConstRef<FVector3f>& Positions,
		const FSkinWeightsVertexAttributesConstRef& Weights, const FVertexID Vertex)
	{
		const FVector Bind(Positions[Vertex]);
		if (!Pose.bAnimated) return Bind;
		const FVertexBoneWeightsConst Influences = Weights.Get(Vertex);
		FVector Sum = FVector::ZeroVector;
		double Total = 0.0;
		for (int32 Influence = 0; Influence < Influences.Num(); ++Influence)
		{
			const int32 Bone = static_cast<int32>(Influences[Influence].GetBoneIndex());
			const double Weight = Influences[Influence].GetWeight();
			if (!Pose.BindToPose.IsValidIndex(Bone) || Weight <= 0.0) continue;
			Sum += Pose.BindToPose[Bone].TransformPosition(Bind) * Weight;
			Total += Weight;
		}
		return Total > 0.0 ? Sum / Total : Bind;
	}

	struct FMeasure
	{
		TArray<FHit> Hits;
		int32 Penetrating = 0;
		double MaxDepth = 0.0;
		double MeanDepth = 0.0;
	};

	/** Builds the body surface at Pose and tests every garment vertex at the given positions. */
	void BuildSurface(const FTarget& Target, const FPose& Pose, FSurface& Surface)
	{
		const FSkeletalMeshConstAttributes Attributes(*Target.Description);
		const TVertexAttributesConstRef<FVector3f> Positions = Attributes.GetVertexPositions();
		const FSkinWeightsVertexAttributesConstRef Weights = Attributes.GetVertexSkinWeights();
		Surface = FSurface();
		Surface.Points.Reserve(Target.BodyVertices.Num());
		for (const FVertexID Vertex : Target.BodyVertices) Surface.Points.Add(PositionOf(Target, Pose, Positions, Weights, Vertex));
		Surface.Triangles = Target.BodyTriangles;
		Build(Surface);
	}

	FMeasure Measure(const FSurface& Surface, const TArray<FVector>& GarmentPositions)
	{
		FMeasure Out;
		Out.Hits.SetNum(GarmentPositions.Num());
		double DepthSum = 0.0;
		for (int32 Index = 0; Index < GarmentPositions.Num(); ++Index)
		{
			Out.Hits[Index] = Nearest(Surface, GarmentPositions[Index]);
			if (Out.Hits[Index].bFound && Out.Hits[Index].bInside)
			{
				++Out.Penetrating;
				DepthSum += Out.Hits[Index].Distance;
				Out.MaxDepth = FMath::Max(Out.MaxDepth, Out.Hits[Index].Distance);
			}
		}
		Out.MeanDepth = Out.Penetrating > 0 ? DepthSum / Out.Penetrating : 0.0;
		return Out;
	}

	TArray<FVector> GarmentPositions(const FTarget& Target, const FPose& Pose)
	{
		const FSkeletalMeshConstAttributes Attributes(*Target.Description);
		const TVertexAttributesConstRef<FVector3f> Positions = Attributes.GetVertexPositions();
		const FSkinWeightsVertexAttributesConstRef Weights = Attributes.GetVertexSkinWeights();
		TArray<FVector> Out;
		Out.Reserve(Target.GarmentVertices.Num());
		for (const FVertexID Vertex : Target.GarmentVertices) Out.Add(PositionOf(Target, Pose, Positions, Weights, Vertex));
		return Out;
	}

	void SetCommon(const TSharedPtr<FJsonObject>& Result, const FTarget& Target)
	{
		Result->SetStringField(TEXT("skeletalMeshPath"), Target.Mesh->GetPathName());
		Result->SetNumberField(TEXT("lodIndex"), Target.LodIndex);
		TSharedPtr<FJsonObject> Garment = MakeShared<FJsonObject>();
		Garment->SetNumberField(TEXT("sectionIndex"), Target.Garment.SectionIndex);
		Garment->SetStringField(TEXT("materialSlotName"), Target.Garment.MaterialSlotName);
		Garment->SetNumberField(TEXT("vertexCount"), Target.GarmentVertices.Num());
		Result->SetObjectField(TEXT("garment"), Garment);
		Result->SetArrayField(TEXT("bodySections"), Target.BodySectionsJson);
		Result->SetNumberField(TEXT("bodyTriangleCount"), Target.BodyTriangles.Num());
	}

	TSharedPtr<FJsonObject> MeasureJson(const FMeasure& M)
	{
		TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
		Out->SetNumberField(TEXT("penetratingCount"), M.Penetrating);
		Out->SetNumberField(TEXT("maxDepthCm"), M.MaxDepth);
		Out->SetNumberField(TEXT("meanDepthCm"), M.MeanDepth);
		return Out;
	}
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::MeasureSectionPenetration(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	MCPReadParamsAhead(Params, {
		TEXT("skeletalMeshPath"), TEXT("garmentSection"), TEXT("bodySections"), TEXT("lodIndex"),
		TEXT("animationPath"), TEXT("time"), TEXT("offset"), TEXT("limit") });
	using namespace MCPSectionPenetration;
	FTarget Target;
	if (auto Error = Resolve(Params, Target)) return Error;
	FPose Pose;
	if (auto Error = ResolvePose(Params, Target, Pose)) return Error;
	const int32 Offset = FMath::Max(0, static_cast<int32>(OptionalNumber(Params, TEXT("offset"), 0.0)));
	const int32 Limit = OptionalInt(Params, TEXT("limit"), DefaultListLimit);
	if (Limit < 0 || Limit > MaxListLimit) return MCPError(FString::Printf(TEXT("limit must be 0 to %d"), MaxListLimit));

	FSurface Surface;
	BuildSurface(Target, Pose, Surface);
	const TArray<FVector> Positions = GarmentPositions(Target, Pose);
	const FMeasure M = Measure(Surface, Positions);

	TArray<int32> Order;
	for (int32 Index = 0; Index < M.Hits.Num(); ++Index)
	{
		if (M.Hits[Index].bFound && M.Hits[Index].bInside) Order.Add(Index);
	}
	Order.Sort([&M](const int32 A, const int32 B) { return M.Hits[A].Distance > M.Hits[B].Distance; });
	TArray<TSharedPtr<FJsonValue>> Listed;
	TArray<TSharedPtr<FJsonValue>> Ids;
	for (int32 Rank = 0; Rank < Order.Num(); ++Rank)
	{
		const int32 Index = Order[Rank];
		if (Rank < Offset || Listed.Num() >= Limit) continue;
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("vertexId"), Target.GarmentVertices[Index].GetValue());
		Row->SetNumberField(TEXT("depthCm"), M.Hits[Index].Distance);
		Row->SetObjectField(TEXT("position"), MCPVec3ToJsonObject(Positions[Index]));
		Row->SetObjectField(TEXT("surfacePoint"), MCPVec3ToJsonObject(M.Hits[Index].Closest));
		Listed.Add(MakeShared<FJsonValueObject>(Row));
		Ids.Add(MakeShared<FJsonValueNumber>(Target.GarmentVertices[Index].GetValue()));
	}

	auto Result = MCPSuccess();
	SetCommon(Result, Target);
	if (Pose.bAnimated)
	{
		TSharedPtr<FJsonObject> PoseJson = MakeShared<FJsonObject>();
		PoseJson->SetStringField(TEXT("animationPath"), Pose.AnimationPath);
		PoseJson->SetNumberField(TEXT("time"), Pose.Time);
		Result->SetObjectField(TEXT("pose"), PoseJson);
	}
	else
	{
		Result->SetStringField(TEXT("pose"), TEXT("reference"));
	}
	const TSharedPtr<FJsonObject> Summary = MeasureJson(M);
	for (const auto& Field : Summary->Values) Result->SetField(FString(*Field.Key), Field.Value);
	Result->SetArrayField(TEXT("vertices"), Listed);
	Result->SetArrayField(TEXT("vertexIds"), Ids);
	Result->SetNumberField(TEXT("offset"), Offset);
	Result->SetBoolField(TEXT("hasMore"), Offset + Listed.Num() < Order.Num());
	if (Offset + Listed.Num() < Order.Num()) Result->SetNumberField(TEXT("nextOffset"), Offset + Listed.Num());
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::OffsetSectionOutward(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	MCPReadParamsAhead(Params, {
		TEXT("skeletalMeshPath"), TEXT("garmentSection"), TEXT("bodySections"), TEXT("lodIndex"),
		TEXT("clearance"), TEXT("smoothingIterations"), TEXT("maxIterations"), TEXT("dryRun"), TEXT("save") });
	using namespace MCPSectionPenetration;
	const double Clearance = OptionalNumber(Params, TEXT("clearance"), 0.5);
	if (!FMath::IsFinite(Clearance) || Clearance < 0.0 || Clearance > 50.0) return MCPError(TEXT("clearance must be 0 to 50 cm"));
	const int32 Smoothing = OptionalInt(Params, TEXT("smoothingIterations"), 2);
	if (Smoothing < 0 || Smoothing > 20) return MCPError(TEXT("smoothingIterations must be 0 to 20"));
	const int32 MaxIterations = static_cast<int32>(OptionalNumber(Params, TEXT("maxIterations"), 6.0));
	if (MaxIterations < 1 || MaxIterations > 20) return MCPError(TEXT("maxIterations must be 1 to 20"));
	const bool bDryRun = OptionalBool(Params, TEXT("dryRun"), false);
	const bool bSave = OptionalBool(Params, TEXT("save"), true);

	FTarget Target;
	if (auto Error = Resolve(Params, Target)) return Error;
	const FPose Reference;
	FSurface Surface;
	BuildSurface(Target, Reference, Surface);
	const TArray<FVector> Original = GarmentPositions(Target, Reference);
	const FMeasure Before = Measure(Surface, Original);

	// Garment neighbours, for the smoothing pass.
	TMap<int32, int32> LocalOf;
	for (int32 Index = 0; Index < Target.GarmentVertices.Num(); ++Index) LocalOf.Add(Target.GarmentVertices[Index].GetValue(), Index);
	TArray<TArray<int32>> Neighbours;
	Neighbours.SetNum(Target.GarmentVertices.Num());
	for (const FIntVector& Tri : Target.Garment.Triangles)
	{
		const int32* Corners[3] = { LocalOf.Find(Tri.X), LocalOf.Find(Tri.Y), LocalOf.Find(Tri.Z) };
		for (int32 A = 0; A < 3; ++A)
		{
			const int32* B = Corners[(A + 1) % 3];
			if (!Corners[A] || !B) continue;
			Neighbours[*Corners[A]].AddUnique(*B);
			Neighbours[*B].AddUnique(*Corners[A]);
		}
	}

	// Each round pushes every vertex that is inside, or closer than the clearance, out
	// along the surface normal at its closest point, spreads the move over its
	// neighbours without shrinking a required move, and measures again.
	TArray<FVector> Current = Original;
	FMeasure Now = Before;
	int32 Rounds = 0;
	while (Rounds < MaxIterations)
	{
		TArray<FVector> Move;
		Move.Init(FVector::ZeroVector, Current.Num());
		TArray<bool> Required;
		Required.Init(false, Current.Num());
		int32 Needed = 0;
		for (int32 Index = 0; Index < Current.Num(); ++Index)
		{
			const FHit& Hit = Now.Hits[Index];
			if (!Hit.bFound) continue;
			if (Hit.bInside)
			{
				Move[Index] = (Hit.Closest - Current[Index]) + Hit.Normal * Clearance;
			}
			else if (Hit.Distance < Clearance)
			{
				Move[Index] = Hit.Normal * (Clearance - Hit.Distance);
			}
			else continue;
			Required[Index] = true;
			++Needed;
		}
		if (Needed == 0) break;
		for (int32 Pass = 0; Pass < Smoothing; ++Pass)
		{
			TArray<FVector> Smoothed = Move;
			for (int32 Index = 0; Index < Move.Num(); ++Index)
			{
				if (Neighbours[Index].IsEmpty()) continue;
				FVector Sum = Move[Index];
				for (const int32 Other : Neighbours[Index]) Sum += Move[Other];
				const FVector Average = Sum / (Neighbours[Index].Num() + 1);
				// A required move is never shortened by its neighbours' smaller ones.
				Smoothed[Index] = Required[Index] && Average.SizeSquared() < Move[Index].SizeSquared() ? Move[Index] : Average;
			}
			Move = MoveTemp(Smoothed);
		}
		for (int32 Index = 0; Index < Current.Num(); ++Index) Current[Index] += Move[Index];
		++Rounds;
		Now = Measure(Surface, Current);
		if (Now.Penetrating == 0)
		{
			bool bClear = true;
			for (const FHit& Hit : Now.Hits) bClear &= !Hit.bFound || Hit.Distance >= Clearance - 1.0e-3;
			if (bClear) break;
		}
	}

	int32 Moved = 0;
	double MaxMove = 0.0;
	for (int32 Index = 0; Index < Current.Num(); ++Index)
	{
		const double Distance = FVector::Dist(Current[Index], Original[Index]);
		if (Distance > 1.0e-4) { ++Moved; MaxMove = FMath::Max(MaxMove, Distance); }
	}

	auto Result = MCPSuccess();
	SetCommon(Result, Target);
	Result->SetStringField(TEXT("pose"), TEXT("reference"));
	Result->SetNumberField(TEXT("clearance"), Clearance);
	Result->SetObjectField(TEXT("before"), MeasureJson(Before));
	Result->SetObjectField(TEXT("after"), MeasureJson(Now));
	Result->SetNumberField(TEXT("penetratingBefore"), Before.Penetrating);
	Result->SetNumberField(TEXT("penetratingAfter"), Now.Penetrating);
	Result->SetNumberField(TEXT("rounds"), Rounds);
	Result->SetNumberField(TEXT("movedVertices"), Moved);
	Result->SetNumberField(TEXT("maxMoveCm"), MaxMove);
	Result->SetStringField(TEXT("weights"), TEXT("Skin weights of moved vertices are unchanged."));

	if (bDryRun || Moved == 0)
	{
		Result->SetBoolField(TEXT("dryRun"), bDryRun);
		Result->SetBoolField(TEXT("updated"), false);
		Result->SetBoolField(TEXT("unchanged"), true);
		Result->SetBoolField(TEXT("saved"), false);
		MCPSetNoRollback(Result, bDryRun ? TEXT("dryRun changed nothing.") : TEXT("No garment vertex was inside the body or within the clearance, so nothing moved."));
		return MCPResult(Result);
	}
	if (auto Blocked = MCPAssetWriteBlockedError(Target.Mesh, Target.Mesh->GetPathName(), TEXT("offset a garment section")))
	{
		return Blocked;
	}

	MCPSkinSection::FSnapshot Snapshot;
	Snapshot.AssetPath = Target.Mesh->GetPathName();
	Snapshot.LodIndex = Target.LodIndex;
	Snapshot.CreatedBy = TEXT("offset_section_outward");
	for (int32 Index = 0; Index < Current.Num(); ++Index)
	{
		if (FVector::Dist(Current[Index], Original[Index]) <= 1.0e-4) continue;
		MCPSkinSection::FSnapshotVertex& Row = Snapshot.Vertices.AddDefaulted_GetRef();
		Row.Id = Target.GarmentVertices[Index].GetValue();
		Row.bHasPosition = true;
		Row.Position = FVector3f(Original[Index]);
	}
	FString SnapshotPath;
	FString SnapshotError;
	if (!MCPSkinSection::WriteSnapshot(Snapshot, SnapshotPath, SnapshotError))
	{
		return MCPError(FString::Printf(TEXT("The rollback snapshot could not be written, so nothing was changed: %s"), *SnapshotError));
	}

	{
		FScopedTransaction Transaction(NSLOCTEXT("UEMCP", "OffsetSectionOutward", "Offset Garment Section Outward"));
		Target.Mesh->Modify();
		Target.Mesh->ModifyMeshDescription(Target.LodIndex);
		FSkeletalMeshAttributes Attributes(*Target.Description);
		TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
		for (int32 Index = 0; Index < Current.Num(); ++Index) Positions[Target.GarmentVertices[Index]] = FVector3f(Current[Index]);
		if (!MCPSkinSection::CommitAndBuild(Target.Mesh, Target.LodIndex, false))
		{
			for (int32 Index = 0; Index < Original.Num(); ++Index) Positions[Target.GarmentVertices[Index]] = FVector3f(Original[Index]);
			MCPSkinSection::CommitAndBuild(Target.Mesh, Target.LodIndex, false);
			return MCPError(FString::Printf(TEXT("Failed to commit LOD %d of '%s'; the garment was put back in memory"), Target.LodIndex, *Target.Mesh->GetPathName()));
		}
	}

	// Measure again from the stored geometry, not from the planned positions.
	const FMeasure Stored = Measure(Surface, GarmentPositions(Target, Reference));
	Result->SetObjectField(TEXT("after"), MeasureJson(Stored));
	Result->SetNumberField(TEXT("penetratingAfter"), Stored.Penetrating);
	Result->SetBoolField(TEXT("dryRun"), false);
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("snapshotPath"), SnapshotPath);
	auto Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("snapshotPath"), SnapshotPath);
	Payload->SetBoolField(TEXT("save"), bSave);
	MCPSetRollback(Result, TEXT("restore_skeletal_mesh_snapshot"), Payload);
	if (Stored.Penetrating > 0)
	{
		Result->SetStringField(TEXT("warning"), FString::Printf(
			TEXT("%d garment vertices are still inside after %d rounds; raise maxIterations or clearance, or check that the body sections are closed"),
			Stored.Penetrating, Rounds));
	}
	if (bSave)
	{
		FString SaveError;
		if (!SaveAssetPackageChecked(Target.Mesh, SaveError))
		{
			Result->SetBoolField(TEXT("saved"), false);
			Result->SetStringField(TEXT("saveError"), SaveError);
			return MCPResult(Result);
		}
	}
	Result->SetBoolField(TEXT("saved"), bSave);
	return MCPResult(Result);
}
