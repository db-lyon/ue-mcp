#include "AssetHandlers.h"
#include "HandlerCheckpoint.h"
#include "Internationalization/Regex.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "HandlerAssetDelete.h"
#include "HandlerMapExternalPackages.h"
#include "EdGraph/EdGraphNode.h"
#include "HandlerPagination.h"
#include "HandlerJsonProperty.h"
#include "HandlerPropertyText.h"
#include "HandlerAssetCreate.h"
#include "HandlerTextureSamplers.h"
#include "Handlers/Dialog/DialogHandlers.h"
#include "JsonSerializer.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Engine/AssetManager.h"
#include "Engine/AssetManagerTypes.h"
#include "Engine/Blueprint.h"
#include "Engine/World.h"
#include "Engine/Level.h"
#include "Engine/LevelScriptBlueprint.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "ObjectTools.h"
#include "PackageTools.h"
#include "Exporters/Exporter.h"
#include "AssetExportTask.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"
#include "EditorScriptingUtilities/Public/EditorAssetLibrary.h"
#include "EditorFramework/AssetImportData.h"
#include "UObject/Package.h"
#include "Misc/PackageName.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UObject/TopLevelAssetPath.h"
#include "ScopedTransaction.h"

// DataTable
#include "Engine/DataTable.h"
#include "Factories/DataTableFactory.h"
#include "Kismet/DataTableFunctionLibrary.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/FileHelper.h"

// Mesh sockets
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"

// Import tasks
#include "AssetImportTask.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"

// FBX
#include "Factories/FbxFactory.h"
#include "Factories/FbxImportUI.h"
#include "Factories/FbxStaticMeshImportData.h"
#include "Factories/FbxSkeletalMeshImportData.h"
#include "Factories/FbxAnimSequenceImportData.h"

// Texture
#include "Engine/Texture2D.h"
#include "Factories/TextureFactory.h"

// Reimport
#include "EditorReimportHandler.h"

// World rename redirector cleanup (UEditorLoadingAndSavingUtils ships in FileHelpers.h, already included)
#include "UObject/ObjectRedirector.h"

// Collision / BodySetup
#include "PhysicsEngine/BodySetup.h"
#include "AI/Navigation/NavCollisionBase.h"
#include "Materials/MaterialParameterCollection.h"

// ─── Protected mount guardrail ──────────────────────────────────────────
// The rule itself is MCPIsProtectedAssetPath in HandlerUtils.h, and the
// refusal it produces is MCPProtectedPathError beside it, shared by every
// asset translation unit so the write paths cannot drift apart.
namespace
{
	// Split "/Game/Foo/Bar.Bar" (or "/Game/Foo/Bar") into mount "/Game/" + rel "Foo/Bar".
	// Returns false if the path is malformed or has no mount segment.
	bool SplitMountAndRel(const FString& AssetOrPackagePath, FString& OutMountRoot, FString& OutRelPath, FString& OutPackageName, FString& OutAssetName)
	{
		FString Pkg = AssetOrPackagePath;
		Pkg.TrimStartAndEndInline();
		if (Pkg.IsEmpty() || !Pkg.StartsWith(TEXT("/"))) return false;
		if (Pkg.Contains(TEXT(".")))
		{
			FString Name;
			FString PkgOnly;
			Pkg.Split(TEXT("."), &PkgOnly, &Name, ESearchCase::CaseSensitive, ESearchDir::FromEnd);
			OutAssetName = Name;
			Pkg = PkgOnly;
		}
		else
		{
			OutAssetName = FPaths::GetBaseFilename(Pkg);
		}
		OutPackageName = Pkg;
		int32 SecondSlash = INDEX_NONE;
		if (!Pkg.RightChop(1).FindChar(TEXT('/'), SecondSlash)) return false;
		OutMountRoot = Pkg.Left(SecondSlash + 2);     // "/Game/"
		OutRelPath = Pkg.RightChop(SecondSlash + 2);  // "Foo/Bar"
		return !OutRelPath.IsEmpty();
	}

	// Look up an asset's class via the AssetRegistry without forcing a load.
	// Returns the short class name (e.g., "World") or NAME_None when not found.
	FName GetAssetClassName(const FString& AssetOrPackagePath)
	{
		FAssetRegistryModule& ARM = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
		IAssetRegistry& Reg = ARM.Get();
		FString Mount, Rel, Pkg, Name;
		if (!SplitMountAndRel(AssetOrPackagePath, Mount, Rel, Pkg, Name)) return NAME_None;
		const FString ObjectPath = FString::Printf(TEXT("%s.%s"), *Pkg, *Name);
		FAssetData Data = Reg.GetAssetByObjectPath(FSoftObjectPath(ObjectPath));
		if (!Data.IsValid())
		{
			TArray<FAssetData> Assets;
			Reg.GetAssetsByPackageName(FName(*Pkg), Assets);
			if (Assets.Num() > 0) Data = Assets[0];
		}
		if (!Data.IsValid()) return NAME_None;
		return Data.AssetClassPath.GetAssetName();
	}

	bool IsWorldAsset(const FString& AssetOrPackagePath)
	{
		return GetAssetClassName(AssetOrPackagePath) == FName(TEXT("World"));
	}
}

void FAssetHandlers::RegisterHandlers(FMCPHandlerRegistry& Registry)
{
	FMCPHandlerRegistry::FCategoryScope CategoryScope(Registry, TEXT("asset"));

	// #1057: a handler registered with a spec declares its parameters here and
	// nowhere else. The TS surface for it is generated from a recording of these
	// (npm run specs:record, then npm run specs:generate), and each alias is
	// resolved to its parameter by the registry before the handler runs.
	using EType = EMCPParamType;
	Registry.RegisterHandler(TEXT("read_mesh_materials"), &ReadMeshMaterials, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh or SkeletalMesh asset path")),
		MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("Only return this LOD mapping; omitted returns every LOD")),
	});
	// Shared by the paged reads.
	const FMCPParamSpec SpecCursor = MCPParam::Optional(TEXT("cursor"), EType::String, TEXT("Resume a paged read: pass back the nextCursor from the previous page, unmodified"));
	Registry.RegisterHandler(TEXT("list_assets"), &ListAssets, {
		MCPParam::Optional(TEXT("directory"), EType::String, TEXT("Content path to list (default /Game)")),
		MCPParam::Optional(TEXT("classFilter"), EType::String, TEXT("Asset class name, exact or substring")).Alias(TEXT("typeFilter")),
		MCPParam::Optional(TEXT("recursive"), EType::Boolean, TEXT("Include subfolders (default true)")),
		SpecCursor,
		MCPParam::Optional(TEXT("limit"), EType::Integer, TEXT("Rows per page, 1 to 5000 (default 500)")).Alias(TEXT("maxResults")),
		MCPParam::Optional(TEXT("offset"), EType::Number, TEXT("Refused: the row offset was replaced by cursor paging, because a row number cannot report that the folder changed. Use cursor and limit")),
		MCPParam::Optional(TEXT("classPaths"), EType::Array, TEXT("Full class paths such as /Script/Engine.AnimSequence and /Script/Engine.AnimMontage (at most 32)")).Items(EType::String),
		MCPParam::Optional(TEXT("recursiveClasses"), EType::Boolean, TEXT("Include subclasses of classPaths (default true)")),
		MCPParam::Optional(TEXT("nameRegex"), EType::String, TEXT("Regular expression matched against the asset name (up to 512 characters)")),
		MCPParam::Optional(TEXT("regexIgnoreCase"), EType::Boolean, TEXT("Case-insensitive nameRegex (default true)")),
		MCPParam::Optional(TEXT("skeletonPath"), EType::String, TEXT("Only assets whose Skeleton registry tag names this skeleton; accepts package or object paths")),
		MCPParam::Optional(TEXT("includeMetadata"), EType::Boolean, TEXT("Include registry metadata: skeletonPath and playLength in seconds; unavailable playLength is null (default false)")),
	});
	Registry.RegisterHandler(TEXT("read_uv_channels"), &ReadUvChannels, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh or SkeletalMesh asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("Source LOD to act on (default 0)")),
		MCPParam::Optional(TEXT("channels"), EType::Array, TEXT("Only these channels (omit for every channel)")).Items(EType::Number),
		MCPParam::Optional(TEXT("includeIslands"), EType::Boolean, TEXT("Include the per-island breakdown (default true)")),
		MCPParam::Optional(TEXT("includeOverlap"), EType::Boolean, TEXT("Compute the overlapping-area fraction (default true)")),
		MCPParam::Optional(TEXT("rasterSize"), EType::Number, TEXT("Raster resolution for the coverage and overlap estimate (default 512)")),
	});
	Registry.RegisterHandler(TEXT("set_uv_channel_count"), &SetUvChannelCount, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh or SkeletalMesh asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("Source LOD to act on (default 0)")),
		MCPParam::Optional(TEXT("op"), EType::String, TEXT("set (default) | add | remove | copy")),
		MCPParam::Optional(TEXT("channelCount"), EType::Number, TEXT("Target channel count (op=set)")),
		MCPParam::Optional(TEXT("count"), EType::Number, TEXT("Channels to add (op=add, default 1)")),
		MCPParam::Optional(TEXT("channel"), EType::Number, TEXT("Channel to remove (op=remove)")),
		MCPParam::Optional(TEXT("fromChannel"), EType::Number, TEXT("Source channel (op=copy)")),
		MCPParam::Optional(TEXT("toChannel"), EType::Number, TEXT("Destination channel (op=copy)")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the mesh (default true)")).Default(true),
		MCPSharedParam::DryRun().Describe(TEXT("Report without writing")),
	});
	Registry.RegisterHandler(TEXT("unwrap_uvs"), &UnwrapUvs, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh or SkeletalMesh asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("Source LOD to act on (default 0)")),
		MCPParam::Optional(TEXT("channel"), EType::Number, TEXT("Channel to write (default 0)")),
		MCPParam::Optional(TEXT("method"), EType::String, TEXT("xatlas (default) | patchBuilder | expMap | conformal | spectralConformal | planar | box | cylinder")),
		MCPParam::Optional(TEXT("pack"), EType::Boolean, TEXT("Repack the islands after unwrapping (default true)")),
		MCPParam::Optional(TEXT("textureResolution"), EType::Number, TEXT("Resolution the packer targets (default 1024)")),
		MCPParam::Optional(TEXT("maxIterations"), EType::Number, TEXT("Solver iteration cap")),
		MCPParam::Optional(TEXT("initialPatchCount"), EType::Number, TEXT("Starting patch count for patchBuilder")),
		MCPParam::Optional(TEXT("islandSource"), EType::String, TEXT("UVIslands (default) | PolyGroups")),
		MCPParam::Optional(TEXT("projectionTransform"), EType::Object, TEXT("Transform for the planar, box and cylinder projections")),
		MCPParam::Optional(TEXT("preserveVertexOrder"), EType::Boolean, TEXT("Keep the existing vertex order (default true)")),
		MCPParam::Optional(TEXT("backupToChannel"), EType::Number, TEXT("Copy the existing UVs here first")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the mesh (default true)")).Default(true),
		MCPSharedParam::DryRun().Describe(TEXT("Report without writing")),
		MCPParam::Optional(TEXT("rasterSize"), EType::Number, TEXT("Raster resolution for the result's overlap estimate (default 512)")),
	});
	Registry.RegisterHandler(TEXT("transform_uvs"), &TransformUvs, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh or SkeletalMesh asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("Source LOD to act on (default 0)")),
		MCPParam::Optional(TEXT("channel"), EType::Number, TEXT("Channel to transform (default 0)")),
		MCPParam::Optional(TEXT("translate"), EType::Object, TEXT("UV-space offset {u, v}")),
		MCPParam::Optional(TEXT("scale"), EType::Object, TEXT("UV-space scale {u, v}; a zero component is refused")),
		MCPParam::Optional(TEXT("rotate"), EType::Number, TEXT("Rotation in degrees")),
		MCPParam::Optional(TEXT("origin"), EType::Object, TEXT("Pivot for rotate and scale {u, v} (default 0.5, 0.5)")),
		MCPParam::Optional(TEXT("flipU"), EType::Boolean, TEXT("Mirror across U")),
		MCPParam::Optional(TEXT("flipV"), EType::Boolean, TEXT("Mirror across V")),
		MCPParam::Optional(TEXT("order"), EType::String, TEXT("flipScaleRotateTranslate (default) | translateRotateScaleFlip")),
		MCPParam::Optional(TEXT("selection"), EType::Object, TEXT("What to transform: {mode: all|island|normal|polygonGroup, islandIndices?, normalDirection?, normalAngleTolerance?, polygonGroups?, materialSlotNames?}")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the mesh (default true)")).Default(true),
		MCPSharedParam::DryRun().Describe(TEXT("Report without writing")),
	});
	Registry.RegisterHandler(TEXT("generate_lightmap_uvs"), &GenerateLightmapUvs, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("Source LOD to act on (default 0)")),
		MCPParam::Optional(TEXT("enable"), EType::Boolean, TEXT("Turn lightmap UV generation on (default) or off")),
		MCPParam::Optional(TEXT("sourceChannel"), EType::Number, TEXT("Channel the generator reads (default: the current setting)")),
		MCPParam::Optional(TEXT("destinationChannel"), EType::Number, TEXT("Channel it writes (default: the current setting, or the next free channel)")),
		MCPParam::Optional(TEXT("minLightmapResolution"), EType::Number, TEXT("Packing resolution floor (default 64)")),
		MCPParam::Optional(TEXT("lightmapResolution"), EType::Number, TEXT("The mesh's lightmap resolution")),
		MCPParam::Optional(TEXT("setLightmapCoordinateIndex"), EType::Boolean, TEXT("Point LightMapCoordinateIndex at the destination channel (default true)")),
		MCPParam::Optional(TEXT("force"), EType::Boolean, TEXT("Rebuild even when the settings already match")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the mesh (default true)")).Default(true),
		MCPSharedParam::DryRun().Describe(TEXT("Report without writing")),
		MCPParam::Optional(TEXT("rasterSize"), EType::Number, TEXT("Raster resolution for the result's overlap estimate (default 512)")),
	});
	Registry.RegisterHandler(TEXT("export_uv_layout"), &ExportUvLayout, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh or SkeletalMesh asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("Source LOD to act on (default 0)")),
		MCPParam::Optional(TEXT("channel"), EType::Number, TEXT("Channel to draw (default 0)")),
		MCPParam::Optional(TEXT("outputPath"), EType::String, TEXT("PNG to write (default under Saved/UVLayouts)")),
		MCPParam::Optional(TEXT("imageSize"), EType::Number, TEXT("PNG edge length (default 1024, max 4096)")),
		MCPParam::Optional(TEXT("showIslands"), EType::Boolean, TEXT("Colour each island separately (default true)")),
		MCPParam::Optional(TEXT("showOverlaps"), EType::Boolean, TEXT("Highlight overlapping texels (default true)")),
		MCPParam::Optional(TEXT("showGrid"), EType::Boolean, TEXT("Draw the unit-square border (default true)")),
	});
	Registry.RegisterHandler(TEXT("check_uvs"), &CheckUvs, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh or SkeletalMesh asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("Source LOD to act on (default 0)")),
		MCPParam::Optional(TEXT("requireLightmapChannel"), EType::Boolean, TEXT("Treat a missing lightmap channel as a fault (default true for StaticMesh)")),
		MCPParam::Optional(TEXT("maxOverlapFraction"), EType::Number, TEXT("Overlap above this fraction of the lightmap channel is a fault (default 0.001)")),
		MCPParam::Optional(TEXT("rasterSize"), EType::Number, TEXT("Raster resolution for the overlap estimate (default 512)")),
	});

	// Procedural mesh operations (AssetHandlers_GeometryScript.cpp). Each one
	// converts the LOD to a DynamicMesh, runs a solver over it and writes a
	// StaticMesh back, which is minutes rather than milliseconds on a dense
	// mesh. The default handler timeout would report a hang while the editor
	// was still working.
	const FMCPParamSpec SpecGeoAssetPath = MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh to read")).Alias(TEXT("path"));
	const FMCPParamSpec SpecGeoInPlace = MCPParam::Optional(TEXT("inPlace"), EType::Boolean, TEXT("Overwrite assetPath instead of writing a separate asset (default false); not with outputPath, and the one form with no rollback"));
	const FMCPParamSpec SpecGeoBackupPath = MCPParam::Optional(TEXT("backupPath"), EType::String, TEXT("Copy the source here before an inPlace edit, the only way back to the original geometry"));
	const FMCPParamSpec SpecGeoLodType = MCPParam::Optional(TEXT("lodType"), EType::String, TEXT("MaxAvailable (default, ignores lodIndex) | HiResSourceModel | SourceModel | RenderData"));
	const FMCPParamSpec SpecGeoLodIndex = MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("LOD to read when lodType names one (default 0)"));
	const FMCPParamSpec SpecGeoOnConflict = MCPSharedParam::OnConflict().Describe(TEXT("When the output asset exists: error (default) | replace"));
	const FMCPParamSpec SpecGeoCopyMaterials = MCPParam::Optional(TEXT("copyMaterialsFromSource"), EType::Boolean, TEXT("Copy the source's material slots onto the written asset (default true)"));
	const FMCPParamSpec SpecGeoCopyCollision = MCPParam::Optional(TEXT("copyCollisionFromSource"), EType::Boolean, TEXT("Copy the source's simple collision and trace flag onto the written asset (default true)"));
	const FMCPParamSpec SpecGeoNanite = MCPParam::Optional(TEXT("nanite"), EType::String, TEXT("inherit (default, match the source) | enable | disable"));
	const FMCPParamSpec SpecGeoRecomputeNormals = MCPParam::Optional(TEXT("recomputeNormals"), EType::Boolean, TEXT("Recompute normals on the written mesh (default false)"));
	const FMCPParamSpec SpecGeoRecomputeTangents = MCPParam::Optional(TEXT("recomputeTangents"), EType::Boolean, TEXT("Recompute tangents on the written mesh (default false)"));
	const FMCPParamSpec SpecGeoRemoveDegenerates = MCPParam::Optional(TEXT("removeDegenerates"), EType::Boolean, TEXT("Drop degenerate triangles when writing back into an existing mesh (default false)"));
	const FMCPParamSpec SpecGeoSave = MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the written asset (default true)")).Default(true);
	const FMCPParamSpec SpecGeoDryRun = MCPSharedParam::DryRun().Describe(TEXT("Run the operation and report the result without writing (default false)"));
	Registry.RegisterHandlerWithTimeout(TEXT("apply_mesh_simplify"), &SimplifyMesh, 300.0f, {
		SpecGeoAssetPath,
		MCPParam::Optional(TEXT("simplifyMode"), EType::String, TEXT("triangleCount (default) | vertexCount | tolerance | edgeLength | clusterEdgeLength | planar | polygroup | editorTriangleCount | editorVertexCount")),
		MCPParam::Optional(TEXT("triangleCount"), EType::Integer, TEXT("Triangle count to reduce to (simplifyMode triangleCount or editorTriangleCount)")),
		MCPParam::Optional(TEXT("vertexCount"), EType::Integer, TEXT("Vertex count to reduce to, at least 4 (simplifyMode vertexCount or editorVertexCount)")),
		MCPParam::Optional(TEXT("tolerance"), EType::Number, TEXT("Furthest in centimetres the surface may drift (simplifyMode tolerance)")),
		MCPParam::Optional(TEXT("edgeLength"), EType::Number, TEXT("Target edge length in centimetres (simplifyMode edgeLength or clusterEdgeLength)")),
		MCPParam::Optional(TEXT("angleThreshold"), EType::Number, TEXT("How far from coplanar still counts as coplanar (simplifyMode planar or polygroup, default 0.001)")),
		MCPParam::Optional(TEXT("method"), EType::String, TEXT("StandardQEM | VolumePreserving | AttributeAware (default) | AttributeAwareV2")),
		MCPParam::Optional(TEXT("allowSeamCollapse"), EType::Boolean, TEXT("Let the simplifier collapse UV, normal and material seams (default true)")),
		MCPParam::Optional(TEXT("preserveVertexPositions"), EType::Boolean, TEXT("Keep surviving vertices where they are (default false)")),
		MCPParam::Optional(TEXT("autoCompact"), EType::Boolean, TEXT("Close the gaps the collapse leaves in the index space (default true)")),
		MCPParam::Optional(TEXT("outputPath"), EType::String, TEXT("Asset to write (default '<assetPath>_Simplified')")),
		SpecGeoInPlace, SpecGeoBackupPath, SpecGeoLodType, SpecGeoLodIndex, SpecGeoOnConflict,
		SpecGeoCopyMaterials, SpecGeoCopyCollision, SpecGeoNanite,
		SpecGeoRecomputeNormals, SpecGeoRecomputeTangents, SpecGeoRemoveDegenerates, SpecGeoSave, SpecGeoDryRun,
	});
	Registry.RegisterHandlerWithTimeout(TEXT("apply_mesh_remesh"), &RemeshMesh, 300.0f, {
		SpecGeoAssetPath,
		MCPParam::Optional(TEXT("remeshMode"), EType::String, TEXT("uniform (default, even edge lengths) | adaptive (denser where the surface curves)")),
		MCPParam::Optional(TEXT("targetType"), EType::String, TEXT("TriangleCount (default) | TargetEdgeLength")),
		MCPParam::Optional(TEXT("targetTriangleCount"), EType::Integer, TEXT("Approximate triangle count to aim for (targetType TriangleCount, default 1000)")),
		MCPParam::Optional(TEXT("targetEdgeLength"), EType::Number, TEXT("Edge length in centimetres to aim for (targetType TargetEdgeLength, default 1)")),
		MCPParam::Optional(TEXT("smoothingType"), EType::String, TEXT("Uniform | UVPreserving | Mixed (default)")),
		MCPParam::Optional(TEXT("smoothingRate"), EType::Number, TEXT("0 to 1, how far vertices move toward their neighbours each pass (default 0.25)")),
		MCPParam::Optional(TEXT("boundaryConstraint"), EType::String, TEXT("Fixed | Refine | Free (default) | Ignore")),
		MCPParam::Optional(TEXT("iterations"), EType::Integer, TEXT("Remeshing passes (default: the engine's)")),
		MCPParam::Optional(TEXT("discardAttributes"), EType::Boolean, TEXT("Throw away UVs, normals and material IDs so the remesher moves freely (default false)")),
		MCPParam::Optional(TEXT("reprojectToInputMesh"), EType::Boolean, TEXT("Pull new vertices back onto the original surface each pass (default true)")),
		MCPParam::Optional(TEXT("relativeDensity"), EType::Number, TEXT("-2 to 2, bias toward more or fewer triangles in curved regions (remeshMode adaptive, default 0)")),
		MCPParam::Optional(TEXT("outputPath"), EType::String, TEXT("Asset to write (default '<assetPath>_Remeshed')")),
		SpecGeoInPlace, SpecGeoBackupPath, SpecGeoLodType, SpecGeoLodIndex, SpecGeoOnConflict,
		SpecGeoCopyMaterials, SpecGeoCopyCollision, SpecGeoNanite,
		SpecGeoRecomputeNormals, SpecGeoRecomputeTangents, SpecGeoRemoveDegenerates, SpecGeoSave, SpecGeoDryRun,
	});
	Registry.RegisterHandlerWithTimeout(TEXT("apply_mesh_mirror"), &MirrorMesh, 300.0f, {
		SpecGeoAssetPath,
		MCPParam::Optional(TEXT("axis"), EType::String, TEXT("x (default) | y | z | custom: the mirror plane's normal, through planeOrigin")),
		MCPParam::Optional(TEXT("planeOrigin"), EType::Vec3, TEXT("A point on the mirror plane (default the mesh origin)")),
		MCPParam::Optional(TEXT("planeNormal"), EType::Vec3, TEXT("The mirror plane's normal when axis is custom; a zero vector is refused")),
		MCPParam::Optional(TEXT("applyPlaneCut"), EType::Boolean, TEXT("Remove the geometry on the far side of the plane before reflecting (default true)")),
		MCPParam::Optional(TEXT("flipCutSide"), EType::Boolean, TEXT("Keep the other side of the plane instead (default false)")),
		MCPParam::Optional(TEXT("weldAlongPlane"), EType::Boolean, TEXT("Weld the two halves along the plane (default true)")),
		MCPParam::Optional(TEXT("outputPath"), EType::String, TEXT("Asset to write (default '<assetPath>_Mirrored')")),
		SpecGeoInPlace, SpecGeoBackupPath, SpecGeoLodType, SpecGeoLodIndex, SpecGeoOnConflict,
		SpecGeoCopyMaterials, SpecGeoCopyCollision, SpecGeoNanite,
		SpecGeoRecomputeNormals, SpecGeoRecomputeTangents, SpecGeoRemoveDegenerates, SpecGeoSave, SpecGeoDryRun,
	});
	Registry.RegisterHandlerWithTimeout(TEXT("apply_mesh_hole_fill"), &FillMeshHoles, 300.0f, {
		SpecGeoAssetPath,
		MCPParam::Optional(TEXT("fillMethod"), EType::String, TEXT("Automatic (default) | MinimalFill | PolygonTriangulation | TriangleFan | PlanarProjection")),
		MCPParam::Optional(TEXT("weldFirst"), EType::Boolean, TEXT("Weld coincident boundary edges before filling (default true)")),
		MCPParam::Optional(TEXT("weldTolerance"), EType::Number, TEXT("How close two boundary edges must be to weld (default 1e-6)")),
		MCPParam::Optional(TEXT("removeDegenerateFirst"), EType::Boolean, TEXT("Drop zero-area triangles before welding and filling (default false)")),
		MCPParam::Optional(TEXT("deleteIsolatedTriangles"), EType::Boolean, TEXT("Delete floating disconnected triangles, whose holes no fill can close (default true)")),
		MCPParam::Optional(TEXT("outputPath"), EType::String, TEXT("Asset to write (default '<assetPath>_Filled')")),
		SpecGeoInPlace, SpecGeoBackupPath, SpecGeoLodType, SpecGeoLodIndex, SpecGeoOnConflict,
		SpecGeoCopyMaterials, SpecGeoCopyCollision, SpecGeoNanite,
		SpecGeoRecomputeNormals, SpecGeoRecomputeTangents, SpecGeoRemoveDegenerates, SpecGeoSave, SpecGeoDryRun,
	});
	Registry.RegisterHandlerWithTimeout(TEXT("generate_mesh_collision"), &GenerateMeshCollision, 300.0f, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh whose collision to build or clear")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("op"), EType::String, TEXT("generate (default) | clear")),
		MCPParam::Optional(TEXT("method"), EType::String, TEXT("AlignedBoxes | OrientedBoxes | MinimalSpheres | Capsules | ConvexHulls (default) | SweptHulls | MinVolumeShapes | LevelSets | BoundingBox (one box fitted to the whole mesh)")),
		MCPParam::Optional(TEXT("maxConvexHulls"), EType::Integer, TEXT("Convex hulls the decomposition may produce (default 1)")),
		MCPParam::Optional(TEXT("hullTargetFaceCount"), EType::Integer, TEXT("Faces to simplify each hull down to (default 25)")),
		MCPParam::Optional(TEXT("maxShapeCount"), EType::Integer, TEXT("Cap on the shapes produced (default 0, uncapped)")),
		MCPParam::Optional(TEXT("minThickness"), EType::Number, TEXT("Thinnest a shape may be, in centimetres (default 1)")),
		MCPParam::Optional(TEXT("autoDetectSpheres"), EType::Boolean, TEXT("Use a sphere where one fits (default true)")),
		MCPParam::Optional(TEXT("autoDetectBoxes"), EType::Boolean, TEXT("Use a box where one fits (default true)")),
		MCPParam::Optional(TEXT("autoDetectCapsules"), EType::Boolean, TEXT("Use a capsule where one fits (default true)")),
		MCPParam::Optional(TEXT("simplifyHulls"), EType::Boolean, TEXT("Simplify each hull down to hullTargetFaceCount (default true)")),
		MCPParam::Optional(TEXT("removeFullyContainedShapes"), EType::Boolean, TEXT("Drop shapes entirely inside another (default true)")),
		MCPParam::Optional(TEXT("decompositionErrorTolerance"), EType::Number, TEXT("Volume error the decomposition may accept before splitting further (default 0)")),
		MCPParam::Optional(TEXT("decompositionSearchFactor"), EType::Number, TEXT("0 to 1, how hard the decomposition searches for a better split (default 0.5)")),
		MCPParam::Optional(TEXT("sweptHullAxis"), EType::String, TEXT("X | Y | Z (default) | SmallestBoxDimension | SmallestVolume (method SweptHulls)")),
		MCPParam::Optional(TEXT("markAsCustomized"), EType::Boolean, TEXT("Mark the collision customized so a reimport keeps it (default true)")),
		MCPParam::Optional(TEXT("weldFirst"), EType::Boolean, TEXT("Weld coincident edges before fitting, so unwelded faces fit as one island rather than one shape each (default true)")),
		MCPParam::Optional(TEXT("weldTolerance"), EType::Number, TEXT("How close two edges must be to weld (default 1e-6)")),
		SpecGeoLodType, SpecGeoLodIndex, SpecGeoSave, SpecGeoDryRun,
	});
	Registry.RegisterHandlerWithTimeout(TEXT("apply_mesh_fracture"), &FractureMesh, 600.0f, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh to cut; it is never modified")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("pattern"), EType::String, TEXT("slice (default) | grid | random")),
		MCPParam::Optional(TEXT("axis"), EType::String, TEXT("x | y | z (default): the axis slice cuts run across")),
		MCPParam::Optional(TEXT("pieces"), EType::Integer, TEXT("Pieces along axis for slice, at least 2 (default 4)")),
		MCPParam::Optional(TEXT("gridX"), EType::Integer, TEXT("Pieces along X for grid (default 2)")),
		MCPParam::Optional(TEXT("gridY"), EType::Integer, TEXT("Pieces along Y for grid (default 2)")),
		MCPParam::Optional(TEXT("gridZ"), EType::Integer, TEXT("Pieces along Z for grid (default 1)")),
		MCPParam::Optional(TEXT("planeCount"), EType::Integer, TEXT("Random planes to cut with (default 3)")),
		MCPParam::Optional(TEXT("seed"), EType::Integer, TEXT("Seed for plane placement and jitter (default 0); the same seed gives the same pieces")),
		MCPParam::Optional(TEXT("jitter"), EType::Number, TEXT("0 to 0.45, how far a slice or grid cut may wander from even spacing (default 0)")),
		MCPParam::Optional(TEXT("gapWidth"), EType::Number, TEXT("How far apart the halves of each cut are pushed, in centimetres (default 0.01)")),
		MCPParam::Optional(TEXT("fillHoles"), EType::Boolean, TEXT("Cap each piece where the plane cut it (default true)")),
		MCPParam::Optional(TEXT("minPieceTriangles"), EType::Integer, TEXT("Discard pieces with fewer triangles than this (default 4)")),
		MCPParam::Optional(TEXT("outputBasePath"), EType::String, TEXT("Pieces are written as outputBasePath_00, _01 and on (default '<assetPath>_Piece')")),
		MCPSharedParam::OnConflict().Describe(TEXT("When a piece asset exists: error (default) | replace")),
		SpecGeoCopyMaterials, SpecGeoNanite, SpecGeoRecomputeNormals, SpecGeoRecomputeTangents,
		SpecGeoLodType, SpecGeoLodIndex, SpecGeoSave, SpecGeoDryRun,
	});

	// Asset hygiene (AssetHandlers_Hygiene.cpp). Both walk the asset registry
	// across a whole content directory, so both are bounded by their own
	// maxAssets rather than by the default timeout.
	const FMCPParamSpec SpecHygDirectory = MCPParam::Optional(TEXT("directory"), EType::String, TEXT("Content path to sweep, added to directories (default /Game)"));
	const FMCPParamSpec SpecHygDirectories = MCPParam::Optional(TEXT("directories"), EType::Array, TEXT("Content paths to sweep, mount-rooted such as /Game/Characters (default /Game)")).Items(EType::String);
	const FMCPParamSpec SpecHygRecursive = MCPParam::Optional(TEXT("recursive"), EType::Boolean, TEXT("Include subfolders (default true)"));
	const FMCPParamSpec SpecHygMaxAssets = MCPParam::Optional(TEXT("maxAssets"), EType::Integer, TEXT("Assets the sweep walks before it reports scanTruncated (default 20000, max 200000)"));
	const FMCPParamSpec SpecHygClassNames = MCPParam::Optional(TEXT("classNames"), EType::Array, TEXT("Only these asset class names")).Items(EType::String);
	const FMCPParamSpec SpecHygExcludePaths = MCPParam::Optional(TEXT("excludePaths"), EType::Array, TEXT("Skip packages whose name starts with one of these")).Items(EType::String);
	const FMCPParamSpec SpecHygKeepPaths = MCPParam::Optional(TEXT("keepPaths"), EType::Array, TEXT("Never report or touch packages whose name starts with one of these, such as a folder loaded by name from config")).Items(EType::String);
	const FMCPParamSpec SpecHygNamingRules = MCPParam::Optional(TEXT("namingRules"), EType::Array, TEXT("Naming convention entries")).Items(EType::Object).WithFields({
		MCPParam::RequiredField(TEXT("class"), EType::String, TEXT("Asset class name the registry reports, such as StaticMesh or WidgetBlueprint, not a class path")),
		MCPParam::OptionalField(TEXT("prefix"), EType::String, TEXT("Name prefix the class requires")),
		MCPParam::OptionalField(TEXT("suffix"), EType::String, TEXT("Name suffix the class requires")),
	});
	const FMCPParamSpec SpecHygNamingRuleMode = MCPParam::Optional(TEXT("namingRuleMode"), EType::String, TEXT("merge (default, the caller's rules over the built-in table) | replace"));
	const FMCPParamSpec SpecHygIgnoreRedirectorReferencers = MCPParam::Optional(TEXT("ignoreRedirectorReferencers"), EType::Boolean, TEXT("Do not count a redirector stub as a referencer (default true)"));
	Registry.RegisterHandlerWithTimeout(TEXT("audit_asset_hygiene"), &AuditAssetHygiene, 300.0f, {
		SpecHygDirectory, SpecHygDirectories, SpecHygRecursive, SpecHygMaxAssets,
		MCPParam::Optional(TEXT("maxIssues"), EType::Integer, TEXT("Findings of each kind to list (default 200); the counts are always complete")),
		MCPParam::Optional(TEXT("checks"), EType::Array, TEXT("unreferenced | brokenReferences | duplicates | naming | redirectors (default all five)")).Items(EType::String),
		SpecHygClassNames, SpecHygExcludePaths, SpecHygKeepPaths,
		MCPParam::Optional(TEXT("duplicateMethod"), EType::String, TEXT("content (same class, size and saved hash) | name (same name and class in several folders) | both (default)")),
		SpecHygNamingRules, SpecHygNamingRuleMode,
		MCPParam::Optional(TEXT("includeWorlds"), EType::Boolean, TEXT("Report maps as unreferenced too (default false)")),
		SpecHygIgnoreRedirectorReferencers,
	});
	Registry.RegisterHandlerWithTimeout(TEXT("fix_asset_hygiene"), &FixAssetHygiene, 300.0f, {
		MCPParam::Required(TEXT("fix"), EType::String, TEXT("naming (rename to the convention) | unreferenced (quarantine or delete)")),
		MCPParam::Optional(TEXT("assetPaths"), EType::Array, TEXT("The exact assets to act on, the safest way to drive it")).Items(EType::String),
		SpecHygDirectory, SpecHygDirectories, SpecHygRecursive, SpecHygMaxAssets,
		SpecHygClassNames, SpecHygExcludePaths, SpecHygKeepPaths,
		SpecHygNamingRules, SpecHygNamingRuleMode,
		MCPParam::Optional(TEXT("unreferencedAction"), EType::String, TEXT("quarantine (default, undoable) | delete (permanent, no rollback)")),
		MCPParam::Optional(TEXT("quarantineFolder"), EType::String, TEXT("Where quarantined assets move, keeping their folder shape (default /Game/Quarantine)")),
		SpecHygIgnoreRedirectorReferencers,
		MCPParam::Optional(TEXT("maxFixes"), EType::Integer, TEXT("Refuse the call past this many assets (default 100)")),
		MCPParam::Optional(TEXT("continueOnError"), EType::Boolean, TEXT("Apply the candidates that passed preflight instead of aborting (default false)")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save what changed (default true)")).Default(true),
		MCPParam::Optional(TEXT("dryRun"), EType::Boolean, TEXT("Name every asset and destination without changing anything (default TRUE)")),
	});

	Registry.RegisterHandler(TEXT("search_assets"), &SearchAssets);
	Registry.RegisterHandler(TEXT("read_asset"), &ReadAsset, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("Asset path")).Alias(TEXT("path")),
	});
	Registry.RegisterHandler(TEXT("read_asset_properties"), &ReadAssetProperties, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("Asset path; a Blueprint path reads its generated-class CDO")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("propertyName"), EType::String, TEXT("One property to read; dotted and indexed paths walk structs, arrays and instanced subobjects")),
		MCPParam::Optional(TEXT("includeValues"), EType::Boolean, TEXT("Include each property's value (default false)")),
		MCPParam::Optional(TEXT("valueFormat"), EType::String, TEXT("text (default, Unreal export text) | json (structured values)")),
		MCPParam::Optional(TEXT("expandDepth"), EType::Integer, TEXT("Inline the properties of subobjects the asset owns to this depth, 0-5 (default 0)")),
		MCPParam::Optional(TEXT("expandExternal"), EType::Boolean, TEXT("Also follow references to other assets when expanding (default false)")),
		MCPParam::Optional(TEXT("maxExpandedObjects"), EType::Integer, TEXT("Cap on expanded objects (default 64)")),
	});
	// get_properties: the same read with values on by default.
	Registry.RegisterHandler(TEXT("get_asset_properties"), &GetAssetProperties, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("Asset path; a Blueprint path reads its generated-class CDO")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("propertyName"), EType::String, TEXT("One property to read; dotted and indexed paths walk structs, arrays and instanced subobjects")),
		MCPParam::Optional(TEXT("includeValues"), EType::Boolean, TEXT("Include each property's value (default true)")),
		MCPParam::Optional(TEXT("valueFormat"), EType::String, TEXT("text (default, Unreal export text) | json (structured values)")),
		MCPParam::Optional(TEXT("expandDepth"), EType::Integer, TEXT("Inline the properties of subobjects the asset owns to this depth, 0-5 (default 0)")),
		MCPParam::Optional(TEXT("expandExternal"), EType::Boolean, TEXT("Also follow references to other assets when expanding (default false)")),
		MCPParam::Optional(TEXT("maxExpandedObjects"), EType::Integer, TEXT("Cap on expanded objects (default 64)")),
	});
	Registry.RegisterHandler(TEXT("duplicate_asset"), &DuplicateAsset, {
		MCPParam::Required(TEXT("sourcePath"), EType::String, TEXT("Asset to duplicate")),
		MCPParam::Required(TEXT("destinationPath"), EType::String, TEXT("Object path of the copy")),
		MCPSharedParam::OnConflict().Describe(TEXT("skip (default) returns an existing destination; error refuses")),
	});
	Registry.RegisterHandler(TEXT("rename_asset"), &RenameAsset, {
		MCPParam::Optional(TEXT("sourcePath"), EType::String, TEXT("Asset to rename, together with destinationPath")),
		MCPParam::Optional(TEXT("destinationPath"), EType::String, TEXT("New object path, together with sourcePath")),
		MCPParam::Optional(TEXT("assetPath"), EType::String, TEXT("Asset to rename in its own folder, together with newName")),
		MCPParam::Optional(TEXT("newName"), EType::String, TEXT("New asset name, together with assetPath")),
		MCPParam::Optional(TEXT("force"), EType::Boolean, TEXT("World renames only: merge into a destination that already holds external packages (used by rollback)")),
	});
	Registry.RegisterHandler(TEXT("move_asset"), &MoveAsset, {
		MCPParam::Optional(TEXT("sourcePath"), EType::String, TEXT("Asset to rename, together with destinationPath")),
		MCPParam::Optional(TEXT("destinationPath"), EType::String, TEXT("New object path, together with sourcePath")),
		MCPParam::Optional(TEXT("assetPath"), EType::String, TEXT("Asset to rename in its own folder, together with newName")),
		MCPParam::Optional(TEXT("newName"), EType::String, TEXT("New asset name, together with assetPath")),
		MCPParam::Optional(TEXT("force"), EType::Boolean, TEXT("World renames only: merge into a destination that already holds external packages (used by rollback)")),
	});
	Registry.RegisterHandler(TEXT("delete_asset"), &DeleteAsset, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("Asset to delete")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("force"), EType::Boolean, TEXT("Delete even when other packages reference it, closing open editors (default false)")),
	});
	Registry.RegisterHandler(TEXT("delete_asset_batch"), &DeleteAssetBatch, {
		MCPParam::Required(TEXT("assetPaths"), EType::Array, TEXT("Assets to delete")).Alias(TEXT("paths")).Items(EType::String),
		MCPParam::Optional(TEXT("force"), EType::Boolean, TEXT("Delete referenced assets too, closing open editors (default false)")),
	});
	Registry.RegisterHandler(TEXT("bulk_rename_assets"), &BulkRename, {
		MCPParam::Required(TEXT("renames"), EType::Array, TEXT("Rename descriptors, each exactly one of {sourcePath, destinationPath}, {assetPath, newName} or {sourcePath, newPackagePath, newName}; any other key is refused")).Items(EType::Object).WithFields({
			MCPParam::OptionalField(TEXT("sourcePath"), EType::String, TEXT("Asset to move, with destinationPath or with newPackagePath + newName")),
			MCPParam::OptionalField(TEXT("destinationPath"), EType::String, TEXT("Full destination package path including the asset name, e.g. /Game/Props/SM_Rock; a path naming an existing folder is refused")),
			MCPParam::OptionalField(TEXT("assetPath"), EType::String, TEXT("Asset to rename in place, with newName")),
			MCPParam::OptionalField(TEXT("newPackagePath"), EType::String, TEXT("Destination folder, with sourcePath and newName")),
			MCPParam::OptionalField(TEXT("newName"), EType::String, TEXT("New asset name, with assetPath or with sourcePath + newPackagePath")),
		}),
	});
	// #908: bounded redirector clean-up after a move. Timeout raised because a
	// fix-up loads and resaves every referencing package.
	Registry.RegisterHandlerWithTimeout(TEXT("fixup_redirectors"), &FixupRedirectors, 300.0f, {
		MCPParam::Required(TEXT("paths"), EType::Array, TEXT("Redirector packages, or the folders holding them")).Items(EType::String),
		MCPSharedParam::DryRun().Describe(TEXT("Report the redirectors, referencers and packages it would load and save, and stop (default false)")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the repointed referencers (default true); false leaves them dirty in memory and keeps every redirector they reference")).Default(true),
		MCPParam::Optional(TEXT("allowProjectWide"), EType::Boolean, TEXT("Permit a path naming a whole content root (default false)")),
		MCPParam::Optional(TEXT("deleteRedirectors"), EType::Boolean, TEXT("Delete each redirector once nothing references it (default true); false keeps the stubs")),
	});
	Registry.RegisterHandler(TEXT("create_data_asset"), &CreateDataAsset, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("Asset name")),
		MCPParam::Required(TEXT("className"), EType::String, TEXT("UDataAsset subclass: class name with or without the C++ prefix, or a /Script/Module.Class path")).Alias(TEXT("class")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game)")),
		MCPParam::Optional(TEXT("properties"), EType::Object, TEXT("Property values keyed by property name")),
		MCPSharedParam::OnConflict(),
	});
	// Bounded batch upsert plus its rollback inverse. A 500-item batch that
	// preflights every item on a transient copy before touching a package can
	// legitimately outrun the default game-thread budget, so both carry an
	// explicit timeout.
	Registry.RegisterHandlerWithTimeout(TEXT("bulk_upsert_data_assets"), &BulkUpsertDataAssets, 120.0f, {
		MCPParam::Required(TEXT("items"), EType::Array, TEXT("DataAsset descriptors: [{name, packagePath, className, properties?}], max 500")).Items(EType::Object),
		MCPSharedParam::OnConflict().Describe(TEXT("update (default) | skip | error")),
		MCPSharedParam::DryRun().Describe(TEXT("Run the full preflight and report the planned statuses without writing (default false)")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the changed packages (default true)")).Default(true),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("bulk_restore_data_assets"), &BulkRestoreDataAssets, 120.0f);
	// #726: generic create-any-concrete-UObject-class asset (physical materials,
	// curves, settings objects) - not restricted to UDataAsset subclasses.
	Registry.RegisterHandler(TEXT("create_asset_by_class"), &CreateAssetByClass, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("Asset name")),
		MCPParam::Required(TEXT("className"), EType::String, TEXT("Concrete UObject class: class name with or without the C++ prefix, or a /Script/Module.Class path")).Alias(TEXT("class")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game)")),
		MCPParam::Optional(TEXT("properties"), EType::Object, TEXT("Property values keyed by property name")),
		MCPSharedParam::OnConflict(),
	});
	// #975: a named subobject inside an existing asset package, which
	// create_asset_by_class cannot make because it always creates a package.
	Registry.RegisterHandler(TEXT("create_subobject"), &CreateSubobject, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("Asset that owns the new subobject")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("className"), EType::String, TEXT("Class to instantiate, e.g. a /Script/Module.Class path")),
		MCPParam::Required(TEXT("name"), EType::String, TEXT("Subobject name")),
		MCPParam::Optional(TEXT("properties"), EType::Object, TEXT("Property values, validated on a throwaway instance first")),
		MCPParam::Optional(TEXT("outer"), EType::String, TEXT("asset (default) | package")),
		MCPSharedParam::OnConflict().Describe(TEXT("reuse (default) | error")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the owning package (default true)")).Default(true),
	});
	Registry.RegisterHandler(TEXT("read_asset_graph"), &ReadAssetGraph, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("EdGraph-backed asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("graphName"), EType::String, TEXT("Only graphs whose name contains this")),
		MCPParam::Optional(TEXT("includePins"), EType::Boolean, TEXT("Include each node's pins and links (default true)")),
		MCPParam::Optional(TEXT("maxNodes"), EType::Number, TEXT("Nodes reported per graph (default 500, max 5000)")),
	});
	Registry.RegisterHandler(TEXT("connect_graph_pins"), &ConnectGraphPins, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("EdGraph-backed asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("graphName"), EType::String, TEXT("Graph to author in, by name or unique substring (required when the asset has several graphs)")),
		MCPParam::Optional(TEXT("sourceNode"), EType::String, TEXT("Node of the source pin: nodeGuid, node path, name or unique title")),
		MCPParam::Optional(TEXT("sourcePinId"), EType::String, TEXT("pinId of the source pin (preferred)")),
		MCPParam::Optional(TEXT("sourcePin"), EType::String, TEXT("Source pin name, when no pinId is given")),
		MCPParam::Optional(TEXT("sourcePinDirection"), EType::String, TEXT("input | output, to disambiguate sourcePin")),
		MCPParam::Optional(TEXT("targetNode"), EType::String, TEXT("Node of the target pin")),
		MCPParam::Optional(TEXT("targetPinId"), EType::String, TEXT("pinId of the target pin")),
		MCPParam::Optional(TEXT("targetPin"), EType::String, TEXT("Target pin name, when no pinId is given")),
		MCPParam::Optional(TEXT("targetPinDirection"), EType::String, TEXT("input | output, to disambiguate targetPin")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the asset after the edit (default true)")).Default(true),
	});
	Registry.RegisterHandler(TEXT("disconnect_graph_pins"), &DisconnectGraphPins, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("EdGraph-backed asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("graphName"), EType::String, TEXT("Graph to author in, by name or unique substring (required when the asset has several graphs)")),
		MCPParam::Optional(TEXT("sourceNode"), EType::String, TEXT("Node of the source pin: nodeGuid, node path, name or unique title")),
		MCPParam::Optional(TEXT("sourcePinId"), EType::String, TEXT("pinId of the source pin (preferred)")),
		MCPParam::Optional(TEXT("sourcePin"), EType::String, TEXT("Source pin name, when no pinId is given")),
		MCPParam::Optional(TEXT("sourcePinDirection"), EType::String, TEXT("input | output, to disambiguate sourcePin")),
		MCPParam::Optional(TEXT("targetNode"), EType::String, TEXT("Node of the target pin")),
		MCPParam::Optional(TEXT("targetPinId"), EType::String, TEXT("pinId of the target pin")),
		MCPParam::Optional(TEXT("targetPin"), EType::String, TEXT("Target pin name, when no pinId is given")),
		MCPParam::Optional(TEXT("targetPinDirection"), EType::String, TEXT("input | output, to disambiguate targetPin")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the asset after the edit (default true)")).Default(true),
	});
	Registry.RegisterHandler(TEXT("add_graph_node"), &AddGraphNode, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("EdGraph-backed asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("graphName"), EType::String, TEXT("Graph to author in, by name or unique substring (required when the asset has several graphs)")),
		MCPParam::Optional(TEXT("nodeClass"), EType::String, TEXT("Class the node action spawns")),
		MCPParam::Optional(TEXT("actionName"), EType::String, TEXT("Schema menu entry name, or 'category|name'")),
		MCPParam::Optional(TEXT("spawnMode"), EType::String, TEXT("auto (default) | action | direct")),
		MCPParam::Optional(TEXT("posX"), EType::Number, TEXT("Node X position")),
		MCPParam::Optional(TEXT("posY"), EType::Number, TEXT("Node Y position")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the asset after the edit (default true)")).Default(true),
	});
	Registry.RegisterHandler(TEXT("remove_graph_node"), &RemoveGraphNode, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("EdGraph-backed asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("graphName"), EType::String, TEXT("Graph to author in, by name or unique substring (required when the asset has several graphs)")),
		MCPParam::Required(TEXT("node"), EType::String, TEXT("Node to remove: nodeGuid, path, name or unique title")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the asset after the edit (default true)")).Default(true),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("compile_customizable_object"), &CompileCustomizableObject, 600.0f, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("CustomizableObject asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("optimizationLevel"), EType::String, TEXT("Optimization level enum name, e.g. None or Maximum (default: the compile function's own)")),
		MCPParam::Optional(TEXT("textureCompression"), EType::String, TEXT("None | Fast | HighQuality")),
	});
	Registry.RegisterHandler(TEXT("create_customizable_object"), &CreateCustomizableObject, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("Asset name")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game)")),
		MCPSharedParam::OnConflict().Describe(TEXT("skip (default) | error")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the new asset (default true)")).Default(true),
	});
	Registry.RegisterHandler(TEXT("save_asset"), &SaveAsset, {
		MCPParam::Optional(TEXT("assetPath"), EType::String, TEXT("Asset to save; omit it and assetPaths to save every dirty asset under /Game")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("assetPaths"), EType::Array, TEXT("Save exactly these loaded packages (asset, object or package paths) and no others; each is reported saved, notDirty or failed")).Items(EType::String),
		MCPParam::Optional(TEXT("force"), EType::Boolean, TEXT("Write the package even when it is not dirty (needs assetPath or assetPaths)")),
	});
	Registry.RegisterHandler(TEXT("save_all_dirty"), &SaveAllDirty, {
		MCPParam::Optional(TEXT("saveMapPackages"), EType::Boolean, TEXT("Include map packages (default true)")),
		MCPParam::Optional(TEXT("saveContentPackages"), EType::Boolean, TEXT("Include content packages (default true)")),
	});
	Registry.RegisterHandler(TEXT("list_textures"), &ListTextures, {
		MCPParam::Optional(TEXT("directory"), EType::String, TEXT("Only textures whose object path starts with this (default /Game/)")),
		SpecCursor,
		MCPParam::Optional(TEXT("limit"), EType::Integer, TEXT("Rows per page, 1 to 2000 (default 50)")).Alias(TEXT("maxResults")),
	});

	// FBX import handlers
	Registry.RegisterHandler(TEXT("import_static_mesh"), &ImportStaticMesh, {
		MCPParam::Required(TEXT("filePath"), EType::String, TEXT("Source file on disk")).Alias(TEXT("filename")),
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("Asset name (default: the file name)")).Alias(TEXT("assetName")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game/Meshes)")).Alias(TEXT("destinationPath")),
		MCPParam::Optional(TEXT("combineMeshes"), EType::Boolean, TEXT("Combine every mesh in the file into one (default false)")),
		MCPParam::Optional(TEXT("importMaterials"), EType::Boolean, TEXT("Import materials (default true)")),
		MCPParam::Optional(TEXT("importTextures"), EType::Boolean, TEXT("Import textures (default true)")),
		MCPParam::Optional(TEXT("generateLightmapUVs"), EType::Boolean, TEXT("Generate lightmap UVs (default true)")),
		MCPParam::Optional(TEXT("importUniformScale"), EType::Number, TEXT("Uniform import scale; 100 fixes metre-authored FBX")),
		MCPParam::Optional(TEXT("vertexColorImportOption"), EType::String, TEXT("FBX/OBJ vertex colours: replace keeps the file's (default), ignore keeps an existing mesh's or white, override paints vertexOverrideColor")).Enum({ TEXT("replace"), TEXT("ignore"), TEXT("override") }),
		MCPParam::Optional(TEXT("vertexOverrideColor"), EType::Object, TEXT("Colour for vertexColorImportOption=override, as {r,g,b,a} 0-1 (default white)")),
	});
	Registry.RegisterHandler(TEXT("import_skeletal_mesh"), &ImportSkeletalMesh, {
		MCPParam::Required(TEXT("filePath"), EType::String, TEXT("Source file on disk")).Alias(TEXT("filename")),
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("Asset name (default: the file name)")).Alias(TEXT("assetName")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game/Meshes)")).Alias(TEXT("destinationPath")),
		MCPParam::Optional(TEXT("skeletonPath"), EType::String, TEXT("Existing Skeleton to target; omit to create one. An invalid path is refused before import")),
		MCPParam::Optional(TEXT("importMaterials"), EType::Boolean, TEXT("Import materials (default true)")),
		MCPParam::Optional(TEXT("importTextures"), EType::Boolean, TEXT("Import textures (default true)")),
		MCPParam::Optional(TEXT("importUniformScale"), EType::Number, TEXT("Uniform import scale (default 1.0); 100 fixes metre-authored FBX")),
		MCPParam::Optional(TEXT("importMorphTargets"), EType::Boolean, TEXT("Import morph targets (default true)")),
		MCPParam::Optional(TEXT("createPhysicsAsset"), EType::Boolean, TEXT("Create a PhysicsAsset (default false)")),
		MCPParam::Optional(TEXT("importAnimations"), EType::Boolean, TEXT("Also import the animations the file carries, bound to the imported skeleton, and read each back under animations (default false)")),
		MCPParam::Optional(TEXT("replaceExisting"), EType::Boolean, TEXT("Replace an asset already at the destination (default true)")),
		MCPParam::Optional(TEXT("importer"), EType::String, TEXT("auto uses Interchange on 5.8 and later, legacy on older versions; interchange passes an explicit pipeline stack")).Enum({ TEXT("auto"), TEXT("interchange"), TEXT("legacy") }),
		MCPParam::Optional(TEXT("keepLodBuildSettings"), EType::Boolean, TEXT("On a re-import over an existing mesh, put each LOD's build settings (recompute normals, remove degenerates, thresholds) back as they were before (default false)")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save all imported assets (default false)")).Default(false),
		MCPSharedParam::DryRun().Describe(TEXT("Validate and report without importing, writing or saving (default false)")),
	});
	Registry.RegisterHandler(TEXT("import_animation"), &ImportAnimation, {
		MCPParam::Optional(TEXT("filePath"), EType::String, TEXT("Source FBX on disk; exclusive with filePaths")).Alias(TEXT("filename")),
		MCPParam::Optional(TEXT("filePaths"), EType::Array, TEXT("Batch: up to 200 FBX files imported into one folder with the same settings")).Items(EType::String),
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("Asset name for a single filePath (default: the file name)")).Alias(TEXT("assetName")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game/Animations)")).Alias(TEXT("destinationPath")),
		MCPParam::Required(TEXT("skeletonPath"), EType::String, TEXT("Skeleton the animation targets")),
		MCPParam::Optional(TEXT("importCustomAttribute"), EType::Boolean, TEXT("Import FBX custom attributes as curves (default true)")),
		MCPParam::Optional(TEXT("removeRedundantKeys"), EType::Boolean, TEXT("Strip keys that do not change the value (default true)")),
		MCPParam::Optional(TEXT("importSettings"), EType::Object, TEXT("FbxAnimSequenceImportData or FbxImportUI fields by UPROPERTY name or dotted path")),
	}, MCPSpec::ExactlyOne({ { TEXT("filePath") }, { TEXT("filePaths") } }));
	Registry.RegisterHandler(TEXT("import_file"), &ImportFile, {
		MCPParam::Required(TEXT("filePath"), EType::String, TEXT("Source file on disk")).Alias(TEXT("filename")),
		MCPParam::Required(TEXT("packagePath"), EType::String, TEXT("Destination folder")).Alias(TEXT("destinationPath")),
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("Asset name (default: the file name)")).Alias(TEXT("assetName")),
		MCPParam::Optional(TEXT("factoryClass"), EType::String, TEXT("UFactory subclass by name or /Script path (default: picked by extension)")),
		MCPParam::Optional(TEXT("factoryProperties"), EType::Object, TEXT("Factory properties by UPROPERTY name or dotted path, set before the import")),
		MCPParam::Optional(TEXT("replaceExisting"), EType::Boolean, TEXT("Replace an asset already at the destination (default true)")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save each imported asset and report saved per asset (default true; false leaves them dirty)")).Default(true),
		MCPParam::Optional(TEXT("automated"), EType::Boolean, TEXT("Suppress interactive dialogs (default true)")),
		MCPParam::Optional(TEXT("rowStruct"), EType::String, TEXT("For a .csv: the DataTable row struct the DataTable Options dialog would ask for (default: the row struct of a DataTable already at the destination). An unattended .csv import with neither is refused")),
		MCPParam::Optional(TEXT("ignoreExtraFields"), EType::Boolean, TEXT("For a .csv with rowStruct: ignore CSV columns the row struct lacks, as the dialog's Ignore Extra Fields")),
		MCPParam::Optional(TEXT("ignoreMissingFields"), EType::Boolean, TEXT("For a .csv with rowStruct: accept rows missing row-struct fields, as the dialog's Ignore Missing Fields")),
		MCPParam::Optional(TEXT("importKeyField"), EType::String, TEXT("For a .csv with rowStruct: the column whose values name the rows, as the dialog's Import Key Field")),
	});

	// Texture handlers
	Registry.RegisterHandler(TEXT("import_font"), &ImportFont, {
		MCPParam::Required(TEXT("filePath"), EType::String, TEXT("Font file on disk: .ttf, .otf, .ttc or .otc")).Alias(TEXT("filename")),
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("FontFace asset name (default: the file name)")).Alias(TEXT("assetName")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game/Fonts)")).Alias(TEXT("destinationPath")),
		MCPSharedParam::OnConflict().Describe(TEXT("When the face exists: skip (default, report it) | error | replace (reimport its bytes)")),
		MCPParam::Optional(TEXT("hinting"), EType::String, TEXT("Default (default) | Auto | AutoLight | Monochrome | None")),
		MCPParam::Optional(TEXT("loadingPolicy"), EType::String, TEXT("LazyLoad (default) | Stream | Inline")),
		MCPParam::Optional(TEXT("createFont"), EType::Boolean, TEXT("Also create <name>_Font, a runtime Font whose Default typeface is this face (default false)")),
	});
	Registry.RegisterHandler(TEXT("create_font"), &CreateCompositeFont, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("Font asset name")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Folder for the font (default /Game/Fonts)")),
		MCPParam::Required(TEXT("fontFaces"), EType::Array, TEXT("FontFace asset paths, one typeface entry each")).Items(EType::String),
		MCPParam::Optional(TEXT("typefaceNames"), EType::Array, TEXT("Typeface entry names in fontFaces order, e.g. Regular, Bold, Italic (default: Default, then each face's asset name)")).Items(EType::String),
		MCPSharedParam::OnConflict().Describe(TEXT("When the font exists: skip (default, report it) | error | update (rewrite its default typeface)")),
	});
	Registry.RegisterHandler(TEXT("import_texture"), &ImportTexture, {
		MCPParam::Required(TEXT("filePath"), EType::String, TEXT("Source file on disk")).Alias(TEXT("filename")),
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("Asset name (default: the file name)")).Alias(TEXT("assetName")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game/Textures)")).Alias(TEXT("destinationPath")),
		MCPParam::Optional(TEXT("sRGB"), EType::Boolean, TEXT("Applied to the imported texture")),
		MCPParam::Optional(TEXT("compressionSettings"), EType::String, TEXT("Compression setting such as Default, Normalmap, Grayscale, HDR or BC7, applied to the imported texture")),
		MCPParam::Optional(TEXT("lodGroup"), EType::String, TEXT("Texture LOD group, applied to the imported texture")),
		MCPParam::Optional(TEXT("neverStream"), EType::Boolean, TEXT("Applied to the imported texture")),
		MCPParam::Optional(TEXT("noCompression"), EType::Boolean, TEXT("Factory option: import uncompressed")),
		MCPParam::Optional(TEXT("noAlpha"), EType::Boolean, TEXT("Factory option: drop the alpha channel")),
	});
	Registry.RegisterHandler(TEXT("import_texture_batch"), &ImportTextureBatch, {
		MCPParam::Required(TEXT("items"), EType::Array, TEXT("Textures to import, 1-500: {filePath, packagePath?, name?, replaceExisting?, preset?: normal|masks|color, settings?: {compressionSettings?, lodGroup?, sRGB?, neverStream?, flipGreenChannel?, maxTextureSize?}}. Settings may also be given directly on each item; direct fields win. All entries are validated before import")).Items(EType::Object),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Folder for entries that name none (default /Game/Textures)")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save changed assets (default true)")).Default(true),
		MCPParam::Optional(TEXT("automated"), EType::Boolean, TEXT("Suppress interactive dialogs (default true)")),
		MCPSharedParam::DryRun().Describe(TEXT("Validate and report without importing, writing or saving (default false)")),
	});
	// Inverse of import_texture_batch, reached only through the rollback record a replace emits (#1860).
	Registry.RegisterHandlerWithTimeout(TEXT("restore_texture_import"), &RestoreTextureImport, 120.0f);
	Registry.RegisterHandler(TEXT("create_render_target_2d"), &CreateRenderTarget2D, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("Asset name, without '/' or '.'")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game)")),
		MCPParam::Optional(TEXT("width"), EType::Integer, TEXT("Pixel width, 1-8192 (default 512)")),
		MCPParam::Optional(TEXT("height"), EType::Integer, TEXT("Pixel height, 1-8192 (default 512)")),
		MCPParam::Optional(TEXT("format"), EType::String, TEXT("R8 | RG8 | RGBA8 | RGBA8_SRGB | R16F | RG16F | RGBA16F | R32F | RG32F | RGBA32F | RGB10A2 (default RGBA8_SRGB)")),
		MCPParam::Optional(TEXT("clearColor"), EType::Object, TEXT("Linear clear color {r, g, b, a} (default transparent)")),
		MCPParam::Optional(TEXT("generateMips"), EType::Boolean, TEXT("Generate mipmaps automatically (default false)")),
		MCPParam::Optional(TEXT("targetGamma"), EType::Number, TEXT("Target gamma (default 0, the engine behavior)")),
		MCPSharedParam::OnConflict(),
	});
	Registry.RegisterHandler(TEXT("read_render_target"), &ReadRenderTarget, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("TextureRenderTarget2D asset path, or the object path of a transient target")),
		MCPParam::Optional(TEXT("rgbaChannels"), EType::String, TEXT("Channels to report, letters from rgba (default rgba)")),
		MCPParam::Optional(TEXT("region"), EType::Object, TEXT("Pixel rectangle {x, y, width, height} to read (default the whole target)")),
		MCPParam::Optional(TEXT("stride"), EType::Integer, TEXT("Sample every Nth pixel in each axis for the stats, 1-1024 (default 1)")),
		MCPParam::Optional(TEXT("points"), EType::Array, TEXT("Pixels [{x, y}] whose exact values to return")).Items(EType::Object),
	});
	// #697: texture export + compare.
	Registry.RegisterHandler(TEXT("export_texture"), &ExportTexture, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("Texture2D asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("outputPath"), EType::String, TEXT("PNG file to write; a relative path resolves against the project directory")).Alias(TEXT("filePath")),
	});
	Registry.RegisterHandler(TEXT("compare_textures"), &CompareTextures, {
		MCPParam::Required(TEXT("assetPathA"), EType::String, TEXT("First Texture2D")).Alias(TEXT("a")),
		MCPParam::Required(TEXT("assetPathB"), EType::String, TEXT("Second Texture2D")).Alias(TEXT("b")),
	});
	Registry.RegisterHandler(TEXT("get_texture_info"), &ListTextureProperties, {
		MCPParam::Optional(TEXT("assetPath"), EType::String, TEXT("Texture2D asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("assetPaths"), EType::Array, TEXT("Texture2D asset paths, 1-500; use instead of assetPath")).Items(EType::String),
	}, MCPSpec::ExactlyOne({ { TEXT("assetPath") }, { TEXT("assetPaths") } }));
	Registry.RegisterHandler(TEXT("set_texture_settings"), &SetTextureProperties, {
		MCPParam::Optional(TEXT("assetPath"), EType::String, TEXT("Texture2D asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("assetPaths"), EType::Array, TEXT("Texture2D asset paths, 1-500; use instead of assetPath")).Items(EType::String),
		MCPParam::Optional(TEXT("preset"), EType::String, TEXT("normal: Normalmap linear with no green flip; masks: Masks linear; color: Default sRGB. Explicit settings override the preset")).Enum({ TEXT("normal"), TEXT("masks"), TEXT("color") }),
		MCPParam::Optional(TEXT("settings"), EType::Object, TEXT("Texture settings {compressionSettings?, lodGroup?, sRGB?, neverStream?, flipGreenChannel?, maxTextureSize?}; top-level fields override this object")),
		MCPParam::Optional(TEXT("compressionSettings"), EType::String, TEXT("Compression enum name, with or without TC_: Default, Normalmap, Masks, BC7 and the other engine values")),
		MCPParam::Optional(TEXT("lodGroup"), EType::String, TEXT("Texture group, with or without TEXTUREGROUP_: World, Weapon, WeaponNormalMap, WeaponSpecular and the other engine values")),
		MCPParam::Optional(TEXT("sRGB"), EType::Boolean, TEXT("Treat the texture as sRGB")),
		MCPParam::Optional(TEXT("neverStream"), EType::Boolean, TEXT("Keep every mip resident")),
		MCPParam::Optional(TEXT("flipGreenChannel"), EType::Boolean, TEXT("Flip the normal green channel; normal preset defaults to false")),
		MCPParam::Optional(TEXT("maxTextureSize"), EType::Integer, TEXT("Maximum texture size; 0 uses the source size")).Range(0, 32768),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save changed textures, and materials whose sampler type was fixed (default false; otherwise leave the packages dirty)")).Default(false),
		MCPParam::Optional(TEXT("fixSamplers"), EType::Boolean, TEXT("Set each material node sampling a changed texture to the sampler type it now needs (default true); the affected materials recompile once either way")).Default(true),
		MCPSharedParam::DryRun().Describe(TEXT("Validate and report without importing, writing or saving; samplerFixes lists what fixSamplers would change (default false)")),
	}, MCPSpec::ExactlyOne({ { TEXT("assetPath") }, { TEXT("assetPaths") } }));

	// Mesh handlers
	Registry.RegisterHandler(TEXT("set_mesh_material"), &SetMeshMaterial, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("materialPath"), EType::String, TEXT("Material to assign")),
		MCPParam::Optional(TEXT("slotIndex"), EType::Number, TEXT("Material slot index (default 0)")),
	});
	Registry.RegisterHandler(TEXT("set_mesh_materials_batch"), &SetMeshMaterialsBatch, {
		MCPParam::Required(TEXT("assignments"), EType::Array, TEXT("Slot assignments, max 500")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("assetPath"), EType::String, TEXT("StaticMesh or SkeletalMesh asset path")),
			MCPParam::RequiredField(TEXT("materialPath"), EType::String, TEXT("Material to assign")),
			MCPParam::OptionalField(TEXT("slotName"), EType::String, TEXT("Slot by name, which survives a reimport reordering slot indices")),
			MCPParam::OptionalField(TEXT("slotIndex"), EType::Integer, TEXT("Slot by index (default 0); refused when it disagrees with slotName")),
		}),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save each changed mesh (default true)")).Default(true),
		MCPSharedParam::DryRun().Describe(TEXT("Preflight and report without writing (default false)")),
		MCPParam::Optional(TEXT("continueOnError"), EType::Boolean, TEXT("Apply the assignments that passed preflight instead of aborting the batch (default false)")),
	});
	Registry.RegisterHandler(TEXT("recenter_pivot"), &RecenterPivot, {
		MCPParam::Optional(TEXT("assetPath"), EType::String, TEXT("StaticMesh to recenter")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("assetPaths"), EType::Array, TEXT("StaticMeshes to recenter together; the first sets the reference pivot")).Items(EType::String),
	}, MCPSpec::ExactlyOne({ { TEXT("assetPath") }, { TEXT("assetPaths") } }));

	// Socket handlers
	Registry.RegisterHandler(TEXT("add_socket"), &AddSocket, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh, SkeletalMesh or Skeleton asset path")),
		MCPParam::Required(TEXT("socketName"), EType::String, TEXT("Socket name")),
		MCPParam::Optional(TEXT("boneName"), EType::String, TEXT("Bone to attach to (SkeletalMesh and Skeleton, default root)")),
		MCPParam::Optional(TEXT("relativeLocation"), EType::Vec3, TEXT("Socket location relative to its parent")),
		MCPParam::Optional(TEXT("relativeRotation"), EType::Rotator, TEXT("Socket rotation relative to its parent")),
		MCPParam::Optional(TEXT("relativeScale"), EType::Vec3, TEXT("Socket scale")),
		MCPSharedParam::OnConflict().Describe(TEXT("skip (default) | update | error")),
	});
	Registry.RegisterHandler(TEXT("set_socket_transform"), &SetSocketTransform, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh or SkeletalMesh asset path")),
		MCPParam::Required(TEXT("socketName"), EType::String, TEXT("Socket to move")),
		MCPParam::Optional(TEXT("relativeLocation"), EType::Vec3, TEXT("New relative location")),
		MCPParam::Optional(TEXT("relativeRotation"), EType::Rotator, TEXT("New relative rotation")),
		MCPParam::Optional(TEXT("relativeScale"), EType::Vec3, TEXT("New relative scale")),
	});
	Registry.RegisterHandler(TEXT("set_asset_property"), &SetAssetProperty, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("Asset path; a Blueprint path writes its generated-class CDO")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("propertyName"), EType::String, TEXT("Property path; dotted and indexed paths walk structs, arrays and instanced subobjects")),
		MCPParam::Required(TEXT("value"), EType::Any, TEXT("Value to write: scalar, object, array or asset path")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the package after the write (default true)")).Default(true),
	});
	Registry.RegisterHandler(TEXT("edit_collection_entry"), &EditCollectionEntry, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("Data asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("propertyName"), EType::String, TEXT("Path to a TArray of structs or TMap with struct values")),
		MCPParam::Required(TEXT("entryKey"), EType::Any, TEXT("Existing map key or array key-field value; must match exactly one entry")),
		MCPParam::Optional(TEXT("keyField"), EType::String, TEXT("Array element field to match, required for arrays (for example WeaponId)")),
		MCPParam::Optional(TEXT("newKey"), EType::Any, TEXT("Clone the selected entry to this unused key; omit to update in place")),
		MCPParam::Optional(TEXT("overrides"), EType::Object, TEXT("Struct fields to patch; nested objects or dotted struct paths, preserving omitted fields")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the package after editing (default true)")).Default(true),
		MCPSharedParam::DryRun().Describe(TEXT("Validate and return proposedValue without changing the asset (default false)")),
	});
	Registry.RegisterHandler(TEXT("clone_datatable_rows"), &CloneDataTableRows, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("DataTable asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("clones"), EType::Array, TEXT("1-500 row clone requests; destinations must be unused")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("sourceRow"), EType::String, TEXT("Existing row to copy")),
			MCPParam::RequiredField(TEXT("rowName"), EType::String, TEXT("Unused destination row name")),
			MCPParam::OptionalField(TEXT("overrides"), EType::Object, TEXT("Nested or dotted struct field patches; omitted fields are preserved")),
		}),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the table after editing (default true)")).Default(true),
		MCPSharedParam::DryRun().Describe(TEXT("Validate the entire batch and return proposedRows without changes (default false)")),
	});
	Registry.RegisterHandler(TEXT("append_asset_array_elements"), &AppendAssetArrayElements, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("Asset path; a Blueprint path writes its generated-class CDO")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("propertyName"), EType::String, TEXT("Path of the TArray property")),
		MCPParam::Required(TEXT("elements"), EType::Array, TEXT("Values to append, validated before any is written")),
		MCPParam::Optional(TEXT("unique"), EType::Boolean, TEXT("Skip values already in the array or earlier in elements (default false)")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the package after the write (default true)")).Default(true),
	});
	Registry.RegisterHandler(TEXT("remove_asset_array_elements"), &RemoveAssetArrayElements, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("Asset path; a Blueprint path writes its generated-class CDO")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("propertyName"), EType::String, TEXT("Path of the TArray property")),
		MCPParam::Optional(TEXT("indices"), EType::Array, TEXT("Element indices to remove; each must exist")).Items(EType::Integer),
		MCPParam::Optional(TEXT("elements"), EType::Array, TEXT("Values to remove; every element equal to one of them goes")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the package after the write (default true)")).Default(true),
	}, MCPSpec::ExactlyOne({ { TEXT("indices") }, { TEXT("elements") } }));
	Registry.RegisterHandler(TEXT("bulk_set_asset_properties"), &BulkSetAssetProperties, {
		MCPParam::Required(TEXT("items"), EType::Array, TEXT("Asset updates: [{assetPath, properties}], max 500")).Items(EType::Object),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the changed packages (default true)")).Default(true),
		MCPSharedParam::DryRun().Describe(TEXT("Preflight and report without writing (default false)")),
		MCPParam::Optional(TEXT("continueOnError"), EType::Boolean, TEXT("Apply the items that passed preflight instead of aborting the batch (default false)")),
	});
	Registry.RegisterHandler(TEXT("set_texture_settings_by_type"), &SetTextureSettingsByType, {
		MCPParam::Required(TEXT("groups"), EType::Object, TEXT("Texture paths per profile: {normal?, grayscale?, baseColor?, hdr?}")),
		MCPParam::Optional(TEXT("fixSamplers"), EType::Boolean, TEXT("Set each material node sampling a changed texture to the sampler type it now needs (default true); the affected materials recompile once either way")).Default(true),
	});
	Registry.RegisterHandler(TEXT("create_interchange_pipeline"), &CreateInterchangePipeline, {
		MCPParam::Optional(TEXT("assetPath"), EType::String, TEXT("Object path of the new pipeline")),
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("Pipeline asset name, placed in packagePath")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Folder for name (default /Game/Import)")),
		MCPParam::Optional(TEXT("meshType"), EType::String, TEXT("skeletal (default) | static")),
		MCPParam::Optional(TEXT("options"), EType::Object, TEXT("Dotted-path overrides on the new pipeline, e.g. {'MeshPipeline.bBuildNanite': true}")),
		MCPSharedParam::OnConflict().Describe(TEXT("skip (default) returns an existing pipeline; error refuses")),
	}, MCPSpec::ExactlyOne({ { TEXT("assetPath") }, { TEXT("name") } }).ContractExempt(TEXT("Creates and saves a pipeline asset from the contract path before anything fails")));
	Registry.RegisterHandler(TEXT("remove_socket"), &RemoveSocket, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh, SkeletalMesh or Skeleton asset path")),
		MCPParam::Required(TEXT("socketName"), EType::String, TEXT("Socket to remove")),
	});
	Registry.RegisterHandler(TEXT("list_sockets"), &ListSockets, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh, SkeletalMesh or Skeleton asset path")),
	});
	Registry.RegisterHandler(TEXT("list_asset_sockets"), &ListSockets, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh, SkeletalMesh or Skeleton asset path")),
	});
	Registry.RegisterHandler(TEXT("reload_package"), &ReloadPackage, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("Asset whose package to reload")).Alias(TEXT("path")),
	});
	// #279: detect/recover stuck-unloadable assets
	Registry.RegisterHandler(TEXT("asset_health_check"), &HealthCheck, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("Asset to check")).Alias(TEXT("path")),
	});
	Registry.RegisterHandler(TEXT("force_reload_asset"), &ForceReload, {
		MCPParam::Optional(TEXT("assetPath"), EType::String, TEXT("Asset to reload from disk")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("assetPaths"), EType::Array, TEXT("Assets to reload from disk together in one pass, 1-500; use instead of assetPath")).Items(EType::String),
		MCPParam::Optional(TEXT("discardUnsaved"), EType::Boolean, TEXT("Reload even when a package has unsaved changes, discarding them (default false)")),
	}, MCPSpec::ExactlyOne({ { TEXT("assetPath") }, { TEXT("assetPaths") } }));

	// Additional DataTable handlers
	Registry.RegisterHandler(TEXT("create_datatable"), &CreateDataTable, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("Asset name")),
		MCPParam::Required(TEXT("rowStruct"), EType::String, TEXT("Row struct, e.g. /Script/Module.MyRow or a UserDefinedStruct path")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game/DataTables)")),
		MCPSharedParam::OnConflict(),
		MCPParam::Optional(TEXT("csvString"), EType::String, TEXT("CSV text to fill the new table from, read by the engine's CSV importer")),
		MCPParam::Optional(TEXT("filePath"), EType::String, TEXT(".csv file to fill the new table from")).Alias(TEXT("csvPath")),
		MCPParam::Optional(TEXT("ignoreExtraFields"), EType::Boolean, TEXT("With csvString or filePath: ignore CSV columns the row struct lacks, as the DataTable Options dialog's Ignore Extra Fields")),
		MCPParam::Optional(TEXT("ignoreMissingFields"), EType::Boolean, TEXT("With csvString or filePath: accept rows missing row-struct fields, as the dialog's Ignore Missing Fields")),
		MCPParam::Optional(TEXT("importKeyField"), EType::String, TEXT("With csvString or filePath: the column whose values name the rows, as the dialog's Import Key Field")),
	});
	Registry.RegisterHandler(TEXT("read_datatable"), &ReadDataTable, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("DataTable asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("rowFilter"), EType::String, TEXT("Case-insensitive substring filter on row names")),
		MCPParam::Optional(TEXT("rowNames"), EType::Array, TEXT("Exact row names to return, in this order; names the table lacks are listed in missingRowNames")).Items(EType::String),
		MCPParam::Optional(TEXT("columns"), EType::Array, TEXT("Row-struct fields to return; each row keeps Name and these fields, and an unknown name is refused with the valid list")).Items(EType::String),
		MCPParam::Optional(TEXT("outputPath"), EType::String, TEXT("Write the rows to this JSON file instead of returning them; relative paths resolve under Saved/")),
	});
	Registry.RegisterHandler(TEXT("reimport_datatable"), &ReimportDataTable, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("DataTable asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("jsonPath"), EType::String, TEXT("JSON file to replace the table from")),
		MCPParam::Optional(TEXT("jsonString"), EType::String, TEXT("JSON text to replace the table from")),
		MCPParam::Optional(TEXT("csvString"), EType::String, TEXT("CSV text to replace the table from, read by the engine's CSV importer")),
		MCPParam::Optional(TEXT("filePath"), EType::String, TEXT(".csv (or .json) file to replace the table from")).Alias(TEXT("csvPath")),
		MCPParam::Optional(TEXT("ignoreExtraFields"), EType::Boolean, TEXT("CSV only: ignore columns the row struct lacks, as the DataTable Options dialog's Ignore Extra Fields")),
		MCPParam::Optional(TEXT("ignoreMissingFields"), EType::Boolean, TEXT("CSV only: accept rows missing row-struct fields, as the dialog's Ignore Missing Fields")),
		MCPParam::Optional(TEXT("importKeyField"), EType::String, TEXT("CSV only: the column whose values name the rows, as the dialog's Import Key Field")),
	}, MCPSpec::ExactlyOne({ { TEXT("jsonString") }, { TEXT("jsonPath") }, { TEXT("csvString") }, { TEXT("filePath") } }));
	// #437: single-row mutation. Append a new row or overwrite an existing one
	// without exporting and re-importing the whole table.
	Registry.RegisterHandler(TEXT("set_datatable_row"), &SetDataTableRow, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("DataTable asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("rowName"), EType::String, TEXT("Row to append or overwrite")),
		MCPParam::Required(TEXT("row"), EType::Object, TEXT("Row-struct fields to write; fields not named keep their values")).Alias(TEXT("fields")).Alias(TEXT("data")),
	});
	Registry.RegisterHandler(TEXT("add_datatable_row"), &SetDataTableRow, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("DataTable asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("rowName"), EType::String, TEXT("Row to append or overwrite")),
		MCPParam::Required(TEXT("row"), EType::Object, TEXT("Row-struct fields to write; fields not named keep their values")).Alias(TEXT("fields")).Alias(TEXT("data")),
	});
	Registry.RegisterHandler(TEXT("update_datatable_row"), &SetDataTableRow, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("DataTable asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("rowName"), EType::String, TEXT("Row to append or overwrite")),
		MCPParam::Required(TEXT("row"), EType::Object, TEXT("Row-struct fields to write; fields not named keep their values")).Alias(TEXT("fields")).Alias(TEXT("data")),
	});
	Registry.RegisterHandler(TEXT("remove_datatable_row"), &RemoveDataTableRow, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("DataTable asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("rowName"), EType::String, TEXT("Single row to remove")),
		MCPParam::Optional(TEXT("rowNames"), EType::Array, TEXT("Rows to remove in one transaction, including clone rollback")).Items(EType::String),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save after removing rows (default true)")).Default(true),
		MCPSharedParam::DryRun().Describe(TEXT("Return wouldRemove, missingRowNames and rowCountAfter without changing the table (default false)")),
	}, MCPSpec::ExactlyOne({ { TEXT("rowName") }, { TEXT("rowNames") } }));
	// #1999: bulk removal that checks every other row survived unchanged and
	// restores the whole table when one did not.
	Registry.RegisterHandler(TEXT("remove_datatable_rows"), &RemoveDataTableRows, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("DataTable asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("rowNames"), EType::Array, TEXT("1-500 rows to remove; names the table lacks are listed in missingRowNames")).Items(EType::String),
		MCPParam::Optional(TEXT("rowName"), EType::String, TEXT("One row to remove, in place of rowNames")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save after removing rows (default true)")).Default(true),
		MCPSharedParam::DryRun().Describe(TEXT("Return wouldRemove, missingRowNames and rowCountAfter without changing the table (default false)")),
	}, MCPSpec::ExactlyOne({ { TEXT("rowName") }, { TEXT("rowNames") } }));
	// #535: single-row read, single-cell write, row rename, and bulk JSON fill.
	Registry.RegisterHandler(TEXT("get_datatable_row"), &GetDataTableRow, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("DataTable asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("rowName"), EType::String, TEXT("Row to read")),
	});
	Registry.RegisterHandler(TEXT("set_datatable_cell"), &SetDataTableCell, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("DataTable asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("rowName"), EType::String, TEXT("Existing row to edit")),
		MCPParam::Required(TEXT("fieldName"), EType::String, TEXT("Row-struct field to write")),
		MCPParam::Required(TEXT("value"), EType::Any, TEXT("Value to write")),
	});
	// Many cells in one transaction, verified against a whole-table export
	// taken before the write.
	Registry.RegisterHandler(TEXT("set_datatable_cells"), &SetDataTableCells, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("DataTable asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("cells"), EType::Array, TEXT("Cells to write; every row must exist and every column must be a top-level row-struct field")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("row"), EType::String, TEXT("Existing row to edit")),
			MCPParam::RequiredField(TEXT("column"), EType::String, TEXT("Row-struct field to write")),
			MCPParam::RequiredField(TEXT("value"), EType::Any, TEXT("Value to write, parsed as set_datatable_cell parses value")),
		}),
		MCPSharedParam::DryRun().Describe(TEXT("Validate every cell and report what would change without writing (default false)")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the package after the write (default false)")).Default(false),
	});
	Registry.RegisterHandler(TEXT("rename_datatable_row"), &RenameDataTableRow, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("DataTable asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("oldName"), EType::String, TEXT("Row to rename")).Alias(TEXT("rowName")),
		MCPParam::Required(TEXT("newName"), EType::String, TEXT("New row name")),
	});
	Registry.RegisterHandler(TEXT("fill_datatable_from_json"), &FillDataTableFromJson, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("DataTable asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("rows"), EType::Object, TEXT("Rows to upsert: {rowName: {field: value}}")),
		MCPParam::Optional(TEXT("jsonString"), EType::String, TEXT("The same rows object as JSON text, used when rows is omitted")),
	});

	// CurveTable handlers
	Registry.RegisterHandler(TEXT("create_curvetable"), &CreateCurveTable, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("Asset name")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game/CurveTables)")),
		MCPSharedParam::OnConflict().Describe(TEXT("skip (default) returns an existing table; error refuses")),
	}, MCPSpec::ContractExempt(TEXT("Creates and saves a CurveTable from the contract name before anything fails")));
	Registry.RegisterHandler(TEXT("read_curvetable"), &ReadCurveTable, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("CurveTable asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("rowFilter"), EType::String, TEXT("Case-insensitive substring filter on row names")),
	});
	Registry.RegisterHandler(TEXT("list_curvetable_rows"), &ReadCurveTable, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("CurveTable asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("rowFilter"), EType::String, TEXT("Case-insensitive substring filter on row names")),
	});
	Registry.RegisterHandler(TEXT("import_curvetable"), &ImportCurveTable, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("CurveTable asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("jsonString"), EType::String, TEXT("JSON rows to replace the table from")),
		MCPParam::Optional(TEXT("csvString"), EType::String, TEXT("CSV rows to replace the table from")),
		MCPParam::Optional(TEXT("filePath"), EType::String, TEXT("JSON or CSV file to replace the table from")).Alias(TEXT("jsonPath")).Alias(TEXT("csvPath")),
		MCPParam::Optional(TEXT("format"), EType::String, TEXT("json | csv (default: from the file extension)")),
		MCPParam::Optional(TEXT("interpMode"), EType::String, TEXT("linear (default) | constant | cubic | none")),
	});
	Registry.RegisterHandler(TEXT("add_curvetable_row"), &AddCurveTableRow, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("CurveTable asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("rowName"), EType::String, TEXT("Row to add")),
		MCPParam::Optional(TEXT("curveType"), EType::String, TEXT("simple | rich (default: the table's type, or rich for cubic)")).Alias(TEXT("mode")),
		MCPParam::Optional(TEXT("interpMode"), EType::String, TEXT("linear (default) | constant | cubic | none")),
	});
	Registry.RegisterHandler(TEXT("remove_curvetable_row"), &RemoveCurveTableRow, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("CurveTable asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("rowName"), EType::String, TEXT("Row to remove")),
	});
	Registry.RegisterHandler(TEXT("rename_curvetable_row"), &RenameCurveTableRow, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("CurveTable asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("oldName"), EType::String, TEXT("Row to rename")).Alias(TEXT("rowName")),
		MCPParam::Required(TEXT("newName"), EType::String, TEXT("New row name")),
	});
	Registry.RegisterHandler(TEXT("get_curvetable_keys"), &GetCurveTableKeys, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("CurveTable asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("rowName"), EType::String, TEXT("Row to read")),
	});
	Registry.RegisterHandler(TEXT("set_curvetable_keys"), &SetCurveTableKeys, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("CurveTable asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("rowName"), EType::String, TEXT("Row whose keys to replace")),
		MCPParam::Required(TEXT("keys"), EType::Array, TEXT("Replacement keys: [{time, value, interpMode?, arriveTangent?, leaveTangent?}]")).Items(EType::Object),
	});
	Registry.RegisterHandler(TEXT("add_curvetable_key"), &AddCurveTableKey, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("CurveTable asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("rowName"), EType::String, TEXT("Row to key")),
		MCPParam::Required(TEXT("time"), EType::Number, TEXT("Key time")),
		MCPParam::Required(TEXT("value"), EType::Any, TEXT("Key value (a number)")),
		MCPParam::Optional(TEXT("interpMode"), EType::String, TEXT("linear (default) | constant | cubic | none")),
		MCPParam::Optional(TEXT("keyTimeTolerance"), EType::Number, TEXT("How close an existing key must be to be updated rather than added")),
	});
	Registry.RegisterHandler(TEXT("set_curve_keys"), &SetCurveAssetKeys, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("CurveFloat, CurveVector or CurveLinearColor asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("channel"), EType::Number, TEXT("Channel index to replace: 0 on a CurveFloat, 0-2 on a CurveVector, 0-3 on a CurveLinearColor (default 0)")),
		MCPParam::Optional(TEXT("channelName"), EType::String, TEXT("Channel to replace by name, instead of channel: Value, X/Y/Z or R/G/B/A")),
		MCPParam::Required(TEXT("keys"), EType::Array, TEXT("Replacement keys, [] to clear: [{time, value, interpMode? (cubic default, linear, constant, none), tangentMode? (auto|smartAuto|user|break|none), tangentWeightMode? (none|arrive|leave|both), arriveTangent?, leaveTangent?, arriveTangentWeight?, leaveTangentWeight?}]. A tangent given without tangentMode is kept as a user tangent")).Items(EType::Object),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the package (default true); false leaves it dirty")).Default(true),
	});

	// Generic reimport / export
	Registry.RegisterHandler(TEXT("reimport_asset"), &ReimportAsset, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("Imported asset to rebuild from its source file")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("filePath"), EType::String, TEXT("New source file to record and reimport from")).Alias(TEXT("filename")),
		MCPParam::Optional(TEXT("preserveSettings"), EType::Boolean, TEXT("Texture: put back any compression, LOD group, sRGB, streaming, size, mip, filter or address setting the reimport changed (default true)")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the reimported asset's package (default false: it is left dirty)")).Default(false),
	});
	Registry.RegisterHandler(TEXT("export_asset"), &ExportAsset, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("Asset to export")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("outputPath"), EType::String, TEXT("File to write; a relative path resolves against the project directory")),
		MCPParam::Optional(TEXT("format"), EType::String, TEXT("DataTable: json | csv; MaterialInstance: json (resolved parameters and overrides). Meshes pick the exporter from the outputPath extension (.fbx, or .glb/.gltf through the glTF Exporter plugin); a format given for a mesh must match it. Textures use PNG")),
		MCPParam::Optional(TEXT("lod"), EType::Integer, TEXT("Mesh: the LOD to export (default 0). glTF writes that LOD alone; FBX accepts only 0")),
		MCPParam::Optional(TEXT("levelOfDetail"), EType::Boolean, TEXT("FBX mesh: write every LOD as an LOD group (default: the editor's saved FBX export setting)")),
		MCPParam::Optional(TEXT("includeMorphTargets"), EType::Boolean, TEXT("Skeletal mesh, FBX or glTF: include morph targets (default: the exporter's setting)")),
		MCPParam::Optional(TEXT("collision"), EType::Boolean, TEXT("FBX static mesh: write simple collision as UCX meshes (default: the editor's saved FBX export setting)")),
		MCPSharedParam::DryRun().Describe(TEXT("Validate and report without importing, writing or saving (default false)")),
		MCPParam::Optional(TEXT("replaceExisting"), EType::Boolean, TEXT("Overwrite the output file (default true)")),
	});

	// StringTable handlers
	Registry.RegisterHandler(TEXT("create_stringtable"), &CreateStringTable, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("Asset name")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game/StringTables)")),
		MCPParam::Optional(TEXT("namespace"), EType::String, TEXT("StringTable namespace")),
		MCPSharedParam::OnConflict().Describe(TEXT("skip (default) returns an existing table; error refuses")),
	}, MCPSpec::ContractExempt(TEXT("Creates and saves a StringTable from the contract name before anything fails")));
	Registry.RegisterHandler(TEXT("read_stringtable"), &ReadStringTable, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StringTable asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("keyFilter"), EType::String, TEXT("Case-insensitive substring filter on keys")),
	});
	Registry.RegisterHandler(TEXT("list_stringtable_keys"), &ListStringTableKeys, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StringTable asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("keyFilter"), EType::String, TEXT("Case-insensitive substring filter on keys")),
	});
	Registry.RegisterHandler(TEXT("get_stringtable_entry"), &GetStringTableEntry, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StringTable asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("key"), EType::String, TEXT("Entry key")),
	});
	Registry.RegisterHandler(TEXT("set_stringtable_entry"), &SetStringTableEntry, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StringTable asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("key"), EType::String, TEXT("Entry key")),
		MCPParam::Optional(TEXT("sourceString"), EType::String, TEXT("Source string to write")),
		MCPParam::Optional(TEXT("value"), EType::Any, TEXT("Source string to write, when sourceString is omitted")),
	});
	Registry.RegisterHandler(TEXT("remove_stringtable_entry"), &RemoveStringTableEntry, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StringTable asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("key"), EType::String, TEXT("Entry key")),
	});
	Registry.RegisterHandler(TEXT("set_stringtable_entry_metadata"), &SetStringTableEntryMetaData, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StringTable asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("key"), EType::String, TEXT("Entry key")),
		MCPParam::Required(TEXT("metaDataId"), EType::String, TEXT("Metadata id, e.g. Comment")),
		MCPParam::Required(TEXT("metaDataValue"), EType::String, TEXT("Metadata value to store")),
	});
	Registry.RegisterHandler(TEXT("remove_stringtable_entry_metadata"), &RemoveStringTableEntryMetaData, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StringTable asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("key"), EType::String, TEXT("Entry key")),
		MCPParam::Required(TEXT("metaDataId"), EType::String, TEXT("Metadata id to remove")),
	});
	Registry.RegisterHandler(TEXT("import_stringtable"), &ImportStringTable, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StringTable asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("filePath"), EType::String, TEXT("CSV file to merge into the table")).Alias(TEXT("filename")).Alias(TEXT("csvPath")),
	});
	Registry.RegisterHandler(TEXT("import_stringtable_csv"), &ImportStringTableCsv, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StringTable asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("csvPath"), EType::String, TEXT("CSV file; a relative path resolves against the project directory")).Alias(TEXT("filePath")),
		MCPParam::Optional(TEXT("expectedKeys"), EType::Array, TEXT("Keys the CSV must carry, checked before the asset is touched")).Items(EType::String),
		MCPParam::Optional(TEXT("requireExactKeys"), EType::Boolean, TEXT("Also fail when the CSV carries keys expectedKeys does not list (default false)")),
		MCPParam::Optional(TEXT("replaceExisting"), EType::Boolean, TEXT("Remove entries the CSV does not carry (default false)")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the table (default true)")).Default(true),
	});

	// Ranked asset search over the Asset Registry.
	Registry.RegisterHandler(TEXT("search_assets_fts"), &SearchAssetsFTS, {
		MCPParam::Required(TEXT("query"), EType::String, TEXT("Words scored against each asset's name, class and path")),
		MCPParam::Optional(TEXT("classFilter"), EType::String, TEXT("Only assets whose class name contains this")),
		SpecCursor,
		MCPParam::Optional(TEXT("limit"), EType::Integer, TEXT("Rows per page, 1 to 2000 (default 50)")).Alias(TEXT("maxResults")),
	});
	Registry.RegisterHandler(TEXT("reindex_assets_fts"), &ReindexAssetsFTS, {
		MCPParam::Optional(TEXT("directory"), EType::String, TEXT("Content path to rescan (default /Game)")),
	});
	// #1486: keystroke-speed search over assets, open-level actors and project files.
	Registry.RegisterHandler(TEXT("quick_search"), &QuickSearch, {
		MCPParam::Required(TEXT("query"), EType::String, TEXT("Words matched against names, classes and paths; every word must match. A leading BP_, M_ or DT_ keeps names with that prefix, and actor:, asset: or file: keeps one kind")),
		MCPParam::Optional(TEXT("refreshFiles"), EType::Boolean, TEXT("Re-walk Source/ and Config/ now instead of using the listing cached for 2 seconds (default false)")),
		SpecCursor,
		MCPParam::Optional(TEXT("limit"), EType::Integer, TEXT("Rows per page, 1 to 200 (default 20)")),
	});

	// #1829: Epic's Semantic Search, through its module interface.
	RegisterSemanticSearchHandlers(Registry);

	// v0.7.19 #150 - AssetRegistry referencers
	Registry.RegisterHandler(TEXT("get_asset_referencers"), &GetReferencers, {
		MCPParam::Optional(TEXT("packages"), EType::Array, TEXT("Package or object paths to look up")).Items(EType::String).Alias(TEXT("assetPaths")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("One package or object path, used when packages is omitted")).Alias(TEXT("assetPath")),
		MCPParam::Optional(TEXT("includeDetails"), EType::Boolean, TEXT("Classify Blueprint and map/external-actor references, following Blueprint referencers (default false)")),
		MCPParam::Optional(TEXT("maxDepth"), EType::Integer, TEXT("Maximum reference depth for includeDetails (default 2)")).Range(1, 8),
		MCPParam::Optional(TEXT("includeMeshInfo"), EType::Boolean, TEXT("Include mesh summary and static mesh collision for each queried asset (default false)")),
	});
	Registry.RegisterHandler(TEXT("get_asset_dependencies"), &GetDependencies, {
		MCPParam::Optional(TEXT("packages"), EType::Array, TEXT("Package or object paths to look up")).Items(EType::String).Alias(TEXT("assetPaths")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("One package or object path, used when packages is omitted")).Alias(TEXT("assetPath")),
		MCPParam::Optional(TEXT("hard"), EType::Boolean, TEXT("Include hard dependencies (default true)")),
		MCPParam::Optional(TEXT("soft"), EType::Boolean, TEXT("Include soft dependencies (default true)")),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("asset_size_map"), &SizeMap, 600.0f, {
		MCPParam::Optional(TEXT("assetPaths"), EType::Array, TEXT("Root packages or object paths to measure")).Items(EType::String),
		MCPParam::Optional(TEXT("directory"), EType::String, TEXT("Measure every asset in this folder as its own root instead")),
		MCPParam::Optional(TEXT("recursive"), EType::Boolean, TEXT("With directory, include subfolders (default true)")),
		MCPParam::Optional(TEXT("includeSoft"), EType::Boolean, TEXT("Follow soft references too (default false, as the Size Map does)")),
		MCPParam::Optional(TEXT("topN"), EType::Integer, TEXT("Heaviest packages and direct dependencies listed per root (default 20, at most 500)")),
		MCPParam::Optional(TEXT("pathsTo"), EType::Array, TEXT("Packages to explain: the shortest dependency chain from each root to each, or null when it is not in the closure")).Items(EType::String),
		MCPParam::Optional(TEXT("directBreakdown"), EType::Boolean, TEXT("List each direct dependency with the size of its own closure (default true)")),
		MCPParam::Optional(TEXT("maxPackages"), EType::Integer, TEXT("Stop a closure past this many packages (default 50000)")),
	}, MCPSpec::ExactlyOne({ { TEXT("assetPaths") }, { TEXT("directory") } }));
	Registry.RegisterHandler(TEXT("read_geometry_cache"), &ReadGeometryCache, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("GeometryCache asset path")),
	});
	Registry.RegisterHandler(TEXT("set_geometry_cache_materials"), &SetGeometryCacheMaterials, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("GeometryCache asset path")),
		MCPParam::Required(TEXT("materials"), EType::Any, TEXT("Material paths by slot index ([path, null, path]) or an object of slot name or index to material path")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the asset (default true)")),
	});
	Registry.RegisterHandler(TEXT("list_skeleton_bones"), &ListSkeletonBones, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("SkeletalMesh or Skeleton asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("includeTransforms"), EType::Boolean, TEXT("Include rest-pose transforms (default true)")),
		MCPParam::Optional(TEXT("limit"), EType::Integer, TEXT("Bones per page (default every bone)")),
		MCPParam::Optional(TEXT("offset"), EType::Number, TEXT("First bone index of the page (default 0)")),
		MCPParam::Optional(TEXT("includeBones"), EType::Boolean, TEXT("false returns only scaleSummary and boneCount, with no bones (default true)")),
	});
	// #595: Chaos cloth read/write.
	Registry.RegisterHandler(TEXT("read_cloth_data"), &ReadClothData, {
		MCPParam::Required(TEXT("skeletalMeshPath"), EType::String, TEXT("SkeletalMesh asset path")).Alias(TEXT("assetPath")),
	});
	Registry.RegisterHandler(TEXT("set_cloth_config"), &SetClothConfig, {
		MCPParam::Required(TEXT("skeletalMeshPath"), EType::String, TEXT("SkeletalMesh asset path")).Alias(TEXT("assetPath")),
		MCPParam::Required(TEXT("properties"), EType::Object, TEXT("Config properties to set by reflection")),
		MCPParam::Optional(TEXT("clothingAsset"), EType::String, TEXT("Only the clothing asset with this name")),
		MCPParam::Optional(TEXT("configType"), EType::String, TEXT("Only configs whose class or key contains this")),
	});
	Registry.RegisterHandler(TEXT("bind_cloth_to_section"), &BindClothToSection, {
		MCPParam::Required(TEXT("skeletalMeshPath"), EType::String, TEXT("SkeletalMesh asset path")).Alias(TEXT("assetPath")),
		MCPParam::Required(TEXT("lodIndex"), EType::Integer, TEXT("Mesh LOD")),
		MCPParam::Required(TEXT("sectionIndex"), EType::Integer, TEXT("Render section to bind")),
		MCPParam::Optional(TEXT("clothingAsset"), EType::String, TEXT("Clothing asset by name (optional when the mesh has one)")),
		MCPParam::Optional(TEXT("assetLodIndex"), EType::Integer, TEXT("LOD inside the clothing asset (default: lodIndex, clamped)")),
	});
	Registry.RegisterHandler(TEXT("unbind_cloth_from_section"), &UnbindClothFromSection, {
		MCPParam::Required(TEXT("skeletalMeshPath"), EType::String, TEXT("SkeletalMesh asset path")).Alias(TEXT("assetPath")),
		MCPParam::Required(TEXT("lodIndex"), EType::Integer, TEXT("Mesh LOD")),
		MCPParam::Required(TEXT("sectionIndex"), EType::Integer, TEXT("Render section to unbind")),
		MCPParam::Optional(TEXT("clothingAsset"), EType::String, TEXT("Refuse unless the section is bound to this clothing asset")),
	});
	Registry.RegisterHandler(TEXT("get_primary_asset_ids"), &GetPrimaryAssetIds, {
		MCPParam::Optional(TEXT("type"), EType::String, TEXT("FPrimaryAssetType to list (omit for every type)")),
		MCPParam::Optional(TEXT("maxResults"), EType::Integer, TEXT("Most ids to return (default 1000)")),
	});

	// v1.0.0-rc.2 - #155 (asset gaps)
	Registry.RegisterHandler(TEXT("set_sk_material_slots"), &SetSkeletalMeshMaterialSlots, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("SkeletalMesh asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("slots"), EType::Array, TEXT("Slot assignments: [{slotName? | slotIndex?, materialPath}]")).Items(EType::Object),
	});
	Registry.RegisterHandler(TEXT("diagnose_registry"), &DiagnoseRegistry, {
		MCPParam::Required(TEXT("path"), EType::String, TEXT("Content path to diagnose")),
		MCPParam::Optional(TEXT("recursive"), EType::Boolean, TEXT("Include subfolders (default true)")),
		MCPParam::Optional(TEXT("reconcile"), EType::Boolean, TEXT("Force a synchronous rescan first, which evicts pending-kill ghosts")),
	});

	// v1.0.0-rc.3 - #177, #192, #193
	Registry.RegisterHandlerWithTimeout(TEXT("derive_static_meshes"), &DeriveStaticMeshes, 600.0f, {
		MCPParam::Required(TEXT("items"), EType::Array, TEXT("[{sourcePath, destinationPath}], 1 to 500; the destination must not exist")).Items(EType::Object),
		MCPParam::Optional(TEXT("keepMaterialSlots"), EType::Array, TEXT("Keep only the triangles of these material slots in LOD 0 (default keep all)")).Items(EType::Integer),
		MCPParam::Optional(TEXT("recomputeNormals"), EType::Boolean, TEXT("LOD 0 build setting; omitted keeps the source's")),
		MCPParam::Optional(TEXT("recomputeTangents"), EType::Boolean, TEXT("LOD 0 build setting; omitted keeps the source's")),
		MCPParam::Optional(TEXT("removeDegenerates"), EType::Boolean, TEXT("LOD 0 build setting; omitted keeps the source's")),
		MCPParam::Optional(TEXT("allowCPUAccess"), EType::Boolean, TEXT("bAllowCPUAccess on the new mesh; omitted keeps the source's")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save each new mesh (default true)")),
	});
	Registry.RegisterHandler(TEXT("analyze_mesh_topology"), &AnalyzeMeshTopology, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh")),
		MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("Source LOD (default 0)")).Min(0),
		MCPParam::Optional(TEXT("keepMaterialSlots"), EType::Array, TEXT("Only triangles of these material slots")).Items(EType::Integer),
		MCPParam::Optional(TEXT("excludeMaterialSlots"), EType::Array, TEXT("Leave out triangles of these material slots")).Items(EType::Integer),
		MCPParam::Optional(TEXT("weldTolerance"), EType::Number, TEXT("Weld vertices closer than this (cm) before counting edges (default exact position)")),
	});
	Registry.RegisterHandler(TEXT("read_mesh_normals_report"), &ReadMeshNormalsReport, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh or SkeletalMesh")),
		MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("Source LOD (default 0)")).Min(0),
		MCPParam::Optional(TEXT("splitAngleDeg"), EType::Number, TEXT("A vertex counts as split when two of its instances' normals differ by more than this (default 1)")),
		MCPParam::Optional(TEXT("maxDiscontinuities"), EType::Integer, TEXT("Most split vertices listed, sharpest first (default 50)")).Min(0),
	});
	Registry.RegisterHandler(TEXT("get_mesh_bounds"), &GetMeshBounds, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh or SkeletalMesh asset path")),
	});
	Registry.RegisterHandler(TEXT("get_mesh_info"), &GetMeshInfo, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh or SkeletalMesh asset path")),
	});
	Registry.RegisterHandler(TEXT("read_import_sources"), &ReadImportSources, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("Imported asset path")).Alias(TEXT("path")),
	});
	Registry.RegisterHandler(TEXT("get_mesh_collision"), &GetMeshCollision, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh asset path")),
	});
	// Explicit shapes, the half generate_mesh_collision cannot write. The mesh
	// is rebuilt through PostEditChange, as the editor's own collision tools do,
	// which is what the longer timeout is for. The contract path loads no mesh
	// and is refused before anything is written.
	Registry.RegisterHandlerWithTimeout(TEXT("set_mesh_simple_collision"), &SetMeshSimpleCollision, 300.0f, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh asset path")),
		MCPParam::Required(TEXT("shapes"), EType::Array, TEXT("Shapes to write, at most 256: [{type, center, rotation?, extent (box), radius (sphere, capsule), length (capsule)}]")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("type"), EType::String, TEXT("box | sphere | capsule")).Enum({ TEXT("box"), TEXT("sphere"), TEXT("capsule") }),
			MCPParam::RequiredField(TEXT("center"), EType::Vec3, TEXT("Shape centre in the mesh's local space, in cm")),
			MCPParam::OptionalField(TEXT("rotation"), EType::Rotator, TEXT("Shape rotation (box and capsule; default none)")),
			MCPParam::OptionalField(TEXT("extent"), EType::Vec3, TEXT("Box only: FULL lengths along X, Y and Z, the FKBoxElem X/Y/Z values, not half extents")),
			MCPParam::OptionalField(TEXT("radius"), EType::Number, TEXT("Sphere and capsule radius, in cm")),
			MCPParam::OptionalField(TEXT("length"), EType::Number, TEXT("Capsule only: the straight section between the hemispheres, so the full height is length + 2 x radius")),
		}),
		MCPParam::Optional(TEXT("replace"), EType::Boolean, TEXT("Remove every existing simple shape, convex hulls included, before writing (default true); false appends")),
		MCPParam::Optional(TEXT("collisionTraceFlag"), EType::String, TEXT("UseDefault | UseSimpleAndComplex | UseSimpleAsComplex | UseComplexAsSimple, with or without the CTF_ prefix (default unchanged)")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the mesh (default true)")).Default(true),
		MCPSharedParam::DryRun().Describe(TEXT("Preflight and report without writing (default false)")),
	});
	Registry.RegisterHandler(TEXT("set_mesh_nav"), &SetMeshNav, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("StaticMesh asset path")),
		MCPParam::Optional(TEXT("bHasNavigationData"), EType::Boolean, TEXT("Whether the mesh generates navigation data")),
		MCPParam::Optional(TEXT("clearNavCollision"), EType::Boolean, TEXT("Remove the mesh's NavCollision")),
	});
	Registry.RegisterHandler(TEXT("move_folder"), &MoveFolder, {
		MCPParam::Required(TEXT("sourcePath"), EType::String, TEXT("Content folder to move")),
		MCPParam::Required(TEXT("destinationPath"), EType::String, TEXT("Content folder to move it to")),
	});
	Registry.RegisterHandler(TEXT("create_folder"), &CreateFolder, {
		MCPParam::Optional(TEXT("path"), EType::String, TEXT("Content folder to create, e.g. /Game/Foo")),
		MCPParam::Optional(TEXT("paths"), EType::Array, TEXT("Content folders to create; combined with path")).Items(EType::String),
	}, MCPSpec::AtLeastOne({ { TEXT("path") }, { TEXT("paths") } }).ContractExempt(TEXT("Creates the folder the contract path names")));
	Registry.RegisterHandler(TEXT("delete_folder"), &DeleteFolder, {
		MCPParam::Optional(TEXT("path"), EType::String, TEXT("Content folder to delete")),
		MCPParam::Optional(TEXT("paths"), EType::Array, TEXT("Content folders to delete")).Items(EType::String),
		MCPParam::Optional(TEXT("force"), EType::Boolean, TEXT("Also delete the assets inside (default false: only empty folders)")),
	});
	Registry.RegisterHandler(TEXT("migrate"), &MigrateAssets);

	// #686 - UserDefinedEnum authoring
	Registry.RegisterHandler(TEXT("create_user_defined_enum"), &CreateUserDefinedEnum, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("Asset name")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game)")),
		MCPParam::Optional(TEXT("values"), EType::Array, TEXT("Initial enumerator display names")).Items(EType::String),
		MCPSharedParam::OnConflict().Describe(TEXT("skip (default) returns an existing enum; error refuses")),
	}, MCPSpec::ContractExempt(TEXT("Creates and saves an enum package from the contract name before anything fails")));
	Registry.RegisterHandler(TEXT("list_enum_values"), &ListEnumValues, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("UEnum or UserDefinedEnum asset path")).Alias(TEXT("path")),
	});
	Registry.RegisterHandler(TEXT("edit_user_defined_enum"), &EditUserDefinedEnum, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("UserDefinedEnum asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("op"), EType::String, TEXT("add_value | rename_value | remove_value")),
		MCPParam::Optional(TEXT("displayName"), EType::String, TEXT("Display text for the enumerator (add_value, rename_value)")),
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("Enumerator to act on by short or display name; add_value uses it as the display name when displayName is omitted")),
		MCPParam::Optional(TEXT("index"), EType::Number, TEXT("Enumerator index for rename_value and remove_value")),
	});

	// #735: UserDefinedStruct authoring
	Registry.RegisterHandler(TEXT("create_user_defined_struct"), &CreateUserDefinedStruct, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("Asset name")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game)")),
		MCPParam::Optional(TEXT("structFields"), EType::Array, TEXT("Initial members; with none the struct keeps its one default member")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("name"), EType::String, TEXT("Member display name")),
			MCPParam::OptionalField(TEXT("type"), EType::String, TEXT("Type: bool (default), int, int64, float, string, name, text, byte, a struct (Vector, struct:/Game/S.S), an enum, an object class such as Actor, or a container: struct:/Game/S.S[], TArray<int>, Set<Name>, Map<Name,int>")),
		}),
		MCPSharedParam::OnConflict().Describe(TEXT("skip (default) returns an existing struct; error refuses")),
	}, MCPSpec::ContractExempt(TEXT("Creates and saves a struct package from the contract name before anything fails")));
	Registry.RegisterHandler(TEXT("list_struct_fields"), &ListStructFields, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("UserDefinedStruct asset path")).Alias(TEXT("path")),
	});
	Registry.RegisterHandler(TEXT("edit_user_defined_struct"), &EditUserDefinedStruct, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("UserDefinedStruct asset path")).Alias(TEXT("path")),
		MCPParam::Required(TEXT("op"), EType::String, TEXT("add_field | rename_field | set_field_type | remove_field")),
		MCPParam::Optional(TEXT("fieldName"), EType::String, TEXT("Member by friendly or internal name; add_field names the new member with it")),
		MCPParam::Optional(TEXT("fieldGuid"), EType::String, TEXT("Member by GUID, stable across renames; wins over fieldName")),
		MCPParam::Optional(TEXT("newDisplayName"), EType::String, TEXT("New display name for rename_field; add_field falls back to it for the name")),
		MCPParam::Optional(TEXT("type"), EType::String, TEXT("Type for add_field (default bool) and set_field_type: a scalar, struct, enum or object type, or a container (struct:/Game/S.S[], TArray<int>, Set<Name>, Map<Name,int>). A field's typeSpec from list_struct_fields round-trips")),
	});
	// rename_struct_field: edit_user_defined_struct with op=rename_field.
	Registry.RegisterHandler(TEXT("rename_struct_field"), &RenameStructField, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("UserDefinedStruct asset path")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("fieldName"), EType::String, TEXT("Member by friendly or internal name")),
		MCPParam::Optional(TEXT("fieldGuid"), EType::String, TEXT("Member by GUID, stable across renames")),
		MCPParam::Required(TEXT("newDisplayName"), EType::String, TEXT("New display name; the member GUID is kept")),
	}, MCPSpec::ExactlyOne({ { TEXT("fieldName") }, { TEXT("fieldGuid") } }));
}

// ---------------------------------------------------------------------------
// Ranked asset search, scored live against the Asset Registry: no persistent
// index, so reindex_assets_fts only forces a registry rescan.
// ---------------------------------------------------------------------------

// Tokenize on non-alnum boundaries, lowercase, drop empties.
static void TokenizeLower(const FString& In, TArray<FString>& Out)
{
	FString Buf;
	Buf.Reserve(In.Len());
	for (TCHAR C : In)
	{
		if (FChar::IsAlnum(C)) Buf.AppendChar(FChar::ToLower(C));
		else if (Buf.Len()) { Out.Add(Buf); Buf.Reset(); }
	}
	if (Buf.Len()) Out.Add(Buf);
}

// Score a document against query tokens. Exact whole-token hit = 10; prefix hit = 5; substring = 2.
// Name field scores x3, class x2, path x1 (weights bias toward asset name matches).
static int32 ScoreAsset(const TArray<FString>& QueryTokens, const TArray<FString>& NameToks, const TArray<FString>& ClassToks, const TArray<FString>& PathToks)
{
	int32 Score = 0;
	auto ScoreField = [&](const TArray<FString>& DocToks, int32 Weight)
	{
		for (const FString& Q : QueryTokens)
		{
			int32 Best = 0;
			for (const FString& D : DocToks)
			{
				if (D == Q)                    { Best = FMath::Max(Best, 10); }
				else if (D.StartsWith(Q))      { Best = FMath::Max(Best, 5); }
				else if (D.Contains(Q))        { Best = FMath::Max(Best, 2); }
			}
			Score += Best * Weight;
		}
	};
	ScoreField(NameToks, 3);
	ScoreField(ClassToks, 2);
	ScoreField(PathToks, 1);
	return Score;
}

TSharedPtr<FJsonValue> FAssetHandlers::SearchAssetsFTS(const TSharedPtr<FJsonObject>& Params)
{
	FString Query;
	if (auto Err = RequireString(Params, TEXT("query"), Query)) return Err;
	const FString ClassFilter = OptionalString(Params, TEXT("classFilter"), TEXT(""));

	// T3: paged. `maxResults` used to cut the ranked list and say nothing about
	// what it had cut, so a caller reading the top 50 could not tell a project
	// with 50 matches from one with 5000. The server now scores every match and
	// hands out pages of them, and `maxResults` is mapped onto `limit` on the
	// TypeScript side so the old spelling still sizes a page.
	MCPPagination::FPageRequest Page;
	if (auto Err = MCPPagination::ReadPageRequest(
			Params,
			FString::Printf(TEXT("search_assets_fts|query=%s|classFilter=%s"), *Query, *ClassFilter),
			/*DefaultLimit*/ 50, /*MaxLimit*/ 2000, Page))
	{
		return Err;
	}

	TArray<FString> QueryToks;
	TokenizeLower(Query, QueryToks);
	if (QueryToks.Num() == 0)
	{
		return MCPError(TEXT("Query contained no searchable tokens"));
	}

	FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	IAssetRegistry& Registry = AssetRegistryModule.Get();

	TArray<FAssetData> AllAssets;
	Registry.GetAllAssets(AllAssets, /*bIncludeOnlyOnDiskAssets=*/true);

	struct FHit { int32 Score; const FAssetData* Data; };
	TArray<FHit> Hits;
	Hits.Reserve(1024);

	for (const FAssetData& Data : AllAssets)
	{
		const FString ClassStr = Data.AssetClassPath.GetAssetName().ToString();
		if (!ClassFilter.IsEmpty() && !ClassStr.Contains(ClassFilter)) continue;

		const FString NameStr = Data.AssetName.ToString();
		const FString PathStr = Data.PackageName.ToString();

		TArray<FString> NameToks, ClassToks, PathToks;
		TokenizeLower(NameStr, NameToks);
		TokenizeLower(ClassStr, ClassToks);
		TokenizeLower(PathStr, PathToks);

		const int32 S = ScoreAsset(QueryToks, NameToks, ClassToks, PathToks);
		if (S > 0) Hits.Add({ S, &Data });
	}

	// Score alone is not an order: TArray::Sort is not stable and equal scores
	// would come back in a different sequence between two calls, which is
	// exactly what a page anchor cannot survive. Ties break on the object path,
	// so the ranked list is one fixed sequence for a given query.
	Hits.Sort([](const FHit& A, const FHit& B)
	{
		if (A.Score != B.Score) return A.Score > B.Score;
		return A.Data->GetObjectPathString() < B.Data->GetObjectPathString();
	});

	TArray<MCPPagination::FPageRow> Rows;
	Rows.Reserve(Hits.Num());
	for (const FHit& Hit : Hits)
	{
		const FAssetData& D = *Hit.Data;
		TSharedPtr<FJsonObject> R = MakeShared<FJsonObject>();
		R->SetStringField(TEXT("path"), D.PackageName.ToString());
		R->SetStringField(TEXT("name"), D.AssetName.ToString());
		R->SetStringField(TEXT("class"), D.AssetClassPath.GetAssetName().ToString());
		R->SetNumberField(TEXT("score"), Hit.Score);
		// The OBJECT path is the anchor, not the package name reported as
		// 'path': one package can hold more than one asset, and a page boundary
		// has to name exactly one row.
		Rows.Add({ D.GetObjectPathString(), MakeShared<FJsonValueObject>(R) });
	}

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	Result->SetStringField(TEXT("query"), Query);
	Result->SetNumberField(TEXT("totalMatched"), Hits.Num());
	MCPPagination::EmitPage(Page, Rows, TEXT("results"), Result);
	Result->SetNumberField(TEXT("resultCount"), Result->GetIntegerField(TEXT("count")));
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAssetHandlers::ReindexAssetsFTS(const TSharedPtr<FJsonObject>& Params)
{
	// No persistent index yet - ranked search runs live against the asset registry,
	// which keeps itself current. This endpoint forces a registry rescan so newly
	// added assets on disk become searchable immediately.
	const FString Directory = OptionalString(Params, TEXT("directory"), TEXT("/Game"));

	FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	IAssetRegistry& Registry = AssetRegistryModule.Get();

	TArray<FString> ScanPaths = { Directory };
	Registry.ScanPathsSynchronous(ScanPaths, /*bForceRescan=*/true);

	TArray<FAssetData> Found;
	Registry.GetAssetsByPath(FName(*Directory), Found, /*bRecursive=*/true);

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	Result->SetStringField(TEXT("directory"), Directory);
	Result->SetNumberField(TEXT("indexedCount"), Found.Num());
	Result->SetBoolField(TEXT("unchanged"), true);
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("A rescan makes the in-memory asset registry agree with what is on disk. No asset, package or file changed, ")
		TEXT("so there is nothing to undo, and un-scanning a path is not an operation the registry offers."));
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAssetHandlers::ListAssets(const TSharedPtr<FJsonObject>& Params)
{
	// The offset refusal below returns before the page request reads these.
	MCPReadParamsAhead(Params, { TEXT("cursor"), TEXT("limit") });
	const FString Directory = OptionalString(Params, TEXT("directory"), TEXT("/Game"));
	const bool bRecursive = OptionalBool(Params, TEXT("recursive"), true);
	const FString ClassFilter = OptionalString(Params, TEXT("classFilter"));
	const FString NameRegex = OptionalString(Params, TEXT("nameRegex"));
	const bool bRegexIgnoreCase = OptionalBool(Params, TEXT("regexIgnoreCase"), true);
	const bool bIncludeMetadata = OptionalBool(Params, TEXT("includeMetadata"), false);
	const FString SkeletonPath = OptionalString(Params, TEXT("skeletonPath"));
	const bool bRecursiveClasses = OptionalBool(Params, TEXT("recursiveClasses"), true);
	const TArray<TSharedPtr<FJsonValue>>* ClassPaths = nullptr;
	TryGetArrayParam(Params, TEXT("classPaths"), ClassPaths);
	TArray<FString> ClassNames;
	if (ClassPaths)
	{
		if (ClassPaths->Num() > 32) return MCPError(TEXT("classPaths accepts at most 32 classes"));
		for (const auto& Value : *ClassPaths)
		{
			FString Path;
			if (!Value->TryGetString(Path) || !Path.StartsWith(TEXT("/Script/")) || !Path.Contains(TEXT("."))) return MCPError(TEXT("classPaths entries must be class paths such as /Script/Engine.AnimSequence"));
			ClassNames.AddUnique(Path);
		}
		ClassNames.Sort();
	}
	if (NameRegex.Len() > 512) return MCPError(TEXT("nameRegex is limited to 512 characters"));
	TUniquePtr<FRegexPattern> Pattern;
	if (!NameRegex.IsEmpty()) Pattern = MakeUnique<FRegexPattern>((bRegexIgnoreCase ? TEXT("(?i)") : TEXT("")) + NameRegex);
	const FString SkeletonPackage = FPackageName::ObjectPathToPackageName(FPackageName::ExportTextPathToObjectPath(SkeletonPath));

	// #766/#790 established that one response for a big folder drops the
	// bridge, and answered it with a raw row offset. T3 replaces that offset
	// with the shared cursor: an offset re-read a moved collection at a row
	// number and could not tell that it had, while a cursor names the row it
	// resumes after and reports when that row moved or vanished.
	if (Params.IsValid() && HasParam(Params, TEXT("offset")))
	{
		return MCPError(TEXT(
			"'offset' is no longer how list_assets pages, because a row number cannot tell you the "
			"folder changed underneath it. Pass the 'nextCursor' this action returned as 'cursor', "
			"and size the page with 'limit' (1 to 5000, default 500). Omit both for the first page."));
	}
	MCPPagination::FPageRequest Page;
	if (auto Err = MCPPagination::ReadPageRequest(
			Params,
			FString::Printf(TEXT("list_assets|directory=%s|recursive=%d|classFilter=%s|classes=%s|derived=%d|regex=%s|case=%d|metadata=%d|skeleton=%s"),
				*Directory, bRecursive ? 1 : 0, *ClassFilter, *FString::Join(ClassNames, TEXT(",")), bRecursiveClasses, *NameRegex, bRegexIgnoreCase, bIncludeMetadata, *SkeletonPackage),
			/*DefaultLimit*/ 500, /*MaxLimit*/ 5000, Page))
	{
		return Err;
	}

	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	TArray<FAssetData> Found;
	FARFilter Filter;
	Filter.PackagePaths.Add(FName(*Directory));
	Filter.bRecursivePaths = bRecursive;
	// Without classPaths there is nothing to expand; an empty recursive class filter would expand to every class.
	Filter.bRecursiveClasses = bRecursiveClasses && ClassNames.Num() > 0;
	for (const FString& Path : ClassNames) Filter.ClassPaths.Add(FTopLevelAssetPath(Path));
	Registry.GetAssets(Filter, Found);

	// AssetRegistry order is not a stable contract, so paging over it could
	// overlap or skip entries between calls. Sort so the enumeration is one
	// fixed sequence, which is what a page anchor resumes into.
	// TArray::Sort is not stable, so tie on AssetName too: multi-asset packages
	// would otherwise order arbitrarily and paging could still overlap or skip.
	Found.Sort([](const FAssetData& A, const FAssetData& B)
	{
		if (A.PackageName != B.PackageName) return A.PackageName.LexicalLess(B.PackageName);
		return A.AssetName.LexicalLess(B.AssetName);
	});

	TArray<MCPPagination::FPageRow> Rows;
	for (const FAssetData& Data : Found)
	{
		const FString ClassName = Data.AssetClassPath.GetAssetName().ToString();
		if (!ClassFilter.IsEmpty() && !ClassName.Equals(ClassFilter, ESearchCase::IgnoreCase) && !ClassName.Contains(ClassFilter))
		{
			continue;
		}

		if (Pattern)
		{
			FRegexMatcher Matcher(*Pattern, Data.AssetName.ToString());
			if (!Matcher.FindNext()) continue;
		}
		FString SkeletonTag;
		Data.GetTagValue(FName(TEXT("Skeleton")), SkeletonTag);
		const FString SkeletonObject = FPackageName::ExportTextPathToObjectPath(SkeletonTag);
		if (!SkeletonPackage.IsEmpty() && FPackageName::ObjectPathToPackageName(SkeletonObject) != SkeletonPackage) continue;
		TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
		Item->SetStringField(TEXT("path"), Data.PackageName.ToString());
		Item->SetStringField(TEXT("name"), Data.AssetName.ToString());
		Item->SetStringField(TEXT("className"), ClassName);
		if (bIncludeMetadata)
		{
			auto Metadata = MakeShared<FJsonObject>();
			Metadata->SetStringField(TEXT("skeletonPath"), SkeletonObject);
			FString Length;
			if (Data.GetTagValue(FName(TEXT("SequenceLength")), Length) && Length.IsNumeric()) Metadata->SetNumberField(TEXT("playLength"), FCString::Atod(*Length));
			else Metadata->SetField(TEXT("playLength"), MakeShared<FJsonValueNull>());
			Metadata->SetStringField(TEXT("source"), TEXT("assetRegistry"));
			Item->SetObjectField(TEXT("metadata"), Metadata);
		}
		// The OBJECT path is the anchor, not the package name reported as
		// 'path': a package holding two assets would otherwise give two rows
		// the same identity and a resume could not tell them apart.
		Rows.Add({ Data.GetObjectPathString(), MakeShared<FJsonValueObject>(Item) });
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("directory"), Directory);
	Result->SetBoolField(TEXT("recursive"), bRecursive);
	// Every match is enumerated before the page is cut, so totalMatched is the
	// real size of the result set rather than what fitted in this page.
	Result->SetNumberField(TEXT("totalMatched"), Rows.Num());
	MCPPagination::EmitPage(Page, Rows, TEXT("assets"), Result);
	Result->SetNumberField(TEXT("assetCount"), Result->GetIntegerField(TEXT("count")));
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAssetHandlers::SearchAssets(const TSharedPtr<FJsonObject>& Params)
{
	FString Query = OptionalString(Params, TEXT("query"));
	FString Directory;
	bool bHasDirectory = TryGetStringParam(Params, TEXT("directory"), Directory);
	if (!bHasDirectory)
	{
		Directory = TEXT("/Game/");
	}
	bool bSearchAll = OptionalBool(Params, TEXT("searchAll"));
	// The same class filter list_assets takes, under either of its names (#1551).
	FString ClassFilter = OptionalString(Params, TEXT("classFilter"));
	const FString TypeFilter = OptionalString(Params, TEXT("typeFilter"));
	if (ClassFilter.IsEmpty()) ClassFilter = TypeFilter;

	// T3: paged. This used to stop at `maxResults` matches and report only how
	// many it had returned, so a caller searching a large root read the first
	// 50 hits as though they were the whole answer. `maxResults` is mapped onto
	// `limit` on the TypeScript side, so the old spelling still sizes a page.
	MCPPagination::FPageRequest Page;
	if (auto Err = MCPPagination::ReadPageRequest(
			Params,
			FString::Printf(TEXT("search_assets|query=%s|directory=%s|searchAll=%d|classFilter=%s"),
				*Query, *Directory, bSearchAll ? 1 : 0, *ClassFilter),
			/*DefaultLimit*/ 50, /*MaxLimit*/ 2000, Page))
	{
		return Err;
	}

	// Unified path: always use IAssetRegistry::GetAssets (with PackagePaths) so
	// substring matches hit AssetName + ObjectPath consistently. The previous
	// default branch leaned on UEditorAssetLibrary::ListAssets which returned
	// false negatives for assets that were indexed but not yet visible to that
	// API path (#256).
	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	FARFilter Filter;
	Filter.bRecursivePaths = true;
	if (!bSearchAll)
	{
		Filter.PackagePaths.Add(FName(*Directory));
	}
	else if (bHasDirectory)
	{
		// searchAll + directory = scope to that directory across mounted roots.
		Filter.PackagePaths.Add(FName(*Directory));
	}

	TArray<FAssetData> AllAssets;
	AssetRegistry.GetAssets(Filter, AllAssets);

	TArray<MCPPagination::FPageRow> Rows;
	FString QueryLower = Query.ToLower();
	for (const FAssetData& AssetData : AllAssets)
	{
		const FString ClassName = AssetData.AssetClassPath.GetAssetName().ToString();
		if (!ClassFilter.IsEmpty() && !ClassName.Contains(ClassFilter, ESearchCase::IgnoreCase))
		{
			continue;
		}
		FString AssetPath = AssetData.GetObjectPathString();
		FString AssetName = AssetData.AssetName.ToString();
		if (!Query.IsEmpty())
		{
			if (Query.Contains(TEXT("*")))
			{
				if (!AssetPath.MatchesWildcard(Query) && !AssetName.MatchesWildcard(Query))
				{
					continue;
				}
			}
			else if (!AssetPath.ToLower().Contains(QueryLower) && !AssetName.ToLower().Contains(QueryLower))
			{
				continue;
			}
		}

		TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
		Item->SetStringField(TEXT("path"), AssetData.PackageName.ToString());
		Item->SetStringField(TEXT("name"), AssetName);
		Item->SetStringField(TEXT("className"), ClassName);
		// The object path is the anchor: it names one asset even when a package
		// holds several, and 'path' above reports the package for compatibility.
		Rows.Add({ AssetPath, MakeShared<FJsonValueObject>(Item) });
	}

	// The asset registry does not promise an enumeration order, so the matches
	// are sorted before paging. Without it the same page can come back in a
	// different order between two calls and the anchor would report a change
	// that is only the registry reshuffling. Sorted on the rows rather than on
	// the registry results, so the object path each comparison reads is the one
	// already built above.
	Rows.Sort([](const MCPPagination::FPageRow& A, const MCPPagination::FPageRow& B)
		{ return A.Id < B.Id; });

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("query"), Query);
	Result->SetStringField(TEXT("searchScope"), bSearchAll ? (bHasDirectory ? Directory : TEXT("all")) : Directory);
	if (!ClassFilter.IsEmpty()) Result->SetStringField(TEXT("classFilter"), ClassFilter);
	MCPPagination::EmitPage(Page, Rows, TEXT("results"), Result);
	Result->SetNumberField(TEXT("resultCount"), Result->GetIntegerField(TEXT("count")));

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAssetHandlers::ReadAsset(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	// The LoadAsset-then-LoadObject pair this action has always used now lives
	// in MCPLoadAssetObject, so the type-specific readers resolve a path the
	// same way this one does (#930).
	UObject* Asset = MCPLoadAssetObject(AssetPath);
	if (!Asset)
	{
		return MCPError(FString::Printf(TEXT("Asset not found: %s"), *AssetPath));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), AssetPath);
	Result->SetStringField(TEXT("className"), Asset->GetClass()->GetName());
	Result->SetStringField(TEXT("objectName"), Asset->GetName());

	// Read properties via reflection
	TSharedPtr<FJsonObject> PropertiesObj = MakeShared<FJsonObject>();
	for (TFieldIterator<FProperty> It(Asset->GetClass()); It; ++It)
	{
		FProperty* Prop = *It;
		if (!Prop) continue;

		// Skip editor-only internal properties that aren't useful
		if (Prop->HasAnyPropertyFlags(CPF_Transient | CPF_DuplicateTransient)) continue;

		const FString PropName = Prop->GetName();
		const void* ValuePtr = Prop->ContainerPtrToValuePtr<void>(Asset);

		if (FBoolProperty* BoolProp = CastField<FBoolProperty>(Prop))
		{
			PropertiesObj->SetBoolField(PropName, BoolProp->GetPropertyValue(ValuePtr));
		}
		else if (FIntProperty* IntProp = CastField<FIntProperty>(Prop))
		{
			PropertiesObj->SetNumberField(PropName, IntProp->GetPropertyValue(ValuePtr));
		}
		else if (FInt64Property* Int64Prop = CastField<FInt64Property>(Prop))
		{
			PropertiesObj->SetNumberField(PropName, static_cast<double>(Int64Prop->GetPropertyValue(ValuePtr)));
		}
		else if (FFloatProperty* FloatProp = CastField<FFloatProperty>(Prop))
		{
			PropertiesObj->SetNumberField(PropName, FloatProp->GetPropertyValue(ValuePtr));
		}
		else if (FDoubleProperty* DoubleProp = CastField<FDoubleProperty>(Prop))
		{
			PropertiesObj->SetNumberField(PropName, DoubleProp->GetPropertyValue(ValuePtr));
		}
		else if (FStrProperty* StrProp = CastField<FStrProperty>(Prop))
		{
			PropertiesObj->SetStringField(PropName, StrProp->GetPropertyValue(ValuePtr));
		}
		else if (FNameProperty* NameProp = CastField<FNameProperty>(Prop))
		{
			PropertiesObj->SetStringField(PropName, NameProp->GetPropertyValue(ValuePtr).ToString());
		}
		else if (FTextProperty* TextProp = CastField<FTextProperty>(Prop))
		{
			PropertiesObj->SetStringField(PropName, TextProp->GetPropertyValue(ValuePtr).ToString());
		}
		else if (FEnumProperty* EnumProp = CastField<FEnumProperty>(Prop))
		{
			FNumericProperty* UnderlyingProp = EnumProp->GetUnderlyingProperty();
			int64 EnumValue = UnderlyingProp->GetSignedIntPropertyValue(ValuePtr);
			if (UEnum* Enum = EnumProp->GetEnum())
			{
				FString EnumName = Enum->GetNameStringByValue(EnumValue);
				PropertiesObj->SetStringField(PropName, EnumName);
			}
			else
			{
				PropertiesObj->SetNumberField(PropName, static_cast<double>(EnumValue));
			}
		}
		else if (FByteProperty* ByteProp = CastField<FByteProperty>(Prop))
		{
			if (ByteProp->Enum)
			{
				uint8 ByteVal = ByteProp->GetPropertyValue(ValuePtr);
				FString EnumName = ByteProp->Enum->GetNameStringByValue(ByteVal);
				PropertiesObj->SetStringField(PropName, EnumName);
			}
			else
			{
				PropertiesObj->SetNumberField(PropName, ByteProp->GetPropertyValue(ValuePtr));
			}
		}
		else if (FObjectProperty* ObjProp = CastField<FObjectProperty>(Prop))
		{
			UObject* RefObj = ObjProp->GetPropertyValue(ValuePtr);
			if (RefObj)
			{
				PropertiesObj->SetStringField(PropName, RefObj->GetPathName());
			}
			else
			{
				PropertiesObj->SetField(PropName, MakeShared<FJsonValueNull>());
			}
		}
		else if (FSoftObjectProperty* SoftObjProp = CastField<FSoftObjectProperty>(Prop))
		{
			FSoftObjectPtr SoftPtr = SoftObjProp->GetPropertyValue(ValuePtr);
			PropertiesObj->SetStringField(PropName, SoftPtr.ToString());
		}
		else
		{
			// For complex types, export as string
			FString ValueStr;
			Prop->ExportTextItem_Direct(ValueStr, ValuePtr, nullptr, nullptr, PPF_None);
			if (!ValueStr.IsEmpty())
			{
				PropertiesObj->SetStringField(PropName, ValueStr);
			}
			else
			{
				PropertiesObj->SetStringField(PropName, FString::Printf(TEXT("<%s>"), *Prop->GetCPPType()));
			}
		}
	}

	Result->SetObjectField(TEXT("properties"), PropertiesObj);

	return MCPResult(Result);
}

// #568: loading a Blueprint asset path yields the UBlueprint wrapper, whose
// own properties (ParentClass, etc.) are rarely what a caller wants. Resolve to
// the generated-class CDO so asset property reads/writes hit the real defaults
// and can author Instanced sub-object arrays. Non-Blueprint assets pass through.
//
// OutBlueprint carries the wrapper back out, because a write to the CDO has
// bookkeeping the CDO alone cannot do: the package to save is the Blueprint's,
// and the compiler's own record of the variable's default has to be reconciled
// with the value just written (#931).
static UObject* MCPResolveAssetToCDO(UObject* Asset, UBlueprint** OutBlueprint = nullptr)
{
	if (OutBlueprint) *OutBlueprint = nullptr;
	if (UBlueprint* BP = Cast<UBlueprint>(Asset))
	{
		if (UClass* GenClass = BP->GeneratedClass)
		{
			if (UObject* CDO = GenClass->GetDefaultObject())
			{
				if (OutBlueprint) *OutBlueprint = BP;
				return CDO;
			}
		}
	}
	return Asset;
}

// #931: a property write marked the package dirty and stopped there, so it read
// back correctly, survived until the editor closed, and was gone on the next
// start. A GameplayAbility whose default reverted computed correct values and
// applied no effect, with nothing pointing at the cause. A write now either
// reaches the package on disk or says why it did not, and never reports plain
// success for a change that only exists in memory.
//
// Returns true when the package was written. On false, OutReason carries the
// sentence to hand back to the caller.
static bool MCPPersistAssetWrite(UObject* Asset, UBlueprint* OwningBlueprint, bool bSave, FString& OutReason)
{
	OutReason.Reset();
	UPackage* Package = Asset ? Asset->GetOutermost() : nullptr;
	if (!Package)
	{
		OutReason = TEXT("The asset has no package, so there is nothing to write.");
		return false;
	}

	const FString PackageName = Package->GetName();
	if (!bSave)
	{
		OutReason = FString::Printf(
			TEXT("save=false was requested, so '%s' is dirty in memory only and the change is lost when the editor closes. ")
			TEXT("Call asset(save) for it, or repeat the write with save=true."),
			*PackageName);
		return false;
	}
	// Protected mounts and read-only package files are both answered before the
	// engine is asked to write, by the one shared guard (#932): asking it to
	// open a file it cannot is what took the editor down with a fatal error.
	// For a Blueprint the package's asset is the UBlueprint; the CDO is one of
	// its exports and rides along, so the guard and the save see the same
	// object.
	UObject* WriteTarget = OwningBlueprint ? static_cast<UObject*>(OwningBlueprint) : Asset;
	return SaveAssetPackageChecked(WriteTarget, OutReason);
}

// A CDO write is a genuine package export and survives both the save and a
// later recompile, but two pieces of editor bookkeeping do not happen on their
// own, and both read as "my write did not take" (#931).
//
// UBlueprintGeneratedClass keeps a post-construct property list that newly
// spawned instances initialise from, and only MarkBlueprintAsModified rebuilds
// it. And FBPVariableDescription::DefaultValue, when it is not empty, is
// replayed onto the CDO by the next full compile AFTER the old CDO's values are
// copied forward, so a stale string default silently overwrites the value that
// was just written. Clearing it makes the CDO the single record of the default,
// which is what the Blueprint editor's own Class Defaults panel does.
static void MCPNoteBlueprintCDOWrite(UBlueprint* Blueprint, const FString& PropertyPath)
{
	if (!Blueprint) return;

	// The root segment is the variable the compiler knows by name. A dotted or
	// indexed path lands inside that variable's value, and the string default
	// it would replay covers the whole variable either way.
	FString RootName = PropertyPath;
	int32 Cut = INDEX_NONE;
	if (RootName.FindChar(TEXT('.'), Cut)) RootName = RootName.Left(Cut);
	if (RootName.FindChar(TEXT('['), Cut)) RootName = RootName.Left(Cut);
	const FName RootVarName(*RootName);

	FProperty* ChangedProperty = nullptr;
	if (UClass* GenClass = Blueprint->GeneratedClass)
	{
		ChangedProperty = GenClass->FindPropertyByName(RootVarName);
	}

	for (FBPVariableDescription& Variable : Blueprint->NewVariables)
	{
		if (Variable.VarName == RootVarName)
		{
			Variable.DefaultValue.Empty();
			break;
		}
	}

	FPropertyChangedEvent ChangeEvent(ChangedProperty, EPropertyChangeType::ValueSet);
	FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint, ChangeEvent);
}

/** Report where a property write ended up: the package, whether it reached
 *  disk, and the reason when it did not. A write the caller asked to persist
 *  and that did not persist is a failure, not a success with a footnote. */
static void MCPDescribePropertyWritePersistence(
	TSharedPtr<FJsonObject>& Result,
	UObject* Asset,
	const FString& PropertyName,
	bool bSaveRequested,
	bool bPersisted,
	const FString& PersistReason)
{
	if (UPackage* Package = Asset ? Asset->GetOutermost() : nullptr)
	{
		Result->SetStringField(TEXT("packageName"), Package->GetName());
		Result->SetBoolField(TEXT("packageDirty"), Package->IsDirty());
	}
	Result->SetBoolField(TEXT("persisted"), bPersisted);
	Result->SetBoolField(TEXT("saved"), bPersisted);
	if (bPersisted) return;

	Result->SetStringField(TEXT("persistError"), PersistReason);
	if (bSaveRequested)
	{
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), FString::Printf(
			TEXT("Set '%s' in memory but could not persist it: %s"), *PropertyName, *PersistReason));
	}
}

TSharedPtr<FJsonValue> FAssetHandlers::ReadAssetProperties(const TSharedPtr<FJsonObject>& Params)
{
	return ReadAssetPropertiesImpl(Params, false);
}

TSharedPtr<FJsonValue> FAssetHandlers::GetAssetProperties(const TSharedPtr<FJsonObject>& Params)
{
	return ReadAssetPropertiesImpl(Params, true);
}

TSharedPtr<FJsonValue> FAssetHandlers::ReadAssetPropertiesImpl(const TSharedPtr<FJsonObject>& Params, bool bIncludeValuesByDefault)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	// Read before the load; the propertyName path returns before the others are used.
	MCPReadParamsAhead(Params, { TEXT("propertyName"), TEXT("includeValues"), TEXT("expandDepth"), TEXT("expandExternal"), TEXT("maxExpandedObjects") });

	FString ValueFormat;
	TryGetStringParam(Params, TEXT("valueFormat"), ValueFormat);
	if (!ValueFormat.IsEmpty()
		&& !ValueFormat.Equals(TEXT("json"), ESearchCase::IgnoreCase)
		&& !ValueFormat.Equals(TEXT("text"), ESearchCase::IgnoreCase))
	{
		return MCPError(FString::Printf(TEXT("Unknown valueFormat '%s'. Use text (the default) or json."), *ValueFormat));
	}
	const bool bJsonValues = ValueFormat.Equals(TEXT("json"), ESearchCase::IgnoreCase);

	TSharedPtr<FJsonValue> LoadError;
	UObject* Asset = MCPRequireAssetObject(AssetPath, LoadError);
	if (!Asset) return LoadError;
	Asset = MCPResolveAssetToCDO(Asset); // #568

	// Helper lambda to export a property value as string (#48 - reads arrays, structs, sub-objects)
	auto ExportPropertyValue = [](FProperty* Prop, const void* Container, UObject* Outer) -> FString
	{
		FString ValueStr;
		const void* ValuePtr = Prop->ContainerPtrToValuePtr<void>(Container);
		Prop->ExportText_Direct(ValueStr, ValuePtr, ValuePtr, Outer, PPF_None);
		return ValueStr;
	};

	FString PropertyName;
	if (TryGetStringParam(Params, TEXT("propertyName"), PropertyName) && !PropertyName.IsEmpty())
	{
		// Resolve dotted/indexed paths into nested structs, array elements, and
		// instanced subobjects (#527), e.g. "Config.Traits[1].Params.Field", and
		// keyed elements, e.g. "Profiles[Id=Axe].Offset.Scale3D".
		FProperty* Prop = nullptr;
		void* ValuePtr = nullptr;
		UObject* LeafOwner = nullptr;
		FString ResolveErr;
		MCPJsonProperty::FResolvedPathInfo PathInfo;
		if (!MCPJsonProperty::ResolveDottedPath(Asset, PropertyName, Prop, ValuePtr, LeafOwner, ResolveErr, &PathInfo))
		{
			return MCPError(ResolveErr);
		}
		FString ValueStr;
		Prop->ExportText_Direct(ValueStr, ValuePtr, ValuePtr, LeafOwner, PPF_None);

		auto Result = MCPSuccess();
		Result->SetStringField(TEXT("path"), AssetPath);
		Result->SetStringField(TEXT("propertyName"), PropertyName);
		if (PathInfo.bUsedKeySelector) Result->SetStringField(TEXT("indexedPath"), PathInfo.IndexedPath);
		Result->SetStringField(TEXT("resolvedPropertyName"), PathInfo.IndexedPath);
		Result->SetStringField(TEXT("type"), Prop->GetCPPType());
		if (bJsonValues)
		{
			Result->SetField(TEXT("value"), FMCPJsonSerializer::SerializeValue(ValuePtr, Prop));
		}
		else
		{
			Result->SetStringField(TEXT("value"), ValueStr);
		}

		// #820: export text cannot carry a struct-keyed TMap back into a setter,
		// so a text-format read of a map-bearing property also hands back the
		// structured form set_property accepts, and says whether the text form
		// may be reused at all.
		if (MCPPropertyText::ContainsMap(Prop))
		{
			Result->SetNumberField(TEXT("mapPairCount"), MCPPropertyText::CountMapPairs(Prop, ValuePtr));
			Result->SetBoolField(TEXT("valueTextRoundTrips"),
				MCPPropertyText::ExportedTextRoundTrips(Prop, ValuePtr, LeafOwner));
			if (!bJsonValues)
			{
				Result->SetField(TEXT("valueJson"), FMCPJsonSerializer::SerializeValue(ValuePtr, Prop));
			}
		}

		// When the path lands on an array of instanced subobjects, also
		// enumerate each element's index and concrete class so callers can
		// pick a trait to descend into next (#527).
		if (FArrayProperty* ArrProp = CastField<FArrayProperty>(Prop))
		{
			if (FObjectProperty* InnerObj = CastField<FObjectProperty>(ArrProp->Inner))
			{
				FScriptArrayHelper H(ArrProp, ValuePtr);
				TArray<TSharedPtr<FJsonValue>> Elems;
				for (int32 i = 0; i < H.Num(); ++i)
				{
					UObject* Sub = InnerObj->GetObjectPropertyValue(H.GetRawPtr(i));
					TSharedPtr<FJsonObject> E = MakeShared<FJsonObject>();
					E->SetNumberField(TEXT("index"), i);
					E->SetStringField(TEXT("class"), Sub ? Sub->GetClass()->GetName() : TEXT("None"));
					Elems.Add(MakeShared<FJsonValueObject>(E));
				}
				Result->SetArrayField(TEXT("elements"), Elems);
			}
		}
		return MCPResult(Result);
	}

	// Return all properties with their values
	bool bIncludeValues = OptionalBool(Params, TEXT("includeValues"), bIncludeValuesByDefault);

	// #755: an object property returned only a reference path, so reading a
	// data asset's nested payload (a LearningNeuralNetworkData subobject, an
	// instanced config) meant a second call - or Python. expandDepth walks
	// into subobjects OWNED by this asset and inlines their properties.
	//
	// Owned-only by default: following an arbitrary asset reference would drag
	// half the content browser into one response. expandExternal lifts that
	// for callers who really do want to follow a reference to another asset.
	const int32 ExpandDepth = FMath::Clamp(OptionalInt(Params, TEXT("expandDepth"), 0), 0, 5);
	const bool bExpandExternal = OptionalBool(Params, TEXT("expandExternal"), false);
	// Hard cap so a deep or cyclic graph cannot produce a response big enough
	// to drop the bridge connection.
	const int32 MaxExpanded = FMath::Clamp(OptionalInt(Params, TEXT("maxExpandedObjects"), 64), 1, 512);

	int32 ExpandedCount = 0;
	bool bExpansionTruncated = false;
	TSet<const UObject*> Visited;
	Visited.Add(Asset);

	// Declared before use so the lambdas can recurse into each other.
	TFunction<void(UObject*, TSharedPtr<FJsonObject>&, int32)> ExpandObject;
	// Walks any container (a UObject or a struct instance) emitting its
	// properties, descending into struct members so subobject collections held
	// inside a struct - material expressions, for one - are still reachable.
	TFunction<void(UStruct*, const void*, TArray<TSharedPtr<FJsonValue>>&, int32)> WalkContainer;

	WalkContainer = [&](UStruct* Struct, const void* Container, TArray<TSharedPtr<FJsonValue>>& Props, int32 Depth)
	{
		for (TFieldIterator<FProperty> It(Struct); It; ++It)
		{
			FProperty* Prop = *It;
			TSharedPtr<FJsonObject> P = MakeShared<FJsonObject>();
			P->SetStringField(TEXT("name"), Prop->GetName());
			P->SetStringField(TEXT("type"), Prop->GetCPPType());
			const void* ValuePtr = Prop->ContainerPtrToValuePtr<void>(Container);
			if (bIncludeValues)
			{
				if (bJsonValues)
				{
					P->SetField(TEXT("value"), FMCPJsonSerializer::SerializeValue(ValuePtr, Prop));
				}
				else
				{
					FString ValueStr;
					Prop->ExportText_Direct(ValueStr, ValuePtr, ValuePtr, Asset, PPF_None);
					P->SetStringField(TEXT("value"), ValueStr);
					// #820: a TMap does not survive the text round trip, so the
					// structured form rides along for those properties only.
					if (MCPPropertyText::ContainsMap(Prop))
					{
						P->SetField(TEXT("valueJson"), FMCPJsonSerializer::SerializeValue(ValuePtr, Prop));
					}
				}
			}

			if (Depth > 0)
			{
				// Arrays of owned subobjects are as common as single ones
				// (material expressions, instanced configs, node graphs), and
				// leaving them out would make expandDepth work for one shape
				// of asset and silently not for the next.
				if (FArrayProperty* ArrProp = CastField<FArrayProperty>(Prop))
				{
					if (FObjectPropertyBase* InnerObj = CastField<FObjectPropertyBase>(ArrProp->Inner))
					{
						FScriptArrayHelper Helper(ArrProp, ValuePtr);
						TArray<TSharedPtr<FJsonValue>> Elems;
						for (int32 ElemIdx = 0; ElemIdx < Helper.Num(); ++ElemIdx)
						{
							UObject* Sub = InnerObj->GetObjectPropertyValue(Helper.GetRawPtr(ElemIdx));
							if (!Sub || !IsValid(Sub)) continue;
							const bool bOwnedElem = Sub->IsIn(Asset);
							if ((!bOwnedElem && !bExpandExternal) || Visited.Contains(Sub)) continue;
							if (ExpandedCount >= MaxExpanded) { bExpansionTruncated = true; break; }
							Visited.Add(Sub);
							++ExpandedCount;
							TSharedPtr<FJsonObject> E = MakeShared<FJsonObject>();
							E->SetNumberField(TEXT("index"), ElemIdx);
							E->SetStringField(TEXT("objectPath"), Sub->GetPathName());
							E->SetStringField(TEXT("className"), Sub->GetClass()->GetName());
							E->SetBoolField(TEXT("owned"), bOwnedElem);
							ExpandObject(Sub, E, Depth - 1);
							Elems.Add(MakeShared<FJsonValueObject>(E));
						}
						if (Elems.Num() > 0) P->SetArrayField(TEXT("objects"), Elems);
					}
				}
				else if (FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(Prop))
				{
					UObject* Sub = ObjProp->GetObjectPropertyValue(ValuePtr);
					// IsIn(Asset) is what makes this a SUBOBJECT rather than a
					// reference to a separate asset.
					const bool bOwned = Sub && Sub->IsIn(Asset);
					if (Sub && IsValid(Sub) && (bOwned || bExpandExternal) && !Visited.Contains(Sub))
					{
						if (ExpandedCount >= MaxExpanded)
						{
							bExpansionTruncated = true;
						}
						else
						{
							Visited.Add(Sub);
							++ExpandedCount;
							TSharedPtr<FJsonObject> Nested = MakeShared<FJsonObject>();
							Nested->SetStringField(TEXT("objectPath"), Sub->GetPathName());
							Nested->SetStringField(TEXT("className"), Sub->GetClass()->GetName());
							Nested->SetBoolField(TEXT("owned"), bOwned);
							ExpandObject(Sub, Nested, Depth - 1);
							P->SetObjectField(TEXT("object"), Nested);
						}
					}
					else if (Sub && !Visited.Contains(Sub) && !bOwned && !bExpandExternal)
					{
						// Say why it was not followed rather than leaving a bare
						// path that looks the same as an unexpandable value.
						P->SetBoolField(TEXT("expandable"), true);
					}
				}
				else if (FStructProperty* StructProp = CastField<FStructProperty>(Prop))
				{
					// Not counted against MaxExpanded: a struct is part of this
					// object, not a separate one, so descending costs no extra
					// object budget - only the objects it leads to do.
					TArray<TSharedPtr<FJsonValue>> Inner;
					WalkContainer(StructProp->Struct, ValuePtr, Inner, Depth);
					if (Inner.Num() > 0)
					{
						TSharedPtr<FJsonObject> SObj = MakeShared<FJsonObject>();
						SObj->SetStringField(TEXT("structType"), StructProp->Struct->GetName());
						SObj->SetArrayField(TEXT("properties"), Inner);
						P->SetObjectField(TEXT("struct"), SObj);
					}
				}
			}
			Props.Add(MakeShared<FJsonValueObject>(P));
		}
	};

	ExpandObject = [&](UObject* Owner, TSharedPtr<FJsonObject>& Into, int32 Depth)
	{
		TArray<TSharedPtr<FJsonValue>> Props;
		WalkContainer(Owner->GetClass(), Owner, Props, Depth);
		Into->SetNumberField(TEXT("propertyCount"), Props.Num());
		Into->SetArrayField(TEXT("properties"), Props);
	};

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), AssetPath);
	Result->SetStringField(TEXT("className"), Asset->GetClass()->GetName());
	ExpandObject(Asset, Result, ExpandDepth);
	if (ExpandDepth > 0)
	{
		Result->SetNumberField(TEXT("expandedObjects"), ExpandedCount);
		if (bExpansionTruncated)
		{
			Result->SetBoolField(TEXT("expansionTruncated"), true);
			Result->SetStringField(TEXT("note"), FString::Printf(
				TEXT("Stopped after %d expanded objects. Raise maxExpandedObjects, lower expandDepth, or read a specific subobject with editor(get_object_properties)."),
				MaxExpanded));
		}
	}

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAssetHandlers::DuplicateAsset(const TSharedPtr<FJsonObject>& Params)
{
	FString SourcePath;
	if (auto Err = RequireString(Params, TEXT("sourcePath"), SourcePath)) return Err;
	FString DestPath;
	if (auto Err = RequireString(Params, TEXT("destinationPath"), DestPath)) return Err;

	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));

	// #441: DoesAssetExist returns false for some Blueprints in 5.7 even when
	// the registry/loader can resolve them. Confirm via the shared resolver
	// before erroring out so duplicate doesn't bounce off valid paths.
	TSharedPtr<FJsonValue> SourceLoadError;
	UObject* SourceObj = MCPRequireAssetObject(SourcePath, SourceLoadError, TEXT("Source asset"));
	if (!SourceObj) return SourceLoadError;

	// Idempotency: if the destination already exists, short-circuit.
	if (UEditorAssetLibrary::DoesAssetExist(DestPath))
	{
		if (OnConflict == TEXT("error"))
		{
			return MCPError(FString::Printf(TEXT("Destination asset already exists: %s"), *DestPath));
		}
		auto Existing = MCPSuccess();
		MCPSetExisted(Existing);
		Existing->SetStringField(TEXT("sourcePath"), SourcePath);
		Existing->SetStringField(TEXT("destinationPath"), DestPath);
		return MCPResult(Existing);
	}

	UObject* Dup = UEditorAssetLibrary::DuplicateAsset(SourcePath, DestPath);
	if (!Dup)
	{
		// Fallback: drive AssetTools directly off the loaded UObject. Same path
		// the Python workaround in #441 used.
		FString DestPkg, DestName;
		if (DestPath.Split(TEXT("/"), &DestPkg, &DestName, ESearchCase::CaseSensitive, ESearchDir::FromEnd))
		{
			IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
			Dup = AssetTools.DuplicateAsset(DestName, DestPkg, SourceObj);
		}
	}

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("sourcePath"), SourcePath);
	Result->SetStringField(TEXT("destinationPath"), DestPath);
	Result->SetBoolField(TEXT("success"), Dup != nullptr);

	// #589: duplicating a .umap that has a Level Blueprint leaves the copy's
	// persistent level pointing its level-script class reference at the SOURCE
	// world's generated class (a dangling cross-world ref), which crashes the
	// editor when the copy is later loaded. Recompile the duplicated world's
	// level-script blueprint so its class regenerates against the new package,
	// then resave, breaking the dangling reference.
	if (UWorld* DupWorld = Cast<UWorld>(Dup))
	{
		bool bRecompiledScript = false;
		if (ULevel* PersistentLevel = DupWorld->PersistentLevel)
		{
			if (UBlueprint* LSB = PersistentLevel->GetLevelScriptBlueprint(/*bDontCreate*/ true))
			{
				FKismetEditorUtilities::CompileBlueprint(LSB);
				bRecompiledScript = true;
			}
		}
		FString SaveReason;
		const bool bSaved = SaveAssetPackageChecked(DupWorld, SaveReason);
		Result->SetBoolField(TEXT("isWorld"), true);
		Result->SetBoolField(TEXT("recompiledLevelScript"), bRecompiledScript);
		MCPNoteSaveOutcome(Result, DestPath, bSaved, SaveReason);
	}

	if (Dup)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), DestPath);
		MCPSetRollback(Result, TEXT("delete_asset"), Payload);
	}

	return MCPResult(Result);
}

// ─── #409: WP-aware world rename ────────────────────────────────────
// UEditorAssetLibrary::RenameAsset on a World Partition .umap renames only
// the umap and silently orphans every actor in /Game/__ExternalActors__/<Level>/.
// Detect Worlds and route through IAssetTools::RenameAssets with the world +
// all external packages in a single atomic batch.
//
// Guards (in order):
//  1. Cross-mount renames refused (external-package GUIDs are mount-relative).
//  2. Active editor world: if it matches the source and isn't dirty, auto-swap
//     to a blank map (RenameAssets on the loaded world otherwise leaves the
//     editor pointing at a stale UWorld*); if dirty, refuse with a clear ask.
//  3. Dirty world or external packages: refuse - caller must save first.
//  4. Destination external folders already populated: refuse unless bForceMerge
//     (rollback path uses force to step over orphans left by the forward call).
//  5. Pre-load every external package and abort before any change if any fail
//     to load (no partial state at the engine level).
//
// On success the source-side redirectors are fixed up + deleted so the project
// doesn't accumulate 200+ stub redirectors per rename.
//
// Rollback is emitted unconditionally on a path that reached the mutation - if
// AssetTools.RenameAssets returns false mid-batch, the rollback descriptor
// still ships so the caller (or flow runner) can attempt recovery.
static TSharedPtr<FJsonValue> RenameWorldWithExternals(const FString& SourceAssetPath, const FString& DestAssetPath, bool bForceMerge)
{
	FString SrcMount, SrcRel, SrcPkg, SrcName;
	FString DstMount, DstRel, DstPkg, DstName;
	if (!SplitMountAndRel(SourceAssetPath, SrcMount, SrcRel, SrcPkg, SrcName))
		return MCPError(FString::Printf(TEXT("Invalid source package path: %s"), *SourceAssetPath));
	if (!SplitMountAndRel(DestAssetPath, DstMount, DstRel, DstPkg, DstName))
		return MCPError(FString::Printf(TEXT("Invalid destination package path: %s"), *DestAssetPath));

	if (SrcMount != DstMount)
	{
		return MCPError(FString::Printf(
			TEXT("Refusing to rename World across content mounts (%s -> %s). Cross-mount external-actor migration is unsafe via the bridge - move externals manually."),
			*SrcMount, *DstMount));
	}

	// Guard 2: active editor world. RenameAssets against the live UWorld leaves
	// the editor pointing at a stale pointer; the safe pattern is to swap to a
	// blank map first. We only do that automatically when the world isn't dirty
	// so we never silently lose unsaved actor edits.
	if (UWorld* EditorWorld = GetEditorWorld())
	{
		UPackage* EditorWorldPkg = EditorWorld->GetOutermost();
		if (EditorWorldPkg && EditorWorldPkg->GetName() == SrcPkg)
		{
			if (EditorWorldPkg->IsDirty())
			{
				return MCPError(FString::Printf(
					TEXT("Refusing to rename World currently open in editor with unsaved changes: %s. Save the level (asset.save) or discard, then re-run."),
					*SourceAssetPath));
			}
			UEditorLoadingAndSavingUtils::NewBlankMap(/*bSaveExistingMap*/ false);
		}
	}

	FAssetRegistryModule& ARM = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	IAssetRegistry& Registry = ARM.Get();
	FAssetToolsModule& ATM = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));
	IAssetTools& AssetTools = ATM.Get();

	const FString ExtActorsSrc  = SrcMount + TEXT("__ExternalActors__/")  + SrcRel;
	const FString ExtObjectsSrc = SrcMount + TEXT("__ExternalObjects__/") + SrcRel;
	const FString ExtActorsDst  = DstMount + TEXT("__ExternalActors__/")  + DstRel;
	const FString ExtObjectsDst = DstMount + TEXT("__ExternalObjects__/") + DstRel;

	// Skip redirector stubs left by prior renames - we don't want to drag them along.
	auto Gather = [&](const FString& Folder, TArray<FAssetData>& Out)
	{
		FARFilter F;
		F.PackagePaths.Add(FName(*Folder));
		F.bRecursivePaths = true;
		Registry.GetAssets(F, Out);
		Out.RemoveAll([](const FAssetData& D)
		{
			return D.AssetClassPath.GetAssetName() == FName(TEXT("ObjectRedirector"));
		});
	};

	TArray<FAssetData> DstActorsExisting, DstObjectsExisting;
	Gather(ExtActorsDst, DstActorsExisting);
	Gather(ExtObjectsDst, DstObjectsExisting);
	if (!bForceMerge && DstActorsExisting.Num() + DstObjectsExisting.Num() > 0)
	{
		return MCPError(FString::Printf(
			TEXT("Refusing to rename World: destination external folders already contain %d asset(s) at %s or %s. Pick a clean destination, or pass force=true to merge (used by rollback)."),
			DstActorsExisting.Num() + DstObjectsExisting.Num(), *ExtActorsDst, *ExtObjectsDst));
	}

	TArray<FAssetData> SrcActors, SrcObjects;
	Gather(ExtActorsSrc, SrcActors);
	Gather(ExtObjectsSrc, SrcObjects);

	UObject* World = MCPLoadAssetObject(SourceAssetPath);
	if (!World)
	{
		return MCPError(FString::Printf(TEXT("Failed to load World asset: %s. No changes made."), *SourceAssetPath));
	}

	// Guard 3: dirty world or externals. Silent loss vector if we let it through.
	TArray<FString> DirtyPackages;
	auto CheckDirty = [&](const FString& PkgName)
	{
		if (UPackage* P = FindPackage(nullptr, *PkgName))
		{
			if (P->IsDirty()) DirtyPackages.Add(PkgName);
		}
	};
	CheckDirty(SrcPkg);
	for (const FAssetData& D : SrcActors)  CheckDirty(D.PackageName.ToString());
	for (const FAssetData& D : SrcObjects) CheckDirty(D.PackageName.ToString());
	if (DirtyPackages.Num() > 0)
	{
		FString Examples;
		const int32 Show = FMath::Min(DirtyPackages.Num(), 5);
		for (int32 i = 0; i < Show; ++i)
		{
			if (i) Examples += TEXT(", ");
			Examples += DirtyPackages[i];
		}
		return MCPError(FString::Printf(
			TEXT("Refusing to rename World: %d package(s) have unsaved changes. Save with asset.save (or editor.save_dirty) first. Examples: %s"),
			DirtyPackages.Num(), *Examples));
	}

	TArray<FAssetRenameData> Batch;
	Batch.Reserve(1 + SrcActors.Num() + SrcObjects.Num());

	const FString NewWorldPkgPath = FPaths::GetPath(DstPkg);
	Batch.Emplace(TWeakObjectPtr<UObject>(World), NewWorldPkgPath, DstName);

	int32 ActorAdded = 0;
	int32 ObjectAdded = 0;
	TArray<FString> FailedLoad;

	auto AddExternals = [&](const TArray<FAssetData>& Assets, const FString& SrcFolder, const FString& DstFolder, int32& AddedCounter)
	{
		for (const FAssetData& Data : Assets)
		{
			const FString PkgName = Data.PackageName.ToString();
			if (!PkgName.StartsWith(SrcFolder + TEXT("/")))
			{
				FailedLoad.Add(PkgName + TEXT(" (path mismatch)"));
				continue;
			}
			const FString Suffix = PkgName.RightChop(SrcFolder.Len() + 1);
			const FString SubPath = FPaths::GetPath(Suffix);
			const FString NewPkgPath = SubPath.IsEmpty() ? DstFolder : (DstFolder + TEXT("/") + SubPath);
			const FString NewName = FPaths::GetBaseFilename(Suffix);

			UObject* Obj = Data.GetAsset();
			if (!Obj)
			{
				FailedLoad.Add(PkgName);
				continue;
			}
			Batch.Emplace(TWeakObjectPtr<UObject>(Obj), NewPkgPath, NewName);
			++AddedCounter;
		}
	};
	AddExternals(SrcActors,  ExtActorsSrc,  ExtActorsDst,  ActorAdded);
	AddExternals(SrcObjects, ExtObjectsSrc, ExtObjectsDst, ObjectAdded);

	if (FailedLoad.Num() > 0)
	{
		FString Examples;
		const int32 Show = FMath::Min(FailedLoad.Num(), 5);
		for (int32 i = 0; i < Show; ++i)
		{
			if (i) Examples += TEXT(", ");
			Examples += FailedLoad[i];
		}
		return MCPError(FString::Printf(
			TEXT("Failed to load %d external package(s) for World rename. Aborting before any change. Examples: %s"),
			FailedLoad.Num(), *Examples));
	}

	// Build response + rollback handle BEFORE the mutation. We've cached every
	// source path that's about to move, so the inverse is deterministic even if
	// the batch half-completes. Rollback passes force=true to step over orphans
	// left at the original destination by a partial forward run.
	auto R = MCPSuccess();
	R->SetStringField(TEXT("sourcePath"), SourceAssetPath);
	R->SetStringField(TEXT("destinationPath"), DestAssetPath);
	R->SetStringField(TEXT("kind"), TEXT("world"));
	R->SetNumberField(TEXT("externalActors"), ActorAdded);
	R->SetNumberField(TEXT("externalObjects"), ObjectAdded);
	R->SetNumberField(TEXT("totalRenamed"), Batch.Num());

	TSharedPtr<FJsonObject> RollbackPayload = MakeShared<FJsonObject>();
	RollbackPayload->SetStringField(TEXT("sourcePath"), DestAssetPath);
	RollbackPayload->SetStringField(TEXT("destinationPath"), SourceAssetPath);
	RollbackPayload->SetBoolField(TEXT("force"), true);
	MCPSetRollback(R, TEXT("rename_asset"), RollbackPayload);

	MCPCheckpointRecordRenameSources(Batch);
	const bool bOk = AssetTools.RenameAssets(Batch);
	R->SetBoolField(TEXT("success"), bOk);

	if (!bOk)
	{
		// Build the error object by hand so the rollback descriptor survives -
		// MCPError() would drop it. The caller (flow runner) can invoke the
		// inverse rename to attempt recovery from a partial batch.
		TSharedPtr<FJsonObject> Err = MakeShared<FJsonObject>();
		Err->SetBoolField(TEXT("success"), false);
		Err->SetBoolField(TEXT("partial"), true);
		Err->SetStringField(TEXT("error"), FString::Printf(
			TEXT("IAssetTools::RenameAssets failed on World+externals batch (%d items: 1 world, %d actors, %d objects). Rollback descriptor is attached - invoke the inverse rename to recover."),
			Batch.Num(), ActorAdded, ObjectAdded));
		MCPSetRollback(Err, TEXT("rename_asset"), RollbackPayload);
		return MakeShared<FJsonValueObject>(Err);
	}

	// Source-side redirector cleanup: AssetTools.RenameAssets leaves a redirector
	// stub at every old path. With WP that's potentially hundreds of stubs - fix
	// up referencers and delete them so the project doesn't accumulate cruft.
	TArray<FAssetData> SourceRedirectors;
	auto GatherRedirectorsAt = [&](const FString& Folder)
	{
		FARFilter F;
		F.PackagePaths.Add(FName(*Folder));
		F.bRecursivePaths = true;
		F.ClassPaths.Add(FTopLevelAssetPath(TEXT("/Script/CoreUObject"), TEXT("ObjectRedirector")));
		Registry.GetAssets(F, SourceRedirectors);
	};
	GatherRedirectorsAt(FPaths::GetPath(SrcPkg));
	GatherRedirectorsAt(ExtActorsSrc);
	GatherRedirectorsAt(ExtObjectsSrc);

	TArray<UObjectRedirector*> RedirectorObjects;
	RedirectorObjects.Reserve(SourceRedirectors.Num());
	for (const FAssetData& D : SourceRedirectors)
	{
		if (UObjectRedirector* Red = Cast<UObjectRedirector>(D.GetAsset()))
		{
			RedirectorObjects.Add(Red);
		}
	}
	int32 RedirectorsCleaned = RedirectorObjects.Num();
	if (RedirectorsCleaned > 0)
	{
		AssetTools.FixupReferencers(RedirectorObjects, /*bCheckoutDialogPrompt*/ false);
	}
	R->SetNumberField(TEXT("redirectorsCleaned"), RedirectorsCleaned);

	MCPSetUpdated(R);
	return MCPResult(R);
}

// ─── #409: orphan recovery ───────────────────────────────────────────
// Fast-path called when the source .umap is gone but the destination .umap
// exists. If externals are still at the source path (a previous rename
// orphaned them), migrate them into place. If they're already at the
// destination, return Existed.
static TSharedPtr<FJsonValue> ReconcileOrphanExternals(const FString& SourceAssetPath, const FString& DestAssetPath)
{
	FString SrcMount, SrcRel, SrcPkg, SrcName;
	FString DstMount, DstRel, DstPkg, DstName;
	if (!SplitMountAndRel(SourceAssetPath, SrcMount, SrcRel, SrcPkg, SrcName) ||
	    !SplitMountAndRel(DestAssetPath, DstMount, DstRel, DstPkg, DstName) ||
	    SrcMount != DstMount)
	{
		auto Noop = MCPSuccess();
		MCPSetExisted(Noop);
		Noop->SetStringField(TEXT("sourcePath"), SourceAssetPath);
		Noop->SetStringField(TEXT("destinationPath"), DestAssetPath);
		return MCPResult(Noop);
	}

	FAssetRegistryModule& ARM = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	IAssetRegistry& Registry = ARM.Get();

	const FString ExtActorsSrc  = SrcMount + TEXT("__ExternalActors__/")  + SrcRel;
	const FString ExtObjectsSrc = SrcMount + TEXT("__ExternalObjects__/") + SrcRel;
	const FString ExtActorsDst  = DstMount + TEXT("__ExternalActors__/")  + DstRel;
	const FString ExtObjectsDst = DstMount + TEXT("__ExternalObjects__/") + DstRel;

	auto Gather = [&](const FString& Folder, TArray<FAssetData>& Out)
	{
		FARFilter F;
		F.PackagePaths.Add(FName(*Folder));
		F.bRecursivePaths = true;
		Registry.GetAssets(F, Out);
		Out.RemoveAll([](const FAssetData& D)
		{
			return D.AssetClassPath.GetAssetName() == FName(TEXT("ObjectRedirector"));
		});
	};

	TArray<FAssetData> Orphans;
	Gather(ExtActorsSrc,  Orphans);
	const int32 OrphanActors = Orphans.Num();
	TArray<FAssetData> OrphanObjects;
	Gather(ExtObjectsSrc, OrphanObjects);
	Orphans.Append(OrphanObjects);

	if (Orphans.Num() == 0)
	{
		// True idempotent replay - everything already at destination.
		auto Noop = MCPSuccess();
		MCPSetExisted(Noop);
		Noop->SetStringField(TEXT("sourcePath"), SourceAssetPath);
		Noop->SetStringField(TEXT("destinationPath"), DestAssetPath);
		return MCPResult(Noop);
	}

	FAssetToolsModule& ATM = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));
	IAssetTools& AssetTools = ATM.Get();

	TArray<FAssetRenameData> Batch;
	Batch.Reserve(Orphans.Num());
	TArray<FString> FailedLoad;

	auto Remap = [&](const FString& PkgName, FString& OutPath, FString& OutName) -> bool
	{
		auto Try = [&](const FString& Src, const FString& Dst) -> bool
		{
			if (!PkgName.StartsWith(Src + TEXT("/"))) return false;
			const FString Suffix = PkgName.RightChop(Src.Len() + 1);
			const FString Sub = FPaths::GetPath(Suffix);
			OutPath = Sub.IsEmpty() ? Dst : (Dst + TEXT("/") + Sub);
			OutName = FPaths::GetBaseFilename(Suffix);
			return true;
		};
		return Try(ExtActorsSrc, ExtActorsDst) || Try(ExtObjectsSrc, ExtObjectsDst);
	};

	for (const FAssetData& Data : Orphans)
	{
		const FString PkgName = Data.PackageName.ToString();
		FString NewPkgPath, NewName;
		if (!Remap(PkgName, NewPkgPath, NewName))
		{
			FailedLoad.Add(PkgName + TEXT(" (path mismatch)"));
			continue;
		}
		UObject* Obj = Data.GetAsset();
		if (!Obj)
		{
			FailedLoad.Add(PkgName);
			continue;
		}
		Batch.Emplace(TWeakObjectPtr<UObject>(Obj), NewPkgPath, NewName);
	}

	if (FailedLoad.Num() > 0)
	{
		return MCPError(FString::Printf(
			TEXT("Found %d orphan external(s) at %s* but failed to load %d. Aborting reconcile."),
			Orphans.Num(), *(SrcMount + TEXT("__ExternalActors__/") + SrcRel), FailedLoad.Num()));
	}

	MCPCheckpointRecordRenameSources(Batch);
	const bool bOk = AssetTools.RenameAssets(Batch);

	auto R = MCPSuccess();
	R->SetStringField(TEXT("sourcePath"), SourceAssetPath);
	R->SetStringField(TEXT("destinationPath"), DestAssetPath);
	R->SetStringField(TEXT("kind"), TEXT("orphan_reconcile"));
	R->SetBoolField(TEXT("success"), bOk);
	R->SetNumberField(TEXT("externalActors"), OrphanActors);
	R->SetNumberField(TEXT("externalObjects"), Orphans.Num() - OrphanActors);
	R->SetNumberField(TEXT("totalRenamed"), Batch.Num());

	if (!bOk)
	{
		return MCPError(FString::Printf(
			TEXT("Orphan reconcile failed: RenameAssets returned false on %d external(s). State may be partial."),
			Batch.Num()));
	}

	MCPSetUpdated(R);
	return MCPResult(R);
}

TSharedPtr<FJsonValue> FAssetHandlers::RenameAsset(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	FString SourcePath, DestPath, AssetPath, NewName;
	const bool bHasSource = TryGetStringParam(Params, TEXT("sourcePath"), SourcePath);
	const bool bHasDest = TryGetStringParam(Params, TEXT("destinationPath"), DestPath);
	const bool bHasAssetPath = TryGetStringParam(Params, TEXT("assetPath"), AssetPath);
	const bool bHasNewName = TryGetStringParam(Params, TEXT("newName"), NewName);
	const bool bForce = OptionalBool(Params, TEXT("force"), false);
	if (bHasSource && bHasDest)
	{
		// Use sourcePath/destinationPath directly
	}
	else
	{
		if (bHasAssetPath && bHasNewName)
		{
			SourcePath = AssetPath;
			FString PackageName, AssetName;
			// AssetPath may be either bare ("/Game/Foo/Bar") or object-path form
			// ("/Game/Foo/Bar.Bar"). When the dot is absent, Split returns false
			// and leaves both outputs empty - then GetPath of "" yields "" and
			// DestPath collapses to "/NewName.NewName", dropping the source
			// folder entirely (#425). Treat the whole input as the package name
			// in that case.
			if (!AssetPath.Split(TEXT("."), &PackageName, &AssetName, ESearchCase::CaseSensitive, ESearchDir::FromEnd))
			{
				PackageName = AssetPath;
			}
			FString ParentDir = FPaths::GetPath(PackageName);
			if (ParentDir.IsEmpty()) ParentDir = PackageName;
			DestPath = FString::Printf(TEXT("%s/%s.%s"), *ParentDir, *NewName, *NewName);
		}
	}

	if (SourcePath.IsEmpty() || DestPath.IsEmpty())
	{
		return MCPError(TEXT("Missing 'sourcePath'+'destinationPath' or 'assetPath'+'newName'"));
	}

	if (MCPIsProtectedAssetPath(SourcePath)) return MCPProtectedPathError(SourcePath);
	if (MCPIsProtectedAssetPath(DestPath))   return MCPProtectedPathError(DestPath);

	// Idempotency: if already at destination, no-op.
	if (SourcePath == DestPath)
	{
		auto Noop = MCPSuccess();
		MCPSetExisted(Noop);
		Noop->SetStringField(TEXT("sourcePath"), SourcePath);
		Noop->SetStringField(TEXT("destinationPath"), DestPath);
		return MCPResult(Noop);
	}

	// Idempotency: if source is absent but destination exists, prior run succeeded.
	// For Worlds, also reconcile any externals stranded at the source path - the
	// .umap moving without its externals is exactly the #409 failure mode, and
	// re-running rename_asset should fix it instead of silently no-opping.
	if (!UEditorAssetLibrary::DoesAssetExist(SourcePath))
	{
		if (UEditorAssetLibrary::DoesAssetExist(DestPath))
		{
			if (IsWorldAsset(DestPath))
			{
				return ReconcileOrphanExternals(SourcePath, DestPath);
			}
			auto Noop = MCPSuccess();
			MCPSetExisted(Noop);
			Noop->SetStringField(TEXT("sourcePath"), SourcePath);
			Noop->SetStringField(TEXT("destinationPath"), DestPath);
			return MCPResult(Noop);
		}
		return MCPError(FString::Printf(TEXT("Asset not found: %s"), *SourcePath));
	}

	// #409: Worlds carry external actor/object packages in /Game/__ExternalActors__/<LevelPath>/.
	// The plain UEditorAssetLibrary::RenameAsset path silently orphans those - route through
	// a world-aware batch rename instead. `force` lets a rollback call step over
	// orphans at the destination left by a partial forward rename.
	if (IsWorldAsset(SourcePath))
	{
		return RenameWorldWithExternals(SourcePath, DestPath, bForce);
	}

	// A redirector at the destination refuses too: AssetTools renaming onto a loaded one is a fatal error.
	if (UEditorAssetLibrary::DoesAssetExist(DestPath))
	{
		return MCPError(FString::Printf(TEXT("Cannot rename '%s': an asset already exists at '%s'."), *SourcePath, *DestPath));
	}
	UObject* SourceAsset = UEditorAssetLibrary::LoadAsset(SourcePath);
	if (!SourceAsset)
	{
		return MCPError(FString::Printf(TEXT("Asset could not be loaded: %s"), *SourcePath));
	}
	FString DestPackage, DestObject;
	if (!DestPath.Split(TEXT("."), &DestPackage, &DestObject, ESearchCase::CaseSensitive, ESearchDir::FromEnd))
	{
		DestPackage = DestPath;
	}

	// Through AssetTools, not UEditorAssetLibrary::RenameAsset: that runs as an unattended
	// script, so the engine answers the rename's own confirmation with its default and
	// neither an armed policy nor a person ever sees it (#1334).
	const int32 DialogSerialBefore = FDialogHandlers::GetAnsweredDialogSerial();
	TArray<FAssetRenameData> RenameBatch;
	RenameBatch.Emplace(TWeakObjectPtr<UObject>(SourceAsset), FPaths::GetPath(DestPackage), FPaths::GetBaseFilename(DestPackage));
	MCPCheckpointRecordRenameSources(RenameBatch);
	bool bOk = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get().RenameAssets(RenameBatch);

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("sourcePath"), SourcePath);
	Result->SetStringField(TEXT("destinationPath"), DestPath);
	Result->SetBoolField(TEXT("success"), bOk);

	if (!bOk)
	{
		// A cancelled confirmation is the usual cause, so the failure names the
		// dialog and the answer it got (#1334).
		const TArray<FDialogHandlers::FAnsweredDialog> Dialogs = FDialogHandlers::AnsweredDialogsSince(DialogSerialBefore);
		TArray<TSharedPtr<FJsonValue>> DialogsJson;
		for (const FDialogHandlers::FAnsweredDialog& Dialog : Dialogs)
		{
			TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetStringField(TEXT("title"), Dialog.Title);
			Entry->SetStringField(TEXT("message"), Dialog.Message);
			Entry->SetStringField(TEXT("answer"), Dialog.Answer);
			Entry->SetStringField(TEXT("answeredBy"), Dialog.AnsweredBy);
			DialogsJson.Add(MakeShared<FJsonValueObject>(Entry));
		}
		Result->SetArrayField(TEXT("dialogs"), DialogsJson);
		if (Dialogs.Num() > 0)
		{
			const FDialogHandlers::FAnsweredDialog& Last = Dialogs.Last();
			Result->SetStringField(TEXT("reason"), TEXT("dialog_declined"));
			Result->SetStringField(TEXT("error"), FString::Printf(
				TEXT("'%s' was not renamed to '%s'. The editor asked '%s' and it was answered '%s' by %s. ")
				TEXT("To answer it differently, arm editor(set_dialog_policy) with that button before retrying."),
				*SourcePath, *DestPath, *Last.Message.Left(400), *Last.Answer,
				Last.AnsweredBy == TEXT("policy") ? TEXT("an armed dialog policy") : TEXT("a person or respond_to_dialog")));
		}
		else
		{
			Result->SetStringField(TEXT("reason"), TEXT("rename_failed"));
			Result->SetStringField(TEXT("error"), FString::Printf(
				TEXT("'%s' was not renamed to '%s'. The editor raised no dialog; the output log carries the reason."),
				*SourcePath, *DestPath));
		}
		return MCPResult(Result);
	}

	MCPSetUpdated(Result);
	if (bOk)
	{
		// Self-inverse: rename back.
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("sourcePath"), DestPath);
		Payload->SetStringField(TEXT("destinationPath"), SourcePath);
		MCPSetRollback(Result, TEXT("rename_asset"), Payload);
	}

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAssetHandlers::MoveAsset(const TSharedPtr<FJsonObject>& Params)
{
	// Move is equivalent to Rename in UE
	return RenameAsset(Params);
}

// ─── #278: structured delete diagnostics ────────────────────────────
// UEditorAssetLibrary::DeleteAsset returns a bare bool with no reason on
// failure, leaving callers to guess. Wrap it: detect open editors first
// (and close them when force=true), and on failure report referencers
// from the asset registry so the agent has something to act on. The
// failure diagnostics live in HandlerAssetDelete.h, shared with the
// other handlers that delete assets.
namespace
{
	bool TryCloseAssetEditors(const FString& AssetPath, bool& bOutHadOpenEditor)
	{
		bOutHadOpenEditor = false;
		if (!GEditor) return false;
		UAssetEditorSubsystem* AES = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		if (!AES) return false;

		UObject* Asset = MCPLoadAssetObject(AssetPath);
		if (!Asset) return false;

		const TArray<IAssetEditorInstance*> Editors = AES->FindEditorsForAsset(Asset);
		bOutHadOpenEditor = Editors.Num() > 0;
		if (bOutHadOpenEditor)
		{
			AES->CloseAllEditorsForAsset(Asset);
		}
		return true;
	}

	// #976: UEditorAssetLibrary::DeleteAsset is the FORCE-delete entry point.
	// Its own header says so: "It doesn't check if the asset has references in
	// other Levels or by Actors." Both delete handlers called it whatever the
	// caller passed for `force`, so a referenced asset was destroyed and its
	// referencers were rewritten to point at nothing, with `force=false`
	// reading as a safety flag that did not exist.
	//
	// The Asset Registry holds the same reference graph the Content Browser's
	// reference viewer draws, so asking it first is what turns a force delete
	// back into a checked one. Self-references are dropped: a package always
	// lists itself.
	TArray<FString> CollectPackageReferencers(const FString& AssetPath)
	{
		TArray<FString> Out;

		const FMCPAssetPathForms Forms = MCPAssetPathForms(AssetPath);
		if (Forms.PackagePath.IsEmpty()) return Out;

		FAssetRegistryModule& ARM = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
		const FName PackageFName(*Forms.PackagePath);
		TArray<FName> Refs;
		ARM.Get().GetReferencers(PackageFName, Refs);
		for (const FName& R : Refs)
		{
			if (R != PackageFName)
			{
				Out.AddUnique(R.ToString());
			}
		}
		Out.Sort([](const FString& A, const FString& B) { return A < B; });
		return Out;
	}

	/** The refusal a checked delete hands back. Names the packages that would
	 *  have been rewritten, so the caller can decide rather than discover. */
	void ApplyReferencerRefusalToJson(
		const TSharedPtr<FJsonObject>& Out,
		const FString& AssetPath,
		const TArray<FString>& Referencers)
	{
		// Long lists are the interesting case and truncating them would hide
		// exactly the referencer a caller is looking for, so the count is
		// reported alongside a bounded sample rather than a silent slice.
		constexpr int32 MaxNamed = 25;
		const int32 Named = FMath::Min(Referencers.Num(), MaxNamed);

		TArray<FString> Sample;
		Sample.Append(Referencers.GetData(), Named);

		Out->SetStringField(TEXT("error"), FString::Printf(
			TEXT("'%s' is referenced by %d package(s) and force=false, so it was not deleted. ")
			TEXT("Deleting it would rewrite those referencers to point at nothing. ")
			TEXT("Repoint or delete the referencers first, or pass force=true to delete anyway. Referencers: %s%s"),
			*AssetPath,
			Referencers.Num(),
			*FString::Join(Sample, TEXT(", ")),
			Referencers.Num() > Named ? TEXT(", ...") : TEXT("")));
		Out->SetStringField(TEXT("path"), AssetPath);
		Out->SetBoolField(TEXT("deleted"), false);
		Out->SetStringField(TEXT("reason"), TEXT("has_referencers"));
		Out->SetNumberField(TEXT("referencerCount"), Referencers.Num());

		TArray<TSharedPtr<FJsonValue>> RefsJson;
		for (const FString& R : Referencers)
		{
			RefsJson.Add(MakeShared<FJsonValueString>(R));
		}
		Out->SetArrayField(TEXT("referencers"), RefsJson);
	}

	/** Run the checked-delete gate for one path. Returns true and fills Out
	 *  with the refusal when the asset has referencers; false when the delete
	 *  may proceed. Both delete handlers go through this so the single and
	 *  batch forms cannot drift into enforcing different rules. */
	bool CheckedDeleteRefusal(const FString& AssetPath, const TSharedPtr<FJsonObject>& Out)
	{
		const TArray<FString> Referencers = CollectPackageReferencers(AssetPath);
		if (Referencers.IsEmpty()) return false;
		Out->SetStringField(TEXT("status"), TEXT("refused"));
		ApplyReferencerRefusalToJson(Out, AssetPath, Referencers);
		return true;
	}

}

TSharedPtr<FJsonValue> FAssetHandlers::DeleteAsset(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	const bool bForce = OptionalBool(Params, TEXT("force"), false);

	if (MCPIsProtectedAssetPath(AssetPath)) return MCPProtectedPathError(AssetPath);
	if (MCPIsPlayInEditorActive()) return MCPDeleteDuringPlayError();

	const FString PackageName = FPackageName::ObjectPathToPackageName(FPackageName::ExportTextPathToObjectPath(AssetPath).TrimStartAndEnd());

	// Idempotent: if the asset doesn't exist, treat as already-deleted.
	if (!UEditorAssetLibrary::DoesAssetExist(AssetPath))
	{
		auto Result = MCPSuccess();
		Result->SetStringField(TEXT("path"), AssetPath);
		Result->SetBoolField(TEXT("alreadyDeleted"), true);
		// A map deleted before #1851, or one whose external packages could not
		// all go on the first call, leaves them behind with no map to own them.
		// Repeating the delete is the documented retry, so it finishes the job.
		// Not for a folder path, whose external folder also holds the packages of every map inside it.
		if (!PackageName.IsEmpty() && !FPackageName::DoesPackageExist(PackageName) && !MCPMapExternalPackages::MapFileExists(PackageName) && !UEditorAssetLibrary::DoesDirectoryExist(PackageName))
		{
			const TArray<FString> Orphans = MCPMapExternalPackages::Find(PackageName);
			if (Orphans.Num() > 0)
			{
				const MCPMapExternalPackages::FResult External = MCPMapExternalPackages::Delete(PackageName, Orphans);
				MCPMapExternalPackages::Describe(Result, External);
				Result->SetBoolField(TEXT("alreadyDeleted"), false);
				Result->SetBoolField(TEXT("mapAlreadyDeleted"), true);
				if (!External.IsComplete())
				{
					Result->SetBoolField(TEXT("success"), false);
					Result->SetStringField(TEXT("error"), FString::Printf(
						TEXT("The map '%s' was already gone, and some of its external packages are still on disk; externalPackagesRemaining lists them."), *AssetPath));
				}
				MCPSetNoRollback(Result, TEXT("The external packages are gone from disk and the bridge holds no copy of them."));
				return MCPResult(Result);
			}
		}
		return MCPResult(Result);
	}

	// A World Partition map's actors live outside the map package (#1851).
	// Listed before the delete, while the map still says what it is.
	const bool bIsMap = IsWorldAsset(AssetPath);
	if (bIsMap && MCPMapExternalPackages::IsOpen(PackageName)) return MCPMapExternalPackages::OpenMapError(AssetPath);
	const TArray<FString> ExternalPackages = bIsMap ? MCPMapExternalPackages::Find(PackageName) : TArray<FString>();

	// #976: the delete below is a force delete, so the reference check has to
	// happen here rather than being left to an API that does not do one.
	if (!bForce)
	{
		TSharedPtr<FJsonObject> Refused = MakeShared<FJsonObject>();
		Refused->SetBoolField(TEXT("success"), false);
		if (CheckedDeleteRefusal(AssetPath, Refused))
		{
			return MCPResult(Refused);
		}
	}

	bool bClosedEditor = false;
	if (bForce)
	{
		TryCloseAssetEditors(AssetPath, bClosedEditor);
	}

	bool bRemovedOrphanFile = false;
	const bool bSuccess = MCPDeleteAssetFromDisk(AssetPath, bRemovedOrphanFile);
	const MCPMapExternalPackages::FResult External = bSuccess
		? MCPMapExternalPackages::Delete(PackageName, ExternalPackages)
		: MCPMapExternalPackages::FResult();

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), AssetPath);
	Result->SetBoolField(TEXT("deleted"), bSuccess);
	Result->SetBoolField(TEXT("forced"), bForce);
	MCPMapExternalPackages::Describe(Result, External);
	if (bSuccess && !External.IsComplete())
	{
		// The map is gone but part of it is still on disk, which is not the delete that was asked for.
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), FString::Printf(
			TEXT("'%s' was deleted, but some of its external packages are still on disk; externalPackagesRemaining lists them and externalPackagesNote says how to finish."), *AssetPath));
	}
	if (bRemovedOrphanFile)
	{
		Result->SetBoolField(TEXT("removedOrphanFile"), true);
	}
	if (bClosedEditor)
	{
		Result->SetBoolField(TEXT("closedOpenEditor"), true);
	}

	if (!bSuccess)
	{
		// A delete that did not happen is a failed call, not a success carrying deleted=false (#1223).
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), FString::Printf(
			TEXT("'%s' was not deleted; the asset is still at this path. reason and the fields beside it say why."), *AssetPath));
		MCPApplyDeleteDiagnosticsToJson(Result, MCPDiagnoseDeleteFailure(AssetPath));
	}

	// Scoped to what actually happened, the way the batch delete scopes its
	// note to the entries with status deleted. A delete the editor refused or
	// could not finish left the asset where it was, and saying the package is
	// gone would be describing a different call.
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	if (bSuccess)
	{
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("The package is gone from disk and the bridge holds no copy of it, so no call recreates the asset that was ")
			TEXT("deleted. There is no inverse action. Take the snapshot before the delete if the step has to be recoverable."));
	}
	else
	{
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("Nothing was deleted: the asset is still at this path, so there is nothing to undo. The diagnostics on this ")
			TEXT("result say why the delete did not finish."));
	}
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAssetHandlers::DeleteAssetBatch(const TSharedPtr<FJsonObject>& Params)
{
	const TArray<TSharedPtr<FJsonValue>>* PathsArr = nullptr;
	const bool bHasPaths = TryGetArrayParam(Params, TEXT("assetPaths"), PathsArr);
	const bool bForce = OptionalBool(Params, TEXT("force"), false);
	if (!bHasPaths || !PathsArr)
	{
		return MCPError(TEXT("Missing 'assetPaths' array parameter"));
	}

	TArray<TSharedPtr<FJsonValue>> PerPath;
	int32 Deleted = 0;
	int32 Absent = 0;
	int32 Failed = 0;
	int32 Refused = 0;
	int32 ClosedEditors = 0;

	if (MCPIsPlayInEditorActive()) return MCPDeleteDuringPlayError();
	int32 Protected = 0;
	for (const TSharedPtr<FJsonValue>& V : *PathsArr)
	{
		FString Path;
		if (!V.IsValid() || !V->TryGetString(Path) || Path.IsEmpty())
		{
			continue;
		}

		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("path"), Path);

		if (MCPIsProtectedAssetPath(Path))
		{
			Entry->SetStringField(TEXT("status"), TEXT("protected"));
			Entry->SetStringField(TEXT("reason"), TEXT("Engine/Script/Memory/Temp mounts are read-only via the bridge. ") + MCPProtectedMountWayForward());
			Protected++;
		}
		else if (!UEditorAssetLibrary::DoesAssetExist(Path))
		{
			Entry->SetStringField(TEXT("status"), TEXT("absent"));
			Absent++;
		}
		else if (IsWorldAsset(Path) && MCPMapExternalPackages::IsOpen(FPackageName::ObjectPathToPackageName(FPackageName::ExportTextPathToObjectPath(Path).TrimStartAndEnd())))
		{
			Entry->SetStringField(TEXT("status"), TEXT("refused"));
			Entry->SetStringField(TEXT("reason"), TEXT("map_open"));
			Entry->SetStringField(TEXT("error"), TEXT("This is the open map; nothing was deleted. Open another map with level(load, levelPath=<other map>, discardUnsaved=true) or demo(go_home), then delete again."));
			Refused++;
		}
		else if (!bForce && CheckedDeleteRefusal(Path, Entry))
		{
			// #976: same rule as the single delete. Per-asset, because one
			// referenced entry in a batch is not a reason to refuse the rest,
			// and a bare "failed" count never said which entry was skipped or
			// why. Status is its own value so a caller can tell a refusal
			// apart from a delete the editor attempted and could not finish.
			Refused++;
		}
		else
		{
			bool bClosed = false;
			if (bForce)
			{
				TryCloseAssetEditors(Path, bClosed);
				if (bClosed) ClosedEditors++;
			}
			bool bRemovedOrphanFile = false;
			const FString PackageName = FPackageName::ObjectPathToPackageName(FPackageName::ExportTextPathToObjectPath(Path).TrimStartAndEnd());
			const TArray<FString> ExternalPackages = IsWorldAsset(Path) ? MCPMapExternalPackages::Find(PackageName) : TArray<FString>();
			if (MCPDeleteAssetFromDisk(Path, bRemovedOrphanFile))
			{
				Entry->SetStringField(TEXT("status"), TEXT("deleted"));
				// #1851: a World Partition map's external packages go with it.
				MCPMapExternalPackages::Describe(Entry, MCPMapExternalPackages::Delete(PackageName, ExternalPackages));
				if (bRemovedOrphanFile) Entry->SetBoolField(TEXT("removedOrphanFile"), true);
				if (bClosed) Entry->SetBoolField(TEXT("closedOpenEditor"), true);
				Deleted++;
			}
			else
			{
				Entry->SetStringField(TEXT("status"), TEXT("failed"));
				MCPApplyDeleteDiagnosticsToJson(Entry, MCPDiagnoseDeleteFailure(Path));
				Failed++;
			}
		}
		PerPath.Add(MakeShared<FJsonValueObject>(Entry));
	}

	auto Result = MCPSuccess();
	Result->SetArrayField(TEXT("results"), PerPath);
	Result->SetNumberField(TEXT("deleted"), Deleted);
	Result->SetNumberField(TEXT("absent"), Absent);
	Result->SetBoolField(TEXT("changed"), Deleted > 0);
	Result->SetNumberField(TEXT("failed"), Failed);
	Result->SetNumberField(TEXT("refused"), Refused);
	Result->SetBoolField(TEXT("forced"), bForce);
	if (Protected > 0) Result->SetNumberField(TEXT("protected"), Protected);
	Result->SetNumberField(TEXT("total"), PerPath.Num());
	if (ClosedEditors > 0) Result->SetNumberField(TEXT("closedEditors"), ClosedEditors);
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("Every package with status deleted is gone from disk and the bridge holds no copy of it, so no call recreates ")
		TEXT("them. There is no inverse action. Take the snapshot before the delete if the step has to be recoverable."));
	return MCPResult(Result);
}

// RenameAssets moves each entry into a package of its own, so any other
// top-level object in a multi-object package stays at the old path, and the
// moved object can then hold an illegal reference to it (#1137). Returns the
// refusal to send when a batch would do that, or nullptr when it would not.
// World packages are skipped: the rename manager migrates their satellites.
static TSharedPtr<FJsonValue> MCPRefuseSplitPackages(const TArray<FAssetRenameData>& Batch, const TCHAR* Action)
{
	TSet<UObject*> Moving;
	TArray<UPackage*> Packages;
	for (const FAssetRenameData& Data : Batch)
	{
		UObject* Asset = Data.Asset.Get();
		if (!Asset) continue;
		Moving.Add(Asset);
		Packages.AddUnique(Asset->GetOutermost());
	}

	static const FName MetaDataClassName(TEXT("MetaData"));
	static const FName PackageMetaDataClassName(TEXT("PackageMetaData"));

	TArray<TSharedPtr<FJsonValue>> SplitPackages;
	TArray<FString> LeftNames;
	for (UPackage* Package : Packages)
	{
		if (!Package || UWorld::FindWorldInPackage(Package)) continue;

		TArray<UObject*> TopLevel;
#if UE_MCP_HAS_5_8_API
		GetObjectsWithPackage(Package, TopLevel, EGetObjectsFlags::None);
#else
		GetObjectsWithPackage(Package, TopLevel, /*bIncludeNestedObjects=*/false);
#endif
		TArray<TSharedPtr<FJsonValue>> Left;
		for (UObject* Obj : TopLevel)
		{
			if (!IsValid(Obj) || Moving.Contains(Obj)) continue;
			if (Obj->HasAnyFlags(RF_Transient | RF_ClassDefaultObject)) continue;
			// Generated classes travel with their Blueprint; redirectors and
			// package metadata are not content.
			if (Obj->IsA<UClass>() || Obj->IsA<UObjectRedirector>()) continue;
			const FName ClassName = Obj->GetClass()->GetFName();
			if (ClassName == MetaDataClassName || ClassName == PackageMetaDataClassName) continue;

			TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetStringField(TEXT("objectPath"), Obj->GetPathName());
			Entry->SetStringField(TEXT("class"), Obj->GetClass()->GetName());
			Entry->SetBoolField(TEXT("isAsset"), Obj->IsAsset());
			Left.Add(MakeShared<FJsonValueObject>(Entry));
			LeftNames.Add(Obj->GetPathName());
		}
		if (Left.Num() == 0) continue;

		TSharedPtr<FJsonObject> PackageEntry = MakeShared<FJsonObject>();
		PackageEntry->SetStringField(TEXT("package"), Package->GetName());
		PackageEntry->SetArrayField(TEXT("objectsLeftBehind"), Left);
		SplitPackages.Add(MakeShared<FJsonValueObject>(PackageEntry));
	}
	if (SplitPackages.Num() == 0) return nullptr;

	TSharedPtr<FJsonObject> Body = MCPErrorObject(FString::Printf(
		TEXT("Refusing %s: %d package(s) hold objects this move does not cover, and they would stay at the old path while the rest moves: %s. ")
		TEXT("Nothing was changed. Name every one of them in a single asset(bulk_rename) batch so they move together, ")
		TEXT("or move the package's objects out first. A private object (isAsset=false) cannot be moved on its own: clear the reference to it before moving."),
		Action, SplitPackages.Num(), *FString::Join(LeftNames, TEXT(", "))));
	Body->SetStringField(TEXT("reason"), TEXT("package_objects_left_behind"));
	Body->SetArrayField(TEXT("splitPackages"), SplitPackages);
	return MakeShared<FJsonValueObject>(Body);
}

// ─── #128 item 6 - bulk_rename_assets ───────────────────────────────
// Scene-referenced assets are expensive to rename one-by-one because each
// individual rename forces a redirector-fixup / level-reference-update
// pass across the whole project. At batches of 10-15 this can crash the
// editor (observed on the user's Vale project).
//
// Content Browser drag-moves use IAssetTools::RenameAssets() with an
// array of FAssetRenameData - that collapses every rename into a single
// transaction with one redirector-fixup pass. This handler mirrors that
// pattern.
//
// Params:
//   renames: [{ sourcePath, destinationPath }, ...]
//     or    [{ assetPath, newName }, ...]      (same as rename_asset)
//     or    [{ sourcePath, newPackagePath, newName }, ...]
TSharedPtr<FJsonValue> FAssetHandlers::BulkRename(const TSharedPtr<FJsonObject>& Params)
{
	const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
	if (!TryGetArrayParam(Params, TEXT("renames"), Items) || !Items)
	{
		return MCPError(TEXT("Missing 'renames' array parameter"));
	}

	// Every item must be exactly one documented shape; an unknown or mixed key used to rename to the wrong path (#1291).
	{
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		TArray<TSharedPtr<FJsonValue>> Problems;
		for (int32 Index = 0; Index < Items->Num(); ++Index)
		{
			const TSharedPtr<FJsonObject>* EntryPtr = nullptr;
			FString Problem;
			if (!(*Items)[Index].IsValid() || !(*Items)[Index]->TryGetObject(EntryPtr) || !EntryPtr || !EntryPtr->IsValid())
			{
				Problem = TEXT("not an object");
			}
			else
			{
				TSet<FString> Keys;
				for (const auto& Field : (*EntryPtr)->Values)
				{
					const TPair<FString, TSharedPtr<FJsonValue>> Pair(Field.Key, Field.Value);
					Keys.Add(Pair.Key);
				}
				auto IsShape = [&Keys](std::initializer_list<const TCHAR*> Shape)
				{
					if (Keys.Num() != (int32)Shape.size()) return false;
					for (const TCHAR* Key : Shape) if (!Keys.Contains(Key)) return false;
					return true;
				};
				FString Destination;
				if (!IsShape({ TEXT("sourcePath"), TEXT("destinationPath") })
					&& !IsShape({ TEXT("assetPath"), TEXT("newName") })
					&& !IsShape({ TEXT("sourcePath"), TEXT("newPackagePath"), TEXT("newName") }))
				{
					Problem = FString::Printf(TEXT("keys {%s} are not one of {sourcePath, destinationPath}, {assetPath, newName} or {sourcePath, newPackagePath, newName}"),
						*FString::Join(Keys.Array(), TEXT(", ")));
				}
				else if ((*EntryPtr)->TryGetStringField(TEXT("destinationPath"), Destination)
					&& !Destination.Contains(TEXT(".")) && Registry.PathExists(FName(*Destination)))
				{
					Problem = FString::Printf(TEXT("destinationPath '%s' names an existing folder; give the full package path including the asset name"), *Destination);
				}
			}
			if (!Problem.IsEmpty())
			{
				TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
				Row->SetNumberField(TEXT("index"), Index);
				Row->SetStringField(TEXT("problem"), Problem);
				Problems.Add(MakeShared<FJsonValueObject>(Row));
			}
		}
		if (Problems.Num() > 0)
		{
			TSharedPtr<FJsonObject> Refusal = MCPErrorObject(FString::Printf(
				TEXT("%d rename item(s) do not match a rename shape. Nothing was renamed."), Problems.Num()));
			Refusal->SetArrayField(TEXT("invalidItems"), Problems);
			return MCPResult(Refusal);
		}
	}

	TArray<FAssetRenameData> BatchRenames;
	TArray<TSharedPtr<FJsonValue>> PerItem;
	int32 Skipped = 0;

	for (const TSharedPtr<FJsonValue>& V : *Items)
	{
		if (!V.IsValid()) continue;
		const TSharedPtr<FJsonObject>* EntryPtr = nullptr;
		if (!V->TryGetObject(EntryPtr) || !EntryPtr || !EntryPtr->IsValid())
		{
			continue;
		}
		const TSharedPtr<FJsonObject>& Entry = *EntryPtr;

		TSharedPtr<FJsonObject> Record = MakeShared<FJsonObject>();

		FString SourcePath;
		FString NewPackagePath;
		FString NewName;

		if (Entry->TryGetStringField(TEXT("sourcePath"), SourcePath))
		{
			FString DestPath;
			if (Entry->TryGetStringField(TEXT("destinationPath"), DestPath))
			{
				// Split DestPath "/Game/Foo/Bar.Bar" → "/Game/Foo" + "Bar"
				FString Pkg, ObjName;
				DestPath.Split(TEXT("."), &Pkg, &ObjName, ESearchCase::CaseSensitive, ESearchDir::FromEnd);
				if (ObjName.IsEmpty())
				{
					// Accept bare package form "/Game/Foo/Bar"
					Pkg = DestPath;
					ObjName = FPaths::GetBaseFilename(DestPath);
				}
				NewPackagePath = FPaths::GetPath(Pkg);
				NewName = ObjName;
			}
			else
			{
				Entry->TryGetStringField(TEXT("newPackagePath"), NewPackagePath);
				Entry->TryGetStringField(TEXT("newName"), NewName);
			}
		}
		else if (Entry->TryGetStringField(TEXT("assetPath"), SourcePath))
		{
			Entry->TryGetStringField(TEXT("newName"), NewName);
			NewPackagePath = FPaths::GetPath(SourcePath);
		}

		Record->SetStringField(TEXT("sourcePath"), SourcePath);

		if (SourcePath.IsEmpty() || NewName.IsEmpty() || NewPackagePath.IsEmpty())
		{
			Record->SetStringField(TEXT("status"), TEXT("invalid"));
			PerItem.Add(MakeShared<FJsonValueObject>(Record));
			Skipped++;
			continue;
		}

		if (MCPIsProtectedAssetPath(SourcePath) || MCPIsProtectedAssetPath(NewPackagePath))
		{
			Record->SetStringField(TEXT("status"), TEXT("protected"));
			Record->SetStringField(TEXT("reason"), TEXT("Engine/Script/Memory/Temp mounts are read-only via the bridge. ") + MCPProtectedMountWayForward());
			PerItem.Add(MakeShared<FJsonValueObject>(Record));
			Skipped++;
			continue;
		}

		// #409: bulk_rename doesn't migrate World external actor/object packages.
		// Refuse Worlds here so callers route them through rename_asset, which
		// handles WP externals atomically.
		if (IsWorldAsset(SourcePath))
		{
			Record->SetStringField(TEXT("status"), TEXT("rejected_world"));
			Record->SetStringField(TEXT("reason"), TEXT("World assets must use rename_asset, which migrates __ExternalActors__/__ExternalObjects__ atomically. bulk_rename would orphan WP actors."));
			PerItem.Add(MakeShared<FJsonValueObject>(Record));
			Skipped++;
			continue;
		}

		UObject* Asset = MCPLoadAssetObject(SourcePath);
		if (!Asset)
		{
			Record->SetStringField(TEXT("status"), TEXT("not_found"));
			PerItem.Add(MakeShared<FJsonValueObject>(Record));
			Skipped++;
			continue;
		}

		FAssetRenameData Data(Asset, NewPackagePath, NewName);
		BatchRenames.Add(Data);

		Record->SetStringField(TEXT("destinationPath"),
			FString::Printf(TEXT("%s/%s.%s"), *NewPackagePath, *NewName, *NewName));
		PerItem.Add(MakeShared<FJsonValueObject>(Record));
	}

	if (BatchRenames.Num() == 0)
	{
		return MCPError(TEXT("No valid renames to process"));
	}

	if (auto Refusal = MCPRefuseSplitPackages(BatchRenames, TEXT("bulk_rename"))) return Refusal;

	FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));
	IAssetTools& AssetTools = AssetToolsModule.Get();

	// RenameAssets wraps all renames in a single transaction + one
	// redirector-fixup pass - the same op the Content Browser performs on
	// drag-and-drop. Returns true if every rename succeeded.
	MCPCheckpointRecordRenameSources(BatchRenames);
	bool bOk = AssetTools.RenameAssets(BatchRenames);

	// Mark each batched rename with its post-op status.
	// Every entry that landed also produces the entry that puts it back, so the
	// inverse covers exactly the renames that happened rather than the ones
	// that were asked for.
	int32 Succeeded = 0;
	int32 Failed = 0;
	int32 Idx = 0;
	TArray<TSharedPtr<FJsonValue>> ReverseRenames;
	// Two entries naming the same source collapse onto one asset, so a reverse
	// list built without this would carry a second entry whose source no
	// longer exists and which comes back not_found.
	TSet<FString> ReverseSeen;
	for (int32 i = 0; i < PerItem.Num(); ++i)
	{
		TSharedPtr<FJsonObject> Rec = PerItem[i]->AsObject();
		if (!Rec.IsValid() || Rec->HasField(TEXT("status"))) continue;

		const FAssetRenameData& Data = BatchRenames[Idx++];
		// A rename is considered to have succeeded if the asset now lives
		// at the destination. When bOk==false, some entries may still have
		// landed - check per-item.
		const FString DestFullPath = FString::Printf(TEXT("%s/%s.%s"),
			*Data.NewPackagePath, *Data.NewName, *Data.NewName);
		if (UEditorAssetLibrary::DoesAssetExist(DestFullPath))
		{
			Rec->SetStringField(TEXT("status"), TEXT("renamed"));
			Succeeded++;

			if (!ReverseSeen.Contains(DestFullPath))
			{
				ReverseSeen.Add(DestFullPath);
				FString SourcePath;
				Rec->TryGetStringField(TEXT("sourcePath"), SourcePath);
				const FMCPAssetPathForms SourceForms = MCPAssetPathForms(SourcePath);
				TSharedPtr<FJsonObject> Reverse = MakeShared<FJsonObject>();
				Reverse->SetStringField(TEXT("sourcePath"), DestFullPath);
				Reverse->SetStringField(TEXT("newPackagePath"), FPaths::GetPath(SourceForms.PackagePath));
				Reverse->SetStringField(TEXT("newName"), SourceForms.AssetName);
				ReverseRenames.Add(MakeShared<FJsonValueObject>(Reverse));
			}
		}
		else
		{
			Rec->SetStringField(TEXT("status"), TEXT("failed"));
			Failed++;
		}
	}

	// #908: RenameAssets runs one redirector fix-up pass, and a referencer that
	// is not loaded is invisible to it, so a stub is left at the old path with
	// nothing in the response saying so. 29 renames left 19 of them, and the
	// first sign of it was a later search finding redirectors nobody expected.
	IAssetRegistry& RenameRegistry =
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	int32 RedirectorsLeft = 0;
	TArray<TSharedPtr<FJsonValue>> RedirectorPackages;
	for (const TSharedPtr<FJsonValue>& Value : PerItem)
	{
		TSharedPtr<FJsonObject> Rec = Value.IsValid() ? Value->AsObject() : nullptr;
		if (!Rec.IsValid()) continue;
		FString Status;
		Rec->TryGetStringField(TEXT("status"), Status);
		if (Status != TEXT("renamed")) continue;

		FString SourcePath;
		Rec->TryGetStringField(TEXT("sourcePath"), SourcePath);
		const FMCPAssetPathForms SourceForms = MCPAssetPathForms(SourcePath);

		bool bRedirectorLeft = false;
		TArray<FAssetData> AtOldPath;
		RenameRegistry.GetAssetsByPackageName(FName(*SourceForms.PackagePath), AtOldPath);
		for (const FAssetData& Data : AtOldPath)
		{
			if (Data.IsRedirector()) { bRedirectorLeft = true; break; }
		}
		// The registry can lag a rename that just happened, so an in-memory
		// redirector counts too rather than reading as a clean result.
		if (!bRedirectorLeft && FindObject<UObjectRedirector>(nullptr, *SourceForms.ObjectPath))
		{
			bRedirectorLeft = true;
		}

		Rec->SetBoolField(TEXT("redirectorLeft"), bRedirectorLeft);
		if (bRedirectorLeft)
		{
			++RedirectorsLeft;
			RedirectorPackages.Add(MakeShared<FJsonValueString>(SourceForms.PackagePath));
		}
	}

	auto Result = MCPSuccess();
	if (Succeeded > 0) MCPSetUpdated(Result);
	Result->SetBoolField(TEXT("success"), bOk);
	Result->SetNumberField(TEXT("renamed"), Succeeded);
	Result->SetNumberField(TEXT("failed"), Failed);
	Result->SetNumberField(TEXT("skipped"), Skipped);
	Result->SetNumberField(TEXT("total"), PerItem.Num());
	Result->SetArrayField(TEXT("results"), PerItem);
	Result->SetNumberField(TEXT("redirectorsLeft"), RedirectorsLeft);
	Result->SetNumberField(TEXT("redirectorsRemoved"), FMath::Max(0, Succeeded - RedirectorsLeft));
	Result->SetArrayField(TEXT("redirectorPackages"), RedirectorPackages);
	if (RedirectorsLeft > 0)
	{
		Result->SetStringField(TEXT("note"), FString::Printf(
			TEXT("%d of %d renamed assets left an ObjectRedirector at the old path, still pointed at by packages this rename did not load. ")
			TEXT("Pass redirectorPackages to asset(fixup_redirectors) to load exactly those referencers, rewrite them, and delete the stubs that come out unreferenced."),
			RedirectorsLeft, Succeeded));
	}

	if (ReverseRenames.Num() > 0)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetArrayField(TEXT("renames"), ReverseRenames);
		MCPSetRollback(Result, TEXT("bulk_rename_assets"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), true);
		Result->SetBoolField(TEXT("rollbackVerified"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("UNVERIFIED. The inverse renames every asset that landed back to the package path and name it came from, and ")
			TEXT("redirectorsLeft on this result says how many of those old paths this call left an ObjectRedirector standing at. ")
			TEXT("Whether IAssetTools::RenameAssets will rename over a destination package occupied by such a redirector is not ")
			TEXT("stated in the shipped IAssetTools.h and FAssetRenameManager is not distributed, so it has not been established ")
			TEXT("here. If it refuses, this rollback fails for the entries whose old path still carries a stub. Redirectors are ")
			TEXT("not undone in any case: the stubs at the old paths stay, and the reverse rename leaves its own at the new paths. ")
			TEXT("Run asset(fixup_redirectors) before a rollback to clear the old stubs, and again after it."));
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), TEXT("No rename landed, so there is nothing to undo."));
	}
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAssetHandlers::CreateDataAsset(const TSharedPtr<FJsonObject>& Params)
{
	FString Name;
	if (auto Err = RequireString(Params, TEXT("name"), Name)) return Err;
	FString PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game"));
	FString ClassName;
	if (auto Err = RequireString(Params, TEXT("className"), ClassName)) return Err;
	// Every parameter is read before anything can fail (#1057).
	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));
	const TSharedPtr<FJsonObject>* PropsObj = nullptr;
	const bool bHasProps = TryGetObjectParam(Params, TEXT("properties"), PropsObj);

	// #823: shared resolution, so the prefixed C++ spelling ("UMyConfig",
	// "/Script/MyGame.UMyConfig") resolves to the class UE registered as
	// "MyConfig" instead of reporting the class missing.
	UClass* DataClass = MCPResolveClass(ClassName);
	if (auto Err = MCPCheckClassUsable(ClassName, DataClass, UDataAsset::StaticClass())) return Err;

	const FString FullPath = FString::Printf(TEXT("%s/%s.%s"), *PackagePath, *Name, *Name);

	auto Created = MCPCreateAssetIdempotent<UObject>(Name, PackagePath, OnConflict, TEXT("DataAsset"), DataClass, nullptr);
	if (Created.EarlyReturn) return Created.EarlyReturn;
	UObject* NewAsset = Created.Asset;

	// Optional properties object - use recursive JSON-to-property setter so that
	// TArray<FStruct> with nested UObject refs, FGameplayTag, etc. all work (#196, #199).
	int32 SetCount = 0;
	TArray<FString> PropErrors;
	if (bHasProps && PropsObj && (*PropsObj).IsValid())
	{
		for (const auto& Pair : (*PropsObj)->Values)
		{
			FProperty* Prop = DataClass->FindPropertyByName(FName(*Pair.Key));
			if (!Prop)
			{
				PropErrors.Add(FString::Printf(TEXT("Property not found: %s"), *Pair.Key));
				continue;
			}
			void* Addr = Prop->ContainerPtrToValuePtr<void>(NewAsset);
			FString SetErr;
			if (MCPJsonProperty::SetJsonOnProperty(Prop, Addr, Pair.Value, SetErr))
			{
				SetCount++;
			}
			else
			{
				PropErrors.Add(FString::Printf(TEXT("Failed to set %s: %s"), *Pair.Key, *SetErr));
			}
		}
	}

	FString SaveReason;
	const bool bSaved = SaveAssetPackageChecked(NewAsset, SaveReason);

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("assetPath"), FullPath);
	Result->SetStringField(TEXT("name"), Name);
	Result->SetStringField(TEXT("className"), DataClass->GetName());
	Result->SetNumberField(TEXT("propertiesSet"), SetCount);
	if (PropErrors.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> Errs;
		for (const FString& E : PropErrors) Errs.Add(MakeShared<FJsonValueString>(E));
		Result->SetArrayField(TEXT("propertyErrors"), Errs);
	}
	MCPNoteSaveOutcome(Result, FullPath, bSaved, SaveReason);

	// Rollback: delete the newly created asset
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), FullPath);
	MCPSetRollback(Result, TEXT("delete_asset"), Payload);

	return MCPResult(Result);
}

// #726: create an asset of any concrete UObject class. create_data_asset only
// accepts UDataAsset subclasses, so "settings-object" classes (UPhysicalMaterial
// subclasses, curves, etc.) had no native route and required execute_python with
// a hand-picked UFactory. This resolves the class, creates the asset (IAssetTools
// CreateAsset with a null factory NewObjects the exact class), applies optional
// properties, and saves.
TSharedPtr<FJsonValue> FAssetHandlers::CreateAssetByClass(const TSharedPtr<FJsonObject>& Params)
{
	FString Name;
	if (auto Err = RequireString(Params, TEXT("name"), Name)) return Err;
	FString PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game"));
	FString ClassName;
	if (auto Err = RequireString(Params, TEXT("className"), ClassName)) return Err;
	// Every parameter is read before anything can fail (#1057).
	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));
	const TSharedPtr<FJsonObject>* PropsObj = nullptr;
	const bool bHasProps = TryGetObjectParam(Params, TEXT("properties"), PropsObj);

	// #823: shared resolution - same as create_data_asset, prefix tolerant.
	UClass* AssetClass = MCPResolveClass(ClassName);
	// Guard classes that cannot be standalone assets or need a specialized flow.
	if (auto Err = MCPCheckClassUsable(ClassName, AssetClass)) return Err;
	if (AssetClass->IsChildOf(AActor::StaticClass()) || AssetClass->IsChildOf(UActorComponent::StaticClass()))
	{
		return MCPClassUnusableError(ClassName, AssetClass, TEXT("not_an_asset"),
			TEXT("it is an actor or component class, not an asset. Use level(place_actor) or level(add_component)."));
	}

	const FString FullPath = FString::Printf(TEXT("%s/%s.%s"), *PackagePath, *Name, *Name);

	auto Created = MCPCreateAssetIdempotent<UObject>(Name, PackagePath, OnConflict, AssetClass->GetName(), AssetClass, nullptr);
	if (Created.EarlyReturn) return Created.EarlyReturn;
	UObject* NewAsset = Created.Asset;

	// Optional properties (recursive JSON-to-property setter), mirroring create_data_asset.
	int32 SetCount = 0;
	TArray<FString> PropErrors;
	if (bHasProps && PropsObj && (*PropsObj).IsValid())
	{
		for (const auto& Pair : (*PropsObj)->Values)
		{
			FProperty* Prop = AssetClass->FindPropertyByName(FName(*Pair.Key));
			if (!Prop)
			{
				PropErrors.Add(FString::Printf(TEXT("Property not found: %s"), *Pair.Key));
				continue;
			}
			void* Addr = Prop->ContainerPtrToValuePtr<void>(NewAsset);
			FString SetErr;
			if (MCPJsonProperty::SetJsonOnProperty(Prop, Addr, Pair.Value, SetErr))
			{
				SetCount++;
			}
			else
			{
				PropErrors.Add(FString::Printf(TEXT("Failed to set %s: %s"), *Pair.Key, *SetErr));
			}
		}
	}

	FString SaveReason;
	const bool bSaved = SaveAssetPackageChecked(NewAsset, SaveReason);

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("assetPath"), FullPath);
	Result->SetStringField(TEXT("name"), Name);
	Result->SetStringField(TEXT("className"), AssetClass->GetName());
	Result->SetNumberField(TEXT("propertiesSet"), SetCount);
	if (PropErrors.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> Errs;
		for (const FString& E : PropErrors) Errs.Add(MakeShared<FJsonValueString>(E));
		Result->SetArrayField(TEXT("propertyErrors"), Errs);
	}
	MCPNoteSaveOutcome(Result, FullPath, bSaved, SaveReason);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), FullPath);
	MCPSetRollback(Result, TEXT("delete_asset"), Payload);

	return MCPResult(Result);
}

namespace
{
	// #768: on-disk evidence for a save. A boolean return is not enough - the
	// reported failure was save actions returning success while the .uasset was
	// never touched, only surfacing after an editor restart. Reporting the file
	// path, size and mtime lets a caller verify instead of trusting the flag.
	void DescribeOnDisk(const TSharedPtr<FJsonObject>& Out, const FString& PackageName)
	{
		FString Filename;
		if (!FPackageName::TryConvertLongPackageNameToFilename(PackageName, Filename))
		{
			return;
		}
		// A package is either an asset or a map; try both extensions.
		const FString AssetFile = Filename + FPackageName::GetAssetPackageExtension();
		const FString MapFile = Filename + FPackageName::GetMapPackageExtension();
		IFileManager& FM = IFileManager::Get();
		const FString Resolved = FM.FileExists(*AssetFile) ? AssetFile
			: (FM.FileExists(*MapFile) ? MapFile : FString());
		Out->SetBoolField(TEXT("existsOnDisk"), !Resolved.IsEmpty());
		if (!Resolved.IsEmpty())
		{
			Out->SetStringField(TEXT("file"), Resolved);
			Out->SetNumberField(TEXT("fileSize"), (double)FM.FileSize(*Resolved));
			Out->SetStringField(TEXT("modifiedUtc"), FM.GetTimeStamp(*Resolved).ToIso8601());
		}
	}

	/** asset(save, assetPaths): write exactly the packages named, and nothing
	 *  else. Every entry is resolved before anything is written, and an entry
	 *  that names nothing in memory refuses the whole call, because a partial
	 *  save of a list the caller got wrong is not what they asked for either. */
	TSharedPtr<FJsonValue> MCPSaveNamedPackages(const TArray<TSharedPtr<FJsonValue>>& PathValues, bool bForce)
	{
		TArray<UPackage*> Packages;
		TArray<TSharedPtr<FJsonObject>> Rows;
		TArray<TSharedPtr<FJsonValue>> Refused;
		for (const TSharedPtr<FJsonValue>& Value : PathValues)
		{
			FString Path;
			if (Value.IsValid()) Value->TryGetString(Path);
			Path.TrimStartAndEndInline();

			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("path"), Path);
			FString Reason;
			UPackage* Package = nullptr;
			if (!Path.StartsWith(TEXT("/")))
			{
				Reason = TEXT("not a package or object path; every entry must be a string starting with '/'");
			}
			else
			{
				// Found, never loaded: a package that is not in memory holds no
				// unsaved edit. The object's own package is what an external
				// (one-file-per-actor) actor saves to, so naming the actor names
				// its package and naming the map does not.
				const FString PackageName = FPackageName::ObjectPathToPackageName(Path);
				UObject* Found = FindObject<UObject>(nullptr, *Path);
				// A missing object must not silently select its containing package.
				Package = Found ? Found->GetPackage()
					: (Path == PackageName ? FindPackage(nullptr, *PackageName) : nullptr);
				if (!Package)
				{
					Reason = Path != PackageName
						? TEXT("no loaded object at this path; name an existing loaded object or its package path")
						: FPackageName::DoesPackageExist(PackageName)
						? TEXT("not loaded, so it has no unsaved changes; asset(save, assetPath, force=true) loads and rewrites one package")
						: TEXT("no asset or package at this path");
				}
				else
				{
					MCPPackageWriteBlocked(Package, Reason);
				}
			}
			if (!Reason.IsEmpty())
			{
				Row->SetStringField(TEXT("status"), TEXT("refused"));
				Row->SetStringField(TEXT("reason"), Reason);
				Refused.Add(MakeShared<FJsonValueObject>(Row));
				continue;
			}
			// Two object paths in one package are one save.
			if (Packages.Contains(Package)) continue;
			Row->SetStringField(TEXT("package"), Package->GetName());
			Packages.Add(Package);
			Rows.Add(Row);
		}

		if (Refused.Num() > 0)
		{
			auto Result = MCPSuccess();
			Result->SetBoolField(TEXT("success"), false);
			Result->SetStringField(TEXT("error"), FString::Printf(
				TEXT("%d of %d assetPaths cannot be saved, so nothing was written. The first: '%s' - %s"),
				Refused.Num(), PathValues.Num(),
				*Refused[0]->AsObject()->GetStringField(TEXT("path")),
				*Refused[0]->AsObject()->GetStringField(TEXT("reason"))));
			Result->SetArrayField(TEXT("refused"), Refused);
			return MCPResult(Result);
		}

		// The dirty flag and the file's timestamp are read before the save,
		// because afterwards a clean package cannot tell "written" from "skipped".
		TArray<UPackage*> ToSave;
		TArray<FDateTime> StampBefore;
		for (int32 i = 0; i < Packages.Num(); ++i)
		{
			const bool bWasDirty = Packages[i]->IsDirty();
			Rows[i]->SetBoolField(TEXT("wasDirty"), bWasDirty);
			FString FileName;
			ResolvePackageFileName(Packages[i], FileName);
			StampBefore.Add(FileName.IsEmpty() ? FDateTime::MinValue() : IFileManager::Get().GetTimeStamp(*FileName));
			if (bWasDirty || bForce) ToSave.Add(Packages[i]);
		}

		FMCPSaveDiagnostics SaveDiagnostics;
		// One package per call, so the engine's own success flag is per package.
		// File mtimes are whole seconds, which cannot prove a same-second rewrite.
		TMap<UPackage*, bool> SaveReported;
		for (UPackage* Package : ToSave)
		{
			SaveReported.Add(Package, UEditorLoadingAndSavingUtils::SavePackages({ Package }, /*bOnlyDirty=*/false));
		}

		TArray<TSharedPtr<FJsonValue>> Results;
		int32 SavedCount = 0, NotDirtyCount = 0, FailedCount = 0;
		FString FirstFailure;
		for (int32 i = 0; i < Packages.Num(); ++i)
		{
			UPackage* Package = Packages[i];
			const TSharedPtr<FJsonObject>& Row = Rows[i];
			if (!ToSave.Contains(Package))
			{
				Row->SetStringField(TEXT("status"), TEXT("notDirty"));
				Row->SetStringField(TEXT("reason"), TEXT("no unsaved changes; pass force=true to write it anyway"));
				++NotDirtyCount;
			}
			else
			{
				FString FileName;
				ResolvePackageFileName(Package, FileName);
				const FDateTime StampAfter = FileName.IsEmpty() ? FDateTime::MinValue() : IFileManager::Get().GetTimeStamp(*FileName);
				const bool bFileExists = StampAfter != FDateTime::MinValue();
				const bool bWritten = bFileExists
					&& ((SaveReported.FindRef(Package) && !Package->IsDirty())
						|| (Row->GetBoolField(TEXT("wasDirty")) && !Package->IsDirty())
						|| StampAfter != StampBefore[i]);
				Row->SetBoolField(TEXT("stillDirty"), Package->IsDirty());
				if (bWritten)
				{
					Row->SetStringField(TEXT("status"), TEXT("saved"));
					++SavedCount;
				}
				else
				{
					Row->SetStringField(TEXT("status"), TEXT("failed"));
					const FString EngineReason = SaveDiagnostics.GetReason();
					Row->SetStringField(TEXT("reason"), EngineReason.IsEmpty()
						? FString(TEXT("the file on disk was not rewritten"))
						: EngineReason);
					if (FirstFailure.IsEmpty()) FirstFailure = FString::Printf(TEXT("%s: %s"), *Package->GetName(), *Row->GetStringField(TEXT("reason")));
					++FailedCount;
				}
			}
			DescribeOnDisk(Row, Package->GetName());
			Results.Add(MakeShared<FJsonValueObject>(Row));
		}

		auto Result = MCPSuccess();
		Result->SetBoolField(TEXT("force"), bForce);
		Result->SetArrayField(TEXT("results"), Results);
		Result->SetNumberField(TEXT("savedCount"), SavedCount);
		Result->SetNumberField(TEXT("notDirtyCount"), NotDirtyCount);
		Result->SetNumberField(TEXT("failedCount"), FailedCount);
		if (SavedCount > 0)
		{
			MCPSetUpdated(Result);
		}
		else
		{
			Result->SetBoolField(TEXT("updated"), false);
			Result->SetBoolField(TEXT("unchanged"), true);
		}
		if (FailedCount > 0)
		{
			Result->SetBoolField(TEXT("success"), false);
			Result->SetStringField(TEXT("error"), FString::Printf(
				TEXT("%d of %d packages did not reach disk. The first: %s"), FailedCount, ToSave.Num(), *FirstFailure));
			MCPAttachSaveDiagnostics(Result, SaveDiagnostics);
		}
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("A save overwrites the files on disk with what is in memory. The previous file contents are gone and the ")
			TEXT("bridge holds no copy, so there is no un-save. There is no inverse action."));
		return MCPResult(Result);
	}
}

TSharedPtr<FJsonValue> FAssetHandlers::SaveNamedPackages(const TArray<TSharedPtr<FJsonValue>>& PathValues)
{
	return MCPSaveNamedPackages(PathValues, /*bForce=*/false);
}

TSharedPtr<FJsonValue> FAssetHandlers::SaveAsset(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	const bool bHasAssetPath = TryGetStringParam(Params, TEXT("assetPath"), AssetPath);
	// #768: force=true saves regardless of the dirty flag. Several reports
	// hit edits that never marked their package dirty (OFPA level actors,
	// property writes through some subsystems), so a dirty-only save
	// skipped them and still returned success.
	const bool bForce = OptionalBool(Params, TEXT("force"), false);
	// assetPaths saves exactly the packages it names. Before it was a
	// parameter, a seven-path call fell through to the save-everything branch
	// below and wrote every dirty package, World Partition actors included.
	if (HasParam(Params, TEXT("assetPaths")))
	{
		if (HasParam(Params, TEXT("assetPath")))
		{
			return MCPError(TEXT("Specify only one of assetPaths or assetPath. Nothing was saved."));
		}
		const TArray<TSharedPtr<FJsonValue>>* PathValues = nullptr;
		if (!TryGetArrayParam(Params, TEXT("assetPaths"), PathValues) || !PathValues || PathValues->Num() == 0)
		{
			return MCPError(TEXT("assetPaths must be a non-empty array of asset, object or package paths. Nothing was saved."));
		}
		return MCPSaveNamedPackages(*PathValues, bForce);
	}
	if (bHasAssetPath && !AssetPath.IsEmpty() && AssetPath != TEXT("all"))
	{
		auto Result = MCPSuccess();
		Result->SetStringField(TEXT("path"), AssetPath);
		Result->SetBoolField(TEXT("force"), bForce);

		// The dirty flag is the only honest answer to "did this call change
		// anything", and it has to be read before the save, because afterwards
		// every package is clean and a save that wrote nothing is
		// indistinguishable from one that flushed an edit.
		UObject* PreSaveAsset = MCPLoadAssetObject(AssetPath);
		if (!PreSaveAsset)
		{
			return MCPAssetNotFoundError(AssetPath);
		}
		// A read-only or protected package is refused before the editor is
		// asked to write it (#932).
		if (auto Blocked = MCPAssetWriteBlockedError(PreSaveAsset, AssetPath, TEXT("save this asset"))) return Blocked;
		UPackage* PreSavePackage = PreSaveAsset->GetOutermost();
		const bool bWasDirty = PreSavePackage && PreSavePackage->IsDirty();
		Result->SetBoolField(TEXT("wasDirty"), bWasDirty);

		bool bSuccess = false;
		FMCPSaveDiagnostics SaveDiagnostics;
		if (bForce)
		{
			UObject* Asset = LoadAssetByPath<UObject>(AssetPath);
			if (!Asset)
			{
				return MCPAssetNotFoundError(AssetPath);
			}
			UPackage* Package = Asset->GetOutermost();
			if (!Package)
			{
				return MCPError(FString::Printf(TEXT("Asset has no package: %s"), *AssetPath));
			}
			TArray<UPackage*> Packages{ Package };
			bSuccess = UEditorLoadingAndSavingUtils::SavePackages(Packages, /*bOnlyDirty=*/false);
			Result->SetStringField(TEXT("package"), Package->GetName());
			DescribeOnDisk(Result, Package->GetName());
		}
		else if (GEditor && GEditor->PlayWorld && PreSavePackage)
		{
			// UEditorAssetLibrary::SaveAsset refuses every call while Play In Editor runs and only says so in
			// the log. An asset package saves through the editor's own path; a map does not save during PIE,
			// and the caller is told that instead of a bare false (#1232).
			Result->SetBoolField(TEXT("playInEditorActive"), true);
			Result->SetStringField(TEXT("package"), PreSavePackage->GetName());
			if (PreSavePackage->ContainsMap())
			{
				Result->SetBoolField(TEXT("success"), false);
				Result->SetStringField(TEXT("reason"), TEXT("play_in_editor_active"));
				Result->SetStringField(TEXT("error"), FString::Printf(
					TEXT("'%s' is a map, and the editor does not save a map while Play In Editor runs. Stop PIE with editor(action=\"play_in_editor\", pieAction=\"stop\"), then save again."),
					*PreSavePackage->GetName()));
				Result->SetBoolField(TEXT("rollbackPossible"), false);
				return MCPResult(Result);
			}
			TArray<UPackage*> Packages{ PreSavePackage };
			bSuccess = UEditorLoadingAndSavingUtils::SavePackages(Packages, /*bOnlyDirty=*/false);
			Result->SetBoolField(TEXT("stillDirty"), PreSavePackage->IsDirty());
			DescribeOnDisk(Result, PreSavePackage->GetName());
			if (!bSuccess)
			{
				Result->SetStringField(TEXT("reason"), TEXT("play_in_editor_active"));
				Result->SetStringField(TEXT("error"), FString::Printf(
					TEXT("The editor did not save '%s' while Play In Editor runs. Stop PIE with editor(action=\"play_in_editor\", pieAction=\"stop\"), then save again."),
					*PreSavePackage->GetName()));
			}
		}
		else
		{
			bSuccess = UEditorAssetLibrary::SaveAsset(AssetPath);
			if (UObject* Asset = MCPLoadAssetObject(AssetPath))
			{
				if (UPackage* Package = Asset->GetOutermost())
				{
					Result->SetStringField(TEXT("package"), Package->GetName());
					Result->SetBoolField(TEXT("stillDirty"), Package->IsDirty());
					DescribeOnDisk(Result, Package->GetName());
				}
			}
		}
		Result->SetBoolField(TEXT("success"), bSuccess);
		if (!bSuccess)
		{
			// The engine's own sentence, and for an illegal reference the object
			// and property that hold it (#1120).
			MCPAttachSaveDiagnostics(Result, SaveDiagnostics);
			const FString EngineReason = SaveDiagnostics.GetReason();
			if (!EngineReason.IsEmpty()) Result->SetStringField(TEXT("error"), EngineReason);
		}

		// A clean package had nothing to flush. Without force the save was a
		// no-op and says so; with force the file was rewritten anyway, which is
		// a write to disk even though no edit was pending, so it does not claim
		// to have changed nothing.
		if (bWasDirty)
		{
			MCPSetUpdated(Result);
		}
		else if (bForce && bSuccess)
		{
			MCPSetUpdated(Result);
			Result->SetStringField(TEXT("note"),
				TEXT("The package was not dirty. force=true rewrote the file on disk anyway; without it this call would have written nothing."));
		}
		else
		{
			Result->SetBoolField(TEXT("updated"), false);
			Result->SetBoolField(TEXT("unchanged"), true);
			if (bSuccess)
			{
				// Only when the save itself reported success. A failed save
				// wrote nothing either, and telling that caller the package was
				// simply clean would hide the failure behind a no-op.
				Result->SetStringField(TEXT("note"),
					TEXT("The package was not dirty, so nothing was written. Pass force=true to write it regardless."));
			}
		}

		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("A save overwrites the file on disk with what is in memory. The previous file contents are gone and the ")
			TEXT("bridge holds no copy, so there is no un-save. There is no inverse action."));
		return MCPResult(Result);
	}
	else
	{
		// No assetPath: this is the save-everything branch. 'force' has no
		// meaning here (SaveDirectory is dirty-only), so say so rather than
		// accepting a flag that silently does nothing.
		if (bForce)
		{
			return MCPError(TEXT("'force' requires an assetPath - it forces one package to disk. To flush everything, use asset(save_all_dirty), which reports exactly which packages were written."));
		}
		if (auto Refused = MCPRefuseSweepWithUnknownParams(Params, { TEXT("assetPath"), TEXT("force") }, TEXT("asset(save) with no assetPath"))) return Refused;
		// Counted before the sweep for the same reason as the single-asset
		// branch: SaveDirectory is dirty-only, so with nothing dirty it writes
		// nothing, and afterwards there is no way to tell that from a sweep
		// that flushed a hundred packages.
		TArray<UPackage*> DirtyBefore;
		FEditorFileUtils::GetDirtyContentPackages(DirtyBefore);
		FEditorFileUtils::GetDirtyWorldPackages(DirtyBefore);
		int32 DirtyUnderGame = 0;
		for (UPackage* Package : DirtyBefore)
		{
			if (Package && Package->IsDirty() && Package->GetName().StartsWith(TEXT("/Game/")))
			{
				++DirtyUnderGame;
			}
		}

		UEditorAssetLibrary::SaveDirectory(TEXT("/Game"));
		auto Result = MCPSuccess();
		Result->SetBoolField(TEXT("success"), true);
		Result->SetStringField(TEXT("message"), TEXT("All modified assets under /Game saved (dirty only). Use save_all_dirty for a per-package report."));
		Result->SetNumberField(TEXT("dirtyPackagesBefore"), DirtyUnderGame);
		if (DirtyUnderGame > 0)
		{
			MCPSetUpdated(Result);
		}
		else
		{
			Result->SetBoolField(TEXT("updated"), false);
			Result->SetBoolField(TEXT("unchanged"), true);
		}
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("A save overwrites the files on disk with what is in memory. The previous file contents are gone and the ")
			TEXT("bridge holds no copy, so there is no un-save. There is no inverse action."));
		return MCPResult(Result);
	}
}

TSharedPtr<FJsonValue> FAssetHandlers::SaveAllDirty(const TSharedPtr<FJsonObject>& Params)
{
	const bool bSaveMapPackages = OptionalBool(Params, TEXT("saveMapPackages"), true);
	const bool bSaveContentPackages = OptionalBool(Params, TEXT("saveContentPackages"), true);
	if (auto Refused = MCPRefuseSweepWithUnknownParams(Params, { TEXT("saveMapPackages"), TEXT("saveContentPackages") }, TEXT("asset(save_all_dirty)"))) return Refused;

	// #768: capture what was dirty BEFORE saving, so the response can name the
	// packages this call was responsible for and report whether each one
	// actually reached disk. 'savedAll' on its own was reported as true while
	// packages were silently never written.
	TArray<UPackage*> DirtyBefore;
	if (bSaveContentPackages) FEditorFileUtils::GetDirtyContentPackages(DirtyBefore);
	if (bSaveMapPackages) FEditorFileUtils::GetDirtyWorldPackages(DirtyBefore);
	// A /Temp/ or /Memory/ package (an untitled map and its external actors)
	// has no file to write, and the engine's sweep opens a modal Save As for
	// it. The bridge never prompts, so those are reported and left alone.
	TArray<FString> TargetNames;
	TArray<UPackage*> ToSave;
	TArray<FString> Skipped;
	for (UPackage* Package : DirtyBefore)
	{
		if (!Package || !Package->IsDirty()) continue;
		const FString Name = Package->GetName();
		if (FPackageName::IsTempPackage(Name) || FPackageName::IsMemoryPackage(Name))
		{
			Skipped.AddUnique(Name);
			continue;
		}
		if (!TargetNames.Contains(Name))
		{
			TargetNames.Add(Name);
			ToSave.Add(Package);
		}
	}

	FMCPSaveDiagnostics SaveDiagnostics;
	const bool bOk = ToSave.Num() == 0 || UEditorLoadingAndSavingUtils::SavePackages(ToSave, /*bOnlyDirty*/ true);

	TArray<TSharedPtr<FJsonValue>> Written;
	TArray<TSharedPtr<FJsonValue>> StillDirty;
	for (const FString& Name : TargetNames)
	{
		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("package"), Name);
		UPackage* Package = FindPackage(nullptr, *Name);
		const bool bDirty = Package && Package->IsDirty();
		Entry->SetBoolField(TEXT("stillDirty"), bDirty);
		DescribeOnDisk(Entry, Name);
		if (bDirty) StillDirty.Add(MakeShared<FJsonValueObject>(Entry));
		else        Written.Add(MakeShared<FJsonValueObject>(Entry));
	}

	auto Result = MCPSuccess();
	Result->SetBoolField(TEXT("saveMapPackages"), bSaveMapPackages);
	Result->SetBoolField(TEXT("saveContentPackages"), bSaveContentPackages);
	Result->SetBoolField(TEXT("savedAll"), bOk && StillDirty.Num() == 0);
	Result->SetNumberField(TEXT("attempted"), TargetNames.Num());
	Result->SetArrayField(TEXT("saved"), Written);
	Result->SetArrayField(TEXT("stillDirty"), StillDirty);
	TArray<TSharedPtr<FJsonValue>> SkippedJson;
	for (const FString& Name : Skipped) SkippedJson.Add(MakeShared<FJsonValueString>(Name));
	Result->SetArrayField(TEXT("skippedUnsaveable"), SkippedJson);
	// Keyed off what reached disk, not off what was dirty going in: a run where
	// every package failed to write attempted work and changed nothing.
	Result->SetBoolField(TEXT("unchanged"), Written.Num() == 0);
	if (StillDirty.Num() > 0)
	{
		Result->SetStringField(TEXT("note"), TEXT("Some packages are still dirty after the save. Retry those with asset(save, path=..., force=true)."));
		MCPAttachSaveDiagnostics(Result, SaveDiagnostics);
	}
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("A save overwrites the files on disk with what is in memory. The previous file contents are gone and the ")
		TEXT("bridge holds no copy, so there is no un-save. There is no inverse action."));
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAssetHandlers::ListTextures(const TSharedPtr<FJsonObject>& Params)
{
	FString Directory = OptionalString(Params, TEXT("directory"), TEXT("/Game/"));

	// T3: paged. This stopped at 50 textures and reported a count of 50, so a
	// project with 4000 of them looked identical to one with 50. `maxResults`
	// is mapped onto `limit` on the TypeScript side, so the old spelling still
	// sizes a page.
	MCPPagination::FPageRequest Page;
	if (auto Err = MCPPagination::ReadPageRequest(
			Params,
			FString::Printf(TEXT("list_textures|directory=%s"), *Directory),
			/*DefaultLimit*/ 50, /*MaxLimit*/ 2000, Page))
	{
		return Err;
	}

	FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();

	TArray<FAssetData> AssetDataList;
	AssetRegistry.GetAssetsByClass(FTopLevelAssetPath(TEXT("/Script/Engine"), TEXT("Texture2D")), AssetDataList, true);

	TArray<MCPPagination::FPageRow> Rows;
	for (const FAssetData& AssetData : AssetDataList)
	{
		FString AssetPath = AssetData.GetObjectPathString();
		if (!AssetPath.StartsWith(Directory)) continue;

		TSharedPtr<FJsonObject> TexObj = MakeShared<FJsonObject>();
		TexObj->SetStringField(TEXT("name"), AssetData.AssetName.ToString());
		TexObj->SetStringField(TEXT("path"), AssetPath);
		// The object path is the anchor: unique across the project and the same
		// string on the next enumeration.
		Rows.Add({ AssetPath, MakeShared<FJsonValueObject>(TexObj) });
	}

	// The asset registry does not promise an enumeration order, so the list is
	// sorted before paging. A cursor over an unordered enumeration is not
	// resumable: the anchor would move every call.
	Rows.Sort([](const MCPPagination::FPageRow& A, const MCPPagination::FPageRow& B)
		{ return A.Id < B.Id; });

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("directory"), Directory);
	MCPPagination::EmitPage(Page, Rows, TEXT("textures"), Result);
	return MCPResult(Result);
}
TSharedPtr<FJsonValue> FAssetHandlers::ReloadPackage(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	TSharedPtr<FJsonValue> LoadError;
	UObject* Asset = MCPRequireAssetObject(AssetPath, LoadError);
	if (!Asset) return LoadError;

	UPackage* Package = Asset->GetOutermost();
	if (!Package)
	{
		return MCPError(TEXT("Could not get asset package"));
	}

	// Unload and reload the package
	FString PackageName = Package->GetName();
	FString PackageFileName;
	bool bSuccess = false;
	// Whether the reload machinery ran at all. Everything below sits inside
	// this branch, so when the package is not on disk nothing is reset,
	// collected or re-read and the call genuinely changed nothing.
	bool bReloadRan = false;
	if (FPackageName::DoesPackageExist(PackageName, &PackageFileName))
	{
		bReloadRan = true;

		// Reset loaders so we can reload
		ResetLoaders(Package);

		// Force garbage collection to release old references
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

		// Reload
		UObject* Reloaded = MCPLoadAssetObject(AssetPath);
		bSuccess = (Reloaded != nullptr);
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), AssetPath);
	Result->SetStringField(TEXT("packageName"), Package->GetName());
	Result->SetBoolField(TEXT("success"), bSuccess);
	if (!bSuccess)
	{
		Result->SetStringField(TEXT("error"), TEXT("Package reload failed"));
	}
	// Keyed off whether the reload block executed, not off whether it worked.
	// Where it ran, ResetLoaders and a collection have already changed editor
	// state, and a failed re-read left the package WORSE than it found it
	// rather than unchanged. Where the package is not on disk that block is
	// skipped whole and nothing happened, so an unconditional false would have
	// been an inaccurate marker on exactly that path.
	Result->SetBoolField(TEXT("unchanged"), !bReloadRan);
	if (bReloadRan)
	{
		Result->SetStringField(TEXT("idempotencyNote"),
			TEXT("A reload that runs is never a no-op: ResetLoaders and a garbage collection precede the re-read, so replaying ")
			TEXT("this call discards and rebuilds the in-memory package again rather than recognising it has nothing to do."));
	}
	else
	{
		Result->SetStringField(TEXT("idempotencyNote"),
			TEXT("The package is not on disk, so nothing was reset, collected or re-read and this call changed nothing."));
	}
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("A reload throws the in-memory package away and re-reads the file. Whatever was in memory and not on disk is ")
		TEXT("gone, and reloading again re-reads the same file rather than restoring it. There is no inverse action."));

	return MCPResult(Result);
}
TSharedPtr<FJsonValue> FAssetHandlers::GetReferencers(const TSharedPtr<FJsonObject>& Params)
{
	const bool bIncludeDetails = OptionalBool(Params, TEXT("includeDetails"), false);
	const bool bIncludeMeshInfo = OptionalBool(Params, TEXT("includeMeshInfo"), false);
	const int32 MaxDepth = OptionalInt(Params, TEXT("maxDepth"), 2);
	// Every declared parameter is read before anything can refuse (#1057).
	TArray<FString> Packages;
	const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
	const bool bHasArray = TryGetArrayParam(Params, TEXT("packages"), Arr) && Arr;
	FString Single;
	const bool bHasSingle = TryGetStringParam(Params, TEXT("packagePath"), Single);
	if (MaxDepth < 1 || MaxDepth > 8) return MCPError(TEXT("maxDepth must be between 1 and 8"));
	if (bHasArray)
	{
		for (const TSharedPtr<FJsonValue>& V : *Arr)
		{
			FString S; if (V.IsValid() && V->TryGetString(S) && !S.IsEmpty()) Packages.Add(S);
		}
	}
	else if (bHasSingle)
	{
		Packages.Add(Single);
	}
	if (Packages.Num() == 0) return MCPError(TEXT("Supply 'packages' (array) or 'packagePath'"));

	if (Packages.Num() > 500) return MCPError(TEXT("At most 500 packages may be queried"));
	IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();

	TArray<FAssetData> Worlds;
	if (bIncludeDetails) AR.GetAssetsByClass(UWorld::StaticClass()->GetClassPathName(), Worlds, true);
	TMap<FString, FString> MapByExternalFolder;
	for (const FAssetData& World : Worlds)
	{
		const FString Map = World.PackageName.ToString();
		MapByExternalFolder.Add(ULevel::GetExternalActorsPath(Map, FString()) + TEXT("/"), Map);
	}
	auto Details = MakeShared<FJsonObject>();
	TSharedPtr<FJsonObject> ByPkg = MakeShared<FJsonObject>();
	int32 TotalRefs = 0;
	for (const FString& Pkg : Packages)
	{
		TArray<FName> Refs;
		const FString PackageName = FPackageName::ObjectPathToPackageName(FPackageName::ExportTextPathToObjectPath(Pkg));
		AR.GetReferencers(FName(*PackageName), Refs, UE::AssetRegistry::EDependencyCategory::Package);
		Refs.Sort(FNameLexicalLess());
		TArray<TSharedPtr<FJsonValue>> Out;
		for (const FName& R : Refs) Out.Add(MakeShared<FJsonValueString>(R.ToString()));
		ByPkg->SetArrayField(Pkg, Out);
		TotalRefs += Refs.Num();
		if (bIncludeDetails || bIncludeMeshInfo)
		{
			auto Detail = MakeShared<FJsonObject>();
			if (bIncludeDetails)
			{
				TArray<TSharedPtr<FJsonValue>> BlueprintRows, MapRows, UnresolvedExternal;
				TArray<FName> Queue = Refs;
				TArray<int32> Depths;
				Depths.Init(1, Queue.Num());
				TArray<FString> Via;
				Via.Init(PackageName, Queue.Num());
				TSet<FName> Seen;
				Seen.Add(FName(*PackageName));
				bool bTruncated = false;
				for (int32 Index = 0; Index < Queue.Num(); ++Index)
				{
					const FName Ref = Queue[Index];
					if (Seen.Contains(Ref)) continue;
					if (Seen.Num() >= 10000) { bTruncated = true; break; }
					Seen.Add(Ref);
					const FString RefPath = Ref.ToString();
					TArray<FAssetData> Assets;
					AR.GetAssetsByPackageName(Ref, Assets);
					bool bBlueprint = false, bMap = false;
					for (const auto& Data : Assets)
					{
						bBlueprint |= Data.AssetClassPath.GetAssetName().ToString().EndsWith(TEXT("Blueprint"));
						bMap |= Data.AssetClassPath == UWorld::StaticClass()->GetClassPathName();
					}
					auto Row = MakeShared<FJsonObject>();
					Row->SetStringField(TEXT("packagePath"), RefPath);
					Row->SetStringField(TEXT("viaPackage"), Via[Index]);
					Row->SetNumberField(TEXT("depth"), Depths[Index]);
					if (bBlueprint) BlueprintRows.Add(MakeShared<FJsonValueObject>(Row));
					if (bMap)
					{
						Row->SetStringField(TEXT("mapPath"), RefPath);
						MapRows.Add(MakeShared<FJsonValueObject>(Row));
					}
					if (RefPath.Contains(TEXT("/__ExternalActors__/")))
					{
						FString OwningMap;
						for (const auto& Pair : MapByExternalFolder) if (RefPath.StartsWith(Pair.Key)) { OwningMap = Pair.Value; break; }
						if (OwningMap.IsEmpty()) UnresolvedExternal.Add(MakeShared<FJsonValueString>(RefPath));
						else
						{
							Row->SetStringField(TEXT("mapPath"), OwningMap);
							Row->SetStringField(TEXT("externalActorPackage"), RefPath);
							MapRows.Add(MakeShared<FJsonValueObject>(Row));
						}
					}
					if (bBlueprint && Depths[Index] < MaxDepth)
					{
						TArray<FName> Parents;
						AR.GetReferencers(Ref, Parents, UE::AssetRegistry::EDependencyCategory::Package);
						Parents.Sort(FNameLexicalLess());
						const int32 NextDepth = Depths[Index] + 1;
						for (FName Parent : Parents)
						{
							if (Queue.Num() >= 20000) { bTruncated = true; break; }
							Queue.Add(Parent);
							Depths.Add(NextDepth);
							Via.Add(RefPath);
						}
					}
				}
				Detail->SetArrayField(TEXT("blueprints"), BlueprintRows);
				Detail->SetArrayField(TEXT("maps"), MapRows);
				Detail->SetArrayField(TEXT("unresolvedExternalActors"), UnresolvedExternal);
				Detail->SetBoolField(TEXT("truncated"), bTruncated);
				Detail->SetNumberField(TEXT("maxDepth"), MaxDepth);
			}
			if (bIncludeMeshInfo)
			{
				auto MeshParams = MakeShared<FJsonObject>();
				MeshParams->SetStringField(TEXT("assetPath"), PackageName);
				Detail->SetField(TEXT("meshInfo"), GetMeshInfo(MeshParams));
				if (LoadAssetByPath<UStaticMesh>(PackageName)) Detail->SetField(TEXT("collision"), GetMeshCollision(MeshParams));
			}
			Details->SetObjectField(Pkg, Detail);
		}
	}

	auto Result = MCPSuccess();
	Result->SetObjectField(TEXT("referencersByPackage"), ByPkg);
	Result->SetNumberField(TEXT("totalReferencers"), TotalRefs);
	Result->SetNumberField(TEXT("queriedPackages"), Packages.Num());
	if (bIncludeDetails || bIncludeMeshInfo) Result->SetObjectField(TEXT("detailsByPackage"), Details);
	if (bIncludeDetails) Result->SetStringField(TEXT("referenceScope"), TEXT("Saved registry package references, through Blueprint packages up to maxDepth. One shortest route per package; unsaved and runtime-only references are not included."));
	return MCPResult(Result);
}

// ─── #588 asset(get_dependencies) ───────────────────────────────────
// Forward dependency lookup per package: "what packages does this asset
// reference?" Mirrors GetReferencers (#150) but walks the other direction.
// Optional 'hard'/'soft' flags filter by dependency link type; both default
// on, matching GetDependencies' default (all package dependencies).
TSharedPtr<FJsonValue> FAssetHandlers::GetDependencies(const TSharedPtr<FJsonObject>& Params)
{
	TArray<FString> Packages;
	const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
	const bool bHasArray = TryGetArrayParam(Params, TEXT("packages"), Arr) && Arr;
	FString Single;
	const bool bHasSingle = TryGetStringParam(Params, TEXT("packagePath"), Single);
	const bool bHard = OptionalBool(Params, TEXT("hard"), true);
	const bool bSoft = OptionalBool(Params, TEXT("soft"), true);
	if (bHasArray)
	{
		for (const TSharedPtr<FJsonValue>& V : *Arr)
		{
			FString S; if (V.IsValid() && V->TryGetString(S) && !S.IsEmpty()) Packages.Add(S);
		}
	}
	else if (bHasSingle)
	{
		Packages.Add(Single);
	}
	if (Packages.Num() == 0) return MCPError(TEXT("Supply 'packages' (array) or 'packagePath'"));

	using namespace UE::AssetRegistry;
	EDependencyQuery QueryFlags = EDependencyQuery::NoRequirements;
	if (bHard && !bSoft) QueryFlags = EDependencyQuery::Hard;
	else if (bSoft && !bHard) QueryFlags = EDependencyQuery::Soft;
	const FDependencyQuery Query(QueryFlags);

	IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();

	TSharedPtr<FJsonObject> ByPkg = MakeShared<FJsonObject>();
	int32 TotalDeps = 0;
	for (const FString& Pkg : Packages)
	{
		TArray<FName> Deps;
		// An object path (/Game/X/Y.Y) names the same package; the registry keys on the package.
		const FString PackageName = FPackageName::ObjectPathToPackageName(FPackageName::ExportTextPathToObjectPath(Pkg));
		AR.GetDependencies(FName(*PackageName), Deps, EDependencyCategory::Package, Query);
		TArray<TSharedPtr<FJsonValue>> Out;
		for (const FName& D : Deps) Out.Add(MakeShared<FJsonValueString>(D.ToString()));
		ByPkg->SetArrayField(Pkg, Out);
		TotalDeps += Deps.Num();
	}

	auto Result = MCPSuccess();
	Result->SetObjectField(TEXT("dependenciesByPackage"), ByPkg);
	Result->SetNumberField(TEXT("totalDependencies"), TotalDeps);
	Result->SetNumberField(TEXT("queriedPackages"), Packages.Num());
	return MCPResult(Result);
}
// ─── #579 asset(get_primary_asset_ids) ──────────────────────────────
// Enumerate AssetManager-registered FPrimaryAssetIds, optionally filtered to a
// single type, so callers can verify a primary-asset registration without
// Python. Each entry carries the id, type, name, and resolved asset path.
TSharedPtr<FJsonValue> FAssetHandlers::GetPrimaryAssetIds(const TSharedPtr<FJsonObject>& Params)
{
	const FString TypeFilter = OptionalString(Params, TEXT("type"));
	const int32 MaxResults = OptionalInt(Params, TEXT("maxResults"), 1000);

	UAssetManager* AM = UAssetManager::GetIfInitialized();
	if (!AM) return MCPError(TEXT("AssetManager is not initialized for this project"));

	TArray<FPrimaryAssetType> Types;
	if (!TypeFilter.IsEmpty())
	{
		Types.Add(FPrimaryAssetType(*TypeFilter));
	}
	else
	{
		TArray<FPrimaryAssetTypeInfo> TypeInfos;
		AM->GetPrimaryAssetTypeInfoList(TypeInfos);
		for (const FPrimaryAssetTypeInfo& Info : TypeInfos)
		{
			Types.Add(FPrimaryAssetType(Info.PrimaryAssetType));
		}
	}

	TArray<TSharedPtr<FJsonValue>> Out;
	int32 Total = 0;
	for (const FPrimaryAssetType& Type : Types)
	{
		TArray<FPrimaryAssetId> Ids;
		AM->GetPrimaryAssetIdList(Type, Ids);
		for (const FPrimaryAssetId& Id : Ids)
		{
			++Total;
			if (Out.Num() >= MaxResults) continue;
			TSharedPtr<FJsonObject> E = MakeShared<FJsonObject>();
			E->SetStringField(TEXT("primaryAssetId"), Id.ToString());
			E->SetStringField(TEXT("type"), Id.PrimaryAssetType.ToString());
			E->SetStringField(TEXT("name"), Id.PrimaryAssetName.ToString());
			E->SetStringField(TEXT("assetPath"), AM->GetPrimaryAssetPath(Id).ToString());
			Out.Add(MakeShared<FJsonValueObject>(E));
		}
	}

	auto Result = MCPSuccess();
	Result->SetArrayField(TEXT("primaryAssetIds"), Out);
	Result->SetNumberField(TEXT("count"), Out.Num());
	Result->SetNumberField(TEXT("total"), Total);
	Result->SetNumberField(TEXT("typeCount"), Types.Num());
	if (Total > Out.Num()) Result->SetBoolField(TEXT("truncated"), true);
	return MCPResult(Result);
}
TSharedPtr<FJsonValue> FAssetHandlers::DiagnoseRegistry(const TSharedPtr<FJsonObject>& Params)
{
	FString Path;
	if (auto Err = RequireString(Params, TEXT("path"), Path)) return Err;

	const bool bReconcile = OptionalBool(Params, TEXT("reconcile"), false);
	const bool bRecursive = OptionalBool(Params, TEXT("recursive"), true);

	IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();

	if (bReconcile)
	{
		AR.ScanPathsSynchronous({ Path }, /*bForceRescan=*/true, /*bIgnoreDenyListScanFilters=*/true);
	}

	FARFilter FilterDisk;
	FilterDisk.PackagePaths.Add(FName(*Path));
	FilterDisk.bRecursivePaths = bRecursive;
	FilterDisk.bIncludeOnlyOnDiskAssets = true;
	TArray<FAssetData> OnDisk;
	AR.GetAssets(FilterDisk, OnDisk);

	FARFilter FilterAll = FilterDisk;
	FilterAll.bIncludeOnlyOnDiskAssets = false;
	TArray<FAssetData> InMemoryIncluded;
	AR.GetAssets(FilterAll, InMemoryIncluded);

	TSet<FName> DiskSet;
	for (const FAssetData& D : OnDisk) DiskSet.Add(D.PackageName);

	TArray<TSharedPtr<FJsonValue>> GhostArr;
	for (const FAssetData& A : InMemoryIncluded)
	{
		if (!DiskSet.Contains(A.PackageName))
		{
			GhostArr.Add(MakeShared<FJsonValueString>(A.GetObjectPathString()));
		}
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), Path);
	Result->SetBoolField(TEXT("recursive"), bRecursive);
	Result->SetBoolField(TEXT("reconciled"), bReconcile);
	Result->SetNumberField(TEXT("onDiskCount"), OnDisk.Num());
	Result->SetNumberField(TEXT("inMemoryIncludedCount"), InMemoryIncluded.Num());
	Result->SetNumberField(TEXT("ghostCount"), GhostArr.Num());
	Result->SetArrayField(TEXT("ghostPaths"), GhostArr);
	return MCPResult(Result);
}
TSharedPtr<FJsonValue> FAssetHandlers::MoveFolder(const TSharedPtr<FJsonObject>& Params)
{
	FString SourcePath;
	if (auto Err = RequireString(Params, TEXT("sourcePath"), SourcePath)) return Err;

	FString DestinationPath;
	if (auto Err = RequireString(Params, TEXT("destinationPath"), DestinationPath)) return Err;

	// Ensure paths don't have trailing slashes for consistent prefix replacement
	SourcePath.RemoveFromEnd(TEXT("/"));
	DestinationPath.RemoveFromEnd(TEXT("/"));

	if (MCPIsProtectedAssetPath(SourcePath))      return MCPProtectedPathError(SourcePath);
	if (MCPIsProtectedAssetPath(DestinationPath)) return MCPProtectedPathError(DestinationPath);

	// Scan source path to discover all assets
	IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	AR.ScanPathsSynchronous({ SourcePath }, /*bForceRescan=*/true);

	FARFilter Filter;
	Filter.PackagePaths.Add(FName(*SourcePath));
	Filter.bRecursivePaths = true;

	TArray<FAssetData> FoundAssets;
	AR.GetAssets(Filter, FoundAssets);

	if (FoundAssets.Num() == 0)
	{
		return MCPError(FString::Printf(TEXT("No assets found under '%s'"), *SourcePath));
	}

	// Build rename data: replace source prefix with destination prefix
	TArray<FAssetRenameData> BatchRenames;
	for (const FAssetData& AssetData : FoundAssets)
	{
		UObject* Asset = AssetData.GetAsset();
		if (!Asset) continue;

		FString OldPackagePath = FPaths::GetPath(AssetData.PackageName.ToString());
		FString NewPackagePath = OldPackagePath;
		// Replace source prefix with destination prefix
		if (NewPackagePath.StartsWith(SourcePath))
		{
			NewPackagePath = DestinationPath + NewPackagePath.Mid(SourcePath.Len());
		}

		FString AssetName = AssetData.AssetName.ToString();
		FAssetRenameData RenameData(Asset, NewPackagePath, AssetName);
		BatchRenames.Add(RenameData);
	}

	if (BatchRenames.Num() == 0)
	{
		return MCPError(TEXT("Failed to load any assets for renaming"));
	}

	if (auto Refusal = MCPRefuseSplitPackages(BatchRenames, TEXT("move_folder"))) return Refusal;

	FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));
	IAssetTools& AssetTools = AssetToolsModule.Get();

	MCPCheckpointRecordRenameSources(BatchRenames);
	bool bOk = AssetTools.RenameAssets(BatchRenames);

	// Count how many actually landed at the destination, and record the entry
	// that puts each one back, so the inverse covers exactly the moves that
	// happened rather than the ones that were asked for.
	int32 Succeeded = 0;
	TArray<TSharedPtr<FJsonValue>> ReverseRenames;
	for (const FAssetRenameData& Data : BatchRenames)
	{
		const FString DestFullPath = FString::Printf(TEXT("%s/%s.%s"),
			*Data.NewPackagePath, *Data.NewName, *Data.NewName);
		if (UEditorAssetLibrary::DoesAssetExist(DestFullPath))
		{
			Succeeded++;

			FString OriginalPackagePath = Data.NewPackagePath;
			if (OriginalPackagePath.StartsWith(DestinationPath))
			{
				OriginalPackagePath = SourcePath + OriginalPackagePath.Mid(DestinationPath.Len());
			}
			TSharedPtr<FJsonObject> Reverse = MakeShared<FJsonObject>();
			Reverse->SetStringField(TEXT("sourcePath"), DestFullPath);
			Reverse->SetStringField(TEXT("newPackagePath"), OriginalPackagePath);
			Reverse->SetStringField(TEXT("newName"), Data.NewName);
			ReverseRenames.Add(MakeShared<FJsonValueObject>(Reverse));
		}
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("sourcePath"), SourcePath);
	Result->SetStringField(TEXT("destinationPath"), DestinationPath);
	Result->SetNumberField(TEXT("totalAssets"), FoundAssets.Num());
	Result->SetNumberField(TEXT("renamedCount"), Succeeded);
	Result->SetBoolField(TEXT("allSucceeded"), bOk && Succeeded == BatchRenames.Num());
	Result->SetBoolField(TEXT("unchanged"), Succeeded == 0);

	// The inverse is per asset, not the mirrored move_folder call: reversing
	// the folders would also drag anything that was already sitting under
	// destinationPath before this ran, which this call never touched.
	if (ReverseRenames.Num() > 0)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetArrayField(TEXT("renames"), ReverseRenames);
		MCPSetRollback(Result, TEXT("bulk_rename_assets"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), true);
		Result->SetBoolField(TEXT("rollbackVerified"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("UNVERIFIED. The inverse moves each asset that landed back to the package path it came from, and this move left ")
			TEXT("an ObjectRedirector at each of those old paths. Whether IAssetTools::RenameAssets will rename over a destination ")
			TEXT("package occupied by such a redirector is not stated in the shipped IAssetTools.h and FAssetRenameManager is not ")
			TEXT("distributed, so it has not been established here. If it refuses, this rollback fails. Two things do not come back ")
			TEXT("in any case: bulk_rename_assets refuses World assets, so a level this move carried has to be returned with ")
			TEXT("asset(rename); and the redirector stubs stay, as do the ones the reverse move leaves at the new paths. ")
			TEXT("Run asset(fixup_redirectors) before a rollback to clear the old stubs, and again after it."));
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), TEXT("No asset landed at the destination, so there is nothing to undo."));
	}
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// #212 - create empty content browser folder under /Game (or any mount point).
// Accepts a single 'path' or a 'paths' array; returns per-path created/existed.
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAssetHandlers::CreateFolder(const TSharedPtr<FJsonObject>& Params)
{
	TArray<FString> Paths;
	const TArray<TSharedPtr<FJsonValue>>* PathsArr = nullptr;
	if (TryGetArrayParam(Params, TEXT("paths"), PathsArr) && PathsArr)
	{
		for (const TSharedPtr<FJsonValue>& V : *PathsArr)
		{
			FString S; if (V.IsValid() && V->TryGetString(S) && !S.IsEmpty()) Paths.Add(S);
		}
	}
	FString SinglePath;
	if (TryGetStringParam(Params, TEXT("path"), SinglePath) && !SinglePath.IsEmpty())
	{
		Paths.AddUnique(SinglePath);
	}
	if (Paths.Num() == 0)
	{
		return MCPError(TEXT("Provide either 'path' or 'paths' (array of /Game/... directories)."));
	}

	TArray<TSharedPtr<FJsonValue>> Created, Existed, Failed;
	// Every directory this call brought into being, leaves and intermediates
	// alike. `Created` stays the leaf-only list the response has always
	// reported; this is what the rollback has to remove.
	TArray<FString> MadeDirectories;
	for (const FString& P : Paths)
	{
		FString Norm = P;
		Norm.RemoveFromEnd(TEXT("/"));
		if (!Norm.StartsWith(TEXT("/")))
		{
			Failed.Add(MakeShared<FJsonValueString>(P));
			continue;
		}
		if (UEditorAssetLibrary::DoesDirectoryExist(Norm))
		{
			Existed.Add(MakeShared<FJsonValueString>(Norm));
			continue;
		}
		// MakeDirectory builds the whole tree, so /Game/A/B/C can create A and B
		// as well as C. Recording only the leaf left the intermediates behind
		// on rollback. Walk up first and collect every segment that is missing.
		TArray<FString> MissingChain;
		{
			// The mount root is the floor. Contains("/") is true of "/Game"
			// because of the leading slash, so it never stopped the walk on its
			// own: it only held because DoesDirectoryExist happens to answer
			// true for a mount root. Ask the package system where the floor is
			// instead of relying on that.
			const FName MountPoint = FPackageName::GetPackageMountPoint(Norm);
			const FString MountRoot = MountPoint.IsNone()
				? FString()
				: FString(TEXT("/")) + MountPoint.ToString();

			FString Walk = Norm;
			while (!Walk.IsEmpty() && Walk != TEXT("/"))
			{
				if (!MountRoot.IsEmpty() && Walk == MountRoot) break;
				if (UEditorAssetLibrary::DoesDirectoryExist(Walk)) break;
				MissingChain.Add(Walk);
				const FString Parent = FPaths::GetPath(Walk);
				if (Parent.IsEmpty() || Parent == Walk) break;
				Walk = Parent;
			}
		}

		const bool bOk = UEditorAssetLibrary::MakeDirectory(Norm);
		if (bOk)
		{
			Created.Add(MakeShared<FJsonValueString>(Norm));
			for (const FString& Made : MissingChain) MadeDirectories.AddUnique(Made);
		}
		else
		{
			Failed.Add(MakeShared<FJsonValueString>(Norm));
		}
	}

	auto Result = MCPSuccess();
	Result->SetArrayField(TEXT("created"), Created);
	Result->SetArrayField(TEXT("existed"), Existed);
	Result->SetArrayField(TEXT("failed"), Failed);
	Result->SetNumberField(TEXT("createdCount"), Created.Num());
	Result->SetNumberField(TEXT("existedCount"), Existed.Num());
	Result->SetNumberField(TEXT("failedCount"), Failed.Num());
	Result->SetBoolField(TEXT("allSucceeded"), Failed.Num() == 0);
	Result->SetBoolField(TEXT("unchanged"), Created.Num() == 0);

	// Only the directories this call made. A path that already existed is not
	// this call's to delete. Deepest first, so delete_folder takes a child out
	// before its parent: a parent still holding a child is not empty, and the
	// default force=false leaves a non-empty directory alone.
	if (MadeDirectories.Num() > 0)
	{
		MadeDirectories.Sort([](const FString& A, const FString& B) { return A.Len() > B.Len(); });
		TArray<TSharedPtr<FJsonValue>> RollbackPaths;
		for (const FString& Made : MadeDirectories) RollbackPaths.Add(MakeShared<FJsonValueString>(Made));

		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetArrayField(TEXT("paths"), RollbackPaths);
		MCPSetRollback(Result, TEXT("delete_folder"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("The inverse removes every directory this call brought into being, intermediates included, deepest first. It runs ")
			TEXT("with the default force=false, so a directory that has since had assets put into it is reported not_empty and left ")
			TEXT("standing rather than deleted out from under them."));
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), TEXT("No directory was created, so there is nothing to undo."));
	}
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// Delete content browser folder(s). Counterpart to create_folder + delete_asset
// - the bare delete_asset leaves the parent directory entry behind, producing
// orphan dirs in the content browser. Default is safe (empty-folder only);
// pass force=true for the Content Browser "Delete folder" behaviour that
// removes any assets still inside it.
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAssetHandlers::DeleteFolder(const TSharedPtr<FJsonObject>& Params)
{
	TArray<FString> Paths;
	const TArray<TSharedPtr<FJsonValue>>* PathsArr = nullptr;
	if (TryGetArrayParam(Params, TEXT("paths"), PathsArr) && PathsArr)
	{
		for (const TSharedPtr<FJsonValue>& V : *PathsArr)
		{
			FString S; if (V.IsValid() && V->TryGetString(S) && !S.IsEmpty()) Paths.Add(S);
		}
	}
	FString SinglePath;
	if (TryGetStringParam(Params, TEXT("path"), SinglePath) && !SinglePath.IsEmpty())
	{
		Paths.AddUnique(SinglePath);
	}
	const bool bForce = OptionalBool(Params, TEXT("force"), false);
	if (Paths.Num() == 0)
	{
		return MCPError(TEXT("Provide either 'path' or 'paths' (array of /Game/... directories)."));
	}

	TArray<TSharedPtr<FJsonValue>> Entries;
	int32 Deleted = 0, Absent = 0, Failed = 0;
	// The directories this call actually removed, and whether any of them took
	// assets with them. Both feed the rollback record below.
	TArray<TSharedPtr<FJsonValue>> DeletedPaths;
	int32 AssetsDeleted = 0;
	// DeleteDirectory takes the whole subtree, so a folder with subdirectories
	// loses more than the path that was named. create_folder can only put back
	// the paths it is handed, and the empty subdirectories are not enumerable
	// from the asset list, so this is counted and disclosed rather than claimed.
	int32 SubdirectoriesDeleted = 0;

	for (const FString& P : Paths)
	{
		FString Norm = P;
		Norm.TrimStartAndEndInline();
		Norm.RemoveFromEnd(TEXT("/"));

		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("path"), Norm);

		if (!Norm.StartsWith(TEXT("/")))
		{
			Entry->SetStringField(TEXT("status"), TEXT("failed"));
			Entry->SetStringField(TEXT("reason"), TEXT("invalid_path"));
			Failed++;
			Entries.Add(MakeShared<FJsonValueObject>(Entry));
			continue;
		}

		if (MCPIsProtectedAssetPath(Norm))
		{
			Entry->SetStringField(TEXT("status"), TEXT("failed"));
			Entry->SetStringField(TEXT("reason"), TEXT("protected_path"));
			Failed++;
			Entries.Add(MakeShared<FJsonValueObject>(Entry));
			continue;
		}

		if (!UEditorAssetLibrary::DoesDirectoryExist(Norm))
		{
			Entry->SetStringField(TEXT("status"), TEXT("absent"));
			Absent++;
			Entries.Add(MakeShared<FJsonValueObject>(Entry));
			continue;
		}

		TArray<FString> Contained = UEditorAssetLibrary::ListAssets(Norm, /*Recursive=*/true);
		Entry->SetNumberField(TEXT("assetCount"), Contained.Num());

		if (Contained.Num() > 0 && !bForce)
		{
			Entry->SetStringField(TEXT("status"), TEXT("failed"));
			Entry->SetStringField(TEXT("reason"), TEXT("not_empty"));
			TArray<TSharedPtr<FJsonValue>> Sample;
			const int32 N = FMath::Min(Contained.Num(), 25);
			for (int32 i = 0; i < N; ++i) Sample.Add(MakeShared<FJsonValueString>(Contained[i]));
			Entry->SetArrayField(TEXT("assets"), Sample);
			Failed++;
			Entries.Add(MakeShared<FJsonValueObject>(Entry));
			continue;
		}

		const bool bOk = UEditorAssetLibrary::DeleteDirectory(Norm);
		if (bOk)
		{
			Entry->SetStringField(TEXT("status"), TEXT("deleted"));
			if (Contained.Num() > 0) Entry->SetNumberField(TEXT("assetsDeleted"), Contained.Num());
			// A World Partition map keeps its actors in __ExternalActors__/__ExternalObjects__
			// beside the mount, not under the folder, so they outlive the delete unless removed here.
			{
				FString Mount, Rest;
				if (Norm.RightChop(1).Split(TEXT("/"), &Mount, &Rest) && !Rest.IsEmpty())
				{
					int32 ExternalFiles = 0;
					for (const TCHAR* Sub : { TEXT("__ExternalActors__"), TEXT("__ExternalObjects__") })
					{
						const FString ExtPackagePath = FString::Printf(TEXT("/%s/%s/%s"), *Mount, Sub, *Rest);
						FString ExtDir;
						if (!FPackageName::TryConvertLongPackageNameToFilename(ExtPackagePath + TEXT("/"), ExtDir)) continue;
						if (!IFileManager::Get().DirectoryExists(*ExtDir)) continue;
						TArray<FString> Files;
						IFileManager::Get().FindFilesRecursive(Files, *ExtDir, TEXT("*.uasset"), true, false);
						bool bLoaded = false;
						for (const FString& File : Files)
						{
							FString PackageName;
							if (FPackageName::TryConvertFilenameToLongPackageName(File, PackageName) && FindPackage(nullptr, *PackageName))
							{
								bLoaded = true;
								break;
							}
						}
						if (bLoaded)
						{
							Entry->SetStringField(TEXT("externalPackagesKept"), FString::Printf(
								TEXT("%s holds packages that are still loaded; unload the map and delete again to remove them."), *ExtPackagePath));
							continue;
						}
						if (IFileManager::Get().DeleteDirectory(*ExtDir, /*RequireExists=*/false, /*Tree=*/true)) ExternalFiles += Files.Num();
					}
					if (ExternalFiles > 0) Entry->SetNumberField(TEXT("externalPackagesDeleted"), ExternalFiles);
				}
			}
			DeletedPaths.Add(MakeShared<FJsonValueString>(Norm));
			AssetsDeleted += Contained.Num();
			// Any contained asset sitting below Norm rather than directly in it
			// proves there was a subdirectory that went with the delete.
			{
				TSet<FString> NestedDirs;
				for (const FString& Held : Contained)
				{
					const FString HeldDir = FPaths::GetPath(Held);
					if (HeldDir.Len() > Norm.Len() && HeldDir.StartsWith(Norm)) NestedDirs.Add(HeldDir);
				}
				SubdirectoriesDeleted += NestedDirs.Num();
			}
			Deleted++;
		}
		else
		{
			Entry->SetStringField(TEXT("status"), TEXT("failed"));
			Entry->SetStringField(TEXT("reason"), TEXT("delete_failed"));
			Failed++;
		}
		Entries.Add(MakeShared<FJsonValueObject>(Entry));
	}

	auto Result = MCPSuccess();
	Result->SetArrayField(TEXT("entries"), Entries);
	Result->SetNumberField(TEXT("deletedCount"), Deleted);
	Result->SetNumberField(TEXT("absentCount"), Absent);
	Result->SetNumberField(TEXT("failedCount"), Failed);
	Result->SetBoolField(TEXT("allSucceeded"), Failed == 0);
	Result->SetBoolField(TEXT("unchanged"), Deleted == 0);

	if (DeletedPaths.Num() > 0)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetArrayField(TEXT("paths"), DeletedPaths);
		MCPSetRollback(Result, TEXT("create_folder"), Payload);
		Result->SetNumberField(TEXT("subdirectoriesDeleted"), SubdirectoriesDeleted);
		const bool bLossy = AssetsDeleted > 0 || SubdirectoriesDeleted > 0;
		Result->SetBoolField(TEXT("rollbackLossy"), bLossy);
		if (bLossy)
		{
			Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
				TEXT("The inverse recreates only the %d directory path(s) that were named, empty. It does not restore the tree ")
				TEXT("beneath them: this delete also took %d subdirectory(ies), and force=true took %d asset(s) inside them, which ")
				TEXT("no call brings back. Only a delete of empty, leaf directories is fully undone by this rollback."),
				DeletedPaths.Num(), SubdirectoriesDeleted, AssetsDeleted));
		}
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), TEXT("No directory was deleted, so there is nothing to undo."));
	}
	return MCPResult(Result);
}

// ─── #279: health_check + force_reload ──────────────────────────────
// Agents hit a state where WidgetBlueprint / asset loads quietly return
// nullptr while the file exists on disk and AssetRegistry knows about it
// - only an editor restart unsticks it. health_check exposes the four
// flags an agent needs to detect the half-shutdown (onDisk, inRegistry,
// isLoaded, canLoad). force_reload bypasses the in-memory cache by
// resetting the package loader and forcing a fresh load.

TSharedPtr<FJsonValue> FAssetHandlers::HealthCheck(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	const FString PackageName = FPackageName::ObjectPathToPackageName(AssetPath);

	// On disk?
	FString PackageFileName;
	const bool bOnDisk = FPackageName::DoesPackageExist(PackageName, &PackageFileName);

	// In AssetRegistry?
	FAssetRegistryModule& ARM = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
	TArray<FAssetData> AssetsForPackage;
	ARM.Get().GetAssetsByPackageName(*PackageName, AssetsForPackage);
	const bool bInRegistry = AssetsForPackage.Num() > 0;

	// Already loaded?
	UPackage* ExistingPkg = FindPackage(nullptr, *PackageName);
	const bool bPackageLoaded = ExistingPkg != nullptr;
	UObject* InMemory = bPackageLoaded ? StaticFindObject(UObject::StaticClass(), ExistingPkg, *FPackageName::GetShortName(PackageName)) : nullptr;
	const bool bIsLoaded = InMemory != nullptr;

	// Can load? Try a non-destructive load attempt only if we don't already have it.
	bool bCanLoad = bIsLoaded;
	if (!bIsLoaded)
	{
		UObject* Probe = MCPLoadAssetObject(AssetPath);
		bCanLoad = Probe != nullptr;
		if (Probe) InMemory = Probe;
	}

	const bool bIsStuck = bOnDisk && bInRegistry && !bCanLoad;

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), AssetPath);
	Result->SetStringField(TEXT("packageName"), PackageName);
	Result->SetBoolField(TEXT("onDisk"), bOnDisk);
	Result->SetBoolField(TEXT("inRegistry"), bInRegistry);
	Result->SetBoolField(TEXT("isLoaded"), bIsLoaded);
	Result->SetBoolField(TEXT("canLoad"), bCanLoad);
	Result->SetBoolField(TEXT("isStuck"), bIsStuck);
	if (bOnDisk) Result->SetStringField(TEXT("packageFile"), PackageFileName);
	if (InMemory) Result->SetStringField(TEXT("class"), InMemory->GetClass()->GetName());
	if (bIsStuck)
	{
		Result->SetStringField(TEXT("hint"), TEXT("Asset on disk + in registry but cannot load. Try force_reload."));
	}
	return MCPResult(Result);
}

namespace
{
	/** One asset in a force_reload call, captured before anything is released. */
	struct FMCPForceReloadEntry
	{
		FString AssetPath;
		FString PackageName;
		FString ObjectPath;
		UPackage* ExistingPkg = nullptr;
		UObject* PreviousObject = nullptr;
		TWeakObjectPtr<UObject> PreviousWeak;
		bool bWasDirty = false;
		bool bClosedEditor = false;
	};

	/** The per-asset result: the single-asset response shape, and one row of a batch. */
	TSharedPtr<FJsonObject> MCPForceReloadEntryResult(
		const FMCPForceReloadEntry& Entry, const FString& ReloadMethod, const FString& ReloadError)
	{
		UObject* Reloaded = LoadObject<UObject>(nullptr, *Entry.ObjectPath, nullptr, LOAD_None);
		const bool bSuccess = Reloaded != nullptr;
		// A package that was already in memory must come back as a new object for
		// the read to be trustworthy. Same pointer means the editor kept its copy.
		const bool bReplaced = Entry.PreviousObject == nullptr || !Entry.PreviousWeak.IsValid() || Reloaded != Entry.PreviousObject;

		auto Result = MCPSuccess();
		Result->SetStringField(TEXT("path"), Entry.AssetPath);
		Result->SetStringField(TEXT("packageName"), Entry.PackageName);
		Result->SetBoolField(TEXT("reloaded"), bSuccess && bReplaced);
		Result->SetStringField(TEXT("method"), ReloadMethod);
		Result->SetBoolField(TEXT("wasLoaded"), Entry.PreviousObject != nullptr);
		Result->SetBoolField(TEXT("objectReplaced"), bReplaced);
		// Never true: every path that reaches here has already run ReloadPackages,
		// its ResetLoaders fallback, or at minimum a collection. !bReplaced means
		// the editor refused to release the package, reported as a failure below.
		Result->SetBoolField(TEXT("unchanged"), false);
		if (Entry.bWasDirty) Result->SetBoolField(TEXT("discardedUnsavedChanges"), true);
		if (Entry.bClosedEditor) Result->SetBoolField(TEXT("closedOpenEditor"), true);
		if (Reloaded) Result->SetStringField(TEXT("class"), Reloaded->GetClass()->GetName());
		if (!bSuccess)
		{
			Result->SetBoolField(TEXT("success"), false);
			Result->SetStringField(TEXT("error"), ReloadError.IsEmpty()
				? TEXT("LoadObject returned null after reset; the package file may be corrupt or contain a class the editor cannot resolve.")
				: ReloadError);
		}
		else if (!bReplaced)
		{
			// Loud rather than misleading: the caller would otherwise read stale
			// container values and conclude the file on disk was wrong (#820).
			Result->SetBoolField(TEXT("success"), false);
			Result->SetStringField(TEXT("error"), FString::Printf(
				TEXT("Package '%s' could not be released, so the object still holds its pre-reload state. Values read now may be stale. Close anything referencing it, or restart the editor.%s"),
				*Entry.PackageName, ReloadError.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" Editor reported: %s"), *ReloadError)));
		}
		return Result;
	}
}

TSharedPtr<FJsonValue> FAssetHandlers::ForceReload(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can refuse (#1057).
	FString SinglePath;
	const bool bHasSingle = TryGetStringParam(Params, TEXT("assetPath"), SinglePath) && !SinglePath.IsEmpty();
	const TArray<TSharedPtr<FJsonValue>>* PathsArr = nullptr;
	const bool bBatch = TryGetArrayParam(Params, TEXT("assetPaths"), PathsArr) && PathsArr;
	const bool bDiscardUnsaved = OptionalBool(Params, TEXT("discardUnsaved"), false);
	if (bHasSingle == bBatch)
	{
		return MCPError(TEXT("Pass exactly one of 'assetPath' or 'assetPaths'."));
	}

	TArray<FString> Requested;
	if (bBatch)
	{
		for (const TSharedPtr<FJsonValue>& V : *PathsArr)
		{
			FString P;
			if (!V.IsValid() || !V->TryGetString(P) || P.IsEmpty())
			{
				return MCPError(TEXT("'assetPaths' must hold only non-empty asset path strings."));
			}
			Requested.Add(P);
		}
		if (Requested.Num() == 0 || Requested.Num() > 500)
		{
			return MCPError(TEXT("'assetPaths' must hold 1 to 500 asset paths."));
		}
	}
	else
	{
		Requested.Add(SinglePath);
	}

	// Validate the whole set before releasing anything, so one bad path or one
	// dirty package refuses the call rather than reloading half of it.
	TArray<FMCPForceReloadEntry> Entries;
	TSet<FString> SeenPackages;
	TArray<FString> DirtyPackages;
	for (const FString& AssetPath : Requested)
	{
		const FMCPAssetPathForms Forms = MCPAssetPathForms(AssetPath);
		FString PackageFileName;
		if (!FPackageName::DoesPackageExist(Forms.PackagePath, &PackageFileName))
		{
			return MCPError(FString::Printf(TEXT("Package not found on disk: %s"), *Forms.PackagePath));
		}
		if (SeenPackages.Contains(Forms.PackagePath)) continue;
		SeenPackages.Add(Forms.PackagePath);

		FMCPForceReloadEntry& Entry = Entries.AddDefaulted_GetRef();
		Entry.AssetPath = AssetPath;
		Entry.PackageName = Forms.PackagePath;
		Entry.ObjectPath = Forms.ObjectPath;
		Entry.ExistingPkg = FindPackage(nullptr, *Forms.PackagePath);
		Entry.PreviousObject = StaticFindObject(UObject::StaticClass(), nullptr, *Forms.ObjectPath);
		Entry.PreviousWeak = Entry.PreviousObject;
		Entry.bWasDirty = Entry.ExistingPkg != nullptr && Entry.ExistingPkg->IsDirty();
		if (Entry.bWasDirty) DirtyPackages.Add(Forms.PackagePath);
	}
	if (DirtyPackages.Num() > 0 && !bDiscardUnsaved)
	{
		return MCPError(FString::Printf(
			TEXT("%s unsaved changes; reloading would discard them. Save first, or pass discardUnsaved=true: %s"),
			DirtyPackages.Num() == 1 ? TEXT("A package has") : TEXT("Packages have"),
			*FString::Join(DirtyPackages, TEXT(", "))));
	}

	// Close any open asset editors so they do not pin stale references.
	if (GEditor)
	{
		if (UAssetEditorSubsystem* AES = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
		{
			for (FMCPForceReloadEntry& Entry : Entries)
			{
				if (Entry.PreviousObject && AES->FindEditorsForAsset(Entry.PreviousObject).Num() > 0)
				{
					AES->CloseAllEditorsForAsset(Entry.PreviousObject);
					Entry.bClosedEditor = true;
				}
			}
		}
	}

	// #820: a Blueprint's generated class and CDO survive ResetLoaders, so the
	// old path handed back the same CDO and container properties (a TMap above
	// all) still read their pre-reload contents while scalars looked restored.
	// UPackageTools::ReloadPackages is the editor's own re-read: it rebuilds the
	// package, recompiles the Blueprint and reinstances against the new class.
	// A batch goes through one call, so a material and its instances are re-read
	// together and point at each other's new objects (#1645).
	TArray<UPackage*> ToReload;
	for (const FMCPForceReloadEntry& Entry : Entries)
	{
		if (Entry.ExistingPkg) ToReload.Add(Entry.ExistingPkg);
	}

	FString ReloadMethod = TEXT("load");
	FString ReloadError;
	if (ToReload.Num() > 0)
	{
		FText PackageToolsError;
		const bool bChanged = UPackageTools::ReloadPackages(
			ToReload, PackageToolsError, EReloadPackagesInteractionMode::AssumePositive);
		ReloadMethod = TEXT("reloadPackages");
		if (!PackageToolsError.IsEmpty())
		{
			ReloadError = PackageToolsError.ToString();
		}

		if (!bChanged)
		{
			// Fall back to the loader reset, which recovers the half-shutdown
			// state ReloadPackages will not touch (#279).
			for (const FMCPForceReloadEntry& Entry : Entries)
			{
				if (UPackage* StillThere = FindPackage(nullptr, *Entry.PackageName))
				{
					ResetLoaders(StillThere);
					StillThere->ClearFlags(RF_WasLoaded);
				}
			}
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			ReloadMethod = TEXT("resetLoaders");
		}
	}
	else
	{
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	}

	const TCHAR* IdempotencyNote =
		TEXT("A forced reload is never a no-op: it releases and re-reads the package every time it is called rather than ")
		TEXT("recognising it has nothing to do. wasLoaded, objectReplaced, closedOpenEditor and discardedUnsavedChanges on this ")
		TEXT("result say what it actually moved.");
	const TCHAR* RollbackNote =
		TEXT("A forced reload throws the in-memory package away and re-reads the file. With discardUnsaved=true anything that ")
		TEXT("was in memory and not on disk is gone, and reloading again re-reads the same file rather than restoring it. ")
		TEXT("There is no inverse action.");

	if (!bBatch)
	{
		TSharedPtr<FJsonObject> Result = MCPForceReloadEntryResult(Entries[0], ReloadMethod, ReloadError);
		Result->SetStringField(TEXT("idempotencyNote"), IdempotencyNote);
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), RollbackNote);
		return MCPResult(Result);
	}

	TArray<TSharedPtr<FJsonValue>> Rows;
	TArray<FString> Failed;
	for (const FMCPForceReloadEntry& Entry : Entries)
	{
		TSharedPtr<FJsonObject> Row = MCPForceReloadEntryResult(Entry, ReloadMethod, ReloadError);
		if (!Row->GetBoolField(TEXT("success"))) Failed.Add(Entry.PackageName);
		Rows.Add(MakeShared<FJsonValueObject>(Row));
	}

	auto Result = MCPSuccess();
	Result->SetArrayField(TEXT("results"), Rows);
	Result->SetNumberField(TEXT("requested"), Requested.Num());
	Result->SetNumberField(TEXT("packages"), Entries.Num());
	Result->SetNumberField(TEXT("reloadedCount"), Entries.Num() - Failed.Num());
	Result->SetNumberField(TEXT("failedCount"), Failed.Num());
	Result->SetStringField(TEXT("method"), ReloadMethod);
	Result->SetBoolField(TEXT("unchanged"), false);
	Result->SetStringField(TEXT("idempotencyNote"), IdempotencyNote);
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"), RollbackNote);
	if (Failed.Num() > 0)
	{
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), FString::Printf(
			TEXT("%d of %d packages did not come back as fresh objects: %s. Each row's error says why."),
			Failed.Num(), Entries.Num(), *FString::Join(Failed, TEXT(", "))));
	}
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// set_asset_property -- Set a UPROPERTY on any loaded asset, walking dotted
// paths through nested structs and sub-objects (#420).
//
// Removes the read-modify-write Python pattern for things like
// `subsurface_profile.settings.mean_free_path_distance` - the handler does
// the struct-copy dance internally and writes back through SetJsonOnProperty.
// ---------------------------------------------------------------------------
// A mesh's Sockets array holds instanced subobjects the property writer cannot
// create, so a failed write there names the socket actions that can (#1182).
static FString AssetSocketPropertyHint(const UObject* Asset, const FString& PropertyName)
{
	if (!Asset || !PropertyName.StartsWith(TEXT("Sockets"), ESearchCase::IgnoreCase)) return FString();
	if (!Asset->IsA<UStaticMesh>() && !Asset->IsA<USkeletalMesh>()) return FString();
	return TEXT(" Sockets are authored with asset(add_socket), asset(set_socket_transform) and asset(remove_socket), not set_property.");
}

TSharedPtr<FJsonValue> FAssetHandlers::SetAssetProperty(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	FString PropertyName;
	if (auto Err = RequireString(Params, TEXT("propertyName"), PropertyName)) return Err;
	const TSharedPtr<FJsonValue> ValueField = TryGetParam(Params, TEXT("value"));
	// #931: default to persisting. A write that only marked the package dirty
	// was the whole defect, so opting out has to be deliberate.
	const bool bSave = OptionalBool(Params, TEXT("save"), true);
	if (!ValueField.IsValid())
	{
		return MCPError(TEXT("Missing 'value' parameter"));
	}

	TSharedPtr<FJsonValue> LoadError;
	UObject* Asset = MCPRequireAssetObject(AssetPath, LoadError);
	if (!Asset) return LoadError;
	UBlueprint* OwningBlueprint = nullptr;
	Asset = MCPResolveAssetToCDO(Asset, &OwningBlueprint); // #568 - author the generated-class CDO for Blueprint paths

	// Resolve the (possibly indexed, possibly subobject-descending) path.
	// Supports "Config.Traits[1].Params.RepresentationActorManagementClass"
	// style writes into instanced subobjects held in arrays (#527).
	FProperty* FinalProp = nullptr;
	void* ValuePtr = nullptr;
	UObject* LeafOwner = nullptr;
	FString ResolveErr;
	MCPJsonProperty::FResolvedPathInfo PathInfo;
	if (!MCPJsonProperty::ResolveDottedPath(Asset, PropertyName, FinalProp, ValuePtr, LeafOwner, ResolveErr, &PathInfo))
	{
		return MCPError(ResolveErr + AssetSocketPropertyHint(Asset, PropertyName));
	}

	FString PrevValue;
	FinalProp->ExportText_Direct(PrevValue, ValuePtr, ValuePtr, nullptr, PPF_None);

	// #820: a rollback built from export text replays as an empty map when the
	// key is a struct. Keep the structured previous value for those properties.
	const bool bMapBearing = MCPPropertyText::ContainsMap(FinalProp);
	TSharedPtr<FJsonValue> PrevStructured;
	if (bMapBearing)
	{
		PrevStructured = FMCPJsonSerializer::SerializeValue(ValuePtr, FinalProp);
	}

	// Modify() records nothing without an open transaction, so an in-memory
	// preview written with save=false could not be taken back with Ctrl+Z.
	FScopedTransaction Transaction(NSLOCTEXT("UEMCPBridge", "SetAssetProperty", "Set asset property"));
	Asset->Modify();
	if (LeafOwner && LeafOwner != Asset) LeafOwner->Modify();

	// #1950: an array write lands element by element on the same index, so a
	// collection parameter would keep the Id of whatever sat at its index. A
	// CollectionParameter node binds by Id, so the Ids are carried by name
	// instead, and a name new to the collection keeps the fresh Id it needs.
	UMaterialParameterCollection* Collection = Cast<UMaterialParameterCollection>(Asset);
	const bool bCollectionArray = Collection
		&& (FinalProp->GetFName() == TEXT("ScalarParameters") || FinalProp->GetFName() == TEXT("VectorParameters"))
		&& FinalProp->GetOwnerStruct() == UMaterialParameterCollection::StaticClass();
	TMap<FName, FGuid> CollectionIdsByName;
	if (bCollectionArray)
	{
		for (const FCollectionScalarParameter& P : Collection->ScalarParameters) CollectionIdsByName.Add(P.ParameterName, P.Id);
		for (const FCollectionVectorParameter& P : Collection->VectorParameters) CollectionIdsByName.Add(P.ParameterName, P.Id);
		Collection->PreEditChange(FinalProp);
	}

	FString SetErr;
	if (!MCPJsonProperty::SetJsonOnPropertyWithOwner(FinalProp, ValuePtr, ValueField, LeafOwner ? LeafOwner : Asset, SetErr))
	{
		Transaction.Cancel();
		return MCPError(FString::Printf(TEXT("Failed to set '%s': %s%s"), *PropertyName, *SetErr, *AssetSocketPropertyHint(Asset, PropertyName)));
	}

	if (bCollectionArray)
	{
		TSet<FGuid> OldIds;
		for (const TPair<FName, FGuid>& Pair : CollectionIdsByName) OldIds.Add(Pair.Value);
		auto Rekey = [&CollectionIdsByName, &OldIds](FCollectionParameterBase& P)
		{
			if (const FGuid* Kept = CollectionIdsByName.Find(P.ParameterName)) P.Id = *Kept;
			else if (OldIds.Contains(P.Id) || !P.Id.IsValid()) P.Id = FGuid::NewGuid();
		};
		for (FCollectionScalarParameter& P : Collection->ScalarParameters) Rekey(P);
		for (FCollectionVectorParameter& P : Collection->VectorParameters) Rekey(P);
		FPropertyChangedEvent CollectionChanged(FinalProp, EPropertyChangeType::ValueSet);
		Collection->PostEditChangeProperty(CollectionChanged);
	}

	if (LeafOwner) LeafOwner->PostEditChange();
	if (!bCollectionArray) Asset->PostEditChange();
	Asset->MarkPackageDirty();
	MCPNoteBlueprintCDOWrite(OwningBlueprint, PropertyName);

	FString NewValue;
	FinalProp->ExportText_Direct(NewValue, ValuePtr, ValuePtr, nullptr, PPF_None);

	FString PersistReason;
	const bool bPersisted = MCPPersistAssetWrite(Asset, OwningBlueprint, bSave, PersistReason);

	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("propertyName"), PropertyName);
	if (PathInfo.bUsedKeySelector) Result->SetStringField(TEXT("indexedPath"), PathInfo.IndexedPath);
	Result->SetStringField(TEXT("resolvedPropertyName"), PathInfo.IndexedPath);
	Result->SetStringField(TEXT("previousValue"), PrevValue);
	Result->SetStringField(TEXT("value"), NewValue);
	MCPDescribePropertyWritePersistence(Result, Asset, PropertyName, bSave, bPersisted, PersistReason);
	if (bMapBearing)
	{
		Result->SetNumberField(TEXT("mapPairCount"), MCPPropertyText::CountMapPairs(FinalProp, ValuePtr));
		Result->SetField(TEXT("valueJson"), FMCPJsonSerializer::SerializeValue(ValuePtr, FinalProp));
	}

	// A keyed path is replayed by the index it resolved to: this write may have
	// changed the key itself, and a flow rolls back in reverse order, so the
	// array is back to the shape it had right after this write when the
	// inverse runs.
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), AssetPath);
	Payload->SetStringField(TEXT("propertyName"), PathInfo.bUsedKeySelector ? PathInfo.IndexedPath : PropertyName);
	if (PrevStructured.IsValid())
	{
		Payload->SetField(TEXT("value"), PrevStructured);
	}
	else
	{
		Payload->SetStringField(TEXT("value"), PrevValue);
	}
	// The inverse of an unsaved preview must not write the package to disk.
	Payload->SetBoolField(TEXT("save"), bSave);
	MCPSetRollback(Result, TEXT("set_asset_property"), Payload);
	return MCPResult(Result);
}

// Append reflected TArray values without replacing existing entries. Values
// are converted in temporary property storage first so a bad later element
// cannot leave a partial append.
TSharedPtr<FJsonValue> FAssetHandlers::AppendAssetArrayElements(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	FString PropertyName;
	if (auto Err = RequireString(Params, TEXT("propertyName"), PropertyName)) return Err;

	const TArray<TSharedPtr<FJsonValue>>* Elements = nullptr;
	const bool bHasElements = TryGetArrayParam(Params, TEXT("elements"), Elements);
	const bool bSave = OptionalBool(Params, TEXT("save"), true);
	const bool bUnique = OptionalBool(Params, TEXT("unique"), false);
	if (!bHasElements || !Elements)
	{
		return MCPError(TEXT("Missing 'elements' array parameter"));
	}
	if (Elements->IsEmpty())
	{
		return MCPError(TEXT("'elements' must contain at least one value"));
	}

	TSharedPtr<FJsonValue> LoadError;
	UObject* Asset = MCPRequireAssetObject(AssetPath, LoadError);
	if (!Asset) return LoadError;
	UBlueprint* OwningBlueprint = nullptr;
	Asset = MCPResolveAssetToCDO(Asset, &OwningBlueprint);

	FProperty* FinalProp = nullptr;
	void* ValuePtr = nullptr;
	UObject* LeafOwner = nullptr;
	FString ResolveErr;
	MCPJsonProperty::FResolvedPathInfo PathInfo;
	if (!MCPJsonProperty::ResolveDottedPath(Asset, PropertyName, FinalProp, ValuePtr, LeafOwner, ResolveErr, &PathInfo))
	{
		return MCPError(ResolveErr);
	}

	FArrayProperty* ArrayProp = CastField<FArrayProperty>(FinalProp);
	if (!ArrayProp)
	{
		return MCPError(FString::Printf(
			TEXT("Property '%s' is '%s', not a TArray"),
			*PropertyName,
			FinalProp ? *FinalProp->GetCPPType() : TEXT("unknown")));
	}

	// Nodes IS a UPROPERTY, so an append succeeds and reports a count. The node
	// is unusable: no pins, wrong outer, and the graph will not open (#1059).
	if (const FObjectPropertyBase* ElementObject = CastField<FObjectPropertyBase>(ArrayProp->Inner))
	{
		if (ElementObject->PropertyClass
			&& ElementObject->PropertyClass->IsChildOf(UEdGraphNode::StaticClass()))
		{
			return MCPError(FString::Printf(
				TEXT("Refusing to append to '%s': it holds graph nodes, and a node appended to a graph's Nodes ")
				TEXT("array is not a working node. It has no pins, because only the graph's schema runs ")
				TEXT("AllocateDefaultPins, so it can never be connected to anything, and its outer is wrong. The ")
				TEXT("append would report success and leave the graph unable to open. Read the graph with ")
				TEXT("asset(action=\"read_graph\"), create nodes with asset(action=\"add_graph_node\") and wire them ")
				TEXT("with asset(action=\"connect_graph_pins\"), which go through the graph's schema."),
				*PropertyName));
		}
	}

	TArray<void*> StagedElements;
	StagedElements.Reserve(Elements->Num());
	auto DestroyStagedElements = [&]()
	{
		for (void* StagedValue : StagedElements)
		{
			ArrayProp->Inner->DestroyAndFreeValue(StagedValue);
		}
		StagedElements.Empty();
	};

	for (int32 Index = 0; Index < Elements->Num(); ++Index)
	{
		void* StagedValue = ArrayProp->Inner->AllocateAndInitializeValue();
		StagedElements.Add(StagedValue);

		FString ElementError;
		if (!MCPJsonProperty::SetJsonOnProperty(ArrayProp->Inner, StagedValue, (*Elements)[Index], ElementError))
		{
			DestroyStagedElements();
			return MCPError(FString::Printf(
				TEXT("Failed to convert elements[%d] for '%s': %s"),
				Index,
				*PropertyName,
				*ElementError));
		}
	}

	const TSharedPtr<FJsonValue> PreviousValue = FMCPJsonSerializer::SerializeValue(ValuePtr, ArrayProp);
	if (!PreviousValue.IsValid())
	{
		DestroyStagedElements();
		return MCPError(FString::Printf(TEXT("Failed to serialize the previous value of '%s'"), *PropertyName));
	}
	// Display JSON (notably FTransform) is not the setter's reflected format.
	// UE export text replays through MCPPropertyText, including nested TMaps (#820).
	FString PreviousText;
	ArrayProp->ExportText_Direct(PreviousText, ValuePtr, ValuePtr, LeafOwner, PPF_None);

	FScriptArrayHelper ArrayHelper(ArrayProp, ValuePtr);
	const int32 PreviousNum = ArrayHelper.Num();

	// unique=true drops a value the array already holds, or one an earlier
	// element of this batch adds, compared the way the property type compares.
	TArray<TSharedPtr<FJsonValue>> SkippedElements;
	if (bUnique)
	{
		TArray<void*> Kept;
		for (int32 Index = 0; Index < StagedElements.Num(); ++Index)
		{
			void* Candidate = StagedElements[Index];
			bool bDuplicate = false;
			for (int32 Existing = 0; Existing < PreviousNum && !bDuplicate; ++Existing)
			{
				bDuplicate = ArrayProp->Inner->Identical(ArrayHelper.GetRawPtr(Existing), Candidate, PPF_None);
			}
			for (int32 Prior = 0; Prior < Kept.Num() && !bDuplicate; ++Prior)
			{
				bDuplicate = ArrayProp->Inner->Identical(Kept[Prior], Candidate, PPF_None);
			}
			if (bDuplicate)
			{
				ArrayProp->Inner->DestroyAndFreeValue(Candidate);
				SkippedElements.Add(MakeShared<FJsonValueNumber>(Index));
			}
			else
			{
				Kept.Add(Candidate);
			}
		}
		StagedElements = MoveTemp(Kept);
	}
	const int32 AppendedCount = StagedElements.Num();

	if (AppendedCount == 0)
	{
		// Every value is already present: nothing to write, save or roll back.
		auto Unchanged = MCPSuccess();
		MCPSetExisted(Unchanged);
		Unchanged->SetStringField(TEXT("assetPath"), AssetPath);
		Unchanged->SetStringField(TEXT("propertyName"), PropertyName);
		Unchanged->SetStringField(TEXT("elementType"), ArrayProp->Inner->GetCPPType());
		Unchanged->SetNumberField(TEXT("previousNum"), PreviousNum);
		Unchanged->SetNumberField(TEXT("appendedCount"), 0);
		Unchanged->SetNumberField(TEXT("newNum"), PreviousNum);
		Unchanged->SetArrayField(TEXT("appendedIndices"), TArray<TSharedPtr<FJsonValue>>());
		Unchanged->SetArrayField(TEXT("skippedElements"), SkippedElements);
		Unchanged->SetField(TEXT("value"), PreviousValue);
		return MCPResult(Unchanged);
	}

	FScopedTransaction Transaction(NSLOCTEXT("UEMCPBridge", "AppendAssetArrayElements", "Append asset array elements"));
	Asset->Modify();
	if (LeafOwner && LeafOwner != Asset) LeafOwner->Modify();

	ArrayHelper.AddValues(AppendedCount);
	for (int32 Index = 0; Index < AppendedCount; ++Index)
	{
		ArrayProp->Inner->CopyCompleteValue(ArrayHelper.GetRawPtr(PreviousNum + Index), StagedElements[Index]);
	}
	DestroyStagedElements();

	if (LeafOwner && LeafOwner != Asset) LeafOwner->PostEditChange();
	Asset->PostEditChange();
	Asset->MarkPackageDirty();
	MCPNoteBlueprintCDOWrite(OwningBlueprint, PropertyName);

	FString PersistReason;
	const bool bPersisted = MCPPersistAssetWrite(Asset, OwningBlueprint, bSave, PersistReason);

	TArray<TSharedPtr<FJsonValue>> AppendedIndices;
	AppendedIndices.Reserve(AppendedCount);
	for (int32 Index = 0; Index < AppendedCount; ++Index)
	{
		AppendedIndices.Add(MakeShared<FJsonValueNumber>(PreviousNum + Index));
	}

	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("propertyName"), PropertyName);
	if (PathInfo.bUsedKeySelector) Result->SetStringField(TEXT("indexedPath"), PathInfo.IndexedPath);
	Result->SetStringField(TEXT("resolvedPropertyName"), PathInfo.IndexedPath);
	Result->SetStringField(TEXT("elementType"), ArrayProp->Inner->GetCPPType());
	Result->SetNumberField(TEXT("previousNum"), PreviousNum);
	Result->SetNumberField(TEXT("appendedCount"), AppendedCount);
	Result->SetNumberField(TEXT("newNum"), PreviousNum + AppendedCount);
	Result->SetArrayField(TEXT("appendedIndices"), AppendedIndices);
	if (bUnique) Result->SetArrayField(TEXT("skippedElements"), SkippedElements);
	Result->SetField(TEXT("previousValue"), PreviousValue);
	Result->SetField(TEXT("value"), FMCPJsonSerializer::SerializeValue(ValuePtr, ArrayProp));
	MCPDescribePropertyWritePersistence(Result, Asset, PropertyName, bSave, bPersisted, PersistReason);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), AssetPath);
	Payload->SetStringField(TEXT("propertyName"), PathInfo.bUsedKeySelector ? PathInfo.IndexedPath : PropertyName);
	Payload->SetStringField(TEXT("value"), PreviousText);
	Payload->SetBoolField(TEXT("save"), bSave);
	MCPSetRollback(Result, TEXT("set_asset_property"), Payload);
	return MCPResult(Result);
}

// Remove TArray elements by index or by value without rewriting the rest of
// the array (#1659). Every index and value is checked before anything changes.
TSharedPtr<FJsonValue> FAssetHandlers::RemoveAssetArrayElements(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	FString PropertyName;
	if (auto Err = RequireString(Params, TEXT("propertyName"), PropertyName)) return Err;

	const TArray<TSharedPtr<FJsonValue>>* Indices = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Elements = nullptr;
	const bool bHasIndices = TryGetArrayParam(Params, TEXT("indices"), Indices) && Indices;
	const bool bHasElements = TryGetArrayParam(Params, TEXT("elements"), Elements) && Elements;
	const bool bSave = OptionalBool(Params, TEXT("save"), true);
	if (bHasIndices == bHasElements)
	{
		return MCPError(TEXT("Pass exactly one of 'indices' (element positions) or 'elements' (values to remove)"));
	}
	if ((bHasIndices && Indices->IsEmpty()) || (bHasElements && Elements->IsEmpty()))
	{
		return MCPError(bHasIndices
			? TEXT("'indices' must contain at least one index")
			: TEXT("'elements' must contain at least one value"));
	}

	TSharedPtr<FJsonValue> LoadError;
	UObject* Asset = MCPRequireAssetObject(AssetPath, LoadError);
	if (!Asset) return LoadError;
	UBlueprint* OwningBlueprint = nullptr;
	Asset = MCPResolveAssetToCDO(Asset, &OwningBlueprint);

	FProperty* FinalProp = nullptr;
	void* ValuePtr = nullptr;
	UObject* LeafOwner = nullptr;
	FString ResolveErr;
	MCPJsonProperty::FResolvedPathInfo PathInfo;
	if (!MCPJsonProperty::ResolveDottedPath(Asset, PropertyName, FinalProp, ValuePtr, LeafOwner, ResolveErr, &PathInfo))
	{
		return MCPError(ResolveErr);
	}

	FArrayProperty* ArrayProp = CastField<FArrayProperty>(FinalProp);
	if (!ArrayProp)
	{
		return MCPError(FString::Printf(
			TEXT("Property '%s' is '%s', not a TArray"),
			*PropertyName,
			FinalProp ? *FinalProp->GetCPPType() : TEXT("unknown")));
	}
	if (const FObjectPropertyBase* ElementObject = CastField<FObjectPropertyBase>(ArrayProp->Inner))
	{
		if (ElementObject->PropertyClass
			&& ElementObject->PropertyClass->IsChildOf(UEdGraphNode::StaticClass()))
		{
			return MCPError(FString::Printf(
				TEXT("Refusing to remove from '%s': it holds graph nodes. Use asset(action=\"remove_graph_node\"), ")
				TEXT("which detaches the node's links through the graph's schema."),
				*PropertyName));
		}
	}

	FScriptArrayHelper ArrayHelper(ArrayProp, ValuePtr);
	const int32 PreviousNum = ArrayHelper.Num();
	TSet<int32> ToRemove;

	if (bHasIndices)
	{
		for (int32 Slot = 0; Slot < Indices->Num(); ++Slot)
		{
			double Number = 0;
			const TSharedPtr<FJsonValue>& Entry = (*Indices)[Slot];
			if (!Entry.IsValid() || !Entry->TryGetNumber(Number) || Number != FMath::FloorToDouble(Number))
			{
				return MCPError(FString::Printf(TEXT("indices[%d] is not an integer"), Slot));
			}
			if (Number < 0 || Number >= PreviousNum)
			{
				return MCPError(FString::Printf(
					TEXT("indices[%d] = %.0f is out of range: '%s' has %d element(s)"),
					Slot, Number, *PropertyName, PreviousNum));
			}
			ToRemove.Add(static_cast<int32>(Number));
		}
	}
	else
	{
		for (int32 Slot = 0; Slot < Elements->Num(); ++Slot)
		{
			void* Staged = ArrayProp->Inner->AllocateAndInitializeValue();
			FString ElementError;
			if (!MCPJsonProperty::SetJsonOnProperty(ArrayProp->Inner, Staged, (*Elements)[Slot], ElementError))
			{
				ArrayProp->Inner->DestroyAndFreeValue(Staged);
				return MCPError(FString::Printf(
					TEXT("Failed to convert elements[%d] for '%s': %s"), Slot, *PropertyName, *ElementError));
			}
			for (int32 Index = 0; Index < PreviousNum; ++Index)
			{
				if (ArrayProp->Inner->Identical(ArrayHelper.GetRawPtr(Index), Staged, PPF_None))
				{
					ToRemove.Add(Index);
				}
			}
			ArrayProp->Inner->DestroyAndFreeValue(Staged);
		}
	}

	TArray<int32> Removed = ToRemove.Array();
	Removed.Sort();
	TArray<TSharedPtr<FJsonValue>> RemovedIndices;
	for (const int32 Index : Removed)
	{
		RemovedIndices.Add(MakeShared<FJsonValueNumber>(Index));
	}

	const TSharedPtr<FJsonValue> PreviousValue = FMCPJsonSerializer::SerializeValue(ValuePtr, ArrayProp);
	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("propertyName"), PropertyName);
	if (PathInfo.bUsedKeySelector) Result->SetStringField(TEXT("indexedPath"), PathInfo.IndexedPath);
	Result->SetStringField(TEXT("elementType"), ArrayProp->Inner->GetCPPType());
	Result->SetNumberField(TEXT("previousNum"), PreviousNum);
	Result->SetNumberField(TEXT("removedCount"), Removed.Num());
	Result->SetNumberField(TEXT("newNum"), PreviousNum - Removed.Num());
	Result->SetArrayField(TEXT("removedIndices"), RemovedIndices);

	if (Removed.IsEmpty())
	{
		// No value matched: nothing to write, save or roll back.
		MCPSetExisted(Result);
		Result->SetField(TEXT("value"), PreviousValue);
		return MCPResult(Result);
	}

	FString PreviousText;
	ArrayProp->ExportText_Direct(PreviousText, ValuePtr, ValuePtr, LeafOwner, PPF_None);

	FScopedTransaction Transaction(NSLOCTEXT("UEMCPBridge", "RemoveAssetArrayElements", "Remove asset array elements"));
	Asset->Modify();
	if (LeafOwner && LeafOwner != Asset) LeafOwner->Modify();

	for (int32 Cursor = Removed.Num() - 1; Cursor >= 0; --Cursor)
	{
		ArrayHelper.RemoveValues(Removed[Cursor], 1);
	}

	if (LeafOwner && LeafOwner != Asset) LeafOwner->PostEditChange();
	Asset->PostEditChange();
	Asset->MarkPackageDirty();
	MCPNoteBlueprintCDOWrite(OwningBlueprint, PropertyName);

	FString PersistReason;
	const bool bPersisted = MCPPersistAssetWrite(Asset, OwningBlueprint, bSave, PersistReason);

	MCPSetUpdated(Result);
	Result->SetField(TEXT("previousValue"), PreviousValue);
	Result->SetField(TEXT("value"), FMCPJsonSerializer::SerializeValue(ValuePtr, ArrayProp));
	MCPDescribePropertyWritePersistence(Result, Asset, PropertyName, bSave, bPersisted, PersistReason);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), AssetPath);
	Payload->SetStringField(TEXT("propertyName"), PathInfo.bUsedKeySelector ? PathInfo.IndexedPath : PropertyName);
	Payload->SetStringField(TEXT("value"), PreviousText);
	Payload->SetBoolField(TEXT("save"), bSave);
	MCPSetRollback(Result, TEXT("set_asset_property"), Payload);
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// set_texture_settings_by_type (#421)
//
// Apply the canonical compression / sRGB / LOD combo per type group:
//   normal      -> TC_Normalmap,    sRGB=false, TextureGroup::Character_NormalMap fallback
//   grayscale   -> TC_Grayscale,    sRGB=false, TextureGroup::World
//   baseColor   -> TC_Default,      sRGB=true,  TextureGroup::Character
//   hdr         -> TC_HDR,          sRGB=false, TextureGroup::HDR
//
// Params: groups: { normal?: [paths], grayscale?: [paths], baseColor?: [paths], hdr?: [paths] }
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAssetHandlers::SetTextureSettingsByType(const TSharedPtr<FJsonObject>& Params)
{
	const TSharedPtr<FJsonObject>* GroupsObj = nullptr;
	if (!TryGetObjectParam(Params, TEXT("groups"), GroupsObj) || !GroupsObj || !(*GroupsObj).IsValid())
	{
		return MCPError(TEXT("Missing 'groups' object: { normal?: [paths], grayscale?: [paths], baseColor?: [paths], hdr?: [paths] }"));
	}

	struct FProfile
	{
		TextureCompressionSettings Compression;
		bool bSRGB;
		TextureGroup LodGroup;
	};
	static const TMap<FString, FProfile> Profiles = {
		{ TEXT("normal"),    { TC_Normalmap,  false, TEXTUREGROUP_CharacterNormalMap } },
		{ TEXT("grayscale"), { TC_Grayscale,  false, TEXTUREGROUP_World } },
		{ TEXT("baseColor"), { TC_Default,    true,  TEXTUREGROUP_Character } },
		{ TEXT("hdr"),       { TC_HDR,        false, TEXTUREGROUP_Skybox } },
	};

	TArray<TSharedPtr<FJsonValue>> Updated;
	TArray<TSharedPtr<FJsonValue>> Failed;
	// One rollback item per texture, carrying the three properties this action
	// writes, as they stood before the first write to that texture. Keyed by
	// path because a caller may list the same texture under two groups, and
	// bulk_set_asset_properties rejects a duplicate assetPath.
	TArray<TSharedPtr<FJsonValue>> RollbackItems;
	TSet<FString> RollbackSeen;
	const bool bFixSamplers = OptionalBool(Params, TEXT("fixSamplers"), true);
	TArray<UTexture*> ChangedTextures;

	for (const auto& Pair : (*GroupsObj)->Values)
	{
		const FString Group(*Pair.Key);
		const FProfile* Profile = Profiles.Find(Group);
		if (!Profile)
		{
			TSharedPtr<FJsonObject> F = MakeShared<FJsonObject>();
			F->SetStringField(TEXT("group"), Group);
			F->SetStringField(TEXT("error"), TEXT("Unknown group; expected normal, grayscale, baseColor, hdr"));
			Failed.Add(MakeShared<FJsonValueObject>(F));
			continue;
		}
		const TArray<TSharedPtr<FJsonValue>>* Paths = nullptr;
		if (!Pair.Value->TryGetArray(Paths) || !Paths) continue;

		for (const TSharedPtr<FJsonValue>& V : *Paths)
		{
			FString TexPath;
			if (!V->TryGetString(TexPath)) continue;
			UTexture2D* Tex = LoadAssetByPath<UTexture2D>(TexPath);
			if (!Tex)
			{
				TSharedPtr<FJsonObject> F = MakeShared<FJsonObject>();
				F->SetStringField(TEXT("path"), TexPath);
				F->SetStringField(TEXT("error"), TEXT("Texture not found or not a Texture2D"));
				Failed.Add(MakeShared<FJsonValueObject>(F));
				continue;
			}
			const FString TexObjectPath = Tex->GetPathName();
			if (!RollbackSeen.Contains(TexObjectPath))
			{
				RollbackSeen.Add(TexObjectPath);
				TSharedPtr<FJsonObject> Prev = MakeShared<FJsonObject>();
				// UPROPERTY names, and the enumerator spellings the bulk
				// property writer resolves by name.
				Prev->SetStringField(TEXT("CompressionSettings"),
					StaticEnum<TextureCompressionSettings>()->GetNameStringByValue((int64)Tex->CompressionSettings.GetValue()));
				Prev->SetStringField(TEXT("LODGroup"),
					StaticEnum<TextureGroup>()->GetNameStringByValue((int64)Tex->LODGroup.GetValue()));
				Prev->SetBoolField(TEXT("SRGB"), Tex->SRGB != 0);
				TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
				Item->SetStringField(TEXT("assetPath"), TexObjectPath);
				Item->SetObjectField(TEXT("properties"), Prev);
				RollbackItems.Add(MakeShared<FJsonValueObject>(Item));
			}

			Tex->Modify();
			Tex->PreEditChange(nullptr);
			Tex->CompressionSettings = Profile->Compression;
			Tex->SRGB = Profile->bSRGB;
			Tex->LODGroup = Profile->LodGroup;
			Tex->PostEditChange();
			Tex->MarkPackageDirty();
			ChangedTextures.AddUnique(Tex);
			TSharedPtr<FJsonObject> U = MakeShared<FJsonObject>();
			U->SetStringField(TEXT("path"), Tex->GetPathName());
			U->SetStringField(TEXT("group"), Group);
			Updated.Add(MakeShared<FJsonValueObject>(U));
		}
	}

	auto Result = MCPSuccess();
	// Not MCPSetUpdated: it writes a bool named "updated", which is the name
	// this result already uses for the per-texture array.
	Result->SetBoolField(TEXT("unchanged"), Updated.Num() == 0);
	Result->SetArrayField(TEXT("updated"), Updated);
	Result->SetNumberField(TEXT("updatedCount"), Updated.Num());
	if (Failed.Num() > 0)
	{
		Result->SetArrayField(TEXT("failed"), Failed);
		Result->SetNumberField(TEXT("failedCount"), Failed.Num());
	}

	// bulk_set_asset_properties rejects a batch over this size outright, so past
	// it the inverse is a call that cannot execute. Kept in step with
	// MaxBulkPropertyAssets in AssetHandlers_BulkProperties.cpp; that constant
	// is file-local to its own translation unit and cannot be shared without
	// moving it to a header, so the number is asserted here rather than copied
	// silently.
	const int32 MaxBulkRollbackItems = 500;
	if (RollbackItems.Num() > 0 && RollbackItems.Num() <= MaxBulkRollbackItems)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetArrayField(TEXT("items"), RollbackItems);
		// Without this, bulk_set_asset_properties stops at the first item it
		// cannot apply and restores nothing. A rollback should put back
		// everything it still can and report the rest.
		Payload->SetBoolField(TEXT("continueOnError"), true);
		MCPSetRollback(Result, TEXT("bulk_set_asset_properties"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), false);
	}
	else if (RollbackItems.Num() > MaxBulkRollbackItems)
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("This call wrote %d textures. The inverse is one bulk_set_asset_properties call and that action refuses a batch ")
			TEXT("larger than %d, so emitting one here would hand the flow engine a rollback that cannot run. Split the call into ")
			TEXT("batches of %d or fewer to get a working inverse for each."),
			RollbackItems.Num(), MaxBulkRollbackItems, MaxBulkRollbackItems));
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), TEXT("No texture was written, so there is nothing to undo."));
	}
	// The materials sampling these textures, once for the whole batch (#1994).
	// Like the textures, a material whose sampler type changed is left dirty.
	if (ChangedTextures.Num() > 0)
	{
		MCPTextureSamplers::UpdateMaterialsForTextures(Result, ChangedTextures, bFixSamplers, /*bDryRun*/ false, /*bSave*/ false);
	}
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// create_interchange_pipeline (#421)
//
// Spawn a UInterchangeGenericAssetsPipeline asset with the most common
// mesh-import boilerplate already applied, replacing 15+ set_editor_property
// calls per project.
//
// Params: assetPath OR (name + packagePath), meshType ('skeletal' default,
// 'static'), options? (object of overrides on the resulting pipeline).
//
// Uses pure reflection so we don't depend on the InterchangeEditor module.
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAssetHandlers::CreateInterchangePipeline(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	TryGetStringParam(Params, TEXT("assetPath"), AssetPath);
	FString Name, PackagePath;
	if (AssetPath.IsEmpty())
	{
		if (auto Err = RequireString(Params, TEXT("name"), Name)) return Err;
		PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game/Import"));
	}
	else
	{
		FString Package, AssetName;
		AssetPath.Split(TEXT("."), &Package, &AssetName, ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		Name = AssetName;
		PackagePath = FPaths::GetPath(Package);
	}
	const FString MeshType = OptionalString(Params, TEXT("meshType"), TEXT("skeletal")).ToLower();
	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));

	UClass* PipelineClass = FindObject<UClass>(nullptr, TEXT("/Script/InterchangePipelines.InterchangeGenericAssetsPipeline"));
	if (!PipelineClass)
	{
		return MCPPluginUnavailableError(TEXT("InterchangeGenericAssetsPipeline class"), TEXT("Interchange"));
	}

	auto Created = MCPCreateAssetIdempotent<UObject>(Name, PackagePath, OnConflict, TEXT("InterchangePipeline"), PipelineClass, nullptr);
	if (Created.EarlyReturn) return Created.EarlyReturn;
	UObject* NewAsset = Created.Asset;

	// Default mesh-pipeline settings. We write through SetJsonOnProperty so
	// every field stays in sync with the asset's UPROPERTY layout.
	auto SetSubProp = [&](const FString& SubPath, const TCHAR* Field, const TSharedPtr<FJsonValue>& Val) -> bool
	{
		TArray<FString> Parts;
		SubPath.ParseIntoArray(Parts, TEXT("."));
		UStruct* Cur = NewAsset->GetClass();
		void* Container = NewAsset;
		for (const FString& Part : Parts)
		{
			FProperty* P = Cur->FindPropertyByName(FName(*Part));
			if (!P) return false;
			if (FObjectProperty* OP = CastField<FObjectProperty>(P))
			{
				UObject* Sub = OP->GetObjectPropertyValue(OP->ContainerPtrToValuePtr<void>(Container));
				if (!Sub) return false;
				Sub->Modify();
				Container = Sub;
				Cur = Sub->GetClass();
			}
			else if (FStructProperty* SP = CastField<FStructProperty>(P))
			{
				Container = SP->ContainerPtrToValuePtr<void>(Container);
				Cur = SP->Struct;
			}
			else { return false; }
		}
		FProperty* Leaf = Cur->FindPropertyByName(FName(Field));
		if (!Leaf) return false;
		FString E;
		return MCPJsonProperty::SetJsonOnProperty(Leaf, Leaf->ContainerPtrToValuePtr<void>(Container), Val, E);
	};

	auto JBool = [](bool B) { return MakeShared<FJsonValueBoolean>(B); };
	auto JStr  = [](const TCHAR* S) { return MakeShared<FJsonValueString>(S); };

	// Common mesh pipeline defaults (matches the user's Python boilerplate).
	const bool bSkeletal = (MeshType == TEXT("skeletal"));
	SetSubProp(TEXT("CommonMeshesProperties"), TEXT("bRecomputeNormals"), JBool(false));
	SetSubProp(TEXT("CommonMeshesProperties"), TEXT("bRecomputeTangents"), JBool(false));
	SetSubProp(TEXT("CommonMeshesProperties"), TEXT("bUseMikkTSpace"), JBool(true));
	SetSubProp(TEXT("CommonMeshesProperties"), TEXT("bUseHighPrecisionTangentBasis"), JBool(true));
	SetSubProp(TEXT("CommonMeshesProperties"), TEXT("bRemoveDegenerates"), JBool(true));
	SetSubProp(TEXT("CommonMeshesProperties"), TEXT("ForceAllMeshAsType"),
		JStr(bSkeletal ? TEXT("SkeletalMesh") : TEXT("StaticMesh")));
	SetSubProp(TEXT("MeshPipeline"), TEXT("bBuildNanite"), JBool(false));
	SetSubProp(TEXT("MeshPipeline"), TEXT("bImportSkeletalMeshes"), JBool(bSkeletal));
	SetSubProp(TEXT("MeshPipeline"), TEXT("bImportStaticMeshes"), JBool(!bSkeletal));
	SetSubProp(TEXT("MeshPipeline"), TEXT("bCreatePhysicsAsset"), JBool(false));

	// Caller-supplied overrides.
	const TSharedPtr<FJsonObject>* OptionsObj = nullptr;
	int32 OverridesApplied = 0;
	TArray<TSharedPtr<FJsonValue>> OverrideFailures;
	if (TryGetObjectParam(Params, TEXT("options"), OptionsObj) && OptionsObj && (*OptionsObj).IsValid())
	{
		for (const auto& Pair : (*OptionsObj)->Values)
		{
			// Caller key is a dotted path: "MeshPipeline.bImportSkeletalMeshes" etc.
			const FString Key(*Pair.Key);
			int32 Dot = INDEX_NONE;
			Key.FindLastChar('.', Dot);
			if (Dot == INDEX_NONE)
			{
				if (SetSubProp(TEXT(""), *Key, Pair.Value)) ++OverridesApplied;
				else OverrideFailures.Add(MakeShared<FJsonValueString>(Key));
				continue;
			}
			const FString SubPath = Key.Left(Dot);
			const FString Field = Key.RightChop(Dot + 1);
			if (SetSubProp(SubPath, *Field, Pair.Value)) ++OverridesApplied;
			else OverrideFailures.Add(MakeShared<FJsonValueString>(Key));
		}
	}

	NewAsset->PostEditChange();
	FString SaveReason;
	const bool bSaved = SaveAssetPackageChecked(NewAsset, SaveReason);

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("path"), NewAsset->GetPathName());
	Result->SetStringField(TEXT("name"), Name);
	Result->SetStringField(TEXT("meshType"), MeshType);
	Result->SetNumberField(TEXT("overridesApplied"), OverridesApplied);
	if (OverrideFailures.Num() > 0) Result->SetArrayField(TEXT("overrideFailures"), OverrideFailures);
	MCPNoteSaveOutcome(Result, NewAsset->GetPathName(), bSaved, SaveReason);
	MCPSetDeleteAssetRollback(Result, NewAsset->GetPathName());
	return MCPResult(Result);
}


// #760: copy assets and their dependencies into ANOTHER project's Content
// directory - the scripted form of the content browser's Migrate.
//
// This is the half of cross-project work the bridge can actually do. The
// bridge attaches to one editor, so it cannot drive two projects at once; what
// it can do is push assets out of the project it is attached to. Combined with
// project(set_project) + editor(restart_editor), that makes the full round trip
// reachable: attach to the reference project, batch_retarget_animations there,
// migrate the results into the game project, switch back.
//
// Params:
//   assetPaths (string[]) OR assetPath, destinationContentDir (the TARGET
//   project's Content folder), includeDependencies? (default true),
//   onConflict? ("skip" default | "overwrite"), dryRun? (default false)
TSharedPtr<FJsonValue> FAssetHandlers::MigrateAssets(const TSharedPtr<FJsonObject>& Params)
{
	TArray<FString> AssetPaths;
	const TArray<TSharedPtr<FJsonValue>>* PathArray = nullptr;
	if (TryGetArrayParam(Params, TEXT("assetPaths"), PathArray) && PathArray)
	{
		for (const TSharedPtr<FJsonValue>& V : *PathArray)
		{
			FString P;
			if (V.IsValid() && V->TryGetString(P) && !P.IsEmpty()) AssetPaths.Add(P);
		}
	}
	FString Single;
	if (TryGetStringParam(Params, TEXT("assetPath"), Single) && !Single.IsEmpty())
	{
		AssetPaths.AddUnique(Single);
	}
	if (AssetPaths.Num() == 0)
	{
		return MCPError(TEXT("Provide assetPaths (string[]) or assetPath."));
	}

	FString DestContentDir;
	if (auto Err = RequireString(Params, TEXT("destinationContentDir"), DestContentDir)) return Err;
	FPaths::NormalizeDirectoryName(DestContentDir);
	if (!FPaths::DirectoryExists(DestContentDir))
	{
		return MCPError(FString::Printf(
			TEXT("destinationContentDir does not exist: %s. Point it at the TARGET project's Content folder (e.g. D:/Games/MyGame/Content)."),
			*DestContentDir));
	}
	// Migrating into our own Content folder would be a no-op that still reports
	// success, and is almost always a wrong path rather than an intent.
	FString OwnContent = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir());
	FString DestFull = FPaths::ConvertRelativePathToFull(DestContentDir);
	// Normalise both sides: the caller's path arrives with forward slashes and
	// no trailing separator, ProjectContentDir has the platform form and a
	// trailing one, so a raw compare let the no-op case through.
	FPaths::NormalizeDirectoryName(OwnContent);
	FPaths::NormalizeDirectoryName(DestFull);
	if (DestFull.Equals(OwnContent, ESearchCase::IgnoreCase))
	{
		return MCPError(TEXT("destinationContentDir is this project's own Content folder; migrate targets a DIFFERENT project."));
	}
	// The engine aborts, into its message log only, unless the destination is a
	// project's Content folder, so that is checked here and refused out loud.
	{
		TArray<FString> ProjectFiles;
		IFileManager::Get().FindFiles(ProjectFiles, *(FPaths::GetPath(DestFull) / TEXT("*.uproject")), true, false);
		if (ProjectFiles.Num() == 0 || !FPaths::GetCleanFilename(DestFull).Equals(TEXT("Content"), ESearchCase::IgnoreCase))
		{
			return MCPError(FString::Printf(
				TEXT("destinationContentDir must be a project's Content folder, a folder named Content with the .uproject beside it; the engine refuses anything else. Got: %s"),
				*DestContentDir));
		}
	}

	// Resolve every asset before migrating any: a half-done migration with an
	// error at the end is worse than a clean refusal.
	const bool bAllowDirty = OptionalBool(Params, TEXT("allowDirty"), false);
	TArray<FName> PackageNames;
	TArray<TSharedPtr<FJsonValue>> Resolved;
	for (const FString& Path : AssetPaths)
	{
		TSharedPtr<FJsonValue> LoadError;
		UObject* Asset = MCPRequireAssetObject(Path, LoadError);
		if (!Asset) return LoadError;
		UPackage* Package = Asset->GetOutermost();
		const FName PackageName(*Package->GetName());

		// MigratePackages copies files off disk. A package that has never been
		// saved, or has unsaved edits, migrates its LAST SAVED state or nothing
		// at all - and reports neither. Refuse instead.
		FString PackageFile;
		const bool bOnDisk = FPackageName::DoesPackageExist(PackageName.ToString(), &PackageFile);
		if (!bOnDisk)
		{
			return MCPError(FString::Printf(
				TEXT("'%s' has never been saved to disk, so there is no file to migrate. Save it first (asset(save)) - migrate copies files, it does not serialise in-memory state."),
				*Path));
		}
		if (Package->IsDirty() && !bAllowDirty)
		{
			return MCPError(FString::Printf(
				TEXT("'%s' has unsaved changes. Migrating now would copy the last SAVED state and silently omit your edits. Save it first (asset(save)); the engine would prompt to save it before migrating."),
				*Path));
		}

		PackageNames.AddUnique(PackageName);
		TSharedPtr<FJsonObject> R = MakeShared<FJsonObject>();
		R->SetStringField(TEXT("assetPath"), Asset->GetPathName());
		R->SetStringField(TEXT("package"), PackageName.ToString());
		Resolved.Add(MakeShared<FJsonValueObject>(R));
	}

	const bool bIncludeDeps = OptionalBool(Params, TEXT("includeDependencies"), true);
	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));
	if (!OnConflict.Equals(TEXT("skip"), ESearchCase::IgnoreCase) &&
		!OnConflict.Equals(TEXT("overwrite"), ESearchCase::IgnoreCase))
	{
		return MCPError(TEXT("onConflict must be 'skip' or 'overwrite'."));
	}
	const bool bDryRun = OptionalBool(Params, TEXT("dryRun"), false);

	auto Result = MCPSuccess();
	Result->SetArrayField(TEXT("assets"), Resolved);
	Result->SetNumberField(TEXT("packageCount"), PackageNames.Num());
	Result->SetStringField(TEXT("destinationContentDir"), DestContentDir);
	Result->SetBoolField(TEXT("includeDependencies"), bIncludeDeps);
	Result->SetStringField(TEXT("onConflict"), OnConflict);

	if (bDryRun)
	{
		Result->SetBoolField(TEXT("dryRun"), true);
		Result->SetStringField(TEXT("note"), TEXT("Dry run - nothing was copied. Re-run without dryRun to migrate."));
		return MCPResult(Result);
	}

	// MigratePackages first saves every dirty package in the editor with a
	// prompt, and an untitled map opens a modal Save As, so the editor would
	// wait on a dialog nobody can answer.
	TArray<UPackage*> DirtyPackages;
	FEditorFileUtils::GetDirtyWorldPackages(DirtyPackages);
	FEditorFileUtils::GetDirtyContentPackages(DirtyPackages);
	if (DirtyPackages.Num() > 0)
	{
		TArray<FString> DirtyNames;
		for (const UPackage* Package : DirtyPackages)
		{
			if (Package) DirtyNames.AddUnique(Package->GetName());
		}
		return MCPError(FString::Printf(
			TEXT("Migrate saves every unsaved package first and prompts for each, which the bridge cannot answer. Save or discard these first (asset(save_all_dirty), or load a saved level for an untitled map): %s"),
			*FString::Join(DirtyNames, TEXT(", "))));
	}

	FMigrationOptions Options;
	// bPrompt is documented as always false through scripting; setting it would
	// block the bridge on a modal dialog with nobody to answer it.
	Options.bPrompt = false;
	Options.bIgnoreDependencies = !bIncludeDeps;
	Options.AssetConflict = OnConflict.Equals(TEXT("overwrite"), ESearchCase::IgnoreCase)
		? EAssetMigrationConflict::Overwrite
		: EAssetMigrationConflict::Skip;

	FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));
	AssetToolsModule.Get().MigratePackages(PackageNames, DestContentDir, Options);

	// MigratePackages returns void and reports through the message log, so the
	// only honest confirmation is to look for the files afterwards rather than
	// claim success on the call returning.
	int32 Present = 0;
	TArray<TSharedPtr<FJsonValue>> Missing;
	for (const FName& Pkg : PackageNames)
	{
		FString Rel = Pkg.ToString();
		if (Rel.StartsWith(TEXT("/Game/"))) Rel = Rel.RightChop(6);
		const FString Candidate = DestContentDir / Rel + TEXT(".uasset");
		if (FPaths::FileExists(Candidate)) ++Present;
		else Missing.Add(MakeShared<FJsonValueString>(Pkg.ToString()));
	}
	Result->SetNumberField(TEXT("packagesPresentAtDestination"), Present);
	if (Missing.Num() > 0)
	{
		Result->SetArrayField(TEXT("packagesNotFoundAtDestination"), Missing);
		Result->SetStringField(TEXT("note"), TEXT("Some packages were not found at the destination afterwards. With onConflict=skip that is expected when they already existed; otherwise check the Message Log (editor(get_message_log, logName='AssetTools')) for what the migration reported."));
	}
	return MCPResult(Result);
}
