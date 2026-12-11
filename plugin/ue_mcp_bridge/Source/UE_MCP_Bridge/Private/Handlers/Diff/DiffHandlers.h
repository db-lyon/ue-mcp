#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonValue.h"
#include "Dom/JsonObject.h"

/**
 * Semantic revision diffing for graph-based binary assets. Blueprint and
 * StateTree assets are opaque to git, so an agent's edits are unreviewable:
 * there is no way to answer "what did this change between two versions".
 *
 * Blueprint structural diff between two loadable asset paths, or between a
 * source control revision of one Blueprint and the Blueprint as it is now (#1487).
 * Covers parent class, variables, functions/macros, components, and per-graph node and
 * connection deltas, keyed on the stable node GUID so a moved or edited node is
 * matched rather than reported as remove+add. Output is a structured JSON delta
 * plus a human-readable summary.
 */
class FDiffHandlers
{
public:
	static void RegisterHandlers(class FMCPHandlerRegistry& Registry);

private:
	// Diff two Blueprints loaded from asset paths. Params: assetPath (base/A),
	// otherPath (compare/B) or against (a revision of assetPath). Reports changes as A -> B.
	static TSharedPtr<FJsonValue> DiffBlueprint(const TSharedPtr<FJsonObject>& Params);

	// A source control revision of AssetPath, loaded as a diff package, -> AssetPath as loaded now.
	static TSharedPtr<FJsonValue> DiffBlueprintAgainstRevision(const FString& AssetPath, const FString& Against);

	// The structural diff of two loaded Blueprints, A -> B, labelled with the two paths.
	static TSharedPtr<FJsonValue> DiffBlueprintObjects(class UBlueprint* A, class UBlueprint* B, const FString& PathA, const FString& PathB);

	// editor(list_changes) for a Blueprint package (#1482): a checkpoint's copy
	// (fromFile) against another (toFile) or the asset as loaded now. Params:
	// originalFile (the package's file in the project), fromFile, toFile?.
	// Answers isBlueprint=false for any other package.
	static TSharedPtr<FJsonValue> DiffCheckpointBlueprint(const TSharedPtr<FJsonObject>& Params);

	// blueprint(export_nodes_t3d, against=checkpoint): the T3D of a graph of the
	// Blueprint in a checkpoint's copy (fromFile), loaded as checkpoint_diff_blueprint
	// loads it and unloaded on return. Params: originalFile, fromFile, graphName?,
	// nodeIds?, label? (what an error calls the checkpoint). Answers isBlueprint=false
	// for any other package.
	static TSharedPtr<FJsonValue> ExportCheckpointNodesT3D(const TSharedPtr<FJsonObject>& Params);

	// editor(diff_checkpoint_asset): any package's versions (fromFile, toFile; a missing
	// one did not exist) loaded with DiffUtils::LoadPackageForDiff, with the engine's diff
	// records for the class serialized, facts about each version, and a thumbnail of each
	// written to fromThumbnail and toThumbnail. A Blueprint changed only in its graphs also
	// gets the changed graph drawn per version, written to fromGraphPicture and toGraphPicture.
	// Params: originalFile, fromFile?, toFile?, fromThumbnail?, toThumbnail?,
	// fromGraphPicture?, toGraphPicture?, maxRecords?. In DiffHandlers_Checkpoint.cpp.
	// items: [{ those params }] diffs several packages and answers results, one per item,
	// unloading the versions once at the end: each unload is a full garbage collection.
	static TSharedPtr<FJsonValue> DiffCheckpointAsset(const TSharedPtr<FJsonObject>& Params);

	// One package of DiffCheckpointAsset; the versions it loads are added to Loaded.
	static TSharedPtr<FJsonValue> DiffCheckpointAssetOne(const TSharedPtr<FJsonObject>& Params, TArray<class UPackage*>& Loaded);

	// editor(open_checkpoint_diff): Unreal's own diff window for two versions, or the
	// asset editor on the one version of an added or deleted asset. Params: originalFile,
	// fromFile?, toFile?, current? (the loaded asset as the after side), fromLabel?, toLabel?.
	static TSharedPtr<FJsonValue> OpenCheckpointNativeDiff(const TSharedPtr<FJsonObject>& Params);

	// Diff two exact USkeleton or USkeletalMesh assets without emitting full
	// bone dumps. Compares raw bone names, parent names, raw indices, and
	// declared virtual-bone records. Reference-pose transforms, export names,
	// sockets, retarget sources, and other metadata are outside this structural
	// diff. Both inputs must have the same exact asset class.
	static TSharedPtr<FJsonValue> DiffSkeleton(const TSharedPtr<FJsonObject>& Params);

	// Type-routing entry point. Blueprints, Skeletons, and SkeletalMeshes
	// delegate to their respective semantic diff handlers; unsupported classes
	// fail clearly.
	static TSharedPtr<FJsonValue> DiffAsset(const TSharedPtr<FJsonObject>& Params);
};
