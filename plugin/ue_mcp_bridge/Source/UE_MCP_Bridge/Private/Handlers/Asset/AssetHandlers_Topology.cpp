// asset(analyze_mesh_topology) (#1945): a StaticMesh LOD's topology from its
// source MeshDescription, optionally limited to some material slots: triangle
// and vertex counts, boundary and non-manifold edges, hole loops, whether the
// kept part is closed, its volume, area and bounds. Answers "is slot 0 of this
// trunk mesh still watertight" without converting to a DynamicMesh by hand.
//
// Translation-unit partition of FAssetHandlers; registration lives in
// AssetHandlers.cpp.

#include "AssetHandlers.h"
#include "HandlerUtils.h"

#include "Engine/StaticMesh.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"

TSharedPtr<FJsonValue> FAssetHandlers::AnalyzeMeshTopology(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("lodIndex"), TEXT("keepMaterialSlots"), TEXT("excludeMaterialSlots"), TEXT("weldTolerance") });
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	const int32 Lod = FMath::Max(0, OptionalInt(Params, TEXT("lodIndex"), 0));
	const double Weld = FMath::Max(0.0, OptionalNumber(Params, TEXT("weldTolerance"), 0.0));
	TSet<int32> Keep, Exclude;
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (TryGetArrayParam(Params, TEXT("keepMaterialSlots"), Values) && Values) for (const auto& V : *Values) Keep.Add(static_cast<int32>(V->AsNumber()));
	if (TryGetArrayParam(Params, TEXT("excludeMaterialSlots"), Values) && Values) for (const auto& V : *Values) Exclude.Add(static_cast<int32>(V->AsNumber()));

	UStaticMesh* Mesh = LoadAssetByPath<UStaticMesh>(AssetPath);
	if (!Mesh) return MCPAssetLoadError(AssetPath, TEXT("UStaticMesh"));
	if (Lod >= Mesh->GetNumSourceModels()) return MCPError(FString::Printf(TEXT("lodIndex %d is past the %d source LOD(s)"), Lod, Mesh->GetNumSourceModels()));
	const FMeshDescription* Description = Mesh->GetMeshDescription(Lod);
	if (!Description) return MCPError(TEXT("This LOD has no source MeshDescription"));
	const FStaticMeshConstAttributes Attributes(*Description);
	const auto Positions = Attributes.GetVertexPositions();

	// Weld by position (optionally within weldTolerance) so UV and normal seams,
	// which split vertices in the description, do not count as holes.
	TMap<FIntVector, int32> Cells;
	TArray<int32> WeldOf;
	WeldOf.Init(INDEX_NONE, Description->Vertices().GetArraySize());
	TArray<FVector> Welded;
	const double Cell = Weld > 0.0 ? Weld : 1e-4;
	for (const FVertexID V : Description->Vertices().GetElementIDs())
	{
		const FVector P(Positions[V]);
		const FIntVector Key(FMath::RoundToInt(P.X / Cell), FMath::RoundToInt(P.Y / Cell), FMath::RoundToInt(P.Z / Cell));
		if (const int32* Found = Cells.Find(Key)) { WeldOf[V.GetValue()] = *Found; continue; }
		WeldOf[V.GetValue()] = Welded.Add(P);
		Cells.Add(Key, WeldOf[V.GetValue()]);
	}

	TMap<TPair<int32, int32>, int32> EdgeUse;
	TSet<int32> UsedVerts;
	int32 Triangles = 0, Degenerate = 0;
	double Area = 0.0, SignedVolume = 0.0;
	FBox Bounds(ForceInit);
	TMap<int32, int32> PerSlot;
	for (const FTriangleID T : Description->Triangles().GetElementIDs())
	{
		const int32 Slot = Description->GetTrianglePolygonGroup(T).GetValue();
		if (Keep.Num() > 0 && !Keep.Contains(Slot)) continue;
		if (Exclude.Contains(Slot)) continue;
		const TArrayView<const FVertexID> Corners = Description->GetTriangleVertices(T);
		const int32 A = WeldOf[Corners[0].GetValue()], B = WeldOf[Corners[1].GetValue()], C = WeldOf[Corners[2].GetValue()];
		++PerSlot.FindOrAdd(Slot);
		if (A == B || B == C || A == C) { ++Degenerate; continue; }
		++Triangles;
		const FVector& PA = Welded[A];
		const FVector& PB = Welded[B];
		const FVector& PC = Welded[C];
		Area += 0.5 * FVector::CrossProduct(PB - PA, PC - PA).Size();
		SignedVolume += FVector::DotProduct(PA, FVector::CrossProduct(PB, PC)) / 6.0;
		Bounds += PA; Bounds += PB; Bounds += PC;
		UsedVerts.Add(A); UsedVerts.Add(B); UsedVerts.Add(C);
		for (const TPair<int32, int32>& E : { TPair<int32, int32>(A, B), TPair<int32, int32>(B, C), TPair<int32, int32>(C, A) })
		{
			++EdgeUse.FindOrAdd(E.Key < E.Value ? E : TPair<int32, int32>(E.Value, E.Key));
		}
	}
	int32 Boundary = 0, NonManifold = 0;
	TMap<int32, TArray<int32>> BoundaryAdj;
	for (const TPair<TPair<int32, int32>, int32>& E : EdgeUse)
	{
		if (E.Value == 1)
		{
			++Boundary;
			BoundaryAdj.FindOrAdd(E.Key.Key).Add(E.Key.Value);
			BoundaryAdj.FindOrAdd(E.Key.Value).Add(E.Key.Key);
		}
		else if (E.Value > 2) ++NonManifold;
	}
	// Hole loops: connected components of the boundary-edge graph.
	int32 Holes = 0;
	TSet<int32> Seen;
	for (const TPair<int32, TArray<int32>>& Start : BoundaryAdj)
	{
		if (Seen.Contains(Start.Key)) continue;
		++Holes;
		TArray<int32> Stack = { Start.Key };
		while (Stack.Num() > 0)
		{
			const int32 V = Stack.Pop();
			if (Seen.Contains(V)) continue;
			Seen.Add(V);
			for (int32 N : BoundaryAdj[V]) if (!Seen.Contains(N)) Stack.Add(N);
		}
	}

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), Mesh->GetPathName());
	Result->SetNumberField(TEXT("lodIndex"), Lod);
	TArray<TSharedPtr<FJsonValue>> SlotRows;
	for (const TPair<int32, int32>& S : PerSlot)
	{
		TSharedPtr<FJsonObject> R = MakeShared<FJsonObject>();
		R->SetNumberField(TEXT("slot"), S.Key);
		R->SetNumberField(TEXT("triangles"), S.Value);
		SlotRows.Add(MakeShared<FJsonValueObject>(R));
	}
	Result->SetArrayField(TEXT("keptSlots"), SlotRows);
	Result->SetNumberField(TEXT("triangles"), Triangles);
	Result->SetNumberField(TEXT("degenerateTriangles"), Degenerate);
	Result->SetNumberField(TEXT("vertices"), UsedVerts.Num());
	Result->SetNumberField(TEXT("edges"), EdgeUse.Num());
	Result->SetNumberField(TEXT("boundaryEdges"), Boundary);
	Result->SetNumberField(TEXT("nonManifoldEdges"), NonManifold);
	Result->SetNumberField(TEXT("holes"), Holes);
	Result->SetBoolField(TEXT("closed"), Triangles > 0 && Boundary == 0 && NonManifold == 0);
	Result->SetNumberField(TEXT("area"), Area);
	Result->SetNumberField(TEXT("volume"), FMath::Abs(SignedVolume));
	Result->SetBoolField(TEXT("volumeMeaningful"), Boundary == 0 && NonManifold == 0);
	if (Bounds.IsValid)
	{
		Result->SetObjectField(TEXT("boundsMin"), MCPVec3ToJsonObject(Bounds.Min));
		Result->SetObjectField(TEXT("boundsMax"), MCPVec3ToJsonObject(Bounds.Max));
	}
	Result->SetStringField(TEXT("note"), TEXT("Vertices are welded by position (weldTolerance, default exact) before edges are counted, so UV and normal seams are not holes. Units are cm and cm^2 and cm^3."));
	return MCPResult(Result);
}
