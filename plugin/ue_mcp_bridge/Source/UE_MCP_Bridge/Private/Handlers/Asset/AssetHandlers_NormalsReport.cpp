// asset(read_mesh_normals_report) (#2211): a mesh LOD's shading-normal state in
// one call. Counts from the source MeshDescription (vertices, vertex instances,
// hard edges, vertices whose instances carry different normals), the build
// settings that decide whether those normals are kept or recomputed, and where
// the normal discontinuities fall. Static and skeletal meshes alike.
//
// Translation-unit partition of FAssetHandlers; registration lives in
// AssetHandlers.cpp.

#include "AssetHandlers.h"
#include "HandlerUtils.h"

#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Engine/StaticMesh.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"

namespace
{
	void MCPNormalsBuildFlags(TSharedPtr<FJsonObject>& Out, bool bRecomputeNormals, bool bRecomputeTangents, bool bMikk, bool bWeighted)
	{
		TSharedPtr<FJsonObject> B = MakeShared<FJsonObject>();
		B->SetBoolField(TEXT("recomputeNormals"), bRecomputeNormals);
		B->SetBoolField(TEXT("recomputeTangents"), bRecomputeTangents);
		B->SetBoolField(TEXT("useMikkTSpace"), bMikk);
		B->SetBoolField(TEXT("computeWeightedNormals"), bWeighted);
		B->SetStringField(TEXT("normalsSource"), bRecomputeNormals ? TEXT("recomputed at build (imported normals ignored where the build can recompute them)") : TEXT("imported (the MeshDescription's normals are used as they are)"));
		Out->SetObjectField(TEXT("buildSettings"), B);
	}
}

TSharedPtr<FJsonValue> FAssetHandlers::ReadMeshNormalsReport(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("lodIndex"), TEXT("splitAngleDeg"), TEXT("maxDiscontinuities") });
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	const int32 Lod = FMath::Max(0, OptionalInt(Params, TEXT("lodIndex"), 0));
	const double SplitAngle = FMath::Clamp(OptionalNumber(Params, TEXT("splitAngleDeg"), 1.0), 0.0, 180.0);
	const int32 MaxRows = FMath::Clamp(OptionalInt(Params, TEXT("maxDiscontinuities"), 50), 0, 5000);

	UObject* Asset = LoadAssetByPath<UObject>(AssetPath);
	if (!Asset) return MCPAssetLoadError(AssetPath, TEXT("UStaticMesh or USkeletalMesh"));
	TSharedPtr<FJsonObject> Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), Asset->GetPathName());
	Result->SetNumberField(TEXT("lodIndex"), Lod);
	const FMeshDescription* Description = nullptr;
	if (UStaticMesh* SM = Cast<UStaticMesh>(Asset))
	{
		if (Lod >= SM->GetNumSourceModels()) return MCPError(FString::Printf(TEXT("lodIndex %d is past the %d source LOD(s)"), Lod, SM->GetNumSourceModels()));
		Description = SM->GetMeshDescription(Lod);
		const FMeshBuildSettings& S = SM->GetSourceModel(Lod).BuildSettings;
		MCPNormalsBuildFlags(Result, S.bRecomputeNormals, S.bRecomputeTangents, S.bUseMikkTSpace, S.bComputeWeightedNormals);
		Result->SetStringField(TEXT("meshType"), TEXT("StaticMesh"));
	}
	else if (USkeletalMesh* SK = Cast<USkeletalMesh>(Asset))
	{
		const FSkeletalMeshLODInfo* Info = SK->GetLODInfo(Lod);
		if (!Info) return MCPError(FString::Printf(TEXT("lodIndex %d is past the %d LOD(s)"), Lod, SK->GetLODNum()));
		Description = SK->HasMeshDescription(Lod) ? SK->GetMeshDescription(Lod) : nullptr;
		const FSkeletalMeshBuildSettings& S = Info->BuildSettings;
		MCPNormalsBuildFlags(Result, S.bRecomputeNormals, S.bRecomputeTangents, S.bUseMikkTSpace, S.bComputeWeightedNormals);
		Result->SetStringField(TEXT("meshType"), TEXT("SkeletalMesh"));
	}
	else
	{
		return MCPError(FString::Printf(TEXT("%s is a %s; read_mesh_normals_report reads a StaticMesh or SkeletalMesh"), *AssetPath, *Asset->GetClass()->GetName()));
	}
	if (!Description) return MCPError(TEXT("This LOD has no source MeshDescription (a generated or reduced LOD keeps only render data)"));

	const FStaticMeshConstAttributes Attributes(*Description);
	const auto Normals = Attributes.GetVertexInstanceNormals();
	const auto Positions = Attributes.GetVertexPositions();
	const auto Hard = Attributes.GetEdgeHardnesses();
	if (!Normals.IsValid() || !Positions.IsValid()) return MCPError(TEXT("The MeshDescription has no vertex-instance normals"));

	int32 HardEdges = 0;
	if (Hard.IsValid())
	{
		for (const FEdgeID E : Description->Edges().GetElementIDs()) HardEdges += Hard[E] ? 1 : 0;
	}
	int32 ZeroNormals = 0;
	for (const FVertexInstanceID VI : Description->VertexInstances().GetElementIDs())
	{
		if (FVector3f(Normals[VI]).IsNearlyZero()) ++ZeroNormals;
	}

	// A vertex is split when two of its instances' normals differ by more than splitAngleDeg.
	const double CosLimit = FMath::Cos(FMath::DegreesToRadians(SplitAngle));
	struct FSplit { int32 Vertex; FVector3f Position; double MaxAngle; int32 Instances; };
	TArray<FSplit> Splits;
	for (const FVertexID V : Description->Vertices().GetElementIDs())
	{
		const TArrayView<const FVertexInstanceID> Instances = Description->GetVertexVertexInstanceIDs(V);
		if (Instances.Num() < 2) continue;
		double MinDot = 1.0;
		for (int32 a = 0; a < Instances.Num(); ++a)
		{
			const FVector3f Na = FVector3f(Normals[Instances[a]]).GetSafeNormal();
			for (int32 b = a + 1; b < Instances.Num(); ++b)
			{
				MinDot = FMath::Min(MinDot, (double)FVector3f::DotProduct(Na, FVector3f(Normals[Instances[b]]).GetSafeNormal()));
			}
		}
		if (MinDot < CosLimit)
		{
			Splits.Add({ V.GetValue(), Positions[V], FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(MinDot, -1.0, 1.0))), Instances.Num() });
		}
	}
	Splits.Sort([](const FSplit& A, const FSplit& B) { return A.MaxAngle > B.MaxAngle; });
	TArray<TSharedPtr<FJsonValue>> Rows;
	FBox SplitBounds(ForceInit);
	for (const FSplit& S : Splits) SplitBounds += FVector(S.Position);
	for (int32 i = 0; i < FMath::Min(MaxRows, Splits.Num()); ++i)
	{
		TSharedPtr<FJsonObject> R = MakeShared<FJsonObject>();
		R->SetNumberField(TEXT("vertexId"), Splits[i].Vertex);
		R->SetObjectField(TEXT("position"), MCPVec3ToJsonObject(FVector(Splits[i].Position)));
		R->SetNumberField(TEXT("maxAngleDeg"), Splits[i].MaxAngle);
		R->SetNumberField(TEXT("instances"), Splits[i].Instances);
		Rows.Add(MakeShared<FJsonValueObject>(R));
	}

	Result->SetNumberField(TEXT("vertices"), Description->Vertices().Num());
	Result->SetNumberField(TEXT("vertexInstances"), Description->VertexInstances().Num());
	Result->SetNumberField(TEXT("triangles"), Description->Triangles().Num());
	Result->SetNumberField(TEXT("edges"), Description->Edges().Num());
	Result->SetNumberField(TEXT("hardEdges"), HardEdges);
	Result->SetNumberField(TEXT("zeroLengthNormals"), ZeroNormals);
	Result->SetNumberField(TEXT("splitAngleDeg"), SplitAngle);
	Result->SetNumberField(TEXT("normalSplitVertices"), Splits.Num());
	Result->SetNumberField(TEXT("normalSplitShare"), Description->Vertices().Num() ? static_cast<double>(Splits.Num()) / Description->Vertices().Num() : 0.0);
	if (SplitBounds.IsValid)
	{
		TSharedPtr<FJsonObject> B = MakeShared<FJsonObject>();
		B->SetObjectField(TEXT("min"), MCPVec3ToJsonObject(SplitBounds.Min));
		B->SetObjectField(TEXT("max"), MCPVec3ToJsonObject(SplitBounds.Max));
		Result->SetObjectField(TEXT("splitBounds"), B);
	}
	Result->SetArrayField(TEXT("discontinuities"), Rows);
	Result->SetBoolField(TEXT("discontinuitiesTruncated"), Splits.Num() > Rows.Num());
	return MCPResult(Result);
}
