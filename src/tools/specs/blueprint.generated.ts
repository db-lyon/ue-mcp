// @session independent: Generated parameter declarations from the recorded C++ specs; data only, with no editor state.
// GENERATED FILE - do not edit.
//
// Written by scripts/generate-handler-specs.mjs from tests/golden/handler-specs.json,
// which is recorded from the parameter specs the C++ handlers register with
// (npm run specs:record). To change a parameter, change its RegisterHandler
// spec, re-record, and regenerate (#1057).
import { z } from "zod";
import { makeSpecBp, type HandlerSpecs } from "../../surface/handler-spec.js";

/** The recorded contract of every spec'd blueprint handler. */
export const handlerSpecs: HandlerSpecs = {
  "add_blueprint_interface": {
    "category": "blueprint",
    "params": [
      {
        "name": "blueprintPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path"
      },
      {
        "name": "interfacePath",
        "type": "string",
        "required": true,
        "description": "Interface class path"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "add_component": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "componentClass",
        "type": "string",
        "required": true,
        "description": "Component class: a short name such as ChildActorComponent, or a full path"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Name of the new component (default: componentClass)"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "skip (default) reports the existing entry; error refuses"
      },
      {
        "name": "parentComponent",
        "type": "string",
        "required": false,
        "description": "SCS parent component for the hierarchy"
      },
      {
        "name": "parentSocket",
        "type": "string",
        "required": false,
        "description": "Bone or socket on parentComponent to attach to (the details panel's Parent Socket)"
      },
      {
        "name": "childActorClass",
        "type": "string",
        "required": false,
        "description": "ChildActorClass for an added ChildActorComponent: a Blueprint path with or without _C, or a C++ class"
      },
      {
        "name": "asRoot",
        "type": "boolean",
        "required": false,
        "description": "Make this scene component the Blueprint's root: it replaces DefaultSceneRoot, whose children move under it, or takes the current root as its child. Applies to an existing component of this name too. Not combinable with parentComponent or parentSocket"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "add_custom_event": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "eventName",
        "type": "string",
        "required": true,
        "description": "Custom event name"
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph name or the selector list_graphs reports (default EventGraph)"
      },
      {
        "name": "parameters",
        "type": "array",
        "required": false,
        "description": "Typed signature parameters [{name, type}]; type takes the add_variable vocabulary, containers included",
        "items": "object"
      },
      {
        "name": "netMode",
        "type": "string",
        "required": false,
        "description": "none (default), multicast, server or client"
      },
      {
        "name": "reliable",
        "type": "boolean",
        "required": false,
        "description": "Send the replicated event reliably (default true; ignored when netMode is none)"
      },
      {
        "name": "callInEditor",
        "type": "boolean",
        "required": false,
        "description": "Expose a details-panel button that runs it on a selected instance"
      },
      {
        "name": "posX",
        "type": "number",
        "required": false,
        "description": "Node X position in the graph"
      },
      {
        "name": "posY",
        "type": "number",
        "required": false,
        "description": "Node Y position in the graph"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "add_event_dispatcher": {
    "category": "blueprint",
    "params": [
      {
        "name": "blueprintPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path"
      },
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Dispatcher name"
      },
      {
        "name": "parameters",
        "type": "array",
        "required": false,
        "description": "Typed signature parameters [{name, type}]; type takes the add_variable vocabulary, containers included",
        "items": "object"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "add_function_parameter": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "functionName",
        "type": "string",
        "required": true,
        "description": "Function name"
      },
      {
        "name": "parameterName",
        "type": "string",
        "required": true,
        "description": "Parameter name"
      },
      {
        "name": "parameterType",
        "type": "string",
        "required": false,
        "description": "Parameter type in the add_variable vocabulary, containers included (default float)"
      },
      {
        "name": "isOutput",
        "type": "boolean",
        "required": false,
        "description": "An output parameter rather than an input (default false)"
      },
      {
        "name": "isReference",
        "type": "boolean",
        "required": false,
        "description": "Pass by reference (default false)"
      },
      {
        "name": "isConst",
        "type": "boolean",
        "required": false,
        "description": "Const parameter (default false)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "add_local_variable": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "functionName",
        "type": "string",
        "required": true,
        "description": "Function name"
      },
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Variable name"
      },
      {
        "name": "varType",
        "type": "string",
        "required": false,
        "description": "Variable type: bool, int, float, string, name, text, byte, vector, rotator, transform, object:/Script/Module.Class, struct:/Game/Path, enum:/Game/Path.Enum, or a container over any of those (Type[], set<Type>, map<Key,Value>)",
        "aliases": [
          "type"
        ]
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "add_node": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph name or the selector list_graphs reports (default EventGraph)"
      },
      {
        "name": "nodeClass",
        "type": "string",
        "required": true,
        "description": "Node class or short alias such as CallFunction, CallParent or CustomEvent"
      },
      {
        "name": "nodeParams",
        "type": "object",
        "required": false,
        "description": "Node-specific settings, such as functionName and className for a CallFunction node"
      },
      {
        "name": "deferCompile",
        "type": "boolean",
        "required": false,
        "description": "Skip this write's compile (default false) so a sequence of node writes compiles once, with blueprint(compile), at the end"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "add_timeline_track": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "timelineName",
        "type": "string",
        "required": true,
        "description": "Timeline name"
      },
      {
        "name": "trackName",
        "type": "string",
        "required": true,
        "description": "Track name within the timeline"
      },
      {
        "name": "trackType",
        "type": "string",
        "required": false,
        "description": "float (default), vector, color or event"
      },
      {
        "name": "keyframes",
        "type": "array",
        "required": false,
        "description": "[{time, value}]: value is a number for float and event, {x,y,z} for vector, {r,g,b,a} for color",
        "items": "object"
      },
      {
        "name": "curveAssetPath",
        "type": "string",
        "required": false,
        "description": "Existing curve asset to bind instead of keyframes: CurveFloat for float and event, CurveVector for vector, CurveLinearColor for color"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "add_variable": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Variable name"
      },
      {
        "name": "varType",
        "type": "string",
        "required": false,
        "description": "Variable type: bool, int, float, string, name, text, byte, vector, rotator, transform, object:/Script/Module.Class, struct:/Game/Path, enum:/Game/Path.Enum, or a container over any of those (Type[], set<Type>, map<Key,Value>)",
        "aliases": [
          "type"
        ]
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "skip (default) reports the existing entry; error refuses"
      },
      {
        "name": "category",
        "type": "string",
        "required": false,
        "description": "Category shown in My Blueprint and the details panel"
      },
      {
        "name": "tooltip",
        "type": "string",
        "required": false,
        "description": "Tooltip"
      },
      {
        "name": "instanceEditable",
        "type": "boolean",
        "required": false,
        "description": "true: EditAnywhere; false: EditDefaultsOnly. Omitted leaves the editor default"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "audit_blueprint_dead_code": {
    "category": "blueprint",
    "params": [
      {
        "name": "directory",
        "type": "string",
        "required": false,
        "description": "Content path to search under (default /Game)"
      },
      {
        "name": "assetPaths",
        "type": "array",
        "required": false,
        "description": "Blueprint asset paths; a World path resolves to its level script",
        "items": "string"
      },
      {
        "name": "recursive",
        "type": "boolean",
        "required": false,
        "description": "Include subfolders of directory (default true)"
      },
      {
        "name": "includeLevelScripts",
        "type": "boolean",
        "required": false,
        "description": "Also sweep the level script Blueprint of every map under the directory, at a full map load each (default false)"
      },
      {
        "name": "scanReferencers",
        "type": "boolean",
        "required": false,
        "description": "Also scan every Blueprint package that depends on an audited one for references (default true)"
      },
      {
        "name": "maxBlueprints",
        "type": "integer",
        "required": false,
        "description": "Cap on Blueprints loaded (default 2000)"
      },
      {
        "name": "maxSamples",
        "type": "integer",
        "required": false,
        "description": "Samples listed per finding kind per Blueprint (default 20, max 500); counts stay complete"
      },
      {
        "name": "limit",
        "type": "integer",
        "required": false,
        "description": "Rows to return (default 200, max 5000)"
      },
      {
        "name": "dumpToFile",
        "type": "boolean",
        "required": false,
        "description": "Write the whole result to a JSON file instead of returning it inline"
      },
      {
        "name": "outputPath",
        "type": "string",
        "required": false,
        "description": "Absolute or Saved-relative JSON path for the dump"
      }
    ]
  },
  "auto_layout_graph": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph name or the selector list_graphs reports (default EventGraph)"
      },
      {
        "name": "columnGap",
        "type": "integer",
        "required": false,
        "description": "Horizontal spacing between columns (default 360)"
      },
      {
        "name": "rowGap",
        "type": "integer",
        "required": false,
        "description": "Vertical spacing between rows (default 200)"
      },
      {
        "name": "previousPositionsLimit",
        "type": "integer",
        "required": false,
        "description": "Capture each node's pre-layout coordinates only when the graph has at most this many nodes (default 200)"
      },
      {
        "name": "capturePreviousPositions",
        "type": "boolean",
        "required": false,
        "description": "Capture previousPositions regardless of previousPositionsLimit (default false)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "cleanup_graph": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph to clean (default: every graph)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "compare_class_defaults": {
    "category": "blueprint",
    "params": [
      {
        "name": "className",
        "type": "string",
        "required": true,
        "description": "First class: native name or path, Blueprint asset path or generated class path"
      },
      {
        "name": "otherClassName",
        "type": "string",
        "required": true,
        "description": "Second class, compared against the first"
      },
      {
        "name": "propertyNames",
        "type": "array",
        "required": false,
        "description": "Only these top-level properties (case-insensitive)",
        "items": "string"
      },
      {
        "name": "propertyFilter",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring over the property path"
      },
      {
        "name": "category",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring over the property's Category metadata"
      },
      {
        "name": "includeTransient",
        "type": "boolean",
        "required": false,
        "description": "Also compare transient properties (default false)"
      },
      {
        "name": "subobjectDepth",
        "type": "integer",
        "required": false,
        "description": "Compare default subobjects (components) field by field to this depth, 0-3 (default 1); 0 compares them whole"
      }
    ]
  },
  "compile_blueprint": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "compile_blueprints": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPaths",
        "type": "array",
        "required": true,
        "description": "Blueprint asset paths to compile",
        "items": "string"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Persist on success (default true)",
        "default": true
      }
    ]
  },
  "connect_pins": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph name or the selector list_graphs reports (default EventGraph)"
      },
      {
        "name": "graphSelector",
        "type": "string",
        "required": false,
        "description": "The exact selector list_graphs reports, which separates two graphs sharing a name. Wins over graphName"
      },
      {
        "name": "sourceNodeId",
        "type": "string",
        "required": true,
        "description": "Source node GUID, as get_connections and find_nodes report it, or its title",
        "aliases": [
          "sourceNode"
        ]
      },
      {
        "name": "sourcePin",
        "type": "string",
        "required": true,
        "description": "Source pin name",
        "aliases": [
          "sourcePinName"
        ]
      },
      {
        "name": "targetNodeId",
        "type": "string",
        "required": true,
        "description": "Target node GUID, as get_connections and find_nodes report it, or its title",
        "aliases": [
          "targetNode"
        ]
      },
      {
        "name": "targetPin",
        "type": "string",
        "required": true,
        "description": "Target pin name",
        "aliases": [
          "targetPinName"
        ]
      },
      {
        "name": "breakExistingSource",
        "type": "boolean",
        "required": false,
        "description": "Break every existing link on the source pin first"
      },
      {
        "name": "breakExistingTarget",
        "type": "boolean",
        "required": false,
        "description": "Break every existing link on the target pin first"
      },
      {
        "name": "deferCompile",
        "type": "boolean",
        "required": false,
        "description": "Skip this write's compile (default false) so a sequence of node writes compiles once, with blueprint(compile), at the end"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "connect_pins_batch": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph name or the selector list_graphs reports (default EventGraph)"
      },
      {
        "name": "connections",
        "type": "array",
        "required": true,
        "description": "[{sourceNode, sourcePin, targetNode, targetPin}]",
        "items": "object"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "create_blueprint": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": false,
        "description": "Full destination, e.g. /Game/Blueprints/BP_Example. A .uasset suffix, an object suffix and backslashes are normalized away",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "name",
        "type": "string",
        "required": false,
        "description": "Asset name; with packagePath, the same destination as assetPath"
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Destination folder, used with name"
      },
      {
        "name": "parentClass",
        "type": "string",
        "required": false,
        "description": "Parent class: short name or full path (default Actor)"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "skip (default) reports the existing entry; error refuses"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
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
            "name",
            "packagePath"
          ]
        ]
      }
    ]
  },
  "create_blueprint_interface": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Full destination of the new Blueprint Interface",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "skip (default) reports the existing entry; error refuses"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ],
    "contractExempt": "Creates and saves an interface at the contract path; nothing it reads fails first"
  },
  "create_function": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "functionName",
        "type": "string",
        "required": true,
        "description": "Function name"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "skip (default) reports the existing entry; error refuses"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "create_macro": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "macroName",
        "type": "string",
        "required": true,
        "description": "Macro graph name"
      },
      {
        "name": "inputs",
        "type": "array",
        "required": false,
        "description": "Input parameters [{name, type}]",
        "items": "object"
      },
      {
        "name": "outputs",
        "type": "array",
        "required": false,
        "description": "Output parameters [{name, type}]",
        "items": "object"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "skip (default) reports the existing entry; error refuses"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "delete_function": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "functionName",
        "type": "string",
        "required": true,
        "description": "Function name"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "delete_graph": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph name or the selector list_graphs reports (default EventGraph)"
      },
      {
        "name": "graphSelector",
        "type": "string",
        "required": false,
        "description": "The exact selector list_graphs reports, which separates two graphs sharing a name. Wins over graphName"
      },
      {
        "name": "force",
        "type": "boolean",
        "required": false,
        "description": "Remove a graph still owned by a live node, or an event graph; both are refused without it"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "delete_macro": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "macroName",
        "type": "string",
        "required": true,
        "description": "Macro graph name"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "delete_node": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph name or the selector list_graphs reports (default EventGraph)"
      },
      {
        "name": "graphSelector",
        "type": "string",
        "required": false,
        "description": "The exact selector list_graphs reports, which separates two graphs sharing a name. Wins over graphName"
      },
      {
        "name": "nodeId",
        "type": "string",
        "required": true,
        "description": "Node GUID, as get_connections and find_nodes report it, or the node name",
        "aliases": [
          "nodeName"
        ]
      },
      {
        "name": "deferCompile",
        "type": "boolean",
        "required": false,
        "description": "Skip this write's compile (default false) so a sequence of node writes compiles once, with blueprint(compile), at the end"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "delete_variable": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Variable name"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "diff_blueprint": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Base Blueprint (A)",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "otherPath",
        "type": "string",
        "required": false,
        "description": "Blueprint to compare against (B). Give this or against"
      },
      {
        "name": "against",
        "type": "string",
        "required": false,
        "description": "An earlier state of assetPath to diff from, with assetPath as it is now as the other side: checkpoint:<id> (an editor(checkpoint) id, resolved by the server), revision:<rev>, or a bare id, tried as a checkpoint and then as a source control revision. A revision is the provider's id, a unique prefix of 7 or more characters of it, its number, or head. Give this or otherPath"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "otherPath"
          ],
          [
            "against"
          ]
        ]
      }
    ]
  },
  "disconnect_pins": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph name or the selector list_graphs reports (default EventGraph)"
      },
      {
        "name": "graphSelector",
        "type": "string",
        "required": false,
        "description": "The exact selector list_graphs reports, which separates two graphs sharing a name. Wins over graphName"
      },
      {
        "name": "nodeId",
        "type": "string",
        "required": true,
        "description": "Node GUID, as get_connections and find_nodes report it, or the node name",
        "aliases": [
          "nodeName"
        ]
      },
      {
        "name": "pinName",
        "type": "string",
        "required": true,
        "description": "The pin whose links are broken"
      },
      {
        "name": "linkedNodeId",
        "type": "string",
        "required": false,
        "description": "Break only links to this node (GUID or name). Omit to break every link on the pin"
      },
      {
        "name": "linkedPinName",
        "type": "string",
        "required": false,
        "description": "With linkedNodeId, break only the link to this pin"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "duplicate_blueprint": {
    "category": "blueprint",
    "params": [
      {
        "name": "sourcePath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset to duplicate"
      },
      {
        "name": "destinationPath",
        "type": "string",
        "required": true,
        "description": "Full destination asset path"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "edit_graph_parameters": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "op",
        "type": "string",
        "required": true,
        "description": "add, remove, rename, set_type, set_default or reorder"
      },
      {
        "name": "functionName",
        "type": "string",
        "required": false,
        "description": "Function, macro or dispatcher signature to edit; name exactly one of functionName and eventName"
      },
      {
        "name": "eventName",
        "type": "string",
        "required": false,
        "description": "Custom event to edit"
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Narrows an eventName search to one graph"
      },
      {
        "name": "isOutput",
        "type": "boolean",
        "required": false,
        "description": "Edit the return side (default false)"
      },
      {
        "name": "parameterName",
        "type": "string",
        "required": false,
        "description": "Parameter to act on"
      },
      {
        "name": "parameterType",
        "type": "string",
        "required": false,
        "description": "Type in the add_variable vocabulary, for add and set_type"
      },
      {
        "name": "newName",
        "type": "string",
        "required": false,
        "description": "New name, for rename"
      },
      {
        "name": "defaultValue",
        "type": "any",
        "required": false,
        "description": "Default value as Unreal export text; an empty string clears it"
      },
      {
        "name": "order",
        "type": "array",
        "required": false,
        "description": "The COMPLETE desired order, never a partial list"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "edit_local_variable": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "functionName",
        "type": "string",
        "required": true,
        "description": "Function name"
      },
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Variable name"
      },
      {
        "name": "op",
        "type": "string",
        "required": true,
        "description": "rename, remove, set_type or set_default"
      },
      {
        "name": "newName",
        "type": "string",
        "required": false,
        "description": "New name, for rename"
      },
      {
        "name": "varType",
        "type": "string",
        "required": false,
        "description": "Variable type: bool, int, float, string, name, text, byte, vector, rotator, transform, object:/Script/Module.Class, struct:/Game/Path, enum:/Game/Path.Enum, or a container over any of those (Type[], set<Type>, map<Key,Value>)",
        "aliases": [
          "type"
        ]
      },
      {
        "name": "defaultValue",
        "type": "any",
        "required": false,
        "description": "Default value as Unreal export text; an empty string clears it"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "edit_struct_metadata": {
    "category": "blueprint",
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
        "name": "tooltip",
        "type": "string",
        "required": false,
        "description": "Tooltip"
      },
      {
        "name": "fields",
        "type": "array",
        "required": false,
        "description": "[{fieldName or fieldGuid, tooltip?, editableOnInstance?, saveGame?, multiLineText?, widget3D?, metadata?}]",
        "items": "object"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "export_blueprint_batch": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPaths",
        "type": "array",
        "required": false,
        "description": "Blueprint asset paths; a World path resolves to its level script",
        "items": "string"
      },
      {
        "name": "directory",
        "type": "string",
        "required": false,
        "description": "Content path to search under (default /Game)"
      },
      {
        "name": "recursive",
        "type": "boolean",
        "required": false,
        "description": "Include subfolders of directory (default true)"
      },
      {
        "name": "parentClass",
        "type": "string",
        "required": false,
        "description": "Only Blueprints deriving from this class"
      },
      {
        "name": "includeLevelScripts",
        "type": "boolean",
        "required": false,
        "description": "Also sweep the level script Blueprint of every map under the directory, at a full map load each (default false)"
      },
      {
        "name": "outputDir",
        "type": "string",
        "required": false,
        "description": "Absolute directory, or one relative to Saved/ (default Saved/UE_MCP/BlueprintExport)"
      },
      {
        "name": "maxAssets",
        "type": "integer",
        "required": false,
        "description": "Cap on Blueprints exported (default 200, max 5000)"
      },
      {
        "name": "includeT3D",
        "type": "boolean",
        "required": false,
        "description": "Also write one T3D file per graph (default false)"
      }
    ]
  },
  "export_nodes_t3d": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph name or the selector list_graphs reports (default EventGraph)"
      },
      {
        "name": "nodeIds",
        "type": "array",
        "required": false,
        "description": "Node GUIDs or names to export (omit for the whole graph)",
        "items": "string"
      },
      {
        "name": "against",
        "type": "string",
        "required": false,
        "description": "Export the graph as it was in an earlier state of assetPath instead of as it is now, read as blueprint(diff) reads it: checkpoint:<id> (an editor(checkpoint) id, resolved by the server), revision:<rev>, or a bare id, tried as a checkpoint and then as a source control revision. A revision is the provider's id, a unique prefix of 7 or more characters of it, its number, or head"
      }
    ]
  },
  "flush_blueprint_component_templates": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "flush_inheritable_component_handler": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "focus_blueprint_node": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph name or the selector list_graphs reports; narrows a node name. Default: every graph"
      },
      {
        "name": "graphSelector",
        "type": "string",
        "required": false,
        "description": "The exact selector list_graphs reports, which separates two graphs sharing a name. Wins over graphName"
      },
      {
        "name": "nodeId",
        "type": "string",
        "required": true,
        "description": "Node GUID, as get_connections and find_nodes report it, or the node name",
        "aliases": [
          "nodeName"
        ]
      }
    ],
    "contractExempt": "Opens the Blueprint editor and moves editor focus"
  },
  "get_blueprint_component_property": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "componentName",
        "type": "string",
        "required": true,
        "description": "SCS or inherited component name"
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": true,
        "description": "Property name"
      }
    ]
  },
  "get_blueprint_connections": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph name or the selector list_graphs reports (default EventGraph)"
      },
      {
        "name": "graphSelector",
        "type": "string",
        "required": false,
        "description": "The exact selector list_graphs reports, which separates two graphs sharing a name. Wins over graphName"
      },
      {
        "name": "nodeId",
        "type": "string",
        "required": false,
        "description": "Report only the edges into and out of this node (GUID or name)"
      },
      {
        "name": "kind",
        "type": "string",
        "required": false,
        "description": "exec, data or all (default all)"
      },
      {
        "name": "includeNestedGraphs",
        "type": "boolean",
        "required": false,
        "description": "Also walk collapsed and nested graphs (default true)"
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
        "description": "Rows to return on this page (default 200, max 1000)"
      }
    ]
  },
  "get_blueprint_dependencies": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "reverse",
        "type": "boolean",
        "required": false,
        "description": "true reports the referencers of this asset instead"
      }
    ]
  },
  "get_blueprint_execution_flow": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph name or the selector list_graphs reports (default EventGraph)"
      },
      {
        "name": "entryPoint",
        "type": "string",
        "required": false,
        "description": "Event or function name to start the exec-flow trace from"
      }
    ]
  },
  "get_blueprint_variable_default": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Variable name, or a dotted path such as CharacterMovement.MaxWalkSpeed into the CDO's structs and subobjects"
      },
      {
        "name": "includeChildren",
        "type": "boolean",
        "required": false,
        "description": "Also read the same path off every Blueprint subclass, loading them, with overridden against each one's parent (default false)"
      }
    ]
  },
  "get_blueprint_variable_metadata": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Variable name"
      },
      {
        "name": "functionName",
        "type": "string",
        "required": false,
        "description": "The function owning a local variable; omit for a member variable"
      }
    ]
  },
  "get_cdo_properties": {
    "category": "blueprint",
    "params": [
      {
        "name": "className",
        "type": "string",
        "required": true,
        "description": "C++ class name or path, or a Blueprint asset path (reads its generated class)",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "propertyNames",
        "type": "array",
        "required": false,
        "description": "Property names to read (omit for all)",
        "items": "string"
      }
    ]
  },
  "get_component_collision": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint path, or a native class (/Script/MyGame.MyCharacter or MyCharacter)",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "componentName",
        "type": "string",
        "required": true,
        "description": "Component whose effective collision to read"
      },
      {
        "name": "channel",
        "type": "string",
        "required": false,
        "description": "Narrow the answer to one collision channel: its configured name, the C++ enumerator, or the container index"
      },
      {
        "name": "includeAllChannels",
        "type": "boolean",
        "required": false,
        "description": "Include the unused GameTraceChannel slots (default false)"
      }
    ]
  },
  "import_nodes_t3d": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph name or the selector list_graphs reports (default EventGraph)"
      },
      {
        "name": "t3d",
        "type": "string",
        "required": true,
        "description": "T3D blob from export_nodes_t3d, or copied from the Blueprint graph editor",
        "aliases": [
          "text"
        ]
      },
      {
        "name": "posX",
        "type": "number",
        "required": false,
        "description": "Re-center pasted nodes around this X (with posY)"
      },
      {
        "name": "posY",
        "type": "number",
        "required": false,
        "description": "Re-center pasted nodes around this Y (with posX)"
      },
      {
        "name": "timelineTemplates",
        "type": "array",
        "required": false,
        "description": "Timeline templates a delete_node rollback carries: each is rebuilt for its pasted Timeline node, tracks and curve keys included, under its old name when that is free",
        "items": "object"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "list_blueprint_functions": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "includeInherited",
        "type": "boolean",
        "required": false,
        "description": "Append overridable parent and interface functions this Blueprint has not implemented (default false)"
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
        "description": "Rows to return on this page (default 200, max 2000)"
      }
    ]
  },
  "list_blueprint_graphs": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      }
    ]
  },
  "list_blueprint_interfaces": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "blueprintPath"
        ]
      }
    ]
  },
  "list_blueprint_variables": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "includeValues",
        "type": "boolean",
        "required": false,
        "description": "Also resolve each variable's default off the generated-class CDO, and report whether the package holds unsaved changes (default false)"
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
        "description": "Rows to return on this page (default 200, max 2000)"
      }
    ]
  },
  "list_event_dispatchers": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "blueprintPath"
        ]
      }
    ]
  },
  "list_graph_parameters": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "functionName",
        "type": "string",
        "required": false,
        "description": "Function, macro or dispatcher signature to read; name exactly one of functionName and eventName"
      },
      {
        "name": "eventName",
        "type": "string",
        "required": false,
        "description": "Custom event to read"
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Narrows an eventName search to one graph"
      }
    ]
  },
  "list_local_variables": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "functionName",
        "type": "string",
        "required": true,
        "description": "Function name"
      }
    ]
  },
  "list_node_types": {
    "category": "blueprint",
    "params": [
      {
        "name": "category",
        "type": "string",
        "required": false,
        "description": "Node category: utilities (default), math, string, gameplay, actor and so on"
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
        "description": "Rows to return on this page (default 100, max 1000)"
      }
    ]
  },
  "list_overridable_functions": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      }
    ]
  },
  "list_subclasses": {
    "category": "blueprint",
    "params": [
      {
        "name": "className",
        "type": "string",
        "required": true,
        "description": "Base class: a native name or path such as Character, or a Blueprint asset path"
      },
      {
        "name": "directory",
        "type": "string",
        "required": false,
        "description": "Only report Blueprints under this content path (default /Game; / for every mount). Parent chains are still followed outside it"
      },
      {
        "name": "includeTransitive",
        "type": "boolean",
        "required": false,
        "description": "Include indirect subclasses (default true); false lists direct children only"
      },
      {
        "name": "limit",
        "type": "integer",
        "required": false,
        "description": "Rows to return (default 2000, max 20000); count stays complete"
      }
    ]
  },
  "override_function": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "functionName",
        "type": "string",
        "required": true,
        "description": "Function name"
      },
      {
        "name": "source",
        "type": "string",
        "required": false,
        "description": "Advisory hint for where the function comes from: auto (default), interface or parent. Echoed back"
      },
      {
        "name": "preferFunction",
        "type": "boolean",
        "required": false,
        "description": "Force the function-graph form even when the function could be placed as an override event"
      },
      {
        "name": "interfacePath",
        "type": "string",
        "required": false,
        "description": "Implement this interface first when it is not present"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "preflight_dsl_write": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "dsl",
        "type": "string",
        "required": false,
        "description": "The document a Write would send"
      },
      {
        "name": "edits",
        "type": "array",
        "required": false,
        "description": "The replacements an Edit would send: [{oldString, newString}]",
        "items": "object"
      },
      {
        "name": "scope",
        "type": "string",
        "required": false,
        "description": "The Write or Edit scope: empty for every event and function graph, GraphName, or GraphName/EntryName"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "dsl"
          ],
          [
            "edits"
          ]
        ]
      }
    ]
  },
  "read_blueprint": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "includeComponentProperties",
        "type": "boolean",
        "required": false,
        "description": "Dump UPROPERTY name, type and value per component template (default false)"
      }
    ]
  },
  "read_blueprint_graph": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph name or the selector list_graphs reports (default EventGraph)"
      },
      {
        "name": "transitionGuid",
        "type": "string",
        "required": false,
        "description": "AnimBP: read this transition's rule graph, by the guid read_state_machine and add_transition report. Wins over graphName"
      },
      {
        "name": "fromState",
        "type": "string",
        "required": false,
        "description": "AnimBP: with toState, read the rule graph of the transition between these states; refused when more than one matches"
      },
      {
        "name": "toState",
        "type": "string",
        "required": false,
        "description": "AnimBP: the transition's destination state, with fromState"
      },
      {
        "name": "stateMachineName",
        "type": "string",
        "required": false,
        "description": "AnimBP: narrow fromState and toState to one state machine"
      },
      {
        "name": "includeLinks",
        "type": "boolean",
        "required": false,
        "description": "List what each pin is wired to, as {nodeId, pin} (default false)"
      },
      {
        "name": "offset",
        "type": "integer",
        "required": false,
        "description": "Row offset into the (filtered) node list"
      },
      {
        "name": "limit",
        "type": "integer",
        "required": false,
        "description": "Nodes to return; omit for a safe default page, or dump the whole graph with dumpToFile"
      },
      {
        "name": "includePins",
        "type": "boolean",
        "required": false,
        "description": "Include pins (default true)"
      },
      {
        "name": "includeDefaults",
        "type": "boolean",
        "required": false,
        "description": "Include pin default values (default true)"
      },
      {
        "name": "includeComments",
        "type": "boolean",
        "required": false,
        "description": "Include node comments (default true)"
      },
      {
        "name": "dumpToFile",
        "type": "boolean",
        "required": false,
        "description": "Write the whole result to a JSON file instead of returning it inline"
      },
      {
        "name": "outputPath",
        "type": "string",
        "required": false,
        "description": "Absolute or Saved-relative JSON path for the dump"
      },
      {
        "name": "titleFilter",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring match on node title"
      },
      {
        "name": "classFilter",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring match on node class name"
      }
    ]
  },
  "read_blueprint_graph_summary": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph name or the selector list_graphs reports (default EventGraph)"
      },
      {
        "name": "titleFilter",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring match on node title"
      },
      {
        "name": "classFilter",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring match on node class name"
      }
    ]
  },
  "read_component_properties": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "componentName",
        "type": "string",
        "required": true,
        "description": "SCS or inherited component name"
      }
    ]
  },
  "read_node_property": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph name or the selector list_graphs reports (default EventGraph)"
      },
      {
        "name": "nodeId",
        "type": "string",
        "required": true,
        "description": "Node GUID, as get_connections and find_nodes report it, or the node name",
        "aliases": [
          "nodeName"
        ]
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": true,
        "description": "Pin or reflected node property name",
        "aliases": [
          "pinName"
        ]
      }
    ]
  },
  "read_timeline": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "timelineName",
        "type": "string",
        "required": false,
        "description": "Timeline to read; omit for every timeline in the Blueprint"
      },
      {
        "name": "includeKeys",
        "type": "boolean",
        "required": false,
        "description": "Return each track's keys (default true); false returns key counts only",
        "default": true
      }
    ]
  },
  "read_user_defined_enum": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "UserDefinedEnum asset path",
        "aliases": [
          "path"
        ]
      }
    ]
  },
  "read_user_defined_struct": {
    "category": "blueprint",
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
  "recombine_pin": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph name or the selector list_graphs reports (default EventGraph)"
      },
      {
        "name": "graphSelector",
        "type": "string",
        "required": false,
        "description": "The exact selector list_graphs reports, which separates two graphs sharing a name. Wins over graphName"
      },
      {
        "name": "nodeId",
        "type": "string",
        "required": true,
        "description": "Node GUID, as get_connections and find_nodes report it, or the node name",
        "aliases": [
          "nodeName"
        ]
      },
      {
        "name": "pinName",
        "type": "string",
        "required": true,
        "description": "The split struct pin, or any of its sub-pins (ReturnValue_X)"
      },
      {
        "name": "deferCompile",
        "type": "boolean",
        "required": false,
        "description": "Skip this write's compile (default false) so a sequence of node writes compiles once, with blueprint(compile), at the end"
      }
    ]
  },
  "refresh_node": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph name or the selector list_graphs reports (default EventGraph)"
      },
      {
        "name": "graphSelector",
        "type": "string",
        "required": false,
        "description": "The exact selector list_graphs reports, which separates two graphs sharing a name. Wins over graphName"
      },
      {
        "name": "nodeId",
        "type": "string",
        "required": true,
        "description": "Node GUID, as get_connections and find_nodes report it, or the node name",
        "aliases": [
          "nodeName"
        ]
      },
      {
        "name": "breakOrphanedPins",
        "type": "boolean",
        "required": false,
        "description": "Also break the links holding orphaned pins alive, which removes those pins"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "remove_blueprint_interface": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "blueprintPath"
        ]
      },
      {
        "name": "interfacePath",
        "type": "string",
        "required": true,
        "description": "Interface class path, as list_interfaces reports it"
      },
      {
        "name": "preserveFunctions",
        "type": "boolean",
        "required": false,
        "description": "Keep the implementations as ordinary Blueprint functions (default false)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "remove_component": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "componentName",
        "type": "string",
        "required": true,
        "description": "SCS or inherited component name"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "remove_event_dispatcher": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "blueprintPath"
        ]
      },
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Dispatcher name"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "remove_timeline": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "timelineName",
        "type": "string",
        "required": true,
        "description": "Timeline name, as add_timeline_track and the Timeline node show it"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "rename_blueprint_variable": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "oldName",
        "type": "string",
        "required": true,
        "description": "Current name"
      },
      {
        "name": "newName",
        "type": "string",
        "required": true,
        "description": "New name"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "rename_function": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "oldName",
        "type": "string",
        "required": true,
        "description": "Current name"
      },
      {
        "name": "newName",
        "type": "string",
        "required": true,
        "description": "New name"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "reorder_enum_values": {
    "category": "blueprint",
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
        "name": "order",
        "type": "array",
        "required": true,
        "description": "The COMPLETE desired order, never a partial list"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "reorder_struct_fields": {
    "category": "blueprint",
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
        "name": "order",
        "type": "array",
        "required": true,
        "description": "The COMPLETE desired order, never a partial list"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "reparent_blueprint": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "parentClass",
        "type": "string",
        "required": true,
        "description": "New parent class: short name or full path"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "reparent_component": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "componentName",
        "type": "string",
        "required": true,
        "description": "SCS or inherited component name"
      },
      {
        "name": "newParent",
        "type": "string",
        "required": true,
        "description": "New parent component name"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "resolve_blueprint_graph": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": true,
        "description": "Graph name to resolve"
      }
    ]
  },
  "resolve_collision_profile": {
    "category": "blueprint",
    "params": [
      {
        "name": "profileName",
        "type": "string",
        "required": true,
        "description": "Collision profile to resolve, e.g. Pawn, BlockAll, or one the project defined"
      },
      {
        "name": "channel",
        "type": "string",
        "required": false,
        "description": "Narrow the answer to one collision channel: its configured name, the C++ enumerator, or the container index"
      },
      {
        "name": "includeAllChannels",
        "type": "boolean",
        "required": false,
        "description": "Include the unused GameTraceChannel slots (default false)"
      }
    ]
  },
  "run_construction_script": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "location",
        "type": "vec3",
        "required": false,
        "description": "Spawn location for the temporary actor"
      }
    ]
  },
  "search_blueprint_call_sites": {
    "category": "blueprint",
    "params": [
      {
        "name": "functionNames",
        "type": "array",
        "required": true,
        "description": "Function names to find call sites for, max 50 per request",
        "items": "string"
      },
      {
        "name": "className",
        "type": "string",
        "required": false,
        "description": "Declaring class to narrow the functions to"
      },
      {
        "name": "directory",
        "type": "string",
        "required": false,
        "description": "Content path to search under (default /Game)"
      },
      {
        "name": "includeNestedGraphs",
        "type": "boolean",
        "required": false,
        "description": "Also walk collapsed and nested graphs (default true)"
      },
      {
        "name": "includeLevelScripts",
        "type": "boolean",
        "required": false,
        "description": "Also sweep the level script Blueprint of every map under the directory, at a full map load each (default false)"
      },
      {
        "name": "includeNeighbours",
        "type": "boolean",
        "required": false,
        "description": "Include each hit's immediate execution and data neighbours"
      },
      {
        "name": "narrowByRegistry",
        "type": "boolean",
        "required": false,
        "description": "Use Asset Registry dependencies to rule out Blueprints before loading them (default true)"
      },
      {
        "name": "offset",
        "type": "integer",
        "required": false,
        "description": "Row offset, the older non-resumable form of paging"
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
        "description": "Rows to return on this page (default 200, max 1000)"
      },
      {
        "name": "maxBlueprints",
        "type": "integer",
        "required": false,
        "description": "Cap on Blueprints loaded (default 2000)"
      },
      {
        "name": "dumpToFile",
        "type": "boolean",
        "required": false,
        "description": "Write the whole result to a JSON file instead of returning it inline"
      },
      {
        "name": "outputPath",
        "type": "string",
        "required": false,
        "description": "Absolute or Saved-relative JSON path for the dump"
      }
    ]
  },
  "search_blueprint_nodes": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "blueprintPath"
        ]
      },
      {
        "name": "titles",
        "type": "array",
        "required": false,
        "description": "Case-insensitive substrings matched against each node title",
        "items": "string"
      },
      {
        "name": "nodeClasses",
        "type": "array",
        "required": false,
        "description": "Exact node class names, such as K2Node_VariableGet",
        "items": "string"
      },
      {
        "name": "variableName",
        "type": "string",
        "required": false,
        "description": "The member a node reads or writes"
      },
      {
        "name": "variableAccess",
        "type": "string",
        "required": false,
        "description": "Narrow variableName to get, set or any (default any)"
      },
      {
        "name": "includeNestedGraphs",
        "type": "boolean",
        "required": false,
        "description": "Also walk collapsed and nested graphs (default true)"
      },
      {
        "name": "authoredOnly",
        "type": "boolean",
        "required": false,
        "description": "Leave out transient and generated compiler graphs (default true)"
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
        "description": "Rows to return on this page (default 200, max 1000)"
      }
    ]
  },
  "search_node_types": {
    "category": "blueprint",
    "params": [
      {
        "name": "query",
        "type": "string",
        "required": true,
        "description": "Words to match against the C++ name, the palette label and Keywords metadata"
      },
      {
        "name": "className",
        "type": "string",
        "required": false,
        "description": "Narrow to one owning class, by short name or object path",
        "aliases": [
          "classFilter"
        ]
      },
      {
        "name": "includeGraphNodes",
        "type": "boolean",
        "required": false,
        "description": "Include UEdGraphNode classes alongside function-library entries (default true)"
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
        "description": "Rows to return on this page (default 50, max 500)"
      }
    ]
  },
  "set_actor_tick_settings": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "bCanEverTick",
        "type": "boolean",
        "required": false,
        "description": "PrimaryActorTick.bCanEverTick"
      },
      {
        "name": "bStartWithTickEnabled",
        "type": "boolean",
        "required": false,
        "description": "PrimaryActorTick.bStartWithTickEnabled"
      },
      {
        "name": "TickInterval",
        "type": "number",
        "required": false,
        "description": "PrimaryActorTick.TickInterval in seconds"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "set_blueprint_component_properties_batch": {
    "category": "blueprint",
    "params": [
      {
        "name": "items",
        "type": "array",
        "required": false,
        "description": "Explicit [{assetPath, componentName, properties:{name:value}}]; mutually exclusive with directory",
        "items": "object",
        "fields": [
          {
            "name": "assetPath",
            "type": "string",
            "required": true,
            "description": "Blueprint asset path"
          },
          {
            "name": "componentName",
            "type": "string",
            "required": true,
            "description": "Component instance name, property name or unambiguous class"
          },
          {
            "name": "properties",
            "type": "object",
            "required": true,
            "description": "Property name to JSON value or Unreal export text; null clears references"
          }
        ]
      },
      {
        "name": "directory",
        "type": "string",
        "required": false,
        "description": "Select Blueprint assets under this content path instead of items"
      },
      {
        "name": "classFilter",
        "type": "string",
        "required": false,
        "description": "Directory mode: only Blueprints deriving from this actor class"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Directory mode: component instance name, property name or unambiguous component class"
      },
      {
        "name": "properties",
        "type": "object",
        "required": false,
        "description": "Directory mode: property map applied to each matching Blueprint"
      },
      {
        "name": "recursive",
        "type": "boolean",
        "required": false,
        "description": "Directory mode: include subdirectories (default true)"
      },
      {
        "name": "maxBlueprints",
        "type": "integer",
        "required": false,
        "description": "Maximum candidate Blueprints, default 200, maximum 2000; overflow refuses the batch",
        "minimum": 1,
        "maximum": 2000
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Validate values on transient copies without editing, compiling or saving (default false)",
        "default": false
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "set_blueprint_component_property": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "componentName",
        "type": "string",
        "required": true,
        "description": "SCS or inherited component name"
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": true,
        "description": "Property name"
      },
      {
        "name": "value",
        "type": "any",
        "required": true,
        "description": "Value to write: a JSON value, or Unreal export text. null clears an object, class or interface reference"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "set_blueprint_variable_metadata": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Variable name"
      },
      {
        "name": "metadata",
        "type": "object",
        "required": true,
        "description": "{key: 'value'} pairs; a null value removes that key. Unreal stores every metadata value as text"
      },
      {
        "name": "functionName",
        "type": "string",
        "required": false,
        "description": "The function owning a local variable; omit for a member variable"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "set_capsule_size": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "componentName",
        "type": "string",
        "required": true,
        "description": "SCS or inherited component name"
      },
      {
        "name": "halfHeight",
        "type": "number",
        "required": false,
        "description": "Capsule half height (unscaled)"
      },
      {
        "name": "radius",
        "type": "number",
        "required": false,
        "description": "Capsule radius (unscaled)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "set_cdo_property": {
    "category": "blueprint",
    "params": [
      {
        "name": "className",
        "type": "string",
        "required": true,
        "description": "C++ class name or path"
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": true,
        "description": "Property name"
      },
      {
        "name": "value",
        "type": "any",
        "required": true,
        "description": "Value to write: a JSON value, or Unreal export text. null clears an object, class or interface reference"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "set_class_default": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": true,
        "description": "Property, or a dotted path into the CDO's structs, array elements and own subobjects, e.g. CharacterMovement.bUseRVOAvoidance or CollisionCylinder.CapsuleRadius"
      },
      {
        "name": "value",
        "type": "any",
        "required": true,
        "description": "Value to write: a JSON value, or Unreal export text. null clears an object, class or interface reference"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "set_component_override_materials": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "componentName",
        "type": "string",
        "required": true,
        "description": "SCS or inherited component name"
      },
      {
        "name": "materialPaths",
        "type": "array",
        "required": true,
        "description": "Material asset paths; an empty array clears",
        "items": "string"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "set_enum_metadata": {
    "category": "blueprint",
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
        "name": "bitflags",
        "type": "boolean",
        "required": false,
        "description": "Mark the enum as a bitflags type"
      },
      {
        "name": "entries",
        "type": "array",
        "required": false,
        "description": "[{name or index, tooltip}] per-enumerator tooltips",
        "items": "object"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "set_function_properties": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "functionName",
        "type": "string",
        "required": true,
        "description": "Function name"
      },
      {
        "name": "pure",
        "type": "boolean",
        "required": false,
        "description": "BlueprintPure: no side effects, and the node loses its exec pins"
      },
      {
        "name": "isConst",
        "type": "boolean",
        "required": false,
        "description": "const: the function only reads state"
      },
      {
        "name": "accessSpecifier",
        "type": "string",
        "required": false,
        "description": "public, protected or private"
      },
      {
        "name": "category",
        "type": "string",
        "required": false,
        "description": "Category"
      },
      {
        "name": "tooltip",
        "type": "string",
        "required": false,
        "description": "Tooltip"
      },
      {
        "name": "keywords",
        "type": "string",
        "required": false,
        "description": "Extra palette search keywords"
      },
      {
        "name": "compactNodeTitle",
        "type": "string",
        "required": false,
        "description": "Render the node in compact form under this title"
      },
      {
        "name": "callInEditor",
        "type": "boolean",
        "required": false,
        "description": "Expose a details-panel button that runs it on a selected instance"
      },
      {
        "name": "threadSafe",
        "type": "boolean",
        "required": false,
        "description": "Safe to call off the game thread"
      },
      {
        "name": "deprecated",
        "type": "boolean",
        "required": false,
        "description": "Mark the function deprecated so its call sites warn"
      },
      {
        "name": "deprecationMessage",
        "type": "string",
        "required": false,
        "description": "Text shown at a deprecated function's call sites"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "set_node_position": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph name or the selector list_graphs reports (default EventGraph)"
      },
      {
        "name": "nodeId",
        "type": "string",
        "required": true,
        "description": "Node GUID, as get_connections and find_nodes report it, or the node name",
        "aliases": [
          "nodeName"
        ]
      },
      {
        "name": "posX",
        "type": "number",
        "required": false,
        "description": "Node X position in the graph"
      },
      {
        "name": "posY",
        "type": "number",
        "required": false,
        "description": "Node Y position in the graph"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "set_node_property": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph name or the selector list_graphs reports (default EventGraph)"
      },
      {
        "name": "nodeId",
        "type": "string",
        "required": true,
        "description": "Node GUID, as get_connections and find_nodes report it, or the node name",
        "aliases": [
          "nodeName"
        ]
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": true,
        "description": "Pin or struct property name",
        "aliases": [
          "pinName"
        ]
      },
      {
        "name": "value",
        "type": "any",
        "required": true,
        "description": "New pin default or property value, as a string",
        "aliases": [
          "defaultValue"
        ]
      },
      {
        "name": "deferCompile",
        "type": "boolean",
        "required": false,
        "description": "Skip this write's compile (default false) so a sequence of node writes compiles once, with blueprint(compile), at the end"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "set_struct_field_default": {
    "category": "blueprint",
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
        "name": "defaultValue",
        "type": "any",
        "required": true,
        "description": "Default value as Unreal export text; an empty string clears it"
      },
      {
        "name": "fieldName",
        "type": "string",
        "required": false,
        "description": "Resolve the member by its display or internal name"
      },
      {
        "name": "fieldGuid",
        "type": "string",
        "required": false,
        "description": "Resolve the member by its GUID, which is stable across renames"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "set_variable_default": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Variable name"
      },
      {
        "name": "value",
        "type": "any",
        "required": true,
        "description": "New default value, as a string"
      },
      {
        "name": "propagateToInstances",
        "type": "boolean",
        "required": false,
        "description": "Also write the new default onto loaded instances (placed actors included) still holding the old one; overriding instances are left alone. Level packages are dirtied, not saved (default false)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "set_variable_properties": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Variable name"
      },
      {
        "name": "editFlag",
        "type": "string",
        "required": false,
        "description": "EditAnywhere, EditDefaultsOnly, EditInstanceOnly or none: the value list_variables reports"
      },
      {
        "name": "instanceEditable",
        "type": "boolean",
        "required": false,
        "description": "Two-state shorthand for editFlag; mutually exclusive with it"
      },
      {
        "name": "private",
        "type": "boolean",
        "required": false,
        "description": "The Blueprint editor's Private checkbox, independent of editFlag"
      },
      {
        "name": "category",
        "type": "string",
        "required": false,
        "description": "Category"
      },
      {
        "name": "tooltip",
        "type": "string",
        "required": false,
        "description": "Tooltip"
      },
      {
        "name": "exposeOnSpawn",
        "type": "boolean",
        "required": false,
        "description": "ExposeOnSpawn flag"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later",
        "default": true
      }
    ]
  },
  "split_pin": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "graphName",
        "type": "string",
        "required": false,
        "description": "Graph name or the selector list_graphs reports (default EventGraph)"
      },
      {
        "name": "graphSelector",
        "type": "string",
        "required": false,
        "description": "The exact selector list_graphs reports, which separates two graphs sharing a name. Wins over graphName"
      },
      {
        "name": "nodeId",
        "type": "string",
        "required": true,
        "description": "Node GUID, as get_connections and find_nodes report it, or the node name",
        "aliases": [
          "nodeName"
        ]
      },
      {
        "name": "pinName",
        "type": "string",
        "required": true,
        "description": "The struct pin to split, such as ReturnValue or InVector"
      },
      {
        "name": "deferCompile",
        "type": "boolean",
        "required": false,
        "description": "Skip this write's compile (default false) so a sequence of node writes compiles once, with blueprint(compile), at the end"
      }
    ]
  },
  "validate_blueprint": {
    "category": "blueprint",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint",
        "aliases": [
          "path"
        ]
      }
    ]
  }
};

/** Every key the spec'd blueprint handlers declare, aliases included. */
export const schema: Record<string, z.ZodType> = {
  accessSpecifier: z.string().optional().describe("public, protected or private"),
  against: z.string().optional().describe("An earlier state of assetPath to diff from, with assetPath as it is now as the other side: checkpoint:<id> (an editor(checkpoint) id, resolved by the server), revision:<rev>, or a bare id, tried as a checkpoint and then as a source control revision. A revision is the provider's id, a unique prefix of 7 or more characters of it, its number, or head. Give this or otherPath (diff_blueprint). Export the graph as it was in an earlier state of assetPath instead of as it is now, read as blueprint(diff) reads it: checkpoint:<id> (an editor(checkpoint) id, resolved by the server), revision:<rev>, or a bare id, tried as a checkpoint and then as a source control revision. A revision is the provider's id, a unique prefix of 7 or more characters of it, its number, or head (export_nodes_t3d)"),
  asRoot: z.boolean().optional().describe("Make this scene component the Blueprint's root: it replaces DefaultSceneRoot, whose children move under it, or takes the current root as its child. Applies to an existing component of this name too. Not combinable with parentComponent or parentSocket"),
  assetPath: z.string().optional().describe("Blueprint asset path. Read and graph actions also accept a World/umap path, resolved to that map's level script Blueprint (add_component, add_custom_event, add_function_parameter, add_local_variable, add_node, add_timeline_track, add_variable, auto_layout_graph, cleanup_graph, compile_blueprint, connect_pins, connect_pins_batch, create_function, create_macro, delete_function, delete_graph, delete_macro, delete_node, delete_variable, disconnect_pins, edit_graph_parameters, edit_local_variable, export_nodes_t3d, flush_blueprint_component_templates, flush_inheritable_component_handler, focus_blueprint_node, get_blueprint_component_property, get_blueprint_connections, get_blueprint_dependencies, get_blueprint_execution_flow, get_blueprint_variable_default, get_blueprint_variable_metadata, import_nodes_t3d, list_blueprint_functions, list_blueprint_graphs, list_blueprint_interfaces, list_blueprint_variables, list_event_dispatchers, list_graph_parameters, list_local_variables, list_overridable_functions, override_function, preflight_dsl_write, read_blueprint, read_blueprint_graph, read_blueprint_graph_summary, read_component_properties, read_node_property, read_timeline, recombine_pin, refresh_node, remove_blueprint_interface, remove_component, remove_event_dispatcher, remove_timeline, rename_blueprint_variable, rename_function, reparent_blueprint, reparent_component, resolve_blueprint_graph, run_construction_script, search_blueprint_nodes, set_actor_tick_settings, set_blueprint_component_property, set_blueprint_variable_metadata, set_capsule_size, set_class_default, set_component_override_materials, set_function_properties, set_node_position, set_node_property, set_variable_default, set_variable_properties, split_pin, validate_blueprint). Full destination, e.g. /Game/Blueprints/BP_Example. A .uasset suffix, an object suffix and backslashes are normalized away (create_blueprint). Full destination of the new Blueprint Interface (create_blueprint_interface). Base Blueprint (A) (diff_blueprint). UserDefinedStruct asset path (edit_struct_metadata, read_user_defined_struct, reorder_struct_fields, set_struct_field_default). Alias for className (get_cdo_properties). Blueprint path, or a native class (/Script/MyGame.MyCharacter or MyCharacter) (get_component_collision). UserDefinedEnum asset path (read_user_defined_enum, reorder_enum_values, set_enum_metadata)"),
  assetPaths: z.array(z.string()).optional().describe("Blueprint asset paths; a World path resolves to its level script (audit_blueprint_dead_code, export_blueprint_batch). Blueprint asset paths to compile (compile_blueprints)"),
  authoredOnly: z.boolean().optional().describe("Leave out transient and generated compiler graphs (default true)"),
  bCanEverTick: z.boolean().optional().describe("PrimaryActorTick.bCanEverTick"),
  bitflags: z.boolean().optional().describe("Mark the enum as a bitflags type"),
  blueprintPath: z.string().optional().describe("Blueprint asset path (add_blueprint_interface, add_event_dispatcher). Alias for assetPath (list_blueprint_interfaces, list_event_dispatchers, remove_blueprint_interface, remove_event_dispatcher, search_blueprint_nodes)"),
  breakExistingSource: z.boolean().optional().describe("Break every existing link on the source pin first"),
  breakExistingTarget: z.boolean().optional().describe("Break every existing link on the target pin first"),
  breakOrphanedPins: z.boolean().optional().describe("Also break the links holding orphaned pins alive, which removes those pins"),
  bStartWithTickEnabled: z.boolean().optional().describe("PrimaryActorTick.bStartWithTickEnabled"),
  callInEditor: z.boolean().optional().describe("Expose a details-panel button that runs it on a selected instance"),
  capturePreviousPositions: z.boolean().optional().describe("Capture previousPositions regardless of previousPositionsLimit (default false)"),
  category: z.string().optional().describe("Category shown in My Blueprint and the details panel (add_variable). Case-insensitive substring over the property's Category metadata (compare_class_defaults). Node category: utilities (default), math, string, gameplay, actor and so on (list_node_types). Category (set_function_properties, set_variable_properties)"),
  channel: z.string().optional().describe("Narrow the answer to one collision channel: its configured name, the C++ enumerator, or the container index"),
  childActorClass: z.string().optional().describe("ChildActorClass for an added ChildActorComponent: a Blueprint path with or without _C, or a C++ class"),
  classFilter: z.string().optional().describe("Case-insensitive substring match on node class name (read_blueprint_graph, read_blueprint_graph_summary). Alias for className (search_node_types). Directory mode: only Blueprints deriving from this actor class (set_blueprint_component_properties_batch)"),
  className: z.string().optional().describe("First class: native name or path, Blueprint asset path or generated class path (compare_class_defaults). C++ class name or path, or a Blueprint asset path (reads its generated class) (get_cdo_properties). Base class: a native name or path such as Character, or a Blueprint asset path (list_subclasses). Declaring class to narrow the functions to (search_blueprint_call_sites). Narrow to one owning class, by short name or object path (search_node_types). C++ class name or path (set_cdo_property)"),
  columnGap: z.number().int().optional().describe("Horizontal spacing between columns (default 360)"),
  compactNodeTitle: z.string().optional().describe("Render the node in compact form under this title"),
  componentClass: z.string().optional().describe("Component class: a short name such as ChildActorComponent, or a full path"),
  componentName: z.string().optional().describe("Name of the new component (default: componentClass) (add_component). SCS or inherited component name (get_blueprint_component_property, read_component_properties, remove_component, reparent_component, set_blueprint_component_property, set_capsule_size, set_component_override_materials). Component whose effective collision to read (get_component_collision). Directory mode: component instance name, property name or unambiguous component class (set_blueprint_component_properties_batch)"),
  connections: z.array(z.record(z.string(), z.unknown())).optional().describe("[{sourceNode, sourcePin, targetNode, targetPin}]"),
  cursor: z.string().optional().describe("Resume a paged read: pass back the nextCursor from the previous page, unmodified"),
  curveAssetPath: z.string().optional().describe("Existing curve asset to bind instead of keyframes: CurveFloat for float and event, CurveVector for vector, CurveLinearColor for color"),
  defaultValue: z.unknown().optional().describe("Default value as Unreal export text; an empty string clears it (edit_graph_parameters, edit_local_variable, set_struct_field_default). Alias for value (set_node_property)"),
  deferCompile: z.boolean().optional().describe("Skip this write's compile (default false) so a sequence of node writes compiles once, with blueprint(compile), at the end"),
  deprecated: z.boolean().optional().describe("Mark the function deprecated so its call sites warn"),
  deprecationMessage: z.string().optional().describe("Text shown at a deprecated function's call sites"),
  destinationPath: z.string().optional().describe("Full destination asset path"),
  directory: z.string().optional().describe("Content path to search under (default /Game) (audit_blueprint_dead_code, export_blueprint_batch, search_blueprint_call_sites). Only report Blueprints under this content path (default /Game; / for every mount). Parent chains are still followed outside it (list_subclasses). Select Blueprint assets under this content path instead of items (set_blueprint_component_properties_batch)"),
  dryRun: z.boolean().optional().describe("Validate values on transient copies without editing, compiling or saving (default false)"),
  dsl: z.string().optional().describe("The document a Write would send"),
  dumpToFile: z.boolean().optional().describe("Write the whole result to a JSON file instead of returning it inline"),
  editFlag: z.string().optional().describe("EditAnywhere, EditDefaultsOnly, EditInstanceOnly or none: the value list_variables reports"),
  edits: z.array(z.record(z.string(), z.unknown())).optional().describe("The replacements an Edit would send: [{oldString, newString}]"),
  entries: z.array(z.record(z.string(), z.unknown())).optional().describe("[{name or index, tooltip}] per-enumerator tooltips"),
  entryPoint: z.string().optional().describe("Event or function name to start the exec-flow trace from"),
  eventName: z.string().optional().describe("Custom event name (add_custom_event). Custom event to edit (edit_graph_parameters). Custom event to read (list_graph_parameters)"),
  exposeOnSpawn: z.boolean().optional().describe("ExposeOnSpawn flag"),
  fieldGuid: z.string().optional().describe("Resolve the member by its GUID, which is stable across renames"),
  fieldName: z.string().optional().describe("Resolve the member by its display or internal name"),
  fields: z.array(z.record(z.string(), z.unknown())).optional().describe("[{fieldName or fieldGuid, tooltip?, editableOnInstance?, saveGame?, multiLineText?, widget3D?, metadata?}]"),
  force: z.boolean().optional().describe("Remove a graph still owned by a live node, or an event graph; both are refused without it"),
  fromState: z.string().optional().describe("AnimBP: with toState, read the rule graph of the transition between these states; refused when more than one matches"),
  functionName: z.string().optional().describe("Function name (add_function_parameter, add_local_variable, create_function, delete_function, edit_local_variable, list_local_variables, override_function, set_function_properties). Function, macro or dispatcher signature to edit; name exactly one of functionName and eventName (edit_graph_parameters). The function owning a local variable; omit for a member variable (get_blueprint_variable_metadata, set_blueprint_variable_metadata). Function, macro or dispatcher signature to read; name exactly one of functionName and eventName (list_graph_parameters)"),
  functionNames: z.array(z.string()).optional().describe("Function names to find call sites for, max 50 per request"),
  graphName: z.string().optional().describe("Graph name or the selector list_graphs reports (default EventGraph) (add_custom_event, add_node, auto_layout_graph, connect_pins, connect_pins_batch, delete_graph, delete_node, disconnect_pins, export_nodes_t3d, get_blueprint_connections, get_blueprint_execution_flow, import_nodes_t3d, read_blueprint_graph, read_blueprint_graph_summary, read_node_property, recombine_pin, refresh_node, set_node_position, set_node_property, split_pin). Graph to clean (default: every graph) (cleanup_graph). Narrows an eventName search to one graph (edit_graph_parameters, list_graph_parameters). Graph name or the selector list_graphs reports; narrows a node name. Default: every graph (focus_blueprint_node). Graph name to resolve (resolve_blueprint_graph)"),
  graphSelector: z.string().optional().describe("The exact selector list_graphs reports, which separates two graphs sharing a name. Wins over graphName"),
  halfHeight: z.number().optional().describe("Capsule half height (unscaled)"),
  includeAllChannels: z.boolean().optional().describe("Include the unused GameTraceChannel slots (default false)"),
  includeChildren: z.boolean().optional().describe("Also read the same path off every Blueprint subclass, loading them, with overridden against each one's parent (default false)"),
  includeComments: z.boolean().optional().describe("Include node comments (default true)"),
  includeComponentProperties: z.boolean().optional().describe("Dump UPROPERTY name, type and value per component template (default false)"),
  includeDefaults: z.boolean().optional().describe("Include pin default values (default true)"),
  includeGraphNodes: z.boolean().optional().describe("Include UEdGraphNode classes alongside function-library entries (default true)"),
  includeInherited: z.boolean().optional().describe("Append overridable parent and interface functions this Blueprint has not implemented (default false)"),
  includeKeys: z.boolean().optional().describe("Return each track's keys (default true); false returns key counts only"),
  includeLevelScripts: z.boolean().optional().describe("Also sweep the level script Blueprint of every map under the directory, at a full map load each (default false)"),
  includeLinks: z.boolean().optional().describe("List what each pin is wired to, as {nodeId, pin} (default false)"),
  includeNeighbours: z.boolean().optional().describe("Include each hit's immediate execution and data neighbours"),
  includeNestedGraphs: z.boolean().optional().describe("Also walk collapsed and nested graphs (default true)"),
  includePins: z.boolean().optional().describe("Include pins (default true)"),
  includeT3D: z.boolean().optional().describe("Also write one T3D file per graph (default false)"),
  includeTransient: z.boolean().optional().describe("Also compare transient properties (default false)"),
  includeTransitive: z.boolean().optional().describe("Include indirect subclasses (default true); false lists direct children only"),
  includeValues: z.boolean().optional().describe("Also resolve each variable's default off the generated-class CDO, and report whether the package holds unsaved changes (default false)"),
  inputs: z.array(z.record(z.string(), z.unknown())).optional().describe("Input parameters [{name, type}]"),
  instanceEditable: z.boolean().optional().describe("true: EditAnywhere; false: EditDefaultsOnly. Omitted leaves the editor default (add_variable). Two-state shorthand for editFlag; mutually exclusive with it (set_variable_properties)"),
  interfacePath: z.string().optional().describe("Interface class path (add_blueprint_interface). Implement this interface first when it is not present (override_function). Interface class path, as list_interfaces reports it (remove_blueprint_interface)"),
  isConst: z.boolean().optional().describe("Const parameter (default false) (add_function_parameter). const: the function only reads state (set_function_properties)"),
  isOutput: z.boolean().optional().describe("An output parameter rather than an input (default false) (add_function_parameter). Edit the return side (default false) (edit_graph_parameters)"),
  isReference: z.boolean().optional().describe("Pass by reference (default false)"),
  items: z.array(z.object({ assetPath: z.string().describe("Blueprint asset path"), componentName: z.string().describe("Component instance name, property name or unambiguous class"), properties: z.record(z.string(), z.unknown()).describe("Property name to JSON value or Unreal export text; null clears references") })).optional().describe("Explicit [{assetPath, componentName, properties:{name:value}}]; mutually exclusive with directory"),
  keyframes: z.array(z.record(z.string(), z.unknown())).optional().describe("[{time, value}]: value is a number for float and event, {x,y,z} for vector, {r,g,b,a} for color"),
  keywords: z.string().optional().describe("Extra palette search keywords"),
  kind: z.string().optional().describe("exec, data or all (default all)"),
  limit: z.number().int().optional().describe("Rows to return (default 200, max 5000) (audit_blueprint_dead_code). Rows to return on this page (default 200, max 1000) (get_blueprint_connections, search_blueprint_call_sites, search_blueprint_nodes). Rows to return on this page (default 200, max 2000) (list_blueprint_functions, list_blueprint_variables). Rows to return on this page (default 100, max 1000) (list_node_types). Rows to return (default 2000, max 20000); count stays complete (list_subclasses). Nodes to return; omit for a safe default page, or dump the whole graph with dumpToFile (read_blueprint_graph). Rows to return on this page (default 50, max 500) (search_node_types)"),
  linkedNodeId: z.string().optional().describe("Break only links to this node (GUID or name). Omit to break every link on the pin"),
  linkedPinName: z.string().optional().describe("With linkedNodeId, break only the link to this pin"),
  location: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Spawn location for the temporary actor"),
  macroName: z.string().optional().describe("Macro graph name"),
  materialPaths: z.array(z.string()).optional().describe("Material asset paths; an empty array clears"),
  maxAssets: z.number().int().optional().describe("Cap on Blueprints exported (default 200, max 5000)"),
  maxBlueprints: z.number().int().optional().describe("Cap on Blueprints loaded (default 2000) (audit_blueprint_dead_code, search_blueprint_call_sites). Maximum candidate Blueprints, default 200, maximum 2000; overflow refuses the batch (set_blueprint_component_properties_batch)"),
  maxSamples: z.number().int().optional().describe("Samples listed per finding kind per Blueprint (default 20, max 500); counts stay complete"),
  metadata: z.record(z.string(), z.unknown()).optional().describe("{key: 'value'} pairs; a null value removes that key. Unreal stores every metadata value as text"),
  name: z.string().optional().describe("Dispatcher name (add_event_dispatcher, remove_event_dispatcher). Variable name (add_local_variable, add_variable, delete_variable, edit_local_variable, get_blueprint_variable_metadata, set_blueprint_variable_metadata, set_variable_default, set_variable_properties). Asset name; with packagePath, the same destination as assetPath (create_blueprint). Variable name, or a dotted path such as CharacterMovement.MaxWalkSpeed into the CDO's structs and subobjects (get_blueprint_variable_default)"),
  narrowByRegistry: z.boolean().optional().describe("Use Asset Registry dependencies to rule out Blueprints before loading them (default true)"),
  netMode: z.string().optional().describe("none (default), multicast, server or client"),
  newName: z.string().optional().describe("New name, for rename (edit_graph_parameters, edit_local_variable). New name (rename_blueprint_variable, rename_function)"),
  newParent: z.string().optional().describe("New parent component name"),
  nodeClass: z.string().optional().describe("Node class or short alias such as CallFunction, CallParent or CustomEvent"),
  nodeClasses: z.array(z.string()).optional().describe("Exact node class names, such as K2Node_VariableGet"),
  nodeId: z.string().optional().describe("Node GUID, as get_connections and find_nodes report it, or the node name (delete_node, disconnect_pins, focus_blueprint_node, read_node_property, recombine_pin, refresh_node, set_node_position, set_node_property, split_pin). Report only the edges into and out of this node (GUID or name) (get_blueprint_connections)"),
  nodeIds: z.array(z.string()).optional().describe("Node GUIDs or names to export (omit for the whole graph)"),
  nodeName: z.string().optional().describe("Alias for nodeId"),
  nodeParams: z.record(z.string(), z.unknown()).optional().describe("Node-specific settings, such as functionName and className for a CallFunction node"),
  offset: z.number().int().optional().describe("Row offset into the (filtered) node list (read_blueprint_graph). Row offset, the older non-resumable form of paging (search_blueprint_call_sites)"),
  oldName: z.string().optional().describe("Current name"),
  onConflict: z.string().optional().describe("skip (default) reports the existing entry; error refuses"),
  op: z.string().optional().describe("add, remove, rename, set_type, set_default or reorder (edit_graph_parameters). rename, remove, set_type or set_default (edit_local_variable)"),
  order: z.array(z.unknown()).optional().describe("The COMPLETE desired order, never a partial list"),
  otherClassName: z.string().optional().describe("Second class, compared against the first"),
  otherPath: z.string().optional().describe("Blueprint to compare against (B). Give this or against"),
  outputDir: z.string().optional().describe("Absolute directory, or one relative to Saved/ (default Saved/UE_MCP/BlueprintExport)"),
  outputPath: z.string().optional().describe("Absolute or Saved-relative JSON path for the dump"),
  outputs: z.array(z.record(z.string(), z.unknown())).optional().describe("Output parameters [{name, type}]"),
  packagePath: z.string().optional().describe("Destination folder, used with name"),
  parameterName: z.string().optional().describe("Parameter name (add_function_parameter). Parameter to act on (edit_graph_parameters)"),
  parameters: z.array(z.record(z.string(), z.unknown())).optional().describe("Typed signature parameters [{name, type}]; type takes the add_variable vocabulary, containers included"),
  parameterType: z.string().optional().describe("Parameter type in the add_variable vocabulary, containers included (default float) (add_function_parameter). Type in the add_variable vocabulary, for add and set_type (edit_graph_parameters)"),
  parentClass: z.string().optional().describe("Parent class: short name or full path (default Actor) (create_blueprint). Only Blueprints deriving from this class (export_blueprint_batch). New parent class: short name or full path (reparent_blueprint)"),
  parentComponent: z.string().optional().describe("SCS parent component for the hierarchy"),
  parentSocket: z.string().optional().describe("Bone or socket on parentComponent to attach to (the details panel's Parent Socket)"),
  path: z.string().optional().describe("Alias for assetPath"),
  pinName: z.string().optional().describe("The pin whose links are broken (disconnect_pins). Alias for propertyName (read_node_property, set_node_property). The split struct pin, or any of its sub-pins (ReturnValue_X) (recombine_pin). The struct pin to split, such as ReturnValue or InVector (split_pin)"),
  posX: z.number().optional().describe("Node X position in the graph (add_custom_event, set_node_position). Re-center pasted nodes around this X (with posY) (import_nodes_t3d)"),
  posY: z.number().optional().describe("Node Y position in the graph (add_custom_event, set_node_position). Re-center pasted nodes around this Y (with posX) (import_nodes_t3d)"),
  preferFunction: z.boolean().optional().describe("Force the function-graph form even when the function could be placed as an override event"),
  preserveFunctions: z.boolean().optional().describe("Keep the implementations as ordinary Blueprint functions (default false)"),
  previousPositionsLimit: z.number().int().optional().describe("Capture each node's pre-layout coordinates only when the graph has at most this many nodes (default 200)"),
  private: z.boolean().optional().describe("The Blueprint editor's Private checkbox, independent of editFlag"),
  profileName: z.string().optional().describe("Collision profile to resolve, e.g. Pawn, BlockAll, or one the project defined"),
  propagateToInstances: z.boolean().optional().describe("Also write the new default onto loaded instances (placed actors included) still holding the old one; overriding instances are left alone. Level packages are dirtied, not saved (default false)"),
  properties: z.record(z.string(), z.unknown()).optional().describe("Directory mode: property map applied to each matching Blueprint"),
  propertyFilter: z.string().optional().describe("Case-insensitive substring over the property path"),
  propertyName: z.string().optional().describe("Property name (get_blueprint_component_property, set_blueprint_component_property, set_cdo_property). Pin or reflected node property name (read_node_property). Property, or a dotted path into the CDO's structs, array elements and own subobjects, e.g. CharacterMovement.bUseRVOAvoidance or CollisionCylinder.CapsuleRadius (set_class_default). Pin or struct property name (set_node_property)"),
  propertyNames: z.array(z.string()).optional().describe("Only these top-level properties (case-insensitive) (compare_class_defaults). Property names to read (omit for all) (get_cdo_properties)"),
  pure: z.boolean().optional().describe("BlueprintPure: no side effects, and the node loses its exec pins"),
  query: z.string().optional().describe("Words to match against the C++ name, the palette label and Keywords metadata"),
  radius: z.number().optional().describe("Capsule radius (unscaled)"),
  recursive: z.boolean().optional().describe("Include subfolders of directory (default true) (audit_blueprint_dead_code, export_blueprint_batch). Directory mode: include subdirectories (default true) (set_blueprint_component_properties_batch)"),
  reliable: z.boolean().optional().describe("Send the replicated event reliably (default true; ignored when netMode is none)"),
  reverse: z.boolean().optional().describe("true reports the referencers of this asset instead"),
  rowGap: z.number().int().optional().describe("Vertical spacing between rows (default 200)"),
  save: z.boolean().optional().describe("Write the edited package to disk (default true). false leaves it dirty in memory and writes nothing; editor(save_dirty) saves it later (add_blueprint_interface, add_component, add_custom_event, add_event_dispatcher, add_function_parameter, add_local_variable, add_node, add_timeline_track, add_variable, auto_layout_graph, cleanup_graph, compile_blueprint, connect_pins, connect_pins_batch, create_blueprint, create_blueprint_interface, create_function, create_macro, delete_function, delete_graph, delete_macro, delete_node, delete_variable, disconnect_pins, duplicate_blueprint, edit_graph_parameters, edit_local_variable, edit_struct_metadata, flush_blueprint_component_templates, flush_inheritable_component_handler, import_nodes_t3d, override_function, refresh_node, remove_blueprint_interface, remove_component, remove_event_dispatcher, remove_timeline, rename_blueprint_variable, rename_function, reorder_enum_values, reorder_struct_fields, reparent_blueprint, reparent_component, set_actor_tick_settings, set_blueprint_component_properties_batch, set_blueprint_component_property, set_blueprint_variable_metadata, set_capsule_size, set_cdo_property, set_class_default, set_component_override_materials, set_enum_metadata, set_function_properties, set_node_position, set_node_property, set_struct_field_default, set_variable_default, set_variable_properties). Persist on success (default true) (compile_blueprints)"),
  scanReferencers: z.boolean().optional().describe("Also scan every Blueprint package that depends on an audited one for references (default true)"),
  scope: z.string().optional().describe("The Write or Edit scope: empty for every event and function graph, GraphName, or GraphName/EntryName"),
  source: z.string().optional().describe("Advisory hint for where the function comes from: auto (default), interface or parent. Echoed back"),
  sourceNode: z.string().optional().describe("Alias for sourceNodeId"),
  sourceNodeId: z.string().optional().describe("Source node GUID, as get_connections and find_nodes report it, or its title"),
  sourcePath: z.string().optional().describe("Blueprint asset to duplicate"),
  sourcePin: z.string().optional().describe("Source pin name"),
  sourcePinName: z.string().optional().describe("Alias for sourcePin"),
  stateMachineName: z.string().optional().describe("AnimBP: narrow fromState and toState to one state machine"),
  subobjectDepth: z.number().int().optional().describe("Compare default subobjects (components) field by field to this depth, 0-3 (default 1); 0 compares them whole"),
  t3d: z.string().optional().describe("T3D blob from export_nodes_t3d, or copied from the Blueprint graph editor"),
  targetNode: z.string().optional().describe("Alias for targetNodeId"),
  targetNodeId: z.string().optional().describe("Target node GUID, as get_connections and find_nodes report it, or its title"),
  targetPin: z.string().optional().describe("Target pin name"),
  targetPinName: z.string().optional().describe("Alias for targetPin"),
  text: z.string().optional().describe("Alias for t3d"),
  threadSafe: z.boolean().optional().describe("Safe to call off the game thread"),
  TickInterval: z.number().optional().describe("PrimaryActorTick.TickInterval in seconds"),
  timelineName: z.string().optional().describe("Timeline name (add_timeline_track). Timeline to read; omit for every timeline in the Blueprint (read_timeline). Timeline name, as add_timeline_track and the Timeline node show it (remove_timeline)"),
  timelineTemplates: z.array(z.record(z.string(), z.unknown())).optional().describe("Timeline templates a delete_node rollback carries: each is rebuilt for its pasted Timeline node, tracks and curve keys included, under its old name when that is free"),
  titleFilter: z.string().optional().describe("Case-insensitive substring match on node title"),
  titles: z.array(z.string()).optional().describe("Case-insensitive substrings matched against each node title"),
  tooltip: z.string().optional().describe("Tooltip"),
  toState: z.string().optional().describe("AnimBP: the transition's destination state, with fromState"),
  trackName: z.string().optional().describe("Track name within the timeline"),
  trackType: z.string().optional().describe("float (default), vector, color or event"),
  transitionGuid: z.string().optional().describe("AnimBP: read this transition's rule graph, by the guid read_state_machine and add_transition report. Wins over graphName"),
  type: z.string().optional().describe("Alias for varType"),
  value: z.unknown().optional().describe("Value to write: a JSON value, or Unreal export text. null clears an object, class or interface reference (set_blueprint_component_property, set_cdo_property, set_class_default). New pin default or property value, as a string (set_node_property). New default value, as a string (set_variable_default)"),
  variableAccess: z.string().optional().describe("Narrow variableName to get, set or any (default any)"),
  variableName: z.string().optional().describe("The member a node reads or writes"),
  varType: z.string().optional().describe("Variable type: bool, int, float, string, name, text, byte, vector, rotator, transform, object:/Script/Module.Class, struct:/Game/Path, enum:/Game/Path.Enum, or a container over any of those (Type[], set<Type>, map<Key,Value>)"),
};

/** Declare an action for a spec'd bridge method: effect, summary, method. */
export const specBp = makeSpecBp(handlerSpecs);
