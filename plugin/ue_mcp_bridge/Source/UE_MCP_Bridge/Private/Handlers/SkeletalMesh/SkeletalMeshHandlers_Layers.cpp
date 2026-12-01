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
// from the body's vertical axis is on the outer wall. The proxy is the
// outer wall and every single-walled region, decimated by vertex clustering and
// skinned from the source vertices it was made from, added as a new polygon group
// with its own material slot, so the build makes it an ordinary render section
// of the same mesh that clothing can be created from.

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

	/** Bind-pose positions, area-weighted normals, one-ring neighbours and vertex areas. */
	void Prepare(FLayers& L)
	{
		const TVertexAttributesConstRef<FVector3f> Source = L.Description->GetVertexPositions();
		FBox Whole(ForceInit);
		for (const FVertexID Vertex : L.Description->Vertices().GetElementIDs()) Whole += FVector(Source[Vertex]);
		L.Center = Whole.IsValid ? Whole.GetCenter() : FVector::ZeroVector;
		const int32 Count = L.Section.Vertices.Num();
		for (int32 Index = 0; Index < Count; ++Index)
		{
			L.LocalOf.Add(L.Section.Vertices[Index].GetValue(), Index);
			L.Positions.Add(FVector(Source[L.Section.Vertices[Index]]));
		}
		L.Normals.Init(FVector::ZeroVector, Count);
		L.Areas.Init(0.0, Count);
		L.Neighbours.SetNum(Count);
		for (const FIntVector& Tri : L.Section.Triangles)
		{
			const int32 A = L.LocalOf[Tri.X], B = L.LocalOf[Tri.Y], C = L.LocalOf[Tri.Z];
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

	/** Classifies every vertex as single, outer or inner wall. */
	void Classify(FLayers& L, double MaxGap, double MinOpposition)
	{
		const int32 Count = L.Positions.Num();
		L.Layer.Init(ELayer::Single, Count);
		L.Gap.Init(0.0, Count);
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
			// The wall farther from the body's vertical axis is the outer one.
			const FVector2D Mine(L.Positions[Index] - L.Center);
			const FVector2D Theirs(L.Positions[Partner] - L.Center);
			L.Layer[Index] = Mine.SizeSquared() >= Theirs.SizeSquared() ? ELayer::Outer : ELayer::Inner;
		}
	}

	TSharedPtr<FJsonObject> Summary(const FLayers& L, bool bWithIds)
	{
		double TotalArea = 0.0, DoubleArea = 0.0;
		int32 Outer = 0, Inner = 0;
		TArray<TSharedPtr<FJsonValue>> OuterIds, InnerIds, SingleIds;
		for (int32 Index = 0; Index < L.Positions.Num(); ++Index)
		{
			TotalArea += L.Areas[Index];
			const TSharedPtr<FJsonValue> Id = MakeShared<FJsonValueNumber>(L.Section.Vertices[Index].GetValue());
			switch (L.Layer[Index])
			{
			case ELayer::Outer: ++Outer; DoubleArea += L.Areas[Index]; if (bWithIds) OuterIds.Add(Id); break;
			case ELayer::Inner: ++Inner; DoubleArea += L.Areas[Index]; if (bWithIds) InnerIds.Add(Id); break;
			default: if (bWithIds) SingleIds.Add(Id); break;
			}
		}
		TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
		const int32 Count = L.Positions.Num();
		Out->SetNumberField(TEXT("vertexCount"), Count);
		Out->SetNumberField(TEXT("doubleWalledVertexCount"), Outer + Inner);
		Out->SetNumberField(TEXT("outerVertexCount"), Outer);
		Out->SetNumberField(TEXT("innerVertexCount"), Inner);
		Out->SetNumberField(TEXT("doubleWalledShare"), Count > 0 ? static_cast<double>(Outer + Inner) / Count : 0.0);
		Out->SetNumberField(TEXT("doubleWalledAreaShare"), TotalArea > 0.0 ? DoubleArea / TotalArea : 0.0);
		if (bWithIds)
		{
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
		TEXT("cellSizeCm"), TEXT("materialSlotName"), TEXT("dryRun"), TEXT("save") });
	using namespace MCPSectionLayers;
	double MaxGap = 0.0, Opposition = 0.0;
	if (auto Error = ParseGap(Params, MaxGap, Opposition)) return Error;
	const double CellSize = OptionalNumber(Params, TEXT("cellSizeCm"), 2.0);
	if (!FMath::IsFinite(CellSize) || CellSize < 0.0 || CellSize > 100.0) return MCPError(TEXT("cellSizeCm must be 0 (no decimation) to 100"));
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
	Classify(L, MaxGap, Opposition);

	// Keep the outer wall and single-walled regions: every triangle with no inner-wall corner.
	TArray<FIntVector> Kept;
	for (const FIntVector& Tri : L.Section.Triangles)
	{
		const int32 A = L.LocalOf[Tri.X], B = L.LocalOf[Tri.Y], C = L.LocalOf[Tri.Z];
		if (L.Layer[A] == ELayer::Inner || L.Layer[B] == ELayer::Inner || L.Layer[C] == ELayer::Inner) continue;
		Kept.Add(FIntVector(A, B, C));
	}
	if (Kept.IsEmpty()) return MCPError(TEXT("No triangle of the garment is free of the inner wall, so there is no outer shell to build from; lower maxGapCm"));

	// Decimate by vertex clustering: every kept vertex in one cell becomes one proxy vertex.
	TMap<FIntVector, int32> ClusterOf;
	TArray<int32> ProxyOf;
	ProxyOf.Init(INDEX_NONE, L.Positions.Num());
	TArray<FVector> ProxyPosition;
	TArray<TArray<int32>> Members;
	for (const FIntVector& Tri : Kept)
	{
		for (const int32 Local : { Tri.X, Tri.Y, Tri.Z })
		{
			if (ProxyOf[Local] != INDEX_NONE) continue;
			const FVector& P = L.Positions[Local];
			const FIntVector Key = CellSize > 0.0
				? FIntVector(FMath::FloorToInt(P.X / CellSize), FMath::FloorToInt(P.Y / CellSize), FMath::FloorToInt(P.Z / CellSize))
				: FIntVector(Local, 0, 0);
			int32* Found = ClusterOf.Find(Key);
			if (!Found)
			{
				Found = &ClusterOf.Add(Key, Members.Num());
				Members.AddDefaulted();
				ProxyPosition.Add(FVector::ZeroVector);
			}
			ProxyOf[Local] = *Found;
			Members[*Found].Add(Local);
		}
	}
	for (int32 Proxy = 0; Proxy < Members.Num(); ++Proxy)
	{
		FVector Sum = FVector::ZeroVector;
		for (const int32 Local : Members[Proxy]) Sum += L.Positions[Local];
		ProxyPosition[Proxy] = Sum / Members[Proxy].Num();
	}
	TArray<FIntVector> ProxyTriangles;
	TSet<FIntVector> Seen;
	for (const FIntVector& Tri : Kept)
	{
		const FIntVector P(ProxyOf[Tri.X], ProxyOf[Tri.Y], ProxyOf[Tri.Z]);
		if (P.X == P.Y || P.Y == P.Z || P.Z == P.X) continue;
		// A triangle and its rotations are the same face.
		int32 Corners[3] = { P.X, P.Y, P.Z };
		int32 Lowest = 0;
		for (int32 C = 1; C < 3; ++C) if (Corners[C] < Corners[Lowest]) Lowest = C;
		const FIntVector Canonical(Corners[Lowest], Corners[(Lowest + 1) % 3], Corners[(Lowest + 2) % 3]);
		bool bAlready = false;
		Seen.Add(Canonical, &bAlready);
		if (!bAlready) ProxyTriangles.Add(P);
	}
	if (ProxyTriangles.IsEmpty()) return MCPError(TEXT("Decimation collapsed every triangle; lower cellSizeCm"));

	// Skin each proxy vertex from the source vertices it was made from.
	const FReferenceSkeleton& Ref = L.Mesh->GetRefSkeleton();
	int32 MaxInfluences = UE::AnimationCore::MaxInlineBoneWeightCount;
	if (const FSkeletalMeshLODInfo* Info = L.Mesh->GetLODInfo(L.LodIndex))
	{
		MaxInfluences = FMath::Clamp(FGPUBaseSkinVertexFactory::GetBoneInfluenceLimitForAsset(Info->BuildSettings.BoneInfluenceLimit), 1, UE::AnimationCore::MaxInlineBoneWeightCount);
	}
	FSkeletalMeshConstAttributes ConstAttributes(*L.Description);
	const FSkinWeightsVertexAttributesConstRef SourceWeights = ConstAttributes.GetVertexSkinWeights();
	TArray<UE::AnimationCore::FBoneWeights> ProxyWeights;
	for (int32 Proxy = 0; Proxy < Members.Num(); ++Proxy)
	{
		TMap<int32, float> Sum;
		for (const int32 Local : Members[Proxy])
		{
			const FVertexBoneWeightsConst Influences = SourceWeights.Get(L.Section.Vertices[Local]);
			for (int32 Influence = 0; Influence < Influences.Num(); ++Influence)
			{
				Sum.FindOrAdd(static_cast<int32>(Influences[Influence].GetBoneIndex())) += Influences[Influence].GetWeight();
			}
		}
		TArray<UE::AnimationCore::FBoneWeight> Requested;
		for (const TPair<int32, float>& Entry : Sum)
		{
			if (Entry.Value > 0.0f && Ref.IsValidIndex(Entry.Key)) Requested.Emplace(static_cast<FBoneIndexType>(Entry.Key), Entry.Value);
		}
		if (Requested.IsEmpty()) Requested.Emplace(static_cast<FBoneIndexType>(0), 1.0f);
		UE::AnimationCore::FBoneWeightsSettings Settings;
		Settings.SetMaxWeightCount(MaxInfluences);
		ProxyWeights.Add(UE::AnimationCore::FBoneWeights::Create(Requested, Settings));
	}

	auto Result = MCPSuccess();
	SetSection(Result, L);
	Result->SetObjectField(TEXT("layers"), Summary(L, false));
	Result->SetStringField(TEXT("materialSlotName"), SlotString);
	Result->SetNumberField(TEXT("cellSizeCm"), CellSize);
	Result->SetNumberField(TEXT("proxyVertexCount"), Members.Num());
	Result->SetNumberField(TEXT("proxyTriangleCount"), ProxyTriangles.Num());
	Result->SetNumberField(TEXT("sourceTriangleCount"), L.Section.Triangles.Num());
	if (bDryRun)
	{
		Result->SetBoolField(TEXT("dryRun"), true);
		Result->SetBoolField(TEXT("saved"), false);
		MCPSetNoRollback(Result, TEXT("dryRun changed nothing."));
		return MCPResult(Result);
	}
	if (auto Blocked = MCPAssetWriteBlockedError(L.Mesh, L.Mesh->GetPathName(), TEXT("add a proxy section"))) return Blocked;

	// Area-weighted normals of the proxy, so its vertex instances face the way the outer wall does.
	TArray<FVector> ProxyNormal;
	ProxyNormal.Init(FVector::ZeroVector, Members.Num());
	for (const FIntVector& Tri : ProxyTriangles)
	{
		const FVector Cross = FVector::CrossProduct(ProxyPosition[Tri.Z] - ProxyPosition[Tri.X], ProxyPosition[Tri.Y] - ProxyPosition[Tri.X]);
		ProxyNormal[Tri.X] += Cross;
		ProxyNormal[Tri.Y] += Cross;
		ProxyNormal[Tri.Z] += Cross;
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
		TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector3f> Tangents = Attributes.GetVertexInstanceTangents();
		TVertexInstanceAttributesRef<float> Signs = Attributes.GetVertexInstanceBinormalSigns();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
		const TArray<FName> Profiles = Attributes.GetSkinWeightProfileNames();
		TArray<FVertexInstanceID> Instances;
		for (int32 Proxy = 0; Proxy < Members.Num(); ++Proxy)
		{
			const FVertexID Vertex = L.Description->CreateVertex();
			Positions[Vertex] = FVector3f(ProxyPosition[Proxy]);
			Attributes.GetVertexSkinWeights().Set(Vertex, ProxyWeights[Proxy]);
			for (const FName& Profile : Profiles)
			{
				if (!Profile.IsNone()) Attributes.GetVertexSkinWeights(Profile).Set(Vertex, ProxyWeights[Proxy]);
			}
			const FVertexInstanceID Instance = L.Description->CreateVertexInstance(Vertex);
			const FVector Normal = ProxyNormal[Proxy].GetSafeNormal(UE_SMALL_NUMBER, FVector::ZAxisVector);
			const FVector Tangent = FVector::CrossProduct(FMath::Abs(Normal.Z) < 0.9 ? FVector::ZAxisVector : FVector::XAxisVector, Normal).GetSafeNormal();
			if (Normals.IsValid()) Normals[Instance] = FVector3f(Normal);
			if (Tangents.IsValid()) Tangents[Instance] = FVector3f(Tangent);
			if (Signs.IsValid()) Signs[Instance] = 1.0f;
			if (UVs.IsValid())
			{
				for (int32 Channel = 0; Channel < UVs.GetNumChannels(); ++Channel) UVs.Set(Instance, Channel, FVector2f::ZeroVector);
			}
			Instances.Add(Instance);
		}
		for (const FIntVector& Tri : ProxyTriangles)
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
		FElementIDRemappings Remappings;
		Description->Compact(Remappings);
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
