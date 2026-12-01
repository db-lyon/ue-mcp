// measure_section_layers, build_garment_proxy_section and
// remove_skeletal_mesh_section (#2180): double-walled garment regions, and a
// single-layer stand-in sheet for cloth to simulate in their place.
// Members of FSkeletalMeshHandlers in their own translation unit; registration
// stays in SkeletalMeshHandlers.cpp.
//
// A generated garment is often two sheets a few millimetres apart, and the two
// simulate separately and balloon. A vertex is double-walled when another vertex
// of the same section, not within two edges of it, lies within maxGapCm along its
// normal with a normal pointing the other way. Of such a pair the vertex farther
// from the body's vertical axis is on the outer wall.
//
// The proxy is built with the engine's geometry processing (GeometryCore and the
// GeometryProcessing plugin's DynamicMesh module), never an external tool:
//   1. a surface: the mid-surface between the two walls where the garment is
//      double-walled, the single layer as it is elsewhere. The rim that joins
//      the two walls (a hem folded over, the thin side of a closed sash) lies
//      between them and is dropped, so the mid-surface ends where the walls do;
//   2. small holes filled, the real openings kept, their outline resampled at
//      the target edge length and smoothed;
//   3. an isotropic remesh to one target edge length, the boundary remeshed
//      along the smoothed outline;
//   4. every vertex projected onto the garment's outer surface, offset inward,
//      and skinned from the source triangle it lands on. A vertex over a filled
//      hole or past the smoothed outline keeps its place along the surface and
//      only takes the depth of the nearest outer triangle's plane;
//   5. a validation report (remaining double walls, triangle quality, coverage,
//      boundary deviation, self-intersections, penetration of the body), and a
//      refusal with that report when a check misses its threshold.
// The sheet is added as a new polygon group with its own material slot, so the
// build makes it an ordinary render section of the same mesh.
//
// Engine availability, 5.4 to 5.9. GeometryCore (an engine module):
// FDynamicMesh3, FDynamicMeshAABBTree3, FMeshBoundaryLoops,
// TMeshQueries::TriangleDistance, TFastWindingTree and
// TMeshAABBTree3::FindAllIntersections. DynamicMesh (the GeometryProcessing
// plugin, which the .uplugin enables): FQueueRemesher::FastestRemesh,
// FMeshProjectionTarget, FMeshConstraints, FEdgeConstraint, FVertexConstraint
// and FMinimalHoleFiller. All of them shipped with UE 5.0's GeometryCore and
// GeometryProcessing. The 5.7, 5.8 and 5.9 headers were read against every
// call here: the only changes between them are additions (a NoTopologyMerge
// edge flag, an edge distance tolerance, a hole filler colour option), so no
// call needs a version guard. If one ever does, guard it with
// UE_VERSION_NEWER_THAN from Misc/EngineVersionComparison.h.

#include "SkeletalMeshHandlers.h"
#include "HandlerUtils.h"
#include "HandlerSkinSection.h"
#include "SkeletalMeshVertexRead.h"

#include "BoneWeights.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "GPUSkinVertexFactory.h"
#include "MeshDescription.h"
#include "ScopedTransaction.h"
#include "SkeletalMeshAttributes.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "MeshBoundaryLoops.h"
#include "MeshQueries.h"
#include "Spatial/FastWinding.h"
#include "MeshConstraints.h"
#include "ProjectionTargets.h"
#include "QueueRemesher.h"
#include "Operations/MinimalHoleFiller.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

// Named, not anonymous: the module is a unity build and anonymous namespaces
// from neighbouring files merge.
namespace MCPSectionLayers
{
	enum class ELayer : uint8 { Single, Outer, Inner };

	/** One garment section with per-vertex normals, adjacency and a layer per vertex. */
	struct FLayers
	{
		USkeletalMesh* Mesh = nullptr;
		FMeshDescription* Description = nullptr;
		int32 LodIndex = 0;
		MCPSkinSection::FSection Section;
		TMap<int32, int32> LocalOf;
		TArray<FVector> Positions;
		TArray<FVector> Normals;
		TArray<double> Areas;
		TArray<TArray<int32>> Neighbours;
		TArray<ELayer> Layer;
		TArray<double> Gap;
		/** The other layer's closest vertex for a double-walled vertex, else INDEX_NONE. */
		TArray<int32> Partner;
		/** Centre of the whole LOD's bind-pose bounds: the body the garment is worn on. */
		FVector Center = FVector::ZeroVector;
	};

	TSharedPtr<FJsonValue> Resolve(const TSharedPtr<FJsonObject>& Params, FLayers& Out)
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
		int32 SectionIndex = 0;
		if (auto Error = MCPParseFiniteInteger(Params, TEXT("garmentSection"), SectionIndex, TEXT("params"))) return Error;
		return MCPSkinSection::ResolveSection(Out.Mesh, Out.LodIndex, *Out.Description, SectionIndex, TEXT("garmentSection"), Out.Section);
	}

	/** Area-weighted normals, one-ring neighbours and vertex areas over Positions and local triangles. */
	void Topology(FLayers& L, const TArray<FIntVector>& LocalTriangles)
	{
		const int32 Count = L.Positions.Num();
		L.Normals.Init(FVector::ZeroVector, Count);
		L.Areas.Init(0.0, Count);
		L.Neighbours.Reset();
		L.Neighbours.SetNum(Count);
		for (const FIntVector& Tri : LocalTriangles)
		{
			const int32 A = Tri.X, B = Tri.Y, C = Tri.Z;
			// Unreal winds front faces clockwise, so the outward normal is (C - A) x (B - A).
			const FVector Cross = FVector::CrossProduct(L.Positions[C] - L.Positions[A], L.Positions[B] - L.Positions[A]);
			const int32 Corners[3] = { A, B, C };
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				L.Normals[Corners[Corner]] += Cross;
				L.Areas[Corners[Corner]] += Cross.Size() / 6.0;
				L.Neighbours[Corners[Corner]].AddUnique(Corners[(Corner + 1) % 3]);
				L.Neighbours[Corners[Corner]].AddUnique(Corners[(Corner + 2) % 3]);
			}
		}
		for (FVector& Normal : L.Normals) Normal = Normal.GetSafeNormal();
	}

	/** Bind-pose positions of the section, then its topology. */
	void Prepare(FLayers& L)
	{
		const TVertexAttributesConstRef<FVector3f> Source = L.Description->GetVertexPositions();
		FBox Whole(ForceInit);
		for (const FVertexID Vertex : L.Description->Vertices().GetElementIDs()) Whole += FVector(Source[Vertex]);
		L.Center = Whole.IsValid ? Whole.GetCenter() : FVector::ZeroVector;
		for (int32 Index = 0; Index < L.Section.Vertices.Num(); ++Index)
		{
			L.LocalOf.Add(L.Section.Vertices[Index].GetValue(), Index);
			L.Positions.Add(FVector(Source[L.Section.Vertices[Index]]));
		}
		TArray<FIntVector> Local;
		for (const FIntVector& Tri : L.Section.Triangles) Local.Add(FIntVector(L.LocalOf[Tri.X], L.LocalOf[Tri.Y], L.LocalOf[Tri.Z]));
		Topology(L, Local);
	}

	/** Classifies every vertex as single, outer or inner wall. */
	void Classify(FLayers& L, double MaxGap, double MinOpposition)
	{
		const int32 Count = L.Positions.Num();
		L.Layer.Init(ELayer::Single, Count);
		L.Gap.Init(0.0, Count);
		L.Partner.Init(INDEX_NONE, Count);
		const double Cell = FMath::Max(MaxGap, 0.01);
		auto Key = [Cell](const FVector& P) { return FIntVector(FMath::FloorToInt(P.X / Cell), FMath::FloorToInt(P.Y / Cell), FMath::FloorToInt(P.Z / Cell)); };
		TMap<FIntVector, TArray<int32>> Grid;
		for (int32 Index = 0; Index < Count; ++Index) Grid.FindOrAdd(Key(L.Positions[Index])).Add(Index);

		TSet<int32> Near;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FVector& N = L.Normals[Index];
			if (N.IsNearlyZero()) continue;
			// Two edges out is the vertex's own sheet, not another layer.
			Near.Reset();
			Near.Add(Index);
			for (const int32 First : L.Neighbours[Index])
			{
				Near.Add(First);
				for (const int32 Second : L.Neighbours[First]) Near.Add(Second);
			}
			const FIntVector Center = Key(L.Positions[Index]);
			double Best = TNumericLimits<double>::Max();
			int32 Partner = INDEX_NONE;
			for (int32 Z = -1; Z <= 1; ++Z)
				for (int32 Y = -1; Y <= 1; ++Y)
					for (int32 X = -1; X <= 1; ++X)
					{
						const TArray<int32>* Bucket = Grid.Find(Center + FIntVector(X, Y, Z));
						if (!Bucket) continue;
						for (const int32 Other : *Bucket)
						{
							if (Near.Contains(Other)) continue;
							const FVector Offset = L.Positions[Other] - L.Positions[Index];
							const double Distance = Offset.Size();
							if (Distance > MaxGap || Distance < UE_KINDA_SMALL_NUMBER) continue;
							if (FVector::DotProduct(N, L.Normals[Other]) > -MinOpposition) continue;
							// The other layer lies along the normal, not beside the vertex.
							if (FMath::Abs(FVector::DotProduct(Offset / Distance, N)) < 0.7) continue;
							if (Distance < Best) { Best = Distance; Partner = Other; }
						}
					}
			if (Partner == INDEX_NONE) continue;
			L.Gap[Index] = Best;
			L.Partner[Index] = Partner;
			// The wall farther from the body's vertical axis is the outer one.
			const FVector2D Mine(L.Positions[Index] - L.Center);
			const FVector2D Theirs(L.Positions[Partner] - L.Center);
			L.Layer[Index] = Mine.SizeSquared() >= Theirs.SizeSquared() ? ELayer::Outer : ELayer::Inner;
		}
	}

	/** Double-walled share by vertex count and by area. */
	void Shares(const FLayers& L, int32& OutOuter, int32& OutInner, double& OutShare, double& OutAreaShare)
	{
		double TotalArea = 0.0, DoubleArea = 0.0;
		OutOuter = OutInner = 0;
		for (int32 Index = 0; Index < L.Positions.Num(); ++Index)
		{
			TotalArea += L.Areas[Index];
			if (L.Layer[Index] == ELayer::Single) continue;
			DoubleArea += L.Areas[Index];
			(L.Layer[Index] == ELayer::Outer ? OutOuter : OutInner)++;
		}
		OutShare = L.Positions.Num() > 0 ? static_cast<double>(OutOuter + OutInner) / L.Positions.Num() : 0.0;
		OutAreaShare = TotalArea > 0.0 ? DoubleArea / TotalArea : 0.0;
	}

	TSharedPtr<FJsonObject> Summary(const FLayers& L, bool bWithIds)
	{
		int32 Outer = 0, Inner = 0;
		double Share = 0.0, AreaShare = 0.0;
		Shares(L, Outer, Inner, Share, AreaShare);
		TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
		Out->SetNumberField(TEXT("vertexCount"), L.Positions.Num());
		Out->SetNumberField(TEXT("doubleWalledVertexCount"), Outer + Inner);
		Out->SetNumberField(TEXT("outerVertexCount"), Outer);
		Out->SetNumberField(TEXT("innerVertexCount"), Inner);
		Out->SetNumberField(TEXT("doubleWalledShare"), Share);
		Out->SetNumberField(TEXT("doubleWalledAreaShare"), AreaShare);
		if (bWithIds)
		{
			TArray<TSharedPtr<FJsonValue>> OuterIds, InnerIds, SingleIds;
			for (int32 Index = 0; Index < L.Positions.Num(); ++Index)
			{
				const TSharedPtr<FJsonValue> Id = MakeShared<FJsonValueNumber>(L.Section.Vertices[Index].GetValue());
				switch (L.Layer[Index])
				{
				case ELayer::Outer: OuterIds.Add(Id); break;
				case ELayer::Inner: InnerIds.Add(Id); break;
				default: SingleIds.Add(Id); break;
				}
			}
			Out->SetArrayField(TEXT("outerVertexIds"), OuterIds);
			Out->SetArrayField(TEXT("innerVertexIds"), InnerIds);
			Out->SetArrayField(TEXT("singleVertexIds"), SingleIds);
		}
		return Out;
	}

	void SetSection(const TSharedPtr<FJsonObject>& Result, const FLayers& L)
	{
		Result->SetStringField(TEXT("skeletalMeshPath"), L.Mesh->GetPathName());
		Result->SetNumberField(TEXT("lodIndex"), L.LodIndex);
		TSharedPtr<FJsonObject> Garment = MakeShared<FJsonObject>();
		Garment->SetNumberField(TEXT("sectionIndex"), L.Section.SectionIndex);
		Garment->SetStringField(TEXT("materialSlotName"), L.Section.MaterialSlotName);
		Garment->SetNumberField(TEXT("triangleCount"), L.Section.Triangles.Num());
		Result->SetObjectField(TEXT("garment"), Garment);
	}

	TSharedPtr<FJsonValue> ParseGap(const TSharedPtr<FJsonObject>& Params, double& OutGap, double& OutOpposition)
	{
		OutGap = OptionalNumber(Params, TEXT("maxGapCm"), 2.0);
		if (!FMath::IsFinite(OutGap) || OutGap <= 0.0 || OutGap > 50.0) return MCPError(TEXT("maxGapCm must be above 0 and at most 50"));
		OutOpposition = OptionalNumber(Params, TEXT("minOpposition"), 0.5);
		if (!FMath::IsFinite(OutOpposition) || OutOpposition < 0.0 || OutOpposition > 1.0) return MCPError(TEXT("minOpposition must be 0 to 1"));
		return nullptr;
	}

	/** The render section whose material slot is SlotName after the last build, or INDEX_NONE. */
	int32 SectionWithSlot(USkeletalMesh* Mesh, int32 LodIndex, FName SlotName)
	{
		const FSkeletalMeshModel* Model = Mesh->GetImportedModel();
		if (!Model || !Model->LODModels.IsValidIndex(LodIndex)) return INDEX_NONE;
		const TArray<FSkeletalMaterial>& Materials = Mesh->GetMaterials();
		const TArray<FSkelMeshSection>& Sections = Model->LODModels[LodIndex].Sections;
		for (int32 Index = 0; Index < Sections.Num(); ++Index)
		{
			const int32 Material = Sections[Index].MaterialIndex;
			if (Materials.IsValidIndex(Material) && Materials[Material].MaterialSlotName == SlotName) return Index;
		}
		return INDEX_NONE;
	}
}

namespace MCPGarmentProxy
{
	using namespace UE::Geometry;
	using MCPSectionLayers::ELayer;
	using MCPSectionLayers::FLayers;

	/** Projects a point onto the nearest of a set of segments: the smoothed garment outline the boundary follows. */
	class FOutlineTarget : public IProjectionTarget
	{
	public:
		TArray<TPair<FVector3d, FVector3d>> Segments;

		virtual FVector3d Project(const FVector3d& Point, int Identifier = -1) override
		{
			double Best = TNumericLimits<double>::Max();
			FVector3d Out = Point;
			for (const TPair<FVector3d, FVector3d>& Segment : Segments)
			{
				const FVector3d Closest = FMath::ClosestPointOnSegment(Point, Segment.Key, Segment.Value);
				const double Distance = FVector3d::DistSquared(Point, Closest);
				if (Distance < Best) { Best = Distance; Out = Closest; }
			}
			return Out;
		}
	};

	struct FSettings
	{
		double MaxGap = 2.0;
		double Opposition = 0.5;
		double EdgeLength = 0.0;
		double MaxHolePerimeter = 0.0;
		int32 BoundarySmoothing = 3;
		double InwardOffset = 0.1;
		double MaxDoubleWalledShare = 0.0;
		double MinCoverage = 0.95;
		double MinAngle = 10.0;
		double MaxEdgeSpread = 0.45;
		double MaxBoundaryDeviation = 0.0;
		int32 MaxSelfIntersections = 0;
		int32 MaxPenetrating = 0;
	};

	/** The sheet, compacted, with its skinning. */
	struct FSheet
	{
		TArray<FVector> Positions;
		TArray<FIntVector> Triangles;
		TArray<UE::AnimationCore::FBoneWeights> Weights;
		int32 HolesFilled = 0;
		int32 OpeningsKept = 0;
	};

	/**
	 * Single-walled vertices that lie between two walls: the rim joining them, such
	 * as the thin side of a closed sash or a hem folded over. The outer wall is every
	 * triangle with an outer corner and the inner wall every triangle with an inner
	 * one. A vertex is on the rim when it is off both walls but within maxGapCm of
	 * each, and the two lie on opposite sides of it. A vertex of the outer layer just
	 * past a double-walled region sees both walls on the same side, so it stays.
	 */
	TArray<bool> Rim(const FLayers& L, double MaxGap)
	{
		const int32 Count = L.Positions.Num();
		TArray<bool> Out;
		Out.Init(false, Count);
		FDynamicMesh3 Walls[2];
		for (const FIntVector& Tri : L.Section.Triangles)
		{
			const int32 Local[3] = { L.LocalOf[Tri.X], L.LocalOf[Tri.Y], L.LocalOf[Tri.Z] };
			for (int32 Wall = 0; Wall < 2; ++Wall)
			{
				const ELayer Want = Wall == 0 ? ELayer::Outer : ELayer::Inner;
				if (L.Layer[Local[0]] != Want && L.Layer[Local[1]] != Want && L.Layer[Local[2]] != Want) continue;
				const int32 A = Walls[Wall].AppendVertex(FVector3d(L.Positions[Local[0]]));
				const int32 B = Walls[Wall].AppendVertex(FVector3d(L.Positions[Local[1]]));
				const int32 C = Walls[Wall].AppendVertex(FVector3d(L.Positions[Local[2]]));
				Walls[Wall].AppendTriangle(A, B, C);
			}
		}
		if (Walls[0].TriangleCount() == 0 || Walls[1].TriangleCount() == 0) return Out;
		FDynamicMeshAABBTree3 OuterTree(&Walls[0], true);
		FDynamicMeshAABBTree3 InnerTree(&Walls[1], true);
		const double OnWall = FMath::Square(MaxGap * 0.05);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (L.Layer[Index] != ELayer::Single) continue;
			const FVector3d P(L.Positions[Index]);
			const FVector3d ToOuter = OuterTree.FindNearestPoint(P) - P;
			const FVector3d ToInner = InnerTree.FindNearestPoint(P) - P;
			const double OuterSqr = ToOuter.SquaredLength(), InnerSqr = ToInner.SquaredLength();
			if (OuterSqr <= OnWall || InnerSqr <= OnWall) continue;
			if (OuterSqr > MaxGap * MaxGap || InnerSqr > MaxGap * MaxGap) continue;
			Out[Index] = ToOuter.Dot(ToInner) / FMath::Sqrt(OuterSqr * InnerSqr) < -0.3;
		}
		return Out;
	}

	/**
	 * The garment's outer surface, in source positions: every source triangle with no
	 * inner-wall or rim corner. Returns the triangles the dynamic mesh refused
	 * (non-manifold or degenerate source triangles).
	 */
	int32 OuterSurface(const FLayers& L, const TArray<bool>& IsRim, FDynamicMesh3& Out, TArray<int32>& OutSourceLocal)
	{
		TMap<int32, int32> VertexOf;
		int32 Refused = 0;
		for (const FIntVector& Tri : L.Section.Triangles)
		{
			const int32 Local[3] = { L.LocalOf[Tri.X], L.LocalOf[Tri.Y], L.LocalOf[Tri.Z] };
			bool bKeep = true;
			for (const int32 Corner : Local) bKeep &= L.Layer[Corner] != ELayer::Inner && !IsRim[Corner];
			if (!bKeep) continue;
			int32 Ids[3];
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				if (const int32* Found = VertexOf.Find(Local[Corner])) { Ids[Corner] = *Found; continue; }
				Ids[Corner] = Out.AppendVertex(FVector3d(L.Positions[Local[Corner]]));
				VertexOf.Add(Local[Corner], Ids[Corner]);
				OutSourceLocal.SetNum(FMath::Max(OutSourceLocal.Num(), Ids[Corner] + 1));
				OutSourceLocal[Ids[Corner]] = Local[Corner];
			}
			if (Out.AppendTriangle(FIndex3i(Ids[0], Ids[1], Ids[2])) < 0) ++Refused;
		}
		return Refused;
	}

	/** A closed polyline resampled at a spacing, then smoothed along itself. */
	TArray<FVector3d> SmoothOutline(const TArray<FVector3d>& Loop, double Spacing, int32 Passes)
	{
		const int32 Count = Loop.Num();
		double Perimeter = 0.0;
		for (int32 Index = 0; Index < Count; ++Index) Perimeter += FVector3d::Distance(Loop[Index], Loop[(Index + 1) % Count]);
		if (Count < 3 || Perimeter <= UE_KINDA_SMALL_NUMBER) return Loop;
		const int32 Samples = FMath::Max(3, FMath::RoundToInt(Perimeter / FMath::Max(Spacing, UE_KINDA_SMALL_NUMBER)));
		TArray<FVector3d> Points;
		const double Step = Perimeter / Samples;
		int32 Segment = 0;
		double SegmentStart = 0.0;
		for (int32 Sample = 0; Sample < Samples; ++Sample)
		{
			const double At = Sample * Step;
			double Length = FVector3d::Distance(Loop[Segment], Loop[(Segment + 1) % Count]);
			while (SegmentStart + Length < At && Segment < Count - 1)
			{
				SegmentStart += Length;
				++Segment;
				Length = FVector3d::Distance(Loop[Segment], Loop[(Segment + 1) % Count]);
			}
			const double T = Length > 0.0 ? FMath::Clamp((At - SegmentStart) / Length, 0.0, 1.0) : 0.0;
			Points.Add(FMath::Lerp(Loop[Segment], Loop[(Segment + 1) % Count], T));
		}
		const int32 N = Points.Num();
		for (int32 Pass = 0; Pass < Passes && N > 3; ++Pass)
		{
			TArray<FVector3d> Next = Points;
			for (int32 Index = 0; Index < N; ++Index)
			{
				Next[Index] = Points[Index] * 0.5 + (Points[(Index + N - 1) % N] + Points[(Index + 1) % N]) * 0.25;
			}
			Points = MoveTemp(Next);
		}
		return Points;
	}

	double LoopPerimeter(const FDynamicMesh3& Mesh, const FEdgeLoop& Loop)
	{
		double Sum = 0.0;
		for (int32 Index = 0; Index < Loop.Vertices.Num(); ++Index)
		{
			Sum += FVector3d::Distance(Mesh.GetVertex(Loop.Vertices[Index]), Mesh.GetVertex(Loop.Vertices[(Index + 1) % Loop.Vertices.Num()]));
		}
		return Sum;
	}

	/** Builds, cleans, remeshes, projects and skins the sheet. */
	FString BuildSheet(const FLayers& L, const FDynamicMesh3& Outer, FDynamicMeshAABBTree3& OuterTree, const TArray<int32>& OuterSource,
		const FSettings& S, int32 MaxInfluences, FSheet& Out)
	{
		// 1. The surface: the mid-surface where double-walled, the layer as is elsewhere.
		FDynamicMesh3 Working = Outer;
		for (const int32 Vid : Working.VertexIndicesItr())
		{
			const int32 Local = OuterSource[Vid];
			if (L.Layer[Local] == ELayer::Outer && L.Partner[Local] != INDEX_NONE)
			{
				Working.SetVertex(Vid, FVector3d((L.Positions[Local] + L.Positions[L.Partner[Local]]) * 0.5));
			}
		}

		// 2. Fill holes below the size limit; keep the real openings.
		{
			FMeshBoundaryLoops Loops(&Working, false);
			if (!Loops.Compute()) return TEXT("The garment's boundary is not manifold (two openings meet at one vertex), so its holes cannot be told apart; split the section first");
			for (const FEdgeLoop& Loop : Loops.Loops)
			{
				if (LoopPerimeter(Working, Loop) < S.MaxHolePerimeter)
				{
					FMinimalHoleFiller Filler(&Working, Loop);
					if (Filler.Fill()) { ++Out.HolesFilled; continue; }
				}
				++Out.OpeningsKept;
			}
		}

		// The outline the boundary follows: each opening's loop, resampled at the
		// target edge length so the smoothing works at that scale, then smoothed.
		FOutlineTarget Outline;
		{
			FMeshBoundaryLoops Loops(&Working, false);
			if (!Loops.Compute()) return TEXT("The garment's boundary is not manifold after hole filling; split the section first");
			for (const FEdgeLoop& Loop : Loops.Loops)
			{
				TArray<FVector3d> Points;
				for (const int32 Vid : Loop.Vertices) Points.Add(Working.GetVertex(Vid));
				const TArray<FVector3d> Smooth = SmoothOutline(Points, S.EdgeLength, S.BoundarySmoothing);
				for (int32 Index = 0; Index < Smooth.Num(); ++Index) Outline.Segments.Add(TPair<FVector3d, FVector3d>(Smooth[Index], Smooth[(Index + 1) % Smooth.Num()]));
			}
			// The boundary vertices start on the smoothed outline.
			for (const FEdgeLoop& Loop : Loops.Loops)
			{
				for (const int32 Vid : Loop.Vertices) Working.SetVertex(Vid, Outline.Project(Working.GetVertex(Vid)));
			}
		}

		// 3. Remesh to the target edge length, projected onto the surface it started as,
		// with the boundary remeshed along the outline.
		const FDynamicMesh3 Shape = Working;
		FDynamicMeshAABBTree3 ShapeTree(&Shape, true);
		FMeshProjectionTarget ShapeTarget(&Shape, &ShapeTree);
		FMeshConstraints Constraints;
		for (const int32 Eid : Working.EdgeIndicesItr())
		{
			if (!Working.IsBoundaryEdge(Eid)) continue;
			Constraints.SetOrUpdateEdgeConstraint(Eid, FEdgeConstraint(EEdgeRefineFlags::NoFlip, &Outline));
			const FIndex2i Ends = Working.GetEdgeV(Eid);
			Constraints.SetOrUpdateVertexConstraint(Ends.A, FVertexConstraint(&Outline));
			Constraints.SetOrUpdateVertexConstraint(Ends.B, FVertexConstraint(&Outline));
		}
		FQueueRemesher Remesher(&Working);
		Remesher.SetTargetEdgeLength(S.EdgeLength);
		Remesher.bEnableSmoothing = true;
		Remesher.SmoothSpeedT = 0.25;
		Remesher.bPreventNormalFlips = true;
		Remesher.SetExternalConstraints(MoveTemp(Constraints));
		Remesher.SetProjectionTarget(&ShapeTarget);
		Remesher.ProjectionMode = FMeshRefinerBase::ETargetProjectionMode::AfterRefinement;
		Remesher.FastestRemesh();
		if (Working.TriangleCount() == 0) return TEXT("The remesh left no triangles; raise targetEdgeLengthCm");

		// 4. Project onto the outer surface, offset inward, and skin from where each vertex lands.
		const FSkeletalMeshConstAttributes Attributes(*L.Description);
		const FSkinWeightsVertexAttributesConstRef SourceWeights = Attributes.GetVertexSkinWeights();
		TMap<int32, int32> Compact;
		for (const int32 Vid : Working.VertexIndicesItr())
		{
			if (!Working.IsReferencedVertex(Vid)) continue;
			const FVector3d P = Working.GetVertex(Vid);
			double DistSqr = 0.0;
			const int32 Tid = OuterTree.FindNearestTriangle(P, DistSqr);
			FVector Position(P);
			TMap<int32, float> Blend;
			if (Tid != IndexConstants::InvalidID)
			{
				const FDistPoint3Triangle3d Query = TMeshQueries<FDynamicMesh3>::TriangleDistance(Outer, Tid, P);
				const FIndex3i Tri = Outer.GetTriangle(Tid);
				const FVector A(Outer.GetVertex(Tri.A)), B(Outer.GetVertex(Tri.B)), C(Outer.GetVertex(Tri.C));
				FVector Outward = FVector::CrossProduct(C - A, B - A).GetSafeNormal();
				const FVector Closest(Query.ClosestTrianglePoint);
				// Clamped onto an edge of the outer surface's own boundary: the vertex is
				// over a filled hole or past the smoothed outline. Keep its place along
				// the surface and take only the depth of that triangle's plane.
				bool bClamped = false;
				if (DistSqr > 1e-4)
				{
					const FIndex3i Edges = Outer.GetTriEdges(Tid);
					for (int32 Side = 0; Side < 3 && !bClamped; ++Side)
					{
						if (!Outer.IsBoundaryEdge(Edges[Side])) continue;
						const FIndex2i Ends = Outer.GetEdgeV(Edges[Side]);
						const FVector EA(Outer.GetVertex(Ends.A)), EB(Outer.GetVertex(Ends.B));
						bClamped = FVector::DistSquared(Closest, FMath::ClosestPointOnSegment(Closest, EA, EB)) < 1e-6;
					}
				}
				const FVector Onto = bClamped ? FVector(P) - Outward * FVector::DotProduct(FVector(P) - A, Outward) : Closest;
				Position = Onto - Outward * S.InwardOffset;
				const int32 Corners[3] = { Tri.A, Tri.B, Tri.C };
				for (int32 Corner = 0; Corner < 3; ++Corner)
				{
					const double Bary = Query.TriangleBaryCoords[Corner];
					if (Bary <= 0.0) continue;
					const FVertexBoneWeightsConst Influences = SourceWeights.Get(L.Section.Vertices[OuterSource[Corners[Corner]]]);
					for (int32 Influence = 0; Influence < Influences.Num(); ++Influence)
					{
						Blend.FindOrAdd(static_cast<int32>(Influences[Influence].GetBoneIndex())) += static_cast<float>(Bary) * Influences[Influence].GetWeight();
					}
				}
			}
			TArray<UE::AnimationCore::FBoneWeight> Requested;
			for (const TPair<int32, float>& Entry : Blend)
			{
				if (Entry.Value > 0.0f) Requested.Emplace(static_cast<FBoneIndexType>(Entry.Key), Entry.Value);
			}
			if (Requested.IsEmpty()) Requested.Emplace(static_cast<FBoneIndexType>(0), 1.0f);
			UE::AnimationCore::FBoneWeightsSettings Settings;
			Settings.SetMaxWeightCount(MaxInfluences);
			Compact.Add(Vid, Out.Positions.Num());
			Out.Positions.Add(Position);
			Out.Weights.Add(UE::AnimationCore::FBoneWeights::Create(Requested, Settings));
		}
		for (const int32 Tid : Working.TriangleIndicesItr())
		{
			const FIndex3i Tri = Working.GetTriangle(Tid);
			Out.Triangles.Add(FIntVector(Compact[Tri.A], Compact[Tri.B], Compact[Tri.C]));
		}
		return FString();
	}

	struct FCheck
	{
		FString Name;
		double Value = 0.0;
		double Threshold = 0.0;
		bool bPass = true;
		FString Hint;
	};

	/** Validates the sheet and returns the report; OutChecks says which checks missed. */
	TSharedPtr<FJsonObject> Validate(const FLayers& L, const TArray<bool>& IsRim, const FDynamicMesh3& Outer, const FSheet& Sheet, const FSettings& S,
		const TArray<FIntVector>* BodyTriangles, const TArray<FVector>* BodyPositions, TArray<FCheck>& OutChecks)
	{
		FDynamicMesh3 Proxy;
		for (const FVector& P : Sheet.Positions) Proxy.AppendVertex(FVector3d(P));
		for (const FIntVector& Tri : Sheet.Triangles) Proxy.AppendTriangle(FIndex3i(Tri.X, Tri.Y, Tri.Z));
		FDynamicMeshAABBTree3 ProxyTree(&Proxy, true);
		TSharedPtr<FJsonObject> Report = MakeShared<FJsonObject>();

		// Remaining double walls, measured as measure_section_layers measures the source.
		FLayers Own;
		Own.Positions = Sheet.Positions;
		Own.Center = L.Center;
		MCPSectionLayers::Topology(Own, Sheet.Triangles);
		MCPSectionLayers::Classify(Own, S.MaxGap, S.Opposition);
		int32 Outer2 = 0, Inner2 = 0;
		double DoubleShare = 0.0, DoubleArea = 0.0;
		MCPSectionLayers::Shares(Own, Outer2, Inner2, DoubleShare, DoubleArea);
		Report->SetNumberField(TEXT("doubleWalledShare"), DoubleShare);
		OutChecks.Add({ TEXT("doubleWalledShare"), DoubleShare, S.MaxDoubleWalledShare, DoubleShare <= S.MaxDoubleWalledShare,
			TEXT("Two layers survived: the garment folds over itself (a pleat, a wrapped sash or stacked garments). Split it into sections first, or raise maxGapCm so the layers merge.") });

		// Triangle quality.
		double MinAngle = 180.0;
		int32 Below20 = 0;
		TArray<double> Lengths;
		for (const FIntVector& Tri : Sheet.Triangles)
		{
			const FVector P[3] = { Sheet.Positions[Tri.X], Sheet.Positions[Tri.Y], Sheet.Positions[Tri.Z] };
			double TriangleMin = 180.0;
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				const FVector E1 = (P[(Corner + 1) % 3] - P[Corner]).GetSafeNormal();
				const FVector E2 = (P[(Corner + 2) % 3] - P[Corner]).GetSafeNormal();
				TriangleMin = FMath::Min(TriangleMin, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(E1, E2), -1.0, 1.0))));
				Lengths.Add(FVector::Distance(P[Corner], P[(Corner + 1) % 3]));
			}
			MinAngle = FMath::Min(MinAngle, TriangleMin);
			Below20 += TriangleMin < 20.0 ? 1 : 0;
		}
		double Mean = 0.0, Variance = 0.0, MinLength = TNumericLimits<double>::Max(), MaxLength = 0.0;
		for (const double Length : Lengths) { Mean += Length; MinLength = FMath::Min(MinLength, Length); MaxLength = FMath::Max(MaxLength, Length); }
		Mean /= FMath::Max(1, Lengths.Num());
		for (const double Length : Lengths) Variance += FMath::Square(Length - Mean);
		const double Spread = Mean > 0.0 ? FMath::Sqrt(Variance / FMath::Max(1, Lengths.Num())) / Mean : 0.0;
		TSharedPtr<FJsonObject> Quality = MakeShared<FJsonObject>();
		Quality->SetNumberField(TEXT("minAngleDegrees"), MinAngle);
		Quality->SetNumberField(TEXT("shareBelow20Degrees"), Sheet.Triangles.IsEmpty() ? 0.0 : static_cast<double>(Below20) / Sheet.Triangles.Num());
		Quality->SetNumberField(TEXT("meanEdgeLengthCm"), Mean);
		Quality->SetNumberField(TEXT("minEdgeLengthCm"), Lengths.IsEmpty() ? 0.0 : MinLength);
		Quality->SetNumberField(TEXT("maxEdgeLengthCm"), MaxLength);
		Quality->SetNumberField(TEXT("edgeLengthSpread"), Spread);
		Report->SetObjectField(TEXT("triangleQuality"), Quality);
		OutChecks.Add({ TEXT("minAngleDegrees"), MinAngle, S.MinAngle, MinAngle >= S.MinAngle,
			TEXT("Slivers remain, usually where the outline turns sharply or an opening is narrower than two edges; raise boundarySmoothingIterations or lower targetEdgeLengthCm.") });
		OutChecks.Add({ TEXT("edgeLengthSpread"), Spread, S.MaxEdgeSpread, Spread <= S.MaxEdgeSpread,
			TEXT("Edge lengths vary too much for cloth; the garment may have parts smaller than targetEdgeLengthCm, so lower it.") });

		// Coverage of the source garment: the outer and single-walled source area within
		// reach of the sheet. The inner wall and the rim are stood in for by the outer wall.
		const double Reach = S.EdgeLength + S.InwardOffset;
		double Total = 0.0, Covered = 0.0;
		for (int32 Index = 0; Index < L.Positions.Num(); ++Index)
		{
			if (L.Layer[Index] == ELayer::Inner || IsRim[Index]) continue;
			Total += L.Areas[Index];
			double DistSqr = 0.0;
			if (ProxyTree.FindNearestTriangle(FVector3d(L.Positions[Index]), DistSqr) != IndexConstants::InvalidID && FMath::Sqrt(DistSqr) <= Reach)
			{
				Covered += L.Areas[Index];
			}
		}
		const double Coverage = Total > 0.0 ? Covered / Total : 0.0;
		Report->SetNumberField(TEXT("coverage"), Coverage);
		Report->SetNumberField(TEXT("coverageReachCm"), Reach);
		OutChecks.Add({ TEXT("coverage"), Coverage, S.MinCoverage, Coverage >= S.MinCoverage,
			TEXT("Part of the garment has no sheet over it, usually a hole too big to fill or a region that is two layers with no mid-surface; raise maxHolePerimeterCm or maxGapCm.") });

		// Boundary deviation: how far the sheet's outline strays from the garment's.
		TArray<TPair<FVector, FVector>> SourceEdges;
		for (const int32 Eid : Outer.EdgeIndicesItr())
		{
			if (!Outer.IsBoundaryEdge(Eid)) continue;
			const FIndex2i Ends = Outer.GetEdgeV(Eid);
			SourceEdges.Add(TPair<FVector, FVector>(FVector(Outer.GetVertex(Ends.A)), FVector(Outer.GetVertex(Ends.B))));
		}
		double MaxDeviation = 0.0;
		bool bHasBoundary = false;
		for (const int32 Eid : Proxy.EdgeIndicesItr())
		{
			if (!Proxy.IsBoundaryEdge(Eid) || SourceEdges.IsEmpty()) continue;
			bHasBoundary = true;
			const FVector P(Proxy.GetVertex(Proxy.GetEdgeV(Eid).A));
			double Best = TNumericLimits<double>::Max();
			for (const TPair<FVector, FVector>& Edge : SourceEdges) Best = FMath::Min(Best, FVector::Dist(P, FMath::ClosestPointOnSegment(P, Edge.Key, Edge.Value)));
			MaxDeviation = FMath::Max(MaxDeviation, Best);
		}
		if (bHasBoundary)
		{
			Report->SetNumberField(TEXT("maxBoundaryDeviationCm"), MaxDeviation);
			OutChecks.Add({ TEXT("maxBoundaryDeviationCm"), MaxDeviation, S.MaxBoundaryDeviation, MaxDeviation <= S.MaxBoundaryDeviation,
				TEXT("The sheet's outline strays from the garment's openings; lower boundarySmoothingIterations or targetEdgeLengthCm.") });
		}
		else
		{
			Report->SetField(TEXT("maxBoundaryDeviationCm"), MakeShared<FJsonValueNull>());
		}

		// Self-intersections: crossing triangles that share no vertex.
		const MeshIntersection::FIntersectionsQueryResult Crossings = ProxyTree.FindAllIntersections(ProxyTree);
		TSet<uint64> Pairs;
		auto Note = [&Proxy, &Pairs](const int32 A, const int32 B)
		{
			if (A == B) return;
			const FIndex3i TA = Proxy.GetTriangle(A), TB = Proxy.GetTriangle(B);
			for (int32 I = 0; I < 3; ++I) for (int32 J = 0; J < 3; ++J) if (TA[I] == TB[J]) return;
			Pairs.Add((static_cast<uint64>(FMath::Min(A, B)) << 32) | static_cast<uint32>(FMath::Max(A, B)));
		};
		for (const MeshIntersection::FPointIntersection& Hit : Crossings.Points) Note(Hit.TriangleID[0], Hit.TriangleID[1]);
		for (const MeshIntersection::FSegmentIntersection& Hit : Crossings.Segments) Note(Hit.TriangleID[0], Hit.TriangleID[1]);
		for (const MeshIntersection::FPolygonIntersection& Hit : Crossings.Polygons) Note(Hit.TriangleID[0], Hit.TriangleID[1]);
		Report->SetNumberField(TEXT("selfIntersections"), Pairs.Num());
		OutChecks.Add({ TEXT("selfIntersections"), static_cast<double>(Pairs.Num()), static_cast<double>(S.MaxSelfIntersections), Pairs.Num() <= S.MaxSelfIntersections,
			TEXT("The sheet passes through itself, where the garment's layers cross or fold back; split the garment or lower targetEdgeLengthCm.") });

		// Penetration of the body, when one was given.
		if (BodyTriangles && BodyPositions)
		{
			FDynamicMesh3 Body;
			for (const FVector& P : *BodyPositions) Body.AppendVertex(FVector3d(P));
			for (const FIntVector& Tri : *BodyTriangles) Body.AppendTriangle(FIndex3i(Tri.X, Tri.Y, Tri.Z));
			FDynamicMeshAABBTree3 BodyTree(&Body, true);
			TFastWindingTree<FDynamicMesh3> Winding(&BodyTree, true);
			int32 Inside = 0;
			for (const FVector& P : Sheet.Positions) Inside += FMath::Abs(Winding.FastWindingNumber(FVector3d(P))) > 0.5 ? 1 : 0;
			Report->SetNumberField(TEXT("penetratingVertices"), Inside);
			OutChecks.Add({ TEXT("penetratingVertices"), static_cast<double>(Inside), static_cast<double>(S.MaxPenetrating), Inside <= S.MaxPenetrating,
				TEXT("Sheet vertices sit inside the body; lower inwardOffsetCm, or move the garment out of the body with offset_section_outward first.") });
		}

		TArray<TSharedPtr<FJsonValue>> Rows;
		TArray<TSharedPtr<FJsonValue>> Failed;
		for (const FCheck& Check : OutChecks)
		{
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("check"), Check.Name);
			Row->SetNumberField(TEXT("value"), Check.Value);
			Row->SetNumberField(TEXT("threshold"), Check.Threshold);
			Row->SetBoolField(TEXT("pass"), Check.bPass);
			if (!Check.bPass)
			{
				Row->SetStringField(TEXT("why"), Check.Hint);
				Failed.Add(MakeShared<FJsonValueString>(Check.Name));
			}
			Rows.Add(MakeShared<FJsonValueObject>(Row));
		}
		Report->SetArrayField(TEXT("checks"), Rows);
		Report->SetArrayField(TEXT("failed"), Failed);
		Report->SetBoolField(TEXT("pass"), Failed.IsEmpty());
		return Report;
	}
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::MeasureSectionLayers(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	MCPReadParamsAhead(Params, { TEXT("skeletalMeshPath"), TEXT("garmentSection"), TEXT("lodIndex"), TEXT("maxGapCm"), TEXT("minOpposition"), TEXT("includeVertexIds") });
	using namespace MCPSectionLayers;
	double MaxGap = 0.0, Opposition = 0.0;
	if (auto Error = ParseGap(Params, MaxGap, Opposition)) return Error;
	const bool bIds = OptionalBool(Params, TEXT("includeVertexIds"), true);
	FLayers L;
	if (auto Error = Resolve(Params, L)) return Error;
	Prepare(L);
	Classify(L, MaxGap, Opposition);
	auto Result = MCPSuccess();
	SetSection(Result, L);
	Result->SetNumberField(TEXT("maxGapCm"), MaxGap);
	Result->SetNumberField(TEXT("minOpposition"), Opposition);
	const TSharedPtr<FJsonObject> Layers = Summary(L, bIds);
	for (const auto& Field : Layers->Values) Result->SetField(FString(*Field.Key), Field.Value);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::BuildGarmentProxySection(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	MCPReadParamsAhead(Params, {
		TEXT("skeletalMeshPath"), TEXT("garmentSection"), TEXT("lodIndex"), TEXT("maxGapCm"), TEXT("minOpposition"),
		TEXT("targetEdgeLengthCm"), TEXT("maxHolePerimeterCm"), TEXT("boundarySmoothingIterations"), TEXT("inwardOffsetCm"),
		TEXT("bodySections"), TEXT("maxDoubleWalledShare"), TEXT("minCoverage"), TEXT("minTriangleAngleDegrees"),
		TEXT("maxEdgeLengthSpread"), TEXT("maxBoundaryDeviationCm"), TEXT("maxSelfIntersections"), TEXT("maxPenetratingVertices"),
		TEXT("materialSlotName"), TEXT("dryRun"), TEXT("save") });
	using namespace MCPSectionLayers;
	using namespace MCPGarmentProxy;
	FSettings S;
	if (auto Error = ParseGap(Params, S.MaxGap, S.Opposition)) return Error;
	const bool bDryRun = OptionalBool(Params, TEXT("dryRun"), false);
	const bool bSave = OptionalBool(Params, TEXT("save"), true);
	FLayers L;
	if (auto Error = Resolve(Params, L)) return Error;
	const FString SlotString = OptionalString(Params, TEXT("materialSlotName"), L.Section.MaterialSlotName + TEXT("_Proxy"));
	if (SlotString.IsEmpty()) return MCPError(TEXT("materialSlotName cannot be empty"));
	const FName Slot(*SlotString);
	for (const FSkeletalMaterial& Material : L.Mesh->GetMaterials())
	{
		if (Material.MaterialSlotName == Slot || Material.ImportedMaterialSlotName == Slot)
		{
			return MCPError(FString::Printf(TEXT("'%s' already has a material slot named %s; remove that section with remove_skeletal_mesh_section or pass another materialSlotName"),
				*L.Mesh->GetPathName(), *SlotString));
		}
	}
	Prepare(L);
	Classify(L, S.MaxGap, S.Opposition);

	// Defaults derived from the garment's size: about 40 edges across its longest side.
	FBox Bounds(ForceInit);
	for (const FVector& P : L.Positions) Bounds += P;
	const double DefaultEdge = FMath::Clamp(Bounds.GetSize().GetMax() / 40.0, 0.5, 8.0);
	S.EdgeLength = OptionalNumber(Params, TEXT("targetEdgeLengthCm"), DefaultEdge);
	if (!FMath::IsFinite(S.EdgeLength) || S.EdgeLength < 0.1 || S.EdgeLength > 100.0) return MCPError(TEXT("targetEdgeLengthCm must be 0.1 to 100"));
	S.MaxHolePerimeter = OptionalNumber(Params, TEXT("maxHolePerimeterCm"), S.EdgeLength * 8.0);
	if (!FMath::IsFinite(S.MaxHolePerimeter) || S.MaxHolePerimeter < 0.0) return MCPError(TEXT("maxHolePerimeterCm must be 0 or more"));
	S.BoundarySmoothing = OptionalInt(Params, TEXT("boundarySmoothingIterations"), 3);
	if (S.BoundarySmoothing < 0 || S.BoundarySmoothing > 50) return MCPError(TEXT("boundarySmoothingIterations must be 0 to 50"));
	S.InwardOffset = OptionalNumber(Params, TEXT("inwardOffsetCm"), 0.1);
	if (!FMath::IsFinite(S.InwardOffset) || S.InwardOffset < 0.0 || S.InwardOffset > 10.0) return MCPError(TEXT("inwardOffsetCm must be 0 to 10"));
	S.MaxDoubleWalledShare = OptionalNumber(Params, TEXT("maxDoubleWalledShare"), 0.0);
	S.MinCoverage = OptionalNumber(Params, TEXT("minCoverage"), 0.95);
	S.MinAngle = OptionalNumber(Params, TEXT("minTriangleAngleDegrees"), 10.0);
	S.MaxEdgeSpread = OptionalNumber(Params, TEXT("maxEdgeLengthSpread"), 0.45);
	S.MaxBoundaryDeviation = OptionalNumber(Params, TEXT("maxBoundaryDeviationCm"), S.EdgeLength * 1.5);
	S.MaxSelfIntersections = OptionalInt(Params, TEXT("maxSelfIntersections"), 0);
	S.MaxPenetrating = OptionalInt(Params, TEXT("maxPenetratingVertices"), 0);
	if (!FMath::IsFinite(S.MaxDoubleWalledShare) || S.MaxDoubleWalledShare < 0.0 || S.MaxDoubleWalledShare > 1.0) return MCPError(TEXT("maxDoubleWalledShare must be 0 to 1"));
	if (!FMath::IsFinite(S.MinCoverage) || S.MinCoverage < 0.0 || S.MinCoverage > 1.0) return MCPError(TEXT("minCoverage must be 0 to 1"));
	if (!FMath::IsFinite(S.MinAngle) || S.MinAngle < 0.0 || S.MinAngle > 60.0) return MCPError(TEXT("minTriangleAngleDegrees must be 0 to 60"));
	if (!FMath::IsFinite(S.MaxEdgeSpread) || S.MaxEdgeSpread < 0.0) return MCPError(TEXT("maxEdgeLengthSpread must be 0 or more"));
	if (!FMath::IsFinite(S.MaxBoundaryDeviation) || S.MaxBoundaryDeviation < 0.0) return MCPError(TEXT("maxBoundaryDeviationCm must be 0 or more"));
	if (S.MaxSelfIntersections < 0 || S.MaxPenetrating < 0) return MCPError(TEXT("maxSelfIntersections and maxPenetratingVertices must be 0 or more"));

	// The body to check penetration against, when given.
	TArray<FIntVector> BodyTriangles;
	TArray<FVector> BodyPositions;
	bool bBody = false;
	if (HasParam(Params, TEXT("bodySections")))
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!TryGetArrayParam(Params, TEXT("bodySections"), Values) || !Values || Values->IsEmpty()) return MCPError(TEXT("bodySections must be a non-empty array of render section indices"));
		const TVertexAttributesConstRef<FVector3f> Source = L.Description->GetVertexPositions();
		TMap<int32, int32> Local;
		for (int32 Index = 0; Index < Values->Num(); ++Index)
		{
			double Number = -1.0;
			if (!(*Values)[Index].IsValid() || !(*Values)[Index]->TryGetNumber(Number) || Number < 0.0) return MCPError(FString::Printf(TEXT("bodySections[%d] must be a render section index"), Index));
			MCPSkinSection::FSection Body;
			if (auto Error = MCPSkinSection::ResolveSection(L.Mesh, L.LodIndex, *L.Description, static_cast<int32>(Number), TEXT("bodySections"), Body)) return Error;
			for (const FIntVector& Tri : Body.Triangles)
			{
				int32 Corners[3] = { Tri.X, Tri.Y, Tri.Z };
				for (int32& Corner : Corners)
				{
					if (const int32* Found = Local.Find(Corner)) { Corner = *Found; continue; }
					const int32 Next = BodyPositions.Add(FVector(Source[FVertexID(Corner)]));
					Local.Add(Corner, Next);
					Corner = Next;
				}
				BodyTriangles.Add(FIntVector(Corners[0], Corners[1], Corners[2]));
			}
		}
		bBody = true;
	}

	int32 MaxInfluences = UE::AnimationCore::MaxInlineBoneWeightCount;
	if (const FSkeletalMeshLODInfo* Info = L.Mesh->GetLODInfo(L.LodIndex))
	{
		MaxInfluences = FMath::Clamp(FGPUBaseSkinVertexFactory::GetBoneInfluenceLimitForAsset(Info->BuildSettings.BoneInfluenceLimit), 1, UE::AnimationCore::MaxInlineBoneWeightCount);
	}

	const TArray<bool> IsRim = Rim(L, S.MaxGap);
	int32 RimCount = 0;
	for (const bool bRim : IsRim) RimCount += bRim ? 1 : 0;
	UE::Geometry::FDynamicMesh3 Outer;
	TArray<int32> OuterSource;
	const int32 Refused = OuterSurface(L, IsRim, Outer, OuterSource);
	if (Outer.TriangleCount() == 0) return MCPError(TEXT("No triangle of the garment is free of the inner wall, so there is no outer surface to build on; lower maxGapCm"));
	UE::Geometry::FDynamicMeshAABBTree3 OuterTree(&Outer, true);
	FSheet Sheet;
	const FString BuildError = BuildSheet(L, Outer, OuterTree, OuterSource, S, MaxInfluences, Sheet);
	if (!BuildError.IsEmpty()) return MCPError(BuildError);
	TArray<FCheck> Checks;
	const TSharedPtr<FJsonObject> Report = Validate(L, IsRim, Outer, Sheet, S, bBody ? &BodyTriangles : nullptr, bBody ? &BodyPositions : nullptr, Checks);
	const bool bPass = Report->GetBoolField(TEXT("pass"));

	auto Result = MCPSuccess();
	SetSection(Result, L);
	Result->SetObjectField(TEXT("sourceLayers"), Summary(L, false));
	Result->SetStringField(TEXT("materialSlotName"), SlotString);
	Result->SetNumberField(TEXT("targetEdgeLengthCm"), S.EdgeLength);
	Result->SetNumberField(TEXT("maxHolePerimeterCm"), S.MaxHolePerimeter);
	Result->SetNumberField(TEXT("inwardOffsetCm"), S.InwardOffset);
	Result->SetNumberField(TEXT("rimVertexCount"), RimCount);
	Result->SetNumberField(TEXT("refusedSourceTriangles"), Refused);
	Result->SetNumberField(TEXT("holesFilled"), Sheet.HolesFilled);
	Result->SetNumberField(TEXT("openingsKept"), Sheet.OpeningsKept);
	Result->SetNumberField(TEXT("proxyVertexCount"), Sheet.Positions.Num());
	Result->SetNumberField(TEXT("proxyTriangleCount"), Sheet.Triangles.Num());
	Result->SetNumberField(TEXT("sourceTriangleCount"), L.Section.Triangles.Num());
	Result->SetObjectField(TEXT("quality"), Report);
	if (bDryRun)
	{
		Result->SetBoolField(TEXT("dryRun"), true);
		Result->SetBoolField(TEXT("wouldPass"), bPass);
		Result->SetBoolField(TEXT("saved"), false);
		MCPSetNoRollback(Result, TEXT("dryRun changed nothing."));
		return MCPResult(Result);
	}
	if (!bPass)
	{
		// Never hand back a bad sheet: refuse with the report, so the caller can adjust or split the garment.
		TArray<FString> Failed;
		for (const FCheck& Check : Checks) if (!Check.bPass) Failed.Add(FString::Printf(TEXT("%s %g (limit %g)"), *Check.Name, Check.Value, Check.Threshold));
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), FString::Printf(TEXT("The proxy sheet missed its quality thresholds, so nothing was written: %s. quality.checks says why for each; adjust the parameters or pass looser thresholds."),
			*FString::Join(Failed, TEXT("; "))));
		Result->SetBoolField(TEXT("saved"), false);
		MCPSetNoRollback(Result, TEXT("Nothing was written."));
		return MCPResult(Result);
	}
	if (auto Blocked = MCPAssetWriteBlockedError(L.Mesh, L.Mesh->GetPathName(), TEXT("add a proxy section"))) return Blocked;

	TArray<FVector> Normals;
	Normals.Init(FVector::ZeroVector, Sheet.Positions.Num());
	for (const FIntVector& Tri : Sheet.Triangles)
	{
		const FVector Cross = FVector::CrossProduct(Sheet.Positions[Tri.Z] - Sheet.Positions[Tri.X], Sheet.Positions[Tri.Y] - Sheet.Positions[Tri.X]);
		Normals[Tri.X] += Cross;
		Normals[Tri.Y] += Cross;
		Normals[Tri.Z] += Cross;
	}

	{
		FScopedTransaction Transaction(NSLOCTEXT("UEMCP", "BuildGarmentProxySection", "Build Garment Proxy Section"));
		L.Mesh->Modify();
		L.Mesh->ModifyMeshDescription(L.LodIndex);
		FSkeletalMaterial Material;
		const TArray<FSkeletalMaterial>& Existing = L.Mesh->GetMaterials();
		if (Existing.IsValidIndex(L.Section.MaterialIndex)) Material.MaterialInterface = Existing[L.Section.MaterialIndex].MaterialInterface;
		Material.MaterialSlotName = Slot;
		Material.ImportedMaterialSlotName = Slot;
		L.Mesh->GetMaterials().Add(Material);

		FSkeletalMeshAttributes Attributes(*L.Description);
		const FPolygonGroupID Group = L.Description->CreatePolygonGroup();
		Attributes.GetPolygonGroupMaterialSlotNames()[Group] = Slot;
		TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> InstanceNormals = Attributes.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector3f> Tangents = Attributes.GetVertexInstanceTangents();
		TVertexInstanceAttributesRef<float> Signs = Attributes.GetVertexInstanceBinormalSigns();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
		const TArray<FName> Profiles = Attributes.GetSkinWeightProfileNames();
		TArray<FVertexInstanceID> Instances;
		for (int32 Index = 0; Index < Sheet.Positions.Num(); ++Index)
		{
			const FVertexID Vertex = L.Description->CreateVertex();
			Positions[Vertex] = FVector3f(Sheet.Positions[Index]);
			Attributes.GetVertexSkinWeights().Set(Vertex, Sheet.Weights[Index]);
			for (const FName& Profile : Profiles)
			{
				if (!Profile.IsNone()) Attributes.GetVertexSkinWeights(Profile).Set(Vertex, Sheet.Weights[Index]);
			}
			const FVertexInstanceID Instance = L.Description->CreateVertexInstance(Vertex);
			const FVector Normal = Normals[Index].GetSafeNormal(UE_SMALL_NUMBER, FVector::ZAxisVector);
			const FVector Tangent = FVector::CrossProduct(FMath::Abs(Normal.Z) < 0.9 ? FVector::ZAxisVector : FVector::XAxisVector, Normal).GetSafeNormal();
			if (InstanceNormals.IsValid()) InstanceNormals[Instance] = FVector3f(Normal);
			if (Tangents.IsValid()) Tangents[Instance] = FVector3f(Tangent);
			if (Signs.IsValid()) Signs[Instance] = 1.0f;
			if (UVs.IsValid())
			{
				for (int32 Channel = 0; Channel < UVs.GetNumChannels(); ++Channel) UVs.Set(Instance, Channel, FVector2f::ZeroVector);
			}
			Instances.Add(Instance);
		}
		for (const FIntVector& Tri : Sheet.Triangles)
		{
			const FVertexInstanceID Corners[3] = { Instances[Tri.X], Instances[Tri.Y], Instances[Tri.Z] };
			L.Description->CreateTriangle(Group, Corners);
		}
		if (!MCPSkinSection::CommitAndBuild(L.Mesh, L.LodIndex, false, true))
		{
			return MCPError(FString::Printf(TEXT("Failed to commit the proxy to LOD %d of '%s'; undo the transaction to put the mesh back"), L.LodIndex, *L.Mesh->GetPathName()));
		}
	}

	const int32 ProxySection = SectionWithSlot(L.Mesh, L.LodIndex, Slot);
	Result->SetNumberField(TEXT("proxySectionIndex"), ProxySection);
	Result->SetBoolField(TEXT("dryRun"), false);
	MCPSetCreated(Result);
	if (ProxySection == INDEX_NONE)
	{
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), TEXT("The proxy was added to the source geometry but the build made no render section for its material slot"));
	}
	else
	{
		auto Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("skeletalMeshPath"), L.Mesh->GetPathName());
		Payload->SetNumberField(TEXT("lodIndex"), L.LodIndex);
		Payload->SetNumberField(TEXT("sectionIndex"), ProxySection);
		Payload->SetBoolField(TEXT("save"), bSave);
		MCPSetRollback(Result, TEXT("remove_skeletal_mesh_section"), Payload);
	}
	if (bSave)
	{
		FString SaveError;
		if (!SaveAssetPackageChecked(L.Mesh, SaveError))
		{
			Result->SetBoolField(TEXT("saved"), false);
			Result->SetStringField(TEXT("saveError"), SaveError);
			return MCPResult(Result);
		}
	}
	Result->SetBoolField(TEXT("saved"), bSave);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::RemoveSkeletalMeshSection(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	MCPReadParamsAhead(Params, { TEXT("skeletalMeshPath"), TEXT("sectionIndex"), TEXT("lodIndex"), TEXT("save") });
	FString MeshPath;
	if (auto Error = RequireString(Params, TEXT("skeletalMeshPath"), MeshPath)) return Error;
	USkeletalMesh* Mesh = LoadAssetByPath<USkeletalMesh>(MeshPath);
	if (!Mesh) return MCPError(FString::Printf(TEXT("SkeletalMesh not found: %s"), *MeshPath));
	int32 LodIndex = 0;
	if (HasParam(Params, TEXT("lodIndex")))
	{
		if (auto Error = MCPParseFiniteInteger(Params, TEXT("lodIndex"), LodIndex, TEXT("params"))) return Error;
	}
	int32 SectionIndex = 0;
	if (auto Error = MCPParseFiniteInteger(Params, TEXT("sectionIndex"), SectionIndex, TEXT("params"))) return Error;
	const bool bSave = OptionalBool(Params, TEXT("save"), true);
	FMeshDescription* Description = nullptr;
	if (auto Error = MCPSkinSection::SourceLod(Mesh, LodIndex, Description)) return Error;
	MCPSkinSection::FSection Section;
	if (auto Error = MCPSkinSection::ResolveSection(Mesh, LodIndex, *Description, SectionIndex, TEXT("sectionIndex"), Section)) return Error;
	if (Section.Groups.Num() >= Description->PolygonGroups().Num())
	{
		return MCPError(TEXT("That section holds every polygon of the LOD; a SkeletalMesh cannot be left without geometry"));
	}
	if (auto Blocked = MCPAssetWriteBlockedError(Mesh, Mesh->GetPathName(), TEXT("remove a section"))) return Blocked;

	const int32 TriangleCount = Section.Triangles.Num();
	bool bSlotRemoved = false;
	{
		FScopedTransaction Transaction(NSLOCTEXT("UEMCP", "RemoveSkeletalMeshSection", "Remove Skeletal Mesh Section"));
		Mesh->Modify();
		Mesh->ModifyMeshDescription(LodIndex);
		TArray<FPolygonID> Polygons;
		for (const FPolygonGroupID Group : Section.Groups) Polygons.Append(Description->GetPolygonGroupPolygonIDs(Group));
		TArray<FEdgeID> OrphanedEdges;
		TArray<FVertexInstanceID> OrphanedInstances;
		TArray<FPolygonGroupID> OrphanedGroups;
		for (const FPolygonID Polygon : Polygons) Description->DeletePolygon(Polygon, &OrphanedEdges, &OrphanedInstances, &OrphanedGroups);
		TArray<FVertexID> OrphanedVertices;
		for (const FVertexInstanceID Instance : OrphanedInstances) Description->DeleteVertexInstance(Instance, &OrphanedVertices);
		for (const FEdgeID Edge : OrphanedEdges) Description->DeleteEdge(Edge, &OrphanedVertices);
		for (const FVertexID Vertex : OrphanedVertices)
		{
			if (Description->IsVertexValid(Vertex) && Description->GetVertexVertexInstanceIDs(Vertex).IsEmpty()) Description->DeleteVertex(Vertex);
		}
		for (const FPolygonGroupID Group : Section.Groups)
		{
			if (Description->IsPolygonGroupValid(Group)) Description->DeletePolygonGroup(Group);
		}
		// A channelled attribute updates its element count only inside its per-channel
		// remap, so on a mesh with no UV channels the triangle UV index attribute keeps
		// its old count through Compact, and the next triangle created trips
		// FAttributesSetBase::Insert's size check. Give it one channel while compacting.
		TTriangleAttributesRef<TArrayView<FUVID>> TriangleUVs;
		if (Description->TriangleAttributes().HasAttribute(MeshAttribute::Triangle::UVIndex))
		{
			TriangleUVs = Description->TriangleAttributes().GetAttributesRef<TArrayView<FUVID>>(MeshAttribute::Triangle::UVIndex);
		}
		const bool bNoUVChannels = TriangleUVs.IsValid() && TriangleUVs.GetNumChannels() == 0;
		if (bNoUVChannels) TriangleUVs.SetNumChannels(1);
		FElementIDRemappings Remappings;
		Description->Compact(Remappings);
		if (bNoUVChannels)
		{
			Description->TriangleAttributes().GetAttributesRef<TArrayView<FUVID>>(MeshAttribute::Triangle::UVIndex).SetNumChannels(0);
		}
		// The section's slot goes too when it is the last one, so no other section's index shifts.
		TArray<FSkeletalMaterial>& Materials = Mesh->GetMaterials();
		if (Section.MaterialIndex == Materials.Num() - 1 && Mesh->GetLODNum() == 1)
		{
			Materials.RemoveAt(Section.MaterialIndex);
			bSlotRemoved = true;
		}
		if (!MCPSkinSection::CommitAndBuild(Mesh, LodIndex, false, true))
		{
			return MCPError(FString::Printf(TEXT("Failed to commit LOD %d of '%s'; undo the transaction to put the section back"), LodIndex, *Mesh->GetPathName()));
		}
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("skeletalMeshPath"), Mesh->GetPathName());
	Result->SetNumberField(TEXT("lodIndex"), LodIndex);
	Result->SetNumberField(TEXT("sectionIndex"), SectionIndex);
	Result->SetStringField(TEXT("materialSlotName"), Section.MaterialSlotName);
	Result->SetNumberField(TEXT("removedTriangles"), TriangleCount);
	Result->SetBoolField(TEXT("materialSlotRemoved"), bSlotRemoved);
	Result->SetNumberField(TEXT("sectionCount"), MCPSkinSection::SectionCount(Mesh, LodIndex));
	Result->SetBoolField(TEXT("deleted"), true);
	Result->SetBoolField(TEXT("alreadyDeleted"), false);
	MCPSetNoRollback(Result, TEXT("The section's geometry is gone from the source LOD; editor undo restores it, or rebuild a proxy with build_garment_proxy_section."));
	if (bSave)
	{
		FString SaveError;
		if (!SaveAssetPackageChecked(Mesh, SaveError))
		{
			Result->SetBoolField(TEXT("saved"), false);
			Result->SetStringField(TEXT("saveError"), SaveError);
			return MCPResult(Result);
		}
	}
	Result->SetBoolField(TEXT("saved"), bSave);
	return MCPResult(Result);
}
