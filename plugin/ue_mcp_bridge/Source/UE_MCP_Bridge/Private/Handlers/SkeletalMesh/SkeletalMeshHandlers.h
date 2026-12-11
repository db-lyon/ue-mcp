#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonValue.h"

/** Small, editor-only skeletal mesh build-settings handlers. */
class FSkeletalMeshHandlers
{
public:
	static void RegisterHandlers(class FMCPHandlerRegistry& Registry);

private:
	static TSharedPtr<FJsonValue> SetOptimizeForInstancing(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ReadBuildSettings(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetBuildSettings(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ReadSkinWeights(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ReadBoneVertexBounds(const TSharedPtr<FJsonObject>& Params);
	// Bulk source-vertex read with positions, weights and triangles (#1567).
	static TSharedPtr<FJsonValue> ReadSkeletalMeshVertices(const TSharedPtr<FJsonObject>& Params);
	// A placed component's vertices as posed, followers included, in SkeletalMeshHandlers_Posed.cpp (#1452).
	static TSharedPtr<FJsonValue> GetSkinnedVertices(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetSkinWeights(const TSharedPtr<FJsonObject>& Params);
	// Auto-reduced LODs through RegenerateLOD, in SkeletalMeshHandlers_Lods.cpp (#1372).
	static TSharedPtr<FJsonValue> GenerateSkeletalMeshLods(const TSharedPtr<FJsonObject>& Params);
	// Imported LODs past 0 rebuilt from LOD 0 through Geometry Script, in the same file (#1816).
	static TSharedPtr<FJsonValue> RegenerateSkeletalLods(const TSharedPtr<FJsonObject>& Params);
	// A bone and its skinned vertices moved together in every LOD, in SkeletalMeshHandlers_TransformPart.cpp (#1614).
	static TSharedPtr<FJsonValue> TransformSkinnedPart(const TSharedPtr<FJsonObject>& Params);
	// Per-bone weight share and influence restriction over whole sections (#2175).
	static TSharedPtr<FJsonValue> ReadWeightReport(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RestrictInfluences(const TSharedPtr<FJsonObject>& Params);
	// The rollback of a whole-section edit: positions and weights from a snapshot file.
	static TSharedPtr<FJsonValue> RestoreSnapshot(const TSharedPtr<FJsonObject>& Params);
	// Garment-in-body measurement and offset, in SkeletalMeshHandlers_Penetration.cpp (#2176).
	static TSharedPtr<FJsonValue> MeasureSectionPenetration(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> OffsetSectionOutward(const TSharedPtr<FJsonObject>& Params);
	// A project skeleton fitted onto a rigged mesh with matching bone names, in SkeletalMeshHandlers_RigFit.cpp (#2191).
	static TSharedPtr<FJsonValue> FitRiggedMeshToSkeleton(const TSharedPtr<FJsonObject>& Params);
	// Double-walled garment layers and a single-layer proxy section, in SkeletalMeshHandlers_Layers.cpp (#2180).
	static TSharedPtr<FJsonValue> MeasureSectionLayers(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> BuildGarmentProxySection(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RemoveSkeletalMeshSection(const TSharedPtr<FJsonObject>& Params);
	// New meshes from parts of others, in SkeletalMeshHandlers_Parts.cpp (#2098, #2209, #2207).
	static TSharedPtr<FJsonValue> CreateSkeletalMeshFromParts(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> BakeStaticMeshToBone(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SplitSkeletalMesh(const TSharedPtr<FJsonObject>& Params);
	// Fit finishing, in SkeletalMeshHandlers_Parts.cpp (#2206).
	static TSharedPtr<FJsonValue> CopySkinWeightsFromReference(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> WeldSkeletalMeshSeams(const TSharedPtr<FJsonObject>& Params);
};
