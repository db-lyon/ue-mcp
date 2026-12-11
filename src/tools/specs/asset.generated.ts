// @session independent: Generated parameter declarations from the recorded C++ specs; data only, with no editor state.
// GENERATED FILE - do not edit.
//
// Written by scripts/generate-handler-specs.mjs from tests/golden/handler-specs.json,
// which is recorded from the parameter specs the C++ handlers register with
// (npm run specs:record). To change a parameter, change its RegisterHandler
// spec, re-record, and regenerate (#1057).
import { z } from "zod";
import { makeSpecBp, type HandlerSpecs } from "../../surface/handler-spec.js";

/** The recorded contract of every spec'd asset handler. */
export const handlerSpecs: HandlerSpecs = {
  "add_curvetable_key": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "CurveTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "rowName",
        "type": "string",
        "required": true,
        "description": "Row to key"
      },
      {
        "name": "time",
        "type": "number",
        "required": true,
        "description": "Key time"
      },
      {
        "name": "value",
        "type": "any",
        "required": true,
        "description": "Key value (a number)"
      },
      {
        "name": "interpMode",
        "type": "string",
        "required": false,
        "description": "linear (default) | constant | cubic | none"
      },
      {
        "name": "keyTimeTolerance",
        "type": "number",
        "required": false,
        "description": "How close an existing key must be to be updated rather than added"
      }
    ]
  },
  "add_curvetable_row": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "CurveTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "rowName",
        "type": "string",
        "required": true,
        "description": "Row to add"
      },
      {
        "name": "curveType",
        "type": "string",
        "required": false,
        "description": "simple | rich (default: the table's type, or rich for cubic)",
        "aliases": [
          "mode"
        ]
      },
      {
        "name": "interpMode",
        "type": "string",
        "required": false,
        "description": "linear (default) | constant | cubic | none"
      }
    ]
  },
  "add_datatable_row": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "DataTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "rowName",
        "type": "string",
        "required": true,
        "description": "Row to append or overwrite"
      },
      {
        "name": "row",
        "type": "object",
        "required": true,
        "description": "Row-struct fields to write; fields not named keep their values",
        "aliases": [
          "fields",
          "data"
        ]
      }
    ]
  },
  "add_graph_node": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "EdGraph-backed asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph to author in, by name or unique substring (required when the asset has several graphs)"
      },
      {
        "name": "nodeClass",
        "type": "string",
        "required": false,
        "description": "Class the node action spawns"
      },
      {
        "name": "actionName",
        "type": "string",
        "required": false,
        "description": "Schema menu entry name, or 'category|name'"
      },
      {
        "name": "spawnMode",
        "type": "string",
        "required": false,
        "description": "auto (default) | action | direct"
      },
      {
        "name": "posX",
        "type": "number",
        "required": false,
        "description": "Node X position"
      },
      {
        "name": "posY",
        "type": "number",
        "required": false,
        "description": "Node Y position"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the asset after the edit (default true)",
        "default": true
      }
    ]
  },
  "add_socket": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh, SkeletalMesh or Skeleton asset path"
      },
      {
        "name": "socketName",
        "type": "string",
        "required": true,
        "description": "Socket name"
      },
      {
        "name": "boneName",
        "type": "string",
        "required": false,
        "description": "Bone to attach to (SkeletalMesh and Skeleton, default root)"
      },
      {
        "name": "relativeLocation",
        "type": "vec3",
        "required": false,
        "description": "Socket location relative to its parent"
      },
      {
        "name": "relativeRotation",
        "type": "rotator",
        "required": false,
        "description": "Socket rotation relative to its parent"
      },
      {
        "name": "relativeScale",
        "type": "vec3",
        "required": false,
        "description": "Socket scale"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "skip (default) | update | error"
      }
    ]
  },
  "analyze_mesh_topology": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source LOD (default 0)",
        "minimum": 0
      },
      {
        "name": "keepMaterialSlots",
        "type": "array",
        "required": false,
        "description": "Only triangles of these material slots",
        "items": "integer"
      },
      {
        "name": "excludeMaterialSlots",
        "type": "array",
        "required": false,
        "description": "Leave out triangles of these material slots",
        "items": "integer"
      },
      {
        "name": "weldTolerance",
        "type": "number",
        "required": false,
        "description": "Weld vertices closer than this (cm) before counting edges (default exact position)"
      }
    ]
  },
  "append_asset_array_elements": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Asset path; a Blueprint path writes its generated-class CDO",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": true,
        "description": "Path of the TArray property"
      },
      {
        "name": "elements",
        "type": "array",
        "required": true,
        "description": "Values to append, validated before any is written"
      },
      {
        "name": "unique",
        "type": "boolean",
        "required": false,
        "description": "Skip values already in the array or earlier in elements (default false)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the package after the write (default true)",
        "default": true
      }
    ]
  },
  "apply_mesh_fracture": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh to cut; it is never modified",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "pattern",
        "type": "string",
        "required": false,
        "description": "slice (default) | grid | random"
      },
      {
        "name": "axis",
        "type": "string",
        "required": false,
        "description": "x | y | z (default): the axis slice cuts run across"
      },
      {
        "name": "pieces",
        "type": "integer",
        "required": false,
        "description": "Pieces along axis for slice, at least 2 (default 4)"
      },
      {
        "name": "gridX",
        "type": "integer",
        "required": false,
        "description": "Pieces along X for grid (default 2)"
      },
      {
        "name": "gridY",
        "type": "integer",
        "required": false,
        "description": "Pieces along Y for grid (default 2)"
      },
      {
        "name": "gridZ",
        "type": "integer",
        "required": false,
        "description": "Pieces along Z for grid (default 1)"
      },
      {
        "name": "planeCount",
        "type": "integer",
        "required": false,
        "description": "Random planes to cut with (default 3)"
      },
      {
        "name": "seed",
        "type": "integer",
        "required": false,
        "description": "Seed for plane placement and jitter (default 0); the same seed gives the same pieces"
      },
      {
        "name": "jitter",
        "type": "number",
        "required": false,
        "description": "0 to 0.45, how far a slice or grid cut may wander from even spacing (default 0)"
      },
      {
        "name": "gapWidth",
        "type": "number",
        "required": false,
        "description": "How far apart the halves of each cut are pushed, in centimetres (default 0.01)"
      },
      {
        "name": "fillHoles",
        "type": "boolean",
        "required": false,
        "description": "Cap each piece where the plane cut it (default true)"
      },
      {
        "name": "minPieceTriangles",
        "type": "integer",
        "required": false,
        "description": "Discard pieces with fewer triangles than this (default 4)"
      },
      {
        "name": "outputBasePath",
        "type": "string",
        "required": false,
        "description": "Pieces are written as outputBasePath_00, _01 and on (default '<assetPath>_Piece')"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When a piece asset exists: error (default) | replace"
      },
      {
        "name": "copyMaterialsFromSource",
        "type": "boolean",
        "required": false,
        "description": "Copy the source's material slots onto the written asset (default true)"
      },
      {
        "name": "nanite",
        "type": "string",
        "required": false,
        "description": "inherit (default, match the source) | enable | disable"
      },
      {
        "name": "recomputeNormals",
        "type": "boolean",
        "required": false,
        "description": "Recompute normals on the written mesh (default false)"
      },
      {
        "name": "recomputeTangents",
        "type": "boolean",
        "required": false,
        "description": "Recompute tangents on the written mesh (default false)"
      },
      {
        "name": "lodType",
        "type": "string",
        "required": false,
        "description": "MaxAvailable (default, ignores lodIndex) | HiResSourceModel | SourceModel | RenderData"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "LOD to read when lodType names one (default 0)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the written asset (default true)",
        "default": true
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Run the operation and report the result without writing (default false)",
        "default": false
      }
    ]
  },
  "apply_mesh_hole_fill": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh to read",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "fillMethod",
        "type": "string",
        "required": false,
        "description": "Automatic (default) | MinimalFill | PolygonTriangulation | TriangleFan | PlanarProjection"
      },
      {
        "name": "weldFirst",
        "type": "boolean",
        "required": false,
        "description": "Weld coincident boundary edges before filling (default true)"
      },
      {
        "name": "weldTolerance",
        "type": "number",
        "required": false,
        "description": "How close two boundary edges must be to weld (default 1e-6)"
      },
      {
        "name": "removeDegenerateFirst",
        "type": "boolean",
        "required": false,
        "description": "Drop zero-area triangles before welding and filling (default false)"
      },
      {
        "name": "deleteIsolatedTriangles",
        "type": "boolean",
        "required": false,
        "description": "Delete floating disconnected triangles, whose holes no fill can close (default true)"
      },
      {
        "name": "outputPath",
        "type": "string",
        "required": false,
        "description": "Asset to write (default '<assetPath>_Filled')"
      },
      {
        "name": "inPlace",
        "type": "boolean",
        "required": false,
        "description": "Overwrite assetPath instead of writing a separate asset (default false); not with outputPath, and the one form with no rollback"
      },
      {
        "name": "backupPath",
        "type": "string",
        "required": false,
        "description": "Copy the source here before an inPlace edit, the only way back to the original geometry"
      },
      {
        "name": "lodType",
        "type": "string",
        "required": false,
        "description": "MaxAvailable (default, ignores lodIndex) | HiResSourceModel | SourceModel | RenderData"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "LOD to read when lodType names one (default 0)"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the output asset exists: error (default) | replace"
      },
      {
        "name": "copyMaterialsFromSource",
        "type": "boolean",
        "required": false,
        "description": "Copy the source's material slots onto the written asset (default true)"
      },
      {
        "name": "copyCollisionFromSource",
        "type": "boolean",
        "required": false,
        "description": "Copy the source's simple collision and trace flag onto the written asset (default true)"
      },
      {
        "name": "nanite",
        "type": "string",
        "required": false,
        "description": "inherit (default, match the source) | enable | disable"
      },
      {
        "name": "recomputeNormals",
        "type": "boolean",
        "required": false,
        "description": "Recompute normals on the written mesh (default false)"
      },
      {
        "name": "recomputeTangents",
        "type": "boolean",
        "required": false,
        "description": "Recompute tangents on the written mesh (default false)"
      },
      {
        "name": "removeDegenerates",
        "type": "boolean",
        "required": false,
        "description": "Drop degenerate triangles when writing back into an existing mesh (default false)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the written asset (default true)",
        "default": true
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Run the operation and report the result without writing (default false)",
        "default": false
      }
    ]
  },
  "apply_mesh_mirror": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh to read",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "axis",
        "type": "string",
        "required": false,
        "description": "x (default) | y | z | custom: the mirror plane's normal, through planeOrigin"
      },
      {
        "name": "planeOrigin",
        "type": "vec3",
        "required": false,
        "description": "A point on the mirror plane (default the mesh origin)"
      },
      {
        "name": "planeNormal",
        "type": "vec3",
        "required": false,
        "description": "The mirror plane's normal when axis is custom; a zero vector is refused"
      },
      {
        "name": "applyPlaneCut",
        "type": "boolean",
        "required": false,
        "description": "Remove the geometry on the far side of the plane before reflecting (default true)"
      },
      {
        "name": "flipCutSide",
        "type": "boolean",
        "required": false,
        "description": "Keep the other side of the plane instead (default false)"
      },
      {
        "name": "weldAlongPlane",
        "type": "boolean",
        "required": false,
        "description": "Weld the two halves along the plane (default true)"
      },
      {
        "name": "outputPath",
        "type": "string",
        "required": false,
        "description": "Asset to write (default '<assetPath>_Mirrored')"
      },
      {
        "name": "inPlace",
        "type": "boolean",
        "required": false,
        "description": "Overwrite assetPath instead of writing a separate asset (default false); not with outputPath, and the one form with no rollback"
      },
      {
        "name": "backupPath",
        "type": "string",
        "required": false,
        "description": "Copy the source here before an inPlace edit, the only way back to the original geometry"
      },
      {
        "name": "lodType",
        "type": "string",
        "required": false,
        "description": "MaxAvailable (default, ignores lodIndex) | HiResSourceModel | SourceModel | RenderData"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "LOD to read when lodType names one (default 0)"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the output asset exists: error (default) | replace"
      },
      {
        "name": "copyMaterialsFromSource",
        "type": "boolean",
        "required": false,
        "description": "Copy the source's material slots onto the written asset (default true)"
      },
      {
        "name": "copyCollisionFromSource",
        "type": "boolean",
        "required": false,
        "description": "Copy the source's simple collision and trace flag onto the written asset (default true)"
      },
      {
        "name": "nanite",
        "type": "string",
        "required": false,
        "description": "inherit (default, match the source) | enable | disable"
      },
      {
        "name": "recomputeNormals",
        "type": "boolean",
        "required": false,
        "description": "Recompute normals on the written mesh (default false)"
      },
      {
        "name": "recomputeTangents",
        "type": "boolean",
        "required": false,
        "description": "Recompute tangents on the written mesh (default false)"
      },
      {
        "name": "removeDegenerates",
        "type": "boolean",
        "required": false,
        "description": "Drop degenerate triangles when writing back into an existing mesh (default false)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the written asset (default true)",
        "default": true
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Run the operation and report the result without writing (default false)",
        "default": false
      }
    ]
  },
  "apply_mesh_remesh": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh to read",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "remeshMode",
        "type": "string",
        "required": false,
        "description": "uniform (default, even edge lengths) | adaptive (denser where the surface curves)"
      },
      {
        "name": "targetType",
        "type": "string",
        "required": false,
        "description": "TriangleCount (default) | TargetEdgeLength"
      },
      {
        "name": "targetTriangleCount",
        "type": "integer",
        "required": false,
        "description": "Approximate triangle count to aim for (targetType TriangleCount, default 1000)"
      },
      {
        "name": "targetEdgeLength",
        "type": "number",
        "required": false,
        "description": "Edge length in centimetres to aim for (targetType TargetEdgeLength, default 1)"
      },
      {
        "name": "smoothingType",
        "type": "string",
        "required": false,
        "description": "Uniform | UVPreserving | Mixed (default)"
      },
      {
        "name": "smoothingRate",
        "type": "number",
        "required": false,
        "description": "0 to 1, how far vertices move toward their neighbours each pass (default 0.25)"
      },
      {
        "name": "boundaryConstraint",
        "type": "string",
        "required": false,
        "description": "Fixed | Refine | Free (default) | Ignore"
      },
      {
        "name": "iterations",
        "type": "integer",
        "required": false,
        "description": "Remeshing passes (default: the engine's)"
      },
      {
        "name": "discardAttributes",
        "type": "boolean",
        "required": false,
        "description": "Throw away UVs, normals and material IDs so the remesher moves freely (default false)"
      },
      {
        "name": "reprojectToInputMesh",
        "type": "boolean",
        "required": false,
        "description": "Pull new vertices back onto the original surface each pass (default true)"
      },
      {
        "name": "relativeDensity",
        "type": "number",
        "required": false,
        "description": "-2 to 2, bias toward more or fewer triangles in curved regions (remeshMode adaptive, default 0)"
      },
      {
        "name": "outputPath",
        "type": "string",
        "required": false,
        "description": "Asset to write (default '<assetPath>_Remeshed')"
      },
      {
        "name": "inPlace",
        "type": "boolean",
        "required": false,
        "description": "Overwrite assetPath instead of writing a separate asset (default false); not with outputPath, and the one form with no rollback"
      },
      {
        "name": "backupPath",
        "type": "string",
        "required": false,
        "description": "Copy the source here before an inPlace edit, the only way back to the original geometry"
      },
      {
        "name": "lodType",
        "type": "string",
        "required": false,
        "description": "MaxAvailable (default, ignores lodIndex) | HiResSourceModel | SourceModel | RenderData"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "LOD to read when lodType names one (default 0)"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the output asset exists: error (default) | replace"
      },
      {
        "name": "copyMaterialsFromSource",
        "type": "boolean",
        "required": false,
        "description": "Copy the source's material slots onto the written asset (default true)"
      },
      {
        "name": "copyCollisionFromSource",
        "type": "boolean",
        "required": false,
        "description": "Copy the source's simple collision and trace flag onto the written asset (default true)"
      },
      {
        "name": "nanite",
        "type": "string",
        "required": false,
        "description": "inherit (default, match the source) | enable | disable"
      },
      {
        "name": "recomputeNormals",
        "type": "boolean",
        "required": false,
        "description": "Recompute normals on the written mesh (default false)"
      },
      {
        "name": "recomputeTangents",
        "type": "boolean",
        "required": false,
        "description": "Recompute tangents on the written mesh (default false)"
      },
      {
        "name": "removeDegenerates",
        "type": "boolean",
        "required": false,
        "description": "Drop degenerate triangles when writing back into an existing mesh (default false)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the written asset (default true)",
        "default": true
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Run the operation and report the result without writing (default false)",
        "default": false
      }
    ]
  },
  "apply_mesh_simplify": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh to read",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "simplifyMode",
        "type": "string",
        "required": false,
        "description": "triangleCount (default) | vertexCount | tolerance | edgeLength | clusterEdgeLength | planar | polygroup | editorTriangleCount | editorVertexCount"
      },
      {
        "name": "triangleCount",
        "type": "integer",
        "required": false,
        "description": "Triangle count to reduce to (simplifyMode triangleCount or editorTriangleCount)"
      },
      {
        "name": "vertexCount",
        "type": "integer",
        "required": false,
        "description": "Vertex count to reduce to, at least 4 (simplifyMode vertexCount or editorVertexCount)"
      },
      {
        "name": "tolerance",
        "type": "number",
        "required": false,
        "description": "Furthest in centimetres the surface may drift (simplifyMode tolerance)"
      },
      {
        "name": "edgeLength",
        "type": "number",
        "required": false,
        "description": "Target edge length in centimetres (simplifyMode edgeLength or clusterEdgeLength)"
      },
      {
        "name": "angleThreshold",
        "type": "number",
        "required": false,
        "description": "How far from coplanar still counts as coplanar (simplifyMode planar or polygroup, default 0.001)"
      },
      {
        "name": "method",
        "type": "string",
        "required": false,
        "description": "StandardQEM | VolumePreserving | AttributeAware (default) | AttributeAwareV2"
      },
      {
        "name": "allowSeamCollapse",
        "type": "boolean",
        "required": false,
        "description": "Let the simplifier collapse UV, normal and material seams (default true)"
      },
      {
        "name": "preserveVertexPositions",
        "type": "boolean",
        "required": false,
        "description": "Keep surviving vertices where they are (default false)"
      },
      {
        "name": "autoCompact",
        "type": "boolean",
        "required": false,
        "description": "Close the gaps the collapse leaves in the index space (default true)"
      },
      {
        "name": "outputPath",
        "type": "string",
        "required": false,
        "description": "Asset to write (default '<assetPath>_Simplified')"
      },
      {
        "name": "inPlace",
        "type": "boolean",
        "required": false,
        "description": "Overwrite assetPath instead of writing a separate asset (default false); not with outputPath, and the one form with no rollback"
      },
      {
        "name": "backupPath",
        "type": "string",
        "required": false,
        "description": "Copy the source here before an inPlace edit, the only way back to the original geometry"
      },
      {
        "name": "lodType",
        "type": "string",
        "required": false,
        "description": "MaxAvailable (default, ignores lodIndex) | HiResSourceModel | SourceModel | RenderData"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "LOD to read when lodType names one (default 0)"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the output asset exists: error (default) | replace"
      },
      {
        "name": "copyMaterialsFromSource",
        "type": "boolean",
        "required": false,
        "description": "Copy the source's material slots onto the written asset (default true)"
      },
      {
        "name": "copyCollisionFromSource",
        "type": "boolean",
        "required": false,
        "description": "Copy the source's simple collision and trace flag onto the written asset (default true)"
      },
      {
        "name": "nanite",
        "type": "string",
        "required": false,
        "description": "inherit (default, match the source) | enable | disable"
      },
      {
        "name": "recomputeNormals",
        "type": "boolean",
        "required": false,
        "description": "Recompute normals on the written mesh (default false)"
      },
      {
        "name": "recomputeTangents",
        "type": "boolean",
        "required": false,
        "description": "Recompute tangents on the written mesh (default false)"
      },
      {
        "name": "removeDegenerates",
        "type": "boolean",
        "required": false,
        "description": "Drop degenerate triangles when writing back into an existing mesh (default false)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the written asset (default true)",
        "default": true
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Run the operation and report the result without writing (default false)",
        "default": false
      }
    ]
  },
  "asset_health_check": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Asset to check",
        "aliases": [
          "path"
        ]
      }
    ]
  },
  "asset_size_map": {
    "category": "asset",
    "params": [
      {
        "name": "assetPaths",
        "type": "array",
        "required": false,
        "description": "Root packages or object paths to measure",
        "items": "string"
      },
      {
        "name": "directory",
        "type": "string",
        "required": false,
        "description": "Measure every asset in this folder as its own root instead"
      },
      {
        "name": "recursive",
        "type": "boolean",
        "required": false,
        "description": "With directory, include subfolders (default true)"
      },
      {
        "name": "includeSoft",
        "type": "boolean",
        "required": false,
        "description": "Follow soft references too (default false, as the Size Map does)"
      },
      {
        "name": "topN",
        "type": "integer",
        "required": false,
        "description": "Heaviest packages and direct dependencies listed per root (default 20, at most 500)"
      },
      {
        "name": "pathsTo",
        "type": "array",
        "required": false,
        "description": "Packages to explain: the shortest dependency chain from each root to each, or null when it is not in the closure",
        "items": "string"
      },
      {
        "name": "directBreakdown",
        "type": "boolean",
        "required": false,
        "description": "List each direct dependency with the size of its own closure (default true)"
      },
      {
        "name": "maxPackages",
        "type": "integer",
        "required": false,
        "description": "Stop a closure past this many packages (default 50000)"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "assetPaths"
          ],
          [
            "directory"
          ]
        ]
      }
    ]
  },
  "audit_asset_hygiene": {
    "category": "asset",
    "params": [
      {
        "name": "directory",
        "type": "string",
        "required": false,
        "description": "Content path to sweep, added to directories (default /Game)"
      },
      {
        "name": "directories",
        "type": "array",
        "required": false,
        "description": "Content paths to sweep, mount-rooted such as /Game/Characters (default /Game)",
        "items": "string"
      },
      {
        "name": "recursive",
        "type": "boolean",
        "required": false,
        "description": "Include subfolders (default true)"
      },
      {
        "name": "maxAssets",
        "type": "integer",
        "required": false,
        "description": "Assets the sweep walks before it reports scanTruncated (default 20000, max 200000)"
      },
      {
        "name": "maxIssues",
        "type": "integer",
        "required": false,
        "description": "Findings of each kind to list (default 200); the counts are always complete"
      },
      {
        "name": "checks",
        "type": "array",
        "required": false,
        "description": "unreferenced | brokenReferences | duplicates | naming | redirectors (default all five)",
        "items": "string"
      },
      {
        "name": "classNames",
        "type": "array",
        "required": false,
        "description": "Only these asset class names",
        "items": "string"
      },
      {
        "name": "excludePaths",
        "type": "array",
        "required": false,
        "description": "Skip packages whose name starts with one of these",
        "items": "string"
      },
      {
        "name": "keepPaths",
        "type": "array",
        "required": false,
        "description": "Never report or touch packages whose name starts with one of these, such as a folder loaded by name from config",
        "items": "string"
      },
      {
        "name": "duplicateMethod",
        "type": "string",
        "required": false,
        "description": "content (same class, size and saved hash) | name (same name and class in several folders) | both (default)"
      },
      {
        "name": "namingRules",
        "type": "array",
        "required": false,
        "description": "Naming convention entries",
        "items": "object",
        "fields": [
          {
            "name": "class",
            "type": "string",
            "required": true,
            "description": "Asset class name the registry reports, such as StaticMesh or WidgetBlueprint, not a class path"
          },
          {
            "name": "prefix",
            "type": "string",
            "required": false,
            "description": "Name prefix the class requires"
          },
          {
            "name": "suffix",
            "type": "string",
            "required": false,
            "description": "Name suffix the class requires"
          }
        ]
      },
      {
        "name": "namingRuleMode",
        "type": "string",
        "required": false,
        "description": "merge (default, the caller's rules over the built-in table) | replace"
      },
      {
        "name": "includeWorlds",
        "type": "boolean",
        "required": false,
        "description": "Report maps as unreferenced too (default false)"
      },
      {
        "name": "ignoreRedirectorReferencers",
        "type": "boolean",
        "required": false,
        "description": "Do not count a redirector stub as a referencer (default true)"
      }
    ]
  },
  "bind_cloth_to_section": {
    "category": "asset",
    "params": [
      {
        "name": "skeletalMeshPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": true,
        "description": "Mesh LOD"
      },
      {
        "name": "sectionIndex",
        "type": "integer",
        "required": true,
        "description": "Render section to bind"
      },
      {
        "name": "clothingAsset",
        "type": "string",
        "required": false,
        "description": "Clothing asset by name (optional when the mesh has one)"
      },
      {
        "name": "assetLodIndex",
        "type": "integer",
        "required": false,
        "description": "LOD inside the clothing asset (default: lodIndex, clamped)"
      }
    ]
  },
  "build_garment_proxy_section": {
    "category": "asset",
    "params": [
      {
        "name": "skeletalMeshPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path"
      },
      {
        "name": "garmentSection",
        "type": "integer",
        "required": true,
        "description": "Render section of the garment"
      },
      {
        "name": "maxGapCm",
        "type": "number",
        "required": false,
        "description": "Farthest apart two layers can be and still count as one double wall, in cm, above 0 and at most 50 (default 2)"
      },
      {
        "name": "minOpposition",
        "type": "number",
        "required": false,
        "description": "How opposed the two layers' normals must be, 0 to 1, as minus their dot product (default 0.5)"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source LOD (default 0)"
      },
      {
        "name": "targetEdgeLengthCm",
        "type": "number",
        "required": false,
        "description": "Edge length the sheet is remeshed to, 0.1 to 100 cm (default the garment's longest side / 40, clamped to 0.5 to 8)"
      },
      {
        "name": "maxHolePerimeterCm",
        "type": "number",
        "required": false,
        "description": "Holes with a shorter perimeter are filled; longer ones are openings (neck, arms, hem) and are kept (default 8 x targetEdgeLengthCm)"
      },
      {
        "name": "boundarySmoothingIterations",
        "type": "integer",
        "required": false,
        "description": "Smoothing passes over each opening's outline, 0 to 50 (default 3)"
      },
      {
        "name": "inwardOffsetCm",
        "type": "number",
        "required": false,
        "description": "How far inside the garment's outer surface the sheet sits, 0 to 10 cm (default 0.1)"
      },
      {
        "name": "bodySections",
        "type": "array",
        "required": false,
        "description": "Render sections of the body; when given, sheet vertices inside them count against maxPenetratingVertices",
        "items": "integer"
      },
      {
        "name": "maxDoubleWalledShare",
        "type": "number",
        "required": false,
        "description": "Refuse when more of the sheet than this is still double-walled, 0 to 1 (default 0)"
      },
      {
        "name": "minCoverage",
        "type": "number",
        "required": false,
        "description": "Refuse when the sheet covers less of the garment's surface than this, 0 to 1 (default 0.95)"
      },
      {
        "name": "minTriangleAngleDegrees",
        "type": "number",
        "required": false,
        "description": "Refuse when any sheet triangle has a smaller angle, 0 to 60 (default 10)"
      },
      {
        "name": "maxEdgeLengthSpread",
        "type": "number",
        "required": false,
        "description": "Refuse when the edge lengths' standard deviation over their mean is above this (default 0.45)"
      },
      {
        "name": "maxBoundaryDeviationCm",
        "type": "number",
        "required": false,
        "description": "Refuse when the sheet's outline strays farther than this from the garment's (default 1.5 x targetEdgeLengthCm)"
      },
      {
        "name": "maxSelfIntersections",
        "type": "integer",
        "required": false,
        "description": "Refuse when more pairs of sheet triangles cross than this (default 0)"
      },
      {
        "name": "maxPenetratingVertices",
        "type": "integer",
        "required": false,
        "description": "With bodySections, refuse when more sheet vertices than this are inside the body (default 0)"
      },
      {
        "name": "materialSlotName",
        "type": "string",
        "required": false,
        "description": "Material slot of the new section (default <garment slot>_Proxy); must not exist yet"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Build and validate the sheet and return its quality report without writing",
        "default": false
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the mesh after the rebuild (default true)",
        "default": true
      }
    ]
  },
  "bulk_read_asset_properties": {
    "category": "asset",
    "params": [
      {
        "name": "propertyNames",
        "type": "array",
        "required": true,
        "description": "Property paths to read off every matched asset; dotted paths walk nested structs (max 32)",
        "items": "string"
      },
      {
        "name": "assetPaths",
        "type": "array",
        "required": false,
        "description": "The exact assets to read",
        "items": "string"
      },
      {
        "name": "directory",
        "type": "string",
        "required": false,
        "description": "Content folder to sweep, narrowed by classNames"
      },
      {
        "name": "recursive",
        "type": "boolean",
        "required": false,
        "description": "Include subfolders of directory (default true)"
      },
      {
        "name": "classNames",
        "type": "array",
        "required": false,
        "description": "Only assets of these classes",
        "items": "string"
      },
      {
        "name": "matchSubclasses",
        "type": "boolean",
        "required": false,
        "description": "Also match subclasses of classNames (default true)"
      },
      {
        "name": "where",
        "type": "array",
        "required": false,
        "description": "Predicates evaluated in the editor (max 24)",
        "items": "object",
        "fields": [
          {
            "name": "field",
            "type": "string",
            "required": true,
            "description": "Dot path into the row, e.g. props.CullDistance.Max, className or suspect"
          },
          {
            "name": "op",
            "type": "string",
            "required": false,
            "description": "eq (default), ne, lt, lte, gt, gte, contains, notContains, startsWith, endsWith, in, notIn, exists, notExists, isNull, isNotNull, isTrue, isFalse"
          },
          {
            "name": "value",
            "type": "any",
            "required": false,
            "description": "Operand the op compares against"
          }
        ]
      },
      {
        "name": "whereMode",
        "type": "string",
        "required": false,
        "description": "all (default) | any"
      },
      {
        "name": "suspectOnly",
        "type": "boolean",
        "required": false,
        "description": "Only rows where a requested property is absent or null"
      },
      {
        "name": "groupBy",
        "type": "string",
        "required": false,
        "description": "Dot path to group matches by (max 200 groups)"
      },
      {
        "name": "countBy",
        "type": "array",
        "required": false,
        "description": "Dot paths to build value histograms for (max 8)",
        "items": "string"
      },
      {
        "name": "sampleLimit",
        "type": "integer",
        "required": false,
        "description": "Sample asset names per group (default 5, max 25)"
      },
      {
        "name": "countOnly",
        "type": "boolean",
        "required": false,
        "description": "Return the aggregates without rows"
      },
      {
        "name": "limit",
        "type": "integer",
        "required": false,
        "description": "Rows to return (default 200, max 2000)"
      },
      {
        "name": "startIndex",
        "type": "integer",
        "required": false,
        "description": "First row index, for paging"
      },
      {
        "name": "maxAssets",
        "type": "integer",
        "required": false,
        "description": "Refuse to load more candidates than this (default 2000, max 20000)"
      },
      {
        "name": "outputPath",
        "type": "string",
        "required": false,
        "description": "Write every matched row to this JSON file and return the path instead of the rows"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "assetPaths"
          ],
          [
            "directory"
          ]
        ]
      }
    ]
  },
  "bulk_rename_assets": {
    "category": "asset",
    "params": [
      {
        "name": "renames",
        "type": "array",
        "required": true,
        "description": "Rename descriptors, each exactly one of {sourcePath, destinationPath}, {assetPath, newName} or {sourcePath, newPackagePath, newName}; any other key is refused",
        "items": "object",
        "fields": [
          {
            "name": "sourcePath",
            "type": "string",
            "required": false,
            "description": "Asset to move, with destinationPath or with newPackagePath + newName"
          },
          {
            "name": "destinationPath",
            "type": "string",
            "required": false,
            "description": "Full destination package path including the asset name, e.g. /Game/Props/SM_Rock; a path naming an existing folder is refused"
          },
          {
            "name": "assetPath",
            "type": "string",
            "required": false,
            "description": "Asset to rename in place, with newName"
          },
          {
            "name": "newPackagePath",
            "type": "string",
            "required": false,
            "description": "Destination folder, with sourcePath and newName"
          },
          {
            "name": "newName",
            "type": "string",
            "required": false,
            "description": "New asset name, with assetPath or with sourcePath + newPackagePath"
          }
        ]
      }
    ]
  },
  "bulk_set_asset_properties": {
    "category": "asset",
    "params": [
      {
        "name": "items",
        "type": "array",
        "required": true,
        "description": "Asset updates: [{assetPath, properties}], max 500",
        "items": "object"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the changed packages (default true)",
        "default": true
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Preflight and report without writing (default false)",
        "default": false
      },
      {
        "name": "continueOnError",
        "type": "boolean",
        "required": false,
        "description": "Apply the items that passed preflight instead of aborting the batch (default false)"
      }
    ]
  },
  "bulk_upsert_data_assets": {
    "category": "asset",
    "params": [
      {
        "name": "items",
        "type": "array",
        "required": true,
        "description": "DataAsset descriptors: [{name, packagePath, className, properties?}], max 500",
        "items": "object"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "update (default) | skip | error"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Run the full preflight and report the planned statuses without writing (default false)",
        "default": false
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the changed packages (default true)",
        "default": true
      }
    ]
  },
  "check_uvs": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh or SkeletalMesh asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source LOD to act on (default 0)"
      },
      {
        "name": "requireLightmapChannel",
        "type": "boolean",
        "required": false,
        "description": "Treat a missing lightmap channel as a fault (default true for StaticMesh)"
      },
      {
        "name": "maxOverlapFraction",
        "type": "number",
        "required": false,
        "description": "Overlap above this fraction of the lightmap channel is a fault (default 0.001)"
      },
      {
        "name": "rasterSize",
        "type": "number",
        "required": false,
        "description": "Raster resolution for the overlap estimate (default 512)"
      }
    ]
  },
  "clone_datatable_rows": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "DataTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "clones",
        "type": "array",
        "required": true,
        "description": "1-500 row clone requests; destinations must be unused",
        "items": "object",
        "fields": [
          {
            "name": "sourceRow",
            "type": "string",
            "required": true,
            "description": "Existing row to copy"
          },
          {
            "name": "rowName",
            "type": "string",
            "required": true,
            "description": "Unused destination row name"
          },
          {
            "name": "overrides",
            "type": "object",
            "required": false,
            "description": "Nested or dotted struct field patches; omitted fields are preserved"
          }
        ]
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the table after editing (default true)",
        "default": true
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Validate the entire batch and return proposedRows without changes (default false)",
        "default": false
      }
    ]
  },
  "compare_textures": {
    "category": "asset",
    "params": [
      {
        "name": "assetPathA",
        "type": "string",
        "required": true,
        "description": "First Texture2D",
        "aliases": [
          "a"
        ]
      },
      {
        "name": "assetPathB",
        "type": "string",
        "required": true,
        "description": "Second Texture2D",
        "aliases": [
          "b"
        ]
      }
    ]
  },
  "compile_customizable_object": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "CustomizableObject asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "optimizationLevel",
        "type": "string",
        "required": false,
        "description": "Optimization level enum name, e.g. None or Maximum (default: the compile function's own)"
      },
      {
        "name": "textureCompression",
        "type": "string",
        "required": false,
        "description": "None | Fast | HighQuality"
      }
    ]
  },
  "connect_graph_pins": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "EdGraph-backed asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph to author in, by name or unique substring (required when the asset has several graphs)"
      },
      {
        "name": "sourceNode",
        "type": "string",
        "required": false,
        "description": "Node of the source pin: nodeGuid, node path, name or unique title"
      },
      {
        "name": "sourcePinId",
        "type": "string",
        "required": false,
        "description": "pinId of the source pin (preferred)"
      },
      {
        "name": "sourcePin",
        "type": "string",
        "required": false,
        "description": "Source pin name, when no pinId is given"
      },
      {
        "name": "sourcePinDirection",
        "type": "string",
        "required": false,
        "description": "input | output, to disambiguate sourcePin"
      },
      {
        "name": "targetNode",
        "type": "string",
        "required": false,
        "description": "Node of the target pin"
      },
      {
        "name": "targetPinId",
        "type": "string",
        "required": false,
        "description": "pinId of the target pin"
      },
      {
        "name": "targetPin",
        "type": "string",
        "required": false,
        "description": "Target pin name, when no pinId is given"
      },
      {
        "name": "targetPinDirection",
        "type": "string",
        "required": false,
        "description": "input | output, to disambiguate targetPin"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the asset after the edit (default true)",
        "default": true
      }
    ]
  },
  "create_asset_by_class": {
    "category": "asset",
    "params": [
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Asset name"
      },
      {
        "name": "className",
        "type": "string",
        "required": true,
        "description": "Concrete UObject class: class name with or without the C++ prefix, or a /Script/Module.Class path",
        "aliases": [
          "class"
        ]
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Destination folder (default /Game)"
      },
      {
        "name": "properties",
        "type": "object",
        "required": false,
        "description": "Property values keyed by property name"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the asset already exists: skip (default) returns it untouched | error refuses; it never overwrites"
      }
    ]
  },
  "create_clothing_from_section": {
    "category": "asset",
    "params": [
      {
        "name": "skeletalMeshPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": true,
        "description": "Mesh LOD holding the section"
      },
      {
        "name": "sectionIndex",
        "type": "integer",
        "required": true,
        "description": "Render section whose geometry becomes the simulation mesh"
      },
      {
        "name": "clothingAsset",
        "type": "string",
        "required": false,
        "description": "Name of the new clothing asset (default <Mesh>_Cloth_L<lod>_S<section>); an existing one of that name is returned unchanged"
      },
      {
        "name": "physicsAssetPath",
        "type": "string",
        "required": false,
        "description": "PhysicsAsset whose spheres and capsules become the cloth's collision",
        "aliases": [
          "physicsAsset"
        ]
      },
      {
        "name": "removeFromMesh",
        "type": "boolean",
        "required": false,
        "description": "The editor's Remove from Mesh: disable the source section so it stops rendering, for a proxy section that drives another one (default false)",
        "default": false
      },
      {
        "name": "bind",
        "type": "boolean",
        "required": false,
        "description": "Bind the new asset to the same section through the verified bind (default false)",
        "default": false
      }
    ]
  },
  "create_curvetable": {
    "category": "asset",
    "params": [
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Asset name"
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Destination folder (default /Game/CurveTables)"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "skip (default) returns an existing table; error refuses"
      }
    ],
    "contractExempt": "Creates and saves a CurveTable from the contract name before anything fails"
  },
  "create_customizable_object": {
    "category": "asset",
    "params": [
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Asset name"
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Destination folder (default /Game)"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "skip (default) | error"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the new asset (default true)",
        "default": true
      }
    ]
  },
  "create_data_asset": {
    "category": "asset",
    "params": [
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Asset name"
      },
      {
        "name": "className",
        "type": "string",
        "required": true,
        "description": "UDataAsset subclass: class name with or without the C++ prefix, or a /Script/Module.Class path",
        "aliases": [
          "class"
        ]
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Destination folder (default /Game)"
      },
      {
        "name": "properties",
        "type": "object",
        "required": false,
        "description": "Property values keyed by property name"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the asset already exists: skip (default) returns it untouched | error refuses; it never overwrites"
      }
    ]
  },
  "create_datatable": {
    "category": "asset",
    "params": [
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Asset name"
      },
      {
        "name": "rowStruct",
        "type": "string",
        "required": true,
        "description": "Row struct, e.g. /Script/Module.MyRow or a UserDefinedStruct path"
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Destination folder (default /Game/DataTables)"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the asset already exists: skip (default) returns it untouched | error refuses; it never overwrites"
      },
      {
        "name": "csvString",
        "type": "string",
        "required": false,
        "description": "CSV text to fill the new table from, read by the engine's CSV importer"
      },
      {
        "name": "filePath",
        "type": "string",
        "required": false,
        "description": ".csv file to fill the new table from",
        "aliases": [
          "csvPath"
        ]
      },
      {
        "name": "ignoreExtraFields",
        "type": "boolean",
        "required": false,
        "description": "With csvString or filePath: ignore CSV columns the row struct lacks, as the DataTable Options dialog's Ignore Extra Fields"
      },
      {
        "name": "ignoreMissingFields",
        "type": "boolean",
        "required": false,
        "description": "With csvString or filePath: accept rows missing row-struct fields, as the dialog's Ignore Missing Fields"
      },
      {
        "name": "importKeyField",
        "type": "string",
        "required": false,
        "description": "With csvString or filePath: the column whose values name the rows, as the dialog's Import Key Field"
      }
    ]
  },
  "create_folder": {
    "category": "asset",
    "params": [
      {
        "name": "path",
        "type": "string",
        "required": false,
        "description": "Content folder to create, e.g. /Game/Foo"
      },
      {
        "name": "paths",
        "type": "array",
        "required": false,
        "description": "Content folders to create; combined with path",
        "items": "string"
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "path"
          ],
          [
            "paths"
          ]
        ]
      }
    ],
    "contractExempt": "Creates the folder the contract path names"
  },
  "create_font": {
    "category": "asset",
    "params": [
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Font asset name"
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Folder for the font (default /Game/Fonts)"
      },
      {
        "name": "fontFaces",
        "type": "array",
        "required": true,
        "description": "FontFace asset paths, one typeface entry each",
        "items": "string"
      },
      {
        "name": "typefaceNames",
        "type": "array",
        "required": false,
        "description": "Typeface entry names in fontFaces order, e.g. Regular, Bold, Italic (default: Default, then each face's asset name)",
        "items": "string"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the font exists: skip (default, report it) | error | update (rewrite its default typeface)"
      }
    ]
  },
  "create_interchange_pipeline": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": false,
        "description": "Object path of the new pipeline"
      },
      {
        "name": "name",
        "type": "string",
        "required": false,
        "description": "Pipeline asset name, placed in packagePath"
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Folder for name (default /Game/Import)"
      },
      {
        "name": "meshType",
        "type": "string",
        "required": false,
        "description": "skeletal (default) | static"
      },
      {
        "name": "options",
        "type": "object",
        "required": false,
        "description": "Dotted-path overrides on the new pipeline, e.g. {'MeshPipeline.bBuildNanite': true}"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "skip (default) returns an existing pipeline; error refuses"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "assetPath"
          ],
          [
            "name"
          ]
        ]
      }
    ],
    "contractExempt": "Creates and saves a pipeline asset from the contract path before anything fails"
  },
  "create_render_target_2d": {
    "category": "asset",
    "params": [
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Asset name, without '/' or '.'"
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Destination folder (default /Game)"
      },
      {
        "name": "width",
        "type": "integer",
        "required": false,
        "description": "Pixel width, 1-8192 (default 512)"
      },
      {
        "name": "height",
        "type": "integer",
        "required": false,
        "description": "Pixel height, 1-8192 (default 512)"
      },
      {
        "name": "format",
        "type": "string",
        "required": false,
        "description": "R8 | RG8 | RGBA8 | RGBA8_SRGB | R16F | RG16F | RGBA16F | R32F | RG32F | RGBA32F | RGB10A2 (default RGBA8_SRGB)"
      },
      {
        "name": "clearColor",
        "type": "object",
        "required": false,
        "description": "Linear clear color {r, g, b, a} (default transparent)"
      },
      {
        "name": "generateMips",
        "type": "boolean",
        "required": false,
        "description": "Generate mipmaps automatically (default false)"
      },
      {
        "name": "targetGamma",
        "type": "number",
        "required": false,
        "description": "Target gamma (default 0, the engine behavior)"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the asset already exists: skip (default) returns it untouched | error refuses; it never overwrites"
      }
    ]
  },
  "create_stringtable": {
    "category": "asset",
    "params": [
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Asset name"
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Destination folder (default /Game/StringTables)"
      },
      {
        "name": "namespace",
        "type": "string",
        "required": false,
        "description": "StringTable namespace"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "skip (default) returns an existing table; error refuses"
      }
    ],
    "contractExempt": "Creates and saves a StringTable from the contract name before anything fails"
  },
  "create_subobject": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Asset that owns the new subobject",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "className",
        "type": "string",
        "required": true,
        "description": "Class to instantiate, e.g. a /Script/Module.Class path"
      },
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Subobject name"
      },
      {
        "name": "properties",
        "type": "object",
        "required": false,
        "description": "Property values, validated on a throwaway instance first"
      },
      {
        "name": "outer",
        "type": "string",
        "required": false,
        "description": "asset (default) | package"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "reuse (default) | error"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the owning package (default true)",
        "default": true
      }
    ]
  },
  "create_user_defined_enum": {
    "category": "asset",
    "params": [
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Asset name"
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Destination folder (default /Game)"
      },
      {
        "name": "values",
        "type": "array",
        "required": false,
        "description": "Initial enumerator display names",
        "items": "string"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "skip (default) returns an existing enum; error refuses"
      }
    ],
    "contractExempt": "Creates and saves an enum package from the contract name before anything fails"
  },
  "create_user_defined_struct": {
    "category": "asset",
    "params": [
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Asset name"
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Destination folder (default /Game)"
      },
      {
        "name": "structFields",
        "type": "array",
        "required": false,
        "description": "Initial members; with none the struct keeps its one default member",
        "items": "object",
        "fields": [
          {
            "name": "name",
            "type": "string",
            "required": true,
            "description": "Member display name"
          },
          {
            "name": "type",
            "type": "string",
            "required": false,
            "description": "Type: bool (default), int, int64, float, string, name, text, byte, a struct (Vector, struct:/Game/S.S), an enum, an object class such as Actor, or a container: struct:/Game/S.S[], TArray<int>, Set<Name>, Map<Name,int>"
          }
        ]
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "skip (default) returns an existing struct; error refuses"
      }
    ],
    "contractExempt": "Creates and saves a struct package from the contract name before anything fails"
  },
  "delete_asset": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Asset to delete",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "force",
        "type": "boolean",
        "required": false,
        "description": "Delete even when other packages reference it, closing open editors (default false)"
      }
    ]
  },
  "delete_asset_batch": {
    "category": "asset",
    "params": [
      {
        "name": "assetPaths",
        "type": "array",
        "required": true,
        "description": "Assets to delete",
        "aliases": [
          "paths"
        ],
        "items": "string"
      },
      {
        "name": "force",
        "type": "boolean",
        "required": false,
        "description": "Delete referenced assets too, closing open editors (default false)"
      }
    ]
  },
  "delete_folder": {
    "category": "asset",
    "params": [
      {
        "name": "path",
        "type": "string",
        "required": false,
        "description": "Content folder to delete"
      },
      {
        "name": "paths",
        "type": "array",
        "required": false,
        "description": "Content folders to delete",
        "items": "string"
      },
      {
        "name": "force",
        "type": "boolean",
        "required": false,
        "description": "Also delete the assets inside (default false: only empty folders)"
      }
    ]
  },
  "derive_static_meshes": {
    "category": "asset",
    "params": [
      {
        "name": "items",
        "type": "array",
        "required": true,
        "description": "[{sourcePath, destinationPath}], 1 to 500; the destination must not exist",
        "items": "object"
      },
      {
        "name": "keepMaterialSlots",
        "type": "array",
        "required": false,
        "description": "Keep only the triangles of these material slots in LOD 0 (default keep all)",
        "items": "integer"
      },
      {
        "name": "recomputeNormals",
        "type": "boolean",
        "required": false,
        "description": "LOD 0 build setting; omitted keeps the source's"
      },
      {
        "name": "recomputeTangents",
        "type": "boolean",
        "required": false,
        "description": "LOD 0 build setting; omitted keeps the source's"
      },
      {
        "name": "removeDegenerates",
        "type": "boolean",
        "required": false,
        "description": "LOD 0 build setting; omitted keeps the source's"
      },
      {
        "name": "allowCPUAccess",
        "type": "boolean",
        "required": false,
        "description": "bAllowCPUAccess on the new mesh; omitted keeps the source's"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save each new mesh (default true)"
      }
    ]
  },
  "diagnose_registry": {
    "category": "asset",
    "params": [
      {
        "name": "path",
        "type": "string",
        "required": true,
        "description": "Content path to diagnose"
      },
      {
        "name": "recursive",
        "type": "boolean",
        "required": false,
        "description": "Include subfolders (default true)"
      },
      {
        "name": "reconcile",
        "type": "boolean",
        "required": false,
        "description": "Force a synchronous rescan first, which evicts pending-kill ghosts"
      }
    ]
  },
  "diff_asset": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint, Skeleton or SkeletalMesh to diff from",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "otherPath",
        "type": "string",
        "required": true,
        "description": "Asset of the same class to compare against"
      }
    ]
  },
  "disconnect_graph_pins": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "EdGraph-backed asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph to author in, by name or unique substring (required when the asset has several graphs)"
      },
      {
        "name": "sourceNode",
        "type": "string",
        "required": false,
        "description": "Node of the source pin: nodeGuid, node path, name or unique title"
      },
      {
        "name": "sourcePinId",
        "type": "string",
        "required": false,
        "description": "pinId of the source pin (preferred)"
      },
      {
        "name": "sourcePin",
        "type": "string",
        "required": false,
        "description": "Source pin name, when no pinId is given"
      },
      {
        "name": "sourcePinDirection",
        "type": "string",
        "required": false,
        "description": "input | output, to disambiguate sourcePin"
      },
      {
        "name": "targetNode",
        "type": "string",
        "required": false,
        "description": "Node of the target pin"
      },
      {
        "name": "targetPinId",
        "type": "string",
        "required": false,
        "description": "pinId of the target pin"
      },
      {
        "name": "targetPin",
        "type": "string",
        "required": false,
        "description": "Target pin name, when no pinId is given"
      },
      {
        "name": "targetPinDirection",
        "type": "string",
        "required": false,
        "description": "input | output, to disambiguate targetPin"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the asset after the edit (default true)",
        "default": true
      }
    ]
  },
  "duplicate_asset": {
    "category": "asset",
    "params": [
      {
        "name": "sourcePath",
        "type": "string",
        "required": true,
        "description": "Asset to duplicate"
      },
      {
        "name": "destinationPath",
        "type": "string",
        "required": true,
        "description": "Object path of the copy"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "skip (default) returns an existing destination; error refuses"
      }
    ]
  },
  "edit_collection_entry": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Data asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": true,
        "description": "Path to a TArray of structs or TMap with struct values"
      },
      {
        "name": "entryKey",
        "type": "any",
        "required": true,
        "description": "Existing map key or array key-field value; must match exactly one entry"
      },
      {
        "name": "keyField",
        "type": "string",
        "required": false,
        "description": "Array element field to match, required for arrays (for example WeaponId)"
      },
      {
        "name": "newKey",
        "type": "any",
        "required": false,
        "description": "Clone the selected entry to this unused key; omit to update in place"
      },
      {
        "name": "overrides",
        "type": "object",
        "required": false,
        "description": "Struct fields to patch; nested objects or dotted struct paths, preserving omitted fields"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the package after editing (default true)",
        "default": true
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Validate and return proposedValue without changing the asset (default false)",
        "default": false
      }
    ]
  },
  "edit_user_defined_enum": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "UserDefinedEnum asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "op",
        "type": "string",
        "required": true,
        "description": "add_value | rename_value | remove_value"
      },
      {
        "name": "displayName",
        "type": "string",
        "required": false,
        "description": "Display text for the enumerator (add_value, rename_value)"
      },
      {
        "name": "name",
        "type": "string",
        "required": false,
        "description": "Enumerator to act on by short or display name; add_value uses it as the display name when displayName is omitted"
      },
      {
        "name": "index",
        "type": "number",
        "required": false,
        "description": "Enumerator index for rename_value and remove_value"
      }
    ]
  },
  "edit_user_defined_struct": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "UserDefinedStruct asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "op",
        "type": "string",
        "required": true,
        "description": "add_field | rename_field | set_field_type | remove_field"
      },
      {
        "name": "fieldName",
        "type": "string",
        "required": false,
        "description": "Member by friendly or internal name; add_field names the new member with it"
      },
      {
        "name": "fieldGuid",
        "type": "string",
        "required": false,
        "description": "Member by GUID, stable across renames; wins over fieldName"
      },
      {
        "name": "newDisplayName",
        "type": "string",
        "required": false,
        "description": "New display name for rename_field; add_field falls back to it for the name"
      },
      {
        "name": "type",
        "type": "string",
        "required": false,
        "description": "Type for add_field (default bool) and set_field_type: a scalar, struct, enum or object type, or a container (struct:/Game/S.S[], TArray<int>, Set<Name>, Map<Name,int>). A field's typeSpec from list_struct_fields round-trips"
      }
    ]
  },
  "export_asset": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Asset to export",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "outputPath",
        "type": "string",
        "required": true,
        "description": "File to write; a relative path resolves against the project directory"
      },
      {
        "name": "format",
        "type": "string",
        "required": false,
        "description": "DataTable: json | csv; MaterialInstance: json (resolved parameters and overrides). Meshes pick the exporter from the outputPath extension (.fbx, or .glb/.gltf through the glTF Exporter plugin); a format given for a mesh must match it. Textures use PNG"
      },
      {
        "name": "lod",
        "type": "integer",
        "required": false,
        "description": "Mesh: the LOD to export (default 0). glTF writes that LOD alone; FBX accepts only 0"
      },
      {
        "name": "levelOfDetail",
        "type": "boolean",
        "required": false,
        "description": "FBX mesh: write every LOD as an LOD group (default: the editor's saved FBX export setting)"
      },
      {
        "name": "includeMorphTargets",
        "type": "boolean",
        "required": false,
        "description": "Skeletal mesh, FBX or glTF: include morph targets (default: the exporter's setting)"
      },
      {
        "name": "collision",
        "type": "boolean",
        "required": false,
        "description": "FBX static mesh: write simple collision as UCX meshes (default: the editor's saved FBX export setting)"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Validate and report without importing, writing or saving (default false)",
        "default": false
      },
      {
        "name": "replaceExisting",
        "type": "boolean",
        "required": false,
        "description": "Overwrite the output file (default true)"
      }
    ]
  },
  "export_texture": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Texture2D asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "outputPath",
        "type": "string",
        "required": true,
        "description": "PNG file to write; a relative path resolves against the project directory",
        "aliases": [
          "filePath"
        ]
      }
    ]
  },
  "export_uv_layout": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh or SkeletalMesh asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source LOD to act on (default 0)"
      },
      {
        "name": "channel",
        "type": "number",
        "required": false,
        "description": "Channel to draw (default 0)"
      },
      {
        "name": "outputPath",
        "type": "string",
        "required": false,
        "description": "PNG to write (default under Saved/UVLayouts)"
      },
      {
        "name": "imageSize",
        "type": "number",
        "required": false,
        "description": "PNG edge length (default 1024, max 4096)"
      },
      {
        "name": "showIslands",
        "type": "boolean",
        "required": false,
        "description": "Colour each island separately (default true)"
      },
      {
        "name": "showOverlaps",
        "type": "boolean",
        "required": false,
        "description": "Highlight overlapping texels (default true)"
      },
      {
        "name": "showGrid",
        "type": "boolean",
        "required": false,
        "description": "Draw the unit-square border (default true)"
      }
    ]
  },
  "fill_datatable_from_json": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "DataTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "rows",
        "type": "object",
        "required": false,
        "description": "Rows to upsert: {rowName: {field: value}}"
      },
      {
        "name": "jsonString",
        "type": "string",
        "required": false,
        "description": "The same rows object as JSON text, used when rows is omitted"
      }
    ]
  },
  "fit_rigged_mesh_to_skeleton": {
    "category": "asset",
    "params": [
      {
        "name": "sourceFile",
        "type": "string",
        "required": true,
        "description": "Rigged character to fit: a .glb, .gltf or .fbx file whose bone names match referenceMesh's"
      },
      {
        "name": "referenceMesh",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh on targetSkeleton whose bone hierarchy, frames and height the fit takes"
      },
      {
        "name": "targetSkeleton",
        "type": "string",
        "required": true,
        "description": "Skeleton asset the new meshes use; it must hold every bone of referenceMesh"
      },
      {
        "name": "targetHeight",
        "type": "any",
        "required": false,
        "description": "Height of the fitted character: \"match\" for referenceMesh's height (default), \"source\" for the file's own, or a height in cm"
      },
      {
        "name": "pieceNodes",
        "type": "object",
        "required": false,
        "description": "Map from each output piece name to the file's mesh node names (or material slot names) it holds; omit for one mesh named after the file"
      },
      {
        "name": "destination",
        "type": "string",
        "required": true,
        "description": "Content folder the meshes and their materials are written to, such as /Game/Characters/Boy"
      },
      {
        "name": "namePrefix",
        "type": "string",
        "required": false,
        "description": "Prefix of each mesh's asset name, before the piece name (default SKM_)"
      },
      {
        "name": "replaceExisting",
        "type": "boolean",
        "required": false,
        "description": "Replace a mesh already at an output path when nothing references it (default false)",
        "default": false
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the new meshes and materials (default true)",
        "default": true
      }
    ]
  },
  "fix_asset_hygiene": {
    "category": "asset",
    "params": [
      {
        "name": "fix",
        "type": "string",
        "required": true,
        "description": "naming (rename to the convention) | unreferenced (quarantine or delete)"
      },
      {
        "name": "assetPaths",
        "type": "array",
        "required": false,
        "description": "The exact assets to act on, the safest way to drive it",
        "items": "string"
      },
      {
        "name": "directory",
        "type": "string",
        "required": false,
        "description": "Content path to sweep, added to directories (default /Game)"
      },
      {
        "name": "directories",
        "type": "array",
        "required": false,
        "description": "Content paths to sweep, mount-rooted such as /Game/Characters (default /Game)",
        "items": "string"
      },
      {
        "name": "recursive",
        "type": "boolean",
        "required": false,
        "description": "Include subfolders (default true)"
      },
      {
        "name": "maxAssets",
        "type": "integer",
        "required": false,
        "description": "Assets the sweep walks before it reports scanTruncated (default 20000, max 200000)"
      },
      {
        "name": "classNames",
        "type": "array",
        "required": false,
        "description": "Only these asset class names",
        "items": "string"
      },
      {
        "name": "excludePaths",
        "type": "array",
        "required": false,
        "description": "Skip packages whose name starts with one of these",
        "items": "string"
      },
      {
        "name": "keepPaths",
        "type": "array",
        "required": false,
        "description": "Never report or touch packages whose name starts with one of these, such as a folder loaded by name from config",
        "items": "string"
      },
      {
        "name": "namingRules",
        "type": "array",
        "required": false,
        "description": "Naming convention entries",
        "items": "object",
        "fields": [
          {
            "name": "class",
            "type": "string",
            "required": true,
            "description": "Asset class name the registry reports, such as StaticMesh or WidgetBlueprint, not a class path"
          },
          {
            "name": "prefix",
            "type": "string",
            "required": false,
            "description": "Name prefix the class requires"
          },
          {
            "name": "suffix",
            "type": "string",
            "required": false,
            "description": "Name suffix the class requires"
          }
        ]
      },
      {
        "name": "namingRuleMode",
        "type": "string",
        "required": false,
        "description": "merge (default, the caller's rules over the built-in table) | replace"
      },
      {
        "name": "unreferencedAction",
        "type": "string",
        "required": false,
        "description": "quarantine (default, undoable) | delete (permanent, no rollback)"
      },
      {
        "name": "quarantineFolder",
        "type": "string",
        "required": false,
        "description": "Where quarantined assets move, keeping their folder shape (default /Game/Quarantine)"
      },
      {
        "name": "ignoreRedirectorReferencers",
        "type": "boolean",
        "required": false,
        "description": "Do not count a redirector stub as a referencer (default true)"
      },
      {
        "name": "maxFixes",
        "type": "integer",
        "required": false,
        "description": "Refuse the call past this many assets (default 100)"
      },
      {
        "name": "continueOnError",
        "type": "boolean",
        "required": false,
        "description": "Apply the candidates that passed preflight instead of aborting (default false)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save what changed (default true)",
        "default": true
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Name every asset and destination without changing anything (default TRUE)"
      }
    ]
  },
  "fixup_redirectors": {
    "category": "asset",
    "params": [
      {
        "name": "paths",
        "type": "array",
        "required": true,
        "description": "Redirector packages, or the folders holding them",
        "items": "string"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report the redirectors, referencers and packages it would load and save, and stop (default false)",
        "default": false
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the repointed referencers (default true); false leaves them dirty in memory and keeps every redirector they reference",
        "default": true
      },
      {
        "name": "allowProjectWide",
        "type": "boolean",
        "required": false,
        "description": "Permit a path naming a whole content root (default false)"
      },
      {
        "name": "deleteRedirectors",
        "type": "boolean",
        "required": false,
        "description": "Delete each redirector once nothing references it (default true); false keeps the stubs"
      }
    ]
  },
  "force_reload_asset": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": false,
        "description": "Asset to reload from disk",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "assetPaths",
        "type": "array",
        "required": false,
        "description": "Assets to reload from disk together in one pass, 1-500; use instead of assetPath",
        "items": "string"
      },
      {
        "name": "discardUnsaved",
        "type": "boolean",
        "required": false,
        "description": "Reload even when a package has unsaved changes, discarding them (default false)"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "assetPath"
          ],
          [
            "assetPaths"
          ]
        ]
      }
    ]
  },
  "generate_lightmap_uvs": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source LOD to act on (default 0)"
      },
      {
        "name": "enable",
        "type": "boolean",
        "required": false,
        "description": "Turn lightmap UV generation on (default) or off"
      },
      {
        "name": "sourceChannel",
        "type": "number",
        "required": false,
        "description": "Channel the generator reads (default: the current setting)"
      },
      {
        "name": "destinationChannel",
        "type": "number",
        "required": false,
        "description": "Channel it writes (default: the current setting, or the next free channel)"
      },
      {
        "name": "minLightmapResolution",
        "type": "number",
        "required": false,
        "description": "Packing resolution floor (default 64)"
      },
      {
        "name": "lightmapResolution",
        "type": "number",
        "required": false,
        "description": "The mesh's lightmap resolution"
      },
      {
        "name": "setLightmapCoordinateIndex",
        "type": "boolean",
        "required": false,
        "description": "Point LightMapCoordinateIndex at the destination channel (default true)"
      },
      {
        "name": "force",
        "type": "boolean",
        "required": false,
        "description": "Rebuild even when the settings already match"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the mesh (default true)",
        "default": true
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report without writing",
        "default": false
      },
      {
        "name": "rasterSize",
        "type": "number",
        "required": false,
        "description": "Raster resolution for the result's overlap estimate (default 512)"
      }
    ]
  },
  "generate_mesh_collision": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh whose collision to build or clear",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "op",
        "type": "string",
        "required": false,
        "description": "generate (default) | clear"
      },
      {
        "name": "method",
        "type": "string",
        "required": false,
        "description": "AlignedBoxes | OrientedBoxes | MinimalSpheres | Capsules | ConvexHulls (default) | SweptHulls | MinVolumeShapes | LevelSets | BoundingBox (one box fitted to the whole mesh)"
      },
      {
        "name": "maxConvexHulls",
        "type": "integer",
        "required": false,
        "description": "Convex hulls the decomposition may produce (default 1)"
      },
      {
        "name": "hullTargetFaceCount",
        "type": "integer",
        "required": false,
        "description": "Faces to simplify each hull down to (default 25)"
      },
      {
        "name": "maxShapeCount",
        "type": "integer",
        "required": false,
        "description": "Cap on the shapes produced (default 0, uncapped)"
      },
      {
        "name": "minThickness",
        "type": "number",
        "required": false,
        "description": "Thinnest a shape may be, in centimetres (default 1)"
      },
      {
        "name": "autoDetectSpheres",
        "type": "boolean",
        "required": false,
        "description": "Use a sphere where one fits (default true)"
      },
      {
        "name": "autoDetectBoxes",
        "type": "boolean",
        "required": false,
        "description": "Use a box where one fits (default true)"
      },
      {
        "name": "autoDetectCapsules",
        "type": "boolean",
        "required": false,
        "description": "Use a capsule where one fits (default true)"
      },
      {
        "name": "simplifyHulls",
        "type": "boolean",
        "required": false,
        "description": "Simplify each hull down to hullTargetFaceCount (default true)"
      },
      {
        "name": "removeFullyContainedShapes",
        "type": "boolean",
        "required": false,
        "description": "Drop shapes entirely inside another (default true)"
      },
      {
        "name": "decompositionErrorTolerance",
        "type": "number",
        "required": false,
        "description": "Volume error the decomposition may accept before splitting further (default 0)"
      },
      {
        "name": "decompositionSearchFactor",
        "type": "number",
        "required": false,
        "description": "0 to 1, how hard the decomposition searches for a better split (default 0.5)"
      },
      {
        "name": "sweptHullAxis",
        "type": "string",
        "required": false,
        "description": "X | Y | Z (default) | SmallestBoxDimension | SmallestVolume (method SweptHulls)"
      },
      {
        "name": "markAsCustomized",
        "type": "boolean",
        "required": false,
        "description": "Mark the collision customized so a reimport keeps it (default true)"
      },
      {
        "name": "weldFirst",
        "type": "boolean",
        "required": false,
        "description": "Weld coincident edges before fitting, so unwelded faces fit as one island rather than one shape each (default true)"
      },
      {
        "name": "weldTolerance",
        "type": "number",
        "required": false,
        "description": "How close two edges must be to weld (default 1e-6)"
      },
      {
        "name": "lodType",
        "type": "string",
        "required": false,
        "description": "MaxAvailable (default, ignores lodIndex) | HiResSourceModel | SourceModel | RenderData"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "LOD to read when lodType names one (default 0)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the written asset (default true)",
        "default": true
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Run the operation and report the result without writing (default false)",
        "default": false
      }
    ]
  },
  "generate_skeletal_mesh_lods": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": false,
        "description": "One SkeletalMesh"
      },
      {
        "name": "assetPaths",
        "type": "array",
        "required": false,
        "description": "SkeletalMeshes, at most 500",
        "items": "string"
      },
      {
        "name": "directory",
        "type": "string",
        "required": false,
        "description": "Every SkeletalMesh in this folder"
      },
      {
        "name": "recursive",
        "type": "boolean",
        "required": false,
        "description": "With directory, include subfolders (default true)"
      },
      {
        "name": "lodCount",
        "type": "integer",
        "required": true,
        "description": "Total LODs including LOD 0, 1 to 8"
      },
      {
        "name": "trianglePercentages",
        "type": "array",
        "required": false,
        "description": "Triangle percentage of LOD 0 for each LOD after it, lodCount - 1 values above 0 and at most 100 (default the engine's reduction settings)",
        "items": "number"
      },
      {
        "name": "regenerateImported",
        "type": "boolean",
        "required": false,
        "description": "Also regenerate LODs that were imported rather than generated (default false)"
      },
      {
        "name": "skipExisting",
        "type": "boolean",
        "required": false,
        "description": "Skip a mesh already at lodCount (default true)"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report each mesh's LODs and what would happen without changing anything",
        "default": false
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save each changed mesh (default true)",
        "default": true
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "assetPath"
          ],
          [
            "assetPaths"
          ],
          [
            "directory"
          ]
        ]
      }
    ]
  },
  "get_asset_dependencies": {
    "category": "asset",
    "params": [
      {
        "name": "packages",
        "type": "array",
        "required": false,
        "description": "Package or object paths to look up",
        "aliases": [
          "assetPaths"
        ],
        "items": "string"
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "One package or object path, used when packages is omitted",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "hard",
        "type": "boolean",
        "required": false,
        "description": "Include hard dependencies (default true)"
      },
      {
        "name": "soft",
        "type": "boolean",
        "required": false,
        "description": "Include soft dependencies (default true)"
      }
    ]
  },
  "get_asset_properties": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Asset path; a Blueprint path reads its generated-class CDO",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": false,
        "description": "One property to read; dotted and indexed paths walk structs, arrays and instanced subobjects"
      },
      {
        "name": "includeValues",
        "type": "boolean",
        "required": false,
        "description": "Include each property's value (default true)"
      },
      {
        "name": "valueFormat",
        "type": "string",
        "required": false,
        "description": "text (default, Unreal export text) | json (structured values)"
      },
      {
        "name": "expandDepth",
        "type": "integer",
        "required": false,
        "description": "Inline the properties of subobjects the asset owns to this depth, 0-5 (default 0)"
      },
      {
        "name": "expandExternal",
        "type": "boolean",
        "required": false,
        "description": "Also follow references to other assets when expanding (default false)"
      },
      {
        "name": "maxExpandedObjects",
        "type": "integer",
        "required": false,
        "description": "Cap on expanded objects (default 64)"
      }
    ]
  },
  "get_asset_referencers": {
    "category": "asset",
    "params": [
      {
        "name": "packages",
        "type": "array",
        "required": false,
        "description": "Package or object paths to look up",
        "aliases": [
          "assetPaths"
        ],
        "items": "string"
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "One package or object path, used when packages is omitted",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "includeDetails",
        "type": "boolean",
        "required": false,
        "description": "Classify Blueprint and map/external-actor references, following Blueprint referencers (default false)"
      },
      {
        "name": "maxDepth",
        "type": "integer",
        "required": false,
        "description": "Maximum reference depth for includeDetails (default 2)",
        "minimum": 1,
        "maximum": 8
      },
      {
        "name": "includeMeshInfo",
        "type": "boolean",
        "required": false,
        "description": "Include mesh summary and static mesh collision for each queried asset (default false)"
      }
    ]
  },
  "get_curvetable_keys": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "CurveTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "rowName",
        "type": "string",
        "required": true,
        "description": "Row to read"
      }
    ]
  },
  "get_datatable_row": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "DataTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "rowName",
        "type": "string",
        "required": true,
        "description": "Row to read"
      }
    ]
  },
  "get_mesh_bounds": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh or SkeletalMesh asset path"
      }
    ]
  },
  "get_mesh_collision": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh asset path"
      }
    ]
  },
  "get_mesh_geometry": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh or SkeletalMesh asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "LOD to read (default 0)"
      },
      {
        "name": "sectionIndex",
        "type": "integer",
        "required": false,
        "description": "One render section (omit for every section)"
      },
      {
        "name": "include",
        "type": "array",
        "required": false,
        "description": "positions | uvs | normals | triangles (omit for all four)",
        "items": "string"
      },
      {
        "name": "uvChannel",
        "type": "integer",
        "required": false,
        "description": "UV channel to return (default 0)"
      },
      {
        "name": "dumpToFile",
        "type": "boolean",
        "required": false,
        "description": "Write the geometry JSON to a file instead of returning it"
      },
      {
        "name": "outputPath",
        "type": "string",
        "required": false,
        "description": "File for dumpToFile; relative paths resolve under Saved/"
      }
    ]
  },
  "get_mesh_info": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh or SkeletalMesh asset path"
      }
    ]
  },
  "get_primary_asset_ids": {
    "category": "asset",
    "params": [
      {
        "name": "type",
        "type": "string",
        "required": false,
        "description": "FPrimaryAssetType to list (omit for every type)"
      },
      {
        "name": "maxResults",
        "type": "integer",
        "required": false,
        "description": "Most ids to return (default 1000)"
      }
    ]
  },
  "get_static_mesh_build_settings": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source model (LOD) to read (default 0)"
      }
    ]
  },
  "get_static_mesh_geometry": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh asset path; keep the same path on every snapshot page",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "geometrySource",
        "type": "string",
        "required": true,
        "description": "sourceModel reads the authored MeshDescription; renderData reads built LOD buffers, including Nanite fallback geometry",
        "enum": [
          "sourceModel",
          "renderData"
        ]
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source model or render LOD index (default 0)"
      },
      {
        "name": "elementType",
        "type": "string",
        "required": false,
        "description": "Element table to page (default triangles); read all three tables for a complete capture",
        "enum": [
          "vertices",
          "corners",
          "triangles"
        ]
      },
      {
        "name": "elementOffset",
        "type": "integer",
        "required": false,
        "description": "Offset in the selected table, not an element ID (default 0)",
        "minimum": 0,
        "maximum": 1000000
      },
      {
        "name": "pageSize",
        "type": "integer",
        "required": false,
        "description": "Maximum elements per page (default 256, maximum 512)",
        "minimum": 1,
        "maximum": 512
      },
      {
        "name": "snapshotId",
        "type": "string",
        "required": false,
        "description": "ID from the first response; required for continuation. Omit at offset 0 to capture current data. Cached pages never re-read the asset."
      },
      {
        "name": "dumpToFile",
        "type": "boolean",
        "required": false,
        "description": "Stream the complete snapshot to a JSON file instead of a page (default false); omit elementType, elementOffset and pageSize"
      },
      {
        "name": "outputPath",
        "type": "string",
        "required": false,
        "description": "New .json destination for dumpToFile; relative paths stay under Saved/. Defaults to Saved/UE_MCP/MeshGeometry/<snapshotId>.json. Existing destinations are always refused."
      }
    ]
  },
  "get_stringtable_entry": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StringTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "key",
        "type": "string",
        "required": true,
        "description": "Entry key"
      }
    ]
  },
  "get_text_localization": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Asset holding the Text property; a Blueprint means its class defaults",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": true,
        "description": "Text property, dotted through structs and object references"
      },
      {
        "name": "widgetName",
        "type": "string",
        "required": false,
        "description": "A widget in a Widget Blueprint's tree that owns the property"
      }
    ]
  },
  "get_texture_info": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": false,
        "description": "Texture2D asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "assetPaths",
        "type": "array",
        "required": false,
        "description": "Texture2D asset paths, 1-500; use instead of assetPath",
        "items": "string"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "assetPath"
          ],
          [
            "assetPaths"
          ]
        ]
      }
    ]
  },
  "import_animation": {
    "category": "asset",
    "params": [
      {
        "name": "filePath",
        "type": "string",
        "required": false,
        "description": "Source FBX on disk; exclusive with filePaths",
        "aliases": [
          "filename"
        ]
      },
      {
        "name": "filePaths",
        "type": "array",
        "required": false,
        "description": "Batch: up to 200 FBX files imported into one folder with the same settings",
        "items": "string"
      },
      {
        "name": "name",
        "type": "string",
        "required": false,
        "description": "Asset name for a single filePath (default: the file name)",
        "aliases": [
          "assetName"
        ]
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Destination folder (default /Game/Animations)",
        "aliases": [
          "destinationPath"
        ]
      },
      {
        "name": "skeletonPath",
        "type": "string",
        "required": true,
        "description": "Skeleton the animation targets"
      },
      {
        "name": "importCustomAttribute",
        "type": "boolean",
        "required": false,
        "description": "Import FBX custom attributes as curves (default true)"
      },
      {
        "name": "removeRedundantKeys",
        "type": "boolean",
        "required": false,
        "description": "Strip keys that do not change the value (default true)"
      },
      {
        "name": "importSettings",
        "type": "object",
        "required": false,
        "description": "FbxAnimSequenceImportData or FbxImportUI fields by UPROPERTY name or dotted path"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "filePath"
          ],
          [
            "filePaths"
          ]
        ]
      }
    ]
  },
  "import_curvetable": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "CurveTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "jsonString",
        "type": "string",
        "required": false,
        "description": "JSON rows to replace the table from"
      },
      {
        "name": "csvString",
        "type": "string",
        "required": false,
        "description": "CSV rows to replace the table from"
      },
      {
        "name": "filePath",
        "type": "string",
        "required": false,
        "description": "JSON or CSV file to replace the table from",
        "aliases": [
          "jsonPath",
          "csvPath"
        ]
      },
      {
        "name": "format",
        "type": "string",
        "required": false,
        "description": "json | csv (default: from the file extension)"
      },
      {
        "name": "interpMode",
        "type": "string",
        "required": false,
        "description": "linear (default) | constant | cubic | none"
      }
    ]
  },
  "import_file": {
    "category": "asset",
    "params": [
      {
        "name": "filePath",
        "type": "string",
        "required": true,
        "description": "Source file on disk",
        "aliases": [
          "filename"
        ]
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": true,
        "description": "Destination folder",
        "aliases": [
          "destinationPath"
        ]
      },
      {
        "name": "name",
        "type": "string",
        "required": false,
        "description": "Asset name (default: the file name)",
        "aliases": [
          "assetName"
        ]
      },
      {
        "name": "factoryClass",
        "type": "string",
        "required": false,
        "description": "UFactory subclass by name or /Script path (default: picked by extension)"
      },
      {
        "name": "factoryProperties",
        "type": "object",
        "required": false,
        "description": "Factory properties by UPROPERTY name or dotted path, set before the import"
      },
      {
        "name": "replaceExisting",
        "type": "boolean",
        "required": false,
        "description": "Replace an asset already at the destination (default true)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save each imported asset and report saved per asset (default true; false leaves them dirty)",
        "default": true
      },
      {
        "name": "automated",
        "type": "boolean",
        "required": false,
        "description": "Suppress interactive dialogs (default true)"
      },
      {
        "name": "rowStruct",
        "type": "string",
        "required": false,
        "description": "For a .csv: the DataTable row struct the DataTable Options dialog would ask for (default: the row struct of a DataTable already at the destination). An unattended .csv import with neither is refused"
      },
      {
        "name": "ignoreExtraFields",
        "type": "boolean",
        "required": false,
        "description": "For a .csv with rowStruct: ignore CSV columns the row struct lacks, as the dialog's Ignore Extra Fields"
      },
      {
        "name": "ignoreMissingFields",
        "type": "boolean",
        "required": false,
        "description": "For a .csv with rowStruct: accept rows missing row-struct fields, as the dialog's Ignore Missing Fields"
      },
      {
        "name": "importKeyField",
        "type": "string",
        "required": false,
        "description": "For a .csv with rowStruct: the column whose values name the rows, as the dialog's Import Key Field"
      }
    ]
  },
  "import_font": {
    "category": "asset",
    "params": [
      {
        "name": "filePath",
        "type": "string",
        "required": true,
        "description": "Font file on disk: .ttf, .otf, .ttc or .otc",
        "aliases": [
          "filename"
        ]
      },
      {
        "name": "name",
        "type": "string",
        "required": false,
        "description": "FontFace asset name (default: the file name)",
        "aliases": [
          "assetName"
        ]
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Destination folder (default /Game/Fonts)",
        "aliases": [
          "destinationPath"
        ]
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the face exists: skip (default, report it) | error | replace (reimport its bytes)"
      },
      {
        "name": "hinting",
        "type": "string",
        "required": false,
        "description": "Default (default) | Auto | AutoLight | Monochrome | None"
      },
      {
        "name": "loadingPolicy",
        "type": "string",
        "required": false,
        "description": "LazyLoad (default) | Stream | Inline"
      },
      {
        "name": "createFont",
        "type": "boolean",
        "required": false,
        "description": "Also create <name>_Font, a runtime Font whose Default typeface is this face (default false)"
      }
    ]
  },
  "import_skeletal_mesh": {
    "category": "asset",
    "params": [
      {
        "name": "filePath",
        "type": "string",
        "required": true,
        "description": "Source file on disk",
        "aliases": [
          "filename"
        ]
      },
      {
        "name": "name",
        "type": "string",
        "required": false,
        "description": "Asset name (default: the file name)",
        "aliases": [
          "assetName"
        ]
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Destination folder (default /Game/Meshes)",
        "aliases": [
          "destinationPath"
        ]
      },
      {
        "name": "skeletonPath",
        "type": "string",
        "required": false,
        "description": "Existing Skeleton to target; omit to create one. An invalid path is refused before import"
      },
      {
        "name": "importMaterials",
        "type": "boolean",
        "required": false,
        "description": "Import materials (default true)"
      },
      {
        "name": "importTextures",
        "type": "boolean",
        "required": false,
        "description": "Import textures (default true)"
      },
      {
        "name": "importUniformScale",
        "type": "number",
        "required": false,
        "description": "Uniform import scale (default 1.0); 100 fixes metre-authored FBX"
      },
      {
        "name": "importMorphTargets",
        "type": "boolean",
        "required": false,
        "description": "Import morph targets (default true)"
      },
      {
        "name": "createPhysicsAsset",
        "type": "boolean",
        "required": false,
        "description": "Create a PhysicsAsset (default false)"
      },
      {
        "name": "importAnimations",
        "type": "boolean",
        "required": false,
        "description": "Also import the animations the file carries, bound to the imported skeleton, and read each back under animations (default false)"
      },
      {
        "name": "replaceExisting",
        "type": "boolean",
        "required": false,
        "description": "Replace an asset already at the destination (default true)"
      },
      {
        "name": "importer",
        "type": "string",
        "required": false,
        "description": "auto uses Interchange on 5.8 and later, legacy on older versions; interchange passes an explicit pipeline stack",
        "enum": [
          "auto",
          "interchange",
          "legacy"
        ]
      },
      {
        "name": "keepLodBuildSettings",
        "type": "boolean",
        "required": false,
        "description": "On a re-import over an existing mesh, put each LOD's build settings (recompute normals, remove degenerates, thresholds) back as they were before (default false)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save all imported assets (default false)",
        "default": false
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Validate and report without importing, writing or saving (default false)",
        "default": false
      }
    ]
  },
  "import_static_mesh": {
    "category": "asset",
    "params": [
      {
        "name": "filePath",
        "type": "string",
        "required": true,
        "description": "Source file on disk",
        "aliases": [
          "filename"
        ]
      },
      {
        "name": "name",
        "type": "string",
        "required": false,
        "description": "Asset name (default: the file name)",
        "aliases": [
          "assetName"
        ]
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Destination folder (default /Game/Meshes)",
        "aliases": [
          "destinationPath"
        ]
      },
      {
        "name": "combineMeshes",
        "type": "boolean",
        "required": false,
        "description": "Combine every mesh in the file into one (default false)"
      },
      {
        "name": "importMaterials",
        "type": "boolean",
        "required": false,
        "description": "Import materials (default true)"
      },
      {
        "name": "importTextures",
        "type": "boolean",
        "required": false,
        "description": "Import textures (default true)"
      },
      {
        "name": "generateLightmapUVs",
        "type": "boolean",
        "required": false,
        "description": "Generate lightmap UVs (default true)"
      },
      {
        "name": "importUniformScale",
        "type": "number",
        "required": false,
        "description": "Uniform import scale; 100 fixes metre-authored FBX"
      },
      {
        "name": "vertexColorImportOption",
        "type": "string",
        "required": false,
        "description": "FBX/OBJ vertex colours: replace keeps the file's (default), ignore keeps an existing mesh's or white, override paints vertexOverrideColor",
        "enum": [
          "replace",
          "ignore",
          "override"
        ]
      },
      {
        "name": "vertexOverrideColor",
        "type": "object",
        "required": false,
        "description": "Colour for vertexColorImportOption=override, as {r,g,b,a} 0-1 (default white)"
      }
    ]
  },
  "import_stringtable": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StringTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "filePath",
        "type": "string",
        "required": true,
        "description": "CSV file to merge into the table",
        "aliases": [
          "filename",
          "csvPath"
        ]
      }
    ]
  },
  "import_stringtable_csv": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StringTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "csvPath",
        "type": "string",
        "required": true,
        "description": "CSV file; a relative path resolves against the project directory",
        "aliases": [
          "filePath"
        ]
      },
      {
        "name": "expectedKeys",
        "type": "array",
        "required": false,
        "description": "Keys the CSV must carry, checked before the asset is touched",
        "items": "string"
      },
      {
        "name": "requireExactKeys",
        "type": "boolean",
        "required": false,
        "description": "Also fail when the CSV carries keys expectedKeys does not list (default false)"
      },
      {
        "name": "replaceExisting",
        "type": "boolean",
        "required": false,
        "description": "Remove entries the CSV does not carry (default false)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the table (default true)",
        "default": true
      }
    ]
  },
  "import_texture": {
    "category": "asset",
    "params": [
      {
        "name": "filePath",
        "type": "string",
        "required": true,
        "description": "Source file on disk",
        "aliases": [
          "filename"
        ]
      },
      {
        "name": "name",
        "type": "string",
        "required": false,
        "description": "Asset name (default: the file name)",
        "aliases": [
          "assetName"
        ]
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Destination folder (default /Game/Textures)",
        "aliases": [
          "destinationPath"
        ]
      },
      {
        "name": "sRGB",
        "type": "boolean",
        "required": false,
        "description": "Applied to the imported texture"
      },
      {
        "name": "compressionSettings",
        "type": "string",
        "required": false,
        "description": "Compression setting such as Default, Normalmap, Grayscale, HDR or BC7, applied to the imported texture"
      },
      {
        "name": "lodGroup",
        "type": "string",
        "required": false,
        "description": "Texture LOD group, applied to the imported texture"
      },
      {
        "name": "neverStream",
        "type": "boolean",
        "required": false,
        "description": "Applied to the imported texture"
      },
      {
        "name": "noCompression",
        "type": "boolean",
        "required": false,
        "description": "Factory option: import uncompressed"
      },
      {
        "name": "noAlpha",
        "type": "boolean",
        "required": false,
        "description": "Factory option: drop the alpha channel"
      }
    ]
  },
  "import_texture_batch": {
    "category": "asset",
    "params": [
      {
        "name": "items",
        "type": "array",
        "required": true,
        "description": "Textures to import, 1-500: {filePath, packagePath?, name?, replaceExisting?, preset?: normal|masks|color, settings?: {compressionSettings?, lodGroup?, sRGB?, neverStream?, flipGreenChannel?, maxTextureSize?}}. Settings may also be given directly on each item; direct fields win. All entries are validated before import",
        "items": "object"
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Folder for entries that name none (default /Game/Textures)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save changed assets (default true)",
        "default": true
      },
      {
        "name": "automated",
        "type": "boolean",
        "required": false,
        "description": "Suppress interactive dialogs (default true)"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Validate and report without importing, writing or saving (default false)",
        "default": false
      }
    ]
  },
  "list_asset_sockets": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh, SkeletalMesh or Skeleton asset path"
      }
    ]
  },
  "list_assets": {
    "category": "asset",
    "params": [
      {
        "name": "directory",
        "type": "string",
        "required": false,
        "description": "Content path to list (default /Game)"
      },
      {
        "name": "classFilter",
        "type": "string",
        "required": false,
        "description": "Asset class name, exact or substring",
        "aliases": [
          "typeFilter"
        ]
      },
      {
        "name": "recursive",
        "type": "boolean",
        "required": false,
        "description": "Include subfolders (default true)"
      },
      {
        "name": "cursor",
        "type": "string",
        "required": false,
        "description": "Resume a paged read: pass back the nextCursor from the previous page, unmodified"
      },
      {
        "name": "limit",
        "type": "integer",
        "required": false,
        "description": "Rows per page, 1 to 5000 (default 500)",
        "aliases": [
          "maxResults"
        ]
      },
      {
        "name": "offset",
        "type": "number",
        "required": false,
        "description": "Refused: the row offset was replaced by cursor paging, because a row number cannot report that the folder changed. Use cursor and limit"
      },
      {
        "name": "classPaths",
        "type": "array",
        "required": false,
        "description": "Full class paths such as /Script/Engine.AnimSequence and /Script/Engine.AnimMontage (at most 32)",
        "items": "string"
      },
      {
        "name": "recursiveClasses",
        "type": "boolean",
        "required": false,
        "description": "Include subclasses of classPaths (default true)"
      },
      {
        "name": "nameRegex",
        "type": "string",
        "required": false,
        "description": "Regular expression matched against the asset name (up to 512 characters)"
      },
      {
        "name": "regexIgnoreCase",
        "type": "boolean",
        "required": false,
        "description": "Case-insensitive nameRegex (default true)"
      },
      {
        "name": "skeletonPath",
        "type": "string",
        "required": false,
        "description": "Only assets whose Skeleton registry tag names this skeleton; accepts package or object paths"
      },
      {
        "name": "includeMetadata",
        "type": "boolean",
        "required": false,
        "description": "Include registry metadata: skeletonPath and playLength in seconds; unavailable playLength is null (default false)"
      }
    ]
  },
  "list_curvetable_rows": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "CurveTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "rowFilter",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring filter on row names"
      }
    ]
  },
  "list_enum_values": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "UEnum or UserDefinedEnum asset path",
        "aliases": [
          "path"
        ]
      }
    ]
  },
  "list_locks": {
    "category": "asset",
    "params": []
  },
  "list_skeleton_bones": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh or Skeleton asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "includeTransforms",
        "type": "boolean",
        "required": false,
        "description": "Include rest-pose transforms (default true)"
      },
      {
        "name": "limit",
        "type": "integer",
        "required": false,
        "description": "Bones per page (default every bone)"
      },
      {
        "name": "offset",
        "type": "number",
        "required": false,
        "description": "First bone index of the page (default 0)"
      },
      {
        "name": "includeBones",
        "type": "boolean",
        "required": false,
        "description": "false returns only scaleSummary and boneCount, with no bones (default true)"
      }
    ]
  },
  "list_sockets": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh, SkeletalMesh or Skeleton asset path"
      }
    ]
  },
  "list_stringtable_keys": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StringTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "keyFilter",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring filter on keys"
      }
    ]
  },
  "list_struct_fields": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "UserDefinedStruct asset path",
        "aliases": [
          "path"
        ]
      }
    ]
  },
  "list_textures": {
    "category": "asset",
    "params": [
      {
        "name": "directory",
        "type": "string",
        "required": false,
        "description": "Only textures whose object path starts with this (default /Game/)"
      },
      {
        "name": "cursor",
        "type": "string",
        "required": false,
        "description": "Resume a paged read: pass back the nextCursor from the previous page, unmodified"
      },
      {
        "name": "limit",
        "type": "integer",
        "required": false,
        "description": "Rows per page, 1 to 2000 (default 50)",
        "aliases": [
          "maxResults"
        ]
      }
    ]
  },
  "measure_mesh_geometry": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh or SkeletalMesh asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "LOD to measure (default 0)"
      },
      {
        "name": "sectionIndex",
        "type": "integer",
        "required": false,
        "description": "One render section (omit to measure the whole LOD)"
      }
    ]
  },
  "measure_section_layers": {
    "category": "asset",
    "params": [
      {
        "name": "skeletalMeshPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path"
      },
      {
        "name": "garmentSection",
        "type": "integer",
        "required": true,
        "description": "Render section of the garment"
      },
      {
        "name": "maxGapCm",
        "type": "number",
        "required": false,
        "description": "Farthest apart two layers can be and still count as one double wall, in cm, above 0 and at most 50 (default 2)"
      },
      {
        "name": "minOpposition",
        "type": "number",
        "required": false,
        "description": "How opposed the two layers' normals must be, 0 to 1, as minus their dot product (default 0.5)"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source LOD (default 0)"
      },
      {
        "name": "includeVertexIds",
        "type": "boolean",
        "required": false,
        "description": "List the outer, inner and single-walled vertex IDs (default true)"
      }
    ]
  },
  "measure_section_penetration": {
    "category": "asset",
    "params": [
      {
        "name": "skeletalMeshPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path"
      },
      {
        "name": "garmentSection",
        "type": "integer",
        "required": true,
        "description": "Render section of the garment"
      },
      {
        "name": "bodySections",
        "type": "array",
        "required": true,
        "description": "Render sections of the body the garment must stay outside",
        "items": "integer"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source LOD (default 0)"
      },
      {
        "name": "animationPath",
        "type": "string",
        "required": false,
        "description": "AnimSequence to pose both sections with; omit for the reference pose"
      },
      {
        "name": "time",
        "type": "number",
        "required": false,
        "description": "Seconds into animationPath (default 0)"
      },
      {
        "name": "offset",
        "type": "number",
        "required": false,
        "description": "First penetrating vertex to list, deepest first (default 0)"
      },
      {
        "name": "limit",
        "type": "integer",
        "required": false,
        "description": "Penetrating vertices to list, 0 to 20000 (default 100)"
      }
    ]
  },
  "mesh_boolean": {
    "category": "asset",
    "params": [
      {
        "name": "operation",
        "type": "string",
        "required": true,
        "description": "union | subtract | intersect | trimInside | trimOutside | newPolyGroupInside | newPolyGroupOutside"
      },
      {
        "name": "targetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh being cut; the result inherits its transform, materials, collision and Nanite setting"
      },
      {
        "name": "toolPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh doing the cutting"
      },
      {
        "name": "outputPath",
        "type": "string",
        "required": false,
        "description": "Asset to write (default '<targetPath>_<Operation>')"
      },
      {
        "name": "inPlace",
        "type": "boolean",
        "required": false,
        "description": "Overwrite targetPath instead (default false); not with outputPath, and the only destructive form"
      },
      {
        "name": "targetTransform",
        "type": "object",
        "required": false,
        "description": "Where the target sits for the boolean (default identity)",
        "fields": [
          {
            "name": "location",
            "type": "vec3",
            "required": false,
            "description": "Translation"
          },
          {
            "name": "rotation",
            "type": "rotator",
            "required": false,
            "description": "Rotation"
          },
          {
            "name": "scale",
            "type": "vec3",
            "required": false,
            "description": "Scale (default 1)"
          }
        ]
      },
      {
        "name": "toolTransform",
        "type": "object",
        "required": false,
        "description": "Where the tool sits for the boolean (default identity)",
        "fields": [
          {
            "name": "location",
            "type": "vec3",
            "required": false,
            "description": "Translation"
          },
          {
            "name": "rotation",
            "type": "rotator",
            "required": false,
            "description": "Rotation"
          },
          {
            "name": "scale",
            "type": "vec3",
            "required": false,
            "description": "Scale (default 1)"
          }
        ]
      },
      {
        "name": "lodType",
        "type": "string",
        "required": false,
        "description": "MaxAvailable (default, ignores lodIndex) | HiResSourceModel | SourceModel | RenderData"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "LOD of each input to read when lodType names one (default 0)"
      },
      {
        "name": "fillHoles",
        "type": "boolean",
        "required": false,
        "description": "Close the holes the cut opens (default true)"
      },
      {
        "name": "simplifyOutput",
        "type": "boolean",
        "required": false,
        "description": "Collapse coplanar triangles the boolean introduced (default true)"
      },
      {
        "name": "simplifyPlanarTolerance",
        "type": "number",
        "required": false,
        "description": "How far from coplanar still counts as coplanar when simplifying (default 0.01)"
      },
      {
        "name": "allowEmptyResult",
        "type": "boolean",
        "required": false,
        "description": "Accept a result with no triangles (default false)"
      },
      {
        "name": "recomputeNormals",
        "type": "boolean",
        "required": false,
        "description": "Recompute normals on the written mesh (default false)"
      },
      {
        "name": "recomputeTangents",
        "type": "boolean",
        "required": false,
        "description": "Recompute tangents on the written mesh (default false)"
      },
      {
        "name": "removeDegenerates",
        "type": "boolean",
        "required": false,
        "description": "Drop degenerate triangles when writing back into an existing mesh (default false)"
      },
      {
        "name": "copyCollisionFromTarget",
        "type": "boolean",
        "required": false,
        "description": "Copy the target's simple collision onto the result (default true)"
      },
      {
        "name": "copyMaterialsFromTarget",
        "type": "boolean",
        "required": false,
        "description": "Copy the target's material slots onto the result (default true)"
      },
      {
        "name": "nanite",
        "type": "string",
        "required": false,
        "description": "inherit (default, match the target) | enable | disable"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When outputPath exists: error (default) | replace"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Run the boolean and report the counts without writing (default false)",
        "default": false
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the written asset (default true)",
        "default": true
      }
    ]
  },
  "move_asset": {
    "category": "asset",
    "params": [
      {
        "name": "sourcePath",
        "type": "string",
        "required": false,
        "description": "Asset to rename, together with destinationPath"
      },
      {
        "name": "destinationPath",
        "type": "string",
        "required": false,
        "description": "New object path, together with sourcePath"
      },
      {
        "name": "assetPath",
        "type": "string",
        "required": false,
        "description": "Asset to rename in its own folder, together with newName"
      },
      {
        "name": "newName",
        "type": "string",
        "required": false,
        "description": "New asset name, together with assetPath"
      },
      {
        "name": "force",
        "type": "boolean",
        "required": false,
        "description": "World renames only: merge into a destination that already holds external packages (used by rollback)"
      }
    ]
  },
  "move_folder": {
    "category": "asset",
    "params": [
      {
        "name": "sourcePath",
        "type": "string",
        "required": true,
        "description": "Content folder to move"
      },
      {
        "name": "destinationPath",
        "type": "string",
        "required": true,
        "description": "Content folder to move it to"
      }
    ]
  },
  "offset_section_outward": {
    "category": "asset",
    "params": [
      {
        "name": "skeletalMeshPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path"
      },
      {
        "name": "garmentSection",
        "type": "integer",
        "required": true,
        "description": "Render section of the garment"
      },
      {
        "name": "bodySections",
        "type": "array",
        "required": true,
        "description": "Render sections of the body the garment must stay outside",
        "items": "integer"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source LOD (default 0)"
      },
      {
        "name": "clearance",
        "type": "number",
        "required": false,
        "description": "Gap to leave between garment and body, in cm, 0 to 50 (default 0.5)"
      },
      {
        "name": "smoothingIterations",
        "type": "integer",
        "required": false,
        "description": "Passes that spread each move to its garment neighbours, 0 to 20 (default 2)"
      },
      {
        "name": "maxIterations",
        "type": "number",
        "required": false,
        "description": "Measure and offset rounds before giving up, 1 to 20 (default 6)"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Measure and plan the move without writing",
        "default": false
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the mesh after the rebuild (default true)",
        "default": true
      }
    ]
  },
  "quick_search": {
    "category": "asset",
    "params": [
      {
        "name": "query",
        "type": "string",
        "required": true,
        "description": "Words matched against names, classes and paths; every word must match. A leading BP_, M_ or DT_ keeps names with that prefix, and actor:, asset: or file: keeps one kind"
      },
      {
        "name": "refreshFiles",
        "type": "boolean",
        "required": false,
        "description": "Re-walk Source/ and Config/ now instead of using the listing cached for 2 seconds (default false)"
      },
      {
        "name": "cursor",
        "type": "string",
        "required": false,
        "description": "Resume a paged read: pass back the nextCursor from the previous page, unmodified"
      },
      {
        "name": "limit",
        "type": "integer",
        "required": false,
        "description": "Rows per page, 1 to 200 (default 20)"
      }
    ]
  },
  "read_asset": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Asset path",
        "aliases": [
          "path"
        ]
      }
    ]
  },
  "read_asset_graph": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "EdGraph-backed asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Only graphs whose name contains this"
      },
      {
        "name": "includePins",
        "type": "boolean",
        "required": false,
        "description": "Include each node's pins and links (default true)"
      },
      {
        "name": "maxNodes",
        "type": "number",
        "required": false,
        "description": "Nodes reported per graph (default 500, max 5000)"
      }
    ]
  },
  "read_asset_properties": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Asset path; a Blueprint path reads its generated-class CDO",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": false,
        "description": "One property to read; dotted and indexed paths walk structs, arrays and instanced subobjects"
      },
      {
        "name": "includeValues",
        "type": "boolean",
        "required": false,
        "description": "Include each property's value (default false)"
      },
      {
        "name": "valueFormat",
        "type": "string",
        "required": false,
        "description": "text (default, Unreal export text) | json (structured values)"
      },
      {
        "name": "expandDepth",
        "type": "integer",
        "required": false,
        "description": "Inline the properties of subobjects the asset owns to this depth, 0-5 (default 0)"
      },
      {
        "name": "expandExternal",
        "type": "boolean",
        "required": false,
        "description": "Also follow references to other assets when expanding (default false)"
      },
      {
        "name": "maxExpandedObjects",
        "type": "integer",
        "required": false,
        "description": "Cap on expanded objects (default 64)"
      }
    ]
  },
  "read_cloth_data": {
    "category": "asset",
    "params": [
      {
        "name": "skeletalMeshPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path",
        "aliases": [
          "assetPath"
        ]
      }
    ]
  },
  "read_cloth_weight_map": {
    "category": "asset",
    "params": [
      {
        "name": "skeletalMeshPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "clothingAsset",
        "type": "string",
        "required": false,
        "description": "Clothing asset by name (optional when the mesh has one)"
      },
      {
        "name": "assetLodIndex",
        "type": "integer",
        "required": false,
        "description": "LOD inside the clothing asset (default 0)"
      },
      {
        "name": "mapName",
        "type": "string",
        "required": true,
        "description": "Weight map target: MaxDistance, BackstopDistance, BackstopRadius, AnimDriveStiffness, AnimDriveDamping, TetherEndsMask, or a Chaos target such as EdgeStiffness, Drag or Lift; an unknown name lists the valid ones"
      },
      {
        "name": "offset",
        "type": "number",
        "required": false,
        "description": "First vertex of the page (default 0)"
      },
      {
        "name": "limit",
        "type": "integer",
        "required": false,
        "description": "Values per page (default 1000, at most 10000)"
      },
      {
        "name": "includePositions",
        "type": "boolean",
        "required": false,
        "description": "Also return each vertex's component-space position (default false)",
        "default": false
      }
    ]
  },
  "read_curvetable": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "CurveTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "rowFilter",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring filter on row names"
      }
    ]
  },
  "read_datatable": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "DataTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "rowFilter",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring filter on row names"
      },
      {
        "name": "rowNames",
        "type": "array",
        "required": false,
        "description": "Exact row names to return, in this order; names the table lacks are listed in missingRowNames",
        "items": "string"
      },
      {
        "name": "columns",
        "type": "array",
        "required": false,
        "description": "Row-struct fields to return; each row keeps Name and these fields, and an unknown name is refused with the valid list",
        "items": "string"
      },
      {
        "name": "outputPath",
        "type": "string",
        "required": false,
        "description": "Write the rows to this JSON file instead of returning them; relative paths resolve under Saved/"
      }
    ]
  },
  "read_geometry_cache": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "GeometryCache asset path"
      }
    ]
  },
  "read_import_sources": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Imported asset path",
        "aliases": [
          "path"
        ]
      }
    ]
  },
  "read_mesh_materials": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh or SkeletalMesh asset path"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Only return this LOD mapping; omitted returns every LOD"
      }
    ]
  },
  "read_mesh_normals_report": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh or SkeletalMesh"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source LOD (default 0)",
        "minimum": 0
      },
      {
        "name": "splitAngleDeg",
        "type": "number",
        "required": false,
        "description": "A vertex counts as split when two of its instances' normals differ by more than this (default 1)"
      },
      {
        "name": "maxDiscontinuities",
        "type": "integer",
        "required": false,
        "description": "Most split vertices listed, sharpest first (default 50)",
        "minimum": 0
      }
    ]
  },
  "read_render_target": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "TextureRenderTarget2D asset path, or the object path of a transient target"
      },
      {
        "name": "rgbaChannels",
        "type": "string",
        "required": false,
        "description": "Channels to report, letters from rgba (default rgba)"
      },
      {
        "name": "region",
        "type": "object",
        "required": false,
        "description": "Pixel rectangle {x, y, width, height} to read (default the whole target)"
      },
      {
        "name": "stride",
        "type": "integer",
        "required": false,
        "description": "Sample every Nth pixel in each axis for the stats, 1-1024 (default 1)"
      },
      {
        "name": "points",
        "type": "array",
        "required": false,
        "description": "Pixels [{x, y}] whose exact values to return",
        "items": "object"
      }
    ]
  },
  "read_skeletal_mesh_bone_vertex_bounds": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path"
      },
      {
        "name": "boneNames",
        "type": "array",
        "required": false,
        "description": "Bones to report; omit for every bone that owns at least one vertex",
        "items": "string"
      },
      {
        "name": "minWeight",
        "type": "number",
        "required": false,
        "description": "Count a vertex for every bone weighing at least this much (0 < minWeight <= 1); omit to count each vertex once, for its dominant bone"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source LOD (default 0); generated LODs without source geometry are refused"
      },
      {
        "name": "profileName",
        "type": "string",
        "required": false,
        "description": "Existing skin-weight profile; omit or pass 'default' for the default profile"
      }
    ]
  },
  "read_skeletal_mesh_build_settings": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "LOD to target (default 0); not with allLods"
      },
      {
        "name": "allLods",
        "type": "boolean",
        "required": false,
        "description": "Target every LOD instead of one; not with lodIndex"
      }
    ]
  },
  "read_skeletal_mesh_skin_weights": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path"
      },
      {
        "name": "vertexIndices",
        "type": "array",
        "required": true,
        "description": "Source MeshDescription vertex IDs to read (1-256)",
        "items": "integer"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source LOD (default 0); generated LODs without source geometry are refused"
      },
      {
        "name": "profileName",
        "type": "string",
        "required": false,
        "description": "Existing skin-weight profile; omit or pass 'default' for the default profile"
      }
    ]
  },
  "read_skeletal_mesh_vertices": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path"
      },
      {
        "name": "boneNames",
        "type": "array",
        "required": false,
        "description": "Keep vertices weighted to any of these bones; omit to keep every vertex",
        "items": "string"
      },
      {
        "name": "includeChildBones",
        "type": "boolean",
        "required": false,
        "description": "With boneNames, also select every bone below each named bone (default false)"
      },
      {
        "name": "minWeight",
        "type": "number",
        "required": false,
        "description": "With boneNames, keep a vertex only when its summed weight on the selected bones is at least this (0 < minWeight <= 1; default any positive weight)"
      },
      {
        "name": "box",
        "type": "object",
        "required": false,
        "description": "Keep vertices inside this component-space bind-pose box (inclusive)",
        "fields": [
          {
            "name": "min",
            "type": "vec3",
            "required": true,
            "description": "Box minimum (cm)"
          },
          {
            "name": "max",
            "type": "vec3",
            "required": true,
            "description": "Box maximum (cm)"
          }
        ]
      },
      {
        "name": "include",
        "type": "array",
        "required": false,
        "description": "Data per vertex: any of positions, weights, triangles (default positions and weights)",
        "items": "string"
      },
      {
        "name": "offset",
        "type": "number",
        "required": false,
        "description": "First selected vertex to return (default 0); ignored with dumpToFile"
      },
      {
        "name": "limit",
        "type": "integer",
        "required": false,
        "description": "Selected vertices to return inline, 1 to 20000 (default 2000); ignored with dumpToFile"
      },
      {
        "name": "dumpToFile",
        "type": "boolean",
        "required": false,
        "description": "Write the whole selection to a JSON file and return only the summary"
      },
      {
        "name": "outputPath",
        "type": "string",
        "required": false,
        "description": "File for dumpToFile; relative paths resolve under Saved/ (default Saved/UE_MCP/SkeletalMeshVertices/)"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source LOD (default 0); generated LODs without source geometry are refused"
      },
      {
        "name": "profileName",
        "type": "string",
        "required": false,
        "description": "Existing skin-weight profile; omit or pass 'default' for the default profile"
      }
    ]
  },
  "read_skeletal_mesh_weight_report": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path"
      },
      {
        "name": "sectionIndex",
        "type": "integer",
        "required": false,
        "description": "Render section whose source vertices to select; not with vertexIds"
      },
      {
        "name": "vertexIds",
        "type": "array",
        "required": false,
        "description": "Source vertex IDs to select, any number; not with sectionIndex",
        "items": "integer"
      },
      {
        "name": "boneGroups",
        "type": "array",
        "required": false,
        "description": "Named bone sets to total, such as arms, at most 64",
        "items": "object",
        "fields": [
          {
            "name": "name",
            "type": "string",
            "required": true,
            "description": "Group name, unique"
          },
          {
            "name": "bones",
            "type": "array",
            "required": true,
            "description": "Bones in the group",
            "items": "string"
          },
          {
            "name": "includeChildBones",
            "type": "boolean",
            "required": false,
            "description": "Also count every bone below each named bone (default false)"
          }
        ]
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source LOD (default 0); generated LODs without source geometry are refused"
      },
      {
        "name": "profileName",
        "type": "string",
        "required": false,
        "description": "Existing skin-weight profile; omit or pass 'default' for the default profile"
      },
      {
        "name": "box",
        "type": "object",
        "required": false,
        "description": "Keep only selected vertices whose bind-pose position is inside {min: {x,y,z}, max: {x,y,z}}, in the mesh's component space (cm)",
        "fields": [
          {
            "name": "min",
            "type": "vec3",
            "required": true,
            "description": "Box minimum (cm)"
          },
          {
            "name": "max",
            "type": "vec3",
            "required": true,
            "description": "Box maximum (cm)"
          }
        ]
      },
      {
        "name": "jointBands",
        "type": "object",
        "required": false,
        "description": "{joint, from?: -12, to?: 12, step?: 2, radius?}: the share on the joint's bone and below it in bands of cm along the limb from the joint, with the top other bones per band"
      }
    ]
  },
  "read_stringtable": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StringTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "keyFilter",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring filter on keys"
      }
    ]
  },
  "read_uv_channels": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh or SkeletalMesh asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source LOD to act on (default 0)"
      },
      {
        "name": "channels",
        "type": "array",
        "required": false,
        "description": "Only these channels (omit for every channel)",
        "items": "number"
      },
      {
        "name": "includeIslands",
        "type": "boolean",
        "required": false,
        "description": "Include the per-island breakdown (default true)"
      },
      {
        "name": "includeOverlap",
        "type": "boolean",
        "required": false,
        "description": "Compute the overlapping-area fraction (default true)"
      },
      {
        "name": "rasterSize",
        "type": "number",
        "required": false,
        "description": "Raster resolution for the coverage and overlap estimate (default 512)"
      }
    ]
  },
  "recenter_pivot": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": false,
        "description": "StaticMesh to recenter",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "assetPaths",
        "type": "array",
        "required": false,
        "description": "StaticMeshes to recenter together; the first sets the reference pivot",
        "items": "string"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "assetPath"
          ],
          [
            "assetPaths"
          ]
        ]
      }
    ]
  },
  "regenerate_skeletal_lods": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path"
      },
      {
        "name": "shares",
        "type": "array",
        "required": false,
        "description": "Fraction of LOD 0's triangles each LOD after it keeps, one value above 0 and at most 1 per LOD; more values than the mesh has LODs adds LODs (default halves per existing LOD: 0.5, 0.25, ...)",
        "items": "number"
      },
      {
        "name": "method",
        "type": "string",
        "required": false,
        "description": "Simplifier (default AttributeAware)",
        "enum": [
          "StandardQEM",
          "VolumePreserving",
          "AttributeAware",
          "AttributeAwareV2"
        ]
      },
      {
        "name": "preserveVertexPositions",
        "type": "boolean",
        "required": false,
        "description": "Keep every remaining vertex at a position LOD 0 has, so small parts are not moved by collapses (default false)"
      },
      {
        "name": "allowSeamCollapse",
        "type": "boolean",
        "required": false,
        "description": "Let the simplifier collapse UV and normal seams (default true)"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report each LOD's target triangle count without changing anything",
        "default": false
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the mesh (default true)",
        "default": true
      }
    ]
  },
  "reimport_asset": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Imported asset to rebuild from its source file",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "filePath",
        "type": "string",
        "required": false,
        "description": "New source file to record and reimport from",
        "aliases": [
          "filename"
        ]
      },
      {
        "name": "preserveSettings",
        "type": "boolean",
        "required": false,
        "description": "Texture: put back any compression, LOD group, sRGB, streaming, size, mip, filter or address setting the reimport changed (default true)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the reimported asset's package (default false: it is left dirty)",
        "default": false
      }
    ]
  },
  "reimport_datatable": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "DataTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "jsonPath",
        "type": "string",
        "required": false,
        "description": "JSON file to replace the table from"
      },
      {
        "name": "jsonString",
        "type": "string",
        "required": false,
        "description": "JSON text to replace the table from"
      },
      {
        "name": "csvString",
        "type": "string",
        "required": false,
        "description": "CSV text to replace the table from, read by the engine's CSV importer"
      },
      {
        "name": "filePath",
        "type": "string",
        "required": false,
        "description": ".csv (or .json) file to replace the table from",
        "aliases": [
          "csvPath"
        ]
      },
      {
        "name": "ignoreExtraFields",
        "type": "boolean",
        "required": false,
        "description": "CSV only: ignore columns the row struct lacks, as the DataTable Options dialog's Ignore Extra Fields"
      },
      {
        "name": "ignoreMissingFields",
        "type": "boolean",
        "required": false,
        "description": "CSV only: accept rows missing row-struct fields, as the dialog's Ignore Missing Fields"
      },
      {
        "name": "importKeyField",
        "type": "string",
        "required": false,
        "description": "CSV only: the column whose values name the rows, as the dialog's Import Key Field"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "jsonString"
          ],
          [
            "jsonPath"
          ],
          [
            "csvString"
          ],
          [
            "filePath"
          ]
        ]
      }
    ]
  },
  "reindex_assets_fts": {
    "category": "asset",
    "params": [
      {
        "name": "directory",
        "type": "string",
        "required": false,
        "description": "Content path to rescan (default /Game)"
      }
    ]
  },
  "reload_package": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Asset whose package to reload",
        "aliases": [
          "path"
        ]
      }
    ]
  },
  "remove_asset_array_elements": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Asset path; a Blueprint path writes its generated-class CDO",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": true,
        "description": "Path of the TArray property"
      },
      {
        "name": "indices",
        "type": "array",
        "required": false,
        "description": "Element indices to remove; each must exist",
        "items": "integer"
      },
      {
        "name": "elements",
        "type": "array",
        "required": false,
        "description": "Values to remove; every element equal to one of them goes"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the package after the write (default true)",
        "default": true
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "indices"
          ],
          [
            "elements"
          ]
        ]
      }
    ]
  },
  "remove_clothing_asset": {
    "category": "asset",
    "params": [
      {
        "name": "skeletalMeshPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "clothingAsset",
        "type": "string",
        "required": true,
        "description": "Clothing asset to unbind from every section and remove"
      }
    ]
  },
  "remove_curvetable_row": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "CurveTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "rowName",
        "type": "string",
        "required": true,
        "description": "Row to remove"
      }
    ]
  },
  "remove_datatable_row": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "DataTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "rowName",
        "type": "string",
        "required": false,
        "description": "Single row to remove"
      },
      {
        "name": "rowNames",
        "type": "array",
        "required": false,
        "description": "Rows to remove in one transaction, including clone rollback",
        "items": "string"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save after removing rows (default true)",
        "default": true
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Return wouldRemove, missingRowNames and rowCountAfter without changing the table (default false)",
        "default": false
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "rowName"
          ],
          [
            "rowNames"
          ]
        ]
      }
    ]
  },
  "remove_datatable_rows": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "DataTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "rowNames",
        "type": "array",
        "required": false,
        "description": "1-500 rows to remove; names the table lacks are listed in missingRowNames",
        "items": "string"
      },
      {
        "name": "rowName",
        "type": "string",
        "required": false,
        "description": "One row to remove, in place of rowNames"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save after removing rows (default true)",
        "default": true
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Return wouldRemove, missingRowNames and rowCountAfter without changing the table (default false)",
        "default": false
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "rowName"
          ],
          [
            "rowNames"
          ]
        ]
      }
    ]
  },
  "remove_graph_node": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "EdGraph-backed asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph to author in, by name or unique substring (required when the asset has several graphs)"
      },
      {
        "name": "node",
        "type": "string",
        "required": true,
        "description": "Node to remove: nodeGuid, path, name or unique title"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the asset after the edit (default true)",
        "default": true
      }
    ]
  },
  "remove_skeletal_mesh_section": {
    "category": "asset",
    "params": [
      {
        "name": "skeletalMeshPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path"
      },
      {
        "name": "sectionIndex",
        "type": "integer",
        "required": true,
        "description": "Render section whose geometry to delete from the source LOD"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source LOD (default 0)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the mesh after the rebuild (default true)",
        "default": true
      }
    ]
  },
  "remove_socket": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh, SkeletalMesh or Skeleton asset path"
      },
      {
        "name": "socketName",
        "type": "string",
        "required": true,
        "description": "Socket to remove"
      }
    ]
  },
  "remove_stringtable_entry": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StringTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "key",
        "type": "string",
        "required": true,
        "description": "Entry key"
      }
    ]
  },
  "remove_stringtable_entry_metadata": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StringTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "key",
        "type": "string",
        "required": true,
        "description": "Entry key"
      },
      {
        "name": "metaDataId",
        "type": "string",
        "required": true,
        "description": "Metadata id to remove"
      }
    ]
  },
  "rename_asset": {
    "category": "asset",
    "params": [
      {
        "name": "sourcePath",
        "type": "string",
        "required": false,
        "description": "Asset to rename, together with destinationPath"
      },
      {
        "name": "destinationPath",
        "type": "string",
        "required": false,
        "description": "New object path, together with sourcePath"
      },
      {
        "name": "assetPath",
        "type": "string",
        "required": false,
        "description": "Asset to rename in its own folder, together with newName"
      },
      {
        "name": "newName",
        "type": "string",
        "required": false,
        "description": "New asset name, together with assetPath"
      },
      {
        "name": "force",
        "type": "boolean",
        "required": false,
        "description": "World renames only: merge into a destination that already holds external packages (used by rollback)"
      }
    ]
  },
  "rename_curvetable_row": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "CurveTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "oldName",
        "type": "string",
        "required": true,
        "description": "Row to rename",
        "aliases": [
          "rowName"
        ]
      },
      {
        "name": "newName",
        "type": "string",
        "required": true,
        "description": "New row name"
      }
    ]
  },
  "rename_datatable_row": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "DataTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "oldName",
        "type": "string",
        "required": true,
        "description": "Row to rename",
        "aliases": [
          "rowName"
        ]
      },
      {
        "name": "newName",
        "type": "string",
        "required": true,
        "description": "New row name"
      }
    ]
  },
  "rename_struct_field": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "UserDefinedStruct asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "fieldName",
        "type": "string",
        "required": false,
        "description": "Member by friendly or internal name"
      },
      {
        "name": "fieldGuid",
        "type": "string",
        "required": false,
        "description": "Member by GUID, stable across renames"
      },
      {
        "name": "newDisplayName",
        "type": "string",
        "required": true,
        "description": "New display name; the member GUID is kept"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "fieldName"
          ],
          [
            "fieldGuid"
          ]
        ]
      }
    ]
  },
  "restore_skeletal_mesh_snapshot": {
    "category": "asset",
    "params": [
      {
        "name": "snapshotPath",
        "type": "string",
        "required": true,
        "description": "Snapshot file a garment edit wrote, as its rollback names it"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the mesh after the rebuild (default true)",
        "default": true
      }
    ]
  },
  "restrict_skeletal_mesh_influences": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path"
      },
      {
        "name": "sectionIndex",
        "type": "integer",
        "required": false,
        "description": "Render section whose source vertices to select; not with vertexIds"
      },
      {
        "name": "vertexIds",
        "type": "array",
        "required": false,
        "description": "Source vertex IDs to select, any number; not with sectionIndex",
        "items": "integer"
      },
      {
        "name": "allowedBones",
        "type": "array",
        "required": true,
        "description": "The only bones the selected vertices may stay weighted to",
        "items": "string"
      },
      {
        "name": "includeChildBones",
        "type": "boolean",
        "required": false,
        "description": "Also allow every bone below each allowed bone (default false)"
      },
      {
        "name": "removedWeight",
        "type": "string",
        "required": false,
        "description": "Where weight on other bones goes: nearestAncestor, the closest allowed bone up the hierarchy (default), or proportional, spread over the vertex's remaining allowed weights",
        "enum": [
          "nearestAncestor",
          "proportional"
        ]
      },
      {
        "name": "boneGroups",
        "type": "array",
        "required": false,
        "description": "Named bone sets to total, such as arms, at most 64",
        "items": "object",
        "fields": [
          {
            "name": "name",
            "type": "string",
            "required": true,
            "description": "Group name, unique"
          },
          {
            "name": "bones",
            "type": "array",
            "required": true,
            "description": "Bones in the group",
            "items": "string"
          },
          {
            "name": "includeChildBones",
            "type": "boolean",
            "required": false,
            "description": "Also count every bone below each named bone (default false)"
          }
        ]
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source LOD (default 0); generated LODs without source geometry are refused"
      },
      {
        "name": "profileName",
        "type": "string",
        "required": false,
        "description": "Existing skin-weight profile; omit or pass 'default' for the default profile"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report how many vertices would change and the current shares without writing",
        "default": false
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the mesh after the rebuild (default true)",
        "default": true
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "sectionIndex"
          ],
          [
            "vertexIds"
          ]
        ]
      }
    ]
  },
  "save_all_dirty": {
    "category": "asset",
    "params": [
      {
        "name": "saveMapPackages",
        "type": "boolean",
        "required": false,
        "description": "Include map packages (default true)"
      },
      {
        "name": "saveContentPackages",
        "type": "boolean",
        "required": false,
        "description": "Include content packages (default true)"
      }
    ]
  },
  "save_asset": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": false,
        "description": "Asset to save; omit it and assetPaths to save every dirty asset under /Game",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "assetPaths",
        "type": "array",
        "required": false,
        "description": "Save exactly these loaded packages (asset, object or package paths) and no others; each is reported saved, notDirty or failed",
        "items": "string"
      },
      {
        "name": "force",
        "type": "boolean",
        "required": false,
        "description": "Write the package even when it is not dirty (needs assetPath or assetPaths)"
      }
    ]
  },
  "scale_mesh_geometry": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh to scale",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "factor",
        "type": "number",
        "required": true,
        "description": "Uniform factor, or {x, y, z} per axis; every component must be above 0",
        "orTypes": [
          "vec3"
        ]
      },
      {
        "name": "pivot",
        "type": "vec3",
        "required": false,
        "description": "Mesh-space point that stays fixed (default the mesh origin)"
      },
      {
        "name": "outputPath",
        "type": "string",
        "required": false,
        "description": "Scale a copy written here and leave assetPath untouched (default: scale assetPath in place)"
      },
      {
        "name": "scaleSockets",
        "type": "boolean",
        "required": false,
        "description": "Move socket locations with the geometry (default true)"
      },
      {
        "name": "scaleCollision",
        "type": "boolean",
        "required": false,
        "description": "Scale the simple collision with the geometry (default true)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the mesh after the rebuild (default true)",
        "default": true
      }
    ]
  },
  "search_assets_fts": {
    "category": "asset",
    "params": [
      {
        "name": "query",
        "type": "string",
        "required": true,
        "description": "Words scored against each asset's name, class and path"
      },
      {
        "name": "classFilter",
        "type": "string",
        "required": false,
        "description": "Only assets whose class name contains this"
      },
      {
        "name": "cursor",
        "type": "string",
        "required": false,
        "description": "Resume a paged read: pass back the nextCursor from the previous page, unmodified"
      },
      {
        "name": "limit",
        "type": "integer",
        "required": false,
        "description": "Rows per page, 1 to 2000 (default 50)",
        "aliases": [
          "maxResults"
        ]
      }
    ]
  },
  "semantic_search": {
    "category": "asset",
    "params": [
      {
        "name": "query",
        "type": "string",
        "required": true,
        "description": "Natural-language description of the assets to find"
      },
      {
        "name": "limit",
        "type": "integer",
        "required": false,
        "description": "Most results to return, 1 to 200 (default 20)"
      },
      {
        "name": "directory",
        "type": "string",
        "required": false,
        "description": "Content folder to search within, e.g. /Game/Props (default every indexed folder)"
      },
      {
        "name": "maxDistance",
        "type": "number",
        "required": false,
        "description": "Largest vector distance a match may have (default the plugin's VectorDistanceCutoff)"
      }
    ]
  },
  "semantic_search_index": {
    "category": "asset",
    "params": [
      {
        "name": "assetPaths",
        "type": "array",
        "required": false,
        "description": "Object or package paths to index (default every asset in the indexed folders)",
        "items": "string"
      },
      {
        "name": "force",
        "type": "boolean",
        "required": false,
        "description": "With no assetPaths: clear the index and rebuild every embedding instead of reusing cached ones (default false)"
      }
    ]
  },
  "semantic_search_status": {
    "category": "asset",
    "params": []
  },
  "set_asset_property": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Asset path; a Blueprint path writes its generated-class CDO",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": true,
        "description": "Property path; dotted and indexed paths walk structs, arrays and instanced subobjects"
      },
      {
        "name": "value",
        "type": "any",
        "required": true,
        "description": "Value to write: scalar, object, array or asset path"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the package after the write (default true)",
        "default": true
      }
    ]
  },
  "set_cloth_config": {
    "category": "asset",
    "params": [
      {
        "name": "skeletalMeshPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "properties",
        "type": "object",
        "required": true,
        "description": "Config properties to set by reflection"
      },
      {
        "name": "clothingAsset",
        "type": "string",
        "required": false,
        "description": "Only the clothing asset with this name"
      },
      {
        "name": "configType",
        "type": "string",
        "required": false,
        "description": "Only configs whose class or key contains this"
      }
    ]
  },
  "set_cloth_weight_map": {
    "category": "asset",
    "params": [
      {
        "name": "skeletalMeshPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "clothingAsset",
        "type": "string",
        "required": false,
        "description": "Clothing asset by name (optional when the mesh has one)"
      },
      {
        "name": "assetLodIndex",
        "type": "integer",
        "required": false,
        "description": "LOD inside the clothing asset (default 0)"
      },
      {
        "name": "mapName",
        "type": "string",
        "required": true,
        "description": "Weight map target: MaxDistance, BackstopDistance, BackstopRadius, AnimDriveStiffness, AnimDriveDamping, TetherEndsMask, or a Chaos target such as EdgeStiffness, Drag or Lift; an unknown name lists the valid ones"
      },
      {
        "name": "fill",
        "type": "number",
        "required": false,
        "description": "Set every vertex to this value first"
      },
      {
        "name": "weights",
        "type": "array",
        "required": false,
        "description": "One value per simulation vertex, in vertex order",
        "items": "number"
      },
      {
        "name": "vertexWeights",
        "type": "array",
        "required": false,
        "description": "Values for chosen vertices",
        "items": "object",
        "fields": [
          {
            "name": "index",
            "type": "integer",
            "required": true,
            "description": "Simulation vertex index"
          },
          {
            "name": "value",
            "type": "number",
            "required": true,
            "description": "Value for that vertex"
          }
        ]
      },
      {
        "name": "regions",
        "type": "array",
        "required": false,
        "description": "Regions applied in order after fill, weights and vertexWeights; a vertex must meet every selector a region gives",
        "items": "object",
        "fields": [
          {
            "name": "value",
            "type": "number",
            "required": true,
            "description": "Value the region's vertices take"
          },
          {
            "name": "falloff",
            "type": "number",
            "required": false,
            "description": "Distance in cm over which the value blends into the existing one outside an axis, box or sphere boundary (default 0, a hard edge)",
            "minimum": 0
          },
          {
            "name": "bones",
            "type": "array",
            "required": false,
            "description": "Vertices skinned to these bones",
            "items": "string"
          },
          {
            "name": "minWeight",
            "type": "number",
            "required": false,
            "description": "With bones: the summed skin weight on them a vertex needs (default 0.5)",
            "minimum": 0,
            "maximum": 1
          },
          {
            "name": "axis",
            "type": "string",
            "required": false,
            "description": "Component-space axis for above and below",
            "enum": [
              "x",
              "y",
              "z"
            ]
          },
          {
            "name": "above",
            "type": "number",
            "required": false,
            "description": "With axis: vertices at or above this coordinate"
          },
          {
            "name": "below",
            "type": "number",
            "required": false,
            "description": "With axis: vertices at or below this coordinate"
          },
          {
            "name": "boxMin",
            "type": "array",
            "required": false,
            "description": "Component-space box corner [x, y, z], with boxMax",
            "items": "number"
          },
          {
            "name": "boxMax",
            "type": "array",
            "required": false,
            "description": "Component-space box corner [x, y, z], with boxMin",
            "items": "number"
          },
          {
            "name": "center",
            "type": "array",
            "required": false,
            "description": "Component-space sphere centre [x, y, z], with radius",
            "items": "number"
          },
          {
            "name": "nearBone",
            "type": "string",
            "required": false,
            "description": "Sphere centred on this bone's reference pose, with radius"
          },
          {
            "name": "nearSocket",
            "type": "string",
            "required": false,
            "description": "Sphere centred on this socket, with radius"
          },
          {
            "name": "radius",
            "type": "number",
            "required": false,
            "description": "Sphere radius in cm, with center, nearBone or nearSocket",
            "minimum": 0
          }
        ]
      }
    ]
  },
  "set_curve_keys": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "CurveFloat, CurveVector or CurveLinearColor asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "channel",
        "type": "number",
        "required": false,
        "description": "Channel index to replace: 0 on a CurveFloat, 0-2 on a CurveVector, 0-3 on a CurveLinearColor (default 0)"
      },
      {
        "name": "channelName",
        "type": "string",
        "required": false,
        "description": "Channel to replace by name, instead of channel: Value, X/Y/Z or R/G/B/A"
      },
      {
        "name": "keys",
        "type": "array",
        "required": true,
        "description": "Replacement keys, [] to clear: [{time, value, interpMode? (cubic default, linear, constant, none), tangentMode? (auto|smartAuto|user|break|none), tangentWeightMode? (none|arrive|leave|both), arriveTangent?, leaveTangent?, arriveTangentWeight?, leaveTangentWeight?}]. A tangent given without tangentMode is kept as a user tangent",
        "items": "object"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the package (default true); false leaves it dirty",
        "default": true
      }
    ]
  },
  "set_curvetable_keys": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "CurveTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "rowName",
        "type": "string",
        "required": true,
        "description": "Row whose keys to replace"
      },
      {
        "name": "keys",
        "type": "array",
        "required": true,
        "description": "Replacement keys: [{time, value, interpMode?, arriveTangent?, leaveTangent?}]",
        "items": "object"
      }
    ]
  },
  "set_datatable_cell": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "DataTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "rowName",
        "type": "string",
        "required": true,
        "description": "Existing row to edit"
      },
      {
        "name": "fieldName",
        "type": "string",
        "required": true,
        "description": "Row-struct field to write"
      },
      {
        "name": "value",
        "type": "any",
        "required": true,
        "description": "Value to write"
      }
    ]
  },
  "set_datatable_cells": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "DataTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "cells",
        "type": "array",
        "required": true,
        "description": "Cells to write; every row must exist and every column must be a top-level row-struct field",
        "items": "object",
        "fields": [
          {
            "name": "row",
            "type": "string",
            "required": true,
            "description": "Existing row to edit"
          },
          {
            "name": "column",
            "type": "string",
            "required": true,
            "description": "Row-struct field to write"
          },
          {
            "name": "value",
            "type": "any",
            "required": true,
            "description": "Value to write, parsed as set_datatable_cell parses value"
          }
        ]
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Validate every cell and report what would change without writing (default false)",
        "default": false
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the package after the write (default false)",
        "default": false
      }
    ]
  },
  "set_datatable_row": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "DataTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "rowName",
        "type": "string",
        "required": true,
        "description": "Row to append or overwrite"
      },
      {
        "name": "row",
        "type": "object",
        "required": true,
        "description": "Row-struct fields to write; fields not named keep their values",
        "aliases": [
          "fields",
          "data"
        ]
      }
    ]
  },
  "set_geometry_cache_materials": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "GeometryCache asset path"
      },
      {
        "name": "materials",
        "type": "any",
        "required": true,
        "description": "Material paths by slot index ([path, null, path]) or an object of slot name or index to material path"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the asset (default true)"
      }
    ]
  },
  "set_mesh_material": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "materialPath",
        "type": "string",
        "required": true,
        "description": "Material to assign"
      },
      {
        "name": "slotIndex",
        "type": "number",
        "required": false,
        "description": "Material slot index (default 0)"
      }
    ]
  },
  "set_mesh_materials_batch": {
    "category": "asset",
    "params": [
      {
        "name": "assignments",
        "type": "array",
        "required": true,
        "description": "Slot assignments, max 500",
        "items": "object",
        "fields": [
          {
            "name": "assetPath",
            "type": "string",
            "required": true,
            "description": "StaticMesh or SkeletalMesh asset path"
          },
          {
            "name": "materialPath",
            "type": "string",
            "required": true,
            "description": "Material to assign"
          },
          {
            "name": "slotName",
            "type": "string",
            "required": false,
            "description": "Slot by name, which survives a reimport reordering slot indices"
          },
          {
            "name": "slotIndex",
            "type": "integer",
            "required": false,
            "description": "Slot by index (default 0); refused when it disagrees with slotName"
          }
        ]
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save each changed mesh (default true)",
        "default": true
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Preflight and report without writing (default false)",
        "default": false
      },
      {
        "name": "continueOnError",
        "type": "boolean",
        "required": false,
        "description": "Apply the assignments that passed preflight instead of aborting the batch (default false)"
      }
    ]
  },
  "set_mesh_nav": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh asset path"
      },
      {
        "name": "bHasNavigationData",
        "type": "boolean",
        "required": false,
        "description": "Whether the mesh generates navigation data"
      },
      {
        "name": "clearNavCollision",
        "type": "boolean",
        "required": false,
        "description": "Remove the mesh's NavCollision"
      }
    ]
  },
  "set_mesh_simple_collision": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh asset path"
      },
      {
        "name": "shapes",
        "type": "array",
        "required": true,
        "description": "Shapes to write, at most 256: [{type, center, rotation?, extent (box), radius (sphere, capsule), length (capsule)}]",
        "items": "object",
        "fields": [
          {
            "name": "type",
            "type": "string",
            "required": true,
            "description": "box | sphere | capsule",
            "enum": [
              "box",
              "sphere",
              "capsule"
            ]
          },
          {
            "name": "center",
            "type": "vec3",
            "required": true,
            "description": "Shape centre in the mesh's local space, in cm"
          },
          {
            "name": "rotation",
            "type": "rotator",
            "required": false,
            "description": "Shape rotation (box and capsule; default none)"
          },
          {
            "name": "extent",
            "type": "vec3",
            "required": false,
            "description": "Box only: FULL lengths along X, Y and Z, the FKBoxElem X/Y/Z values, not half extents"
          },
          {
            "name": "radius",
            "type": "number",
            "required": false,
            "description": "Sphere and capsule radius, in cm"
          },
          {
            "name": "length",
            "type": "number",
            "required": false,
            "description": "Capsule only: the straight section between the hemispheres, so the full height is length + 2 x radius"
          }
        ]
      },
      {
        "name": "replace",
        "type": "boolean",
        "required": false,
        "description": "Remove every existing simple shape, convex hulls included, before writing (default true); false appends"
      },
      {
        "name": "collisionTraceFlag",
        "type": "string",
        "required": false,
        "description": "UseDefault | UseSimpleAndComplex | UseSimpleAsComplex | UseComplexAsSimple, with or without the CTF_ prefix (default unchanged)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the mesh (default true)",
        "default": true
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Preflight and report without writing (default false)",
        "default": false
      }
    ]
  },
  "set_sk_material_slots": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "slots",
        "type": "array",
        "required": true,
        "description": "Slot assignments: [{slotName? | slotIndex?, materialPath}]",
        "items": "object"
      }
    ]
  },
  "set_skeletal_mesh_build_settings": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path"
      },
      {
        "name": "settings",
        "type": "object",
        "required": false,
        "description": "Build settings to write by FSkeletalMeshBuildSettings name, with or without the b prefix: bRecomputeNormals, bRecomputeTangents, bUseMikkTSpace, bComputeWeightedNormals, bRemoveDegenerates, thresholdPosition and the rest read_skeletal_mesh_build_settings lists"
      },
      {
        "name": "lodSettings",
        "type": "array",
        "required": false,
        "description": "Per-LOD settings instead: [{lodIndex, settings}]; not with settings",
        "items": "object"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "LOD to target (default 0); not with allLods"
      },
      {
        "name": "allLods",
        "type": "boolean",
        "required": false,
        "description": "Target every LOD instead of one; not with lodIndex"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the mesh (default true)",
        "default": true
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "settings"
          ],
          [
            "lodSettings"
          ]
        ]
      }
    ]
  },
  "set_skeletal_mesh_optimize_for_instancing": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path"
      },
      {
        "name": "enabled",
        "type": "boolean",
        "required": true,
        "description": "Value to write to bOptimizeForInstancing"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "LOD to target (default 0); not with allLods"
      },
      {
        "name": "allLods",
        "type": "boolean",
        "required": false,
        "description": "Target every LOD instead of one; not with lodIndex"
      }
    ]
  },
  "set_skeletal_mesh_skin_weights": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path"
      },
      {
        "name": "edits",
        "type": "array",
        "required": true,
        "description": "Selected source vertices and their complete replacement influences (1-256)",
        "items": "object",
        "fields": [
          {
            "name": "vertexIndex",
            "type": "integer",
            "required": true,
            "description": "Source MeshDescription vertex ID"
          },
          {
            "name": "influences",
            "type": "array",
            "required": true,
            "description": "1-64 entries of {boneName, weight? (0 to 1) | rawWeight? (1 to 65535)}",
            "items": "object"
          }
        ]
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source LOD (default 0); generated LODs without source geometry are refused"
      },
      {
        "name": "profileName",
        "type": "string",
        "required": false,
        "description": "Existing skin-weight profile; omit or pass 'default' for the default profile"
      },
      {
        "name": "restoreRawWeights",
        "type": "boolean",
        "required": false,
        "description": "Rollback payloads only: restore the exact uint16 rawWeight values"
      }
    ]
  },
  "set_socket_transform": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh or SkeletalMesh asset path"
      },
      {
        "name": "socketName",
        "type": "string",
        "required": true,
        "description": "Socket to move"
      },
      {
        "name": "relativeLocation",
        "type": "vec3",
        "required": false,
        "description": "New relative location"
      },
      {
        "name": "relativeRotation",
        "type": "rotator",
        "required": false,
        "description": "New relative rotation"
      },
      {
        "name": "relativeScale",
        "type": "vec3",
        "required": false,
        "description": "New relative scale"
      }
    ]
  },
  "set_static_mesh_build_settings": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "settings",
        "type": "object",
        "required": true,
        "description": "FMeshBuildSettings fields to write by name, e.g. {bRecomputeNormals: true}; get_static_mesh_build_settings lists them"
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source model (LOD) to write (default 0)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the mesh after the rebuild (default true)",
        "default": true
      }
    ]
  },
  "set_stringtable_entry": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StringTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "key",
        "type": "string",
        "required": true,
        "description": "Entry key"
      },
      {
        "name": "sourceString",
        "type": "string",
        "required": false,
        "description": "Source string to write"
      },
      {
        "name": "value",
        "type": "any",
        "required": false,
        "description": "Source string to write, when sourceString is omitted"
      }
    ]
  },
  "set_stringtable_entry_metadata": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StringTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "key",
        "type": "string",
        "required": true,
        "description": "Entry key"
      },
      {
        "name": "metaDataId",
        "type": "string",
        "required": true,
        "description": "Metadata id, e.g. Comment"
      },
      {
        "name": "metaDataValue",
        "type": "string",
        "required": true,
        "description": "Metadata value to store"
      }
    ]
  },
  "set_text_localization": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Asset holding the Text property; a Blueprint means its class defaults",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": true,
        "description": "Text property, dotted through structs and object references"
      },
      {
        "name": "widgetName",
        "type": "string",
        "required": false,
        "description": "A widget in a Widget Blueprint's tree that owns the property"
      },
      {
        "name": "namespace",
        "type": "string",
        "required": false,
        "description": "Text namespace, without the package marker (default the current one)"
      },
      {
        "name": "key",
        "type": "string",
        "required": false,
        "description": "Text key (default the current one)"
      },
      {
        "name": "sourceString",
        "type": "string",
        "required": false,
        "description": "Source string (default the current one)"
      },
      {
        "name": "stringTableId",
        "type": "string",
        "required": false,
        "description": "Reference a string table entry instead: the table's asset path or id, with stringTableKey"
      },
      {
        "name": "stringTableKey",
        "type": "string",
        "required": false,
        "description": "Entry key in stringTableId"
      }
    ]
  },
  "set_texture_settings": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": false,
        "description": "Texture2D asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "assetPaths",
        "type": "array",
        "required": false,
        "description": "Texture2D asset paths, 1-500; use instead of assetPath",
        "items": "string"
      },
      {
        "name": "preset",
        "type": "string",
        "required": false,
        "description": "normal: Normalmap linear with no green flip; masks: Masks linear; color: Default sRGB. Explicit settings override the preset",
        "enum": [
          "normal",
          "masks",
          "color"
        ]
      },
      {
        "name": "settings",
        "type": "object",
        "required": false,
        "description": "Texture settings {compressionSettings?, lodGroup?, sRGB?, neverStream?, flipGreenChannel?, maxTextureSize?}; top-level fields override this object"
      },
      {
        "name": "compressionSettings",
        "type": "string",
        "required": false,
        "description": "Compression enum name, with or without TC_: Default, Normalmap, Masks, BC7 and the other engine values"
      },
      {
        "name": "lodGroup",
        "type": "string",
        "required": false,
        "description": "Texture group, with or without TEXTUREGROUP_: World, Weapon, WeaponNormalMap, WeaponSpecular and the other engine values"
      },
      {
        "name": "sRGB",
        "type": "boolean",
        "required": false,
        "description": "Treat the texture as sRGB"
      },
      {
        "name": "neverStream",
        "type": "boolean",
        "required": false,
        "description": "Keep every mip resident"
      },
      {
        "name": "flipGreenChannel",
        "type": "boolean",
        "required": false,
        "description": "Flip the normal green channel; normal preset defaults to false"
      },
      {
        "name": "maxTextureSize",
        "type": "integer",
        "required": false,
        "description": "Maximum texture size; 0 uses the source size",
        "minimum": 0,
        "maximum": 32768
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save changed textures, and materials whose sampler type was fixed (default false; otherwise leave the packages dirty)",
        "default": false
      },
      {
        "name": "fixSamplers",
        "type": "boolean",
        "required": false,
        "description": "Set each material node sampling a changed texture to the sampler type it now needs (default true); the affected materials recompile once either way",
        "default": true
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Validate and report without importing, writing or saving; samplerFixes lists what fixSamplers would change (default false)",
        "default": false
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "assetPath"
          ],
          [
            "assetPaths"
          ]
        ]
      }
    ]
  },
  "set_texture_settings_by_type": {
    "category": "asset",
    "params": [
      {
        "name": "groups",
        "type": "object",
        "required": true,
        "description": "Texture paths per profile: {normal?, grayscale?, baseColor?, hdr?}"
      },
      {
        "name": "fixSamplers",
        "type": "boolean",
        "required": false,
        "description": "Set each material node sampling a changed texture to the sampler type it now needs (default true); the affected materials recompile once either way",
        "default": true
      }
    ]
  },
  "set_uv_channel_count": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh or SkeletalMesh asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source LOD to act on (default 0)"
      },
      {
        "name": "op",
        "type": "string",
        "required": false,
        "description": "set (default) | add | remove | copy"
      },
      {
        "name": "channelCount",
        "type": "number",
        "required": false,
        "description": "Target channel count (op=set)"
      },
      {
        "name": "count",
        "type": "number",
        "required": false,
        "description": "Channels to add (op=add, default 1)"
      },
      {
        "name": "channel",
        "type": "number",
        "required": false,
        "description": "Channel to remove (op=remove)"
      },
      {
        "name": "fromChannel",
        "type": "number",
        "required": false,
        "description": "Source channel (op=copy)"
      },
      {
        "name": "toChannel",
        "type": "number",
        "required": false,
        "description": "Destination channel (op=copy)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the mesh (default true)",
        "default": true
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report without writing",
        "default": false
      }
    ]
  },
  "transform_skinned_part": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path"
      },
      {
        "name": "boneName",
        "type": "string",
        "required": true,
        "description": "Bone to move; every vertex skinned to it or to a bone below it moves by its weight"
      },
      {
        "name": "translation",
        "type": "vec3",
        "required": false,
        "description": "Offset in space's axes (cm)"
      },
      {
        "name": "rotation",
        "type": "rotator",
        "required": false,
        "description": "Rotation about the bone's origin, in space's axes (degrees)"
      },
      {
        "name": "scaleFactor",
        "type": "vec3",
        "required": false,
        "description": "Scale about the bone's origin along space's axes, a number for uniform or {x,y,z}; applied before rotation and translation. Requires moveBone=false",
        "orTypes": [
          "number"
        ]
      },
      {
        "name": "space",
        "type": "string",
        "required": false,
        "description": "Axes of translation, rotation and scale: the bone's bind-pose frame (default) or the mesh's component space",
        "enum": [
          "bone",
          "component"
        ]
      },
      {
        "name": "moveBone",
        "type": "boolean",
        "required": false,
        "description": "Move the bone's reference pose with its vertices (default true); false moves only the vertices"
      },
      {
        "name": "allVertices",
        "type": "boolean",
        "required": false,
        "description": "Move every vertex of the selected LODs at full weight, whatever it is skinned to (default false)"
      },
      {
        "name": "lods",
        "type": "array",
        "required": false,
        "description": "LOD indices whose source vertices move (default every LOD); generated LODs follow their base LOD",
        "items": "integer"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Validate every LOD and report what would move without writing anything",
        "default": false
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the mesh after the rebuild (default true)",
        "default": true
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "translation"
          ],
          [
            "rotation"
          ],
          [
            "scaleFactor"
          ]
        ]
      }
    ]
  },
  "transform_uvs": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh or SkeletalMesh asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source LOD to act on (default 0)"
      },
      {
        "name": "channel",
        "type": "number",
        "required": false,
        "description": "Channel to transform (default 0)"
      },
      {
        "name": "translate",
        "type": "object",
        "required": false,
        "description": "UV-space offset {u, v}"
      },
      {
        "name": "scale",
        "type": "object",
        "required": false,
        "description": "UV-space scale {u, v}; a zero component is refused"
      },
      {
        "name": "rotate",
        "type": "number",
        "required": false,
        "description": "Rotation in degrees"
      },
      {
        "name": "origin",
        "type": "object",
        "required": false,
        "description": "Pivot for rotate and scale {u, v} (default 0.5, 0.5)"
      },
      {
        "name": "flipU",
        "type": "boolean",
        "required": false,
        "description": "Mirror across U"
      },
      {
        "name": "flipV",
        "type": "boolean",
        "required": false,
        "description": "Mirror across V"
      },
      {
        "name": "order",
        "type": "string",
        "required": false,
        "description": "flipScaleRotateTranslate (default) | translateRotateScaleFlip"
      },
      {
        "name": "selection",
        "type": "object",
        "required": false,
        "description": "What to transform: {mode: all|island|normal|polygonGroup, islandIndices?, normalDirection?, normalAngleTolerance?, polygonGroups?, materialSlotNames?}"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the mesh (default true)",
        "default": true
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report without writing",
        "default": false
      }
    ]
  },
  "unbind_cloth_from_section": {
    "category": "asset",
    "params": [
      {
        "name": "skeletalMeshPath",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": true,
        "description": "Mesh LOD"
      },
      {
        "name": "sectionIndex",
        "type": "integer",
        "required": true,
        "description": "Render section to unbind"
      },
      {
        "name": "clothingAsset",
        "type": "string",
        "required": false,
        "description": "Refuse unless the section is bound to this clothing asset"
      }
    ]
  },
  "unwrap_uvs": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh or SkeletalMesh asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Source LOD to act on (default 0)"
      },
      {
        "name": "channel",
        "type": "number",
        "required": false,
        "description": "Channel to write (default 0)"
      },
      {
        "name": "method",
        "type": "string",
        "required": false,
        "description": "xatlas (default) | patchBuilder | expMap | conformal | spectralConformal | planar | box | cylinder"
      },
      {
        "name": "pack",
        "type": "boolean",
        "required": false,
        "description": "Repack the islands after unwrapping (default true)"
      },
      {
        "name": "textureResolution",
        "type": "number",
        "required": false,
        "description": "Resolution the packer targets (default 1024)"
      },
      {
        "name": "maxIterations",
        "type": "number",
        "required": false,
        "description": "Solver iteration cap"
      },
      {
        "name": "initialPatchCount",
        "type": "number",
        "required": false,
        "description": "Starting patch count for patchBuilder"
      },
      {
        "name": "islandSource",
        "type": "string",
        "required": false,
        "description": "UVIslands (default) | PolyGroups"
      },
      {
        "name": "projectionTransform",
        "type": "object",
        "required": false,
        "description": "Transform for the planar, box and cylinder projections"
      },
      {
        "name": "preserveVertexOrder",
        "type": "boolean",
        "required": false,
        "description": "Keep the existing vertex order (default true)"
      },
      {
        "name": "backupToChannel",
        "type": "number",
        "required": false,
        "description": "Copy the existing UVs here first"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the mesh (default true)",
        "default": true
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report without writing",
        "default": false
      },
      {
        "name": "rasterSize",
        "type": "number",
        "required": false,
        "description": "Raster resolution for the result's overlap estimate (default 512)"
      }
    ]
  },
  "update_datatable_row": {
    "category": "asset",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "DataTable asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "rowName",
        "type": "string",
        "required": true,
        "description": "Row to append or overwrite"
      },
      {
        "name": "row",
        "type": "object",
        "required": true,
        "description": "Row-struct fields to write; fields not named keep their values",
        "aliases": [
          "fields",
          "data"
        ]
      }
    ]
  }
};

/** Every key the spec'd asset handlers declare, aliases included. */
export const schema: Record<string, z.ZodType> = {
  a: z.string().optional().describe("Alias for assetPathA"),
  actionName: z.string().optional().describe("Schema menu entry name, or 'category|name'"),
  allLods: z.boolean().optional().describe("Target every LOD instead of one; not with lodIndex"),
  allowCPUAccess: z.boolean().optional().describe("bAllowCPUAccess on the new mesh; omitted keeps the source's"),
  allowedBones: z.array(z.string()).optional().describe("The only bones the selected vertices may stay weighted to"),
  allowEmptyResult: z.boolean().optional().describe("Accept a result with no triangles (default false)"),
  allowProjectWide: z.boolean().optional().describe("Permit a path naming a whole content root (default false)"),
  allowSeamCollapse: z.boolean().optional().describe("Let the simplifier collapse UV, normal and material seams (default true) (apply_mesh_simplify). Let the simplifier collapse UV and normal seams (default true) (regenerate_skeletal_lods)"),
  allVertices: z.boolean().optional().describe("Move every vertex of the selected LODs at full weight, whatever it is skinned to (default false)"),
  angleThreshold: z.number().optional().describe("How far from coplanar still counts as coplanar (simplifyMode planar or polygroup, default 0.001)"),
  animationPath: z.string().optional().describe("AnimSequence to pose both sections with; omit for the reference pose"),
  applyPlaneCut: z.boolean().optional().describe("Remove the geometry on the far side of the plane before reflecting (default true)"),
  assetLodIndex: z.number().int().optional().describe("LOD inside the clothing asset (default: lodIndex, clamped) (bind_cloth_to_section). LOD inside the clothing asset (default 0) (read_cloth_weight_map, set_cloth_weight_map)"),
  assetName: z.string().optional().describe("Alias for name"),
  assetPath: z.string().optional().describe("CurveTable asset path (add_curvetable_key, add_curvetable_row, get_curvetable_keys, import_curvetable, list_curvetable_rows, read_curvetable, remove_curvetable_row, rename_curvetable_row, set_curvetable_keys). DataTable asset path (add_datatable_row, clone_datatable_rows, fill_datatable_from_json, get_datatable_row, read_datatable, reimport_datatable, remove_datatable_row, remove_datatable_rows, rename_datatable_row, set_datatable_cell, set_datatable_cells, set_datatable_row, update_datatable_row). EdGraph-backed asset path (add_graph_node, connect_graph_pins, disconnect_graph_pins, read_asset_graph, remove_graph_node). StaticMesh, SkeletalMesh or Skeleton asset path (add_socket, list_asset_sockets, list_sockets, remove_socket). StaticMesh (analyze_mesh_topology). Asset path; a Blueprint path writes its generated-class CDO (append_asset_array_elements, remove_asset_array_elements, set_asset_property). StaticMesh to cut; it is never modified (apply_mesh_fracture). StaticMesh to read (apply_mesh_hole_fill, apply_mesh_mirror, apply_mesh_remesh, apply_mesh_simplify). Asset to check (asset_health_check). Alias for skeletalMeshPath (bind_cloth_to_section, create_clothing_from_section, read_cloth_data, read_cloth_weight_map, remove_clothing_asset, set_cloth_config, set_cloth_weight_map, unbind_cloth_from_section). StaticMesh or SkeletalMesh asset path (check_uvs, export_uv_layout, get_mesh_bounds, get_mesh_geometry, get_mesh_info, measure_mesh_geometry, read_mesh_materials, read_uv_channels, set_socket_transform, set_uv_channel_count, transform_uvs, unwrap_uvs). CustomizableObject asset path (compile_customizable_object). Object path of the new pipeline (create_interchange_pipeline). Asset that owns the new subobject (create_subobject). Asset to delete (delete_asset). Blueprint, Skeleton or SkeletalMesh to diff from (diff_asset). Data asset path (edit_collection_entry). UserDefinedEnum asset path (edit_user_defined_enum). UserDefinedStruct asset path (edit_user_defined_struct, list_struct_fields, rename_struct_field). Asset to export (export_asset). Texture2D asset path (export_texture, get_texture_info, set_texture_settings). Asset to reload from disk (force_reload_asset). StaticMesh asset path (generate_lightmap_uvs, get_mesh_collision, get_static_mesh_build_settings, set_mesh_material, set_mesh_nav, set_mesh_simple_collision, set_static_mesh_build_settings). StaticMesh whose collision to build or clear (generate_mesh_collision). One SkeletalMesh (generate_skeletal_mesh_lods). Alias for packagePath (get_asset_dependencies, get_asset_referencers). Asset path; a Blueprint path reads its generated-class CDO (get_asset_properties, read_asset_properties). StaticMesh asset path; keep the same path on every snapshot page (get_static_mesh_geometry). StringTable asset path (get_stringtable_entry, import_stringtable, import_stringtable_csv, list_stringtable_keys, read_stringtable, remove_stringtable_entry, remove_stringtable_entry_metadata, set_stringtable_entry, set_stringtable_entry_metadata). Asset holding the Text property; a Blueprint means its class defaults (get_text_localization, set_text_localization). UEnum or UserDefinedEnum asset path (list_enum_values). SkeletalMesh or Skeleton asset path (list_skeleton_bones). Asset to rename in its own folder, together with newName (move_asset, rename_asset). Asset path (read_asset). GeometryCache asset path (read_geometry_cache, set_geometry_cache_materials). Imported asset path (read_import_sources). StaticMesh or SkeletalMesh (read_mesh_normals_report). TextureRenderTarget2D asset path, or the object path of a transient target (read_render_target). SkeletalMesh asset path (read_skeletal_mesh_bone_vertex_bounds, read_skeletal_mesh_build_settings, read_skeletal_mesh_skin_weights, read_skeletal_mesh_vertices, read_skeletal_mesh_weight_report, regenerate_skeletal_lods, restrict_skeletal_mesh_influences, set_sk_material_slots, set_skeletal_mesh_build_settings, set_skeletal_mesh_optimize_for_instancing, set_skeletal_mesh_skin_weights, transform_skinned_part). StaticMesh to recenter (recenter_pivot). Imported asset to rebuild from its source file (reimport_asset). Asset whose package to reload (reload_package). Asset to save; omit it and assetPaths to save every dirty asset under /Game (save_asset). StaticMesh to scale (scale_mesh_geometry). CurveFloat, CurveVector or CurveLinearColor asset path (set_curve_keys)"),
  assetPathA: z.string().optional().describe("First Texture2D"),
  assetPathB: z.string().optional().describe("Second Texture2D"),
  assetPaths: z.array(z.string()).optional().describe("Root packages or object paths to measure (asset_size_map). The exact assets to read (bulk_read_asset_properties). Assets to delete (delete_asset_batch). The exact assets to act on, the safest way to drive it (fix_asset_hygiene). Assets to reload from disk together in one pass, 1-500; use instead of assetPath (force_reload_asset). SkeletalMeshes, at most 500 (generate_skeletal_mesh_lods). Alias for packages (get_asset_dependencies, get_asset_referencers). Texture2D asset paths, 1-500; use instead of assetPath (get_texture_info, set_texture_settings). StaticMeshes to recenter together; the first sets the reference pivot (recenter_pivot). Save exactly these loaded packages (asset, object or package paths) and no others; each is reported saved, notDirty or failed (save_asset). Object or package paths to index (default every asset in the indexed folders) (semantic_search_index)"),
  assignments: z.array(z.object({ assetPath: z.string().describe("StaticMesh or SkeletalMesh asset path"), materialPath: z.string().describe("Material to assign"), slotName: z.string().optional().describe("Slot by name, which survives a reimport reordering slot indices"), slotIndex: z.number().int().optional().describe("Slot by index (default 0); refused when it disagrees with slotName") })).optional().describe("Slot assignments, max 500"),
  autoCompact: z.boolean().optional().describe("Close the gaps the collapse leaves in the index space (default true)"),
  autoDetectBoxes: z.boolean().optional().describe("Use a box where one fits (default true)"),
  autoDetectCapsules: z.boolean().optional().describe("Use a capsule where one fits (default true)"),
  autoDetectSpheres: z.boolean().optional().describe("Use a sphere where one fits (default true)"),
  automated: z.boolean().optional().describe("Suppress interactive dialogs (default true)"),
  axis: z.string().optional().describe("x | y | z (default): the axis slice cuts run across (apply_mesh_fracture). x (default) | y | z | custom: the mirror plane's normal, through planeOrigin (apply_mesh_mirror)"),
  b: z.string().optional().describe("Alias for assetPathB"),
  backupPath: z.string().optional().describe("Copy the source here before an inPlace edit, the only way back to the original geometry"),
  backupToChannel: z.number().optional().describe("Copy the existing UVs here first"),
  bHasNavigationData: z.boolean().optional().describe("Whether the mesh generates navigation data"),
  bind: z.boolean().optional().describe("Bind the new asset to the same section through the verified bind (default false)"),
  bodySections: z.array(z.number().int()).optional().describe("Render sections of the body; when given, sheet vertices inside them count against maxPenetratingVertices (build_garment_proxy_section). Render sections of the body the garment must stay outside (measure_section_penetration, offset_section_outward)"),
  boneGroups: z.array(z.object({ name: z.string().describe("Group name, unique"), bones: z.array(z.string()).describe("Bones in the group"), includeChildBones: z.boolean().optional().describe("Also count every bone below each named bone (default false)") })).optional().describe("Named bone sets to total, such as arms, at most 64"),
  boneName: z.string().optional().describe("Bone to attach to (SkeletalMesh and Skeleton, default root) (add_socket). Bone to move; every vertex skinned to it or to a bone below it moves by its weight (transform_skinned_part)"),
  boneNames: z.array(z.string()).optional().describe("Bones to report; omit for every bone that owns at least one vertex (read_skeletal_mesh_bone_vertex_bounds). Keep vertices weighted to any of these bones; omit to keep every vertex (read_skeletal_mesh_vertices)"),
  boundaryConstraint: z.string().optional().describe("Fixed | Refine | Free (default) | Ignore"),
  boundarySmoothingIterations: z.number().int().optional().describe("Smoothing passes over each opening's outline, 0 to 50 (default 3)"),
  box: z.object({ min: z.object({ x: z.number(), y: z.number(), z: z.number() }).describe("Box minimum (cm)"), max: z.object({ x: z.number(), y: z.number(), z: z.number() }).describe("Box maximum (cm)") }).optional().describe("Keep vertices inside this component-space bind-pose box (inclusive) (read_skeletal_mesh_vertices). Keep only selected vertices whose bind-pose position is inside {min: {x,y,z}, max: {x,y,z}}, in the mesh's component space (cm) (read_skeletal_mesh_weight_report)"),
  cells: z.array(z.object({ row: z.string().describe("Existing row to edit"), column: z.string().describe("Row-struct field to write"), value: z.unknown().describe("Value to write, parsed as set_datatable_cell parses value") })).optional().describe("Cells to write; every row must exist and every column must be a top-level row-struct field"),
  channel: z.number().optional().describe("Channel to draw (default 0) (export_uv_layout). Channel index to replace: 0 on a CurveFloat, 0-2 on a CurveVector, 0-3 on a CurveLinearColor (default 0) (set_curve_keys). Channel to remove (op=remove) (set_uv_channel_count). Channel to transform (default 0) (transform_uvs). Channel to write (default 0) (unwrap_uvs)"),
  channelCount: z.number().optional().describe("Target channel count (op=set)"),
  channelName: z.string().optional().describe("Channel to replace by name, instead of channel: Value, X/Y/Z or R/G/B/A"),
  channels: z.array(z.number()).optional().describe("Only these channels (omit for every channel)"),
  checks: z.array(z.string()).optional().describe("unreferenced | brokenReferences | duplicates | naming | redirectors (default all five)"),
  class: z.string().optional().describe("Alias for className"),
  classFilter: z.string().optional().describe("Asset class name, exact or substring (list_assets). Only assets whose class name contains this (search_assets_fts)"),
  className: z.string().optional().describe("Concrete UObject class: class name with or without the C++ prefix, or a /Script/Module.Class path (create_asset_by_class). UDataAsset subclass: class name with or without the C++ prefix, or a /Script/Module.Class path (create_data_asset). Class to instantiate, e.g. a /Script/Module.Class path (create_subobject)"),
  classNames: z.array(z.string()).optional().describe("Only these asset class names (audit_asset_hygiene, fix_asset_hygiene). Only assets of these classes (bulk_read_asset_properties)"),
  classPaths: z.array(z.string()).optional().describe("Full class paths such as /Script/Engine.AnimSequence and /Script/Engine.AnimMontage (at most 32)"),
  clearance: z.number().optional().describe("Gap to leave between garment and body, in cm, 0 to 50 (default 0.5)"),
  clearColor: z.record(z.string(), z.unknown()).optional().describe("Linear clear color {r, g, b, a} (default transparent)"),
  clearNavCollision: z.boolean().optional().describe("Remove the mesh's NavCollision"),
  clones: z.array(z.object({ sourceRow: z.string().describe("Existing row to copy"), rowName: z.string().describe("Unused destination row name"), overrides: z.record(z.string(), z.unknown()).optional().describe("Nested or dotted struct field patches; omitted fields are preserved") })).optional().describe("1-500 row clone requests; destinations must be unused"),
  clothingAsset: z.string().optional().describe("Clothing asset by name (optional when the mesh has one) (bind_cloth_to_section, read_cloth_weight_map, set_cloth_weight_map). Name of the new clothing asset (default <Mesh>_Cloth_L<lod>_S<section>); an existing one of that name is returned unchanged (create_clothing_from_section). Clothing asset to unbind from every section and remove (remove_clothing_asset). Only the clothing asset with this name (set_cloth_config). Refuse unless the section is bound to this clothing asset (unbind_cloth_from_section)"),
  collision: z.boolean().optional().describe("FBX static mesh: write simple collision as UCX meshes (default: the editor's saved FBX export setting)"),
  collisionTraceFlag: z.string().optional().describe("UseDefault | UseSimpleAndComplex | UseSimpleAsComplex | UseComplexAsSimple, with or without the CTF_ prefix (default unchanged)"),
  columns: z.array(z.string()).optional().describe("Row-struct fields to return; each row keeps Name and these fields, and an unknown name is refused with the valid list"),
  combineMeshes: z.boolean().optional().describe("Combine every mesh in the file into one (default false)"),
  compressionSettings: z.string().optional().describe("Compression setting such as Default, Normalmap, Grayscale, HDR or BC7, applied to the imported texture (import_texture). Compression enum name, with or without TC_: Default, Normalmap, Masks, BC7 and the other engine values (set_texture_settings)"),
  configType: z.string().optional().describe("Only configs whose class or key contains this"),
  continueOnError: z.boolean().optional().describe("Apply the items that passed preflight instead of aborting the batch (default false) (bulk_set_asset_properties). Apply the candidates that passed preflight instead of aborting (default false) (fix_asset_hygiene). Apply the assignments that passed preflight instead of aborting the batch (default false) (set_mesh_materials_batch)"),
  copyCollisionFromSource: z.boolean().optional().describe("Copy the source's simple collision and trace flag onto the written asset (default true)"),
  copyCollisionFromTarget: z.boolean().optional().describe("Copy the target's simple collision onto the result (default true)"),
  copyMaterialsFromSource: z.boolean().optional().describe("Copy the source's material slots onto the written asset (default true)"),
  copyMaterialsFromTarget: z.boolean().optional().describe("Copy the target's material slots onto the result (default true)"),
  count: z.number().optional().describe("Channels to add (op=add, default 1)"),
  countBy: z.array(z.string()).optional().describe("Dot paths to build value histograms for (max 8)"),
  countOnly: z.boolean().optional().describe("Return the aggregates without rows"),
  createFont: z.boolean().optional().describe("Also create <name>_Font, a runtime Font whose Default typeface is this face (default false)"),
  createPhysicsAsset: z.boolean().optional().describe("Create a PhysicsAsset (default false)"),
  csvPath: z.string().optional().describe("Alias for filePath (create_datatable, import_curvetable, import_stringtable, reimport_datatable). CSV file; a relative path resolves against the project directory (import_stringtable_csv)"),
  csvString: z.string().optional().describe("CSV text to fill the new table from, read by the engine's CSV importer (create_datatable). CSV rows to replace the table from (import_curvetable). CSV text to replace the table from, read by the engine's CSV importer (reimport_datatable)"),
  cursor: z.string().optional().describe("Resume a paged read: pass back the nextCursor from the previous page, unmodified"),
  curveType: z.string().optional().describe("simple | rich (default: the table's type, or rich for cubic)"),
  data: z.record(z.string(), z.unknown()).optional().describe("Alias for row"),
  decompositionErrorTolerance: z.number().optional().describe("Volume error the decomposition may accept before splitting further (default 0)"),
  decompositionSearchFactor: z.number().optional().describe("0 to 1, how hard the decomposition searches for a better split (default 0.5)"),
  deleteIsolatedTriangles: z.boolean().optional().describe("Delete floating disconnected triangles, whose holes no fill can close (default true)"),
  deleteRedirectors: z.boolean().optional().describe("Delete each redirector once nothing references it (default true); false keeps the stubs"),
  destination: z.string().optional().describe("Content folder the meshes and their materials are written to, such as /Game/Characters/Boy"),
  destinationChannel: z.number().optional().describe("Channel it writes (default: the current setting, or the next free channel)"),
  destinationPath: z.string().optional().describe("Object path of the copy (duplicate_asset). Alias for packagePath (import_animation, import_file, import_font, import_skeletal_mesh, import_static_mesh, import_texture). New object path, together with sourcePath (move_asset, rename_asset). Content folder to move it to (move_folder)"),
  directBreakdown: z.boolean().optional().describe("List each direct dependency with the size of its own closure (default true)"),
  directories: z.array(z.string()).optional().describe("Content paths to sweep, mount-rooted such as /Game/Characters (default /Game)"),
  directory: z.string().optional().describe("Measure every asset in this folder as its own root instead (asset_size_map). Content path to sweep, added to directories (default /Game) (audit_asset_hygiene, fix_asset_hygiene). Content folder to sweep, narrowed by classNames (bulk_read_asset_properties). Every SkeletalMesh in this folder (generate_skeletal_mesh_lods). Content path to list (default /Game) (list_assets). Only textures whose object path starts with this (default /Game/) (list_textures). Content path to rescan (default /Game) (reindex_assets_fts). Content folder to search within, e.g. /Game/Props (default every indexed folder) (semantic_search)"),
  discardAttributes: z.boolean().optional().describe("Throw away UVs, normals and material IDs so the remesher moves freely (default false)"),
  discardUnsaved: z.boolean().optional().describe("Reload even when a package has unsaved changes, discarding them (default false)"),
  displayName: z.string().optional().describe("Display text for the enumerator (add_value, rename_value)"),
  dryRun: z.boolean().optional().describe("Run the operation and report the result without writing (default false) (apply_mesh_fracture, apply_mesh_hole_fill, apply_mesh_mirror, apply_mesh_remesh, apply_mesh_simplify, generate_mesh_collision). Build and validate the sheet and return its quality report without writing (build_garment_proxy_section). Preflight and report without writing (default false) (bulk_set_asset_properties, set_mesh_materials_batch, set_mesh_simple_collision). Run the full preflight and report the planned statuses without writing (default false) (bulk_upsert_data_assets). Validate the entire batch and return proposedRows without changes (default false) (clone_datatable_rows). Validate and return proposedValue without changing the asset (default false) (edit_collection_entry). Validate and report without importing, writing or saving (default false) (export_asset, import_skeletal_mesh, import_texture_batch). Name every asset and destination without changing anything (default TRUE) (fix_asset_hygiene). Report the redirectors, referencers and packages it would load and save, and stop (default false) (fixup_redirectors). Report without writing (generate_lightmap_uvs, set_uv_channel_count, transform_uvs, unwrap_uvs). Report each mesh's LODs and what would happen without changing anything (generate_skeletal_mesh_lods). Run the boolean and report the counts without writing (default false) (mesh_boolean). Measure and plan the move without writing (offset_section_outward). Report each LOD's target triangle count without changing anything (regenerate_skeletal_lods). Return wouldRemove, missingRowNames and rowCountAfter without changing the table (default false) (remove_datatable_row, remove_datatable_rows). Report how many vertices would change and the current shares without writing (restrict_skeletal_mesh_influences). Validate every cell and report what would change without writing (default false) (set_datatable_cells). Validate and report without importing, writing or saving; samplerFixes lists what fixSamplers would change (default false) (set_texture_settings). Validate every LOD and report what would move without writing anything (transform_skinned_part)"),
  dumpToFile: z.boolean().optional().describe("Write the geometry JSON to a file instead of returning it (get_mesh_geometry). Stream the complete snapshot to a JSON file instead of a page (default false); omit elementType, elementOffset and pageSize (get_static_mesh_geometry). Write the whole selection to a JSON file and return only the summary (read_skeletal_mesh_vertices)"),
  duplicateMethod: z.string().optional().describe("content (same class, size and saved hash) | name (same name and class in several folders) | both (default)"),
  edgeLength: z.number().optional().describe("Target edge length in centimetres (simplifyMode edgeLength or clusterEdgeLength)"),
  edits: z.array(z.object({ vertexIndex: z.number().int().describe("Source MeshDescription vertex ID"), influences: z.array(z.record(z.string(), z.unknown())).describe("1-64 entries of {boneName, weight? (0 to 1) | rawWeight? (1 to 65535)}") })).optional().describe("Selected source vertices and their complete replacement influences (1-256)"),
  elementOffset: z.number().int().min(0).max(1000000).optional().describe("Offset in the selected table, not an element ID (default 0)"),
  elements: z.array(z.unknown()).optional().describe("Values to append, validated before any is written (append_asset_array_elements). Values to remove; every element equal to one of them goes (remove_asset_array_elements)"),
  elementType: z.enum(["vertices","corners","triangles"]).optional().describe("Element table to page (default triangles); read all three tables for a complete capture"),
  enable: z.boolean().optional().describe("Turn lightmap UV generation on (default) or off"),
  enabled: z.boolean().optional().describe("Value to write to bOptimizeForInstancing"),
  entryKey: z.unknown().optional().describe("Existing map key or array key-field value; must match exactly one entry"),
  excludeMaterialSlots: z.array(z.number().int()).optional().describe("Leave out triangles of these material slots"),
  excludePaths: z.array(z.string()).optional().describe("Skip packages whose name starts with one of these"),
  expandDepth: z.number().int().optional().describe("Inline the properties of subobjects the asset owns to this depth, 0-5 (default 0)"),
  expandExternal: z.boolean().optional().describe("Also follow references to other assets when expanding (default false)"),
  expectedKeys: z.array(z.string()).optional().describe("Keys the CSV must carry, checked before the asset is touched"),
  factor: z.union([z.number(), z.object({ x: z.number(), y: z.number(), z: z.number() })]).optional().describe("Uniform factor, or {x, y, z} per axis; every component must be above 0"),
  factoryClass: z.string().optional().describe("UFactory subclass by name or /Script path (default: picked by extension)"),
  factoryProperties: z.record(z.string(), z.unknown()).optional().describe("Factory properties by UPROPERTY name or dotted path, set before the import"),
  fieldGuid: z.string().optional().describe("Member by GUID, stable across renames; wins over fieldName (edit_user_defined_struct). Member by GUID, stable across renames (rename_struct_field)"),
  fieldName: z.string().optional().describe("Member by friendly or internal name; add_field names the new member with it (edit_user_defined_struct). Member by friendly or internal name (rename_struct_field). Row-struct field to write (set_datatable_cell)"),
  fields: z.record(z.string(), z.unknown()).optional().describe("Alias for row"),
  filename: z.string().optional().describe("Alias for filePath"),
  filePath: z.string().optional().describe(".csv file to fill the new table from (create_datatable). Alias for outputPath (export_texture). Source FBX on disk; exclusive with filePaths (import_animation). JSON or CSV file to replace the table from (import_curvetable). Source file on disk (import_file, import_skeletal_mesh, import_static_mesh, import_texture). Font file on disk: .ttf, .otf, .ttc or .otc (import_font). CSV file to merge into the table (import_stringtable). Alias for csvPath (import_stringtable_csv). New source file to record and reimport from (reimport_asset). .csv (or .json) file to replace the table from (reimport_datatable)"),
  filePaths: z.array(z.string()).optional().describe("Batch: up to 200 FBX files imported into one folder with the same settings"),
  fill: z.number().optional().describe("Set every vertex to this value first"),
  fillHoles: z.boolean().optional().describe("Cap each piece where the plane cut it (default true) (apply_mesh_fracture). Close the holes the cut opens (default true) (mesh_boolean)"),
  fillMethod: z.string().optional().describe("Automatic (default) | MinimalFill | PolygonTriangulation | TriangleFan | PlanarProjection"),
  fix: z.string().optional().describe("naming (rename to the convention) | unreferenced (quarantine or delete)"),
  fixSamplers: z.boolean().optional().describe("Set each material node sampling a changed texture to the sampler type it now needs (default true); the affected materials recompile once either way"),
  flipCutSide: z.boolean().optional().describe("Keep the other side of the plane instead (default false)"),
  flipGreenChannel: z.boolean().optional().describe("Flip the normal green channel; normal preset defaults to false"),
  flipU: z.boolean().optional().describe("Mirror across U"),
  flipV: z.boolean().optional().describe("Mirror across V"),
  fontFaces: z.array(z.string()).optional().describe("FontFace asset paths, one typeface entry each"),
  force: z.boolean().optional().describe("Delete even when other packages reference it, closing open editors (default false) (delete_asset). Delete referenced assets too, closing open editors (default false) (delete_asset_batch). Also delete the assets inside (default false: only empty folders) (delete_folder). Rebuild even when the settings already match (generate_lightmap_uvs). World renames only: merge into a destination that already holds external packages (used by rollback) (move_asset, rename_asset). Write the package even when it is not dirty (needs assetPath or assetPaths) (save_asset). With no assetPaths: clear the index and rebuild every embedding instead of reusing cached ones (default false) (semantic_search_index)"),
  format: z.string().optional().describe("R8 | RG8 | RGBA8 | RGBA8_SRGB | R16F | RG16F | RGBA16F | R32F | RG32F | RGBA32F | RGB10A2 (default RGBA8_SRGB) (create_render_target_2d). DataTable: json | csv; MaterialInstance: json (resolved parameters and overrides). Meshes pick the exporter from the outputPath extension (.fbx, or .glb/.gltf through the glTF Exporter plugin); a format given for a mesh must match it. Textures use PNG (export_asset). json | csv (default: from the file extension) (import_curvetable)"),
  fromChannel: z.number().optional().describe("Source channel (op=copy)"),
  gapWidth: z.number().optional().describe("How far apart the halves of each cut are pushed, in centimetres (default 0.01)"),
  garmentSection: z.number().int().optional().describe("Render section of the garment"),
  generateLightmapUVs: z.boolean().optional().describe("Generate lightmap UVs (default true)"),
  generateMips: z.boolean().optional().describe("Generate mipmaps automatically (default false)"),
  geometrySource: z.enum(["sourceModel","renderData"]).optional().describe("sourceModel reads the authored MeshDescription; renderData reads built LOD buffers, including Nanite fallback geometry"),
  graphName: z.string().optional().describe("Graph to author in, by name or unique substring (required when the asset has several graphs) (add_graph_node, connect_graph_pins, disconnect_graph_pins, remove_graph_node). Only graphs whose name contains this (read_asset_graph)"),
  gridX: z.number().int().optional().describe("Pieces along X for grid (default 2)"),
  gridY: z.number().int().optional().describe("Pieces along Y for grid (default 2)"),
  gridZ: z.number().int().optional().describe("Pieces along Z for grid (default 1)"),
  groupBy: z.string().optional().describe("Dot path to group matches by (max 200 groups)"),
  groups: z.record(z.string(), z.unknown()).optional().describe("Texture paths per profile: {normal?, grayscale?, baseColor?, hdr?}"),
  hard: z.boolean().optional().describe("Include hard dependencies (default true)"),
  height: z.number().int().optional().describe("Pixel height, 1-8192 (default 512)"),
  hinting: z.string().optional().describe("Default (default) | Auto | AutoLight | Monochrome | None"),
  hullTargetFaceCount: z.number().int().optional().describe("Faces to simplify each hull down to (default 25)"),
  ignoreExtraFields: z.boolean().optional().describe("With csvString or filePath: ignore CSV columns the row struct lacks, as the DataTable Options dialog's Ignore Extra Fields (create_datatable). For a .csv with rowStruct: ignore CSV columns the row struct lacks, as the dialog's Ignore Extra Fields (import_file). CSV only: ignore columns the row struct lacks, as the DataTable Options dialog's Ignore Extra Fields (reimport_datatable)"),
  ignoreMissingFields: z.boolean().optional().describe("With csvString or filePath: accept rows missing row-struct fields, as the dialog's Ignore Missing Fields (create_datatable). For a .csv with rowStruct: accept rows missing row-struct fields, as the dialog's Ignore Missing Fields (import_file). CSV only: accept rows missing row-struct fields, as the dialog's Ignore Missing Fields (reimport_datatable)"),
  ignoreRedirectorReferencers: z.boolean().optional().describe("Do not count a redirector stub as a referencer (default true)"),
  imageSize: z.number().optional().describe("PNG edge length (default 1024, max 4096)"),
  importAnimations: z.boolean().optional().describe("Also import the animations the file carries, bound to the imported skeleton, and read each back under animations (default false)"),
  importCustomAttribute: z.boolean().optional().describe("Import FBX custom attributes as curves (default true)"),
  importer: z.enum(["auto","interchange","legacy"]).optional().describe("auto uses Interchange on 5.8 and later, legacy on older versions; interchange passes an explicit pipeline stack"),
  importKeyField: z.string().optional().describe("With csvString or filePath: the column whose values name the rows, as the dialog's Import Key Field (create_datatable). For a .csv with rowStruct: the column whose values name the rows, as the dialog's Import Key Field (import_file). CSV only: the column whose values name the rows, as the dialog's Import Key Field (reimport_datatable)"),
  importMaterials: z.boolean().optional().describe("Import materials (default true)"),
  importMorphTargets: z.boolean().optional().describe("Import morph targets (default true)"),
  importSettings: z.record(z.string(), z.unknown()).optional().describe("FbxAnimSequenceImportData or FbxImportUI fields by UPROPERTY name or dotted path"),
  importTextures: z.boolean().optional().describe("Import textures (default true)"),
  importUniformScale: z.number().optional().describe("Uniform import scale (default 1.0); 100 fixes metre-authored FBX (import_skeletal_mesh). Uniform import scale; 100 fixes metre-authored FBX (import_static_mesh)"),
  include: z.array(z.string()).optional().describe("positions | uvs | normals | triangles (omit for all four) (get_mesh_geometry). Data per vertex: any of positions, weights, triangles (default positions and weights) (read_skeletal_mesh_vertices)"),
  includeBones: z.boolean().optional().describe("false returns only scaleSummary and boneCount, with no bones (default true)"),
  includeChildBones: z.boolean().optional().describe("With boneNames, also select every bone below each named bone (default false) (read_skeletal_mesh_vertices). Also allow every bone below each allowed bone (default false) (restrict_skeletal_mesh_influences)"),
  includeDetails: z.boolean().optional().describe("Classify Blueprint and map/external-actor references, following Blueprint referencers (default false)"),
  includeIslands: z.boolean().optional().describe("Include the per-island breakdown (default true)"),
  includeMeshInfo: z.boolean().optional().describe("Include mesh summary and static mesh collision for each queried asset (default false)"),
  includeMetadata: z.boolean().optional().describe("Include registry metadata: skeletonPath and playLength in seconds; unavailable playLength is null (default false)"),
  includeMorphTargets: z.boolean().optional().describe("Skeletal mesh, FBX or glTF: include morph targets (default: the exporter's setting)"),
  includeOverlap: z.boolean().optional().describe("Compute the overlapping-area fraction (default true)"),
  includePins: z.boolean().optional().describe("Include each node's pins and links (default true)"),
  includePositions: z.boolean().optional().describe("Also return each vertex's component-space position (default false)"),
  includeSoft: z.boolean().optional().describe("Follow soft references too (default false, as the Size Map does)"),
  includeTransforms: z.boolean().optional().describe("Include rest-pose transforms (default true)"),
  includeValues: z.boolean().optional().describe("Include each property's value (default true) (get_asset_properties). Include each property's value (default false) (read_asset_properties)"),
  includeVertexIds: z.boolean().optional().describe("List the outer, inner and single-walled vertex IDs (default true)"),
  includeWorlds: z.boolean().optional().describe("Report maps as unreferenced too (default false)"),
  index: z.number().optional().describe("Enumerator index for rename_value and remove_value"),
  indices: z.array(z.number().int()).optional().describe("Element indices to remove; each must exist"),
  initialPatchCount: z.number().optional().describe("Starting patch count for patchBuilder"),
  inPlace: z.boolean().optional().describe("Overwrite assetPath instead of writing a separate asset (default false); not with outputPath, and the one form with no rollback (apply_mesh_hole_fill, apply_mesh_mirror, apply_mesh_remesh, apply_mesh_simplify). Overwrite targetPath instead (default false); not with outputPath, and the only destructive form (mesh_boolean)"),
  interpMode: z.string().optional().describe("linear (default) | constant | cubic | none"),
  inwardOffsetCm: z.number().optional().describe("How far inside the garment's outer surface the sheet sits, 0 to 10 cm (default 0.1)"),
  islandSource: z.string().optional().describe("UVIslands (default) | PolyGroups"),
  items: z.array(z.record(z.string(), z.unknown())).optional().describe("Asset updates: [{assetPath, properties}], max 500 (bulk_set_asset_properties). DataAsset descriptors: [{name, packagePath, className, properties?}], max 500 (bulk_upsert_data_assets). [{sourcePath, destinationPath}], 1 to 500; the destination must not exist (derive_static_meshes). Textures to import, 1-500: {filePath, packagePath?, name?, replaceExisting?, preset?: normal|masks|color, settings?: {compressionSettings?, lodGroup?, sRGB?, neverStream?, flipGreenChannel?, maxTextureSize?}}. Settings may also be given directly on each item; direct fields win. All entries are validated before import (import_texture_batch)"),
  iterations: z.number().int().optional().describe("Remeshing passes (default: the engine's)"),
  jitter: z.number().optional().describe("0 to 0.45, how far a slice or grid cut may wander from even spacing (default 0)"),
  jointBands: z.record(z.string(), z.unknown()).optional().describe("{joint, from?: -12, to?: 12, step?: 2, radius?}: the share on the joint's bone and below it in bands of cm along the limb from the joint, with the top other bones per band"),
  jsonPath: z.string().optional().describe("Alias for filePath (import_curvetable). JSON file to replace the table from (reimport_datatable)"),
  jsonString: z.string().optional().describe("The same rows object as JSON text, used when rows is omitted (fill_datatable_from_json). JSON rows to replace the table from (import_curvetable). JSON text to replace the table from (reimport_datatable)"),
  keepLodBuildSettings: z.boolean().optional().describe("On a re-import over an existing mesh, put each LOD's build settings (recompute normals, remove degenerates, thresholds) back as they were before (default false)"),
  keepMaterialSlots: z.array(z.number().int()).optional().describe("Only triangles of these material slots (analyze_mesh_topology). Keep only the triangles of these material slots in LOD 0 (default keep all) (derive_static_meshes)"),
  keepPaths: z.array(z.string()).optional().describe("Never report or touch packages whose name starts with one of these, such as a folder loaded by name from config"),
  key: z.string().optional().describe("Entry key (get_stringtable_entry, remove_stringtable_entry, remove_stringtable_entry_metadata, set_stringtable_entry, set_stringtable_entry_metadata). Text key (default the current one) (set_text_localization)"),
  keyField: z.string().optional().describe("Array element field to match, required for arrays (for example WeaponId)"),
  keyFilter: z.string().optional().describe("Case-insensitive substring filter on keys"),
  keys: z.array(z.record(z.string(), z.unknown())).optional().describe("Replacement keys, [] to clear: [{time, value, interpMode? (cubic default, linear, constant, none), tangentMode? (auto|smartAuto|user|break|none), tangentWeightMode? (none|arrive|leave|both), arriveTangent?, leaveTangent?, arriveTangentWeight?, leaveTangentWeight?}]. A tangent given without tangentMode is kept as a user tangent (set_curve_keys). Replacement keys: [{time, value, interpMode?, arriveTangent?, leaveTangent?}] (set_curvetable_keys)"),
  keyTimeTolerance: z.number().optional().describe("How close an existing key must be to be updated rather than added"),
  levelOfDetail: z.boolean().optional().describe("FBX mesh: write every LOD as an LOD group (default: the editor's saved FBX export setting)"),
  lightmapResolution: z.number().optional().describe("The mesh's lightmap resolution"),
  limit: z.number().int().optional().describe("Rows to return (default 200, max 2000) (bulk_read_asset_properties). Rows per page, 1 to 5000 (default 500) (list_assets). Bones per page (default every bone) (list_skeleton_bones). Rows per page, 1 to 2000 (default 50) (list_textures, search_assets_fts). Penetrating vertices to list, 0 to 20000 (default 100) (measure_section_penetration). Rows per page, 1 to 200 (default 20) (quick_search). Values per page (default 1000, at most 10000) (read_cloth_weight_map). Selected vertices to return inline, 1 to 20000 (default 2000); ignored with dumpToFile (read_skeletal_mesh_vertices). Most results to return, 1 to 200 (default 20) (semantic_search)"),
  loadingPolicy: z.string().optional().describe("LazyLoad (default) | Stream | Inline"),
  lod: z.number().int().optional().describe("Mesh: the LOD to export (default 0). glTF writes that LOD alone; FBX accepts only 0"),
  lodCount: z.number().int().optional().describe("Total LODs including LOD 0, 1 to 8"),
  lodGroup: z.string().optional().describe("Texture LOD group, applied to the imported texture (import_texture). Texture group, with or without TEXTUREGROUP_: World, Weapon, WeaponNormalMap, WeaponSpecular and the other engine values (set_texture_settings)"),
  lodIndex: z.number().int().optional().describe("Source LOD (default 0) (analyze_mesh_topology, build_garment_proxy_section, measure_section_layers, measure_section_penetration, offset_section_outward, read_mesh_normals_report, remove_skeletal_mesh_section). LOD to read when lodType names one (default 0) (apply_mesh_fracture, apply_mesh_hole_fill, apply_mesh_mirror, apply_mesh_remesh, apply_mesh_simplify, generate_mesh_collision). Mesh LOD (bind_cloth_to_section, unbind_cloth_from_section). Source LOD to act on (default 0) (check_uvs, export_uv_layout, generate_lightmap_uvs, read_uv_channels, set_uv_channel_count, transform_uvs, unwrap_uvs). Mesh LOD holding the section (create_clothing_from_section). LOD to read (default 0) (get_mesh_geometry). Source model (LOD) to read (default 0) (get_static_mesh_build_settings). Source model or render LOD index (default 0) (get_static_mesh_geometry). LOD to measure (default 0) (measure_mesh_geometry). LOD of each input to read when lodType names one (default 0) (mesh_boolean). Only return this LOD mapping; omitted returns every LOD (read_mesh_materials). Source LOD (default 0); generated LODs without source geometry are refused (read_skeletal_mesh_bone_vertex_bounds, read_skeletal_mesh_skin_weights, read_skeletal_mesh_vertices, read_skeletal_mesh_weight_report, restrict_skeletal_mesh_influences, set_skeletal_mesh_skin_weights). LOD to target (default 0); not with allLods (read_skeletal_mesh_build_settings, set_skeletal_mesh_build_settings, set_skeletal_mesh_optimize_for_instancing). Source model (LOD) to write (default 0) (set_static_mesh_build_settings)"),
  lods: z.array(z.number().int()).optional().describe("LOD indices whose source vertices move (default every LOD); generated LODs follow their base LOD"),
  lodSettings: z.array(z.record(z.string(), z.unknown())).optional().describe("Per-LOD settings instead: [{lodIndex, settings}]; not with settings"),
  lodType: z.string().optional().describe("MaxAvailable (default, ignores lodIndex) | HiResSourceModel | SourceModel | RenderData"),
  mapName: z.string().optional().describe("Weight map target: MaxDistance, BackstopDistance, BackstopRadius, AnimDriveStiffness, AnimDriveDamping, TetherEndsMask, or a Chaos target such as EdgeStiffness, Drag or Lift; an unknown name lists the valid ones"),
  markAsCustomized: z.boolean().optional().describe("Mark the collision customized so a reimport keeps it (default true)"),
  matchSubclasses: z.boolean().optional().describe("Also match subclasses of classNames (default true)"),
  materialPath: z.string().optional().describe("Material to assign"),
  materials: z.unknown().optional().describe("Material paths by slot index ([path, null, path]) or an object of slot name or index to material path"),
  materialSlotName: z.string().optional().describe("Material slot of the new section (default <garment slot>_Proxy); must not exist yet"),
  maxAssets: z.number().int().optional().describe("Assets the sweep walks before it reports scanTruncated (default 20000, max 200000) (audit_asset_hygiene, fix_asset_hygiene). Refuse to load more candidates than this (default 2000, max 20000) (bulk_read_asset_properties)"),
  maxBoundaryDeviationCm: z.number().optional().describe("Refuse when the sheet's outline strays farther than this from the garment's (default 1.5 x targetEdgeLengthCm)"),
  maxConvexHulls: z.number().int().optional().describe("Convex hulls the decomposition may produce (default 1)"),
  maxDepth: z.number().int().min(1).max(8).optional().describe("Maximum reference depth for includeDetails (default 2)"),
  maxDiscontinuities: z.number().int().min(0).optional().describe("Most split vertices listed, sharpest first (default 50)"),
  maxDistance: z.number().optional().describe("Largest vector distance a match may have (default the plugin's VectorDistanceCutoff)"),
  maxDoubleWalledShare: z.number().optional().describe("Refuse when more of the sheet than this is still double-walled, 0 to 1 (default 0)"),
  maxEdgeLengthSpread: z.number().optional().describe("Refuse when the edge lengths' standard deviation over their mean is above this (default 0.45)"),
  maxExpandedObjects: z.number().int().optional().describe("Cap on expanded objects (default 64)"),
  maxFixes: z.number().int().optional().describe("Refuse the call past this many assets (default 100)"),
  maxGapCm: z.number().optional().describe("Farthest apart two layers can be and still count as one double wall, in cm, above 0 and at most 50 (default 2)"),
  maxHolePerimeterCm: z.number().optional().describe("Holes with a shorter perimeter are filled; longer ones are openings (neck, arms, hem) and are kept (default 8 x targetEdgeLengthCm)"),
  maxIssues: z.number().int().optional().describe("Findings of each kind to list (default 200); the counts are always complete"),
  maxIterations: z.number().optional().describe("Measure and offset rounds before giving up, 1 to 20 (default 6) (offset_section_outward). Solver iteration cap (unwrap_uvs)"),
  maxNodes: z.number().optional().describe("Nodes reported per graph (default 500, max 5000)"),
  maxOverlapFraction: z.number().optional().describe("Overlap above this fraction of the lightmap channel is a fault (default 0.001)"),
  maxPackages: z.number().int().optional().describe("Stop a closure past this many packages (default 50000)"),
  maxPenetratingVertices: z.number().int().optional().describe("With bodySections, refuse when more sheet vertices than this are inside the body (default 0)"),
  maxResults: z.number().int().optional().describe("Most ids to return (default 1000) (get_primary_asset_ids). Alias for limit (list_assets, list_textures, search_assets_fts)"),
  maxSelfIntersections: z.number().int().optional().describe("Refuse when more pairs of sheet triangles cross than this (default 0)"),
  maxShapeCount: z.number().int().optional().describe("Cap on the shapes produced (default 0, uncapped)"),
  maxTextureSize: z.number().int().min(0).max(32768).optional().describe("Maximum texture size; 0 uses the source size"),
  meshType: z.string().optional().describe("skeletal (default) | static"),
  metaDataId: z.string().optional().describe("Metadata id to remove (remove_stringtable_entry_metadata). Metadata id, e.g. Comment (set_stringtable_entry_metadata)"),
  metaDataValue: z.string().optional().describe("Metadata value to store"),
  method: z.string().optional().describe("StandardQEM | VolumePreserving | AttributeAware (default) | AttributeAwareV2 (apply_mesh_simplify). AlignedBoxes | OrientedBoxes | MinimalSpheres | Capsules | ConvexHulls (default) | SweptHulls | MinVolumeShapes | LevelSets | BoundingBox (one box fitted to the whole mesh) (generate_mesh_collision). Simplifier (default AttributeAware) (regenerate_skeletal_lods). xatlas (default) | patchBuilder | expMap | conformal | spectralConformal | planar | box | cylinder (unwrap_uvs)"),
  minCoverage: z.number().optional().describe("Refuse when the sheet covers less of the garment's surface than this, 0 to 1 (default 0.95)"),
  minLightmapResolution: z.number().optional().describe("Packing resolution floor (default 64)"),
  minOpposition: z.number().optional().describe("How opposed the two layers' normals must be, 0 to 1, as minus their dot product (default 0.5)"),
  minPieceTriangles: z.number().int().optional().describe("Discard pieces with fewer triangles than this (default 4)"),
  minThickness: z.number().optional().describe("Thinnest a shape may be, in centimetres (default 1)"),
  minTriangleAngleDegrees: z.number().optional().describe("Refuse when any sheet triangle has a smaller angle, 0 to 60 (default 10)"),
  minWeight: z.number().optional().describe("Count a vertex for every bone weighing at least this much (0 < minWeight <= 1); omit to count each vertex once, for its dominant bone (read_skeletal_mesh_bone_vertex_bounds). With boneNames, keep a vertex only when its summed weight on the selected bones is at least this (0 < minWeight <= 1; default any positive weight) (read_skeletal_mesh_vertices)"),
  mode: z.string().optional().describe("Alias for curveType"),
  moveBone: z.boolean().optional().describe("Move the bone's reference pose with its vertices (default true); false moves only the vertices"),
  name: z.string().optional().describe("Asset name (create_asset_by_class, create_curvetable, create_customizable_object, create_data_asset, create_datatable, create_stringtable, create_user_defined_enum, create_user_defined_struct). Font asset name (create_font). Pipeline asset name, placed in packagePath (create_interchange_pipeline). Asset name, without '/' or '.' (create_render_target_2d). Subobject name (create_subobject). Enumerator to act on by short or display name; add_value uses it as the display name when displayName is omitted (edit_user_defined_enum). Asset name for a single filePath (default: the file name) (import_animation). Asset name (default: the file name) (import_file, import_skeletal_mesh, import_static_mesh, import_texture). FontFace asset name (default: the file name) (import_font)"),
  namePrefix: z.string().optional().describe("Prefix of each mesh's asset name, before the piece name (default SKM_)"),
  nameRegex: z.string().optional().describe("Regular expression matched against the asset name (up to 512 characters)"),
  namespace: z.string().optional().describe("StringTable namespace (create_stringtable). Text namespace, without the package marker (default the current one) (set_text_localization)"),
  namingRuleMode: z.string().optional().describe("merge (default, the caller's rules over the built-in table) | replace"),
  namingRules: z.array(z.object({ class: z.string().describe("Asset class name the registry reports, such as StaticMesh or WidgetBlueprint, not a class path"), prefix: z.string().optional().describe("Name prefix the class requires"), suffix: z.string().optional().describe("Name suffix the class requires") })).optional().describe("Naming convention entries"),
  nanite: z.string().optional().describe("inherit (default, match the source) | enable | disable (apply_mesh_fracture, apply_mesh_hole_fill, apply_mesh_mirror, apply_mesh_remesh, apply_mesh_simplify). inherit (default, match the target) | enable | disable (mesh_boolean)"),
  neverStream: z.boolean().optional().describe("Applied to the imported texture (import_texture). Keep every mip resident (set_texture_settings)"),
  newDisplayName: z.string().optional().describe("New display name for rename_field; add_field falls back to it for the name (edit_user_defined_struct). New display name; the member GUID is kept (rename_struct_field)"),
  newKey: z.unknown().optional().describe("Clone the selected entry to this unused key; omit to update in place"),
  newName: z.string().optional().describe("New asset name, together with assetPath (move_asset, rename_asset). New row name (rename_curvetable_row, rename_datatable_row)"),
  noAlpha: z.boolean().optional().describe("Factory option: drop the alpha channel"),
  noCompression: z.boolean().optional().describe("Factory option: import uncompressed"),
  node: z.string().optional().describe("Node to remove: nodeGuid, path, name or unique title"),
  nodeClass: z.string().optional().describe("Class the node action spawns"),
  offset: z.number().optional().describe("Refused: the row offset was replaced by cursor paging, because a row number cannot report that the folder changed. Use cursor and limit (list_assets). First bone index of the page (default 0) (list_skeleton_bones). First penetrating vertex to list, deepest first (default 0) (measure_section_penetration). First vertex of the page (default 0) (read_cloth_weight_map). First selected vertex to return (default 0); ignored with dumpToFile (read_skeletal_mesh_vertices)"),
  oldName: z.string().optional().describe("Row to rename"),
  onConflict: z.string().optional().describe("skip (default) | update | error (add_socket). When a piece asset exists: error (default) | replace (apply_mesh_fracture). When the output asset exists: error (default) | replace (apply_mesh_hole_fill, apply_mesh_mirror, apply_mesh_remesh, apply_mesh_simplify). update (default) | skip | error (bulk_upsert_data_assets). When the asset already exists: skip (default) returns it untouched | error refuses; it never overwrites (create_asset_by_class, create_data_asset, create_datatable, create_render_target_2d). skip (default) returns an existing table; error refuses (create_curvetable, create_stringtable). skip (default) | error (create_customizable_object). When the font exists: skip (default, report it) | error | update (rewrite its default typeface) (create_font). skip (default) returns an existing pipeline; error refuses (create_interchange_pipeline). reuse (default) | error (create_subobject). skip (default) returns an existing enum; error refuses (create_user_defined_enum). skip (default) returns an existing struct; error refuses (create_user_defined_struct). skip (default) returns an existing destination; error refuses (duplicate_asset). When the face exists: skip (default, report it) | error | replace (reimport its bytes) (import_font). When outputPath exists: error (default) | replace (mesh_boolean)"),
  op: z.string().optional().describe("add_value | rename_value | remove_value (edit_user_defined_enum). add_field | rename_field | set_field_type | remove_field (edit_user_defined_struct). generate (default) | clear (generate_mesh_collision). set (default) | add | remove | copy (set_uv_channel_count)"),
  operation: z.string().optional().describe("union | subtract | intersect | trimInside | trimOutside | newPolyGroupInside | newPolyGroupOutside"),
  optimizationLevel: z.string().optional().describe("Optimization level enum name, e.g. None or Maximum (default: the compile function's own)"),
  options: z.record(z.string(), z.unknown()).optional().describe("Dotted-path overrides on the new pipeline, e.g. {'MeshPipeline.bBuildNanite': true}"),
  order: z.string().optional().describe("flipScaleRotateTranslate (default) | translateRotateScaleFlip"),
  origin: z.record(z.string(), z.unknown()).optional().describe("Pivot for rotate and scale {u, v} (default 0.5, 0.5)"),
  otherPath: z.string().optional().describe("Asset of the same class to compare against"),
  outer: z.string().optional().describe("asset (default) | package"),
  outputBasePath: z.string().optional().describe("Pieces are written as outputBasePath_00, _01 and on (default '<assetPath>_Piece')"),
  outputPath: z.string().optional().describe("Asset to write (default '<assetPath>_Filled') (apply_mesh_hole_fill). Asset to write (default '<assetPath>_Mirrored') (apply_mesh_mirror). Asset to write (default '<assetPath>_Remeshed') (apply_mesh_remesh). Asset to write (default '<assetPath>_Simplified') (apply_mesh_simplify). Write every matched row to this JSON file and return the path instead of the rows (bulk_read_asset_properties). File to write; a relative path resolves against the project directory (export_asset). PNG file to write; a relative path resolves against the project directory (export_texture). PNG to write (default under Saved/UVLayouts) (export_uv_layout). File for dumpToFile; relative paths resolve under Saved/ (get_mesh_geometry). New .json destination for dumpToFile; relative paths stay under Saved/. Defaults to Saved/UE_MCP/MeshGeometry/<snapshotId>.json. Existing destinations are always refused. (get_static_mesh_geometry). Asset to write (default '<targetPath>_<Operation>') (mesh_boolean). Write the rows to this JSON file instead of returning them; relative paths resolve under Saved/ (read_datatable). File for dumpToFile; relative paths resolve under Saved/ (default Saved/UE_MCP/SkeletalMeshVertices/) (read_skeletal_mesh_vertices). Scale a copy written here and leave assetPath untouched (default: scale assetPath in place) (scale_mesh_geometry)"),
  overrides: z.record(z.string(), z.unknown()).optional().describe("Struct fields to patch; nested objects or dotted struct paths, preserving omitted fields"),
  pack: z.boolean().optional().describe("Repack the islands after unwrapping (default true)"),
  packagePath: z.string().optional().describe("Destination folder (default /Game) (create_asset_by_class, create_customizable_object, create_data_asset, create_render_target_2d, create_user_defined_enum, create_user_defined_struct). Destination folder (default /Game/CurveTables) (create_curvetable). Destination folder (default /Game/DataTables) (create_datatable). Folder for the font (default /Game/Fonts) (create_font). Folder for name (default /Game/Import) (create_interchange_pipeline). Destination folder (default /Game/StringTables) (create_stringtable). One package or object path, used when packages is omitted (get_asset_dependencies, get_asset_referencers). Destination folder (default /Game/Animations) (import_animation). Destination folder (import_file). Destination folder (default /Game/Fonts) (import_font). Destination folder (default /Game/Meshes) (import_skeletal_mesh, import_static_mesh). Destination folder (default /Game/Textures) (import_texture). Folder for entries that name none (default /Game/Textures) (import_texture_batch)"),
  packages: z.array(z.string()).optional().describe("Package or object paths to look up"),
  pageSize: z.number().int().min(1).max(512).optional().describe("Maximum elements per page (default 256, maximum 512)"),
  path: z.string().optional().describe("Alias for assetPath (add_curvetable_key, add_curvetable_row, add_datatable_row, add_graph_node, append_asset_array_elements, apply_mesh_fracture, apply_mesh_hole_fill, apply_mesh_mirror, apply_mesh_remesh, apply_mesh_simplify, asset_health_check, check_uvs, clone_datatable_rows, compile_customizable_object, connect_graph_pins, create_subobject, delete_asset, diff_asset, disconnect_graph_pins, edit_collection_entry, edit_user_defined_enum, edit_user_defined_struct, export_asset, export_texture, export_uv_layout, fill_datatable_from_json, force_reload_asset, generate_lightmap_uvs, generate_mesh_collision, get_asset_properties, get_curvetable_keys, get_datatable_row, get_mesh_geometry, get_static_mesh_build_settings, get_static_mesh_geometry, get_stringtable_entry, get_text_localization, get_texture_info, import_curvetable, import_stringtable, import_stringtable_csv, list_curvetable_rows, list_enum_values, list_skeleton_bones, list_stringtable_keys, list_struct_fields, measure_mesh_geometry, read_asset, read_asset_graph, read_asset_properties, read_curvetable, read_datatable, read_import_sources, read_stringtable, read_uv_channels, recenter_pivot, reimport_asset, reimport_datatable, reload_package, remove_asset_array_elements, remove_curvetable_row, remove_datatable_row, remove_datatable_rows, remove_graph_node, remove_stringtable_entry, remove_stringtable_entry_metadata, rename_curvetable_row, rename_datatable_row, rename_struct_field, save_asset, scale_mesh_geometry, set_asset_property, set_curve_keys, set_curvetable_keys, set_datatable_cell, set_datatable_cells, set_datatable_row, set_mesh_material, set_sk_material_slots, set_static_mesh_build_settings, set_stringtable_entry, set_stringtable_entry_metadata, set_text_localization, set_texture_settings, set_uv_channel_count, transform_uvs, unwrap_uvs, update_datatable_row). Content folder to create, e.g. /Game/Foo (create_folder). Content folder to delete (delete_folder). Content path to diagnose (diagnose_registry)"),
  paths: z.array(z.string()).optional().describe("Content folders to create; combined with path (create_folder). Alias for assetPaths (delete_asset_batch). Content folders to delete (delete_folder). Redirector packages, or the folders holding them (fixup_redirectors)"),
  pathsTo: z.array(z.string()).optional().describe("Packages to explain: the shortest dependency chain from each root to each, or null when it is not in the closure"),
  pattern: z.string().optional().describe("slice (default) | grid | random"),
  physicsAsset: z.string().optional().describe("Alias for physicsAssetPath"),
  physicsAssetPath: z.string().optional().describe("PhysicsAsset whose spheres and capsules become the cloth's collision"),
  pieceNodes: z.record(z.string(), z.unknown()).optional().describe("Map from each output piece name to the file's mesh node names (or material slot names) it holds; omit for one mesh named after the file"),
  pieces: z.number().int().optional().describe("Pieces along axis for slice, at least 2 (default 4)"),
  pivot: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Mesh-space point that stays fixed (default the mesh origin)"),
  planeCount: z.number().int().optional().describe("Random planes to cut with (default 3)"),
  planeNormal: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("The mirror plane's normal when axis is custom; a zero vector is refused"),
  planeOrigin: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("A point on the mirror plane (default the mesh origin)"),
  points: z.array(z.record(z.string(), z.unknown())).optional().describe("Pixels [{x, y}] whose exact values to return"),
  posX: z.number().optional().describe("Node X position"),
  posY: z.number().optional().describe("Node Y position"),
  preserveSettings: z.boolean().optional().describe("Texture: put back any compression, LOD group, sRGB, streaming, size, mip, filter or address setting the reimport changed (default true)"),
  preserveVertexOrder: z.boolean().optional().describe("Keep the existing vertex order (default true)"),
  preserveVertexPositions: z.boolean().optional().describe("Keep surviving vertices where they are (default false) (apply_mesh_simplify). Keep every remaining vertex at a position LOD 0 has, so small parts are not moved by collapses (default false) (regenerate_skeletal_lods)"),
  preset: z.enum(["normal","masks","color"]).optional().describe("normal: Normalmap linear with no green flip; masks: Masks linear; color: Default sRGB. Explicit settings override the preset"),
  profileName: z.string().optional().describe("Existing skin-weight profile; omit or pass 'default' for the default profile"),
  projectionTransform: z.record(z.string(), z.unknown()).optional().describe("Transform for the planar, box and cylinder projections"),
  properties: z.record(z.string(), z.unknown()).optional().describe("Property values keyed by property name (create_asset_by_class, create_data_asset). Property values, validated on a throwaway instance first (create_subobject). Config properties to set by reflection (set_cloth_config)"),
  propertyName: z.string().optional().describe("Path of the TArray property (append_asset_array_elements, remove_asset_array_elements). Path to a TArray of structs or TMap with struct values (edit_collection_entry). One property to read; dotted and indexed paths walk structs, arrays and instanced subobjects (get_asset_properties, read_asset_properties). Text property, dotted through structs and object references (get_text_localization, set_text_localization). Property path; dotted and indexed paths walk structs, arrays and instanced subobjects (set_asset_property)"),
  propertyNames: z.array(z.string()).optional().describe("Property paths to read off every matched asset; dotted paths walk nested structs (max 32)"),
  quarantineFolder: z.string().optional().describe("Where quarantined assets move, keeping their folder shape (default /Game/Quarantine)"),
  query: z.string().optional().describe("Words matched against names, classes and paths; every word must match. A leading BP_, M_ or DT_ keeps names with that prefix, and actor:, asset: or file: keeps one kind (quick_search). Words scored against each asset's name, class and path (search_assets_fts). Natural-language description of the assets to find (semantic_search)"),
  rasterSize: z.number().optional().describe("Raster resolution for the overlap estimate (default 512) (check_uvs). Raster resolution for the result's overlap estimate (default 512) (generate_lightmap_uvs, unwrap_uvs). Raster resolution for the coverage and overlap estimate (default 512) (read_uv_channels)"),
  recomputeNormals: z.boolean().optional().describe("Recompute normals on the written mesh (default false) (apply_mesh_fracture, apply_mesh_hole_fill, apply_mesh_mirror, apply_mesh_remesh, apply_mesh_simplify, mesh_boolean). LOD 0 build setting; omitted keeps the source's (derive_static_meshes)"),
  recomputeTangents: z.boolean().optional().describe("Recompute tangents on the written mesh (default false) (apply_mesh_fracture, apply_mesh_hole_fill, apply_mesh_mirror, apply_mesh_remesh, apply_mesh_simplify, mesh_boolean). LOD 0 build setting; omitted keeps the source's (derive_static_meshes)"),
  reconcile: z.boolean().optional().describe("Force a synchronous rescan first, which evicts pending-kill ghosts"),
  recursive: z.boolean().optional().describe("With directory, include subfolders (default true) (asset_size_map, generate_skeletal_mesh_lods). Include subfolders (default true) (audit_asset_hygiene, diagnose_registry, fix_asset_hygiene, list_assets). Include subfolders of directory (default true) (bulk_read_asset_properties)"),
  recursiveClasses: z.boolean().optional().describe("Include subclasses of classPaths (default true)"),
  referenceMesh: z.string().optional().describe("SkeletalMesh on targetSkeleton whose bone hierarchy, frames and height the fit takes"),
  refreshFiles: z.boolean().optional().describe("Re-walk Source/ and Config/ now instead of using the listing cached for 2 seconds (default false)"),
  regenerateImported: z.boolean().optional().describe("Also regenerate LODs that were imported rather than generated (default false)"),
  regexIgnoreCase: z.boolean().optional().describe("Case-insensitive nameRegex (default true)"),
  region: z.record(z.string(), z.unknown()).optional().describe("Pixel rectangle {x, y, width, height} to read (default the whole target)"),
  regions: z.array(z.object({ value: z.number().describe("Value the region's vertices take"), falloff: z.number().min(0).optional().describe("Distance in cm over which the value blends into the existing one outside an axis, box or sphere boundary (default 0, a hard edge)"), bones: z.array(z.string()).optional().describe("Vertices skinned to these bones"), minWeight: z.number().min(0).max(1).optional().describe("With bones: the summed skin weight on them a vertex needs (default 0.5)"), axis: z.enum(["x","y","z"]).optional().describe("Component-space axis for above and below"), above: z.number().optional().describe("With axis: vertices at or above this coordinate"), below: z.number().optional().describe("With axis: vertices at or below this coordinate"), boxMin: z.array(z.number()).optional().describe("Component-space box corner [x, y, z], with boxMax"), boxMax: z.array(z.number()).optional().describe("Component-space box corner [x, y, z], with boxMin"), center: z.array(z.number()).optional().describe("Component-space sphere centre [x, y, z], with radius"), nearBone: z.string().optional().describe("Sphere centred on this bone's reference pose, with radius"), nearSocket: z.string().optional().describe("Sphere centred on this socket, with radius"), radius: z.number().min(0).optional().describe("Sphere radius in cm, with center, nearBone or nearSocket") })).optional().describe("Regions applied in order after fill, weights and vertexWeights; a vertex must meet every selector a region gives"),
  relativeDensity: z.number().optional().describe("-2 to 2, bias toward more or fewer triangles in curved regions (remeshMode adaptive, default 0)"),
  relativeLocation: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Socket location relative to its parent (add_socket). New relative location (set_socket_transform)"),
  relativeRotation: z.object({ pitch: z.number(), yaw: z.number(), roll: z.number() }).optional().describe("Socket rotation relative to its parent (add_socket). New relative rotation (set_socket_transform)"),
  relativeScale: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Socket scale (add_socket). New relative scale (set_socket_transform)"),
  remeshMode: z.string().optional().describe("uniform (default, even edge lengths) | adaptive (denser where the surface curves)"),
  removeDegenerateFirst: z.boolean().optional().describe("Drop zero-area triangles before welding and filling (default false)"),
  removeDegenerates: z.boolean().optional().describe("Drop degenerate triangles when writing back into an existing mesh (default false) (apply_mesh_hole_fill, apply_mesh_mirror, apply_mesh_remesh, apply_mesh_simplify, mesh_boolean). LOD 0 build setting; omitted keeps the source's (derive_static_meshes)"),
  removedWeight: z.enum(["nearestAncestor","proportional"]).optional().describe("Where weight on other bones goes: nearestAncestor, the closest allowed bone up the hierarchy (default), or proportional, spread over the vertex's remaining allowed weights"),
  removeFromMesh: z.boolean().optional().describe("The editor's Remove from Mesh: disable the source section so it stops rendering, for a proxy section that drives another one (default false)"),
  removeFullyContainedShapes: z.boolean().optional().describe("Drop shapes entirely inside another (default true)"),
  removeRedundantKeys: z.boolean().optional().describe("Strip keys that do not change the value (default true)"),
  renames: z.array(z.object({ sourcePath: z.string().optional().describe("Asset to move, with destinationPath or with newPackagePath + newName"), destinationPath: z.string().optional().describe("Full destination package path including the asset name, e.g. /Game/Props/SM_Rock; a path naming an existing folder is refused"), assetPath: z.string().optional().describe("Asset to rename in place, with newName"), newPackagePath: z.string().optional().describe("Destination folder, with sourcePath and newName"), newName: z.string().optional().describe("New asset name, with assetPath or with sourcePath + newPackagePath") })).optional().describe("Rename descriptors, each exactly one of {sourcePath, destinationPath}, {assetPath, newName} or {sourcePath, newPackagePath, newName}; any other key is refused"),
  replace: z.boolean().optional().describe("Remove every existing simple shape, convex hulls included, before writing (default true); false appends"),
  replaceExisting: z.boolean().optional().describe("Overwrite the output file (default true) (export_asset). Replace a mesh already at an output path when nothing references it (default false) (fit_rigged_mesh_to_skeleton). Replace an asset already at the destination (default true) (import_file, import_skeletal_mesh). Remove entries the CSV does not carry (default false) (import_stringtable_csv)"),
  reprojectToInputMesh: z.boolean().optional().describe("Pull new vertices back onto the original surface each pass (default true)"),
  requireExactKeys: z.boolean().optional().describe("Also fail when the CSV carries keys expectedKeys does not list (default false)"),
  requireLightmapChannel: z.boolean().optional().describe("Treat a missing lightmap channel as a fault (default true for StaticMesh)"),
  restoreRawWeights: z.boolean().optional().describe("Rollback payloads only: restore the exact uint16 rawWeight values"),
  rgbaChannels: z.string().optional().describe("Channels to report, letters from rgba (default rgba)"),
  rotate: z.number().optional().describe("Rotation in degrees"),
  rotation: z.object({ pitch: z.number(), yaw: z.number(), roll: z.number() }).optional().describe("Rotation about the bone's origin, in space's axes (degrees)"),
  row: z.record(z.string(), z.unknown()).optional().describe("Row-struct fields to write; fields not named keep their values"),
  rowFilter: z.string().optional().describe("Case-insensitive substring filter on row names"),
  rowName: z.string().optional().describe("Row to key (add_curvetable_key). Row to add (add_curvetable_row). Row to append or overwrite (add_datatable_row, set_datatable_row, update_datatable_row). Row to read (get_curvetable_keys, get_datatable_row). Row to remove (remove_curvetable_row). Single row to remove (remove_datatable_row). One row to remove, in place of rowNames (remove_datatable_rows). Alias for oldName (rename_curvetable_row, rename_datatable_row). Row whose keys to replace (set_curvetable_keys). Existing row to edit (set_datatable_cell)"),
  rowNames: z.array(z.string()).optional().describe("Exact row names to return, in this order; names the table lacks are listed in missingRowNames (read_datatable). Rows to remove in one transaction, including clone rollback (remove_datatable_row). 1-500 rows to remove; names the table lacks are listed in missingRowNames (remove_datatable_rows)"),
  rows: z.record(z.string(), z.unknown()).optional().describe("Rows to upsert: {rowName: {field: value}}"),
  rowStruct: z.string().optional().describe("Row struct, e.g. /Script/Module.MyRow or a UserDefinedStruct path (create_datatable). For a .csv: the DataTable row struct the DataTable Options dialog would ask for (default: the row struct of a DataTable already at the destination). An unattended .csv import with neither is refused (import_file)"),
  sampleLimit: z.number().int().optional().describe("Sample asset names per group (default 5, max 25)"),
  save: z.boolean().optional().describe("Save the asset after the edit (default true) (add_graph_node, connect_graph_pins, disconnect_graph_pins, remove_graph_node). Save the package after the write (default true) (append_asset_array_elements, remove_asset_array_elements, set_asset_property). Save the written asset (default true) (apply_mesh_fracture, apply_mesh_hole_fill, apply_mesh_mirror, apply_mesh_remesh, apply_mesh_simplify, generate_mesh_collision, mesh_boolean). Save the mesh after the rebuild (default true) (build_garment_proxy_section, offset_section_outward, remove_skeletal_mesh_section, restore_skeletal_mesh_snapshot, restrict_skeletal_mesh_influences, scale_mesh_geometry, set_static_mesh_build_settings, transform_skinned_part). Save the changed packages (default true) (bulk_set_asset_properties, bulk_upsert_data_assets). Save the table after editing (default true) (clone_datatable_rows). Save the new asset (default true) (create_customizable_object). Save the owning package (default true) (create_subobject). Save each new mesh (default true) (derive_static_meshes). Save the package after editing (default true) (edit_collection_entry). Save the new meshes and materials (default true) (fit_rigged_mesh_to_skeleton). Save what changed (default true) (fix_asset_hygiene). Save the repointed referencers (default true); false leaves them dirty in memory and keeps every redirector they reference (fixup_redirectors). Save the mesh (default true) (generate_lightmap_uvs, regenerate_skeletal_lods, set_mesh_simple_collision, set_skeletal_mesh_build_settings, set_uv_channel_count, transform_uvs, unwrap_uvs). Save each changed mesh (default true) (generate_skeletal_mesh_lods, set_mesh_materials_batch). Save each imported asset and report saved per asset (default true; false leaves them dirty) (import_file). Save all imported assets (default false) (import_skeletal_mesh). Save the table (default true) (import_stringtable_csv). Save changed assets (default true) (import_texture_batch). Save the reimported asset's package (default false: it is left dirty) (reimport_asset). Save after removing rows (default true) (remove_datatable_row, remove_datatable_rows). Save the package (default true); false leaves it dirty (set_curve_keys). Save the package after the write (default false) (set_datatable_cells). Save the asset (default true) (set_geometry_cache_materials). Save changed textures, and materials whose sampler type was fixed (default false; otherwise leave the packages dirty) (set_texture_settings)"),
  saveContentPackages: z.boolean().optional().describe("Include content packages (default true)"),
  saveMapPackages: z.boolean().optional().describe("Include map packages (default true)"),
  scale: z.record(z.string(), z.unknown()).optional().describe("UV-space scale {u, v}; a zero component is refused"),
  scaleCollision: z.boolean().optional().describe("Scale the simple collision with the geometry (default true)"),
  scaleFactor: z.union([z.object({ x: z.number(), y: z.number(), z: z.number() }), z.number()]).optional().describe("Scale about the bone's origin along space's axes, a number for uniform or {x,y,z}; applied before rotation and translation. Requires moveBone=false"),
  scaleSockets: z.boolean().optional().describe("Move socket locations with the geometry (default true)"),
  sectionIndex: z.number().int().optional().describe("Render section to bind (bind_cloth_to_section). Render section whose geometry becomes the simulation mesh (create_clothing_from_section). One render section (omit for every section) (get_mesh_geometry). One render section (omit to measure the whole LOD) (measure_mesh_geometry). Render section whose source vertices to select; not with vertexIds (read_skeletal_mesh_weight_report, restrict_skeletal_mesh_influences). Render section whose geometry to delete from the source LOD (remove_skeletal_mesh_section). Render section to unbind (unbind_cloth_from_section)"),
  seed: z.number().int().optional().describe("Seed for plane placement and jitter (default 0); the same seed gives the same pieces"),
  selection: z.record(z.string(), z.unknown()).optional().describe("What to transform: {mode: all|island|normal|polygonGroup, islandIndices?, normalDirection?, normalAngleTolerance?, polygonGroups?, materialSlotNames?}"),
  setLightmapCoordinateIndex: z.boolean().optional().describe("Point LightMapCoordinateIndex at the destination channel (default true)"),
  settings: z.record(z.string(), z.unknown()).optional().describe("Build settings to write by FSkeletalMeshBuildSettings name, with or without the b prefix: bRecomputeNormals, bRecomputeTangents, bUseMikkTSpace, bComputeWeightedNormals, bRemoveDegenerates, thresholdPosition and the rest read_skeletal_mesh_build_settings lists (set_skeletal_mesh_build_settings). FMeshBuildSettings fields to write by name, e.g. {bRecomputeNormals: true}; get_static_mesh_build_settings lists them (set_static_mesh_build_settings). Texture settings {compressionSettings?, lodGroup?, sRGB?, neverStream?, flipGreenChannel?, maxTextureSize?}; top-level fields override this object (set_texture_settings)"),
  shapes: z.array(z.object({ type: z.enum(["box","sphere","capsule"]).describe("box | sphere | capsule"), center: z.object({ x: z.number(), y: z.number(), z: z.number() }).describe("Shape centre in the mesh's local space, in cm"), rotation: z.object({ pitch: z.number(), yaw: z.number(), roll: z.number() }).optional().describe("Shape rotation (box and capsule; default none)"), extent: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Box only: FULL lengths along X, Y and Z, the FKBoxElem X/Y/Z values, not half extents"), radius: z.number().optional().describe("Sphere and capsule radius, in cm"), length: z.number().optional().describe("Capsule only: the straight section between the hemispheres, so the full height is length + 2 x radius") })).optional().describe("Shapes to write, at most 256: [{type, center, rotation?, extent (box), radius (sphere, capsule), length (capsule)}]"),
  shares: z.array(z.number()).optional().describe("Fraction of LOD 0's triangles each LOD after it keeps, one value above 0 and at most 1 per LOD; more values than the mesh has LODs adds LODs (default halves per existing LOD: 0.5, 0.25, ...)"),
  showGrid: z.boolean().optional().describe("Draw the unit-square border (default true)"),
  showIslands: z.boolean().optional().describe("Colour each island separately (default true)"),
  showOverlaps: z.boolean().optional().describe("Highlight overlapping texels (default true)"),
  simplifyHulls: z.boolean().optional().describe("Simplify each hull down to hullTargetFaceCount (default true)"),
  simplifyMode: z.string().optional().describe("triangleCount (default) | vertexCount | tolerance | edgeLength | clusterEdgeLength | planar | polygroup | editorTriangleCount | editorVertexCount"),
  simplifyOutput: z.boolean().optional().describe("Collapse coplanar triangles the boolean introduced (default true)"),
  simplifyPlanarTolerance: z.number().optional().describe("How far from coplanar still counts as coplanar when simplifying (default 0.01)"),
  skeletalMeshPath: z.string().optional().describe("SkeletalMesh asset path"),
  skeletonPath: z.string().optional().describe("Skeleton the animation targets (import_animation). Existing Skeleton to target; omit to create one. An invalid path is refused before import (import_skeletal_mesh). Only assets whose Skeleton registry tag names this skeleton; accepts package or object paths (list_assets)"),
  skipExisting: z.boolean().optional().describe("Skip a mesh already at lodCount (default true)"),
  slotIndex: z.number().optional().describe("Material slot index (default 0)"),
  slots: z.array(z.record(z.string(), z.unknown())).optional().describe("Slot assignments: [{slotName? | slotIndex?, materialPath}]"),
  smoothingIterations: z.number().int().optional().describe("Passes that spread each move to its garment neighbours, 0 to 20 (default 2)"),
  smoothingRate: z.number().optional().describe("0 to 1, how far vertices move toward their neighbours each pass (default 0.25)"),
  smoothingType: z.string().optional().describe("Uniform | UVPreserving | Mixed (default)"),
  snapshotId: z.string().optional().describe("ID from the first response; required for continuation. Omit at offset 0 to capture current data. Cached pages never re-read the asset."),
  snapshotPath: z.string().optional().describe("Snapshot file a garment edit wrote, as its rollback names it"),
  socketName: z.string().optional().describe("Socket name (add_socket). Socket to remove (remove_socket). Socket to move (set_socket_transform)"),
  soft: z.boolean().optional().describe("Include soft dependencies (default true)"),
  sourceChannel: z.number().optional().describe("Channel the generator reads (default: the current setting)"),
  sourceFile: z.string().optional().describe("Rigged character to fit: a .glb, .gltf or .fbx file whose bone names match referenceMesh's"),
  sourceNode: z.string().optional().describe("Node of the source pin: nodeGuid, node path, name or unique title"),
  sourcePath: z.string().optional().describe("Asset to duplicate (duplicate_asset). Asset to rename, together with destinationPath (move_asset, rename_asset). Content folder to move (move_folder)"),
  sourcePin: z.string().optional().describe("Source pin name, when no pinId is given"),
  sourcePinDirection: z.string().optional().describe("input | output, to disambiguate sourcePin"),
  sourcePinId: z.string().optional().describe("pinId of the source pin (preferred)"),
  sourceString: z.string().optional().describe("Source string to write (set_stringtable_entry). Source string (default the current one) (set_text_localization)"),
  space: z.enum(["bone","component"]).optional().describe("Axes of translation, rotation and scale: the bone's bind-pose frame (default) or the mesh's component space"),
  spawnMode: z.string().optional().describe("auto (default) | action | direct"),
  splitAngleDeg: z.number().optional().describe("A vertex counts as split when two of its instances' normals differ by more than this (default 1)"),
  sRGB: z.boolean().optional().describe("Applied to the imported texture (import_texture). Treat the texture as sRGB (set_texture_settings)"),
  startIndex: z.number().int().optional().describe("First row index, for paging"),
  stride: z.number().int().optional().describe("Sample every Nth pixel in each axis for the stats, 1-1024 (default 1)"),
  stringTableId: z.string().optional().describe("Reference a string table entry instead: the table's asset path or id, with stringTableKey"),
  stringTableKey: z.string().optional().describe("Entry key in stringTableId"),
  structFields: z.array(z.object({ name: z.string().describe("Member display name"), type: z.string().optional().describe("Type: bool (default), int, int64, float, string, name, text, byte, a struct (Vector, struct:/Game/S.S), an enum, an object class such as Actor, or a container: struct:/Game/S.S[], TArray<int>, Set<Name>, Map<Name,int>") })).optional().describe("Initial members; with none the struct keeps its one default member"),
  suspectOnly: z.boolean().optional().describe("Only rows where a requested property is absent or null"),
  sweptHullAxis: z.string().optional().describe("X | Y | Z (default) | SmallestBoxDimension | SmallestVolume (method SweptHulls)"),
  targetEdgeLength: z.number().optional().describe("Edge length in centimetres to aim for (targetType TargetEdgeLength, default 1)"),
  targetEdgeLengthCm: z.number().optional().describe("Edge length the sheet is remeshed to, 0.1 to 100 cm (default the garment's longest side / 40, clamped to 0.5 to 8)"),
  targetGamma: z.number().optional().describe("Target gamma (default 0, the engine behavior)"),
  targetHeight: z.unknown().optional().describe("Height of the fitted character: \"match\" for referenceMesh's height (default), \"source\" for the file's own, or a height in cm"),
  targetNode: z.string().optional().describe("Node of the target pin"),
  targetPath: z.string().optional().describe("StaticMesh being cut; the result inherits its transform, materials, collision and Nanite setting"),
  targetPin: z.string().optional().describe("Target pin name, when no pinId is given"),
  targetPinDirection: z.string().optional().describe("input | output, to disambiguate targetPin"),
  targetPinId: z.string().optional().describe("pinId of the target pin"),
  targetSkeleton: z.string().optional().describe("Skeleton asset the new meshes use; it must hold every bone of referenceMesh"),
  targetTransform: z.object({ location: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Translation"), rotation: z.object({ pitch: z.number(), yaw: z.number(), roll: z.number() }).optional().describe("Rotation"), scale: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Scale (default 1)") }).optional().describe("Where the target sits for the boolean (default identity)"),
  targetTriangleCount: z.number().int().optional().describe("Approximate triangle count to aim for (targetType TriangleCount, default 1000)"),
  targetType: z.string().optional().describe("TriangleCount (default) | TargetEdgeLength"),
  textureCompression: z.string().optional().describe("None | Fast | HighQuality"),
  textureResolution: z.number().optional().describe("Resolution the packer targets (default 1024)"),
  time: z.number().optional().describe("Key time (add_curvetable_key). Seconds into animationPath (default 0) (measure_section_penetration)"),
  toChannel: z.number().optional().describe("Destination channel (op=copy)"),
  tolerance: z.number().optional().describe("Furthest in centimetres the surface may drift (simplifyMode tolerance)"),
  toolPath: z.string().optional().describe("StaticMesh doing the cutting"),
  toolTransform: z.object({ location: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Translation"), rotation: z.object({ pitch: z.number(), yaw: z.number(), roll: z.number() }).optional().describe("Rotation"), scale: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Scale (default 1)") }).optional().describe("Where the tool sits for the boolean (default identity)"),
  topN: z.number().int().optional().describe("Heaviest packages and direct dependencies listed per root (default 20, at most 500)"),
  translate: z.record(z.string(), z.unknown()).optional().describe("UV-space offset {u, v}"),
  translation: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Offset in space's axes (cm)"),
  triangleCount: z.number().int().optional().describe("Triangle count to reduce to (simplifyMode triangleCount or editorTriangleCount)"),
  trianglePercentages: z.array(z.number()).optional().describe("Triangle percentage of LOD 0 for each LOD after it, lodCount - 1 values above 0 and at most 100 (default the engine's reduction settings)"),
  type: z.string().optional().describe("Type for add_field (default bool) and set_field_type: a scalar, struct, enum or object type, or a container (struct:/Game/S.S[], TArray<int>, Set<Name>, Map<Name,int>). A field's typeSpec from list_struct_fields round-trips (edit_user_defined_struct). FPrimaryAssetType to list (omit for every type) (get_primary_asset_ids)"),
  typefaceNames: z.array(z.string()).optional().describe("Typeface entry names in fontFaces order, e.g. Regular, Bold, Italic (default: Default, then each face's asset name)"),
  typeFilter: z.string().optional().describe("Alias for classFilter"),
  unique: z.boolean().optional().describe("Skip values already in the array or earlier in elements (default false)"),
  unreferencedAction: z.string().optional().describe("quarantine (default, undoable) | delete (permanent, no rollback)"),
  uvChannel: z.number().int().optional().describe("UV channel to return (default 0)"),
  value: z.unknown().optional().describe("Key value (a number) (add_curvetable_key). Value to write: scalar, object, array or asset path (set_asset_property). Value to write (set_datatable_cell). Source string to write, when sourceString is omitted (set_stringtable_entry)"),
  valueFormat: z.string().optional().describe("text (default, Unreal export text) | json (structured values)"),
  values: z.array(z.string()).optional().describe("Initial enumerator display names"),
  vertexColorImportOption: z.enum(["replace","ignore","override"]).optional().describe("FBX/OBJ vertex colours: replace keeps the file's (default), ignore keeps an existing mesh's or white, override paints vertexOverrideColor"),
  vertexCount: z.number().int().optional().describe("Vertex count to reduce to, at least 4 (simplifyMode vertexCount or editorVertexCount)"),
  vertexIds: z.array(z.number().int()).optional().describe("Source vertex IDs to select, any number; not with sectionIndex"),
  vertexIndices: z.array(z.number().int()).optional().describe("Source MeshDescription vertex IDs to read (1-256)"),
  vertexOverrideColor: z.record(z.string(), z.unknown()).optional().describe("Colour for vertexColorImportOption=override, as {r,g,b,a} 0-1 (default white)"),
  vertexWeights: z.array(z.object({ index: z.number().int().describe("Simulation vertex index"), value: z.number().describe("Value for that vertex") })).optional().describe("Values for chosen vertices"),
  weights: z.array(z.number()).optional().describe("One value per simulation vertex, in vertex order"),
  weldAlongPlane: z.boolean().optional().describe("Weld the two halves along the plane (default true)"),
  weldFirst: z.boolean().optional().describe("Weld coincident boundary edges before filling (default true) (apply_mesh_hole_fill). Weld coincident edges before fitting, so unwelded faces fit as one island rather than one shape each (default true) (generate_mesh_collision)"),
  weldTolerance: z.number().optional().describe("Weld vertices closer than this (cm) before counting edges (default exact position) (analyze_mesh_topology). How close two boundary edges must be to weld (default 1e-6) (apply_mesh_hole_fill). How close two edges must be to weld (default 1e-6) (generate_mesh_collision)"),
  where: z.array(z.object({ field: z.string().describe("Dot path into the row, e.g. props.CullDistance.Max, className or suspect"), op: z.string().optional().describe("eq (default), ne, lt, lte, gt, gte, contains, notContains, startsWith, endsWith, in, notIn, exists, notExists, isNull, isNotNull, isTrue, isFalse"), value: z.unknown().optional().describe("Operand the op compares against") })).optional().describe("Predicates evaluated in the editor (max 24)"),
  whereMode: z.string().optional().describe("all (default) | any"),
  widgetName: z.string().optional().describe("A widget in a Widget Blueprint's tree that owns the property"),
  width: z.number().int().optional().describe("Pixel width, 1-8192 (default 512)"),
};

/** Declare an action for a spec'd bridge method: effect, summary, method. */
export const specBp = makeSpecBp(handlerSpecs);
