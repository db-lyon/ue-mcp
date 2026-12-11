// @session independent: Generated parameter declarations from the recorded C++ specs; data only, with no editor state.
// GENERATED FILE - do not edit.
//
// Written by scripts/generate-handler-specs.mjs from tests/golden/handler-specs.json,
// which is recorded from the parameter specs the C++ handlers register with
// (npm run specs:record). To change a parameter, change its RegisterHandler
// spec, re-record, and regenerate (#1057).
import { z } from "zod";
import { makeSpecBp, type HandlerSpecs } from "../../surface/handler-spec.js";

/** The recorded contract of every spec'd level handler. */
export const handlerSpecs: HandlerSpecs = {
  "actors_in_box": {
    "category": "level",
    "params": [
      {
        "name": "min",
        "type": "vec3",
        "required": true,
        "description": "Box minimum corner, world space"
      },
      {
        "name": "max",
        "type": "vec3",
        "required": true,
        "description": "Box maximum corner, world space; at least min on every axis"
      },
      {
        "name": "mode",
        "type": "string",
        "required": false,
        "description": "overlap (default): bounds intersect the box | contained: bounds lie fully inside it"
      },
      {
        "name": "includeHidden",
        "type": "boolean",
        "required": false,
        "description": "Include actors hidden in the queried world (default false)"
      },
      {
        "name": "classFilter",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring over the actor class name"
      },
      {
        "name": "onlyColliding",
        "type": "boolean",
        "required": false,
        "description": "Only colliding components contribute to the bounds (default false)"
      },
      {
        "name": "limit",
        "type": "integer",
        "required": false,
        "description": "Rows returned (default 200, max 2000)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "add_actor_tag": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "tag",
        "type": "string",
        "required": true,
        "description": "Actor tag"
      }
    ]
  },
  "add_component_to_actor": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "componentClass",
        "type": "string",
        "required": true,
        "description": "Component class: short name or full path"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": true,
        "description": "Name of the new component"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the label or name is taken: skip (default) | error"
      }
    ]
  },
  "add_hismc_instances": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Component instance name"
      },
      {
        "name": "transforms",
        "type": "array",
        "required": true,
        "description": "Transforms {location, rotation?, scale?} to add",
        "items": "object"
      },
      {
        "name": "worldSpace",
        "type": "boolean",
        "required": false,
        "description": "Treat transforms as world space (default true)"
      }
    ]
  },
  "add_hlod_setup": {
    "category": "level",
    "params": [
      {
        "name": "partitionName",
        "type": "string",
        "required": true,
        "description": "Runtime partition name, as list_runtime_partitions reports it"
      },
      {
        "name": "setupName",
        "type": "string",
        "required": true,
        "description": "Name of the spatially loaded HLOD setup to add"
      }
    ]
  },
  "add_instances": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Component instance name"
      },
      {
        "name": "transforms",
        "type": "array",
        "required": true,
        "description": "Transforms {location, rotation?, scale?} to add",
        "items": "object"
      },
      {
        "name": "worldSpace",
        "type": "boolean",
        "required": false,
        "description": "Treat transforms as world space (default true)"
      }
    ]
  },
  "add_post_process_blendable": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "materialPath",
        "type": "string",
        "required": true,
        "description": "Material to add as a blendable",
        "aliases": [
          "material"
        ]
      },
      {
        "name": "weight",
        "type": "number",
        "required": false,
        "description": "Blend weight (default 1)"
      }
    ]
  },
  "add_runtime_cell_transformer": {
    "category": "level",
    "params": [
      {
        "name": "transformerClass",
        "type": "string",
        "required": true,
        "description": "WorldPartitionRuntimeCellTransformer subclass: short name, Module.Class or /Script path",
        "aliases": [
          "className"
        ]
      },
      {
        "name": "properties",
        "type": "object",
        "required": false,
        "description": "Property name to value, applied to the new transformer instance"
      },
      {
        "name": "position",
        "type": "integer",
        "required": false,
        "description": "Stack index to insert at; -1 (default) appends"
      },
      {
        "name": "skipIfPresent",
        "type": "boolean",
        "required": false,
        "description": "Report an existing transformer of this class instead of adding a duplicate (default true)"
      }
    ]
  },
  "add_runtime_partition": {
    "category": "level",
    "params": [
      {
        "name": "partitionName",
        "type": "string",
        "required": true,
        "description": "Name of the runtime partition to add"
      },
      {
        "name": "partitionClass",
        "type": "string",
        "required": false,
        "description": "RuntimePartition class (default /Script/Engine.RuntimePartitionLHGrid)"
      }
    ],
    "contractExempt": "The contract name and the default class are valid, so on a runtime hash set map the call would add a partition"
  },
  "add_streaming_sublevel": {
    "category": "level",
    "params": [
      {
        "name": "levelPath",
        "type": "string",
        "required": true,
        "description": "Map package to add as a streaming sub-level"
      },
      {
        "name": "streamingClass",
        "type": "string",
        "required": false,
        "description": "LevelStreamingDynamic (default) | LevelStreamingAlwaysLoaded"
      },
      {
        "name": "location",
        "type": "vec3",
        "required": false,
        "description": "Sub-level offset"
      },
      {
        "name": "initiallyLoaded",
        "type": "boolean",
        "required": false,
        "description": "Load the sub-level with the persistent level"
      },
      {
        "name": "initiallyVisible",
        "type": "boolean",
        "required": false,
        "description": "Make the sub-level visible when loaded"
      }
    ],
    "contractExempt": "Hands the contract path to AddLevelToWorld, which loads the package; nothing it reads fails first"
  },
  "aim_actor_at": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "targetPoint",
        "type": "vec3",
        "required": false,
        "description": "World point to look at"
      },
      {
        "name": "targetActor",
        "type": "string",
        "required": false,
        "description": "Label of the actor to look at"
      },
      {
        "name": "targetActorPath",
        "type": "string",
        "required": false,
        "description": "Object path of the actor to look at"
      },
      {
        "name": "roll",
        "type": "number",
        "required": false,
        "description": "Roll in degrees (default 0)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "attach_actor": {
    "category": "level",
    "params": [
      {
        "name": "childLabel",
        "type": "string",
        "required": false,
        "description": "Child actor label; pass childLabel or childPath"
      },
      {
        "name": "childPath",
        "type": "string",
        "required": false,
        "description": "Child actor object path"
      },
      {
        "name": "parentLabel",
        "type": "string",
        "required": false,
        "description": "Parent actor label; pass parentLabel or parentPath"
      },
      {
        "name": "parentPath",
        "type": "string",
        "required": false,
        "description": "Parent actor object path"
      },
      {
        "name": "attachRule",
        "type": "string",
        "required": false,
        "description": "KeepWorld | KeepRelative | SnapToTarget"
      },
      {
        "name": "socketName",
        "type": "string",
        "required": false,
        "description": "Socket or bone on the resolved parent component"
      }
    ]
  },
  "attach_component": {
    "category": "level",
    "params": [
      {
        "name": "childLabel",
        "type": "string",
        "required": false,
        "description": "Child actor label; pass childLabel or childPath"
      },
      {
        "name": "childPath",
        "type": "string",
        "required": false,
        "description": "Child actor object path"
      },
      {
        "name": "parentLabel",
        "type": "string",
        "required": false,
        "description": "Parent actor label; pass parentLabel or parentPath"
      },
      {
        "name": "parentPath",
        "type": "string",
        "required": false,
        "description": "Parent actor object path"
      },
      {
        "name": "childComponentName",
        "type": "string",
        "required": false,
        "description": "Child SceneComponent instance name; omitted selects the actor root"
      },
      {
        "name": "parentComponentName",
        "type": "string",
        "required": false,
        "description": "Parent SceneComponent instance name; omitted selects the actor root"
      },
      {
        "name": "attachRule",
        "type": "string",
        "required": false,
        "description": "KeepWorld | KeepRelative | SnapToTarget"
      },
      {
        "name": "weldSimulatedBodies",
        "type": "boolean",
        "required": false,
        "description": "Weld simulated bodies during attachment (default false)"
      },
      {
        "name": "socketName",
        "type": "string",
        "required": false,
        "description": "Socket or bone on the resolved parent component"
      },
      {
        "name": "relativeLocation",
        "type": "vec3",
        "required": false,
        "description": "Relative location set after the attach, in the parent component or socket frame"
      },
      {
        "name": "relativeRotation",
        "type": "rotator",
        "required": false,
        "description": "Relative rotation set after the attach, in the parent component or socket frame"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "audit_instance_ground_contact": {
    "category": "level",
    "params": [
      {
        "name": "meshContains",
        "type": "string",
        "required": false,
        "description": "Only instanced meshes whose path contains this"
      },
      {
        "name": "samplesPerMesh",
        "type": "integer",
        "required": false,
        "description": "Instances sampled per mesh, spread evenly (default 200)",
        "minimum": 1
      },
      {
        "name": "landscapeOnly",
        "type": "boolean",
        "required": false,
        "description": "Ground is a landscape only (default true); false takes the first hit that is not an instanced mesh"
      },
      {
        "name": "traceHeight",
        "type": "number",
        "required": false,
        "description": "Trace from this far above to this far below each pivot, in cm (default 100000)"
      },
      {
        "name": "worstCount",
        "type": "integer",
        "required": false,
        "description": "Deepest instances listed per mesh (default 3)",
        "minimum": 0
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "audit_level_performance": {
    "category": "level",
    "params": [
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      },
      {
        "name": "regionMin",
        "type": "vec3",
        "required": false,
        "description": "Audit only primitives and lights whose bounds meet this box; minimum corner, world space"
      },
      {
        "name": "regionMax",
        "type": "vec3",
        "required": false,
        "description": "Maximum corner of the box; pass with regionMin"
      },
      {
        "name": "gridSize",
        "type": "number",
        "required": false,
        "description": "Side of the X/Y cells regions are reported in, in cm (default 5000, min 100)"
      },
      {
        "name": "maxResults",
        "type": "integer",
        "required": false,
        "description": "Rows per list (default 20, max 200); totals cover everything"
      },
      {
        "name": "instancingMinCount",
        "type": "integer",
        "required": false,
        "description": "Separate components of one mesh before it is an instancing candidate (default 10)"
      },
      {
        "name": "heavyTriangleThreshold",
        "type": "number",
        "required": false,
        "description": "LOD0 triangles at which a non-Nanite static mesh is a Nanite candidate (default 50000)"
      },
      {
        "name": "outlierFactor",
        "type": "number",
        "required": false,
        "description": "How many times above or below the median a texel or lightmap density must be to be an outlier (default 4)"
      },
      {
        "name": "translucentAreaM2",
        "type": "number",
        "required": false,
        "description": "Largest bounds face, in square metres, at which a translucent primitive is an overdraw candidate (default 100)"
      },
      {
        "name": "stackedTranslucentCount",
        "type": "integer",
        "required": false,
        "description": "Overlapping translucent primitives, itself included, that make a stack (default 3)"
      },
      {
        "name": "dumpToFile",
        "type": "boolean",
        "required": false,
        "description": "Write every row to a JSON file and return the totals with its path (default false)"
      },
      {
        "name": "outputPath",
        "type": "string",
        "required": false,
        "description": "File for dumpToFile; relative paths resolve under Saved/ (default Saved/UE_MCP/PerfAudit/<world>_<time>.json)"
      }
    ]
  },
  "batch_set_actor_properties": {
    "category": "level",
    "params": [
      {
        "name": "properties",
        "type": "object",
        "required": true,
        "description": "Property name to value, dotted paths supported"
      },
      {
        "name": "actorLabels",
        "type": "array",
        "required": false,
        "description": "Exact actor editor labels",
        "items": "string"
      },
      {
        "name": "labelPrefix",
        "type": "string",
        "required": false,
        "description": "Case-sensitive prefix over the actor's editor label"
      },
      {
        "name": "labelContains",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring over the actor's editor label"
      },
      {
        "name": "tag",
        "type": "string",
        "required": false,
        "description": "Actor must carry this tag"
      },
      {
        "name": "classFilter",
        "type": "string",
        "required": false,
        "description": "Actor class, resolved as a class or matched as a substring"
      },
      {
        "name": "folderPath",
        "type": "string",
        "required": false,
        "description": "World Outliner folder, matched exactly"
      },
      {
        "name": "folderPathPrefix",
        "type": "string",
        "required": false,
        "description": "World Outliner folder, matched with every folder nested under it"
      },
      {
        "name": "matchSubclasses",
        "type": "boolean",
        "required": false,
        "description": "Match subclasses of the class filter (default true)"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report what would change without writing",
        "default": false
      },
      {
        "name": "force",
        "type": "boolean",
        "required": false,
        "description": "Bypass EditDefaultsOnly to write per-instance overrides"
      },
      {
        "name": "transactionLabel",
        "type": "string",
        "required": false,
        "description": "Undo-stack entry name"
      }
    ]
  },
  "batch_set_transforms": {
    "category": "level",
    "params": [
      {
        "name": "items",
        "type": "array",
        "required": true,
        "description": "[{actorLabel | actorPath, expectRotation?, expectLocation?, rotation?, location?, offset?, pivot: origin | boundsCenter}]",
        "items": "object"
      },
      {
        "name": "toleranceDeg",
        "type": "number",
        "required": false,
        "description": "How far the live rotation may be from expectRotation, in degrees (default 1)"
      },
      {
        "name": "toleranceCm",
        "type": "number",
        "required": false,
        "description": "How far the live location may be from expectLocation, in cm (default 1)"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Check the guards and report the new transforms without moving anything (default false)"
      }
    ]
  },
  "batch_translate": {
    "category": "level",
    "params": [
      {
        "name": "offset",
        "type": "vec3",
        "required": true,
        "description": "World-space offset added to each actor's location"
      },
      {
        "name": "actorLabels",
        "type": "array",
        "required": false,
        "description": "Exact actor editor labels",
        "items": "string"
      },
      {
        "name": "actorPaths",
        "type": "array",
        "required": false,
        "description": "Full actor object paths",
        "items": "string"
      },
      {
        "name": "tag",
        "type": "string",
        "required": false,
        "description": "Actor must carry this tag"
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "actorLabels"
          ],
          [
            "actorPaths"
          ],
          [
            "tag"
          ]
        ]
      }
    ]
  },
  "build_hlod_actors": {
    "category": "level",
    "params": [
      {
        "name": "actorLabels",
        "type": "array",
        "required": false,
        "description": "HLOD actors to build (default: every loaded HLOD actor)",
        "items": "string"
      },
      {
        "name": "force",
        "type": "boolean",
        "required": false,
        "description": "Rebuild actors that are up to date (default false)"
      }
    ],
    "contractExempt": "Without actorLabels the call builds every loaded HLOD actor"
  },
  "build_spline_meshes": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Label of the actor that owns the spline; pass actorLabel or actorPath"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full path of the actor that owns the spline; wins over actorLabel"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Spline component, when the actor has several (default the first)"
      },
      {
        "name": "generatorName",
        "type": "string",
        "required": false,
        "description": "Names this output so a later run replaces it (default SplineMeshes)"
      },
      {
        "name": "staticMesh",
        "type": "string",
        "required": false,
        "description": "Mesh laid along the spline; required unless rebuild is set"
      },
      {
        "name": "spacing",
        "type": "number",
        "required": false,
        "description": "Length of each piece in centimetres (default the mesh length along forwardAxis times its scale)"
      },
      {
        "name": "forwardAxis",
        "type": "string",
        "required": false,
        "description": "X (default) | Y | Z: the mesh axis laid along the spline"
      },
      {
        "name": "scale",
        "type": "vec3",
        "required": false,
        "description": "Mesh scale; the forwardAxis component scales the default spacing, the other two the cross-section"
      },
      {
        "name": "roll",
        "type": "number",
        "required": false,
        "description": "Roll of every piece around the spline, in degrees"
      },
      {
        "name": "startOffset",
        "type": "number",
        "required": false,
        "description": "Distance along the spline to leave empty at its start, in centimetres"
      },
      {
        "name": "endOffset",
        "type": "number",
        "required": false,
        "description": "Distance along the spline to leave empty at its end, in centimetres"
      },
      {
        "name": "stretchToFit",
        "type": "boolean",
        "required": false,
        "description": "Stretch the pieces so a whole number of them fills the spline exactly (default true)"
      },
      {
        "name": "collisionProfile",
        "type": "string",
        "required": false,
        "description": "Collision profile for the pieces, e.g. BlockAll or NoCollision"
      },
      {
        "name": "rebuild",
        "type": "boolean",
        "required": false,
        "description": "Reuse the parameters stored by the last run of this generator; passed parameters override them"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "actorLabel"
          ],
          [
            "actorPath"
          ]
        ]
      }
    ]
  },
  "build_world_partition_hlods": {
    "category": "level",
    "params": [
      {
        "name": "hlodLayer",
        "type": "string",
        "required": false,
        "description": "Build only the HLODs of this HLODLayer asset; omitted or null builds every layer",
        "nullable": true
      },
      {
        "name": "force",
        "type": "boolean",
        "required": false,
        "description": "Rebuild HLODs that are up to date (default false)"
      }
    ],
    "contractExempt": "Without hlodLayer the call builds every HLOD of the open world"
  },
  "build_world_partition_minimap": {
    "category": "level",
    "params": [],
    "contractExempt": "Takes no parameters and builds the open world's minimap in an external process"
  },
  "bulk_line_trace": {
    "category": "level",
    "params": [
      {
        "name": "traces",
        "type": "array",
        "required": true,
        "description": "Line traces, 1 to 256, each read the way line_trace reads its parameters",
        "items": "object",
        "fields": [
          {
            "name": "start",
            "type": "vec3",
            "required": true,
            "description": "Ray start"
          },
          {
            "name": "end",
            "type": "vec3",
            "required": false,
            "description": "Ray end; pass end or direction and distance"
          },
          {
            "name": "direction",
            "type": "vec3",
            "required": false,
            "description": "Ray direction, normalised internally"
          },
          {
            "name": "distance",
            "type": "number",
            "required": false,
            "description": "Ray length when direction is given (default 200000)"
          },
          {
            "name": "traceComplex",
            "type": "boolean",
            "required": false,
            "description": "Trace per-triangle collision (default false)"
          },
          {
            "name": "channel",
            "type": "string",
            "required": false,
            "description": "Collision channel (default Visibility)"
          },
          {
            "name": "ignoreActors",
            "type": "array",
            "required": false,
            "description": "Actor labels to skip",
            "items": "string"
          },
          {
            "name": "multi",
            "type": "boolean",
            "required": false,
            "description": "Return overlaps and the first blocking hit, capped at 64 (default false)"
          }
        ]
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "bulk_set_component_property": {
    "category": "level",
    "params": [
      {
        "name": "componentName",
        "type": "string",
        "required": true,
        "description": "Component name looked up on every matched actor"
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": true,
        "description": "Property name, dotted paths supported"
      },
      {
        "name": "value",
        "type": "any",
        "required": true,
        "description": "Value to write; null clears an object reference"
      },
      {
        "name": "actorLabels",
        "type": "array",
        "required": false,
        "description": "Exact actor editor labels",
        "items": "string"
      },
      {
        "name": "labelPrefix",
        "type": "string",
        "required": false,
        "description": "Case-sensitive prefix over the actor's editor label"
      },
      {
        "name": "labelContains",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring over the actor's editor label"
      },
      {
        "name": "tag",
        "type": "string",
        "required": false,
        "description": "Actor must carry this tag"
      },
      {
        "name": "classFilter",
        "type": "string",
        "required": false,
        "description": "Actor class, resolved as a class or matched as a substring"
      },
      {
        "name": "folderPath",
        "type": "string",
        "required": false,
        "description": "World Outliner folder, matched exactly"
      },
      {
        "name": "folderPathPrefix",
        "type": "string",
        "required": false,
        "description": "World Outliner folder, matched with every folder nested under it"
      },
      {
        "name": "matchSubclasses",
        "type": "boolean",
        "required": false,
        "description": "Match subclasses of the class filter (default true)"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report what would change without writing",
        "default": false
      },
      {
        "name": "transactionLabel",
        "type": "string",
        "required": false,
        "description": "Undo-stack entry name"
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "actorLabels"
          ],
          [
            "labelPrefix"
          ],
          [
            "labelContains"
          ],
          [
            "tag"
          ],
          [
            "classFilter"
          ],
          [
            "folderPath"
          ],
          [
            "folderPathPrefix"
          ]
        ]
      }
    ]
  },
  "check_world_partition_errors": {
    "category": "level",
    "params": []
  },
  "clear_level_script": {
    "category": "level",
    "params": [
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report what would be removed without removing it (default true)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save only the current level after a successful clear and compile (default false)",
        "default": false
      }
    ],
    "contractExempt": "The contract's dryRun=false clears the loaded Level Blueprint; nothing it reads fails first"
  },
  "clear_spline_generated": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Label of the actor that owns the spline; pass actorLabel or actorPath"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full path of the actor that owns the spline; wins over actorLabel"
      },
      {
        "name": "generatorName",
        "type": "string",
        "required": true,
        "description": "The generator whose output and stored parameters to remove"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "actorLabel"
          ],
          [
            "actorPath"
          ]
        ]
      }
    ]
  },
  "convert_brushes_to_static_mesh": {
    "category": "level",
    "params": [
      {
        "name": "actorLabels",
        "type": "array",
        "required": false,
        "description": "Exact actor editor labels",
        "items": "string"
      },
      {
        "name": "folderPath",
        "type": "string",
        "required": false,
        "description": "World Outliner folder whose brushes are converted"
      },
      {
        "name": "recursiveFolder",
        "type": "boolean",
        "required": false,
        "description": "Also take brushes in folders nested under folderPath (default true)"
      },
      {
        "name": "classFilter",
        "type": "string",
        "required": false,
        "description": "Brush class to convert"
      },
      {
        "name": "exactClass",
        "type": "boolean",
        "required": false,
        "description": "Require classFilter to be the exact class (default true)"
      },
      {
        "name": "destinationPath",
        "type": "string",
        "required": false,
        "description": "Content path the generated static meshes are written to (default /Game/Meshes/Converted)"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report the verdict per brush without converting (default TRUE)"
      },
      {
        "name": "allowSubtractive",
        "type": "boolean",
        "required": false,
        "description": "Also convert subtractive brushes, which have no surface of their own"
      },
      {
        "name": "includeVolumes",
        "type": "boolean",
        "required": false,
        "description": "Also convert volume brushes, which are collision rather than visible geometry"
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "actorLabels"
          ],
          [
            "folderPath"
          ]
        ]
      }
    ]
  },
  "convert_lights": {
    "category": "level",
    "params": [
      {
        "name": "actorLabels",
        "type": "array",
        "required": false,
        "description": "Source lights by exact label",
        "items": "string"
      },
      {
        "name": "labelPrefix",
        "type": "string",
        "required": false,
        "description": "Source lights whose label starts with this"
      },
      {
        "name": "folderPath",
        "type": "string",
        "required": false,
        "description": "Source lights in this World Outliner folder"
      },
      {
        "name": "toType",
        "type": "string",
        "required": false,
        "description": "spot (default) | point | rect"
      },
      {
        "name": "rotation",
        "type": "rotator",
        "required": false,
        "description": "Rotation of each new light (default pitch -90, pointing down; a point target keeps the source's)"
      },
      {
        "name": "innerConeAngle",
        "type": "number",
        "required": false,
        "description": "Spot inner cone angle in degrees"
      },
      {
        "name": "outerConeAngle",
        "type": "number",
        "required": false,
        "description": "Spot outer cone angle in degrees"
      },
      {
        "name": "castShadows",
        "type": "boolean",
        "required": false,
        "description": "Override cast shadows (default: copied from the source)"
      },
      {
        "name": "mobility",
        "type": "string",
        "required": false,
        "description": "Override mobility: Movable | Stationary | Static (default: copied)"
      },
      {
        "name": "hideSource",
        "type": "boolean",
        "required": false,
        "description": "Hide each source light instead of leaving it lit (default true); sources are never deleted"
      },
      {
        "name": "labelSuffix",
        "type": "string",
        "required": false,
        "description": "New label = source label + this (default _Spot, _Point or _Rect)"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "List what would be converted without changing anything (default false)"
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "actorLabels"
          ],
          [
            "labelPrefix"
          ],
          [
            "folderPath"
          ]
        ]
      }
    ]
  },
  "count_actors_by_class": {
    "category": "level",
    "params": [
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      },
      {
        "name": "topN",
        "type": "integer",
        "required": false,
        "description": "Only the N most common classes"
      }
    ]
  },
  "create_blockout": {
    "category": "level",
    "params": [
      {
        "name": "shape",
        "type": "string",
        "required": true,
        "description": "box | ramp | wedge | cylinder | stairs"
      },
      {
        "name": "location",
        "type": "vec3",
        "required": false,
        "description": "World position of the bottom centre (default origin)"
      },
      {
        "name": "rotation",
        "type": "rotator",
        "required": false,
        "description": "World rotation; a ramp and stairs climb toward the actor's +X"
      },
      {
        "name": "size",
        "type": "vec3",
        "required": false,
        "description": "Size in centimetres along the actor's X, Y and Z (default 100, 100, 100)"
      },
      {
        "name": "steps",
        "type": "integer",
        "required": false,
        "description": "Stairs: number of steps, 1 to 64 (default 8)"
      },
      {
        "name": "sides",
        "type": "integer",
        "required": false,
        "description": "Cylinder: number of sides, 3 to 64 (default 16)"
      },
      {
        "name": "label",
        "type": "string",
        "required": false,
        "description": "Actor label; an existing actor with this label is reported rather than duplicated (default a free Blockout_<Shape>)"
      },
      {
        "name": "tag",
        "type": "string",
        "required": false,
        "description": "Blockout tag the actor carries (default Blockout)"
      },
      {
        "name": "material",
        "type": "string",
        "required": false,
        "description": "Material override (default the grid material the mesh carries)"
      },
      {
        "name": "meshFolder",
        "type": "string",
        "required": false,
        "description": "Content folder for the generated shape meshes (default /Game/Blockout/Meshes)"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When label is taken: skip (default) | error"
      }
    ]
  },
  "create_outliner_folder": {
    "category": "level",
    "params": [
      {
        "name": "folderPath",
        "type": "string",
        "required": false,
        "description": "World Outliner folder to create, such as Props/Lights"
      },
      {
        "name": "folderPaths",
        "type": "array",
        "required": false,
        "description": "World Outliner folders; combined with folderPath",
        "items": "string"
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "folderPath"
          ],
          [
            "folderPaths"
          ]
        ]
      }
    ],
    "contractExempt": "The contract value is a valid folder name, so the call would create a folder in the editor world"
  },
  "create_spline_actor": {
    "category": "level",
    "params": [
      {
        "name": "splinePoints",
        "type": "array",
        "required": true,
        "description": "At least two positions, world space unless coordinateSpace is local",
        "items": "object",
        "fields": [
          {
            "name": "x",
            "type": "number",
            "required": true,
            "description": "X"
          },
          {
            "name": "y",
            "type": "number",
            "required": true,
            "description": "Y"
          },
          {
            "name": "z",
            "type": "number",
            "required": true,
            "description": "Z"
          }
        ]
      },
      {
        "name": "label",
        "type": "string",
        "required": false,
        "description": "Actor label (default SplineActor); an existing actor with this label is reported rather than duplicated"
      },
      {
        "name": "location",
        "type": "vec3",
        "required": false,
        "description": "Actor location (default the first point)"
      },
      {
        "name": "closedLoop",
        "type": "boolean",
        "required": false,
        "description": "Close the spline (default false)"
      },
      {
        "name": "pointType",
        "type": "string",
        "required": false,
        "description": "Curve (default) | Linear | CurveClamped | Constant, for every point"
      },
      {
        "name": "coordinateSpace",
        "type": "string",
        "required": false,
        "description": "world (default) | local: whether points are relative to the actor location"
      },
      {
        "name": "tags",
        "type": "array",
        "required": false,
        "description": "Actor tags to add",
        "items": "string"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the label is taken: skip (default) | update (rewrite its spline points) | error"
      }
    ]
  },
  "create_world_partition_minimap": {
    "category": "level",
    "params": [],
    "contractExempt": "Takes no parameters and spawns the minimap actor when the world has none"
  },
  "delete_actor": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "actorPaths",
        "type": "array",
        "required": false,
        "description": "Several exact actor paths to delete in one call, such as the rollback of place_actors_batch",
        "items": "string"
      }
    ]
  },
  "delete_actors": {
    "category": "level",
    "params": [
      {
        "name": "labelPrefix",
        "type": "string",
        "required": false,
        "description": "Case-sensitive prefix over the actor's editor label"
      },
      {
        "name": "labelContains",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring over the actor's editor label"
      },
      {
        "name": "nameContains",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring over the actor's internal name"
      },
      {
        "name": "className",
        "type": "string",
        "required": false,
        "description": "Case-sensitive substring over the class name"
      },
      {
        "name": "tag",
        "type": "string",
        "required": false,
        "description": "Actor must carry this tag"
      },
      {
        "name": "classPathContains",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring of the generated class path"
      },
      {
        "name": "classPathContainsAny",
        "type": "array",
        "required": false,
        "description": "Match when the class path contains any of these case-insensitive substrings",
        "items": "string"
      },
      {
        "name": "folderPath",
        "type": "string",
        "required": false,
        "description": "World Outliner folder, matched exactly"
      },
      {
        "name": "folderPathPrefix",
        "type": "string",
        "required": false,
        "description": "World Outliner folder, matched with every folder nested under it"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report the matches without deleting them (default false)",
        "default": false
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "labelPrefix"
          ],
          [
            "labelContains"
          ],
          [
            "nameContains"
          ],
          [
            "className"
          ],
          [
            "tag"
          ],
          [
            "classPathContains"
          ],
          [
            "classPathContainsAny"
          ],
          [
            "folderPath"
          ],
          [
            "folderPathPrefix"
          ]
        ]
      }
    ]
  },
  "delete_exact_labeled_actors_in_levels": {
    "category": "level",
    "params": [
      {
        "name": "levels",
        "type": "array",
        "required": true,
        "description": "Per-map targets, at most 16",
        "items": "object",
        "fields": [
          {
            "name": "levelPath",
            "type": "string",
            "required": true,
            "description": "Long package name of the .umap, such as /Game/Maps/Arena"
          },
          {
            "name": "actorLabels",
            "type": "array",
            "required": true,
            "description": "Exact editor labels to delete in that map, at most 256, no duplicates",
            "items": "string"
          },
          {
            "name": "expectedClassPath",
            "type": "string",
            "required": false,
            "description": "Actor class every matched actor must be, such as /Script/Engine.StaticMeshActor"
          }
        ]
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Preview without deleting (default TRUE)"
      },
      {
        "name": "onMissing",
        "type": "string",
        "required": false,
        "description": "error (default) | ignore"
      },
      {
        "name": "restoreOriginalLevel",
        "type": "boolean",
        "required": false,
        "description": "Reopen the map that was open before the call (default true)"
      }
    ]
  },
  "delete_outliner_folder": {
    "category": "level",
    "params": [
      {
        "name": "folderPath",
        "type": "string",
        "required": false,
        "description": "World Outliner folder to delete, with the empty folders under it"
      },
      {
        "name": "folderPaths",
        "type": "array",
        "required": false,
        "description": "World Outliner folders; combined with folderPath",
        "items": "string"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report what would be deleted without deleting (default false)",
        "default": false
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "folderPath"
          ],
          [
            "folderPaths"
          ]
        ]
      }
    ]
  },
  "delete_world_partition_hlods": {
    "category": "level",
    "params": [],
    "contractExempt": "Takes no parameters and deletes every HLOD of the open world"
  },
  "describe_actors": {
    "category": "level",
    "params": [
      {
        "name": "actorLabels",
        "type": "array",
        "required": false,
        "description": "Exact actor editor labels",
        "items": "string"
      },
      {
        "name": "labelPrefix",
        "type": "string",
        "required": false,
        "description": "Case-sensitive prefix over the actor's editor label"
      },
      {
        "name": "labelContains",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring over the actor's editor label"
      },
      {
        "name": "tag",
        "type": "string",
        "required": false,
        "description": "Actor must carry this tag"
      },
      {
        "name": "classFilter",
        "type": "string",
        "required": false,
        "description": "Actor class, resolved as a class or matched as a substring"
      },
      {
        "name": "folderPath",
        "type": "string",
        "required": false,
        "description": "World Outliner folder, matched exactly"
      },
      {
        "name": "folderPathPrefix",
        "type": "string",
        "required": false,
        "description": "World Outliner folder, matched with every folder nested under it"
      },
      {
        "name": "matchSubclasses",
        "type": "boolean",
        "required": false,
        "description": "Match subclasses of the class filter (default true)"
      },
      {
        "name": "includeBounds",
        "type": "boolean",
        "required": false,
        "description": "Include each actor's world bounds (default true)"
      },
      {
        "name": "includeMaterials",
        "type": "boolean",
        "required": false,
        "description": "Include the material in every slot of every mesh component (default true)"
      },
      {
        "name": "includeLights",
        "type": "boolean",
        "required": false,
        "description": "Include the parameters of every light component (default true)"
      },
      {
        "name": "startIndex",
        "type": "integer",
        "required": false,
        "description": "First row; rows are sorted by label so the index is stable across calls"
      },
      {
        "name": "limit",
        "type": "integer",
        "required": false,
        "description": "Rows returned (default 200, max 2000)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "actorLabels"
          ],
          [
            "labelPrefix"
          ],
          [
            "labelContains"
          ],
          [
            "tag"
          ],
          [
            "classFilter"
          ],
          [
            "folderPath"
          ],
          [
            "folderPathPrefix"
          ]
        ]
      }
    ]
  },
  "destroy_transient_actor": {
    "category": "level",
    "params": [
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Transient actor object path"
      },
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Transient actor label"
      },
      {
        "name": "all",
        "type": "boolean",
        "required": false,
        "description": "Destroy every transient verification actor in the world"
      }
    ]
  },
  "detach_actor": {
    "category": "level",
    "params": [
      {
        "name": "childLabel",
        "type": "string",
        "required": false,
        "description": "Child actor label; pass childLabel or childPath"
      },
      {
        "name": "childPath",
        "type": "string",
        "required": false,
        "description": "Child actor object path"
      }
    ]
  },
  "detach_component": {
    "category": "level",
    "params": [
      {
        "name": "childLabel",
        "type": "string",
        "required": false,
        "description": "Child actor label; pass childLabel or childPath"
      },
      {
        "name": "childPath",
        "type": "string",
        "required": false,
        "description": "Child actor object path"
      },
      {
        "name": "childComponentName",
        "type": "string",
        "required": false,
        "description": "Child SceneComponent instance name; omitted selects the actor root"
      }
    ]
  },
  "duplicate_actors": {
    "category": "level",
    "params": [
      {
        "name": "actorLabels",
        "type": "array",
        "required": false,
        "description": "Labels of the actors to copy",
        "items": "string"
      },
      {
        "name": "actorPaths",
        "type": "array",
        "required": false,
        "description": "Object paths of the actors to copy",
        "items": "string"
      },
      {
        "name": "offset",
        "type": "vec3",
        "required": false,
        "description": "World offset of the first copy from its source; copy i sits at i x offset (default 0, 0, 0)"
      },
      {
        "name": "count",
        "type": "integer",
        "required": false,
        "description": "Copies of each actor (default 1, at most 1000 copies in all)",
        "minimum": 1
      },
      {
        "name": "labelSuffix",
        "type": "string",
        "required": false,
        "description": "Appended to the source label, then the copy's number when count > 1 (default _Copy)"
      },
      {
        "name": "folderPath",
        "type": "string",
        "required": false,
        "description": "Outliner folder for the copies (default the source's folder)"
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "actorLabels"
          ],
          [
            "actorPaths"
          ]
        ]
      }
    ]
  },
  "export_actor_fbx": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "outputPath",
        "type": "string",
        "required": true,
        "description": "Output .fbx path",
        "aliases": [
          "filePath"
        ]
      }
    ]
  },
  "get_actor_bounds": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "onlyColliding",
        "type": "boolean",
        "required": false,
        "description": "Only colliding components contribute to the bounds"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "get_actor_details": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "includeProperties",
        "type": "boolean",
        "required": false,
        "description": "Include reflected UPROPERTY values"
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": false,
        "description": "Only this property, with includeProperties"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "get_actors_by_class": {
    "category": "level",
    "params": [
      {
        "name": "className",
        "type": "string",
        "required": false,
        "description": "Class name, /Script path or Blueprint class path; required without labelPrefix"
      },
      {
        "name": "labelPrefix",
        "type": "string",
        "required": false,
        "description": "Case-sensitive prefix over the actor's editor label"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      },
      {
        "name": "matchSubclasses",
        "type": "boolean",
        "required": false,
        "description": "Match subclasses of the class filter (default true)"
      },
      {
        "name": "includeTransforms",
        "type": "boolean",
        "required": false,
        "description": "Include each actor's location, rotation and scale (default true)"
      }
    ]
  },
  "get_actors_by_component_class": {
    "category": "level",
    "params": [
      {
        "name": "componentClass",
        "type": "string",
        "required": true,
        "description": "Component class name, exact or substring",
        "aliases": [
          "className"
        ]
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "get_component_details": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Component instance name"
      },
      {
        "name": "includeValues",
        "type": "boolean",
        "required": false,
        "description": "Dump UPROPERTY values"
      },
      {
        "name": "propertyNames",
        "type": "array",
        "required": false,
        "description": "Restrict includeValues to these properties",
        "items": "string"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "get_component_tree": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "includeProperties",
        "type": "boolean",
        "required": false,
        "description": "Include reflected UPROPERTY values"
      },
      {
        "name": "componentClass",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring over the component class name"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Only this component, by instance name"
      },
      {
        "name": "relativeTo",
        "type": "string",
        "required": false,
        "description": "Scene component on the same actor (instance name); every scene component and socket row also reports its transform in that component's space"
      },
      {
        "name": "socketNames",
        "type": "array",
        "required": false,
        "description": "Bone or socket names; each component that has sockets reports their component-space transforms",
        "items": "string"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "editor (default) | pie | a world object path such as a Blueprint editor preview world (/Engine/Transient.World_N); with world omitted, an actorPath in another world reads that world"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "get_current_edit_level": {
    "category": "level",
    "params": []
  },
  "get_current_level": {
    "category": "level",
    "params": []
  },
  "get_geometry_cache_state": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "GeometryCacheComponent to read when the actor has more than one"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "actorLabel"
          ],
          [
            "actorPath"
          ]
        ]
      }
    ]
  },
  "get_hlod_stats": {
    "category": "level",
    "params": []
  },
  "get_instance_transforms": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Component instance name"
      },
      {
        "name": "worldSpace",
        "type": "boolean",
        "required": false,
        "description": "Treat transforms as world space (default true)"
      }
    ]
  },
  "get_nanite_info": {
    "category": "level",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh asset path",
        "aliases": [
          "meshPath"
        ]
      }
    ]
  },
  "get_post_process_settings": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Component holding the post-process settings, when the actor is not a PostProcessVolume"
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": false,
        "description": "FPostProcessSettings property on that component"
      },
      {
        "name": "onlyOverridden",
        "type": "boolean",
        "required": false,
        "description": "Only settings whose bOverride flag is on"
      },
      {
        "name": "nameContains",
        "type": "string",
        "required": false,
        "description": "Substring over the setting name"
      },
      {
        "name": "names",
        "type": "array",
        "required": false,
        "description": "Exact setting names to return",
        "items": "string"
      }
    ]
  },
  "get_relative_transform": {
    "category": "level",
    "params": [
      {
        "name": "targetLabel",
        "type": "string",
        "required": false,
        "description": "Target actor label; pass targetLabel or targetPath",
        "aliases": [
          "target"
        ]
      },
      {
        "name": "targetPath",
        "type": "string",
        "required": false,
        "description": "Target actor object path"
      },
      {
        "name": "referenceLabel",
        "type": "string",
        "required": false,
        "description": "Reference actor label; pass referenceLabel or referencePath",
        "aliases": [
          "reference"
        ]
      },
      {
        "name": "referencePath",
        "type": "string",
        "required": false,
        "description": "Reference actor object path"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "get_runtime_partition": {
    "category": "level",
    "params": [
      {
        "name": "partitionName",
        "type": "string",
        "required": true,
        "description": "Runtime partition name, as list_runtime_partitions reports it"
      },
      {
        "name": "setupName",
        "type": "string",
        "required": false,
        "description": "Read this HLOD setup's partition instead of the main partition"
      }
    ]
  },
  "get_runtime_virtual_texture_summary": {
    "category": "level",
    "params": [
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "get_selected_actors": {
    "category": "level",
    "params": []
  },
  "get_skinned_vertices": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor label, name or path; pass actorLabel or actorPath"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Skinned mesh component (default: the first on the actor); a leader-pose follower reads as drawn"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      },
      {
        "name": "lodIndex",
        "type": "integer",
        "required": false,
        "description": "Render LOD to skin (default: the LOD the component draws)"
      },
      {
        "name": "space",
        "type": "string",
        "required": false,
        "description": "Space of positions, box and nearPoint (default component)",
        "enum": [
          "component",
          "world"
        ]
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
        "description": "Keep vertices whose posed position is inside this box (inclusive), in space",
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
        "name": "nearPoint",
        "type": "vec3",
        "required": false,
        "description": "Keep vertices within radius of this point, in space; needs radius"
      },
      {
        "name": "radius",
        "type": "number",
        "required": false,
        "description": "Distance from nearPoint in cm, above 0; needs nearPoint"
      },
      {
        "name": "include",
        "type": "array",
        "required": false,
        "description": "Data per vertex: any of positions, weights, triangles (default positions and weights)",
        "items": "string"
      },
      {
        "name": "startIndex",
        "type": "integer",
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
        "description": "File for dumpToFile; relative paths resolve under Saved/ (default Saved/UE_MCP/SkinnedVertices/)"
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "actorLabel"
          ],
          [
            "actorPath"
          ]
        ]
      }
    ]
  },
  "get_spline_info": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Spline component, when the actor has several"
      },
      {
        "name": "projectPoint",
        "type": "vec3",
        "required": false,
        "description": "World point to project onto the spline"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "actorLabel"
          ],
          [
            "actorPath"
          ]
        ]
      }
    ]
  },
  "get_water_state": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      }
    ]
  },
  "get_world_outliner": {
    "category": "level",
    "params": [
      {
        "name": "classFilter",
        "type": "string",
        "required": false,
        "description": "Case-sensitive substring over the class name"
      },
      {
        "name": "exactClass",
        "type": "boolean",
        "required": false,
        "description": "Require classFilter to be the exact class name"
      },
      {
        "name": "nameFilter",
        "type": "string",
        "required": false,
        "description": "Case-sensitive substring over the internal name or the label"
      },
      {
        "name": "folderPath",
        "type": "string",
        "required": false,
        "description": "World Outliner folder, matched exactly"
      },
      {
        "name": "folderPathPrefix",
        "type": "string",
        "required": false,
        "description": "World Outliner folder, matched with every folder nested under it"
      },
      {
        "name": "editorHidden",
        "type": "boolean",
        "required": false,
        "description": "Only editor-hidden (true) or only visible (false) actors"
      },
      {
        "name": "includeStreaming",
        "type": "boolean",
        "required": false,
        "description": "Include World Partition streaming-proxy and HLOD actors (default false)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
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
        "description": "Rows on this page"
      }
    ]
  },
  "get_world_partition_minimap": {
    "category": "level",
    "params": []
  },
  "get_world_partition_settings": {
    "category": "level",
    "params": []
  },
  "get_world_settings": {
    "category": "level",
    "params": []
  },
  "line_trace": {
    "category": "level",
    "params": [
      {
        "name": "start",
        "type": "vec3",
        "required": false,
        "description": "Ray start"
      },
      {
        "name": "end",
        "type": "vec3",
        "required": false,
        "description": "Ray end; pass end or direction and distance"
      },
      {
        "name": "direction",
        "type": "vec3",
        "required": false,
        "description": "Ray direction, normalised internally"
      },
      {
        "name": "distance",
        "type": "number",
        "required": false,
        "description": "Ray length when direction is given (default 200000)"
      },
      {
        "name": "traceComplex",
        "type": "boolean",
        "required": false,
        "description": "Trace per-triangle collision (default false)"
      },
      {
        "name": "channel",
        "type": "string",
        "required": false,
        "description": "Collision channel (default Visibility)"
      },
      {
        "name": "ignoreActors",
        "type": "array",
        "required": false,
        "description": "Actor labels to skip",
        "items": "string"
      },
      {
        "name": "multi",
        "type": "boolean",
        "required": false,
        "description": "Return overlaps and the first blocking hit, capped at 64 (default false)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "list_actor_descs": {
    "category": "level",
    "params": [
      {
        "name": "filter",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring over label, name, class and path"
      },
      {
        "name": "className",
        "type": "string",
        "required": false,
        "description": "Actor class filter"
      },
      {
        "name": "guids",
        "type": "array",
        "required": false,
        "description": "Exact actor GUIDs",
        "items": "string"
      },
      {
        "name": "packages",
        "type": "array",
        "required": false,
        "description": "External actor package paths, full (/Game/__ExternalActors__/...) or their XX/YY/NAME tail; .uasset and backslashes accepted. Unmatched ones are returned as missingPackages",
        "items": "string"
      },
      {
        "name": "bounds",
        "type": "object",
        "required": false,
        "description": "{min:{x,y,z}, max:{x,y,z}} intersection test"
      },
      {
        "name": "loadedOnly",
        "type": "boolean",
        "required": false,
        "description": "Only actors currently streamed in"
      },
      {
        "name": "unloadedOnly",
        "type": "boolean",
        "required": false,
        "description": "Only actors on disk that are not streamed in"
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
        "description": "Rows on this page"
      }
    ]
  },
  "list_actor_tags": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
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
        "description": "Rows on this page"
      }
    ]
  },
  "list_blockout": {
    "category": "level",
    "params": [
      {
        "name": "tag",
        "type": "string",
        "required": false,
        "description": "Blockout tag to list (default Blockout)"
      },
      {
        "name": "includeReplaced",
        "type": "boolean",
        "required": false,
        "description": "Also list replacements that carry a restorable blockout record (default false)"
      }
    ]
  },
  "list_hlod_setups": {
    "category": "level",
    "params": [
      {
        "name": "partitionName",
        "type": "string",
        "required": true,
        "description": "Runtime partition name, as list_runtime_partitions reports it"
      }
    ]
  },
  "list_levels": {
    "category": "level",
    "params": [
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
        "description": "Rows on this page"
      }
    ]
  },
  "list_loaded_regions": {
    "category": "level",
    "params": [
      {
        "name": "includeUnloaded",
        "type": "boolean",
        "required": false,
        "description": "Also list regions and location volumes that exist but are not loaded (default false)"
      },
      {
        "name": "bounds",
        "type": "object",
        "required": false,
        "description": "{min:{x,y,z}, max:{x,y,z}} intersection test"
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
        "description": "Rows on this page"
      }
    ]
  },
  "list_runtime_partitions": {
    "category": "level",
    "params": []
  },
  "list_streaming_sublevels": {
    "category": "level",
    "params": []
  },
  "list_transient_actors": {
    "category": "level",
    "params": [
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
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
        "description": "Rows on this page"
      }
    ]
  },
  "list_volumes": {
    "category": "level",
    "params": [
      {
        "name": "volumeType",
        "type": "string",
        "required": false,
        "description": "Substring over the volume class name"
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
        "description": "Rows on this page"
      }
    ]
  },
  "load_actor_descs": {
    "category": "level",
    "params": [
      {
        "name": "mode",
        "type": "string",
        "required": false,
        "description": "pin (make resident, default) | unpin (release)"
      },
      {
        "name": "filter",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring over label, name, class and path"
      },
      {
        "name": "className",
        "type": "string",
        "required": false,
        "description": "Actor class filter"
      },
      {
        "name": "guids",
        "type": "array",
        "required": false,
        "description": "Exact actor GUIDs",
        "items": "string"
      },
      {
        "name": "packages",
        "type": "array",
        "required": false,
        "description": "External actor package paths, full (/Game/__ExternalActors__/...) or their XX/YY/NAME tail; .uasset and backslashes accepted. Unmatched ones are returned as missingPackages",
        "items": "string"
      },
      {
        "name": "bounds",
        "type": "object",
        "required": false,
        "description": "{min:{x,y,z}, max:{x,y,z}} intersection test"
      },
      {
        "name": "loadedOnly",
        "type": "boolean",
        "required": false,
        "description": "Only actors currently streamed in"
      },
      {
        "name": "unloadedOnly",
        "type": "boolean",
        "required": false,
        "description": "Only actors on disk that are not streamed in"
      },
      {
        "name": "maxActors",
        "type": "integer",
        "required": false,
        "description": "Refuse to act on more than this many actors (default 256)"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report what would change without writing",
        "default": false
      }
    ]
  },
  "load_level": {
    "category": "level",
    "params": [
      {
        "name": "levelPath",
        "type": "string",
        "required": true,
        "description": "Map package to open"
      },
      {
        "name": "saveFirst",
        "type": "boolean",
        "required": false,
        "description": "Save the open map and its dirty external actor packages before switching (default false)",
        "aliases": [
          "saveCurrent"
        ]
      },
      {
        "name": "discardUnsaved",
        "type": "boolean",
        "required": false,
        "description": "Switch even though the open map has unsaved changes, discarding them (default false)"
      },
      {
        "name": "endPIE",
        "type": "boolean",
        "required": false,
        "description": "End a running play session (Play, Simulate, ejected or queued) and switch; without it the switch is refused while one is up (default false)"
      }
    ],
    "contractExempt": "Ends a play session when asked, collects garbage and swaps the open map before the contract path can fail"
  },
  "load_region": {
    "category": "level",
    "params": [
      {
        "name": "bounds",
        "type": "object",
        "required": true,
        "description": "{min:{x,y,z}, max:{x,y,z}} box to load"
      },
      {
        "name": "label",
        "type": "string",
        "required": false,
        "description": "Region label (default Loaded Region, the editor's own)"
      },
      {
        "name": "maxActors",
        "type": "integer",
        "required": false,
        "description": "Refuse to act on more than this many actors (default 256)"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report what would change without writing",
        "default": false
      }
    ],
    "contractExempt": "Creates a loader adapter and streams actors in; the bounds read is the only thing the contract values reach, and it is checked from source instead"
  },
  "match_asset_to_blockout": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Blockout actor label"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Blockout actor path; the unambiguous selector"
      },
      {
        "name": "tag",
        "type": "string",
        "required": false,
        "description": "Act on every blockout actor carrying this tag"
      },
      {
        "name": "candidateFolder",
        "type": "string",
        "required": true,
        "description": "Content folder of candidate StaticMeshes, e.g. /Game/Props"
      },
      {
        "name": "recursive",
        "type": "boolean",
        "required": false,
        "description": "Include subfolders of candidateFolder (default true)"
      },
      {
        "name": "allowRotation",
        "type": "boolean",
        "required": false,
        "description": "Also try each candidate turned a quarter about Z (default true)"
      },
      {
        "name": "maxCandidates",
        "type": "integer",
        "required": false,
        "description": "Load at most this many candidate meshes (default 500)"
      },
      {
        "name": "limit",
        "type": "integer",
        "required": false,
        "description": "Candidates returned per blockout (default 5)"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "actorLabel"
          ],
          [
            "actorPath"
          ],
          [
            "tag"
          ]
        ]
      }
    ]
  },
  "move_actor": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "location",
        "type": "vec3",
        "required": false,
        "description": "World location"
      },
      {
        "name": "rotation",
        "type": "rotator",
        "required": false,
        "description": "World rotation"
      },
      {
        "name": "scale",
        "type": "vec3",
        "required": false,
        "description": "Actor scale"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "nav_project_point": {
    "category": "level",
    "params": [
      {
        "name": "point",
        "type": "vec3",
        "required": true,
        "description": "World point to project onto the navmesh"
      },
      {
        "name": "extent",
        "type": "vec3",
        "required": false,
        "description": "Query extent (default 100, 100, 100)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "nudge_component": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": true,
        "description": "Exact SceneComponent instance name"
      },
      {
        "name": "frame",
        "type": "string",
        "required": false,
        "description": "Frame for translation and axis rotation: world | actor (default) | parent | component"
      },
      {
        "name": "translationDelta",
        "type": "object",
        "required": false,
        "description": "Frame-relative translation in centimetres",
        "fields": [
          {
            "name": "forwardCm",
            "type": "number",
            "required": false,
            "description": "Along the frame's forward axis"
          },
          {
            "name": "rightCm",
            "type": "number",
            "required": false,
            "description": "Along the frame's right axis"
          },
          {
            "name": "upCm",
            "type": "number",
            "required": false,
            "description": "Along the frame's up axis"
          }
        ]
      },
      {
        "name": "axisRotation",
        "type": "object",
        "required": false,
        "description": "Quaternion rotation about one frame axis; not with viewRotation",
        "fields": [
          {
            "name": "axis",
            "type": "string",
            "required": true,
            "description": "forward | right | up"
          },
          {
            "name": "degrees",
            "type": "number",
            "required": true,
            "description": "Signed rotation in degrees"
          }
        ]
      },
      {
        "name": "viewRotation",
        "type": "object",
        "required": false,
        "description": "Observer-relative rotation in the selected frame; not with axisRotation",
        "fields": [
          {
            "name": "viewFrom",
            "type": "string",
            "required": true,
            "description": "front | back | right | left | above | below"
          },
          {
            "name": "direction",
            "type": "string",
            "required": true,
            "description": "clockwise | counterclockwise"
          },
          {
            "name": "degrees",
            "type": "number",
            "required": true,
            "description": "Rotation in degrees, greater than zero"
          }
        ]
      },
      {
        "name": "scaleMultiplier",
        "type": "number",
        "required": false,
        "description": "Uniform relative-scale multiplier, greater than zero"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Inspect and preview the requested transform without writing (default false)",
        "default": false
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "actorLabel"
          ],
          [
            "actorPath"
          ]
        ]
      }
    ]
  },
  "place_actor": {
    "category": "level",
    "params": [
      {
        "name": "actorClass",
        "type": "string",
        "required": true,
        "description": "Actor class: short name, /Script path or Blueprint class path"
      },
      {
        "name": "label",
        "type": "string",
        "required": false,
        "description": "Actor label; an existing actor with this label is reported rather than duplicated"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the label or name is taken: skip (default) | error"
      },
      {
        "name": "location",
        "type": "vec3",
        "required": false,
        "description": "World location"
      },
      {
        "name": "rotation",
        "type": "rotator",
        "required": false,
        "description": "World rotation"
      },
      {
        "name": "scale",
        "type": "vec3",
        "required": false,
        "description": "Actor scale"
      },
      {
        "name": "staticMesh",
        "type": "string",
        "required": false,
        "description": "Static mesh for a StaticMeshActor"
      },
      {
        "name": "material",
        "type": "string",
        "required": false,
        "description": "Material applied at slot 0"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "place_actors_batch": {
    "category": "level",
    "params": [
      {
        "name": "actors",
        "type": "array",
        "required": true,
        "description": "StaticMeshActors to spawn; meshes load once per path",
        "items": "object",
        "fields": [
          {
            "name": "staticMesh",
            "type": "string",
            "required": false,
            "description": "Static mesh asset path; give this or shape"
          },
          {
            "name": "shape",
            "type": "string",
            "required": false,
            "description": "Engine basic shape instead of staticMesh: Cube, Sphere, Cylinder, Cone or Plane"
          },
          {
            "name": "material",
            "type": "string",
            "required": false,
            "description": "Material for slot 0"
          },
          {
            "name": "materials",
            "type": "array",
            "required": false,
            "description": "Materials by slot; an empty string keeps that slot's mesh material",
            "items": "string"
          },
          {
            "name": "folder",
            "type": "string",
            "required": false,
            "description": "World Outliner folder path, such as Blockout/Floor2"
          },
          {
            "name": "location",
            "type": "vec3",
            "required": false,
            "description": "World location"
          },
          {
            "name": "rotation",
            "type": "rotator",
            "required": false,
            "description": "World rotation"
          },
          {
            "name": "scale",
            "type": "vec3",
            "required": false,
            "description": "World scale"
          },
          {
            "name": "label",
            "type": "string",
            "required": false,
            "description": "Actor label"
          },
          {
            "name": "tags",
            "type": "array",
            "required": false,
            "description": "Actor tags to add",
            "items": "string"
          },
          {
            "name": "parentLabel",
            "type": "string",
            "required": false,
            "description": "Label of the actor to attach to, keeping world transform; may name an actor later in the batch"
          }
        ]
      }
    ]
  },
  "query_components": {
    "category": "level",
    "params": [
      {
        "name": "componentClass",
        "type": "string",
        "required": false,
        "description": "Component class, resolved as a class or matched as a substring"
      },
      {
        "name": "actorClass",
        "type": "string",
        "required": false,
        "description": "Owning actor class, resolved as a class or matched as a substring"
      },
      {
        "name": "matchSubclasses",
        "type": "boolean",
        "required": false,
        "description": "Match subclasses of the class filter (default true)"
      },
      {
        "name": "componentNameContains",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring over the component instance name"
      },
      {
        "name": "componentTag",
        "type": "string",
        "required": false,
        "description": "Component must carry this tag in ComponentTags"
      },
      {
        "name": "actorLabelPrefix",
        "type": "string",
        "required": false,
        "description": "Case-sensitive prefix over the actor's editor label"
      },
      {
        "name": "actorLabelContains",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring over the actor's editor label"
      },
      {
        "name": "actorTag",
        "type": "string",
        "required": false,
        "description": "Actor must carry this tag"
      },
      {
        "name": "folderPath",
        "type": "string",
        "required": false,
        "description": "World Outliner folder, matched exactly"
      },
      {
        "name": "folderPathPrefix",
        "type": "string",
        "required": false,
        "description": "World Outliner folder, matched with every folder nested under it"
      },
      {
        "name": "includeChildActors",
        "type": "boolean",
        "required": false,
        "description": "Match a ChildActorComponent's child actor by the actor filters of the top-level actor that owns it (default false)"
      },
      {
        "name": "fields",
        "type": "array",
        "required": false,
        "description": "Field groups: transform, bounds, localBounds, shadow, nanite, navigation, tick, materials, mesh, decal, health, physics, attachment, customPrimitiveData",
        "items": "string"
      },
      {
        "name": "propertyNames",
        "type": "array",
        "required": false,
        "description": "Component property names or dotted struct paths (AttachEndTo.ComponentProperty) projected under props.*, at most 32",
        "items": "string"
      },
      {
        "name": "actorPropertyNames",
        "type": "array",
        "required": false,
        "description": "Owning actor property names or dotted paths, Blueprint variables included, projected under actorProps.*, at most 32",
        "items": "string"
      },
      {
        "name": "where",
        "type": "array",
        "required": false,
        "description": "Predicates evaluated in the editor, at most 24",
        "items": "object",
        "fields": [
          {
            "name": "field",
            "type": "string",
            "required": true,
            "description": "Dot path into the row, such as shadow.effectiveCastShadow or props.CullDistance"
          },
          {
            "name": "op",
            "type": "string",
            "required": false,
            "description": "eq (default) | ne | lt | lte | gt | gte | contains | notContains | startsWith | endsWith | in | notIn | exists | notExists | isNull | isNotNull | isTrue | isFalse"
          },
          {
            "name": "value",
            "type": "any",
            "required": false,
            "description": "Value the operator compares against"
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
        "description": "Shorthand for where health.suspect isTrue"
      },
      {
        "name": "groupBy",
        "type": "string",
        "required": false,
        "description": "Dot path to group matches by; counts components, not instances"
      },
      {
        "name": "countBy",
        "type": "array",
        "required": false,
        "description": "Dot paths to build value histograms for, at most 8",
        "items": "string"
      },
      {
        "name": "sampleLimit",
        "type": "integer",
        "required": false,
        "description": "Sample labels per group (default 5, max 25)"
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
        "description": "Rows returned (default 200, max 2000)"
      },
      {
        "name": "startIndex",
        "type": "integer",
        "required": false,
        "description": "First row index; rows are sorted so the index is stable across calls"
      },
      {
        "name": "duplicateTransformTolerance",
        "type": "number",
        "required": false,
        "description": "Centimetre bucket for duplicate-transform detection"
      },
      {
        "name": "levelPath",
        "type": "string",
        "required": false,
        "description": "Query another map: opened temporarily, refused while anything is dirty, and the open map restored"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      },
      {
        "name": "includeCollision",
        "type": "boolean",
        "required": false,
        "description": "Include component collision state (default false)"
      },
      {
        "name": "collisionChannel",
        "type": "string",
        "required": false,
        "description": "Collision channel to inspect; omitted lists non-Block responses, capped at 32"
      }
    ]
  },
  "read_actor_motion": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorLabels",
        "type": "array",
        "required": false,
        "description": "Exact actor editor labels",
        "items": "string"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "actorPaths",
        "type": "array",
        "required": false,
        "description": "Full actor object paths",
        "items": "string"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: auto (default, PIE when running) | editor | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "rebuild_brush": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Brush or volume to rebuild"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Object path of the brush; preferred over actorLabel when known"
      },
      {
        "name": "builderClass",
        "type": "string",
        "required": false,
        "description": "Brush builder class to rebuild with (default: the brush's current builder)"
      },
      {
        "name": "builderProperties",
        "type": "object",
        "required": false,
        "description": "Builder property name -> value, such as {X: 400, Y: 200, Z: 100} for a CubeBuilder"
      },
      {
        "name": "deferBsp",
        "type": "boolean",
        "required": false,
        "description": "Defer the BSP rebuild for batching; a later call without it processes the pending BSP (default false)"
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "actorLabel"
          ],
          [
            "actorPath"
          ]
        ]
      }
    ]
  },
  "rebuild_water_zone": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "zoneExtent",
        "type": "any",
        "required": false,
        "description": "New WaterZone ZoneExtent in cm, {x, y} or [x, y]"
      },
      {
        "name": "tileSize",
        "type": "number",
        "required": false,
        "description": "New WaterMesh TileSize in cm"
      },
      {
        "name": "maxPasses",
        "type": "integer",
        "required": false,
        "description": "Rebuild passes before giving up on a stable QuadTreeResolution, 2..8 (default 4)"
      }
    ]
  },
  "recreate_physics_state": {
    "category": "level",
    "params": [
      {
        "name": "actorLabels",
        "type": "array",
        "required": false,
        "description": "Exact actor editor labels",
        "items": "string"
      },
      {
        "name": "labelPrefix",
        "type": "string",
        "required": false,
        "description": "Case-sensitive prefix over the actor's editor label"
      },
      {
        "name": "tag",
        "type": "string",
        "required": false,
        "description": "Actor must carry this tag"
      },
      {
        "name": "classFilter",
        "type": "string",
        "required": false,
        "description": "Actor class the owners must be"
      },
      {
        "name": "componentClass",
        "type": "string",
        "required": false,
        "description": "Primitive component class to rebuild"
      },
      {
        "name": "componentNameContains",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring over the component instance name"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "List what would be rebuilt without rebuilding it (default TRUE)"
      },
      {
        "name": "maxComponents",
        "type": "integer",
        "required": false,
        "description": "Refuse to rebuild more than this many components (default 2000, max 20000)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "actorLabels"
          ],
          [
            "labelPrefix"
          ],
          [
            "tag"
          ],
          [
            "classFilter"
          ],
          [
            "componentClass"
          ],
          [
            "componentNameContains"
          ]
        ]
      }
    ]
  },
  "remove_actor_tag": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "tag",
        "type": "string",
        "required": true,
        "description": "Actor tag"
      }
    ]
  },
  "remove_component_from_actor": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": true,
        "description": "Component to remove"
      }
    ]
  },
  "remove_components_by_class": {
    "category": "level",
    "params": [
      {
        "name": "componentClass",
        "type": "string",
        "required": true,
        "description": "Component class to remove"
      },
      {
        "name": "matchComponentSubclasses",
        "type": "boolean",
        "required": false,
        "description": "Also match subclasses of componentClass (default true)"
      },
      {
        "name": "componentNameContains",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring over the component instance name"
      },
      {
        "name": "actorLabels",
        "type": "array",
        "required": false,
        "description": "Exact actor editor labels",
        "items": "string"
      },
      {
        "name": "labelPrefix",
        "type": "string",
        "required": false,
        "description": "Case-sensitive prefix over the actor's editor label"
      },
      {
        "name": "labelContains",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring over the actor's editor label"
      },
      {
        "name": "tag",
        "type": "string",
        "required": false,
        "description": "Actor must carry this tag"
      },
      {
        "name": "classFilter",
        "type": "string",
        "required": false,
        "description": "Restrict to actors of this class",
        "aliases": [
          "actorClassFilter"
        ]
      },
      {
        "name": "folderPath",
        "type": "string",
        "required": false,
        "description": "World Outliner folder, matched exactly"
      },
      {
        "name": "folderPathPrefix",
        "type": "string",
        "required": false,
        "description": "World Outliner folder, matched with every folder nested under it"
      },
      {
        "name": "matchSubclasses",
        "type": "boolean",
        "required": false,
        "description": "Match subclasses of the class filter (default true)"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report what would be removed without removing it (default TRUE)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the level after a committed removal (default false)",
        "default": false
      },
      {
        "name": "transactionLabel",
        "type": "string",
        "required": false,
        "description": "Undo-stack entry name"
      }
    ]
  },
  "remove_hlod_setup": {
    "category": "level",
    "params": [
      {
        "name": "partitionName",
        "type": "string",
        "required": true,
        "description": "Runtime partition name, as list_runtime_partitions reports it"
      },
      {
        "name": "setupName",
        "type": "string",
        "required": true,
        "description": "HLOD setup name, as list_hlod_setups reports it"
      }
    ]
  },
  "remove_instance": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Component instance name"
      },
      {
        "name": "index",
        "type": "integer",
        "required": true,
        "description": "Instance index"
      }
    ]
  },
  "remove_runtime_partition": {
    "category": "level",
    "params": [
      {
        "name": "partitionName",
        "type": "string",
        "required": true,
        "description": "Runtime partition name, as list_runtime_partitions reports it"
      }
    ]
  },
  "remove_streaming_sublevel": {
    "category": "level",
    "params": [
      {
        "name": "levelName",
        "type": "string",
        "required": true,
        "description": "Streaming sub-level name or package path",
        "aliases": [
          "levelPath"
        ]
      }
    ]
  },
  "rename_actor_object": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "newName",
        "type": "string",
        "required": false,
        "description": "New object name; omitted, a unique name is generated from the actor's class"
      },
      {
        "name": "renames",
        "type": "array",
        "required": false,
        "description": "Batch form, at most 512; replaces actorLabel/actorPath/newName",
        "items": "object",
        "fields": [
          {
            "name": "actorPath",
            "type": "string",
            "required": false,
            "description": "Full actor object path; wins over actorLabel"
          },
          {
            "name": "actorLabel",
            "type": "string",
            "required": false,
            "description": "Actor editor label"
          },
          {
            "name": "newName",
            "type": "string",
            "required": false,
            "description": "New object name; omitted, one is generated from the class"
          }
        ]
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report what would change without writing",
        "default": false
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "actorLabel"
          ],
          [
            "actorPath"
          ],
          [
            "renames"
          ]
        ]
      }
    ]
  },
  "rename_runtime_partition": {
    "category": "level",
    "params": [
      {
        "name": "partitionName",
        "type": "string",
        "required": true,
        "description": "Runtime partition name, as list_runtime_partitions reports it"
      },
      {
        "name": "newName",
        "type": "string",
        "required": true,
        "description": "New runtime partition name"
      }
    ]
  },
  "repair_world_partition_errors": {
    "category": "level",
    "params": [],
    "contractExempt": "Takes no parameters and repairs, saving the world, when there is something to repair"
  },
  "replace_actors_with_asset": {
    "category": "level",
    "params": [
      {
        "name": "actorLabels",
        "type": "array",
        "required": true,
        "description": "Labels (or names or paths) of the actors to replace",
        "items": "string"
      },
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Asset to create the new actors from: a static mesh, Blueprint, particle system..."
      },
      {
        "name": "copySourceProperties",
        "type": "boolean",
        "required": false,
        "description": "When the asset is a Blueprint sharing a native parent with a replaced actor, copy that actor's property values (default true)"
      }
    ]
  },
  "replace_actors_with_class": {
    "category": "level",
    "params": [
      {
        "name": "actorLabels",
        "type": "array",
        "required": true,
        "description": "Labels (or names or paths) of the actors to replace",
        "items": "string"
      },
      {
        "name": "className",
        "type": "string",
        "required": true,
        "description": "Actor class to create in their place; it needs an actor factory that works without an asset (lights, empty actors, volumes)"
      }
    ]
  },
  "replace_blockout": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Blockout actor label"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Blockout actor path; the unambiguous selector"
      },
      {
        "name": "tag",
        "type": "string",
        "required": false,
        "description": "Act on every blockout actor carrying this tag"
      },
      {
        "name": "actorPaths",
        "type": "array",
        "required": false,
        "description": "Blockout actor paths",
        "items": "string"
      },
      {
        "name": "assetPath",
        "type": "string",
        "required": false,
        "description": "StaticMesh to put in place of every target; wins over candidateFolder"
      },
      {
        "name": "candidateFolder",
        "type": "string",
        "required": false,
        "description": "Content folder of candidate StaticMeshes, e.g. /Game/Props"
      },
      {
        "name": "recursive",
        "type": "boolean",
        "required": false,
        "description": "Include subfolders of candidateFolder (default true)"
      },
      {
        "name": "allowRotation",
        "type": "boolean",
        "required": false,
        "description": "Also try each candidate turned a quarter about Z (default true)"
      },
      {
        "name": "maxCandidates",
        "type": "integer",
        "required": false,
        "description": "Load at most this many candidate meshes (default 500)"
      },
      {
        "name": "fit",
        "type": "string",
        "required": false,
        "description": "uniform (default, largest uniform scale that fits inside) | stretch (match every axis) | none (asset at scale 1)"
      },
      {
        "name": "yawOffset",
        "type": "number",
        "required": false,
        "description": "Extra yaw in degrees on top of the blockout's rotation (default the best match's, else 0)"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "actorLabel"
          ],
          [
            "actorPath"
          ],
          [
            "tag"
          ],
          [
            "actorPaths"
          ]
        ]
      }
    ]
  },
  "rerun_construction_scripts": {
    "category": "level",
    "params": [
      {
        "name": "actorLabels",
        "type": "array",
        "required": false,
        "description": "Exact actor editor labels",
        "items": "string"
      },
      {
        "name": "className",
        "type": "string",
        "required": false,
        "description": "Blueprint or native class, resolved as a class or matched as a substring"
      },
      {
        "name": "matchSubclasses",
        "type": "boolean",
        "required": false,
        "description": "Match subclasses of the class filter (default true)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "actorLabels"
          ],
          [
            "className"
          ]
        ]
      }
    ]
  },
  "resave_mesh_users": {
    "category": "level",
    "params": [
      {
        "name": "meshPaths",
        "type": "array",
        "required": true,
        "description": "StaticMesh asset paths whose loaded users to rebuild and save, matched by object path, case-insensitive (at most 256)",
        "items": "string"
      },
      {
        "name": "componentClass",
        "type": "string",
        "required": false,
        "description": "any (default, every StaticMeshComponent and subclass) | StaticMeshComponent (all but spline meshes) | SplineMeshComponent"
      },
      {
        "name": "recreateCollision",
        "type": "boolean",
        "required": false,
        "description": "Recreate each match's physics state, and rebuild a SplineMeshComponent's collision copy from the current mesh even when the GUID did not change (default true)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the packages of the matched actors and no others (default true)",
        "default": true
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "List the matched components and packages without rebuilding or saving (default TRUE)"
      },
      {
        "name": "maxActors",
        "type": "integer",
        "required": false,
        "description": "Refuse to act on more than this many actors (default 256)"
      }
    ]
  },
  "resolve_actor": {
    "category": "level",
    "params": [
      {
        "name": "internalName",
        "type": "string",
        "required": true,
        "description": "Internal UObject name, such as StaticMeshActor_141"
      }
    ]
  },
  "restore_blockout": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Replacement actor label"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Replacement actor path"
      },
      {
        "name": "actorPaths",
        "type": "array",
        "required": false,
        "description": "Replacement actor paths, as replace_blockout returns them",
        "items": "string"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "actorLabel"
          ],
          [
            "actorPath"
          ],
          [
            "actorPaths"
          ]
        ]
      }
    ]
  },
  "restore_component_relative_transform": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": true,
        "description": "Exact SceneComponent instance name"
      },
      {
        "name": "relativeTransform",
        "type": "object",
        "required": true,
        "description": "The relative transform to put back, as nudge_component's rollback records it",
        "fields": [
          {
            "name": "location",
            "type": "vec3",
            "required": true,
            "description": "Relative location"
          },
          {
            "name": "quaternion",
            "type": "object",
            "required": true,
            "description": "Relative rotation {x, y, z, w}; this is what is applied"
          },
          {
            "name": "scale",
            "type": "vec3",
            "required": true,
            "description": "Relative scale"
          },
          {
            "name": "rotation",
            "type": "rotator",
            "required": false,
            "description": "The same rotation as a rotator, for reading only"
          }
        ]
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "actorLabel"
          ],
          [
            "actorPath"
          ]
        ]
      }
    ]
  },
  "save_level": {
    "category": "level",
    "params": [
      {
        "name": "force",
        "type": "boolean",
        "required": false,
        "description": "Write a package even when it is already clean (default false)"
      },
      {
        "name": "includeExternalActors",
        "type": "boolean",
        "required": false,
        "description": "Also save the level's loaded external actor and folder packages (default true)"
      },
      {
        "name": "commitDeletes",
        "type": "boolean",
        "required": false,
        "description": "Save through the editor's dirty-package save, which deletes the packages of deleted World Partition actors (default false)"
      }
    ],
    "contractExempt": "Saves the current level under the contract values; nothing it reads fails first"
  },
  "save_level_as": {
    "category": "level",
    "params": [
      {
        "name": "levelPath",
        "type": "string",
        "required": true,
        "description": "Long package path to save the open map under, e.g. /Game/Maps/MyLevel. Must not exist yet"
      }
    ],
    "contractExempt": "Saves the open map under the contract levelPath and moves the editor onto it before anything fails"
  },
  "scatter_along_spline": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Label of the actor that owns the spline; pass actorLabel or actorPath"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full path of the actor that owns the spline; wins over actorLabel"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Spline component, when the actor has several (default the first)"
      },
      {
        "name": "generatorName",
        "type": "string",
        "required": false,
        "description": "Names this output so a later run replaces it (default SplineScatter)"
      },
      {
        "name": "meshes",
        "type": "array",
        "required": false,
        "description": "StaticMesh paths to scatter; required unless rebuild is set",
        "items": "string"
      },
      {
        "name": "weights",
        "type": "array",
        "required": false,
        "description": "Relative pick weight per mesh (default equal)",
        "items": "number"
      },
      {
        "name": "mode",
        "type": "string",
        "required": false,
        "description": "instances (default, one HierarchicalInstancedStaticMeshComponent per mesh on the spline actor) | actors (StaticMeshActors)"
      },
      {
        "name": "interval",
        "type": "number",
        "required": false,
        "description": "Distance between placements in centimetres (default 200); ignored when count is given"
      },
      {
        "name": "count",
        "type": "integer",
        "required": false,
        "description": "Number of placements spread evenly over the spline"
      },
      {
        "name": "startOffset",
        "type": "number",
        "required": false,
        "description": "Distance along the spline to leave empty at its start, in centimetres"
      },
      {
        "name": "endOffset",
        "type": "number",
        "required": false,
        "description": "Distance along the spline to leave empty at its end, in centimetres"
      },
      {
        "name": "offset",
        "type": "vec3",
        "required": false,
        "description": "Constant offset in the spline's frame: x along it, y to its right, z up"
      },
      {
        "name": "positionJitter",
        "type": "vec3",
        "required": false,
        "description": "Random offset range per axis in the spline's frame, in centimetres"
      },
      {
        "name": "yawJitter",
        "type": "number",
        "required": false,
        "description": "Random yaw range in degrees, either way"
      },
      {
        "name": "scaleMin",
        "type": "number",
        "required": false,
        "description": "Smallest uniform scale (default 1)"
      },
      {
        "name": "scaleMax",
        "type": "number",
        "required": false,
        "description": "Largest uniform scale (default scaleMin)"
      },
      {
        "name": "alignToSpline",
        "type": "boolean",
        "required": false,
        "description": "Rotate each placement to the spline's direction (default true)"
      },
      {
        "name": "seed",
        "type": "integer",
        "required": false,
        "description": "Random seed; the same seed and parameters place the same result (default 0)"
      },
      {
        "name": "maxCount",
        "type": "integer",
        "required": false,
        "description": "Refuse more placements than this (default 10000)"
      },
      {
        "name": "rebuild",
        "type": "boolean",
        "required": false,
        "description": "Reuse the parameters stored by the last run of this generator; passed parameters override them"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "actorLabel"
          ],
          [
            "actorPath"
          ]
        ]
      }
    ]
  },
  "select_actors": {
    "category": "level",
    "params": [
      {
        "name": "actorLabels",
        "type": "array",
        "required": false,
        "description": "Exact actor editor labels",
        "items": "string"
      },
      {
        "name": "actorPaths",
        "type": "array",
        "required": false,
        "description": "Full actor object paths",
        "items": "string"
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "actorLabels"
          ],
          [
            "actorPaths"
          ]
        ]
      }
    ],
    "contractExempt": "Deselects everything before it selects, so the contract's empty lists would clear the editor selection"
  },
  "select_component": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": true,
        "description": "Component instance name, on the actor or on one of its child actors"
      },
      {
        "name": "addToSelection",
        "type": "boolean",
        "required": false,
        "description": "Keep the current selection and add to it (default false: replace it)"
      }
    ]
  },
  "set_actor_folder_path": {
    "category": "level",
    "params": [
      {
        "name": "folderPath",
        "type": "string",
        "required": true,
        "description": "World Outliner folder; an empty string moves the actors to the root"
      },
      {
        "name": "actorLabels",
        "type": "array",
        "required": false,
        "description": "Exact actor editor labels",
        "items": "string"
      },
      {
        "name": "labelPrefix",
        "type": "string",
        "required": false,
        "description": "Case-sensitive prefix over the actor's editor label"
      },
      {
        "name": "className",
        "type": "string",
        "required": false,
        "description": "Case-sensitive substring over the class name"
      },
      {
        "name": "tag",
        "type": "string",
        "required": false,
        "description": "Actor must carry this tag"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report the matches without moving them (default false)",
        "default": false
      },
      {
        "name": "transactionLabel",
        "type": "string",
        "required": false,
        "description": "Undo-stack entry name"
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "actorLabels"
          ],
          [
            "labelPrefix"
          ],
          [
            "className"
          ],
          [
            "tag"
          ]
        ]
      }
    ],
    "contractExempt": "Opens an undo transaction and runs its write loop under the contract values, which match no actor; nothing it reads fails first"
  },
  "set_actor_hlod_layer": {
    "category": "level",
    "params": [
      {
        "name": "hlodLayer",
        "type": "string",
        "required": true,
        "description": "HLODLayer asset path, or null to clear the per-actor override",
        "nullable": true
      },
      {
        "name": "actorLabels",
        "type": "array",
        "required": false,
        "description": "Exact actor editor labels",
        "items": "string"
      },
      {
        "name": "labelPrefix",
        "type": "string",
        "required": false,
        "description": "Case-sensitive prefix over the actor's editor label"
      },
      {
        "name": "labelContains",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring over the actor's editor label"
      },
      {
        "name": "tag",
        "type": "string",
        "required": false,
        "description": "Actor must carry this tag"
      },
      {
        "name": "classFilter",
        "type": "string",
        "required": false,
        "description": "Actor class, resolved as a class or matched as a substring"
      },
      {
        "name": "folderPath",
        "type": "string",
        "required": false,
        "description": "World Outliner folder, matched exactly"
      },
      {
        "name": "folderPathPrefix",
        "type": "string",
        "required": false,
        "description": "World Outliner folder, matched with every folder nested under it"
      },
      {
        "name": "matchSubclasses",
        "type": "boolean",
        "required": false,
        "description": "Match subclasses of the class filter (default true)"
      },
      {
        "name": "enableAutoLODGeneration",
        "type": "boolean",
        "required": false,
        "description": "Also set bEnableAutoLODGeneration on each matched actor"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report what would change without writing",
        "default": false
      },
      {
        "name": "transactionLabel",
        "type": "string",
        "required": false,
        "description": "Undo-stack entry name"
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "actorLabels"
          ],
          [
            "labelPrefix"
          ],
          [
            "labelContains"
          ],
          [
            "tag"
          ],
          [
            "classFilter"
          ],
          [
            "folderPath"
          ],
          [
            "folderPathPrefix"
          ]
        ]
      }
    ]
  },
  "set_actor_material": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "materialPath",
        "type": "string",
        "required": true,
        "description": "Material asset path"
      },
      {
        "name": "slotIndex",
        "type": "integer",
        "required": false,
        "description": "Material slot (default 0)"
      }
    ]
  },
  "set_actor_mobility": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "mobility",
        "type": "string",
        "required": true,
        "description": "static | stationary | movable"
      }
    ]
  },
  "set_actor_property": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": true,
        "description": "Property name, dotted paths supported"
      },
      {
        "name": "value",
        "type": "any",
        "required": true,
        "description": "Value to write"
      },
      {
        "name": "force",
        "type": "boolean",
        "required": false,
        "description": "Bypass EditDefaultsOnly to write a per-instance override"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "set_actor_tags": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "tags",
        "type": "array",
        "required": true,
        "description": "The actor's complete tag list",
        "items": "string"
      }
    ]
  },
  "set_actor_tick": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path"
      },
      {
        "name": "startWithTickEnabled",
        "type": "boolean",
        "required": false,
        "description": "Whether this placed actor starts play with tick on"
      },
      {
        "name": "tickInterval",
        "type": "number",
        "required": false,
        "description": "Seconds between ticks, 0 for every frame"
      },
      {
        "name": "includeComponents",
        "type": "boolean",
        "required": false,
        "description": "Apply the same settings to every component that can tick (default false)"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "actorLabel"
          ],
          [
            "actorPath"
          ]
        ]
      }
    ]
  },
  "set_component_materials": {
    "category": "level",
    "params": [
      {
        "name": "actorLabels",
        "type": "array",
        "required": false,
        "description": "Exact actor editor labels",
        "items": "string"
      },
      {
        "name": "labelPrefix",
        "type": "string",
        "required": false,
        "description": "Case-sensitive prefix over the actor's editor label"
      },
      {
        "name": "labelContains",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring over the actor's editor label"
      },
      {
        "name": "tag",
        "type": "string",
        "required": false,
        "description": "Actor must carry this tag"
      },
      {
        "name": "classFilter",
        "type": "string",
        "required": false,
        "description": "Actor class, resolved as a class or matched as a substring"
      },
      {
        "name": "folderPath",
        "type": "string",
        "required": false,
        "description": "World Outliner folder, matched exactly"
      },
      {
        "name": "folderPathPrefix",
        "type": "string",
        "required": false,
        "description": "World Outliner folder, matched with every folder nested under it"
      },
      {
        "name": "matchSubclasses",
        "type": "boolean",
        "required": false,
        "description": "Match subclasses of the class filter (default true)"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Mesh component (default: the actor's first mesh component)"
      },
      {
        "name": "materials",
        "type": "array",
        "required": false,
        "description": "Per-slot material paths; index is the slot, and a null or empty entry clears that slot's override"
      },
      {
        "name": "material",
        "type": "string",
        "required": false,
        "description": "One material path applied to every slot"
      },
      {
        "name": "clearOverrides",
        "type": "boolean",
        "required": false,
        "description": "true drops every component override so the mesh asset's own slots show through"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report what would change without writing",
        "default": false
      },
      {
        "name": "transactionLabel",
        "type": "string",
        "required": false,
        "description": "Undo-stack entry name"
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "actorLabels"
          ],
          [
            "labelPrefix"
          ],
          [
            "labelContains"
          ],
          [
            "tag"
          ],
          [
            "classFilter"
          ],
          [
            "folderPath"
          ],
          [
            "folderPathPrefix"
          ]
        ]
      },
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "materials"
          ],
          [
            "material"
          ],
          [
            "clearOverrides"
          ]
        ]
      }
    ]
  },
  "set_component_property": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Component instance name"
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": true,
        "description": "Property name, dotted paths supported"
      },
      {
        "name": "value",
        "type": "any",
        "required": true,
        "description": "Value to write; null clears an object reference"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "set_component_skeletal_mesh": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "skeletalMesh",
        "type": "string",
        "required": true,
        "description": "SkeletalMesh asset path, or null to clear the mesh",
        "nullable": true
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Skinned mesh component (default: the first on the actor)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "actorLabel"
          ],
          [
            "actorPath"
          ]
        ]
      }
    ]
  },
  "set_current_edit_level": {
    "category": "level",
    "params": [
      {
        "name": "levelName",
        "type": "string",
        "required": true,
        "description": "Loaded sub-level to make current",
        "aliases": [
          "levelPath"
        ]
      }
    ]
  },
  "set_custom_primitive_data": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Primitive component to write; default the actor's root primitive"
      },
      {
        "name": "index",
        "type": "integer",
        "required": true,
        "description": "First Custom Primitive Data slot to write, 0 to 255"
      },
      {
        "name": "values",
        "type": "array",
        "required": true,
        "description": "Floats written from index on; one element writes one slot",
        "items": "number"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "actorLabel"
          ],
          [
            "actorPath"
          ]
        ]
      }
    ]
  },
  "set_editor_visibility": {
    "category": "level",
    "params": [
      {
        "name": "hidden",
        "type": "boolean",
        "required": true,
        "description": "true hides the actors in the editor, false shows them"
      },
      {
        "name": "actorLabels",
        "type": "array",
        "required": false,
        "description": "Exact actor editor labels",
        "items": "string"
      },
      {
        "name": "actorPaths",
        "type": "array",
        "required": false,
        "description": "Exact actor object paths",
        "items": "string"
      },
      {
        "name": "tags",
        "type": "array",
        "required": false,
        "description": "Actors carrying any of these actor tags",
        "items": "string"
      },
      {
        "name": "tagPrefix",
        "type": "string",
        "required": false,
        "description": "Actors carrying a tag that starts with this text (case-sensitive)"
      },
      {
        "name": "all",
        "type": "boolean",
        "required": false,
        "description": "Target every actor"
      }
    ]
  },
  "set_fixed_exposure": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Component holding the post-process settings, when the actor is not a PostProcessVolume"
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": false,
        "description": "FPostProcessSettings property on that component"
      },
      {
        "name": "exposure",
        "type": "number",
        "required": true,
        "description": "Fixed adaptation brightness, written to both min and max",
        "aliases": [
          "brightness"
        ]
      },
      {
        "name": "bias",
        "type": "number",
        "required": false,
        "description": "AutoExposureBias (exposure compensation)"
      }
    ]
  },
  "set_fog_properties": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      },
      {
        "name": "fogDensity",
        "type": "number",
        "required": false,
        "description": "Fog density"
      },
      {
        "name": "fogHeightFalloff",
        "type": "number",
        "required": false,
        "description": "Fog height falloff"
      },
      {
        "name": "startDistance",
        "type": "number",
        "required": false,
        "description": "Fog start distance"
      },
      {
        "name": "fogInscatteringColor",
        "type": "object",
        "required": false,
        "description": "Inscattering colour {r, g, b} in 0-255",
        "aliases": [
          "color"
        ]
      },
      {
        "name": "enableVolumetricFog",
        "type": "boolean",
        "required": false,
        "description": "Enable volumetric fog"
      },
      {
        "name": "volumetricFogScatteringDistribution",
        "type": "number",
        "required": false,
        "description": "Volumetric fog scattering distribution"
      },
      {
        "name": "volumetricFogExtinctionScale",
        "type": "number",
        "required": false,
        "description": "Volumetric fog extinction scale"
      },
      {
        "name": "volumetricFogDistance",
        "type": "number",
        "required": false,
        "description": "Volumetric fog distance"
      },
      {
        "name": "volumetricFogAlbedo",
        "type": "object",
        "required": false,
        "description": "Volumetric fog albedo {r, g, b} in 0-255"
      }
    ]
  },
  "set_geometry_cache_component": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "GeometryCacheComponent to set when the actor has more than one"
      },
      {
        "name": "geometryCachePath",
        "type": "string",
        "required": true,
        "description": "GeometryCache asset, or none to clear it"
      },
      {
        "name": "looping",
        "type": "boolean",
        "required": false,
        "description": "Loop playback"
      },
      {
        "name": "playbackSpeed",
        "type": "number",
        "required": false,
        "description": "Playback speed multiplier"
      },
      {
        "name": "startTimeOffset",
        "type": "number",
        "required": false,
        "description": "Seconds into the cache playback starts from"
      },
      {
        "name": "playing",
        "type": "boolean",
        "required": false,
        "description": "Start (true) or stop (false) playback"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "actorLabel"
          ],
          [
            "actorPath"
          ]
        ]
      }
    ]
  },
  "set_hlod_setup_layers": {
    "category": "level",
    "params": [
      {
        "name": "partitionName",
        "type": "string",
        "required": true,
        "description": "Runtime partition name, as list_runtime_partitions reports it"
      },
      {
        "name": "setupName",
        "type": "string",
        "required": true,
        "description": "HLOD setup name, as list_hlod_setups reports it"
      },
      {
        "name": "hlodLayers",
        "type": "array",
        "required": true,
        "description": "HLODLayer asset paths to assign; empty leaves the setup without layers",
        "items": "string"
      }
    ]
  },
  "set_light_properties": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "intensity",
        "type": "number",
        "required": false,
        "description": "Light intensity"
      },
      {
        "name": "color",
        "type": "object",
        "required": false,
        "description": "Colour {r, g, b} in 0-255"
      },
      {
        "name": "rotation",
        "type": "rotator",
        "required": false,
        "description": "Light actor rotation (a DirectionalLight's sun angle), stored as given"
      },
      {
        "name": "mobility",
        "type": "string",
        "required": false,
        "description": "static | stationary | movable"
      },
      {
        "name": "recaptureSky",
        "type": "boolean",
        "required": false,
        "description": "Recapture a SkyLight after the change"
      },
      {
        "name": "volumetricScatteringIntensity",
        "type": "number",
        "required": false,
        "description": "Volumetric scattering intensity"
      },
      {
        "name": "sourceRadius",
        "type": "number",
        "required": false,
        "description": "Point or spot light source radius"
      },
      {
        "name": "innerConeAngle",
        "type": "number",
        "required": false,
        "description": "Spot light inner cone angle"
      },
      {
        "name": "outerConeAngle",
        "type": "number",
        "required": false,
        "description": "Spot light outer cone angle"
      }
    ]
  },
  "set_nanite_settings": {
    "category": "level",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "StaticMesh asset path",
        "aliases": [
          "meshPath"
        ]
      },
      {
        "name": "enabled",
        "type": "boolean",
        "required": false,
        "description": "Enable Nanite (default true)"
      },
      {
        "name": "positionPrecision",
        "type": "integer",
        "required": false,
        "description": "Nanite position precision"
      }
    ]
  },
  "set_post_process_settings": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Component holding the post-process settings, when the actor is not a PostProcessVolume"
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": false,
        "description": "FPostProcessSettings property on that component"
      },
      {
        "name": "settings",
        "type": "object",
        "required": true,
        "description": "Setting name to value; each setting's bOverride flag is enabled too"
      },
      {
        "name": "enableOverrides",
        "type": "boolean",
        "required": false,
        "description": "Enable each written setting's bOverride flag (default true)"
      }
    ]
  },
  "set_runtime_hash_class": {
    "category": "level",
    "params": [
      {
        "name": "runtimeHashClass",
        "type": "string",
        "required": true,
        "description": "Runtime hash class: WorldPartitionRuntimeHashSet, WorldPartitionRuntimeSpatialHash, or a /Script path"
      }
    ]
  },
  "set_runtime_partition_properties": {
    "category": "level",
    "params": [
      {
        "name": "partitionName",
        "type": "string",
        "required": true,
        "description": "Runtime partition name, as list_runtime_partitions reports it"
      },
      {
        "name": "setupName",
        "type": "string",
        "required": false,
        "description": "Write this HLOD setup's partition instead of the main partition"
      },
      {
        "name": "properties",
        "type": "object",
        "required": true,
        "description": "Property name -> value, as get_runtime_partition lists them"
      }
    ]
  },
  "set_spline_points": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "points",
        "type": "array",
        "required": true,
        "description": "Points in world space: a bare {x, y, z} or the typed form; validated as a batch before anything is cleared",
        "items": "object",
        "fields": [
          {
            "name": "x",
            "type": "number",
            "required": false,
            "description": "World X, with y and z"
          },
          {
            "name": "y",
            "type": "number",
            "required": false,
            "description": "World Y"
          },
          {
            "name": "z",
            "type": "number",
            "required": false,
            "description": "World Z"
          },
          {
            "name": "location",
            "type": "vec3",
            "required": false,
            "description": "World position, instead of x, y, z"
          },
          {
            "name": "position",
            "type": "vec3",
            "required": false,
            "description": "World position, instead of x, y, z"
          },
          {
            "name": "worldLocation",
            "type": "vec3",
            "required": false,
            "description": "World position, instead of x, y, z"
          },
          {
            "name": "pointType",
            "type": "string",
            "required": false,
            "description": "Linear | Curve (default) | Constant | CurveClamped | CurveCustomTangent"
          },
          {
            "name": "arriveTangent",
            "type": "vec3",
            "required": false,
            "description": "World arrive tangent; pass both tangents or neither"
          },
          {
            "name": "leaveTangent",
            "type": "vec3",
            "required": false,
            "description": "World leave tangent; pass both tangents or neither"
          },
          {
            "name": "rotation",
            "type": "vec3",
            "required": false,
            "description": "World rotation as {x: pitch, y: yaw, z: roll} in degrees"
          },
          {
            "name": "scale",
            "type": "vec3",
            "required": false,
            "description": "Point scale"
          },
          {
            "name": "inputKey",
            "type": "number",
            "required": false,
            "description": "Input key; keys must strictly increase (default the point's index)"
          }
        ]
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Spline component, when the actor has several; matched exactly"
      },
      {
        "name": "closedLoop",
        "type": "boolean",
        "required": false,
        "description": "Close the spline"
      },
      {
        "name": "loopPosition",
        "type": "number",
        "required": false,
        "description": "Input key a closed loop closes at, with loopPositionOverride"
      },
      {
        "name": "loopPositionOverride",
        "type": "boolean",
        "required": false,
        "description": "Close at loopPosition rather than after the last key"
      },
      {
        "name": "markEdited",
        "type": "boolean",
        "required": false,
        "description": "Value for bSplineHasBeenEdited (default true), which keeps these points when the owner's construction script reruns; false clears it"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "actorLabel"
          ],
          [
            "actorPath"
          ]
        ]
      }
    ]
  },
  "set_streaming_sublevel_properties": {
    "category": "level",
    "params": [
      {
        "name": "levelName",
        "type": "string",
        "required": true,
        "description": "Streaming sub-level name or package path",
        "aliases": [
          "levelPath"
        ]
      },
      {
        "name": "initiallyLoaded",
        "type": "boolean",
        "required": false,
        "description": "Load the sub-level with the persistent level"
      },
      {
        "name": "initiallyVisible",
        "type": "boolean",
        "required": false,
        "description": "Make the sub-level visible when loaded"
      },
      {
        "name": "location",
        "type": "vec3",
        "required": false,
        "description": "Sub-level offset"
      },
      {
        "name": "editorVisible",
        "type": "boolean",
        "required": false,
        "description": "Editor viewport visibility"
      }
    ]
  },
  "set_volume_properties": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "properties",
        "type": "object",
        "required": true,
        "description": "Property name to value"
      }
    ]
  },
  "set_water_body_property": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": true,
        "description": "Property name, dotted paths supported"
      },
      {
        "name": "value",
        "type": "any",
        "required": true,
        "description": "Value to write: string, number or boolean"
      }
    ]
  },
  "set_world_partition_settings": {
    "category": "level",
    "params": [
      {
        "name": "cellSize",
        "type": "number",
        "required": false,
        "description": "Streaming cell size in world centimetres"
      },
      {
        "name": "loadingRange",
        "type": "number",
        "required": false,
        "description": "Streaming loading range in world centimetres"
      },
      {
        "name": "settings",
        "type": "object",
        "required": false,
        "description": "Dotted path rooted at the world partition to value"
      },
      {
        "name": "grid",
        "type": "string",
        "required": false,
        "description": "Streaming grid for cellSize and loadingRange, by name; needed when the map has several"
      },
      {
        "name": "gridPath",
        "type": "string",
        "required": false,
        "description": "Streaming grid for cellSize and loadingRange, by the dotted path get_world_partition_settings reports"
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "cellSize"
          ],
          [
            "loadingRange"
          ],
          [
            "settings"
          ]
        ]
      }
    ]
  },
  "set_world_partition_streaming": {
    "category": "level",
    "params": [
      {
        "name": "enabled",
        "type": "boolean",
        "required": true,
        "description": "true streams the world; false keeps every actor loaded"
      }
    ],
    "contractExempt": "The contract boolean is a valid value, so on a partitioned map the call would change its streaming"
  },
  "set_world_settings": {
    "category": "level",
    "params": [
      {
        "name": "defaultGameMode",
        "type": "string",
        "required": false,
        "description": "GameMode class path or short name; None clears it"
      },
      {
        "name": "killZ",
        "type": "number",
        "required": false,
        "description": "KillZ height"
      },
      {
        "name": "globalGravityZ",
        "type": "number",
        "required": false,
        "description": "Global gravity Z"
      },
      {
        "name": "enableWorldBoundsChecks",
        "type": "boolean",
        "required": false,
        "description": "Enable world bounds checks"
      }
    ]
  },
  "shape_trace": {
    "category": "level",
    "params": [
      {
        "name": "shape",
        "type": "string",
        "required": true,
        "description": "sphere | box | capsule"
      },
      {
        "name": "radius",
        "type": "number",
        "required": false,
        "description": "Positive sphere or capsule radius in cm"
      },
      {
        "name": "halfExtent",
        "type": "vec3",
        "required": false,
        "description": "Positive box half extents in cm; axis aligned"
      },
      {
        "name": "halfHeight",
        "type": "number",
        "required": false,
        "description": "Capsule half height in cm, including caps; at least radius"
      },
      {
        "name": "start",
        "type": "vec3",
        "required": false,
        "description": "Ray start"
      },
      {
        "name": "end",
        "type": "vec3",
        "required": false,
        "description": "Ray end; pass end or direction and distance"
      },
      {
        "name": "direction",
        "type": "vec3",
        "required": false,
        "description": "Ray direction, normalised internally"
      },
      {
        "name": "distance",
        "type": "number",
        "required": false,
        "description": "Ray length when direction is given (default 200000)"
      },
      {
        "name": "traceComplex",
        "type": "boolean",
        "required": false,
        "description": "Trace per-triangle collision (default false)"
      },
      {
        "name": "channel",
        "type": "string",
        "required": false,
        "description": "Collision channel (default Visibility)"
      },
      {
        "name": "ignoreActors",
        "type": "array",
        "required": false,
        "description": "Actor labels to skip",
        "items": "string"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      },
      {
        "name": "multi",
        "type": "boolean",
        "required": false,
        "description": "Return overlaps and the first blocking hit, capped at 64 (default false)"
      }
    ]
  },
  "snap_actor_to_floor": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "floorOffset",
        "type": "number",
        "required": false,
        "description": "Vertical offset added to the impact Z"
      },
      {
        "name": "maxDistance",
        "type": "number",
        "required": false,
        "description": "Downward trace length (default 100000)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "snap_instances_to_surface": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Component instance name"
      },
      {
        "name": "instanceIndices",
        "type": "array",
        "required": false,
        "description": "Instance indices to project; omit for every instance",
        "items": "integer"
      },
      {
        "name": "maxInstances",
        "type": "integer",
        "required": false,
        "description": "Cap on instances processed in one call"
      },
      {
        "name": "direction",
        "type": "vec3",
        "required": false,
        "description": "Trace direction (default straight down)"
      },
      {
        "name": "traceStartOffset",
        "type": "number",
        "required": false,
        "description": "Height above each instance to begin the trace"
      },
      {
        "name": "traceDistance",
        "type": "number",
        "required": false,
        "description": "Maximum trace length"
      },
      {
        "name": "surfaceOffset",
        "type": "number",
        "required": false,
        "description": "Offset along the surface normal after the hit"
      },
      {
        "name": "onMiss",
        "type": "string",
        "required": false,
        "description": "error (default, aborts the batch) | skip"
      },
      {
        "name": "surfaceActorClass",
        "type": "string",
        "required": false,
        "description": "Only accept hits on actors of this class"
      },
      {
        "name": "surfaceActorLabels",
        "type": "array",
        "required": false,
        "description": "Only accept hits on actors with these labels",
        "items": "string"
      },
      {
        "name": "channel",
        "type": "string",
        "required": false,
        "description": "Collision channel (default Visibility)"
      },
      {
        "name": "traceComplex",
        "type": "boolean",
        "required": false,
        "description": "Trace per-triangle collision (default false)"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report what would change without writing",
        "default": false
      }
    ]
  },
  "spawn_actors_batch": {
    "category": "level",
    "params": [
      {
        "name": "actorClass",
        "type": "string",
        "required": true,
        "description": "Actor class: short name, /Script path or Blueprint class path"
      },
      {
        "name": "instances",
        "type": "array",
        "required": false,
        "description": "Explicit spawns",
        "items": "object",
        "fields": [
          {
            "name": "location",
            "type": "vec3",
            "required": false,
            "description": "World location"
          },
          {
            "name": "rotation",
            "type": "rotator",
            "required": false,
            "description": "World rotation"
          },
          {
            "name": "scale",
            "type": "vec3",
            "required": false,
            "description": "Actor scale"
          },
          {
            "name": "label",
            "type": "string",
            "required": false,
            "description": "Actor label"
          },
          {
            "name": "properties",
            "type": "object",
            "required": false,
            "description": "Property name to value for this spawn; wins over the shared properties"
          }
        ]
      },
      {
        "name": "fromComponents",
        "type": "object",
        "required": false,
        "description": "One spawn per matched component, placed from its bounds",
        "fields": [
          {
            "name": "componentClass",
            "type": "string",
            "required": false,
            "description": "Component class the components must be"
          },
          {
            "name": "componentNameContains",
            "type": "string",
            "required": false,
            "description": "Case-insensitive substring over the component name"
          },
          {
            "name": "actorLabels",
            "type": "array",
            "required": false,
            "description": "Exact actor editor labels",
            "items": "string"
          },
          {
            "name": "labelPrefix",
            "type": "string",
            "required": false,
            "description": "Case-sensitive prefix over the actor's editor label"
          },
          {
            "name": "labelContains",
            "type": "string",
            "required": false,
            "description": "Case-insensitive substring over the actor's editor label"
          },
          {
            "name": "tag",
            "type": "string",
            "required": false,
            "description": "Actor must carry this tag"
          },
          {
            "name": "classFilter",
            "type": "string",
            "required": false,
            "description": "Actor class, resolved as a class or matched as a substring"
          },
          {
            "name": "folderPath",
            "type": "string",
            "required": false,
            "description": "World Outliner folder, matched exactly"
          },
          {
            "name": "folderPathPrefix",
            "type": "string",
            "required": false,
            "description": "World Outliner folder, matched with every folder nested under it"
          },
          {
            "name": "matchSubclasses",
            "type": "boolean",
            "required": false,
            "description": "Match subclasses of classFilter (default true)"
          },
          {
            "name": "space",
            "type": "string",
            "required": false,
            "description": "local (default, the component's own orientation) | world (axis-aligned bounds)"
          },
          {
            "name": "offset",
            "type": "vec3",
            "required": false,
            "description": "Offset added to the computed point"
          },
          {
            "name": "extentFraction",
            "type": "vec3",
            "required": false,
            "description": "Fraction of the box extent added per axis, such as {z: 0.72}"
          },
          {
            "name": "inheritRotation",
            "type": "boolean",
            "required": false,
            "description": "Spawn with the component's rotation (default false)"
          }
        ]
      },
      {
        "name": "alongSpline",
        "type": "object",
        "required": false,
        "description": "Spawns scattered along a spline by distance",
        "fields": [
          {
            "name": "actorLabel",
            "type": "string",
            "required": false,
            "description": "Spline actor label; pass actorLabel or actorPath"
          },
          {
            "name": "actorPath",
            "type": "string",
            "required": false,
            "description": "Spline actor object path"
          },
          {
            "name": "componentName",
            "type": "string",
            "required": false,
            "description": "Spline component, when the actor has several"
          },
          {
            "name": "spacing",
            "type": "number",
            "required": true,
            "description": "Distance between spawns in cm, at least 1"
          },
          {
            "name": "startDistance",
            "type": "number",
            "required": false,
            "description": "Distance along the spline to start at (default 0)"
          },
          {
            "name": "endDistance",
            "type": "number",
            "required": false,
            "description": "Distance along the spline to stop at (default its length)"
          },
          {
            "name": "offset",
            "type": "vec3",
            "required": false,
            "description": "Offset, in the spline's frame when aligning to it"
          },
          {
            "name": "alignToTangent",
            "type": "boolean",
            "required": false,
            "description": "Rotate each spawn to the spline (default true)"
          }
        ]
      },
      {
        "name": "properties",
        "type": "object",
        "required": false,
        "description": "Property name to value applied to every spawn"
      },
      {
        "name": "labelPrefix",
        "type": "string",
        "required": false,
        "description": "Label prefix for the spawned actors"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Return every computed transform without spawning",
        "default": false
      },
      {
        "name": "maxSpawn",
        "type": "integer",
        "required": false,
        "description": "Refuse a plan larger than this (default 500, max 5000)"
      },
      {
        "name": "transactionLabel",
        "type": "string",
        "required": false,
        "description": "Undo-stack entry name"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "instances"
          ],
          [
            "fromComponents"
          ],
          [
            "alongSpline"
          ]
        ]
      }
    ]
  },
  "spawn_decal": {
    "category": "level",
    "params": [
      {
        "name": "material",
        "type": "string",
        "required": true,
        "description": "Decal material or material instance asset path"
      },
      {
        "name": "label",
        "type": "string",
        "required": false,
        "description": "Actor label; an existing actor with this label is reported rather than duplicated"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the label or name is taken: skip (default) | error"
      },
      {
        "name": "location",
        "type": "vec3",
        "required": false,
        "description": "World location"
      },
      {
        "name": "rotation",
        "type": "rotator",
        "required": false,
        "description": "World rotation; the decal projects along its X axis (default pitch -90, straight down)"
      },
      {
        "name": "decalSize",
        "type": "vec3",
        "required": false,
        "description": "Half extents of the projection box: X is depth (default 128, 256, 256)"
      },
      {
        "name": "sortOrder",
        "type": "integer",
        "required": false,
        "description": "Draw order among overlapping decals; higher draws on top"
      },
      {
        "name": "lifeSpan",
        "type": "number",
        "required": false,
        "description": "Seconds before the decal fades out and is destroyed; world pie only (default 0, stays)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "spawn_grid": {
    "category": "level",
    "params": [
      {
        "name": "staticMesh",
        "type": "string",
        "required": true,
        "description": "Static mesh to place"
      },
      {
        "name": "min",
        "type": "vec3",
        "required": true,
        "description": "Grid lower bound"
      },
      {
        "name": "max",
        "type": "vec3",
        "required": true,
        "description": "Grid upper bound"
      },
      {
        "name": "countX",
        "type": "integer",
        "required": false,
        "description": "Actors along X (default 4)"
      },
      {
        "name": "countY",
        "type": "integer",
        "required": false,
        "description": "Actors along Y (default 4)"
      },
      {
        "name": "countZ",
        "type": "integer",
        "required": false,
        "description": "Actors along Z (default 1)"
      },
      {
        "name": "jitter",
        "type": "number",
        "required": false,
        "description": "Per-axis location jitter"
      },
      {
        "name": "labelPrefix",
        "type": "string",
        "required": false,
        "description": "Label prefix for the spawned actors (default Grid)"
      }
    ]
  },
  "spawn_light": {
    "category": "level",
    "params": [
      {
        "name": "lightType",
        "type": "string",
        "required": true,
        "description": "point | spot | directional | rect | sky"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the label or name is taken: skip (default) | error"
      },
      {
        "name": "label",
        "type": "string",
        "required": false,
        "description": "Actor label; an existing actor with this label is reported rather than duplicated"
      },
      {
        "name": "location",
        "type": "vec3",
        "required": false,
        "description": "World location"
      },
      {
        "name": "rotation",
        "type": "rotator",
        "required": false,
        "description": "World rotation"
      },
      {
        "name": "intensity",
        "type": "number",
        "required": false,
        "description": "Light intensity"
      },
      {
        "name": "color",
        "type": "object",
        "required": false,
        "description": "Colour {r, g, b} in 0-255"
      },
      {
        "name": "mobility",
        "type": "string",
        "required": false,
        "description": "static | stationary | movable"
      },
      {
        "name": "attenuationRadius",
        "type": "number",
        "required": false,
        "description": "Point, spot and rect lights only"
      }
    ]
  },
  "spawn_skeletal_mesh_actor": {
    "category": "level",
    "params": [
      {
        "name": "skeletalMesh",
        "type": "string",
        "required": false,
        "description": "SkeletalMesh asset path to spawn; null is refused here",
        "nullable": true
      },
      {
        "name": "meshPath",
        "type": "string",
        "required": false,
        "description": "The older spelling of skeletalMesh"
      },
      {
        "name": "label",
        "type": "string",
        "required": false,
        "description": "Actor label; an existing actor with this label is reported rather than duplicated"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the label or name is taken: skip (default) | error"
      },
      {
        "name": "transform",
        "type": "object",
        "required": false,
        "description": "Spawn transform; location, rotation and scale given on their own win over its parts",
        "fields": [
          {
            "name": "location",
            "type": "vec3",
            "required": false,
            "description": "World location"
          },
          {
            "name": "rotation",
            "type": "rotator",
            "required": false,
            "description": "World rotation"
          },
          {
            "name": "scale",
            "type": "vec3",
            "required": false,
            "description": "Actor scale"
          }
        ]
      },
      {
        "name": "location",
        "type": "vec3",
        "required": false,
        "description": "World location"
      },
      {
        "name": "rotation",
        "type": "rotator",
        "required": false,
        "description": "World rotation"
      },
      {
        "name": "scale",
        "type": "vec3",
        "required": false,
        "description": "Actor scale"
      },
      {
        "name": "materials",
        "type": "array",
        "required": false,
        "description": "Per-slot component material override paths; index is the slot, and a null or empty entry leaves that slot alone"
      },
      {
        "name": "animSequence",
        "type": "string",
        "required": false,
        "description": "Single-node preview animation"
      },
      {
        "name": "loop",
        "type": "boolean",
        "required": false,
        "description": "Loop the preview animation (default true)"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "skeletalMesh"
          ],
          [
            "meshPath"
          ]
        ]
      }
    ]
  },
  "spawn_transient_actor": {
    "category": "level",
    "params": [
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      },
      {
        "name": "actorClass",
        "type": "string",
        "required": true,
        "description": "Actor class: short name, /Script path or Blueprint class path"
      },
      {
        "name": "location",
        "type": "vec3",
        "required": false,
        "description": "World location"
      },
      {
        "name": "rotation",
        "type": "rotator",
        "required": false,
        "description": "World rotation"
      },
      {
        "name": "scale",
        "type": "vec3",
        "required": false,
        "description": "Actor scale"
      },
      {
        "name": "label",
        "type": "string",
        "required": false,
        "description": "Actor label"
      },
      {
        "name": "hideFromOutliner",
        "type": "boolean",
        "required": false,
        "description": "Keep the actor out of the World Outliner (default false)"
      },
      {
        "name": "initialize",
        "type": "string",
        "required": false,
        "description": "none | construction (default) | beginPlay"
      },
      {
        "name": "properties",
        "type": "object",
        "required": false,
        "description": "Property name to value, applied before initialisation"
      }
    ]
  },
  "spawn_volume": {
    "category": "level",
    "params": [
      {
        "name": "volumeType",
        "type": "string",
        "required": true,
        "description": "Volume class, by short name or alias such as trigger, blocking, postprocess, navmesh"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the label or name is taken: skip (default) | error"
      },
      {
        "name": "label",
        "type": "string",
        "required": false,
        "description": "Actor label; an existing actor with this label is reported rather than duplicated"
      },
      {
        "name": "location",
        "type": "vec3",
        "required": false,
        "description": "World location"
      },
      {
        "name": "extent",
        "type": "vec3",
        "required": false,
        "description": "Half extent of the cube brush (default 100, 100, 100)"
      },
      {
        "name": "graphPath",
        "type": "string",
        "required": false,
        "description": "PCG graph for a PCGVolume"
      }
    ]
  },
  "summarize_static_mesh_usage": {
    "category": "level",
    "params": [
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      },
      {
        "name": "maxResults",
        "type": "integer",
        "required": false,
        "description": "Cap on result rows; full-scan totals are still reported"
      },
      {
        "name": "includeOccurrences",
        "type": "boolean",
        "required": false,
        "description": "Include example actor and component occurrences per mesh"
      },
      {
        "name": "maxOccurrences",
        "type": "integer",
        "required": false,
        "description": "Cap on occurrence examples per mesh"
      }
    ]
  },
  "test_component_overlap": {
    "category": "level",
    "params": [
      {
        "name": "actorLabelA",
        "type": "string",
        "required": false,
        "description": "First actor label; pass actorLabelA or actorPathA"
      },
      {
        "name": "actorPathA",
        "type": "string",
        "required": false,
        "description": "First actor object path"
      },
      {
        "name": "actorLabelB",
        "type": "string",
        "required": false,
        "description": "Second actor label; pass actorLabelB or actorPathB"
      },
      {
        "name": "actorPathB",
        "type": "string",
        "required": false,
        "description": "Second actor object path"
      },
      {
        "name": "componentNameA",
        "type": "string",
        "required": false,
        "description": "Component on actor A; omitted selects its root"
      },
      {
        "name": "componentNameB",
        "type": "string",
        "required": false,
        "description": "Component on actor B; omitted selects its root"
      },
      {
        "name": "method",
        "type": "string",
        "required": false,
        "description": "OBB (oriented, default) | AABB (axis-aligned world bounds)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor (default) | pie"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world when world is pie: 0 = server or primary, 1..N = clients",
        "minimum": 0
      }
    ]
  },
  "unload_loaded_regions": {
    "category": "level",
    "params": [
      {
        "name": "ids",
        "type": "array",
        "required": false,
        "description": "Region ids from list_loaded_regions",
        "items": "string"
      },
      {
        "name": "bounds",
        "type": "object",
        "required": false,
        "description": "{min:{x,y,z}, max:{x,y,z}} intersection test"
      },
      {
        "name": "maxRegions",
        "type": "integer",
        "required": false,
        "description": "Refuse to unload more than this many regions (default 8)"
      },
      {
        "name": "force",
        "type": "boolean",
        "required": false,
        "description": "Unload even when a region holds actors with unsaved changes (default false)"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report what would change without writing",
        "default": false
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "ids"
          ],
          [
            "bounds"
          ]
        ]
      }
    ]
  },
  "update_instance_transform": {
    "category": "level",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Component instance name"
      },
      {
        "name": "index",
        "type": "integer",
        "required": true,
        "description": "Instance index"
      },
      {
        "name": "worldSpace",
        "type": "boolean",
        "required": false,
        "description": "Treat transforms as world space (default true)"
      },
      {
        "name": "location",
        "type": "vec3",
        "required": false,
        "description": "World location"
      },
      {
        "name": "rotation",
        "type": "rotator",
        "required": false,
        "description": "World rotation"
      },
      {
        "name": "scale",
        "type": "vec3",
        "required": false,
        "description": "Actor scale"
      }
    ]
  }
};

/** Every key the spec'd level handlers declare, aliases included. */
export const schema: Record<string, z.ZodType> = {
  actorClass: z.string().optional().describe("Actor class: short name, /Script path or Blueprint class path (place_actor, spawn_actors_batch, spawn_transient_actor). Owning actor class, resolved as a class or matched as a substring (query_components)"),
  actorClassFilter: z.string().optional().describe("Alias for classFilter"),
  actorLabel: z.string().optional().describe("Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then (add_actor_tag, add_component_to_actor, add_hismc_instances, add_instances, add_post_process_blendable, aim_actor_at, delete_actor, export_actor_fbx, get_actor_bounds, get_actor_details, get_component_details, get_component_tree, get_instance_transforms, get_post_process_settings, get_spline_info, get_water_state, list_actor_tags, move_actor, nudge_component, read_actor_motion, rebuild_water_zone, remove_actor_tag, remove_component_from_actor, remove_instance, rename_actor_object, restore_component_relative_transform, select_component, set_actor_material, set_actor_mobility, set_actor_property, set_actor_tags, set_component_property, set_component_skeletal_mesh, set_fixed_exposure, set_fog_properties, set_light_properties, set_post_process_settings, set_spline_points, set_volume_properties, set_water_body_property, snap_actor_to_floor, snap_instances_to_surface, update_instance_transform). Label of the actor that owns the spline; pass actorLabel or actorPath (build_spline_meshes, clear_spline_generated, scatter_along_spline). Transient actor label (destroy_transient_actor). Actor editor label (get_geometry_cache_state, set_actor_tick, set_custom_primitive_data, set_geometry_cache_component). Actor label, name or path; pass actorLabel or actorPath (get_skinned_vertices). Blockout actor label (match_asset_to_blockout, replace_blockout). Brush or volume to rebuild (rebuild_brush). Replacement actor label (restore_blockout)"),
  actorLabelA: z.string().optional().describe("First actor label; pass actorLabelA or actorPathA"),
  actorLabelB: z.string().optional().describe("Second actor label; pass actorLabelB or actorPathB"),
  actorLabelContains: z.string().optional().describe("Case-insensitive substring over the actor's editor label"),
  actorLabelPrefix: z.string().optional().describe("Case-sensitive prefix over the actor's editor label"),
  actorLabels: z.array(z.string()).optional().describe("Exact actor editor labels (batch_set_actor_properties, batch_translate, bulk_set_component_property, convert_brushes_to_static_mesh, describe_actors, read_actor_motion, recreate_physics_state, remove_components_by_class, rerun_construction_scripts, select_actors, set_actor_folder_path, set_actor_hlod_layer, set_component_materials, set_editor_visibility). HLOD actors to build (default: every loaded HLOD actor) (build_hlod_actors). Source lights by exact label (convert_lights). Labels of the actors to copy (duplicate_actors). Labels (or names or paths) of the actors to replace (replace_actors_with_asset, replace_actors_with_class)"),
  actorPath: z.string().optional().describe("Full actor object path, the unambiguous selector; wins over actorLabel (add_actor_tag, add_component_to_actor, add_hismc_instances, add_instances, add_post_process_blendable, aim_actor_at, delete_actor, export_actor_fbx, get_actor_bounds, get_actor_details, get_component_details, get_component_tree, get_instance_transforms, get_post_process_settings, get_skinned_vertices, get_spline_info, get_water_state, list_actor_tags, move_actor, nudge_component, read_actor_motion, rebuild_water_zone, remove_actor_tag, remove_component_from_actor, remove_instance, rename_actor_object, restore_component_relative_transform, select_component, set_actor_material, set_actor_mobility, set_actor_property, set_actor_tags, set_component_property, set_component_skeletal_mesh, set_fixed_exposure, set_fog_properties, set_light_properties, set_post_process_settings, set_spline_points, set_volume_properties, set_water_body_property, snap_actor_to_floor, snap_instances_to_surface, update_instance_transform). Full path of the actor that owns the spline; wins over actorLabel (build_spline_meshes, clear_spline_generated, scatter_along_spline). Transient actor object path (destroy_transient_actor). Full actor object path (get_geometry_cache_state, set_actor_tick, set_custom_primitive_data, set_geometry_cache_component). Blockout actor path; the unambiguous selector (match_asset_to_blockout, replace_blockout). Object path of the brush; preferred over actorLabel when known (rebuild_brush). Replacement actor path (restore_blockout)"),
  actorPathA: z.string().optional().describe("First actor object path"),
  actorPathB: z.string().optional().describe("Second actor object path"),
  actorPaths: z.array(z.string()).optional().describe("Full actor object paths (batch_translate, read_actor_motion, select_actors). Several exact actor paths to delete in one call, such as the rollback of place_actors_batch (delete_actor). Object paths of the actors to copy (duplicate_actors). Blockout actor paths (replace_blockout). Replacement actor paths, as replace_blockout returns them (restore_blockout). Exact actor object paths (set_editor_visibility)"),
  actorPropertyNames: z.array(z.string()).optional().describe("Owning actor property names or dotted paths, Blueprint variables included, projected under actorProps.*, at most 32"),
  actors: z.array(z.object({ staticMesh: z.string().optional().describe("Static mesh asset path; give this or shape"), shape: z.string().optional().describe("Engine basic shape instead of staticMesh: Cube, Sphere, Cylinder, Cone or Plane"), material: z.string().optional().describe("Material for slot 0"), materials: z.array(z.string()).optional().describe("Materials by slot; an empty string keeps that slot's mesh material"), folder: z.string().optional().describe("World Outliner folder path, such as Blockout/Floor2"), location: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("World location"), rotation: z.object({ pitch: z.number(), yaw: z.number(), roll: z.number() }).optional().describe("World rotation"), scale: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("World scale"), label: z.string().optional().describe("Actor label"), tags: z.array(z.string()).optional().describe("Actor tags to add"), parentLabel: z.string().optional().describe("Label of the actor to attach to, keeping world transform; may name an actor later in the batch") })).optional().describe("StaticMeshActors to spawn; meshes load once per path"),
  actorTag: z.string().optional().describe("Actor must carry this tag"),
  addToSelection: z.boolean().optional().describe("Keep the current selection and add to it (default false: replace it)"),
  alignToSpline: z.boolean().optional().describe("Rotate each placement to the spline's direction (default true)"),
  all: z.boolean().optional().describe("Destroy every transient verification actor in the world (destroy_transient_actor). Target every actor (set_editor_visibility)"),
  allowRotation: z.boolean().optional().describe("Also try each candidate turned a quarter about Z (default true)"),
  allowSubtractive: z.boolean().optional().describe("Also convert subtractive brushes, which have no surface of their own"),
  alongSpline: z.object({ actorLabel: z.string().optional().describe("Spline actor label; pass actorLabel or actorPath"), actorPath: z.string().optional().describe("Spline actor object path"), componentName: z.string().optional().describe("Spline component, when the actor has several"), spacing: z.number().describe("Distance between spawns in cm, at least 1"), startDistance: z.number().optional().describe("Distance along the spline to start at (default 0)"), endDistance: z.number().optional().describe("Distance along the spline to stop at (default its length)"), offset: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Offset, in the spline's frame when aligning to it"), alignToTangent: z.boolean().optional().describe("Rotate each spawn to the spline (default true)") }).optional().describe("Spawns scattered along a spline by distance"),
  animSequence: z.string().optional().describe("Single-node preview animation"),
  assetPath: z.string().optional().describe("StaticMesh asset path (get_nanite_info, set_nanite_settings). Asset to create the new actors from: a static mesh, Blueprint, particle system... (replace_actors_with_asset). StaticMesh to put in place of every target; wins over candidateFolder (replace_blockout)"),
  attachRule: z.string().optional().describe("KeepWorld | KeepRelative | SnapToTarget"),
  attenuationRadius: z.number().optional().describe("Point, spot and rect lights only"),
  axisRotation: z.object({ axis: z.string().describe("forward | right | up"), degrees: z.number().describe("Signed rotation in degrees") }).optional().describe("Quaternion rotation about one frame axis; not with viewRotation"),
  bias: z.number().optional().describe("AutoExposureBias (exposure compensation)"),
  boneNames: z.array(z.string()).optional().describe("Keep vertices weighted to any of these bones; omit to keep every vertex"),
  bounds: z.record(z.string(), z.unknown()).optional().describe("{min:{x,y,z}, max:{x,y,z}} intersection test (list_actor_descs, list_loaded_regions, load_actor_descs, unload_loaded_regions). {min:{x,y,z}, max:{x,y,z}} box to load (load_region)"),
  box: z.object({ min: z.object({ x: z.number(), y: z.number(), z: z.number() }).describe("Box minimum (cm)"), max: z.object({ x: z.number(), y: z.number(), z: z.number() }).describe("Box maximum (cm)") }).optional().describe("Keep vertices whose posed position is inside this box (inclusive), in space"),
  brightness: z.number().optional().describe("Alias for exposure"),
  builderClass: z.string().optional().describe("Brush builder class to rebuild with (default: the brush's current builder)"),
  builderProperties: z.record(z.string(), z.unknown()).optional().describe("Builder property name -> value, such as {X: 400, Y: 200, Z: 100} for a CubeBuilder"),
  candidateFolder: z.string().optional().describe("Content folder of candidate StaticMeshes, e.g. /Game/Props"),
  castShadows: z.boolean().optional().describe("Override cast shadows (default: copied from the source)"),
  cellSize: z.number().optional().describe("Streaming cell size in world centimetres"),
  channel: z.string().optional().describe("Collision channel (default Visibility)"),
  childComponentName: z.string().optional().describe("Child SceneComponent instance name; omitted selects the actor root"),
  childLabel: z.string().optional().describe("Child actor label; pass childLabel or childPath"),
  childPath: z.string().optional().describe("Child actor object path"),
  classFilter: z.string().optional().describe("Case-insensitive substring over the actor class name (actors_in_box). Actor class, resolved as a class or matched as a substring (batch_set_actor_properties, bulk_set_component_property, describe_actors, set_actor_hlod_layer, set_component_materials). Brush class to convert (convert_brushes_to_static_mesh). Case-sensitive substring over the class name (get_world_outliner). Actor class the owners must be (recreate_physics_state). Restrict to actors of this class (remove_components_by_class)"),
  className: z.string().optional().describe("Alias for transformerClass (add_runtime_cell_transformer). Case-sensitive substring over the class name (delete_actors, set_actor_folder_path). Class name, /Script path or Blueprint class path; required without labelPrefix (get_actors_by_class). Alias for componentClass (get_actors_by_component_class). Actor class filter (list_actor_descs, load_actor_descs). Actor class to create in their place; it needs an actor factory that works without an asset (lights, empty actors, volumes) (replace_actors_with_class). Blueprint or native class, resolved as a class or matched as a substring (rerun_construction_scripts)"),
  classPathContains: z.string().optional().describe("Case-insensitive substring of the generated class path"),
  classPathContainsAny: z.array(z.string()).optional().describe("Match when the class path contains any of these case-insensitive substrings"),
  clearOverrides: z.boolean().optional().describe("true drops every component override so the mesh asset's own slots show through"),
  closedLoop: z.boolean().optional().describe("Close the spline (default false) (create_spline_actor). Close the spline (set_spline_points)"),
  collisionChannel: z.string().optional().describe("Collision channel to inspect; omitted lists non-Block responses, capped at 32"),
  collisionProfile: z.string().optional().describe("Collision profile for the pieces, e.g. BlockAll or NoCollision"),
  color: z.record(z.string(), z.unknown()).optional().describe("Alias for fogInscatteringColor (set_fog_properties). Colour {r, g, b} in 0-255 (set_light_properties, spawn_light)"),
  commitDeletes: z.boolean().optional().describe("Save through the editor's dirty-package save, which deletes the packages of deleted World Partition actors (default false)"),
  componentClass: z.string().optional().describe("Component class: short name or full path (add_component_to_actor). Component class name, exact or substring (get_actors_by_component_class). Case-insensitive substring over the component class name (get_component_tree). Component class, resolved as a class or matched as a substring (query_components). Primitive component class to rebuild (recreate_physics_state). Component class to remove (remove_components_by_class). any (default, every StaticMeshComponent and subclass) | StaticMeshComponent (all but spline meshes) | SplineMeshComponent (resave_mesh_users)"),
  componentName: z.string().optional().describe("Name of the new component (add_component_to_actor). Component instance name (add_hismc_instances, add_instances, get_component_details, get_instance_transforms, remove_instance, set_component_property, snap_instances_to_surface, update_instance_transform). Spline component, when the actor has several (default the first) (build_spline_meshes, scatter_along_spline). Component name looked up on every matched actor (bulk_set_component_property). Only this component, by instance name (get_component_tree). GeometryCacheComponent to read when the actor has more than one (get_geometry_cache_state). Component holding the post-process settings, when the actor is not a PostProcessVolume (get_post_process_settings, set_fixed_exposure, set_post_process_settings). Skinned mesh component (default: the first on the actor); a leader-pose follower reads as drawn (get_skinned_vertices). Spline component, when the actor has several (get_spline_info). Exact SceneComponent instance name (nudge_component, restore_component_relative_transform). Component to remove (remove_component_from_actor). Component instance name, on the actor or on one of its child actors (select_component). Mesh component (default: the actor's first mesh component) (set_component_materials). Skinned mesh component (default: the first on the actor) (set_component_skeletal_mesh). Primitive component to write; default the actor's root primitive (set_custom_primitive_data). GeometryCacheComponent to set when the actor has more than one (set_geometry_cache_component). Spline component, when the actor has several; matched exactly (set_spline_points)"),
  componentNameA: z.string().optional().describe("Component on actor A; omitted selects its root"),
  componentNameB: z.string().optional().describe("Component on actor B; omitted selects its root"),
  componentNameContains: z.string().optional().describe("Case-insensitive substring over the component instance name"),
  componentTag: z.string().optional().describe("Component must carry this tag in ComponentTags"),
  coordinateSpace: z.string().optional().describe("world (default) | local: whether points are relative to the actor location"),
  copySourceProperties: z.boolean().optional().describe("When the asset is a Blueprint sharing a native parent with a replaced actor, copy that actor's property values (default true)"),
  count: z.number().int().optional().describe("Copies of each actor (default 1, at most 1000 copies in all) (duplicate_actors). Number of placements spread evenly over the spline (scatter_along_spline)"),
  countBy: z.array(z.string()).optional().describe("Dot paths to build value histograms for, at most 8"),
  countOnly: z.boolean().optional().describe("Return the aggregates without rows"),
  countX: z.number().int().optional().describe("Actors along X (default 4)"),
  countY: z.number().int().optional().describe("Actors along Y (default 4)"),
  countZ: z.number().int().optional().describe("Actors along Z (default 1)"),
  cursor: z.string().optional().describe("Resume a paged read: pass back the nextCursor from the previous page, unmodified"),
  decalSize: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Half extents of the projection box: X is depth (default 128, 256, 256)"),
  defaultGameMode: z.string().optional().describe("GameMode class path or short name; None clears it"),
  deferBsp: z.boolean().optional().describe("Defer the BSP rebuild for batching; a later call without it processes the pending BSP (default false)"),
  destinationPath: z.string().optional().describe("Content path the generated static meshes are written to (default /Game/Meshes/Converted)"),
  direction: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Ray direction, normalised internally (line_trace, shape_trace). Trace direction (default straight down) (snap_instances_to_surface)"),
  discardUnsaved: z.boolean().optional().describe("Switch even though the open map has unsaved changes, discarding them (default false)"),
  distance: z.number().optional().describe("Ray length when direction is given (default 200000)"),
  dryRun: z.boolean().optional().describe("Report what would change without writing (batch_set_actor_properties, bulk_set_component_property, load_actor_descs, load_region, rename_actor_object, set_actor_hlod_layer, set_component_materials, snap_instances_to_surface, unload_loaded_regions). Check the guards and report the new transforms without moving anything (default false) (batch_set_transforms). Report what would be removed without removing it (default true) (clear_level_script). Report the verdict per brush without converting (default TRUE) (convert_brushes_to_static_mesh). List what would be converted without changing anything (default false) (convert_lights). Report the matches without deleting them (default false) (delete_actors). Preview without deleting (default TRUE) (delete_exact_labeled_actors_in_levels). Report what would be deleted without deleting (default false) (delete_outliner_folder). Inspect and preview the requested transform without writing (default false) (nudge_component). List what would be rebuilt without rebuilding it (default TRUE) (recreate_physics_state). Report what would be removed without removing it (default TRUE) (remove_components_by_class). List the matched components and packages without rebuilding or saving (default TRUE) (resave_mesh_users). Report the matches without moving them (default false) (set_actor_folder_path). Return every computed transform without spawning (spawn_actors_batch)"),
  dumpToFile: z.boolean().optional().describe("Write every row to a JSON file and return the totals with its path (default false) (audit_level_performance). Write the whole selection to a JSON file and return only the summary (get_skinned_vertices)"),
  duplicateTransformTolerance: z.number().optional().describe("Centimetre bucket for duplicate-transform detection"),
  editorHidden: z.boolean().optional().describe("Only editor-hidden (true) or only visible (false) actors"),
  editorVisible: z.boolean().optional().describe("Editor viewport visibility"),
  enableAutoLODGeneration: z.boolean().optional().describe("Also set bEnableAutoLODGeneration on each matched actor"),
  enabled: z.boolean().optional().describe("Enable Nanite (default true) (set_nanite_settings). true streams the world; false keeps every actor loaded (set_world_partition_streaming)"),
  enableOverrides: z.boolean().optional().describe("Enable each written setting's bOverride flag (default true)"),
  enableVolumetricFog: z.boolean().optional().describe("Enable volumetric fog"),
  enableWorldBoundsChecks: z.boolean().optional().describe("Enable world bounds checks"),
  end: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Ray end; pass end or direction and distance"),
  endOffset: z.number().optional().describe("Distance along the spline to leave empty at its end, in centimetres"),
  endPIE: z.boolean().optional().describe("End a running play session (Play, Simulate, ejected or queued) and switch; without it the switch is refused while one is up (default false)"),
  exactClass: z.boolean().optional().describe("Require classFilter to be the exact class (default true) (convert_brushes_to_static_mesh). Require classFilter to be the exact class name (get_world_outliner)"),
  exposure: z.number().optional().describe("Fixed adaptation brightness, written to both min and max"),
  extent: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Query extent (default 100, 100, 100) (nav_project_point). Half extent of the cube brush (default 100, 100, 100) (spawn_volume)"),
  fields: z.array(z.string()).optional().describe("Field groups: transform, bounds, localBounds, shadow, nanite, navigation, tick, materials, mesh, decal, health, physics, attachment, customPrimitiveData"),
  filePath: z.string().optional().describe("Alias for outputPath"),
  filter: z.string().optional().describe("Case-insensitive substring over label, name, class and path"),
  fit: z.string().optional().describe("uniform (default, largest uniform scale that fits inside) | stretch (match every axis) | none (asset at scale 1)"),
  floorOffset: z.number().optional().describe("Vertical offset added to the impact Z"),
  fogDensity: z.number().optional().describe("Fog density"),
  fogHeightFalloff: z.number().optional().describe("Fog height falloff"),
  fogInscatteringColor: z.record(z.string(), z.unknown()).optional().describe("Inscattering colour {r, g, b} in 0-255"),
  folderPath: z.string().optional().describe("World Outliner folder, matched exactly (batch_set_actor_properties, bulk_set_component_property, delete_actors, describe_actors, get_world_outliner, query_components, remove_components_by_class, set_actor_hlod_layer, set_component_materials). World Outliner folder whose brushes are converted (convert_brushes_to_static_mesh). Source lights in this World Outliner folder (convert_lights). World Outliner folder to create, such as Props/Lights (create_outliner_folder). World Outliner folder to delete, with the empty folders under it (delete_outliner_folder). Outliner folder for the copies (default the source's folder) (duplicate_actors). World Outliner folder; an empty string moves the actors to the root (set_actor_folder_path)"),
  folderPathPrefix: z.string().optional().describe("World Outliner folder, matched with every folder nested under it"),
  folderPaths: z.array(z.string()).optional().describe("World Outliner folders; combined with folderPath"),
  force: z.boolean().optional().describe("Bypass EditDefaultsOnly to write per-instance overrides (batch_set_actor_properties). Rebuild actors that are up to date (default false) (build_hlod_actors). Rebuild HLODs that are up to date (default false) (build_world_partition_hlods). Write a package even when it is already clean (default false) (save_level). Bypass EditDefaultsOnly to write a per-instance override (set_actor_property). Unload even when a region holds actors with unsaved changes (default false) (unload_loaded_regions)"),
  forwardAxis: z.string().optional().describe("X (default) | Y | Z: the mesh axis laid along the spline"),
  frame: z.string().optional().describe("Frame for translation and axis rotation: world | actor (default) | parent | component"),
  fromComponents: z.object({ componentClass: z.string().optional().describe("Component class the components must be"), componentNameContains: z.string().optional().describe("Case-insensitive substring over the component name"), actorLabels: z.array(z.string()).optional().describe("Exact actor editor labels"), labelPrefix: z.string().optional().describe("Case-sensitive prefix over the actor's editor label"), labelContains: z.string().optional().describe("Case-insensitive substring over the actor's editor label"), tag: z.string().optional().describe("Actor must carry this tag"), classFilter: z.string().optional().describe("Actor class, resolved as a class or matched as a substring"), folderPath: z.string().optional().describe("World Outliner folder, matched exactly"), folderPathPrefix: z.string().optional().describe("World Outliner folder, matched with every folder nested under it"), matchSubclasses: z.boolean().optional().describe("Match subclasses of classFilter (default true)"), space: z.string().optional().describe("local (default, the component's own orientation) | world (axis-aligned bounds)"), offset: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Offset added to the computed point"), extentFraction: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Fraction of the box extent added per axis, such as {z: 0.72}"), inheritRotation: z.boolean().optional().describe("Spawn with the component's rotation (default false)") }).optional().describe("One spawn per matched component, placed from its bounds"),
  generatorName: z.string().optional().describe("Names this output so a later run replaces it (default SplineMeshes) (build_spline_meshes). The generator whose output and stored parameters to remove (clear_spline_generated). Names this output so a later run replaces it (default SplineScatter) (scatter_along_spline)"),
  geometryCachePath: z.string().optional().describe("GeometryCache asset, or none to clear it"),
  globalGravityZ: z.number().optional().describe("Global gravity Z"),
  graphPath: z.string().optional().describe("PCG graph for a PCGVolume"),
  grid: z.string().optional().describe("Streaming grid for cellSize and loadingRange, by name; needed when the map has several"),
  gridPath: z.string().optional().describe("Streaming grid for cellSize and loadingRange, by the dotted path get_world_partition_settings reports"),
  gridSize: z.number().optional().describe("Side of the X/Y cells regions are reported in, in cm (default 5000, min 100)"),
  groupBy: z.string().optional().describe("Dot path to group matches by; counts components, not instances"),
  guids: z.array(z.string()).optional().describe("Exact actor GUIDs"),
  halfExtent: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Positive box half extents in cm; axis aligned"),
  halfHeight: z.number().optional().describe("Capsule half height in cm, including caps; at least radius"),
  heavyTriangleThreshold: z.number().optional().describe("LOD0 triangles at which a non-Nanite static mesh is a Nanite candidate (default 50000)"),
  hidden: z.boolean().optional().describe("true hides the actors in the editor, false shows them"),
  hideFromOutliner: z.boolean().optional().describe("Keep the actor out of the World Outliner (default false)"),
  hideSource: z.boolean().optional().describe("Hide each source light instead of leaving it lit (default true); sources are never deleted"),
  hlodLayer: z.string().nullable().optional().describe("Build only the HLODs of this HLODLayer asset; omitted or null builds every layer (build_world_partition_hlods). HLODLayer asset path, or null to clear the per-actor override (set_actor_hlod_layer)"),
  hlodLayers: z.array(z.string()).optional().describe("HLODLayer asset paths to assign; empty leaves the setup without layers"),
  ids: z.array(z.string()).optional().describe("Region ids from list_loaded_regions"),
  ignoreActors: z.array(z.string()).optional().describe("Actor labels to skip"),
  include: z.array(z.string()).optional().describe("Data per vertex: any of positions, weights, triangles (default positions and weights)"),
  includeBounds: z.boolean().optional().describe("Include each actor's world bounds (default true)"),
  includeChildActors: z.boolean().optional().describe("Match a ChildActorComponent's child actor by the actor filters of the top-level actor that owns it (default false)"),
  includeChildBones: z.boolean().optional().describe("With boneNames, also select every bone below each named bone (default false)"),
  includeCollision: z.boolean().optional().describe("Include component collision state (default false)"),
  includeComponents: z.boolean().optional().describe("Apply the same settings to every component that can tick (default false)"),
  includeExternalActors: z.boolean().optional().describe("Also save the level's loaded external actor and folder packages (default true)"),
  includeHidden: z.boolean().optional().describe("Include actors hidden in the queried world (default false)"),
  includeLights: z.boolean().optional().describe("Include the parameters of every light component (default true)"),
  includeMaterials: z.boolean().optional().describe("Include the material in every slot of every mesh component (default true)"),
  includeOccurrences: z.boolean().optional().describe("Include example actor and component occurrences per mesh"),
  includeProperties: z.boolean().optional().describe("Include reflected UPROPERTY values"),
  includeReplaced: z.boolean().optional().describe("Also list replacements that carry a restorable blockout record (default false)"),
  includeStreaming: z.boolean().optional().describe("Include World Partition streaming-proxy and HLOD actors (default false)"),
  includeTransforms: z.boolean().optional().describe("Include each actor's location, rotation and scale (default true)"),
  includeUnloaded: z.boolean().optional().describe("Also list regions and location volumes that exist but are not loaded (default false)"),
  includeValues: z.boolean().optional().describe("Dump UPROPERTY values"),
  includeVolumes: z.boolean().optional().describe("Also convert volume brushes, which are collision rather than visible geometry"),
  index: z.number().int().optional().describe("Instance index (remove_instance, update_instance_transform). First Custom Primitive Data slot to write, 0 to 255 (set_custom_primitive_data)"),
  initialize: z.string().optional().describe("none | construction (default) | beginPlay"),
  initiallyLoaded: z.boolean().optional().describe("Load the sub-level with the persistent level"),
  initiallyVisible: z.boolean().optional().describe("Make the sub-level visible when loaded"),
  innerConeAngle: z.number().optional().describe("Spot inner cone angle in degrees (convert_lights). Spot light inner cone angle (set_light_properties)"),
  instanceIndices: z.array(z.number().int()).optional().describe("Instance indices to project; omit for every instance"),
  instances: z.array(z.object({ location: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("World location"), rotation: z.object({ pitch: z.number(), yaw: z.number(), roll: z.number() }).optional().describe("World rotation"), scale: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Actor scale"), label: z.string().optional().describe("Actor label"), properties: z.record(z.string(), z.unknown()).optional().describe("Property name to value for this spawn; wins over the shared properties") })).optional().describe("Explicit spawns"),
  instancingMinCount: z.number().int().optional().describe("Separate components of one mesh before it is an instancing candidate (default 10)"),
  intensity: z.number().optional().describe("Light intensity"),
  internalName: z.string().optional().describe("Internal UObject name, such as StaticMeshActor_141"),
  interval: z.number().optional().describe("Distance between placements in centimetres (default 200); ignored when count is given"),
  items: z.array(z.record(z.string(), z.unknown())).optional().describe("[{actorLabel | actorPath, expectRotation?, expectLocation?, rotation?, location?, offset?, pivot: origin | boundsCenter}]"),
  jitter: z.number().optional().describe("Per-axis location jitter"),
  killZ: z.number().optional().describe("KillZ height"),
  label: z.string().optional().describe("Actor label; an existing actor with this label is reported rather than duplicated (default a free Blockout_<Shape>) (create_blockout). Actor label (default SplineActor); an existing actor with this label is reported rather than duplicated (create_spline_actor). Region label (default Loaded Region, the editor's own) (load_region). Actor label; an existing actor with this label is reported rather than duplicated (place_actor, spawn_decal, spawn_light, spawn_skeletal_mesh_actor, spawn_volume). Actor label (spawn_transient_actor)"),
  labelContains: z.string().optional().describe("Case-insensitive substring over the actor's editor label"),
  labelPrefix: z.string().optional().describe("Case-sensitive prefix over the actor's editor label (batch_set_actor_properties, bulk_set_component_property, delete_actors, describe_actors, get_actors_by_class, recreate_physics_state, remove_components_by_class, set_actor_folder_path, set_actor_hlod_layer, set_component_materials). Source lights whose label starts with this (convert_lights). Label prefix for the spawned actors (spawn_actors_batch). Label prefix for the spawned actors (default Grid) (spawn_grid)"),
  labelSuffix: z.string().optional().describe("New label = source label + this (default _Spot, _Point or _Rect) (convert_lights). Appended to the source label, then the copy's number when count > 1 (default _Copy) (duplicate_actors)"),
  landscapeOnly: z.boolean().optional().describe("Ground is a landscape only (default true); false takes the first hit that is not an instanced mesh"),
  levelName: z.string().optional().describe("Streaming sub-level name or package path (remove_streaming_sublevel, set_streaming_sublevel_properties). Loaded sub-level to make current (set_current_edit_level)"),
  levelPath: z.string().optional().describe("Map package to add as a streaming sub-level (add_streaming_sublevel). Map package to open (load_level). Query another map: opened temporarily, refused while anything is dirty, and the open map restored (query_components). Alias for levelName (remove_streaming_sublevel, set_current_edit_level, set_streaming_sublevel_properties). Long package path to save the open map under, e.g. /Game/Maps/MyLevel. Must not exist yet (save_level_as)"),
  levels: z.array(z.object({ levelPath: z.string().describe("Long package name of the .umap, such as /Game/Maps/Arena"), actorLabels: z.array(z.string()).describe("Exact editor labels to delete in that map, at most 256, no duplicates"), expectedClassPath: z.string().optional().describe("Actor class every matched actor must be, such as /Script/Engine.StaticMeshActor") })).optional().describe("Per-map targets, at most 16"),
  lifeSpan: z.number().optional().describe("Seconds before the decal fades out and is destroyed; world pie only (default 0, stays)"),
  lightType: z.string().optional().describe("point | spot | directional | rect | sky"),
  limit: z.number().int().optional().describe("Rows returned (default 200, max 2000) (actors_in_box, describe_actors, query_components). Selected vertices to return inline, 1 to 20000 (default 2000); ignored with dumpToFile (get_skinned_vertices). Rows on this page (get_world_outliner, list_actor_descs, list_actor_tags, list_levels, list_loaded_regions, list_transient_actors, list_volumes). Candidates returned per blockout (default 5) (match_asset_to_blockout)"),
  loadedOnly: z.boolean().optional().describe("Only actors currently streamed in"),
  loadingRange: z.number().optional().describe("Streaming loading range in world centimetres"),
  location: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Sub-level offset (add_streaming_sublevel, set_streaming_sublevel_properties). World position of the bottom centre (default origin) (create_blockout). Actor location (default the first point) (create_spline_actor). World location (move_actor, place_actor, spawn_decal, spawn_light, spawn_skeletal_mesh_actor, spawn_transient_actor, spawn_volume, update_instance_transform)"),
  lodIndex: z.number().int().optional().describe("Render LOD to skin (default: the LOD the component draws)"),
  loop: z.boolean().optional().describe("Loop the preview animation (default true)"),
  looping: z.boolean().optional().describe("Loop playback"),
  loopPosition: z.number().optional().describe("Input key a closed loop closes at, with loopPositionOverride"),
  loopPositionOverride: z.boolean().optional().describe("Close at loopPosition rather than after the last key"),
  markEdited: z.boolean().optional().describe("Value for bSplineHasBeenEdited (default true), which keeps these points when the owner's construction script reruns; false clears it"),
  matchComponentSubclasses: z.boolean().optional().describe("Also match subclasses of componentClass (default true)"),
  matchSubclasses: z.boolean().optional().describe("Match subclasses of the class filter (default true)"),
  material: z.string().optional().describe("Alias for materialPath (add_post_process_blendable). Material override (default the grid material the mesh carries) (create_blockout). Material applied at slot 0 (place_actor). One material path applied to every slot (set_component_materials). Decal material or material instance asset path (spawn_decal)"),
  materialPath: z.string().optional().describe("Material to add as a blendable (add_post_process_blendable). Material asset path (set_actor_material)"),
  materials: z.array(z.unknown()).optional().describe("Per-slot material paths; index is the slot, and a null or empty entry clears that slot's override (set_component_materials). Per-slot component material override paths; index is the slot, and a null or empty entry leaves that slot alone (spawn_skeletal_mesh_actor)"),
  max: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Box maximum corner, world space; at least min on every axis (actors_in_box). Grid upper bound (spawn_grid)"),
  maxActors: z.number().int().optional().describe("Refuse to act on more than this many actors (default 256)"),
  maxCandidates: z.number().int().optional().describe("Load at most this many candidate meshes (default 500)"),
  maxComponents: z.number().int().optional().describe("Refuse to rebuild more than this many components (default 2000, max 20000)"),
  maxCount: z.number().int().optional().describe("Refuse more placements than this (default 10000)"),
  maxDistance: z.number().optional().describe("Downward trace length (default 100000)"),
  maxInstances: z.number().int().optional().describe("Cap on instances processed in one call"),
  maxOccurrences: z.number().int().optional().describe("Cap on occurrence examples per mesh"),
  maxPasses: z.number().int().optional().describe("Rebuild passes before giving up on a stable QuadTreeResolution, 2..8 (default 4)"),
  maxRegions: z.number().int().optional().describe("Refuse to unload more than this many regions (default 8)"),
  maxResults: z.number().int().optional().describe("Rows per list (default 20, max 200); totals cover everything (audit_level_performance). Cap on result rows; full-scan totals are still reported (summarize_static_mesh_usage)"),
  maxSpawn: z.number().int().optional().describe("Refuse a plan larger than this (default 500, max 5000)"),
  meshContains: z.string().optional().describe("Only instanced meshes whose path contains this"),
  meshes: z.array(z.string()).optional().describe("StaticMesh paths to scatter; required unless rebuild is set"),
  meshFolder: z.string().optional().describe("Content folder for the generated shape meshes (default /Game/Blockout/Meshes)"),
  meshPath: z.string().optional().describe("Alias for assetPath (get_nanite_info, set_nanite_settings). The older spelling of skeletalMesh (spawn_skeletal_mesh_actor)"),
  meshPaths: z.array(z.string()).optional().describe("StaticMesh asset paths whose loaded users to rebuild and save, matched by object path, case-insensitive (at most 256)"),
  method: z.string().optional().describe("OBB (oriented, default) | AABB (axis-aligned world bounds)"),
  min: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Box minimum corner, world space (actors_in_box). Grid lower bound (spawn_grid)"),
  minWeight: z.number().optional().describe("With boneNames, keep a vertex only when its summed weight on the selected bones is at least this (0 < minWeight <= 1; default any positive weight)"),
  mobility: z.string().optional().describe("Override mobility: Movable | Stationary | Static (default: copied) (convert_lights). static | stationary | movable (set_actor_mobility, set_light_properties, spawn_light)"),
  mode: z.string().optional().describe("overlap (default): bounds intersect the box | contained: bounds lie fully inside it (actors_in_box). pin (make resident, default) | unpin (release) (load_actor_descs). instances (default, one HierarchicalInstancedStaticMeshComponent per mesh on the spline actor) | actors (StaticMeshActors) (scatter_along_spline)"),
  multi: z.boolean().optional().describe("Return overlaps and the first blocking hit, capped at 64 (default false)"),
  nameContains: z.string().optional().describe("Case-insensitive substring over the actor's internal name (delete_actors). Substring over the setting name (get_post_process_settings)"),
  nameFilter: z.string().optional().describe("Case-sensitive substring over the internal name or the label"),
  names: z.array(z.string()).optional().describe("Exact setting names to return"),
  nearPoint: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Keep vertices within radius of this point, in space; needs radius"),
  newName: z.string().optional().describe("New object name; omitted, a unique name is generated from the actor's class (rename_actor_object). New runtime partition name (rename_runtime_partition)"),
  offset: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("World-space offset added to each actor's location (batch_translate). World offset of the first copy from its source; copy i sits at i x offset (default 0, 0, 0) (duplicate_actors). Constant offset in the spline's frame: x along it, y to its right, z up (scatter_along_spline)"),
  onConflict: z.string().optional().describe("When the label or name is taken: skip (default) | error (add_component_to_actor, place_actor, spawn_decal, spawn_light, spawn_skeletal_mesh_actor, spawn_volume). When label is taken: skip (default) | error (create_blockout). When the label is taken: skip (default) | update (rewrite its spline points) | error (create_spline_actor)"),
  onlyColliding: z.boolean().optional().describe("Only colliding components contribute to the bounds (default false) (actors_in_box). Only colliding components contribute to the bounds (get_actor_bounds)"),
  onlyOverridden: z.boolean().optional().describe("Only settings whose bOverride flag is on"),
  onMiss: z.string().optional().describe("error (default, aborts the batch) | skip"),
  onMissing: z.string().optional().describe("error (default) | ignore"),
  outerConeAngle: z.number().optional().describe("Spot outer cone angle in degrees (convert_lights). Spot light outer cone angle (set_light_properties)"),
  outlierFactor: z.number().optional().describe("How many times above or below the median a texel or lightmap density must be to be an outlier (default 4)"),
  outputPath: z.string().optional().describe("File for dumpToFile; relative paths resolve under Saved/ (default Saved/UE_MCP/PerfAudit/<world>_<time>.json) (audit_level_performance). Output .fbx path (export_actor_fbx). File for dumpToFile; relative paths resolve under Saved/ (default Saved/UE_MCP/SkinnedVertices/) (get_skinned_vertices)"),
  packages: z.array(z.string()).optional().describe("External actor package paths, full (/Game/__ExternalActors__/...) or their XX/YY/NAME tail; .uasset and backslashes accepted. Unmatched ones are returned as missingPackages"),
  parentComponentName: z.string().optional().describe("Parent SceneComponent instance name; omitted selects the actor root"),
  parentLabel: z.string().optional().describe("Parent actor label; pass parentLabel or parentPath"),
  parentPath: z.string().optional().describe("Parent actor object path"),
  partitionClass: z.string().optional().describe("RuntimePartition class (default /Script/Engine.RuntimePartitionLHGrid)"),
  partitionName: z.string().optional().describe("Runtime partition name, as list_runtime_partitions reports it (add_hlod_setup, get_runtime_partition, list_hlod_setups, remove_hlod_setup, remove_runtime_partition, rename_runtime_partition, set_hlod_setup_layers, set_runtime_partition_properties). Name of the runtime partition to add (add_runtime_partition)"),
  pieInstance: z.number().int().min(0).optional().describe("Which PIE world when world is pie: 0 = server or primary, 1..N = clients"),
  playbackSpeed: z.number().optional().describe("Playback speed multiplier"),
  playing: z.boolean().optional().describe("Start (true) or stop (false) playback"),
  point: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("World point to project onto the navmesh"),
  points: z.array(z.object({ x: z.number().optional().describe("World X, with y and z"), y: z.number().optional().describe("World Y"), z: z.number().optional().describe("World Z"), location: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("World position, instead of x, y, z"), position: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("World position, instead of x, y, z"), worldLocation: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("World position, instead of x, y, z"), pointType: z.string().optional().describe("Linear | Curve (default) | Constant | CurveClamped | CurveCustomTangent"), arriveTangent: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("World arrive tangent; pass both tangents or neither"), leaveTangent: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("World leave tangent; pass both tangents or neither"), rotation: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("World rotation as {x: pitch, y: yaw, z: roll} in degrees"), scale: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Point scale"), inputKey: z.number().optional().describe("Input key; keys must strictly increase (default the point's index)") })).optional().describe("Points in world space: a bare {x, y, z} or the typed form; validated as a batch before anything is cleared"),
  pointType: z.string().optional().describe("Curve (default) | Linear | CurveClamped | Constant, for every point"),
  position: z.number().int().optional().describe("Stack index to insert at; -1 (default) appends"),
  positionJitter: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Random offset range per axis in the spline's frame, in centimetres"),
  positionPrecision: z.number().int().optional().describe("Nanite position precision"),
  projectPoint: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("World point to project onto the spline"),
  properties: z.record(z.string(), z.unknown()).optional().describe("Property name to value, applied to the new transformer instance (add_runtime_cell_transformer). Property name to value, dotted paths supported (batch_set_actor_properties). Property name -> value, as get_runtime_partition lists them (set_runtime_partition_properties). Property name to value (set_volume_properties). Property name to value applied to every spawn (spawn_actors_batch). Property name to value, applied before initialisation (spawn_transient_actor)"),
  propertyName: z.string().optional().describe("Property name, dotted paths supported (bulk_set_component_property, set_actor_property, set_component_property, set_water_body_property). Only this property, with includeProperties (get_actor_details). FPostProcessSettings property on that component (get_post_process_settings, set_fixed_exposure, set_post_process_settings)"),
  propertyNames: z.array(z.string()).optional().describe("Restrict includeValues to these properties (get_component_details). Component property names or dotted struct paths (AttachEndTo.ComponentProperty) projected under props.*, at most 32 (query_components)"),
  radius: z.number().optional().describe("Distance from nearPoint in cm, above 0; needs nearPoint (get_skinned_vertices). Positive sphere or capsule radius in cm (shape_trace)"),
  rebuild: z.boolean().optional().describe("Reuse the parameters stored by the last run of this generator; passed parameters override them"),
  recaptureSky: z.boolean().optional().describe("Recapture a SkyLight after the change"),
  recreateCollision: z.boolean().optional().describe("Recreate each match's physics state, and rebuild a SplineMeshComponent's collision copy from the current mesh even when the GUID did not change (default true)"),
  recursive: z.boolean().optional().describe("Include subfolders of candidateFolder (default true)"),
  recursiveFolder: z.boolean().optional().describe("Also take brushes in folders nested under folderPath (default true)"),
  reference: z.string().optional().describe("Alias for referenceLabel"),
  referenceLabel: z.string().optional().describe("Reference actor label; pass referenceLabel or referencePath"),
  referencePath: z.string().optional().describe("Reference actor object path"),
  regionMax: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Maximum corner of the box; pass with regionMin"),
  regionMin: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Audit only primitives and lights whose bounds meet this box; minimum corner, world space"),
  relativeLocation: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Relative location set after the attach, in the parent component or socket frame"),
  relativeRotation: z.object({ pitch: z.number(), yaw: z.number(), roll: z.number() }).optional().describe("Relative rotation set after the attach, in the parent component or socket frame"),
  relativeTo: z.string().optional().describe("Scene component on the same actor (instance name); every scene component and socket row also reports its transform in that component's space"),
  relativeTransform: z.object({ location: z.object({ x: z.number(), y: z.number(), z: z.number() }).describe("Relative location"), quaternion: z.record(z.string(), z.unknown()).describe("Relative rotation {x, y, z, w}; this is what is applied"), scale: z.object({ x: z.number(), y: z.number(), z: z.number() }).describe("Relative scale"), rotation: z.object({ pitch: z.number(), yaw: z.number(), roll: z.number() }).optional().describe("The same rotation as a rotator, for reading only") }).optional().describe("The relative transform to put back, as nudge_component's rollback records it"),
  renames: z.array(z.object({ actorPath: z.string().optional().describe("Full actor object path; wins over actorLabel"), actorLabel: z.string().optional().describe("Actor editor label"), newName: z.string().optional().describe("New object name; omitted, one is generated from the class") })).optional().describe("Batch form, at most 512; replaces actorLabel/actorPath/newName"),
  restoreOriginalLevel: z.boolean().optional().describe("Reopen the map that was open before the call (default true)"),
  roll: z.number().optional().describe("Roll in degrees (default 0) (aim_actor_at). Roll of every piece around the spline, in degrees (build_spline_meshes)"),
  rotation: z.object({ pitch: z.number(), yaw: z.number(), roll: z.number() }).optional().describe("Rotation of each new light (default pitch -90, pointing down; a point target keeps the source's) (convert_lights). World rotation; a ramp and stairs climb toward the actor's +X (create_blockout). World rotation (move_actor, place_actor, spawn_light, spawn_skeletal_mesh_actor, spawn_transient_actor, update_instance_transform). Light actor rotation (a DirectionalLight's sun angle), stored as given (set_light_properties). World rotation; the decal projects along its X axis (default pitch -90, straight down) (spawn_decal)"),
  runtimeHashClass: z.string().optional().describe("Runtime hash class: WorldPartitionRuntimeHashSet, WorldPartitionRuntimeSpatialHash, or a /Script path"),
  sampleLimit: z.number().int().optional().describe("Sample labels per group (default 5, max 25)"),
  samplesPerMesh: z.number().int().min(1).optional().describe("Instances sampled per mesh, spread evenly (default 200)"),
  save: z.boolean().optional().describe("Save only the current level after a successful clear and compile (default false) (clear_level_script). Save the level after a committed removal (default false) (remove_components_by_class). Save the packages of the matched actors and no others (default true) (resave_mesh_users)"),
  saveCurrent: z.boolean().optional().describe("Alias for saveFirst"),
  saveFirst: z.boolean().optional().describe("Save the open map and its dirty external actor packages before switching (default false)"),
  scale: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Mesh scale; the forwardAxis component scales the default spacing, the other two the cross-section (build_spline_meshes). Actor scale (move_actor, place_actor, spawn_skeletal_mesh_actor, spawn_transient_actor, update_instance_transform)"),
  scaleMax: z.number().optional().describe("Largest uniform scale (default scaleMin)"),
  scaleMin: z.number().optional().describe("Smallest uniform scale (default 1)"),
  scaleMultiplier: z.number().optional().describe("Uniform relative-scale multiplier, greater than zero"),
  seed: z.number().int().optional().describe("Random seed; the same seed and parameters place the same result (default 0)"),
  settings: z.record(z.string(), z.unknown()).optional().describe("Setting name to value; each setting's bOverride flag is enabled too (set_post_process_settings). Dotted path rooted at the world partition to value (set_world_partition_settings)"),
  setupName: z.string().optional().describe("Name of the spatially loaded HLOD setup to add (add_hlod_setup). Read this HLOD setup's partition instead of the main partition (get_runtime_partition). HLOD setup name, as list_hlod_setups reports it (remove_hlod_setup, set_hlod_setup_layers). Write this HLOD setup's partition instead of the main partition (set_runtime_partition_properties)"),
  shape: z.string().optional().describe("box | ramp | wedge | cylinder | stairs (create_blockout). sphere | box | capsule (shape_trace)"),
  sides: z.number().int().optional().describe("Cylinder: number of sides, 3 to 64 (default 16)"),
  size: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Size in centimetres along the actor's X, Y and Z (default 100, 100, 100)"),
  skeletalMesh: z.string().nullable().optional().describe("SkeletalMesh asset path, or null to clear the mesh (set_component_skeletal_mesh). SkeletalMesh asset path to spawn; null is refused here (spawn_skeletal_mesh_actor)"),
  skipIfPresent: z.boolean().optional().describe("Report an existing transformer of this class instead of adding a duplicate (default true)"),
  slotIndex: z.number().int().optional().describe("Material slot (default 0)"),
  socketName: z.string().optional().describe("Socket or bone on the resolved parent component"),
  socketNames: z.array(z.string()).optional().describe("Bone or socket names; each component that has sockets reports their component-space transforms"),
  sortOrder: z.number().int().optional().describe("Draw order among overlapping decals; higher draws on top"),
  sourceRadius: z.number().optional().describe("Point or spot light source radius"),
  space: z.enum(["component","world"]).optional().describe("Space of positions, box and nearPoint (default component)"),
  spacing: z.number().optional().describe("Length of each piece in centimetres (default the mesh length along forwardAxis times its scale)"),
  splinePoints: z.array(z.object({ x: z.number().describe("X"), y: z.number().describe("Y"), z: z.number().describe("Z") })).optional().describe("At least two positions, world space unless coordinateSpace is local"),
  stackedTranslucentCount: z.number().int().optional().describe("Overlapping translucent primitives, itself included, that make a stack (default 3)"),
  start: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Ray start"),
  startDistance: z.number().optional().describe("Fog start distance"),
  startIndex: z.number().int().optional().describe("First row; rows are sorted by label so the index is stable across calls (describe_actors). First selected vertex to return (default 0); ignored with dumpToFile (get_skinned_vertices). First row index; rows are sorted so the index is stable across calls (query_components)"),
  startOffset: z.number().optional().describe("Distance along the spline to leave empty at its start, in centimetres"),
  startTimeOffset: z.number().optional().describe("Seconds into the cache playback starts from"),
  startWithTickEnabled: z.boolean().optional().describe("Whether this placed actor starts play with tick on"),
  staticMesh: z.string().optional().describe("Mesh laid along the spline; required unless rebuild is set (build_spline_meshes). Static mesh for a StaticMeshActor (place_actor). Static mesh to place (spawn_grid)"),
  steps: z.number().int().optional().describe("Stairs: number of steps, 1 to 64 (default 8)"),
  streamingClass: z.string().optional().describe("LevelStreamingDynamic (default) | LevelStreamingAlwaysLoaded"),
  stretchToFit: z.boolean().optional().describe("Stretch the pieces so a whole number of them fills the spline exactly (default true)"),
  surfaceActorClass: z.string().optional().describe("Only accept hits on actors of this class"),
  surfaceActorLabels: z.array(z.string()).optional().describe("Only accept hits on actors with these labels"),
  surfaceOffset: z.number().optional().describe("Offset along the surface normal after the hit"),
  suspectOnly: z.boolean().optional().describe("Shorthand for where health.suspect isTrue"),
  tag: z.string().optional().describe("Actor tag (add_actor_tag, remove_actor_tag). Actor must carry this tag (batch_set_actor_properties, batch_translate, bulk_set_component_property, delete_actors, describe_actors, recreate_physics_state, remove_components_by_class, set_actor_folder_path, set_actor_hlod_layer, set_component_materials). Blockout tag the actor carries (default Blockout) (create_blockout). Blockout tag to list (default Blockout) (list_blockout). Act on every blockout actor carrying this tag (match_asset_to_blockout, replace_blockout)"),
  tagPrefix: z.string().optional().describe("Actors carrying a tag that starts with this text (case-sensitive)"),
  tags: z.array(z.string()).optional().describe("Actor tags to add (create_spline_actor). The actor's complete tag list (set_actor_tags). Actors carrying any of these actor tags (set_editor_visibility)"),
  target: z.string().optional().describe("Alias for targetLabel"),
  targetActor: z.string().optional().describe("Label of the actor to look at"),
  targetActorPath: z.string().optional().describe("Object path of the actor to look at"),
  targetLabel: z.string().optional().describe("Target actor label; pass targetLabel or targetPath"),
  targetPath: z.string().optional().describe("Target actor object path"),
  targetPoint: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("World point to look at"),
  tickInterval: z.number().optional().describe("Seconds between ticks, 0 for every frame"),
  tileSize: z.number().optional().describe("New WaterMesh TileSize in cm"),
  toleranceCm: z.number().optional().describe("How far the live location may be from expectLocation, in cm (default 1)"),
  toleranceDeg: z.number().optional().describe("How far the live rotation may be from expectRotation, in degrees (default 1)"),
  topN: z.number().int().optional().describe("Only the N most common classes"),
  toType: z.string().optional().describe("spot (default) | point | rect"),
  traceComplex: z.boolean().optional().describe("Trace per-triangle collision (default false)"),
  traceDistance: z.number().optional().describe("Maximum trace length"),
  traceHeight: z.number().optional().describe("Trace from this far above to this far below each pivot, in cm (default 100000)"),
  traces: z.array(z.object({ start: z.object({ x: z.number(), y: z.number(), z: z.number() }).describe("Ray start"), end: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Ray end; pass end or direction and distance"), direction: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Ray direction, normalised internally"), distance: z.number().optional().describe("Ray length when direction is given (default 200000)"), traceComplex: z.boolean().optional().describe("Trace per-triangle collision (default false)"), channel: z.string().optional().describe("Collision channel (default Visibility)"), ignoreActors: z.array(z.string()).optional().describe("Actor labels to skip"), multi: z.boolean().optional().describe("Return overlaps and the first blocking hit, capped at 64 (default false)") })).optional().describe("Line traces, 1 to 256, each read the way line_trace reads its parameters"),
  traceStartOffset: z.number().optional().describe("Height above each instance to begin the trace"),
  transactionLabel: z.string().optional().describe("Undo-stack entry name"),
  transform: z.object({ location: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("World location"), rotation: z.object({ pitch: z.number(), yaw: z.number(), roll: z.number() }).optional().describe("World rotation"), scale: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Actor scale") }).optional().describe("Spawn transform; location, rotation and scale given on their own win over its parts"),
  transformerClass: z.string().optional().describe("WorldPartitionRuntimeCellTransformer subclass: short name, Module.Class or /Script path"),
  transforms: z.array(z.record(z.string(), z.unknown())).optional().describe("Transforms {location, rotation?, scale?} to add"),
  translationDelta: z.object({ forwardCm: z.number().optional().describe("Along the frame's forward axis"), rightCm: z.number().optional().describe("Along the frame's right axis"), upCm: z.number().optional().describe("Along the frame's up axis") }).optional().describe("Frame-relative translation in centimetres"),
  translucentAreaM2: z.number().optional().describe("Largest bounds face, in square metres, at which a translucent primitive is an overdraw candidate (default 100)"),
  unloadedOnly: z.boolean().optional().describe("Only actors on disk that are not streamed in"),
  value: z.unknown().optional().describe("Value to write; null clears an object reference (bulk_set_component_property, set_component_property). Value to write (set_actor_property). Value to write: string, number or boolean (set_water_body_property)"),
  values: z.array(z.number()).optional().describe("Floats written from index on; one element writes one slot"),
  viewRotation: z.object({ viewFrom: z.string().describe("front | back | right | left | above | below"), direction: z.string().describe("clockwise | counterclockwise"), degrees: z.number().describe("Rotation in degrees, greater than zero") }).optional().describe("Observer-relative rotation in the selected frame; not with axisRotation"),
  volumetricFogAlbedo: z.record(z.string(), z.unknown()).optional().describe("Volumetric fog albedo {r, g, b} in 0-255"),
  volumetricFogDistance: z.number().optional().describe("Volumetric fog distance"),
  volumetricFogExtinctionScale: z.number().optional().describe("Volumetric fog extinction scale"),
  volumetricFogScatteringDistribution: z.number().optional().describe("Volumetric fog scattering distribution"),
  volumetricScatteringIntensity: z.number().optional().describe("Volumetric scattering intensity"),
  volumeType: z.string().optional().describe("Substring over the volume class name (list_volumes). Volume class, by short name or alias such as trigger, blocking, postprocess, navmesh (spawn_volume)"),
  weight: z.number().optional().describe("Blend weight (default 1)"),
  weights: z.array(z.number()).optional().describe("Relative pick weight per mesh (default equal)"),
  weldSimulatedBodies: z.boolean().optional().describe("Weld simulated bodies during attachment (default false)"),
  where: z.array(z.object({ field: z.string().describe("Dot path into the row, such as shadow.effectiveCastShadow or props.CullDistance"), op: z.string().optional().describe("eq (default) | ne | lt | lte | gt | gte | contains | notContains | startsWith | endsWith | in | notIn | exists | notExists | isNull | isNotNull | isTrue | isFalse"), value: z.unknown().optional().describe("Value the operator compares against") })).optional().describe("Predicates evaluated in the editor, at most 24"),
  whereMode: z.string().optional().describe("all (default) | any"),
  world: z.string().optional().describe("World scope: editor (default) | pie (actors_in_box, aim_actor_at, attach_component, audit_instance_ground_contact, audit_level_performance, bulk_line_trace, count_actors_by_class, describe_actors, destroy_transient_actor, get_actor_bounds, get_actor_details, get_actors_by_class, get_actors_by_component_class, get_component_details, get_relative_transform, get_runtime_virtual_texture_summary, get_skinned_vertices, get_spline_info, get_world_outliner, line_trace, list_transient_actors, move_actor, nav_project_point, nudge_component, place_actor, query_components, recreate_physics_state, rerun_construction_scripts, restore_component_relative_transform, set_actor_property, set_component_property, set_component_skeletal_mesh, set_fog_properties, shape_trace, snap_actor_to_floor, spawn_decal, spawn_transient_actor, summarize_static_mesh_usage, test_component_overlap). editor (default) | pie | a world object path such as a Blueprint editor preview world (/Engine/Transient.World_N); with world omitted, an actorPath in another world reads that world (get_component_tree). World scope: auto (default, PIE when running) | editor | pie (read_actor_motion)"),
  worldSpace: z.boolean().optional().describe("Treat transforms as world space (default true)"),
  worstCount: z.number().int().min(0).optional().describe("Deepest instances listed per mesh (default 3)"),
  yawJitter: z.number().optional().describe("Random yaw range in degrees, either way"),
  yawOffset: z.number().optional().describe("Extra yaw in degrees on top of the blockout's rotation (default the best match's, else 0)"),
  zoneExtent: z.unknown().optional().describe("New WaterZone ZoneExtent in cm, {x, y} or [x, y]"),
};

/** Declare an action for a spec'd bridge method: effect, summary, method. */
export const specBp = makeSpecBp(handlerSpecs);
