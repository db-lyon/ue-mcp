// asset(derive_static_meshes) (#1945): derive new StaticMeshes from existing
// ones in one call. Each source is duplicated, triangles outside the kept
// material slots are deleted from LOD 0's source mesh, build settings and CPU
// access are applied, and the result is rebuilt and checked for closedness by
// analyze_mesh_topology. The sources are not touched.
//
// Translation-unit partition of FAssetHandlers; registration lives in
// AssetHandlers.cpp.

#include "AssetHandlers.h"
#include "HandlerUtils.h"

#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "Engine/StaticMesh.h"
#include "MeshDescription.h"
#include "Misc/PackageName.h"
#include "StaticMeshAttributes.h"

TSharedPtr<FJsonValue> FAssetHandlers::DeriveStaticMeshes(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("items"), TEXT("keepMaterialSlots"), TEXT("recomputeNormals"), TEXT("recomputeTangents"), TEXT("removeDegenerates"), TEXT("allowCPUAccess"), TEXT("save") });
	const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
	if (!TryGetArrayParam(Params, TEXT("items"), Items) || !Items || Items->Num() == 0 || Items->Num() > 500)
	{
		return MCPError(TEXT("items lists 1 to 500 {sourcePath, destinationPath}"));
	}
	TSet<int32> Keep;
	const TArray<TSharedPtr<FJsonValue>>* KeepValues = nullptr;
	if (TryGetArrayParam(Params, TEXT("keepMaterialSlots"), KeepValues) && KeepValues) for (const auto& V : *KeepValues) Keep.Add(static_cast<int32>(V->AsNumber()));
	const bool bHasNormals = HasParam(Params, TEXT("recomputeNormals"));
	const bool bHasTangents = HasParam(Params, TEXT("recomputeTangents"));
	const bool bHasDegenerates = HasParam(Params, TEXT("removeDegenerates"));
	const bool bHasCpu = HasParam(Params, TEXT("allowCPUAccess"));
	const bool bRecomputeNormals = OptionalBool(Params, TEXT("recomputeNormals"), false);
	const bool bRecomputeTangents = OptionalBool(Params, TEXT("recomputeTangents"), false);
	const bool bRemoveDegenerates = OptionalBool(Params, TEXT("removeDegenerates"), false);
	const bool bCpu = OptionalBool(Params, TEXT("allowCPUAccess"), false);
	const bool bSave = OptionalBool(Params, TEXT("save"), true);

	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
	TArray<TSharedPtr<FJsonValue>> Rows;
	TArray<TSharedPtr<FJsonValue>> Created;
	int32 Failed = 0;
	for (int32 i = 0; i < Items->Num(); ++i)
	{
		const TSharedPtr<FJsonObject>* Item = nullptr;
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		auto Fail = [&](const FString& Why) { Row->SetStringField(TEXT("error"), Why); ++Failed; Rows.Add(MakeShared<FJsonValueObject>(Row)); };
		if (!(*Items)[i]->TryGetObject(Item) || !Item) { Fail(TEXT("not an object")); continue; }
		FString Source, Dest;
		(*Item)->TryGetStringField(TEXT("sourcePath"), Source);
		(*Item)->TryGetStringField(TEXT("destinationPath"), Dest);
		Row->SetStringField(TEXT("sourcePath"), Source);
		Row->SetStringField(TEXT("destinationPath"), Dest);
		UStaticMesh* Src = LoadAssetByPath<UStaticMesh>(Source);
		if (!Src) { Fail(TEXT("source is not a StaticMesh")); continue; }
		if (Dest.IsEmpty() || !FPackageName::IsValidLongPackageName(Dest)) { Fail(TEXT("destinationPath must be a /Game long package name")); continue; }
		if (LoadAssetByPath<UObject>(Dest)) { Fail(TEXT("destinationPath already holds an asset")); continue; }
		UStaticMesh* Out = Cast<UStaticMesh>(AssetTools.DuplicateAsset(FPackageName::GetShortName(Dest), FPackageName::GetLongPackagePath(Dest), Src));
		if (!Out) { Fail(TEXT("duplication failed")); continue; }

		int32 Removed = 0;
		if (Keep.Num() > 0)
		{
			FMeshDescription* Description = Out->GetMeshDescription(0);
			if (!Description) { Fail(TEXT("LOD 0 has no source mesh")); continue; }
			TArray<FPolygonID> Drop;
			for (const FPolygonID P : Description->Polygons().GetElementIDs())
			{
				if (!Keep.Contains(Description->GetPolygonPolygonGroup(P).GetValue())) Drop.Add(P);
			}
			for (const FPolygonID P : Drop) Removed += Description->GetPolygonTriangles(P).Num();
			Description->DeletePolygons(Drop);
			FElementIDRemappings Remap;
			Description->Compact(Remap);
			Out->CommitMeshDescription(0);
		}
		FMeshBuildSettings& Build = Out->GetSourceModel(0).BuildSettings;
		if (bHasNormals) Build.bRecomputeNormals = bRecomputeNormals;
		if (bHasTangents) Build.bRecomputeTangents = bRecomputeTangents;
		if (bHasDegenerates) Build.bRemoveDegenerates = bRemoveDegenerates;
		if (bHasCpu) Out->bAllowCPUAccess = bCpu;
		Out->Build(/*bSilent=*/true);
		Out->PostEditChange();
		Out->MarkPackageDirty();
		if (bSave) SaveAssetPackage(Out);

		TSharedPtr<FJsonObject> TopoParams = MakeShared<FJsonObject>();
		TopoParams->SetStringField(TEXT("assetPath"), Out->GetPathName());
		const TSharedPtr<FJsonValue> Topo = AnalyzeMeshTopology(TopoParams);
		const TSharedPtr<FJsonObject>* TopoObj = nullptr;
		if (Topo.IsValid() && Topo->TryGetObject(TopoObj) && TopoObj)
		{
			for (const TCHAR* Field : { TEXT("triangles"), TEXT("boundaryEdges"), TEXT("holes"), TEXT("closed"), TEXT("volume") })
			{
				if ((*TopoObj)->HasField(Field)) Row->SetField(Field, (*TopoObj)->TryGetField(Field));
			}
		}
		Row->SetNumberField(TEXT("trianglesRemoved"), Removed);
		Row->SetBoolField(TEXT("allowCPUAccess"), Out->bAllowCPUAccess);
		Row->SetBoolField(TEXT("recomputeNormals"), Build.bRecomputeNormals);
		Row->SetBoolField(TEXT("recomputeTangents"), Build.bRecomputeTangents);
		Row->SetBoolField(TEXT("removeDegenerates"), Build.bRemoveDegenerates);
		Row->SetBoolField(TEXT("renderDataBuilt"), Out->GetRenderData() && Out->GetRenderData()->LODResources.Num() > 0);
		Rows.Add(MakeShared<FJsonValueObject>(Row));
		Created.Add(MakeShared<FJsonValueString>(Out->GetPathName()));
	}

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	Result->SetNumberField(TEXT("created"), Created.Num());
	Result->SetNumberField(TEXT("failed"), Failed);
	Result->SetArrayField(TEXT("results"), Rows);
	// created is the count of new meshes, so the change marker is unchanged rather than MCPSetCreated's boolean.
	Result->SetBoolField(TEXT("unchanged"), Created.Num() == 0);
	if (Created.Num() > 0)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetArrayField(TEXT("assetPaths"), Created);
		Payload->SetBoolField(TEXT("force"), true);
		MCPSetRollback(Result, TEXT("delete_asset_batch"), Payload);
	}
	return MCPResult(Result);
}
