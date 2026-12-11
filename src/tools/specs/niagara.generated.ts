// @session independent: Generated parameter declarations from the recorded C++ specs; data only, with no editor state.
// GENERATED FILE - do not edit.
//
// Written by scripts/generate-handler-specs.mjs from tests/golden/handler-specs.json,
// which is recorded from the parameter specs the C++ handlers register with
// (npm run specs:record). To change a parameter, change its RegisterHandler
// spec, re-record, and regenerate (#1057).
import { z } from "zod";
import { makeSpecBp, type HandlerSpecs } from "../../surface/handler-spec.js";

/** The recorded contract of every spec'd niagara handler. */
export const handlerSpecs: HandlerSpecs = {
  "add_emitter_renderer": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "rendererType",
        "type": "string",
        "required": true,
        "description": "sprite|mesh|ribbon or full class name"
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      }
    ]
  },
  "add_emitter_to_system": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "emitterPath",
        "type": "string",
        "required": true,
        "description": "NiagaraEmitter asset to add"
      }
    ]
  },
  "add_niagara_event_handler": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "eventName",
        "type": "string",
        "required": true,
        "description": "Event handler name"
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      },
      {
        "name": "sourceEmitterId",
        "type": "string",
        "required": false,
        "description": "Id of the emitter whose events this handler listens to (default: this emitter)"
      }
    ]
  },
  "add_niagara_module": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "moduleScript",
        "type": "string",
        "required": true,
        "description": "Stock module script path, e.g. /Niagara/Modules/Emitter/SpawnRate"
      },
      {
        "name": "stackContext",
        "type": "string",
        "required": true,
        "description": "ParticleSpawn|ParticleUpdate|EmitterSpawn|EmitterUpdate"
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      },
      {
        "name": "targetIndex",
        "type": "integer",
        "required": false,
        "description": "Stack insert position; -1 (default) appends"
      }
    ]
  },
  "add_niagara_simulation_stage": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "stageName",
        "type": "string",
        "required": true,
        "description": "Simulation stage name"
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      },
      {
        "name": "enabled",
        "type": "boolean",
        "required": false,
        "description": "Create the stage enabled (default true)"
      }
    ]
  },
  "add_niagara_user_parameter": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Parameter name, with or without the User. prefix"
      },
      {
        "name": "type",
        "type": "string",
        "required": false,
        "description": "float (default) | int | bool | vector2 | vector | position | vector4 | color"
      },
      {
        "name": "defaultValue",
        "type": "any",
        "required": false,
        "description": "A number, a bool, [x,y,z(,w)], {x,y,z(,w)} or {r,g,b(,a)}; default zero (alpha 1)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the system (default true)"
      }
    ]
  },
  "capture_niagara_sim_cache": {
    "category": "niagara",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Editor label of the actor holding the NiagaraComponent; a label naming several actors is refused"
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
        "description": "NiagaraComponent instance name when the actor holds several (default: the first)"
      },
      {
        "name": "frames",
        "type": "integer",
        "required": false,
        "description": "Frames to record, 1..120 (default 1). Every frame after the first advances the simulation by tickDelta"
      },
      {
        "name": "advanceSimulation",
        "type": "boolean",
        "required": false,
        "description": "Advance one tick before the first frame too (default false)"
      },
      {
        "name": "tickDelta",
        "type": "number",
        "required": false,
        "description": "Seconds per advanced tick (default 1/60)"
      },
      {
        "name": "attributeCaptureMode",
        "type": "string",
        "required": false,
        "description": "All (default) | RenderingOnly | ExplicitAttributes"
      },
      {
        "name": "explicitAttributes",
        "type": "array",
        "required": false,
        "description": "With ExplicitAttributes: names written Emitter.Particles.Attribute",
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
  "compile_niagara_system": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "force",
        "type": "boolean",
        "required": false,
        "description": "Recompile even when nothing looks dirty (default true)"
      },
      {
        "name": "includeGpuShaders",
        "type": "boolean",
        "required": false,
        "description": "Also wait for GPU shader compilation to finish (default false)"
      }
    ]
  },
  "create_niagara_emitter": {
    "category": "niagara",
    "params": [
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Emitter asset name"
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Folder for the new emitter (default /Game/VFX)"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the asset already exists: skip (default) returns it untouched | error refuses; it never overwrites"
      },
      {
        "name": "templatePath",
        "type": "string",
        "required": false,
        "description": "Emitter asset to copy as the starting point (default: the empty emitter with the standard modules and a sprite renderer)"
      },
      {
        "name": "inherit",
        "type": "boolean",
        "required": false,
        "description": "Make a child that tracks templatePath instead of a copy (default false)"
      }
    ]
  },
  "create_niagara_module_from_hlsl": {
    "category": "niagara",
    "params": [
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Module script asset name"
      },
      {
        "name": "hlsl",
        "type": "string",
        "required": true,
        "description": "Body of the module's CustomHLSL node; its pins are parsed from it"
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Folder for the new module (default /Game/VFX/Modules)"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the asset already exists: skip (default) returns it untouched | error refuses; it never overwrites"
      },
      {
        "name": "inputs",
        "type": "array",
        "required": false,
        "description": "Requested inputs, counted back as requestedInputs; the pins come from the HLSL body",
        "items": "object",
        "fields": [
          {
            "name": "name",
            "type": "string",
            "required": true,
            "description": "Pin name"
          },
          {
            "name": "type",
            "type": "string",
            "required": false,
            "description": "HLSL type (default float)"
          }
        ]
      },
      {
        "name": "outputs",
        "type": "array",
        "required": false,
        "description": "Requested outputs, counted back as requestedOutputs; the pins come from the HLSL body",
        "items": "object",
        "fields": [
          {
            "name": "name",
            "type": "string",
            "required": true,
            "description": "Pin name"
          },
          {
            "name": "type",
            "type": "string",
            "required": false,
            "description": "HLSL type (default float)"
          }
        ]
      }
    ],
    "contractExempt": "Creates and saves a module script under the contract values; nothing it reads fails first"
  },
  "create_niagara_system": {
    "category": "niagara",
    "params": [
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "System asset name"
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Folder for the new system (default /Game/VFX)"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the asset already exists: skip (default) returns it untouched | error refuses; it never overwrites"
      }
    ],
    "contractExempt": "Creates and saves a system under the contract values; nothing it reads fails first"
  },
  "create_niagara_system_from_spec": {
    "category": "niagara",
    "params": [
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "System asset name"
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Folder for the new system (default /Game/VFX)"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the asset already exists: skip (default) returns it untouched | error refuses; it never overwrites"
      },
      {
        "name": "emitters",
        "type": "array",
        "required": false,
        "description": "Emitters to add; one that does not load is skipped",
        "items": "object",
        "fields": [
          {
            "name": "path",
            "type": "string",
            "required": true,
            "description": "NiagaraEmitter asset path, e.g. /Game/VFX/E_Fire"
          }
        ]
      }
    ],
    "contractExempt": "Creates and saves a system under the contract values; nothing it reads fails first"
  },
  "create_scratch_module": {
    "category": "niagara",
    "params": [
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Module script asset name"
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Folder for the new module (default /Game/VFX)"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the asset already exists: skip (default) returns it untouched | error refuses; it never overwrites"
      },
      {
        "name": "inputs",
        "type": "array",
        "required": false,
        "description": "Inputs declared on a pass-through CustomHLSL node",
        "items": "object",
        "fields": [
          {
            "name": "name",
            "type": "string",
            "required": true,
            "description": "Pin name"
          },
          {
            "name": "type",
            "type": "string",
            "required": false,
            "description": "HLSL type (default float)"
          }
        ]
      },
      {
        "name": "outputs",
        "type": "array",
        "required": false,
        "description": "Outputs declared on a pass-through CustomHLSL node",
        "items": "object",
        "fields": [
          {
            "name": "name",
            "type": "string",
            "required": true,
            "description": "Pin name"
          },
          {
            "name": "type",
            "type": "string",
            "required": false,
            "description": "HLSL type (default float)"
          }
        ]
      }
    ],
    "contractExempt": "Creates and saves a module script under the contract values; nothing it reads fails first"
  },
  "get_emitter_info": {
    "category": "niagara",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": false,
        "description": "NiagaraEmitter asset path, or a NiagaraSystem asset path to read one of its emitters"
      },
      {
        "name": "systemPath",
        "type": "string",
        "required": false,
        "description": "NiagaraSystem whose emitter to read, picked by emitterName or emitterIndex"
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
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
            "systemPath"
          ]
        ]
      }
    ]
  },
  "get_niagara_compiled_hlsl": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      }
    ]
  },
  "get_niagara_custom_hlsl": {
    "category": "niagara",
    "params": [
      {
        "name": "scriptPath",
        "type": "string",
        "required": false,
        "description": "NiagaraScript asset holding the CustomHLSL node"
      },
      {
        "name": "systemPath",
        "type": "string",
        "required": false,
        "description": "NiagaraSystem whose emitter stack holds the CustomHLSL node"
      },
      {
        "name": "stackContext",
        "type": "string",
        "required": false,
        "description": "Stack of the addressed system graph: ParticleSpawn|ParticleUpdate|EmitterSpawn|EmitterUpdate (default ParticleUpdate)"
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      },
      {
        "name": "nodeIndex",
        "type": "integer",
        "required": false,
        "description": "Only this CustomHLSL node (default: every one in the graph)"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "scriptPath"
          ],
          [
            "systemPath"
          ]
        ]
      }
    ]
  },
  "get_niagara_info": {
    "category": "niagara",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "path",
          "systemPath"
        ]
      }
    ]
  },
  "inspect_data_interface": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      }
    ]
  },
  "list_emitter_renderers": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      }
    ]
  },
  "list_emitters_in_system": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      }
    ]
  },
  "list_niagara_dynamic_inputs": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      },
      {
        "name": "stackContext",
        "type": "string",
        "required": false,
        "description": "ParticleSpawn|ParticleUpdate|EmitterSpawn|EmitterUpdate|all (default all)"
      },
      {
        "name": "moduleName",
        "type": "string",
        "required": false,
        "description": "Only this module (default: every module)"
      }
    ]
  },
  "list_niagara_module_inputs": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      },
      {
        "name": "stackContext",
        "type": "string",
        "required": false,
        "description": "ParticleSpawn|ParticleUpdate|EmitterSpawn|EmitterUpdate|all (default all)"
      },
      {
        "name": "moduleName",
        "type": "string",
        "required": false,
        "description": "Only this module (default: every module)"
      }
    ]
  },
  "list_niagara_modules": {
    "category": "niagara",
    "params": [
      {
        "name": "pathFilter",
        "type": "string",
        "required": false,
        "description": "Case-sensitive substring of the module script object path, applied to the whole set before paging"
      },
      {
        "name": "cursor",
        "type": "string",
        "required": false,
        "description": "Resume a paged read: pass back the 'nextCursor' from the previous page, unmodified"
      },
      {
        "name": "limit",
        "type": "integer",
        "required": false,
        "description": "Rows to return on this page (default 200, max 2000)"
      }
    ]
  },
  "list_niagara_static_switches": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "moduleName",
        "type": "string",
        "required": false,
        "description": "Only this module (default: every module)"
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      },
      {
        "name": "stackContext",
        "type": "string",
        "required": false,
        "description": "ParticleSpawn|ParticleUpdate|EmitterSpawn|EmitterUpdate|all (default all)"
      }
    ]
  },
  "list_niagara_system_parameters": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      }
    ]
  },
  "list_niagara_systems": {
    "category": "niagara",
    "params": [
      {
        "name": "cursor",
        "type": "string",
        "required": false,
        "description": "Resume a paged read: pass back the 'nextCursor' from the previous page, unmodified"
      },
      {
        "name": "limit",
        "type": "integer",
        "required": false,
        "description": "Rows to return on this page (default 200, max 2000)"
      }
    ]
  },
  "reactivate_niagara": {
    "category": "niagara",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Editor label of the actor holding the NiagaraComponent; a label naming several actors is refused"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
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
  "read_niagara_curve_data_interfaces": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "nameContains",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring over the data interface's object name, e.g. ColorFromCurve"
      },
      {
        "name": "includeKeys",
        "type": "boolean",
        "required": false,
        "description": "Return every key of every curve (default true)"
      },
      {
        "name": "includeCompiled",
        "type": "boolean",
        "required": false,
        "description": "Also list the compiled scripts' cached copies (default false)"
      }
    ]
  },
  "read_niagara_sim_cache": {
    "category": "niagara",
    "params": [
      {
        "name": "simCachePath",
        "type": "string",
        "required": true,
        "description": "simCachePath from capture_niagara_sim_cache, or a NiagaraSimCache asset path"
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter to read (default: the only emitter; required when there are several)"
      },
      {
        "name": "attributes",
        "type": "array",
        "required": false,
        "description": "Attribute names to read. Bare (Position) or qualified (Particles.Position). Omit to list the layout only",
        "items": "string"
      },
      {
        "name": "frameIndex",
        "type": "integer",
        "required": false,
        "description": "Frame to read (default 0)"
      },
      {
        "name": "limit",
        "type": "integer",
        "required": false,
        "description": "Values returned per attribute (default 16); min/max/avg always cover every instance"
      },
      {
        "name": "summarize",
        "type": "boolean",
        "required": false,
        "description": "Include per-component min/max/avg (default true)"
      }
    ]
  },
  "remove_emitter_from_system": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      }
    ]
  },
  "remove_emitter_renderer": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "rendererIndex",
        "type": "integer",
        "required": true,
        "description": "Index of the renderer on the emitter"
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      }
    ]
  },
  "remove_niagara_dynamic_input": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "stackContext",
        "type": "string",
        "required": true,
        "description": "ParticleSpawn|ParticleUpdate|EmitterSpawn|EmitterUpdate"
      },
      {
        "name": "moduleName",
        "type": "string",
        "required": true,
        "description": "Name of the module function call node"
      },
      {
        "name": "inputName",
        "type": "string",
        "required": true,
        "description": "Module input pin name"
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      }
    ]
  },
  "remove_niagara_event_handler": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "eventName",
        "type": "string",
        "required": true,
        "description": "Event handler name"
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      }
    ]
  },
  "remove_niagara_module": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "stackContext",
        "type": "string",
        "required": true,
        "description": "ParticleSpawn|ParticleUpdate|EmitterSpawn|EmitterUpdate"
      },
      {
        "name": "moduleName",
        "type": "string",
        "required": true,
        "description": "Name of the module function call node"
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      }
    ]
  },
  "remove_niagara_simulation_stage": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "stageName",
        "type": "string",
        "required": true,
        "description": "Simulation stage name"
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      }
    ]
  },
  "remove_niagara_user_parameter": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Parameter name, with or without the User. prefix"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the system (default true)"
      }
    ]
  },
  "set_emitter_property": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name (default: the first emitter)"
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": true,
        "description": "Emitter property to set"
      },
      {
        "name": "value",
        "type": "any",
        "required": true,
        "description": "New value, as a string"
      }
    ]
  },
  "set_niagara_curve_data_interface": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "dataInterfacePath",
        "type": "string",
        "required": false,
        "description": "Exact object path of the data interface, as read_niagara_curve_data_interfaces lists it"
      },
      {
        "name": "nameContains",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring over the data interface's object name; must match one source data interface unless all=true"
      },
      {
        "name": "curves",
        "type": "object",
        "required": true,
        "description": "Curve name or channel (r g b a, x y z w, value) to [{time, value, interp: linear|constant|cubic}]; each listed curve's keys are replaced"
      },
      {
        "name": "all",
        "type": "boolean",
        "required": false,
        "description": "Write every source data interface that matches (default false)"
      },
      {
        "name": "compile",
        "type": "boolean",
        "required": false,
        "description": "Recompile the system so the change renders (default true)"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the system (default true)"
      }
    ]
  },
  "set_niagara_custom_hlsl": {
    "category": "niagara",
    "params": [
      {
        "name": "hlsl",
        "type": "string",
        "required": true,
        "description": "The new HLSL body"
      },
      {
        "name": "scriptPath",
        "type": "string",
        "required": false,
        "description": "NiagaraScript asset holding the CustomHLSL node"
      },
      {
        "name": "systemPath",
        "type": "string",
        "required": false,
        "description": "NiagaraSystem whose emitter stack holds the CustomHLSL node"
      },
      {
        "name": "stackContext",
        "type": "string",
        "required": false,
        "description": "Stack of the addressed system graph: ParticleSpawn|ParticleUpdate|EmitterSpawn|EmitterUpdate (default ParticleUpdate)"
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      },
      {
        "name": "nodeIndex",
        "type": "integer",
        "required": false,
        "description": "Which CustomHLSL node when the graph has several (default 0)"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "scriptPath"
          ],
          [
            "systemPath"
          ]
        ]
      }
    ]
  },
  "set_niagara_dynamic_input": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "stackContext",
        "type": "string",
        "required": true,
        "description": "ParticleSpawn|ParticleUpdate|EmitterSpawn|EmitterUpdate"
      },
      {
        "name": "moduleName",
        "type": "string",
        "required": true,
        "description": "Name of the module function call node"
      },
      {
        "name": "inputName",
        "type": "string",
        "required": true,
        "description": "Module input pin name"
      },
      {
        "name": "dynamicInputScript",
        "type": "string",
        "required": true,
        "description": "The dynamic-input NiagaraScript to wire in"
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      }
    ]
  },
  "set_niagara_module_enabled": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "stackContext",
        "type": "string",
        "required": true,
        "description": "ParticleSpawn|ParticleUpdate|EmitterSpawn|EmitterUpdate"
      },
      {
        "name": "moduleName",
        "type": "string",
        "required": true,
        "description": "Name of the module function call node"
      },
      {
        "name": "enabled",
        "type": "boolean",
        "required": true,
        "description": "The state to set"
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      }
    ]
  },
  "set_niagara_module_input": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "moduleName",
        "type": "string",
        "required": true,
        "description": "Name of the module function call node"
      },
      {
        "name": "inputName",
        "type": "string",
        "required": true,
        "description": "Module input pin name"
      },
      {
        "name": "value",
        "type": "any",
        "required": true,
        "description": "A scalar, [x,y,z], {x,y,z[,w]} or {r,g,b[,a]} (alpha defaults to 1); a gapped object, an empty array or a non-finite number is refused"
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      },
      {
        "name": "stackContext",
        "type": "string",
        "required": false,
        "description": "ParticleSpawn|ParticleUpdate|EmitterSpawn|EmitterUpdate|all (default all)"
      }
    ]
  },
  "set_niagara_module_input_link": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "stackContext",
        "type": "string",
        "required": true,
        "description": "ParticleSpawn|ParticleUpdate|EmitterSpawn|EmitterUpdate"
      },
      {
        "name": "moduleName",
        "type": "string",
        "required": true,
        "description": "Name of the module function call node"
      },
      {
        "name": "inputName",
        "type": "string",
        "required": true,
        "description": "Module input pin name"
      },
      {
        "name": "linkTo",
        "type": "string",
        "required": false,
        "description": "Parameter to read the input from, e.g. User.Tint or Particles.NormalizedAge"
      },
      {
        "name": "hlslExpression",
        "type": "string",
        "required": false,
        "description": "Inline HLSL expression whose value the input takes, e.g. Particles.NormalizedAge * 2"
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "linkTo"
          ],
          [
            "hlslExpression"
          ]
        ]
      }
    ]
  },
  "set_niagara_parameter": {
    "category": "niagara",
    "params": [
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Editor label of the actor holding the NiagaraComponent; a label naming several actors is refused"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Full actor object path, the unambiguous selector; wins over actorLabel"
      },
      {
        "name": "parameterName",
        "type": "string",
        "required": true,
        "description": "User parameter name"
      },
      {
        "name": "parameterType",
        "type": "string",
        "required": false,
        "description": "float (default) | vector | bool | int"
      },
      {
        "name": "value",
        "type": "any",
        "required": false,
        "description": "The value of a float, int or bool parameter"
      },
      {
        "name": "valueX",
        "type": "number",
        "required": false,
        "description": "X component of a vector parameter"
      },
      {
        "name": "valueY",
        "type": "number",
        "required": false,
        "description": "Y component of a vector parameter"
      },
      {
        "name": "valueZ",
        "type": "number",
        "required": false,
        "description": "Z component of a vector parameter"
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
      },
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "value"
          ],
          [
            "valueX",
            "valueY",
            "valueZ"
          ]
        ]
      }
    ]
  },
  "set_niagara_static_switch": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "moduleName",
        "type": "string",
        "required": true,
        "description": "Name of the module function call node"
      },
      {
        "name": "switchName",
        "type": "string",
        "required": true,
        "description": "Static switch input name"
      },
      {
        "name": "value",
        "type": "any",
        "required": true,
        "description": "Switch value, as a string"
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      },
      {
        "name": "stackContext",
        "type": "string",
        "required": false,
        "description": "ParticleSpawn|ParticleUpdate|EmitterSpawn|EmitterUpdate|all (default all)"
      }
    ]
  },
  "set_renderer_property": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "rendererIndex",
        "type": "integer",
        "required": false,
        "description": "Index of the renderer on the emitter (default 0)"
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": true,
        "description": "Renderer property to set"
      },
      {
        "name": "value",
        "type": "any",
        "required": true,
        "description": "New value: a bool, number or string, an asset path for an object property, or JSON for a struct, enum, name or array"
      },
      {
        "name": "emitterName",
        "type": "string",
        "required": false,
        "description": "Emitter handle name. Omit to address the emitter by emitterIndex"
      },
      {
        "name": "emitterIndex",
        "type": "number",
        "required": false,
        "description": "Emitter handle index, used when emitterName is omitted"
      }
    ]
  },
  "spawn_niagara_actor": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "location",
        "type": "vec3",
        "required": false,
        "description": "World location {x,y,z} (default origin)"
      },
      {
        "name": "rotation",
        "type": "rotator",
        "required": false,
        "description": "World rotation {pitch,yaw,roll}"
      },
      {
        "name": "label",
        "type": "string",
        "required": false,
        "description": "Editor label. Also the idempotency key: an existing actor with this label is reported rather than duplicated"
      },
      {
        "name": "activate",
        "type": "boolean",
        "required": false,
        "description": "Activate the system on spawn (default true) (#537)"
      }
    ]
  },
  "spawn_niagara_at_location": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      },
      {
        "name": "location",
        "type": "vec3",
        "required": false,
        "description": "World location {x,y,z} (default origin)"
      },
      {
        "name": "rotation",
        "type": "rotator",
        "required": false,
        "description": "World rotation {pitch,yaw,roll}"
      },
      {
        "name": "label",
        "type": "string",
        "required": false,
        "description": "Editor label. Also the idempotency key: an existing actor with this label is reported rather than duplicated"
      },
      {
        "name": "scaleX",
        "type": "number",
        "required": false,
        "description": "X scale of the spawned host actor (default 1)"
      },
      {
        "name": "scaleY",
        "type": "number",
        "required": false,
        "description": "Y scale of the spawned host actor (default 1)"
      },
      {
        "name": "scaleZ",
        "type": "number",
        "required": false,
        "description": "Z scale of the spawned host actor (default 1)"
      },
      {
        "name": "autoDestroy",
        "type": "boolean",
        "required": false,
        "description": "Destroy the spawned host actor once the system finishes (default false)"
      }
    ]
  },
  "validate_niagara_system": {
    "category": "niagara",
    "params": [
      {
        "name": "systemPath",
        "type": "string",
        "required": true,
        "description": "NiagaraSystem asset path",
        "aliases": [
          "assetPath"
        ]
      }
    ]
  }
};

/** Every key the spec'd niagara handlers declare, aliases included. */
export const schema: Record<string, z.ZodType> = {
  activate: z.boolean().optional().describe("Activate the system on spawn (default true) (#537)"),
  actorLabel: z.string().optional().describe("Editor label of the actor holding the NiagaraComponent; a label naming several actors is refused"),
  actorPath: z.string().optional().describe("Full actor object path, the unambiguous selector; wins over actorLabel"),
  advanceSimulation: z.boolean().optional().describe("Advance one tick before the first frame too (default false)"),
  all: z.boolean().optional().describe("Write every source data interface that matches (default false)"),
  assetPath: z.string().optional().describe("Alias for systemPath (add_emitter_renderer, add_emitter_to_system, add_niagara_event_handler, add_niagara_module, add_niagara_simulation_stage, add_niagara_user_parameter, compile_niagara_system, get_niagara_compiled_hlsl, inspect_data_interface, list_emitter_renderers, list_emitters_in_system, list_niagara_dynamic_inputs, list_niagara_module_inputs, list_niagara_static_switches, list_niagara_system_parameters, read_niagara_curve_data_interfaces, remove_emitter_from_system, remove_emitter_renderer, remove_niagara_dynamic_input, remove_niagara_event_handler, remove_niagara_module, remove_niagara_simulation_stage, remove_niagara_user_parameter, set_emitter_property, set_niagara_curve_data_interface, set_niagara_dynamic_input, set_niagara_module_enabled, set_niagara_module_input, set_niagara_module_input_link, set_niagara_static_switch, set_renderer_property, spawn_niagara_actor, spawn_niagara_at_location, validate_niagara_system). NiagaraEmitter asset path, or a NiagaraSystem asset path to read one of its emitters (get_emitter_info). NiagaraSystem asset path (get_niagara_info)"),
  attributeCaptureMode: z.string().optional().describe("All (default) | RenderingOnly | ExplicitAttributes"),
  attributes: z.array(z.string()).optional().describe("Attribute names to read. Bare (Position) or qualified (Particles.Position). Omit to list the layout only"),
  autoDestroy: z.boolean().optional().describe("Destroy the spawned host actor once the system finishes (default false)"),
  compile: z.boolean().optional().describe("Recompile the system so the change renders (default true)"),
  componentName: z.string().optional().describe("NiagaraComponent instance name when the actor holds several (default: the first)"),
  cursor: z.string().optional().describe("Resume a paged read: pass back the 'nextCursor' from the previous page, unmodified"),
  curves: z.record(z.string(), z.unknown()).optional().describe("Curve name or channel (r g b a, x y z w, value) to [{time, value, interp: linear|constant|cubic}]; each listed curve's keys are replaced"),
  dataInterfacePath: z.string().optional().describe("Exact object path of the data interface, as read_niagara_curve_data_interfaces lists it"),
  defaultValue: z.unknown().optional().describe("A number, a bool, [x,y,z(,w)], {x,y,z(,w)} or {r,g,b(,a)}; default zero (alpha 1)"),
  dynamicInputScript: z.string().optional().describe("The dynamic-input NiagaraScript to wire in"),
  emitterIndex: z.number().optional().describe("Emitter handle index, used when emitterName is omitted"),
  emitterName: z.string().optional().describe("Emitter handle name. Omit to address the emitter by emitterIndex (add_emitter_renderer, add_niagara_event_handler, add_niagara_module, add_niagara_simulation_stage, get_emitter_info, get_niagara_compiled_hlsl, get_niagara_custom_hlsl, list_emitter_renderers, list_niagara_dynamic_inputs, list_niagara_module_inputs, list_niagara_static_switches, read_niagara_curve_data_interfaces, remove_emitter_from_system, remove_emitter_renderer, remove_niagara_dynamic_input, remove_niagara_event_handler, remove_niagara_module, remove_niagara_simulation_stage, set_niagara_curve_data_interface, set_niagara_custom_hlsl, set_niagara_dynamic_input, set_niagara_module_enabled, set_niagara_module_input, set_niagara_module_input_link, set_niagara_static_switch, set_renderer_property). Emitter to read (default: the only emitter; required when there are several) (read_niagara_sim_cache). Emitter handle name (default: the first emitter) (set_emitter_property)"),
  emitterPath: z.string().optional().describe("NiagaraEmitter asset to add"),
  emitters: z.array(z.object({ path: z.string().describe("NiagaraEmitter asset path, e.g. /Game/VFX/E_Fire") })).optional().describe("Emitters to add; one that does not load is skipped"),
  enabled: z.boolean().optional().describe("Create the stage enabled (default true) (add_niagara_simulation_stage). The state to set (set_niagara_module_enabled)"),
  eventName: z.string().optional().describe("Event handler name"),
  explicitAttributes: z.array(z.string()).optional().describe("With ExplicitAttributes: names written Emitter.Particles.Attribute"),
  force: z.boolean().optional().describe("Recompile even when nothing looks dirty (default true)"),
  frameIndex: z.number().int().optional().describe("Frame to read (default 0)"),
  frames: z.number().int().optional().describe("Frames to record, 1..120 (default 1). Every frame after the first advances the simulation by tickDelta"),
  hlsl: z.string().optional().describe("Body of the module's CustomHLSL node; its pins are parsed from it (create_niagara_module_from_hlsl). The new HLSL body (set_niagara_custom_hlsl)"),
  hlslExpression: z.string().optional().describe("Inline HLSL expression whose value the input takes, e.g. Particles.NormalizedAge * 2"),
  includeCompiled: z.boolean().optional().describe("Also list the compiled scripts' cached copies (default false)"),
  includeGpuShaders: z.boolean().optional().describe("Also wait for GPU shader compilation to finish (default false)"),
  includeKeys: z.boolean().optional().describe("Return every key of every curve (default true)"),
  inherit: z.boolean().optional().describe("Make a child that tracks templatePath instead of a copy (default false)"),
  inputName: z.string().optional().describe("Module input pin name"),
  inputs: z.array(z.object({ name: z.string().describe("Pin name"), type: z.string().optional().describe("HLSL type (default float)") })).optional().describe("Requested inputs, counted back as requestedInputs; the pins come from the HLSL body (create_niagara_module_from_hlsl). Inputs declared on a pass-through CustomHLSL node (create_scratch_module)"),
  label: z.string().optional().describe("Editor label. Also the idempotency key: an existing actor with this label is reported rather than duplicated"),
  limit: z.number().int().optional().describe("Rows to return on this page (default 200, max 2000) (list_niagara_modules, list_niagara_systems). Values returned per attribute (default 16); min/max/avg always cover every instance (read_niagara_sim_cache)"),
  linkTo: z.string().optional().describe("Parameter to read the input from, e.g. User.Tint or Particles.NormalizedAge"),
  location: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("World location {x,y,z} (default origin)"),
  moduleName: z.string().optional().describe("Only this module (default: every module) (list_niagara_dynamic_inputs, list_niagara_module_inputs, list_niagara_static_switches). Name of the module function call node (remove_niagara_dynamic_input, remove_niagara_module, set_niagara_dynamic_input, set_niagara_module_enabled, set_niagara_module_input, set_niagara_module_input_link, set_niagara_static_switch)"),
  moduleScript: z.string().optional().describe("Stock module script path, e.g. /Niagara/Modules/Emitter/SpawnRate"),
  name: z.string().optional().describe("Parameter name, with or without the User. prefix (add_niagara_user_parameter, remove_niagara_user_parameter). Emitter asset name (create_niagara_emitter). Module script asset name (create_niagara_module_from_hlsl, create_scratch_module). System asset name (create_niagara_system, create_niagara_system_from_spec)"),
  nameContains: z.string().optional().describe("Case-insensitive substring over the data interface's object name, e.g. ColorFromCurve (read_niagara_curve_data_interfaces). Case-insensitive substring over the data interface's object name; must match one source data interface unless all=true (set_niagara_curve_data_interface)"),
  nodeIndex: z.number().int().optional().describe("Only this CustomHLSL node (default: every one in the graph) (get_niagara_custom_hlsl). Which CustomHLSL node when the graph has several (default 0) (set_niagara_custom_hlsl)"),
  onConflict: z.string().optional().describe("When the asset already exists: skip (default) returns it untouched | error refuses; it never overwrites"),
  outputs: z.array(z.object({ name: z.string().describe("Pin name"), type: z.string().optional().describe("HLSL type (default float)") })).optional().describe("Requested outputs, counted back as requestedOutputs; the pins come from the HLSL body (create_niagara_module_from_hlsl). Outputs declared on a pass-through CustomHLSL node (create_scratch_module)"),
  packagePath: z.string().optional().describe("Folder for the new emitter (default /Game/VFX) (create_niagara_emitter). Folder for the new module (default /Game/VFX/Modules) (create_niagara_module_from_hlsl). Folder for the new system (default /Game/VFX) (create_niagara_system, create_niagara_system_from_spec). Folder for the new module (default /Game/VFX) (create_scratch_module)"),
  parameterName: z.string().optional().describe("User parameter name"),
  parameterType: z.string().optional().describe("float (default) | vector | bool | int"),
  path: z.string().optional().describe("Alias for assetPath"),
  pathFilter: z.string().optional().describe("Case-sensitive substring of the module script object path, applied to the whole set before paging"),
  pieInstance: z.number().int().min(0).optional().describe("Which PIE world when world is pie: 0 = server or primary, 1..N = clients"),
  propertyName: z.string().optional().describe("Emitter property to set (set_emitter_property). Renderer property to set (set_renderer_property)"),
  rendererIndex: z.number().int().optional().describe("Index of the renderer on the emitter (remove_emitter_renderer). Index of the renderer on the emitter (default 0) (set_renderer_property)"),
  rendererType: z.string().optional().describe("sprite|mesh|ribbon or full class name"),
  rotation: z.object({ pitch: z.number(), yaw: z.number(), roll: z.number() }).optional().describe("World rotation {pitch,yaw,roll}"),
  save: z.boolean().optional().describe("Save the system (default true)"),
  scaleX: z.number().optional().describe("X scale of the spawned host actor (default 1)"),
  scaleY: z.number().optional().describe("Y scale of the spawned host actor (default 1)"),
  scaleZ: z.number().optional().describe("Z scale of the spawned host actor (default 1)"),
  scriptPath: z.string().optional().describe("NiagaraScript asset holding the CustomHLSL node"),
  simCachePath: z.string().optional().describe("simCachePath from capture_niagara_sim_cache, or a NiagaraSimCache asset path"),
  sourceEmitterId: z.string().optional().describe("Id of the emitter whose events this handler listens to (default: this emitter)"),
  stackContext: z.string().optional().describe("ParticleSpawn|ParticleUpdate|EmitterSpawn|EmitterUpdate (add_niagara_module, remove_niagara_dynamic_input, remove_niagara_module, set_niagara_dynamic_input, set_niagara_module_enabled, set_niagara_module_input_link). Stack of the addressed system graph: ParticleSpawn|ParticleUpdate|EmitterSpawn|EmitterUpdate (default ParticleUpdate) (get_niagara_custom_hlsl, set_niagara_custom_hlsl). ParticleSpawn|ParticleUpdate|EmitterSpawn|EmitterUpdate|all (default all) (list_niagara_dynamic_inputs, list_niagara_module_inputs, list_niagara_static_switches, set_niagara_module_input, set_niagara_static_switch)"),
  stageName: z.string().optional().describe("Simulation stage name"),
  summarize: z.boolean().optional().describe("Include per-component min/max/avg (default true)"),
  switchName: z.string().optional().describe("Static switch input name"),
  systemPath: z.string().optional().describe("NiagaraSystem asset path (add_emitter_renderer, add_emitter_to_system, add_niagara_event_handler, add_niagara_module, add_niagara_simulation_stage, add_niagara_user_parameter, compile_niagara_system, get_niagara_compiled_hlsl, inspect_data_interface, list_emitter_renderers, list_emitters_in_system, list_niagara_dynamic_inputs, list_niagara_module_inputs, list_niagara_static_switches, list_niagara_system_parameters, read_niagara_curve_data_interfaces, remove_emitter_from_system, remove_emitter_renderer, remove_niagara_dynamic_input, remove_niagara_event_handler, remove_niagara_module, remove_niagara_simulation_stage, remove_niagara_user_parameter, set_emitter_property, set_niagara_curve_data_interface, set_niagara_dynamic_input, set_niagara_module_enabled, set_niagara_module_input, set_niagara_module_input_link, set_niagara_static_switch, set_renderer_property, spawn_niagara_actor, spawn_niagara_at_location, validate_niagara_system). NiagaraSystem whose emitter to read, picked by emitterName or emitterIndex (get_emitter_info). NiagaraSystem whose emitter stack holds the CustomHLSL node (get_niagara_custom_hlsl, set_niagara_custom_hlsl). Alias for assetPath (get_niagara_info)"),
  targetIndex: z.number().int().optional().describe("Stack insert position; -1 (default) appends"),
  templatePath: z.string().optional().describe("Emitter asset to copy as the starting point (default: the empty emitter with the standard modules and a sprite renderer)"),
  tickDelta: z.number().optional().describe("Seconds per advanced tick (default 1/60)"),
  type: z.string().optional().describe("float (default) | int | bool | vector2 | vector | position | vector4 | color"),
  value: z.unknown().optional().describe("New value, as a string (set_emitter_property). A scalar, [x,y,z], {x,y,z[,w]} or {r,g,b[,a]} (alpha defaults to 1); a gapped object, an empty array or a non-finite number is refused (set_niagara_module_input). The value of a float, int or bool parameter (set_niagara_parameter). Switch value, as a string (set_niagara_static_switch). New value: a bool, number or string, an asset path for an object property, or JSON for a struct, enum, name or array (set_renderer_property)"),
  valueX: z.number().optional().describe("X component of a vector parameter"),
  valueY: z.number().optional().describe("Y component of a vector parameter"),
  valueZ: z.number().optional().describe("Z component of a vector parameter"),
  world: z.string().optional().describe("World scope: editor (default) | pie"),
};

/** Declare an action for a spec'd bridge method: effect, summary, method. */
export const specBp = makeSpecBp(handlerSpecs);
