// @session independent: Generated parameter declarations from the recorded C++ specs; data only, with no editor state.
// GENERATED FILE - do not edit.
//
// Written by scripts/generate-handler-specs.mjs from tests/golden/handler-specs.json,
// which is recorded from the parameter specs the C++ handlers register with
// (npm run specs:record). To change a parameter, change its RegisterHandler
// spec, re-record, and regenerate (#1057).
import { z } from "zod";
import { makeSpecBp, type HandlerSpecs } from "../../surface/handler-spec.js";

/** The recorded contract of every spec'd editor handler. */
export const handlerSpecs: HandlerSpecs = {
  "add_python_path": {
    "category": "editor",
    "params": [
      {
        "name": "path",
        "type": "string",
        "required": true,
        "description": "Absolute path of an existing folder to put on sys.path"
      },
      {
        "name": "owner",
        "type": "string",
        "required": false,
        "description": "Name of what owns the path; remove_python_path with only owner removes all of its paths"
      },
      {
        "name": "mountPointRoot",
        "type": "string",
        "required": false,
        "description": "Package root, such as /MyPlugin/Python/Extra, that gives Python types generated from this path stable names"
      }
    ]
  },
  "add_sequence_section": {
    "category": "editor",
    "params": [
      {
        "name": "sequencePath",
        "type": "string",
        "required": true,
        "description": "Level Sequence asset path",
        "aliases": [
          "assetPath",
          "path"
        ]
      },
      {
        "name": "trackType",
        "type": "string",
        "required": true,
        "description": "Transform | Float | SkeletalAnimation | CameraCut | Audio | Event | Fade | MaterialParameterCollection, or a track class name"
      },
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
        "name": "startSeconds",
        "type": "number",
        "required": false,
        "description": "Section start in seconds"
      },
      {
        "name": "endSeconds",
        "type": "number",
        "required": false,
        "description": "Section end in seconds (default one second after the start)"
      },
      {
        "name": "cameraActorLabel",
        "type": "string",
        "required": false,
        "description": "Camera actor to bind a CameraCut section to"
      },
      {
        "name": "cameraActorPath",
        "type": "string",
        "required": false,
        "description": "Full object path of the camera actor. Wins over cameraActorLabel"
      },
      {
        "name": "materialParameterCollection",
        "type": "string",
        "required": false,
        "description": "Material Parameter Collection asset a MaterialParameterCollection track animates (required for that track type)"
      },
      {
        "name": "animation",
        "type": "string",
        "required": false,
        "description": "AnimSequence, AnimComposite or AnimStreamable a SkeletalAnimation section plays. Without endSeconds the section spans the clip after offsets and play rate"
      },
      {
        "name": "startFrameOffset",
        "type": "integer",
        "required": false,
        "description": "SkeletalAnimation only: ticks (the sequence's tick resolution, 24000/s by default) trimmed from the clip's start. Half a display frame samples a Step-interpolated clip inside each key"
      },
      {
        "name": "endFrameOffset",
        "type": "integer",
        "required": false,
        "description": "SkeletalAnimation only: ticks trimmed from the clip's end"
      },
      {
        "name": "playRate",
        "type": "number",
        "required": false,
        "description": "SkeletalAnimation only: clip play rate, above 0 (default 1)"
      }
    ]
  },
  "add_sequence_track": {
    "category": "editor",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Level Sequence asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "trackType",
        "type": "string",
        "required": true,
        "description": "Transform | Float | SkeletalAnimation | CameraCut | Audio | Event | Fade | MaterialParameterCollection, or a track class name"
      },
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
        "name": "materialParameterCollection",
        "type": "string",
        "required": false,
        "description": "Material Parameter Collection asset a MaterialParameterCollection track animates (required for that track type)"
      }
    ]
  },
  "add_trace_bookmark": {
    "category": "editor",
    "params": [
      {
        "name": "bookmarkName",
        "type": "string",
        "required": true,
        "description": "Label for the timeline marker"
      }
    ],
    "contractExempt": "writes a bookmark into the running trace"
  },
  "analyze_insights_trace": {
    "category": "editor",
    "params": [
      {
        "name": "file",
        "type": "string",
        "required": false,
        "description": ".utrace to analyse, absolute or relative to Saved/Profiling (default the newest .utrace there)"
      },
      {
        "name": "startSeconds",
        "type": "number",
        "required": false,
        "description": "Window start, seconds from the start of the trace (default 0)"
      },
      {
        "name": "endSeconds",
        "type": "number",
        "required": false,
        "description": "Window end, seconds from the start of the trace (default the end)"
      },
      {
        "name": "hitchThresholdMs",
        "type": "number",
        "required": false,
        "description": "A frame at or over this many milliseconds is a hitch (default 50)"
      },
      {
        "name": "worstFrames",
        "type": "integer",
        "required": false,
        "description": "Slowest frames to list with their top timers (default 10, max 50)"
      },
      {
        "name": "topTimers",
        "type": "integer",
        "required": false,
        "description": "Timers to list over the window (default 20, max 200)"
      },
      {
        "name": "timersPerFrame",
        "type": "integer",
        "required": false,
        "description": "Timers listed per worst frame, by exclusive time (default 5, max 20)"
      },
      {
        "name": "maxHitches",
        "type": "integer",
        "required": false,
        "description": "Hitch rows returned; count covers them all (default 50, max 500)"
      },
      {
        "name": "maxBookmarks",
        "type": "integer",
        "required": false,
        "description": "Bookmark rows returned; count covers them all (default 100, max 1000)"
      },
      {
        "name": "threads",
        "type": "string",
        "required": false,
        "description": "game (default): timers on the game thread only | all: every CPU thread",
        "enum": [
          "game",
          "all"
        ]
      },
      {
        "name": "timerSort",
        "type": "string",
        "required": false,
        "description": "Order of topTimers: inclusive (default) or exclusive time",
        "enum": [
          "inclusive",
          "exclusive"
        ]
      },
      {
        "name": "frameType",
        "type": "string",
        "required": false,
        "description": "Frames to measure: game (default) or rendering",
        "enum": [
          "game",
          "rendering"
        ]
      },
      {
        "name": "dumpToFile",
        "type": "boolean",
        "required": false,
        "description": "Write the full analysis to a JSON file and return the headline numbers with its path (default false)"
      },
      {
        "name": "outputPath",
        "type": "string",
        "required": false,
        "description": "File for dumpToFile; relative paths resolve under Saved/ (default Saved/UE_MCP/TraceAnalysis/<trace>.analysis.json)"
      }
    ]
  },
  "begin_editor_transaction": {
    "category": "editor",
    "params": [
      {
        "name": "description",
        "type": "string",
        "required": false,
        "description": "Undo-stack label for the transaction (default MCP Edit)",
        "aliases": [
          "label"
        ]
      }
    ],
    "contractExempt": "opens an undo transaction"
  },
  "begin_profile_region": {
    "category": "editor",
    "params": [
      {
        "name": "regionName",
        "type": "string",
        "required": true,
        "description": "Name the bracket is keyed by; end_profile_region closes it"
      },
      {
        "name": "regionCategory",
        "type": "string",
        "required": false,
        "description": "Category shown alongside the region in Unreal Insights"
      }
    ],
    "contractExempt": "opens a profiling region"
  },
  "build_all": {
    "category": "editor",
    "params": [],
    "contractExempt": "builds geometry, lighting, paths and HLODs"
  },
  "build_geometry": {
    "category": "editor",
    "params": [],
    "contractExempt": "rebuilds BSP geometry"
  },
  "build_hlod": {
    "category": "editor",
    "params": [],
    "contractExempt": "builds HLODs"
  },
  "build_lighting": {
    "category": "editor",
    "params": [
      {
        "name": "quality",
        "type": "string",
        "required": false,
        "description": "Preview (default) | Medium | High | Production"
      }
    ],
    "contractExempt": "builds lighting for the open level"
  },
  "cancel_editor_transaction": {
    "category": "editor",
    "params": [
      {
        "name": "index",
        "type": "number",
        "required": false,
        "description": "Which open transaction to cancel (default 0)"
      }
    ],
    "contractExempt": "cancels the open undo transaction and restores what it touched"
  },
  "cancel_mesh_studio_render": {
    "category": "editor",
    "params": [
      {
        "name": "jobId",
        "type": "string",
        "required": true,
        "description": "Job id returned by render_mesh_studio; already-finished jobs are returned unchanged"
      }
    ]
  },
  "capture_scene_png": {
    "category": "editor",
    "params": [
      {
        "name": "outputPath",
        "type": "string",
        "required": false,
        "description": "Absolute or project-relative PNG path to write; required when starting a capture",
        "aliases": [
          "filename"
        ]
      },
      {
        "name": "captureId",
        "type": "string",
        "required": false,
        "description": "Query the latest warm capture instead of starting one; outputPath must be omitted"
      },
      {
        "name": "cancel",
        "type": "boolean",
        "required": false,
        "description": "With captureId, cancel an active warm capture and release its transient resources (default false)"
      },
      {
        "name": "warmupFrames",
        "type": "number",
        "required": false,
        "description": "0 (default) keeps synchronous capture; 1-240 starts a tick-driven normal-streaming capture and returns captureId"
      },
      {
        "name": "warmupTimeoutSeconds",
        "type": "number",
        "required": false,
        "description": "Warm capture deadline checked between frames and before export, 1-120 seconds (default 60)"
      },
      {
        "name": "location",
        "type": "vec3",
        "required": false,
        "description": "Camera location"
      },
      {
        "name": "rotation",
        "type": "rotator",
        "required": false,
        "description": "Camera rotation"
      },
      {
        "name": "captureTransform",
        "type": "object",
        "required": false,
        "description": "Camera pose as one object, the shape epic_capture_viewport takes. Each field conflicts with the matching top-level location or rotation",
        "fields": [
          {
            "name": "location",
            "type": "vec3",
            "required": false,
            "description": "Camera location"
          },
          {
            "name": "rotation",
            "type": "rotator",
            "required": false,
            "description": "Camera rotation"
          },
          {
            "name": "scale",
            "type": "vec3",
            "required": false,
            "description": "Accepted for shape compatibility; a camera has no scale, so it is not applied"
          }
        ]
      },
      {
        "name": "bakeSkyLight",
        "type": "boolean",
        "required": false,
        "description": "Bake Real Time Capture sky lights statically for this capture and restore them after. Default: only when no editor window is drawing (minimized), since only a main view refreshes them"
      },
      {
        "name": "focusActorLabel",
        "type": "string",
        "required": false,
        "description": "Frame the camera on this actor's bounds"
      },
      {
        "name": "focusActorPath",
        "type": "string",
        "required": false,
        "description": "Full object path of the actor to frame. Wins over focusActorLabel"
      },
      {
        "name": "focusDirection",
        "type": "vec3",
        "required": false,
        "description": "Framing direction from the focus actor (default front and above)"
      },
      {
        "name": "focusMargin",
        "type": "number",
        "required": false,
        "description": "Positive bounds fill margin; higher pulls back (default 1.5)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor | pie (default pie while PIE runs, else editor)"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
        "minimum": 0
      },
      {
        "name": "width",
        "type": "number",
        "required": false,
        "description": "Capture width in pixels (default 1280)"
      },
      {
        "name": "height",
        "type": "number",
        "required": false,
        "description": "Capture height in pixels (default 720)"
      },
      {
        "name": "fov",
        "type": "number",
        "required": false,
        "description": "Capture FOV in degrees, greater than 0 and less than 180 (default 90)"
      },
      {
        "name": "fullyLoadTextures",
        "type": "boolean",
        "required": false,
        "description": "Stream textures in and flush the render thread before the capture (default true)"
      }
    ],
    "contractExempt": "spawns a capture actor and writes an image file"
  },
  "capture_screenshot": {
    "category": "editor",
    "params": [
      {
        "name": "filename",
        "type": "string",
        "required": true,
        "description": "Image path to write: absolute, or relative to the project folder (Saved/Renders/shot.png). A bare file name with no folder lands in Saved/Screenshots. .png is appended without an image extension",
        "aliases": [
          "outputPath"
        ]
      },
      {
        "name": "target",
        "type": "string",
        "required": false,
        "description": "auto (default) | pie | editor | window"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
        "minimum": 0
      },
      {
        "name": "worldPath",
        "type": "string",
        "required": false,
        "description": "Exact PIE UWorld path or name to capture"
      }
    ],
    "contractExempt": "writes an image file"
  },
  "check_for_crashes": {
    "category": "editor",
    "params": []
  },
  "clear_dialog_policy": {
    "category": "editor",
    "params": [
      {
        "name": "pattern",
        "type": "string",
        "required": false,
        "description": "Exact pattern of the policy to clear; omit to clear every policy"
      }
    ]
  },
  "close_sequence": {
    "category": "editor",
    "params": [],
    "contractExempt": "closes the open Sequencer"
  },
  "close_window": {
    "category": "editor",
    "params": [
      {
        "name": "windowId",
        "type": "integer",
        "required": true,
        "description": "Window to close, by the id list_windows reported"
      }
    ],
    "contractExempt": "closes an open editor window"
  },
  "configure_pie": {
    "category": "editor",
    "params": [
      {
        "name": "numClients",
        "type": "number",
        "required": false,
        "description": "Number of PIE clients"
      },
      {
        "name": "netMode",
        "type": "string",
        "required": false,
        "description": "standalone | listen | client"
      },
      {
        "name": "runUnderOneProcess",
        "type": "boolean",
        "required": false,
        "description": "Run every client in the editor process"
      },
      {
        "name": "launchSeparateServer",
        "type": "boolean",
        "required": false,
        "description": "Launch a separate dedicated server"
      },
      {
        "name": "newWindowWidth",
        "type": "number",
        "required": false,
        "description": "Play-in-New-Window width"
      },
      {
        "name": "newWindowHeight",
        "type": "number",
        "required": false,
        "description": "Play-in-New-Window height"
      },
      {
        "name": "clientWindowWidth",
        "type": "number",
        "required": false,
        "description": "Width of each additional multiplayer client window"
      },
      {
        "name": "clientWindowHeight",
        "type": "number",
        "required": false,
        "description": "Height of each additional multiplayer client window"
      },
      {
        "name": "newWindowPosition",
        "type": "object",
        "required": false,
        "description": "Screen position of a new PIE window; setting it turns centerNewWindow off unless that is also passed",
        "fields": [
          {
            "name": "x",
            "type": "number",
            "required": true,
            "description": "Screen X in pixels"
          },
          {
            "name": "y",
            "type": "number",
            "required": true,
            "description": "Screen Y in pixels"
          }
        ]
      },
      {
        "name": "centerNewWindow",
        "type": "boolean",
        "required": false,
        "description": "Center new PIE windows; false places them at newWindowPosition"
      },
      {
        "name": "playMode",
        "type": "string",
        "required": false,
        "description": "viewport | new_window | standalone: where the Play button and every bridge PIE launch play. Actions that drive the PIE world play in the viewport when this is standalone"
      }
    ],
    "contractExempt": "writes the editor's Play settings"
  },
  "cook_content": {
    "category": "editor",
    "params": [
      {
        "name": "platform",
        "type": "string",
        "required": false,
        "description": "Target platform (default Windows)"
      }
    ],
    "contractExempt": "starts a content cook"
  },
  "create_level_sequence": {
    "category": "editor",
    "params": [
      {
        "name": "name",
        "type": "string",
        "required": true,
        "description": "Name of the new Level Sequence asset"
      },
      {
        "name": "packagePath",
        "type": "string",
        "required": false,
        "description": "Destination folder (default /Game/Cinematics)"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the asset already exists: skip (default) returns it untouched | error refuses; it never overwrites"
      },
      {
        "name": "displayRate",
        "type": "any",
        "required": false,
        "description": "Display rate: frames per second (24, 30, 60; 23.976, 29.97 and 59.94 map to the NTSC rates) or {numerator, denominator}. Bakes and display frames sample at this rate"
      }
    ],
    "contractExempt": "creates a Level Sequence asset"
  },
  "create_new_level": {
    "category": "editor",
    "params": [
      {
        "name": "levelPath",
        "type": "string",
        "required": true,
        "description": "Long package path of the new level, e.g. /Game/Maps/MyLevel. Validated before the engine is asked"
      },
      {
        "name": "templateLevel",
        "type": "string",
        "required": false,
        "description": "Level to copy; omit, Empty or None for a blank level"
      },
      {
        "name": "onConflict",
        "type": "string",
        "required": false,
        "description": "When the level exists: skip (default) returns it untouched, error refuses"
      },
      {
        "name": "worldPartition",
        "type": "boolean",
        "required": false,
        "description": "Create a blank World Partition level with one file per actor (default false); a templateLevel decides this itself"
      },
      {
        "name": "saveFirst",
        "type": "boolean",
        "required": false,
        "description": "Save the open map and its dirty external actor packages before replacing it (default false)"
      },
      {
        "name": "discardUnsaved",
        "type": "boolean",
        "required": false,
        "description": "Replace the open map even though it has unsaved changes, discarding them (default false)"
      },
      {
        "name": "endPIE",
        "type": "boolean",
        "required": false,
        "description": "End a running play session (Play, Simulate, ejected or queued) and create the level; without it the call is refused while one is up (default false)"
      }
    ],
    "contractExempt": "creates and opens a level"
  },
  "describe_object": {
    "category": "editor",
    "params": [
      {
        "name": "objectPath",
        "type": "string",
        "required": true,
        "description": "Object, asset, class or Blueprint path. A class or Blueprint resolves to its default object",
        "aliases": [
          "path",
          "assetPath"
        ]
      },
      {
        "name": "includeProperties",
        "type": "boolean",
        "required": false,
        "description": "Include reflected property metadata (default true)"
      },
      {
        "name": "includeValues",
        "type": "boolean",
        "required": false,
        "description": "Include current property values (default false)"
      },
      {
        "name": "propertyNames",
        "type": "array",
        "required": false,
        "description": "Dotted or indexed property paths to report instead of every property",
        "items": "string"
      }
    ]
  },
  "discard_dirty": {
    "category": "editor",
    "params": [
      {
        "name": "packages",
        "type": "array",
        "required": true,
        "description": "Long package names to clear, as editor(list_dirty_packages) reports them (e.g. /Engine/Maps/Entry). Only these are touched",
        "items": "string"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report what would happen to each package and clear nothing (default false)",
        "default": false
      },
      {
        "name": "allowContent",
        "type": "boolean",
        "required": false,
        "description": "Also clear project and plugin content, including never-saved /Temp maps, whose unsaved edits are then lost when the editor closes (default false)"
      }
    ]
  },
  "dump_sequence_keys": {
    "category": "editor",
    "params": [
      {
        "name": "paths",
        "type": "array",
        "required": true,
        "description": "Level Sequences to dump (1 to 2000)",
        "items": "string"
      },
      {
        "name": "outputPath",
        "type": "string",
        "required": true,
        "description": "JSON file to write, absolute or project-relative"
      }
    ]
  },
  "dump_tool_menus": {
    "category": "editor",
    "params": [
      {
        "name": "menuPath",
        "type": "string",
        "required": false,
        "description": "One menu, with every section and entry (e.g. ContentBrowser.ToolBar, LevelEditor.MainMenu.Window)"
      },
      {
        "name": "namePattern",
        "type": "string",
        "required": false,
        "description": "Filter the registered menu names by wildcard or substring"
      },
      {
        "name": "includeEntries",
        "type": "boolean",
        "required": false,
        "description": "Also list sections and entries for every matched menu (default false)"
      },
      {
        "name": "limit",
        "type": "number",
        "required": false,
        "description": "Most menus to return (default 200)"
      }
    ]
  },
  "end_editor_transaction": {
    "category": "editor",
    "params": [],
    "contractExempt": "commits the open undo transaction"
  },
  "end_profile_region": {
    "category": "editor",
    "params": [
      {
        "name": "regionName",
        "type": "string",
        "required": true,
        "description": "Name the region was opened under"
      }
    ]
  },
  "execute_command": {
    "category": "editor",
    "params": [
      {
        "name": "command",
        "type": "string",
        "required": false,
        "description": "Console command to run"
      },
      {
        "name": "commands",
        "type": "array",
        "required": false,
        "description": "Several console commands, run in order in the same world; results[] reports each one",
        "items": "string"
      },
      {
        "name": "continueOnError",
        "type": "boolean",
        "required": false,
        "description": "With commands: keep going after a command fails (default false, stop at the first failure)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "editor (default) | pie | auto: pie runs it as a PIE player, through that player's console, cheat manager and world"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
        "minimum": 0
      },
      {
        "name": "playerIndex",
        "type": "number",
        "required": false,
        "description": "Local player whose console runs a PIE command (default 0)"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "command"
          ],
          [
            "commands"
          ]
        ]
      }
    ],
    "contractExempt": "runs a console command"
  },
  "find_object": {
    "category": "editor",
    "params": [
      {
        "name": "objectPath",
        "type": "string",
        "required": false,
        "description": "Check one path: reports found and isValid rather than failing when it is gone. Wins over the search filters"
      },
      {
        "name": "className",
        "type": "string",
        "required": false,
        "description": "Class to search for: a short name, a /Script path, a generated class name (WBP_Hud_C) or a Blueprint asset path"
      },
      {
        "name": "nameContains",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring of the object name"
      },
      {
        "name": "outerPath",
        "type": "string",
        "required": false,
        "description": "Only objects somewhere under this outer, such as one level or world"
      },
      {
        "name": "exactClass",
        "type": "boolean",
        "required": false,
        "description": "Match className exactly instead of including subclasses (default false)"
      },
      {
        "name": "includeDefaults",
        "type": "boolean",
        "required": false,
        "description": "Include class default objects and archetypes (default false)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: any (default) | editor | pie. A scoped search includes objects outered to that world's GameInstance or LocalPlayers (UMG widgets, LocalPlayer subsystems)"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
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
        "type": "number",
        "required": false,
        "description": "Objects on this page (default 50, max 1000)"
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "objectPath"
          ],
          [
            "className"
          ],
          [
            "nameContains"
          ]
        ]
      }
    ]
  },
  "focus_viewport_on_actor": {
    "category": "editor",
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
  "get_build_status": {
    "category": "editor",
    "params": []
  },
  "get_crash_info": {
    "category": "editor",
    "params": [
      {
        "name": "crashFolder",
        "type": "string",
        "required": true,
        "description": "Crash folder name, as list_crashes reports it"
      }
    ]
  },
  "get_cvars": {
    "category": "editor",
    "params": [
      {
        "name": "name",
        "type": "string",
        "required": false,
        "description": "Console variable to read"
      },
      {
        "name": "names",
        "type": "array",
        "required": false,
        "description": "Console variables to read",
        "items": "string"
      },
      {
        "name": "pattern",
        "type": "string",
        "required": false,
        "description": "Substring matched against every registered console variable. Pass at least one of name, names and pattern"
      },
      {
        "name": "limit",
        "type": "number",
        "required": false,
        "description": "Max rows for a pattern search (default 100, max 1000)"
      }
    ]
  },
  "get_dialog_policy": {
    "category": "editor",
    "params": []
  },
  "get_editor_performance_stats": {
    "category": "editor",
    "params": []
  },
  "get_frame_timing": {
    "category": "editor",
    "params": [
      {
        "name": "cpuGpuMarginPercent",
        "type": "number",
        "required": false,
        "description": "How far ahead one side must be before the frame is called bound by it (default 10)"
      }
    ]
  },
  "get_insights_trace_status": {
    "category": "editor",
    "params": []
  },
  "get_mesh_studio_render": {
    "category": "editor",
    "params": [
      {
        "name": "jobId",
        "type": "string",
        "required": true,
        "description": "Job id returned by render_mesh_studio"
      }
    ]
  },
  "get_message_log": {
    "category": "editor",
    "params": [
      {
        "name": "logName",
        "type": "string",
        "required": false,
        "description": "Listing to read (MapCheck, AssetCheck, PIE, LoadErrors...); omit to list the registered ones"
      },
      {
        "name": "maxLines",
        "type": "integer",
        "required": false,
        "description": "Messages to return (default 200)"
      },
      {
        "name": "severity",
        "type": "string",
        "required": false,
        "description": "Severity-name substring: Error | Warning | PerformanceWarning | Info"
      }
    ]
  },
  "get_object_properties": {
    "category": "editor",
    "params": [
      {
        "name": "objectPath",
        "type": "string",
        "required": false,
        "description": "Object path of the live instance. Wins over target"
      },
      {
        "name": "target",
        "type": "string",
        "required": false,
        "description": "gameinstance | gamemode | gamestate | playercontroller | playerpawn | subsystem"
      },
      {
        "name": "subsystemClass",
        "type": "string",
        "required": false,
        "description": "Subsystem class name or /Script path, with target=subsystem: world, game instance, local player (by playerIndex), engine or editor"
      },
      {
        "name": "playerIndex",
        "type": "number",
        "required": false,
        "description": "Player index for target=playercontroller, playerpawn, or a LocalPlayer subsystem (default 0)"
      },
      {
        "name": "propertyPath",
        "type": "string",
        "required": false,
        "description": "Dotted chain of object-reference properties followed from objectPath or target to the object actually used, e.g. GameSettings.Game Settings; a segment may index an array (Items[2]) or name a component on an actor"
      },
      {
        "name": "propertyNames",
        "type": "array",
        "required": false,
        "description": "Only these properties. The Details-panel spelling is accepted, and a dotted or indexed path (StashWorld.KickRadiusCm, CharacterMovement.GroundFriction, Items[0].Count) reads into structs, subobjects and components",
        "items": "string"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor | pie | auto. Each action names its own default"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
        "minimum": 0
      },
      {
        "name": "limit",
        "type": "number",
        "required": false,
        "description": "Max properties returned (default 200)"
      },
      {
        "name": "maxValueLength",
        "type": "number",
        "required": false,
        "description": "Truncate each exported value past this many characters (default 2000)"
      }
    ]
  },
  "get_open_asset_editors": {
    "category": "editor",
    "params": []
  },
  "get_output_log": {
    "category": "editor",
    "params": [
      {
        "name": "maxLines",
        "type": "integer",
        "required": false,
        "description": "How far back into the ring buffer to read (default 100, or the whole 4096-line buffer when filter or category is given)",
        "aliases": [
          "lastN"
        ]
      },
      {
        "name": "filter",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring the message must contain"
      },
      {
        "name": "category",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring the log category must contain"
      },
      {
        "name": "cursor",
        "type": "string",
        "required": false,
        "description": "Resume a paged read: pass back the nextCursor from the previous page, unmodified"
      },
      {
        "name": "limit",
        "type": "number",
        "required": false,
        "description": "Lines on this page (default 200, max 4096)"
      }
    ]
  },
  "get_pie_config": {
    "category": "editor",
    "params": []
  },
  "get_pie_pawn": {
    "category": "editor",
    "params": [
      {
        "name": "playerIndex",
        "type": "number",
        "required": false,
        "description": "0-based player index (default 0)"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to read (default: the primary world, or the first client world when the primary is a dedicated server). See list_pie_instances",
        "minimum": 0
      }
    ]
  },
  "get_property": {
    "category": "editor",
    "params": [
      {
        "name": "objectPath",
        "type": "string",
        "required": true,
        "description": "Object, asset, class or Blueprint path. A class or Blueprint resolves to its default object",
        "aliases": [
          "path",
          "assetPath"
        ]
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": true,
        "description": "Property name; dotted and indexed paths reach component and struct fields"
      }
    ]
  },
  "get_runtime_value": {
    "category": "editor",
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
        "description": "Property name; dotted and indexed paths reach component and struct fields"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor | pie | auto. Each action names its own default"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
        "minimum": 0
      }
    ]
  },
  "get_runtime_values": {
    "category": "editor",
    "params": [
      {
        "name": "classFilter",
        "type": "string",
        "required": false,
        "description": "Actor or component class name substring; omit to match every actor"
      },
      {
        "name": "componentName",
        "type": "string",
        "required": false,
        "description": "Root every path at the component with this instance name"
      },
      {
        "name": "paths",
        "type": "array",
        "required": true,
        "description": "Dotted property or function paths to evaluate per match. A function segment may carry literal arguments, e.g. GetBalance(gold, 2)",
        "items": "string"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor | pie | auto. Each action names its own default"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
        "minimum": 0
      }
    ]
  },
  "get_sequence_binding_components": {
    "category": "editor",
    "params": [
      {
        "name": "sequencePath",
        "type": "string",
        "required": true,
        "description": "Level Sequence asset path",
        "aliases": [
          "assetPath",
          "path"
        ]
      },
      {
        "name": "bindingGuid",
        "type": "string",
        "required": false,
        "description": "Report only this binding"
      },
      {
        "name": "bindingName",
        "type": "string",
        "required": false,
        "description": "Report only the binding with this name"
      },
      {
        "name": "componentClass",
        "type": "string",
        "required": false,
        "description": "Report only components of this class or a subclass (ImagePlateComponent, CineCameraComponent, PrimitiveComponent)"
      },
      {
        "name": "propertyNames",
        "type": "array",
        "required": false,
        "description": "Properties or dotted paths to read, in C++ or Python spelling (bHoldout, cast_shadow, LightingChannels.bChannel1); [\"*\"] reads every editable property. Default: the primitive rendering flags (CastShadow, bAffectDynamicIndirectLighting, bVisibleInRayTracing, bHoldout, LightingChannels, custom depth and stencil, visibility)",
        "items": "string"
      }
    ]
  },
  "get_sequence_channel_keys": {
    "category": "editor",
    "params": [
      {
        "name": "sequencePath",
        "type": "string",
        "required": true,
        "description": "Level Sequence asset path",
        "aliases": [
          "assetPath",
          "path"
        ]
      },
      {
        "name": "trackType",
        "type": "string",
        "required": false,
        "description": "Track type or class name (Transform, Fade, MaterialParameterCollection, MovieSceneFloatTrack). Pass this or trackName"
      },
      {
        "name": "trackName",
        "type": "string",
        "required": false,
        "description": "Track display name; for a Material Parameter Collection track also the collection's name or path"
      },
      {
        "name": "trackIndex",
        "type": "integer",
        "required": false,
        "description": "Which matching track, when several match (default 0)"
      },
      {
        "name": "bindingGuid",
        "type": "string",
        "required": false,
        "description": "Look in this binding's tracks instead of the root tracks"
      },
      {
        "name": "bindingName",
        "type": "string",
        "required": false,
        "description": "Look in the binding with this name"
      },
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
        "name": "sectionIndex",
        "type": "integer",
        "required": false,
        "description": "Section index on the track (default 0)"
      },
      {
        "name": "channel",
        "type": "string",
        "required": false,
        "description": "Channel name (Location.X, a parameter name such as Intensity or Tint.R); omit for every channel on the section"
      },
      {
        "name": "sampleStartFrame",
        "type": "number",
        "required": false,
        "description": "Also evaluate the channel from this display frame"
      },
      {
        "name": "sampleEndFrame",
        "type": "number",
        "required": false,
        "description": "Last display frame to evaluate, inclusive"
      },
      {
        "name": "sampleStep",
        "type": "number",
        "required": false,
        "description": "Display frames between samples (default 1)"
      }
    ]
  },
  "get_sequence_info": {
    "category": "editor",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Level Sequence asset path",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "includeSectionDetails",
        "type": "boolean",
        "required": false,
        "description": "Add each section's blend type, attach socket, first-key transform values and channels with key times. Without it every section still lists its class, range, isActive and rowIndex"
      }
    ]
  },
  "get_sequence_runtime_bindings": {
    "category": "editor",
    "params": [
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "auto (default: PIE when running, else editor) | pie | editor"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "Which PIE world: 0 = server or primary, 1..N = clients. See editor(list_pie_instances)",
        "minimum": 0
      },
      {
        "name": "sequencePath",
        "type": "string",
        "required": false,
        "description": "Report only actors playing this sequence"
      },
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Report only the LevelSequenceActor with this label or name"
      }
    ]
  },
  "get_shader_compile_status": {
    "category": "editor",
    "params": [
      {
        "name": "waitUntilIdle",
        "type": "boolean",
        "required": false,
        "description": "Poll between game-thread ticks until shaders are idle; timeoutMs is the server routing budget (default 60000)"
      }
    ]
  },
  "get_standalone_status": {
    "category": "editor",
    "params": []
  },
  "get_transaction_history": {
    "category": "editor",
    "params": [
      {
        "name": "maxEntries",
        "type": "number",
        "required": false,
        "description": "Cap on entries returned (default 50)"
      }
    ]
  },
  "get_undo_state": {
    "category": "editor",
    "params": []
  },
  "get_viewport_info": {
    "category": "editor",
    "params": []
  },
  "get_viewport_state": {
    "category": "editor",
    "params": [
      {
        "name": "viewportIndex",
        "type": "number",
        "required": false,
        "description": "Level viewport to act on (default the active one)"
      }
    ]
  },
  "get_world_state": {
    "category": "editor",
    "params": []
  },
  "hit_test_viewport_pixel": {
    "category": "editor",
    "params": [
      {
        "name": "x",
        "type": "number",
        "required": true,
        "description": "Viewport pixel X"
      },
      {
        "name": "y",
        "type": "number",
        "required": true,
        "description": "Viewport pixel Y"
      },
      {
        "name": "width",
        "type": "number",
        "required": false,
        "description": "Viewport width to read x against, when picking from a screenshot of another resolution"
      },
      {
        "name": "height",
        "type": "number",
        "required": false,
        "description": "Viewport height to read y against, when picking from a screenshot of another resolution"
      },
      {
        "name": "maxDistance",
        "type": "number",
        "required": false,
        "description": "Max ray length in cm (default 200000)"
      },
      {
        "name": "ignoreActors",
        "type": "array",
        "required": false,
        "description": "Actor labels to skip",
        "items": "string"
      }
    ]
  },
  "hot_reload": {
    "category": "editor",
    "params": [],
    "contractExempt": "recompiles and reloads C++ modules"
  },
  "invoke_function": {
    "category": "editor",
    "params": [
      {
        "name": "functionName",
        "type": "string",
        "required": true,
        "description": "BlueprintCallable or Exec UFUNCTION on the actor, or on component"
      },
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
        "name": "component",
        "type": "string",
        "required": false,
        "description": "Component subobject name to call the function on instead of the actor"
      },
      {
        "name": "args",
        "type": "any",
        "required": false,
        "description": "Function arguments: an object mapping parameter name to value (a struct value takes a JSON object such as {X,Y,Z} or export text), an entry list [{name, value}], or a JSON string of either",
        "forms": [
          "argMap",
          "stringList",
          "argEntryList",
          "string"
        ]
      },
      {
        "name": "actorArgs",
        "type": "object",
        "required": false,
        "description": "UObject* parameter name -> actor label, resolved against live actors in the selected world"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "editor (default) | pie | auto"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
        "minimum": 0
      },
      {
        "name": "deferToNextTick",
        "type": "boolean",
        "required": false,
        "description": "Queue the call for the next engine tick, outside the editor script-execution guard, so a replicated UFUNCTION routes normally; return and out values are not reported"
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
    ],
    "contractExempt": "calls a UFUNCTION"
  },
  "invoke_object_function": {
    "category": "editor",
    "params": [
      {
        "name": "functionName",
        "type": "string",
        "required": true,
        "description": "UFUNCTION to call; an unknown name lists the available ones"
      },
      {
        "name": "objectPath",
        "type": "string",
        "required": false,
        "description": "Object path of the live instance. Wins over target"
      },
      {
        "name": "target",
        "type": "string",
        "required": false,
        "description": "gameinstance | gamemode | gamestate | playercontroller | playerpawn | subsystem"
      },
      {
        "name": "subsystemClass",
        "type": "string",
        "required": false,
        "description": "Subsystem class name or /Script path, with target=subsystem: world, game instance, local player (by playerIndex), engine or editor"
      },
      {
        "name": "playerIndex",
        "type": "number",
        "required": false,
        "description": "Player index for target=playercontroller, playerpawn, or a LocalPlayer subsystem (default 0)"
      },
      {
        "name": "propertyPath",
        "type": "string",
        "required": false,
        "description": "Dotted chain of object-reference properties followed from objectPath or target to the object actually used, e.g. GameSettings.Game Settings; a segment may index an array (Items[2]) or name a component on an actor"
      },
      {
        "name": "args",
        "type": "any",
        "required": false,
        "description": "Function arguments: an object mapping parameter name to value (a struct value takes a JSON object such as {X,Y,Z} or export text), an entry list [{name, value}], or a JSON string of either",
        "forms": [
          "argMap",
          "stringList",
          "argEntryList",
          "string"
        ]
      },
      {
        "name": "modify",
        "type": "object",
        "required": false,
        "description": "Read-modify-write of a struct argument: the zero-argument getter's struct, with patch applied, is passed as that argument",
        "fields": [
          {
            "name": "argument",
            "type": "string",
            "required": true,
            "description": "Struct parameter of functionName to fill"
          },
          {
            "name": "getter",
            "type": "string",
            "required": true,
            "description": "Zero-argument UFUNCTION on the same object that returns that struct"
          },
          {
            "name": "patch",
            "type": "object",
            "required": false,
            "description": "Field name or dotted path to structured JSON value, applied to the struct the getter returned"
          }
        ]
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor | pie | auto. Each action names its own default"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
        "minimum": 0
      },
      {
        "name": "deferToNextTick",
        "type": "boolean",
        "required": false,
        "description": "Queue the call for the next engine tick, outside the editor script-execution guard, so a replicated UFUNCTION routes normally; return and out values are not reported"
      }
    ],
    "contractExempt": "calls a UFUNCTION"
  },
  "invoke_object_functions": {
    "category": "editor",
    "params": [
      {
        "name": "calls",
        "type": "array",
        "required": true,
        "description": "1 to 64 calls, run in order in one game-thread dispatch; the first failure stops the sequence",
        "items": "object",
        "fields": [
          {
            "name": "functionName",
            "type": "string",
            "required": true,
            "description": "UFUNCTION to call"
          },
          {
            "name": "objectPath",
            "type": "string",
            "required": false,
            "description": "Object path of the live instance. Wins over target"
          },
          {
            "name": "target",
            "type": "string",
            "required": false,
            "description": "gameinstance | gamemode | gamestate | playercontroller | playerpawn | subsystem"
          },
          {
            "name": "subsystemClass",
            "type": "string",
            "required": false,
            "description": "Subsystem class name or /Script path, with target=subsystem: world, game instance, local player (by playerIndex), engine or editor"
          },
          {
            "name": "playerIndex",
            "type": "integer",
            "required": false,
            "description": "Player index for target=playercontroller, playerpawn, or a LocalPlayer subsystem (default 0)"
          },
          {
            "name": "propertyPath",
            "type": "string",
            "required": false,
            "description": "Dotted chain of object-reference properties followed from objectPath or target to the object actually used, e.g. GameSettings.Game Settings; a segment may index an array (Items[2]) or name a component on an actor"
          },
          {
            "name": "args",
            "type": "any",
            "required": false,
            "description": "This call's arguments, in any form invoke_object_function takes",
            "forms": [
              "argMap",
              "stringList",
              "argEntryList",
              "string"
            ]
          }
        ]
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor | pie | auto. Each action names its own default"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
        "minimum": 0
      }
    ],
    "contractExempt": "calls UFUNCTIONs"
  },
  "invoke_static_function": {
    "category": "editor",
    "params": [
      {
        "name": "className",
        "type": "string",
        "required": true,
        "description": "Reflected class declaring the static function, including project component classes: short name or /Script/Module.Class path"
      },
      {
        "name": "functionName",
        "type": "string",
        "required": true,
        "description": "Static UFUNCTION on the class"
      },
      {
        "name": "args",
        "type": "any",
        "required": false,
        "description": "Function arguments: an object mapping parameter name to value (a struct value takes a JSON object such as {X,Y,Z} or export text), an entry list [{name, value}], or a JSON string of either",
        "forms": [
          "argMap",
          "stringList",
          "argEntryList",
          "string"
        ]
      },
      {
        "name": "actorArgs",
        "type": "object",
        "required": false,
        "description": "UObject* parameter name -> actor label, resolved against live actors in the selected world"
      },
      {
        "name": "worldContextParam",
        "type": "string",
        "required": false,
        "description": "UObject* parameter to fill with the selected world; detected from WorldContext metadata and for WorldContextObject when omitted"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "editor (default) | pie | game | auto"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
        "minimum": 0
      }
    ],
    "contractExempt": "calls a static UFUNCTION"
  },
  "launch_standalone_game": {
    "category": "editor",
    "params": [
      {
        "name": "mapName",
        "type": "string",
        "required": false,
        "description": "Map to open in the standalone process"
      },
      {
        "name": "channels",
        "type": "array",
        "required": false,
        "description": "Trace channels or a preset, as an array or a comma-separated string. Passing it (or traceFile) adds -trace and -tracefile",
        "items": "string",
        "orTypes": [
          "string"
        ]
      },
      {
        "name": "traceFile",
        "type": "string",
        "required": false,
        "description": ".utrace path for the standalone process to write"
      },
      {
        "name": "windowed",
        "type": "boolean",
        "required": false,
        "description": "Run windowed rather than fullscreen (default true)"
      },
      {
        "name": "resX",
        "type": "number",
        "required": false,
        "description": "Window width (default 1280)"
      },
      {
        "name": "resY",
        "type": "number",
        "required": false,
        "description": "Window height (default 720)"
      },
      {
        "name": "extraArgs",
        "type": "string",
        "required": false,
        "description": "Extra command-line arguments, appended verbatim"
      }
    ],
    "contractExempt": "launches a game process"
  },
  "list_content_browser_data_sources": {
    "category": "editor",
    "params": []
  },
  "list_crashes": {
    "category": "editor",
    "params": [
      {
        "name": "cursor",
        "type": "string",
        "required": false,
        "description": "Resume a paged read: pass back the nextCursor from the previous page, unmodified"
      },
      {
        "name": "limit",
        "type": "number",
        "required": false,
        "description": "Crash folders on this page (default 50, max 500)"
      }
    ]
  },
  "list_dialogs": {
    "category": "editor",
    "params": []
  },
  "list_dirty_packages": {
    "category": "editor",
    "params": []
  },
  "list_function_libraries": {
    "category": "editor",
    "params": [
      {
        "name": "pattern",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring of the library class name or its Python name"
      },
      {
        "name": "includeFunctions",
        "type": "boolean",
        "required": false,
        "description": "Include each library's static BlueprintCallable functions (default true)"
      }
    ]
  },
  "list_pie_instances": {
    "category": "editor",
    "params": []
  },
  "list_python_paths": {
    "category": "editor",
    "params": [
      {
        "name": "owner",
        "type": "string",
        "required": false,
        "description": "Only the paths of this owner (default: every owner)"
      }
    ]
  },
  "list_trace_channels": {
    "category": "editor",
    "params": [
      {
        "name": "filter",
        "type": "string",
        "required": false,
        "description": "Case-insensitive substring over channel name and description"
      },
      {
        "name": "enabledOnly",
        "type": "boolean",
        "required": false,
        "description": "Only channels that are currently on (default false)"
      }
    ]
  },
  "list_windows": {
    "category": "editor",
    "params": [
      {
        "name": "windowId",
        "type": "integer",
        "required": false,
        "description": "Describe only this window, by the id list_windows or list_dialogs reported"
      },
      {
        "name": "maxTexts",
        "type": "integer",
        "required": false,
        "description": "Texts reported per window (default 200)"
      },
      {
        "name": "maxTextChars",
        "type": "integer",
        "required": false,
        "description": "Characters kept per text (default 2000)"
      },
      {
        "name": "maxButtons",
        "type": "integer",
        "required": false,
        "description": "Buttons reported per window (default 200)"
      }
    ]
  },
  "log_map_check_message": {
    "category": "editor",
    "params": [
      {
        "name": "severity",
        "type": "string",
        "required": true,
        "description": "error | warning | info"
      },
      {
        "name": "message",
        "type": "string",
        "required": true,
        "description": "Message text"
      },
      {
        "name": "actorLabel",
        "type": "string",
        "required": false,
        "description": "Actor the message is about; the Message Log links to it"
      },
      {
        "name": "actorPath",
        "type": "string",
        "required": false,
        "description": "Object path of that actor; preferred over actorLabel when known"
      }
    ]
  },
  "mrq_cancel_render": {
    "category": "editor",
    "params": []
  },
  "mrq_create_job": {
    "category": "editor",
    "params": [
      {
        "name": "sequence",
        "type": "string",
        "required": true,
        "description": "Level Sequence asset path to render"
      },
      {
        "name": "map",
        "type": "string",
        "required": false,
        "description": "World asset path to render in (default the level open in the editor)"
      },
      {
        "name": "jobName",
        "type": "string",
        "required": false,
        "description": "Job name, unique in the queue (default the sequence name)"
      },
      {
        "name": "preset",
        "type": "string",
        "required": false,
        "description": "MoviePipelinePrimaryConfig asset to copy into the job's configuration"
      },
      {
        "name": "graph",
        "type": "string",
        "required": false,
        "description": "MovieGraphConfig asset: render through Movie Render Graph instead of a preset"
      },
      {
        "name": "outputDirectory",
        "type": "string",
        "required": false,
        "description": "Output folder; {project_dir} and the other Movie Render Queue tokens are kept as written (default {project_dir}/Saved/MovieRenders/)"
      },
      {
        "name": "fileNameFormat",
        "type": "string",
        "required": false,
        "description": "File name format, e.g. {sequence_name}.{frame_number}"
      },
      {
        "name": "width",
        "type": "number",
        "required": false,
        "description": "Output width in pixels (with height)"
      },
      {
        "name": "height",
        "type": "number",
        "required": false,
        "description": "Output height in pixels (with width)"
      },
      {
        "name": "format",
        "type": "string",
        "required": false,
        "description": "png | jpg | exr | bmp; replaces the job's other image outputs (default png when the job has none)"
      },
      {
        "name": "startFrame",
        "type": "number",
        "required": false,
        "description": "First display frame of a custom range (with endFrame)"
      },
      {
        "name": "endFrame",
        "type": "number",
        "required": false,
        "description": "End display frame of a custom range, exclusive (with startFrame)"
      }
    ]
  },
  "mrq_delete_job": {
    "category": "editor",
    "params": [
      {
        "name": "jobName",
        "type": "string",
        "required": false,
        "description": "Name of the job to delete"
      },
      {
        "name": "jobIndex",
        "type": "integer",
        "required": false,
        "description": "Queue index of the job to delete, when jobName is not given"
      }
    ]
  },
  "mrq_get_render_status": {
    "category": "editor",
    "params": []
  },
  "mrq_list_jobs": {
    "category": "editor",
    "params": []
  },
  "mrq_list_outputs": {
    "category": "editor",
    "params": [
      {
        "name": "jobName",
        "type": "string",
        "required": false,
        "description": "List the files under this job's output folder"
      },
      {
        "name": "outputDirectory",
        "type": "string",
        "required": false,
        "description": "List the files under this folder instead"
      },
      {
        "name": "limit",
        "type": "number",
        "required": false,
        "description": "Files to return, newest first (default 200, max 5000)"
      }
    ]
  },
  "mrq_render": {
    "category": "editor",
    "params": [
      {
        "name": "jobNames",
        "type": "array",
        "required": false,
        "description": "Jobs to render (default every enabled job in the queue)",
        "items": "string"
      },
      {
        "name": "wait",
        "type": "boolean",
        "required": false,
        "description": "Wait for the render and answer with its outputs, reporting progress (default true); false returns once it starts"
      }
    ],
    "contractExempt": "starts a render of every enabled job in the editor's queue"
  },
  "open_asset": {
    "category": "editor",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "Asset to open in its editor",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "saveFirst",
        "type": "boolean",
        "required": false,
        "description": "For a map: save the open map's unsaved packages before switching (default false)"
      },
      {
        "name": "discardUnsaved",
        "type": "boolean",
        "required": false,
        "description": "For a map: switch even though the open map has unsaved changes, discarding them (default false)"
      },
      {
        "name": "endPIE",
        "type": "boolean",
        "required": false,
        "description": "For a map: end a running play session and switch; without it the switch is refused while one is up (default false)"
      }
    ]
  },
  "open_settings": {
    "category": "editor",
    "params": [
      {
        "name": "container",
        "type": "string",
        "required": false,
        "description": "Project (default) | Editor"
      },
      {
        "name": "category",
        "type": "string",
        "required": false,
        "description": "Settings category, e.g. Engine"
      },
      {
        "name": "section",
        "type": "string",
        "required": false,
        "description": "Settings section, e.g. Physics, or a combined Engine.Physics"
      }
    ],
    "contractExempt": "opens a settings viewer"
  },
  "open_tab": {
    "category": "editor",
    "params": [
      {
        "name": "tabId",
        "type": "string",
        "required": true,
        "description": "Registered editor tab id, e.g. ProjectSettings, OutputLog or ContentBrowserTab1"
      }
    ],
    "contractExempt": "opens an editor tab"
  },
  "pause_insights_trace": {
    "category": "editor",
    "params": [
      {
        "name": "paused",
        "type": "boolean",
        "required": false,
        "description": "true pauses the running trace, false resumes it (default true)"
      }
    ],
    "contractExempt": "pauses or resumes the running Insights trace"
  },
  "pie_control": {
    "category": "editor",
    "params": [
      {
        "name": "pieAction",
        "type": "string",
        "required": false,
        "description": "start | stop | status (default status)"
      },
      {
        "name": "waitForAssetRegistry",
        "type": "boolean",
        "required": false,
        "description": "start only: block until the AssetRegistry initial scan completes, since PIE silently no-ops during it on a cold editor (default true)",
        "default": true
      },
      {
        "name": "assetRegistryTimeoutSeconds",
        "type": "number",
        "required": false,
        "description": "start only: how long to wait for that scan (default 180)",
        "default": 180
      }
    ],
    "contractExempt": "starts and stops Play In Editor"
  },
  "pie_set_player_view": {
    "category": "editor",
    "params": [
      {
        "name": "pitch",
        "type": "number",
        "required": false,
        "description": "Control-rotation pitch"
      },
      {
        "name": "yaw",
        "type": "number",
        "required": false,
        "description": "Control-rotation yaw"
      },
      {
        "name": "roll",
        "type": "number",
        "required": false,
        "description": "Control-rotation roll"
      }
    ],
    "contractExempt": "rotates the running PIE player's view"
  },
  "play_sequence": {
    "category": "editor",
    "params": [
      {
        "name": "sequencePath",
        "type": "string",
        "required": false,
        "description": "Level Sequence to open and drive; omit to drive the one already open",
        "aliases": [
          "assetPath",
          "path"
        ]
      },
      {
        "name": "sequenceAction",
        "type": "string",
        "required": false,
        "description": "play (default) | pause | stop"
      }
    ],
    "contractExempt": "opens a sequence in Sequencer and drives its transport"
  },
  "pose_debug_camera": {
    "category": "editor",
    "params": [
      {
        "name": "enabled",
        "type": "boolean",
        "required": false,
        "description": "true (default) ejects the debug camera if needed and poses it; false returns control to the player"
      },
      {
        "name": "location",
        "type": "vec3",
        "required": false,
        "description": "Camera location; omit to keep the current one"
      },
      {
        "name": "rotation",
        "type": "rotator",
        "required": false,
        "description": "Camera rotation; omit to keep the current one"
      },
      {
        "name": "lookAtActorLabel",
        "type": "string",
        "required": false,
        "description": "Aim at this PIE actor's bounds center; wins over rotation"
      },
      {
        "name": "lookAtActorPath",
        "type": "string",
        "required": false,
        "description": "Full path of the PIE actor to aim at. Wins over lookAtActorLabel"
      },
      {
        "name": "playerIndex",
        "type": "number",
        "required": false,
        "description": "Local player whose debug camera is used (default 0)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor | pie | auto. Each action names its own default"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
        "minimum": 0
      }
    ]
  },
  "press_window_button": {
    "category": "editor",
    "params": [
      {
        "name": "windowId",
        "type": "integer",
        "required": true,
        "description": "Window to press a button on, by the id list_windows reported"
      },
      {
        "name": "buttonLabel",
        "type": "string",
        "required": false,
        "description": "Label of the button to press, matched exactly first, then as a substring; refused when ambiguous"
      },
      {
        "name": "buttonIndex",
        "type": "number",
        "required": false,
        "description": "Index of the button to press, in the order list_windows reports"
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "buttonLabel"
          ],
          [
            "buttonIndex"
          ]
        ]
      }
    ],
    "contractExempt": "presses a button on an open editor window"
  },
  "purge_python_modules": {
    "category": "editor",
    "params": [
      {
        "name": "prefix",
        "type": "string",
        "required": true,
        "description": "Purge sys.modules entries starting with this prefix; must be non-empty"
      }
    ],
    "contractExempt": "purges loaded Python modules"
  },
  "read_bone_transforms": {
    "category": "editor",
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
        "description": "SkeletalMeshComponent to read; omit for the first one"
      },
      {
        "name": "bones",
        "type": "array",
        "required": false,
        "description": "Bone or socket names; omit for every bone up to limit",
        "items": "string"
      },
      {
        "name": "relativeTo",
        "type": "string",
        "required": false,
        "description": "Bone or socket whose live frame every sample is expressed in; supersedes space"
      },
      {
        "name": "space",
        "type": "string",
        "required": false,
        "description": "world (default) | component"
      },
      {
        "name": "limit",
        "type": "number",
        "required": false,
        "description": "Max bones when bones is omitted (default 200)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor | pie | auto. Each action names its own default"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
        "minimum": 0
      }
    ]
  },
  "rebind_possessable": {
    "category": "editor",
    "params": [
      {
        "name": "sequencePath",
        "type": "string",
        "required": true,
        "description": "Level Sequence asset path",
        "aliases": [
          "assetPath",
          "path"
        ]
      },
      {
        "name": "bindingGuid",
        "type": "string",
        "required": false,
        "description": "The possessable to retarget. Pass this or bindingName"
      },
      {
        "name": "bindingName",
        "type": "string",
        "required": false,
        "description": "The possessable's name, when it is unique"
      },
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
        "name": "includeChildren",
        "type": "boolean",
        "required": false,
        "description": "Also retarget the binding's component possessables to the new actor's components (default true)"
      },
      {
        "name": "componentMap",
        "type": "object",
        "required": false,
        "description": "{childBindingNameOrGuid: componentName} for children whose component name differs from the binding name"
      },
      {
        "name": "renameBinding",
        "type": "boolean",
        "required": false,
        "description": "Rename the binding to the new actor's label (default false)"
      }
    ]
  },
  "redo": {
    "category": "editor",
    "params": [],
    "contractExempt": "redoes the last undone editor transaction"
  },
  "redraw_viewport": {
    "category": "editor",
    "params": [
      {
        "name": "allViewports",
        "type": "boolean",
        "required": false,
        "description": "Redraw every level viewport rather than one (default false)"
      },
      {
        "name": "invalidateHitProxies",
        "type": "boolean",
        "required": false,
        "description": "Also invalidate hit proxies, needed before a hit test (default true)"
      },
      {
        "name": "viewportIndex",
        "type": "number",
        "required": false,
        "description": "Level viewport to act on (default the active one)"
      }
    ]
  },
  "reload_handlers": {
    "category": "editor",
    "params": [],
    "contractExempt": "reloads the Python bridge handlers from disk"
  },
  "remove_menu_entries": {
    "category": "editor",
    "params": [
      {
        "name": "menuPath",
        "type": "string",
        "required": true,
        "description": "Registered menu name, as dump_tool_menus lists it"
      },
      {
        "name": "entryNames",
        "type": "array",
        "required": false,
        "description": "Entries to remove",
        "items": "string"
      },
      {
        "name": "section",
        "type": "string",
        "required": false,
        "description": "Section to remove whole, or the section the entries are in"
      },
      {
        "name": "wholeMenu",
        "type": "boolean",
        "required": false,
        "description": "Remove the whole menu"
      },
      {
        "name": "restore",
        "type": "boolean",
        "required": false,
        "description": "Put back the entries earlier calls removed from this menu in this session (the rollback of an entry removal)"
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "entryNames"
          ],
          [
            "section"
          ],
          [
            "wholeMenu"
          ],
          [
            "restore"
          ]
        ]
      }
    ]
  },
  "remove_python_path": {
    "category": "editor",
    "params": [
      {
        "name": "path",
        "type": "string",
        "required": false,
        "description": "Path to remove, as it was added"
      },
      {
        "name": "owner",
        "type": "string",
        "required": false,
        "description": "Owner it was added under; alone, removes every path of that owner"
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
            "owner"
          ]
        ]
      }
    ]
  },
  "remove_sequence_section": {
    "category": "editor",
    "params": [
      {
        "name": "sequencePath",
        "type": "string",
        "required": true,
        "description": "Level Sequence asset path",
        "aliases": [
          "assetPath",
          "path"
        ]
      },
      {
        "name": "trackType",
        "type": "string",
        "required": false,
        "description": "Track type or class name (Transform, Fade, MaterialParameterCollection, MovieSceneFloatTrack). Pass this or trackName"
      },
      {
        "name": "trackName",
        "type": "string",
        "required": false,
        "description": "Track display name; for a Material Parameter Collection track also the collection's name or path"
      },
      {
        "name": "trackIndex",
        "type": "integer",
        "required": false,
        "description": "Which matching track, when several match (default 0)"
      },
      {
        "name": "bindingGuid",
        "type": "string",
        "required": false,
        "description": "Look in this binding's tracks instead of the root tracks"
      },
      {
        "name": "bindingName",
        "type": "string",
        "required": false,
        "description": "Look in the binding with this name"
      },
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
        "name": "sectionIndex",
        "type": "integer",
        "required": true,
        "description": "Index of the section to remove, as get_sequence_info lists them"
      }
    ]
  },
  "render_mesh_studio": {
    "category": "editor",
    "params": [
      {
        "name": "captures",
        "type": "array",
        "required": true,
        "description": "1-128 mesh captures, with unique filename-safe ids and exactly one of meshPath or parts",
        "items": "object",
        "fields": [
          {
            "name": "id",
            "type": "string",
            "required": true,
            "description": "Unique filename stem: letters, digits, underscore or hyphen"
          },
          {
            "name": "meshPath",
            "type": "string",
            "required": false,
            "description": "StaticMesh or SkeletalMesh asset path"
          },
          {
            "name": "parts",
            "type": "array",
            "required": false,
            "description": "1-64 meshes forming one assembly",
            "items": "object",
            "fields": [
              {
                "name": "meshPath",
                "type": "string",
                "required": true,
                "description": "StaticMesh or SkeletalMesh asset path"
              },
              {
                "name": "relativeTransform",
                "type": "object",
                "required": false,
                "description": "Transform relative to the assembly origin",
                "fields": [
                  {
                    "name": "location",
                    "type": "vec3",
                    "required": false,
                    "description": "Translation in centimetres, default zero"
                  },
                  {
                    "name": "rotation",
                    "type": "rotator",
                    "required": false,
                    "description": "Pitch, yaw and roll in degrees, default zero"
                  },
                  {
                    "name": "scale",
                    "type": "vec3",
                    "required": false,
                    "description": "Scale, default one"
                  }
                ]
              }
            ]
          },
          {
            "name": "aspect",
            "type": "object",
            "required": false,
            "description": "Inventory aspect ratio; the longer output edge equals resolution",
            "fields": [
              {
                "name": "width",
                "type": "number",
                "required": true,
                "description": "Positive relative width",
                "minimum": 0.01,
                "maximum": 100
              },
              {
                "name": "height",
                "type": "number",
                "required": true,
                "description": "Positive relative height",
                "minimum": 0.01,
                "maximum": 100
              }
            ]
          }
        ]
      },
      {
        "name": "outputDir",
        "type": "string",
        "required": true,
        "description": "Absolute or project-relative directory for <id>.png and a job-specific JSON manifest"
      },
      {
        "name": "resolution",
        "type": "integer",
        "required": false,
        "description": "Longest image edge in pixels (default 512); shorter edge at least 32",
        "minimum": 64,
        "maximum": 4096
      },
      {
        "name": "viewDirection",
        "type": "vec3",
        "required": false,
        "description": "Direction from subject toward camera (default 1,-1.35,0.9), finite and nonzero"
      },
      {
        "name": "lightingPreset",
        "type": "string",
        "required": false,
        "description": "Studio lighting preset (default studio)",
        "enum": [
          "studio"
        ]
      },
      {
        "name": "cubemapPath",
        "type": "string",
        "required": false,
        "description": "Skylight TextureCube (default /Engine/MapTemplates/Sky/DaylightAmbientCubemap.DaylightAmbientCubemap)"
      },
      {
        "name": "captureMode",
        "type": "string",
        "required": false,
        "description": "beauty: opaque colour; matte: opaque coverage grayscale; both: colour with coverage alpha (default both)",
        "enum": [
          "beauty",
          "matte",
          "both"
        ]
      },
      {
        "name": "fullyLoadTextures",
        "type": "boolean",
        "required": false,
        "description": "Wait across real editor frames for requested texture mips (default true); a 60s item timeout reports blocked"
      }
    ],
    "contractExempt": "starts a latent preview-world render job and writes PNGs and a manifest"
  },
  "render_sequence_frames": {
    "category": "editor",
    "params": [
      {
        "name": "sequencePath",
        "type": "string",
        "required": true,
        "description": "Level Sequence to render",
        "aliases": [
          "assetPath",
          "path"
        ]
      },
      {
        "name": "startFrame",
        "type": "number",
        "required": false,
        "description": "First display frame to render. Not with startSeconds"
      },
      {
        "name": "endFrame",
        "type": "number",
        "required": false,
        "description": "Last display frame to render, inclusive. Not with endSeconds"
      },
      {
        "name": "startSeconds",
        "type": "number",
        "required": false,
        "description": "Range start in seconds (default the playback range)"
      },
      {
        "name": "endSeconds",
        "type": "number",
        "required": false,
        "description": "Range end in seconds, exclusive"
      },
      {
        "name": "frameStep",
        "type": "number",
        "required": false,
        "description": "Render every Nth frame (default 1)"
      },
      {
        "name": "maxFrames",
        "type": "number",
        "required": false,
        "description": "Refuse a range with more frames than this (default 300, max 5000)"
      },
      {
        "name": "width",
        "type": "number",
        "required": false,
        "description": "Frame width in pixels (default 1280)"
      },
      {
        "name": "height",
        "type": "number",
        "required": false,
        "description": "Frame height in pixels (default 720)"
      },
      {
        "name": "outputDir",
        "type": "string",
        "required": false,
        "description": "Absolute or project-relative directory for the frames (default Saved/SequenceFrames/<sequence>)"
      },
      {
        "name": "format",
        "type": "string",
        "required": false,
        "description": "Image format; only png"
      },
      {
        "name": "cameraActorLabel",
        "type": "string",
        "required": false,
        "description": "Camera actor to render through instead of the camera cuts"
      },
      {
        "name": "cameraActorPath",
        "type": "string",
        "required": false,
        "description": "Full object path of that camera actor. Wins over cameraActorLabel"
      },
      {
        "name": "location",
        "type": "vec3",
        "required": false,
        "description": "Fixed camera location, when no camera actor is given"
      },
      {
        "name": "rotation",
        "type": "rotator",
        "required": false,
        "description": "Fixed camera rotation"
      },
      {
        "name": "fov",
        "type": "number",
        "required": false,
        "description": "Fixed camera FOV in degrees (default 90)"
      },
      {
        "name": "fullyLoadTextures",
        "type": "boolean",
        "required": false,
        "description": "Stream textures in before each capture (default true)"
      }
    ],
    "contractExempt": "writes image files"
  },
  "resolve_sequence_bindings": {
    "category": "editor",
    "params": [
      {
        "name": "sequencePath",
        "type": "string",
        "required": true,
        "description": "Level Sequence asset path",
        "aliases": [
          "assetPath",
          "path"
        ]
      },
      {
        "name": "bindingGuid",
        "type": "string",
        "required": false,
        "description": "Report only this binding"
      },
      {
        "name": "bindingName",
        "type": "string",
        "required": false,
        "description": "Report only the binding with this name"
      }
    ]
  },
  "respond_to_dialog": {
    "category": "editor",
    "params": [
      {
        "name": "buttonLabel",
        "type": "string",
        "required": false,
        "description": "Label of the button to press, matched exactly first, then as a substring"
      },
      {
        "name": "buttonIndex",
        "type": "number",
        "required": false,
        "description": "Index of the button to press, in the order list_dialogs reports"
      },
      {
        "name": "dialogAction",
        "type": "string",
        "required": false,
        "description": "escape | close: dismiss the dialog without pressing a button, for a modal offering none that fits"
      },
      {
        "name": "items",
        "type": "array",
        "required": false,
        "description": "The dialog's own tickable rows to set before the button is pressed; indices come from list_dialogs, and rows left out keep their state",
        "items": "object",
        "fields": [
          {
            "name": "index",
            "type": "number",
            "required": true,
            "description": "Row index from list_dialogs"
          },
          {
            "name": "checked",
            "type": "boolean",
            "required": true,
            "description": "Whether the row ends up ticked"
          }
        ]
      },
      {
        "name": "combos",
        "type": "array",
        "required": false,
        "description": "The dialog's pickers to set before anything else, through each picker's own list; indices and options come from list_dialogs, and the value each picker then shows is checked",
        "items": "object",
        "fields": [
          {
            "name": "index",
            "type": "number",
            "required": true,
            "description": "Picker index from list_dialogs"
          },
          {
            "name": "option",
            "type": "string",
            "required": false,
            "description": "Option to select, by its label, matched exactly first, then ignoring case"
          },
          {
            "name": "optionIndex",
            "type": "number",
            "required": false,
            "description": "Option to select, by its index in the picker's options"
          }
        ]
      },
      {
        "name": "textFields",
        "type": "array",
        "required": false,
        "description": "The dialog's text fields to set after the pickers, each committed as Enter commits it; indices come from list_dialogs",
        "items": "object",
        "fields": [
          {
            "name": "index",
            "type": "number",
            "required": true,
            "description": "Text field index from list_dialogs"
          },
          {
            "name": "text",
            "type": "string",
            "required": true,
            "description": "The text the field ends up holding"
          }
        ]
      },
      {
        "name": "set",
        "type": "array",
        "required": false,
        "description": "The dialog's form controls to set before the button is pressed, named as list_dialogs reports them under form: a table row or checkbox by id, a text field or combo by index. Each is read back under setApplied, and a row id the dialog no longer has refuses the call with its current rows",
        "items": "object",
        "fields": [
          {
            "name": "row",
            "type": "string",
            "required": false,
            "description": "Id of a table row from form.tables[].rows[].id"
          },
          {
            "name": "checkbox",
            "type": "string",
            "required": false,
            "description": "Id of a checkbox from form.checkboxes[].id"
          },
          {
            "name": "checked",
            "type": "boolean",
            "required": false,
            "description": "Whether the row or checkbox ends up ticked"
          },
          {
            "name": "textField",
            "type": "number",
            "required": false,
            "description": "Index of a text field from form.textFields[].index"
          },
          {
            "name": "text",
            "type": "string",
            "required": false,
            "description": "The text the field ends up holding"
          },
          {
            "name": "combo",
            "type": "number",
            "required": false,
            "description": "Index of a combo from form.combos[].index"
          },
          {
            "name": "option",
            "type": "string",
            "required": false,
            "description": "Combo option to select, by its label"
          },
          {
            "name": "optionIndex",
            "type": "number",
            "required": false,
            "description": "Combo option to select, by its index"
          }
        ]
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "buttonLabel"
          ],
          [
            "buttonIndex"
          ],
          [
            "dialogAction"
          ],
          [
            "combos"
          ],
          [
            "textFields"
          ],
          [
            "set"
          ]
        ]
      }
    ],
    "contractExempt": "presses a button on the active modal dialog"
  },
  "restore_runtime_visibility": {
    "category": "editor",
    "params": [
      {
        "name": "rollbackToken",
        "type": "string",
        "required": true,
        "description": "Token from a non-dry-run set_runtime_visibility, valid for that PIE session only"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor | pie | auto. Each action names its own default"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
        "minimum": 0
      }
    ]
  },
  "run_automation_tests": {
    "category": "editor",
    "params": [
      {
        "name": "filter",
        "type": "string",
        "required": false,
        "description": "Substring of the test names to run"
      },
      {
        "name": "maxTests",
        "type": "number",
        "required": false,
        "description": "Cap on tests to run (default 50)"
      },
      {
        "name": "latentTimeoutSeconds",
        "type": "number",
        "required": false,
        "description": "How long one test's latent command queue may take before it is reported abandoned (default 5, max 120)"
      }
    ],
    "contractExempt": "runs automation tests"
  },
  "run_map_check": {
    "category": "editor",
    "params": [
      {
        "name": "maxMessages",
        "type": "integer",
        "required": false,
        "description": "Messages to return (default 500, max 5000)"
      },
      {
        "name": "severity",
        "type": "string",
        "required": false,
        "description": "Severity-name substring: Error | Warning | PerformanceWarning | Info"
      }
    ]
  },
  "run_python_file": {
    "category": "editor",
    "params": [
      {
        "name": "filePath",
        "type": "string",
        "required": true,
        "description": "Path to the .py file: absolute, or relative to the project directory, such as Tools/import_assets.py",
        "aliases": [
          "path"
        ]
      },
      {
        "name": "entryPoint",
        "type": "string",
        "required": false,
        "description": "Function in the file to call after loading it under runName (default ue_mcp_entry, so its main guard does not fire); its return value comes back as result"
      },
      {
        "name": "runName",
        "type": "string",
        "required": false,
        "description": "Module name to run the file under through runpy, with sys.argv set to the file plus args. __main__ makes an if __name__ == '__main__' guard fire"
      },
      {
        "name": "asMain",
        "type": "boolean",
        "required": false,
        "description": "Shorthand for runName __main__ (default false)"
      },
      {
        "name": "args",
        "type": "any",
        "required": false,
        "description": "Positional arguments, as sys.argv[1:] or, with entryPoint, the call's arguments: a list of strings, a JSON array string, or one string. A parameter map is refused",
        "forms": [
          "argMap",
          "stringList",
          "argEntryList",
          "string"
        ]
      },
      {
        "name": "kwargs",
        "type": "object",
        "required": false,
        "description": "Keyword arguments for the entryPoint call"
      },
      {
        "name": "resultVariable",
        "type": "string",
        "required": false,
        "description": "Top-level Python variable to return as result, separate from the log (default result with entryPoint)"
      },
      {
        "name": "captureLog",
        "type": "boolean",
        "required": false,
        "description": "false drops everything the script logged except its errors (default true)"
      },
      {
        "name": "maxLogChars",
        "type": "number",
        "required": false,
        "description": "Keep only the last N characters of logged output"
      }
    ],
    "contractExempt": "runs a Python file"
  },
  "run_stat_command": {
    "category": "editor",
    "params": [
      {
        "name": "command",
        "type": "string",
        "required": false,
        "description": "Full console command; wins over name"
      },
      {
        "name": "name",
        "type": "string",
        "required": false,
        "description": "Bare stat name such as unit, fps, game or gpu, prefixed with 'stat ' (default fps)"
      }
    ],
    "contractExempt": "runs a stat console command"
  },
  "save_dirty": {
    "category": "editor",
    "params": [
      {
        "name": "includeMaps",
        "type": "boolean",
        "required": false,
        "description": "Include map packages (default true)"
      },
      {
        "name": "includeContent",
        "type": "boolean",
        "required": false,
        "description": "Include content packages (default true)"
      },
      {
        "name": "commitDeletes",
        "type": "boolean",
        "required": false,
        "description": "Use the editor's dirty-package save, which deletes the packages of deleted World Partition actors and reports written and deleted files (default false)"
      }
    ],
    "contractExempt": "saves every dirty package"
  },
  "scrub_sequence": {
    "category": "editor",
    "params": [
      {
        "name": "sequencePath",
        "type": "string",
        "required": false,
        "description": "Level Sequence to open and scrub; omit to scrub the one already open",
        "aliases": [
          "assetPath",
          "path"
        ]
      },
      {
        "name": "seconds",
        "type": "number",
        "required": false,
        "description": "Playhead position in seconds. Pass exactly one of seconds and frame"
      },
      {
        "name": "frame",
        "type": "number",
        "required": false,
        "description": "Playhead position as a frame number, read in timeUnit"
      },
      {
        "name": "timeUnit",
        "type": "string",
        "required": false,
        "description": "How to read frame: display (default, the frame numbers Sequencer shows) | tick (the units get_sequence_info's playbackRange reports)"
      }
    ]
  },
  "search_log": {
    "category": "editor",
    "params": [
      {
        "name": "query",
        "type": "string",
        "required": true,
        "description": "Case-insensitive substring to search the captured log for"
      },
      {
        "name": "maxResults",
        "type": "integer",
        "required": false,
        "description": "Cap on matching lines collected out of the 4096-line ring buffer (default 4096)"
      },
      {
        "name": "cursor",
        "type": "string",
        "required": false,
        "description": "Resume a paged read: pass back the nextCursor from the previous page, unmodified"
      },
      {
        "name": "limit",
        "type": "number",
        "required": false,
        "description": "Matches on this page (default 100, max 4096)"
      }
    ]
  },
  "set_buffer_visualization": {
    "category": "editor",
    "params": [
      {
        "name": "buffer",
        "type": "string",
        "required": true,
        "description": "Buffer to show full screen: Velocity, SceneDepth, BaseColor, WorldNormal and the rest this engine defines (an unknown name lists them); Overview for the grid of all buffers; off to leave buffer visualization"
      },
      {
        "name": "target",
        "type": "string",
        "required": false,
        "description": "editor (default) for a level viewport, pie for the running game viewport",
        "enum": [
          "editor",
          "pie"
        ]
      },
      {
        "name": "viewMode",
        "type": "string",
        "required": false,
        "description": "With buffer=off, the view mode to return to (default Lit)"
      },
      {
        "name": "viewportIndex",
        "type": "number",
        "required": false,
        "description": "Level viewport to act on (default the active one)"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
        "minimum": 0
      }
    ]
  },
  "set_cvars": {
    "category": "editor",
    "params": [
      {
        "name": "cvars",
        "type": "array",
        "required": true,
        "description": "Console variables to set, as [{name, value}] or a {name: value} object",
        "items": "object",
        "orTypes": [
          "object"
        ],
        "fields": [
          {
            "name": "name",
            "type": "string",
            "required": true,
            "description": "Console variable name"
          },
          {
            "name": "value",
            "type": "any",
            "required": true,
            "description": "Value to set; numbers and booleans are written as text"
          }
        ]
      }
    ],
    "contractExempt": "writes console variables"
  },
  "set_dialog_policy": {
    "category": "editor",
    "params": [
      {
        "name": "pattern",
        "type": "string",
        "required": true,
        "description": "Substring matched case-insensitively against the dialog title and message"
      },
      {
        "name": "response",
        "type": "string",
        "required": false,
        "description": "yes | no | ok | cancel | retry | continue | yesall | noall. On a Slate modal it presses whichever button carries that meaning; an unknown keyword is refused"
      },
      {
        "name": "buttonLabel",
        "type": "string",
        "required": false,
        "description": "Button a matched dialog gets pressed for it, matched exactly first, then as a substring. Reaches buttons no response names, such as Don't Save"
      }
    ],
    "choices": [
      {
        "mode": "atLeastOne",
        "branches": [
          [
            "response"
          ],
          [
            "buttonLabel"
          ]
        ]
      }
    ],
    "contractExempt": "arms a policy that answers dialogs unattended"
  },
  "set_game_view": {
    "category": "editor",
    "params": [
      {
        "name": "enabled",
        "type": "boolean",
        "required": false,
        "description": "Hide editor-only overlays (default true); false shows them again"
      },
      {
        "name": "viewportIndex",
        "type": "number",
        "required": false,
        "description": "Level viewport to act on (default the active one)"
      }
    ],
    "contractExempt": "toggles game view on a live level viewport"
  },
  "set_movement_mode": {
    "category": "editor",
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
        "name": "mode",
        "type": "string",
        "required": false,
        "description": "none | walking | navwalking | falling | swimming | flying | custom"
      },
      {
        "name": "customMode",
        "type": "integer",
        "required": false,
        "description": "0-255, only with mode=custom"
      },
      {
        "name": "velocity",
        "type": "vec3",
        "required": false,
        "description": "Velocity written to the CharacterMovementComponent"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor | pie | auto. Each action names its own default"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
        "minimum": 0
      }
    ]
  },
  "set_object_property": {
    "category": "editor",
    "params": [
      {
        "name": "propertyName",
        "type": "string",
        "required": true,
        "description": "Property name; dotted and indexed paths reach component and struct fields"
      },
      {
        "name": "value",
        "type": "any",
        "required": true,
        "description": "New value as structured JSON, the form get_property returns under value"
      },
      {
        "name": "objectPath",
        "type": "string",
        "required": false,
        "description": "Object path of the live instance. Wins over target"
      },
      {
        "name": "target",
        "type": "string",
        "required": false,
        "description": "gameinstance | gamemode | gamestate | playercontroller | playerpawn | subsystem"
      },
      {
        "name": "subsystemClass",
        "type": "string",
        "required": false,
        "description": "Subsystem class name or /Script path, with target=subsystem: world, game instance, local player (by playerIndex), engine or editor"
      },
      {
        "name": "playerIndex",
        "type": "number",
        "required": false,
        "description": "Player index for target=playercontroller, playerpawn, or a LocalPlayer subsystem (default 0)"
      },
      {
        "name": "propertyPath",
        "type": "string",
        "required": false,
        "description": "Dotted chain of object-reference properties followed from objectPath or target to the object actually used, e.g. GameSettings.Game Settings; a segment may index an array (Items[2]) or name a component on an actor"
      },
      {
        "name": "postEditChange",
        "type": "boolean",
        "required": false,
        "description": "Fire PostEditChangeProperty after the write (default false)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor | pie | auto. Each action names its own default"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
        "minimum": 0
      }
    ]
  },
  "set_pie_paused": {
    "category": "editor",
    "params": [
      {
        "name": "paused",
        "type": "boolean",
        "required": true,
        "description": "true pauses, false resumes"
      },
      {
        "name": "mode",
        "type": "string",
        "required": false,
        "description": "game (default): the game's own pause, as SetGamePaused | debug: the editor's Pause/Resume play buttons, for every PIE world"
      },
      {
        "name": "force",
        "type": "boolean",
        "required": false,
        "description": "game mode, resuming only: clear the world's pauser when the game refuses to unpause (default false)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor | pie | auto. Each action names its own default"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
        "minimum": 0
      }
    ]
  },
  "set_pie_time_scale": {
    "category": "editor",
    "params": [
      {
        "name": "factor",
        "type": "number",
        "required": true,
        "description": "Time-scale factor, greater than 0 (e.g. 500)"
      }
    ]
  },
  "set_pie_view_target": {
    "category": "editor",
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
        "name": "playerIndex",
        "type": "number",
        "required": false,
        "description": "Player whose view target is set (default 0)"
      },
      {
        "name": "blendTime",
        "type": "number",
        "required": false,
        "description": "Seconds to blend from the current view (default 0, a cut)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor | pie | auto. Each action names its own default"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
        "minimum": 0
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
  "set_property": {
    "category": "editor",
    "params": [
      {
        "name": "objectPath",
        "type": "string",
        "required": true,
        "description": "Object, asset, class or Blueprint path. A class or Blueprint resolves to its default object",
        "aliases": [
          "path",
          "assetPath"
        ]
      },
      {
        "name": "propertyName",
        "type": "string",
        "required": true,
        "description": "Property name; dotted and indexed paths reach component and struct fields"
      },
      {
        "name": "value",
        "type": "any",
        "required": true,
        "description": "New value as structured JSON, the form get_property returns under value"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the package to disk after the write (default true; false leaves it dirty)",
        "default": true
      }
    ]
  },
  "set_realtime": {
    "category": "editor",
    "params": [
      {
        "name": "enabled",
        "type": "boolean",
        "required": false,
        "description": "Realtime update on every level viewport (default true)"
      }
    ],
    "contractExempt": "toggles realtime on every level viewport"
  },
  "set_runtime_visibility": {
    "category": "editor",
    "params": [
      {
        "name": "hidden",
        "type": "boolean",
        "required": true,
        "description": "true hides the target, false shows it"
      },
      {
        "name": "actorLabels",
        "type": "array",
        "required": false,
        "description": "Explicit actor labels; a label matching several actors is refused",
        "items": "string"
      },
      {
        "name": "actorPaths",
        "type": "array",
        "required": false,
        "description": "Explicit actor object paths, the unambiguous selector",
        "items": "string"
      },
      {
        "name": "actorClass",
        "type": "string",
        "required": false,
        "description": "Every actor of this class in the PIE world, bounded by maxTargets"
      },
      {
        "name": "componentNames",
        "type": "array",
        "required": false,
        "description": "Only SceneComponents with these names; implies affectComponents",
        "items": "string"
      },
      {
        "name": "componentClasses",
        "type": "array",
        "required": false,
        "description": "Only SceneComponents of these classes; implies affectComponents",
        "items": "string"
      },
      {
        "name": "affectActor",
        "type": "boolean",
        "required": false,
        "description": "Hide or show the actor itself (default true only without a component filter)"
      },
      {
        "name": "affectComponents",
        "type": "boolean",
        "required": false,
        "description": "Hide or show matched components (default true with a component filter)"
      },
      {
        "name": "propagateToChildren",
        "type": "boolean",
        "required": false,
        "description": "Also take each matched component's descendants (default true)"
      },
      {
        "name": "matchSubclasses",
        "type": "boolean",
        "required": false,
        "description": "Match subclasses of actorClass and componentClasses (default true)"
      },
      {
        "name": "maxTargets",
        "type": "integer",
        "required": false,
        "description": "Upper bound on resolved actor and component targets; a larger set is refused rather than truncated"
      },
      {
        "name": "dryRun",
        "type": "boolean",
        "required": false,
        "description": "Report the targets without touching them (default TRUE; pass false to apply)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor | pie | auto. Each action names its own default"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
        "minimum": 0
      }
    ],
    "choices": [
      {
        "mode": "exactlyOne",
        "branches": [
          [
            "actorLabels"
          ],
          [
            "actorPaths"
          ],
          [
            "actorClass"
          ]
        ]
      }
    ],
    "contractExempt": "hides and shows live PIE actors"
  },
  "set_scalability": {
    "category": "editor",
    "params": [
      {
        "name": "level",
        "type": "string",
        "required": false,
        "description": "Low | Medium | High | Epic | Cinematic (default Epic)"
      }
    ]
  },
  "set_sequence_channel_keys": {
    "category": "editor",
    "params": [
      {
        "name": "sequencePath",
        "type": "string",
        "required": true,
        "description": "Level Sequence asset path",
        "aliases": [
          "assetPath",
          "path"
        ]
      },
      {
        "name": "trackType",
        "type": "string",
        "required": false,
        "description": "Track type or class name (Transform, Fade, MaterialParameterCollection, MovieSceneFloatTrack). Pass this or trackName"
      },
      {
        "name": "trackName",
        "type": "string",
        "required": false,
        "description": "Track display name; for a Material Parameter Collection track also the collection's name or path"
      },
      {
        "name": "trackIndex",
        "type": "integer",
        "required": false,
        "description": "Which matching track, when several match (default 0)"
      },
      {
        "name": "bindingGuid",
        "type": "string",
        "required": false,
        "description": "Look in this binding's tracks instead of the root tracks"
      },
      {
        "name": "bindingName",
        "type": "string",
        "required": false,
        "description": "Look in the binding with this name"
      },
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
        "name": "sectionIndex",
        "type": "integer",
        "required": false,
        "description": "Section index on the track (default 0)"
      },
      {
        "name": "channel",
        "type": "string",
        "required": true,
        "description": "Channel name: Location.X, a parameter name such as Intensity, or Tint.R for a vector or color parameter"
      },
      {
        "name": "keyframes",
        "type": "array",
        "required": false,
        "description": "Keys as [{seconds | frame | tick, value, interpolation?}]; frame is a display frame, value a number or boolean",
        "items": "object"
      },
      {
        "name": "interpolation",
        "type": "string",
        "required": false,
        "description": "cubic (default) | linear | constant, for keys without their own"
      },
      {
        "name": "clearExisting",
        "type": "boolean",
        "required": false,
        "description": "Delete the channel's keys before writing (default false)"
      },
      {
        "name": "defaultValue",
        "type": "any",
        "required": false,
        "description": "Value the channel holds where it has no keys"
      },
      {
        "name": "clearDefault",
        "type": "boolean",
        "required": false,
        "description": "Remove the channel's default value"
      },
      {
        "name": "parameterType",
        "type": "string",
        "required": false,
        "description": "scalar | bool | vector | vector2d | color: adds a missing parameter to a parameter section. Inferred from the collection on a Material Parameter Collection track"
      }
    ]
  },
  "set_sequence_display_rate": {
    "category": "editor",
    "params": [
      {
        "name": "sequencePath",
        "type": "string",
        "required": true,
        "description": "Level Sequence asset path",
        "aliases": [
          "assetPath",
          "path"
        ]
      },
      {
        "name": "displayRate",
        "type": "any",
        "required": true,
        "description": "Display rate: frames per second (24, 30, 60; 23.976, 29.97 and 59.94 map to the NTSC rates) or {numerator, denominator}. Bakes and display frames sample at this rate"
      }
    ]
  },
  "set_sequence_keyframes": {
    "category": "editor",
    "params": [
      {
        "name": "sequencePath",
        "type": "string",
        "required": true,
        "description": "Level Sequence asset path",
        "aliases": [
          "assetPath",
          "path"
        ]
      },
      {
        "name": "trackType",
        "type": "string",
        "required": true,
        "description": "Transform | Float | SkeletalAnimation | CameraCut | Audio | Event | Fade | MaterialParameterCollection, or a track class name"
      },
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
        "name": "sectionIndex",
        "type": "integer",
        "required": false,
        "description": "Target section index (default 0)"
      },
      {
        "name": "channel",
        "type": "string",
        "required": true,
        "description": "Location.X/Y/Z or Rotation.X/Y/Z (also x/y/z, yaw/pitch/roll) on a Transform track; the float channel on Fade or Float"
      },
      {
        "name": "keyframes",
        "type": "array",
        "required": true,
        "description": "Keys to add, as [{seconds | frame | tick, value, interpolation?}]; frame is read at the display rate. A key with no time is refused",
        "items": "object"
      },
      {
        "name": "interpolation",
        "type": "string",
        "required": false,
        "description": "cubic (default) | linear | constant; a key's own interpolation wins"
      }
    ]
  },
  "set_sequence_playback_range": {
    "category": "editor",
    "params": [
      {
        "name": "sequencePath",
        "type": "string",
        "required": true,
        "description": "Level Sequence asset path",
        "aliases": [
          "assetPath",
          "path"
        ]
      },
      {
        "name": "startSeconds",
        "type": "number",
        "required": true,
        "description": "Range start in seconds"
      },
      {
        "name": "endSeconds",
        "type": "number",
        "required": true,
        "description": "Range end in seconds"
      }
    ]
  },
  "set_trace_channels": {
    "category": "editor",
    "params": [
      {
        "name": "enable",
        "type": "array",
        "required": false,
        "description": "Channels to turn on, as an array or a comma-separated string",
        "items": "string",
        "orTypes": [
          "string"
        ]
      },
      {
        "name": "disable",
        "type": "array",
        "required": false,
        "description": "Channels to turn off, as an array or a comma-separated string",
        "items": "string",
        "orTypes": [
          "string"
        ]
      }
    ],
    "contractExempt": "switches trace channels on and off"
  },
  "set_view_mode": {
    "category": "editor",
    "params": [
      {
        "name": "viewMode",
        "type": "string",
        "required": true,
        "description": "Lit | Unlit | Wireframe | LightingOnly | DetailLighting | ShaderComplexity | ... get_viewport_state lists what this build supports"
      },
      {
        "name": "viewportIndex",
        "type": "number",
        "required": false,
        "description": "Level viewport to act on (default the active one)"
      }
    ]
  },
  "set_viewport_camera": {
    "category": "editor",
    "params": [
      {
        "name": "location",
        "type": "vec3",
        "required": false,
        "description": "Camera location"
      },
      {
        "name": "rotation",
        "type": "rotator",
        "required": false,
        "description": "Camera rotation"
      },
      {
        "name": "projection",
        "type": "string",
        "required": false,
        "description": "perspective | top | bottom | left | right | front | back | orthoFreelook. Switched before the pose is applied"
      },
      {
        "name": "viewportType",
        "type": "string",
        "required": false,
        "description": "Perspective | Top | Bottom | Left | Right | Front | Back | OrthoFreelook"
      },
      {
        "name": "orthoZoom",
        "type": "number",
        "required": false,
        "description": "Orthographic zoom, within the engine's own limits"
      },
      {
        "name": "gameView",
        "type": "boolean",
        "required": false,
        "description": "Game view on or off: hides editor-only sprites, icons and selection, as G does"
      },
      {
        "name": "showFlags",
        "type": "object",
        "required": false,
        "description": "Show flag name to true or false, such as {\"Fog\": false, \"Bloom\": false}; names as the ShowFlag.<Name> console variables spell them"
      }
    ]
  },
  "set_viewport_exposure": {
    "category": "editor",
    "params": [
      {
        "name": "ev100",
        "type": "number",
        "required": false,
        "description": "Fixed EV100 to pin the viewport to; implies fixed exposure"
      },
      {
        "name": "fixed",
        "type": "boolean",
        "required": false,
        "description": "Use a fixed exposure rather than eye adaptation"
      },
      {
        "name": "mode",
        "type": "string",
        "required": false,
        "description": "fixed | auto"
      },
      {
        "name": "viewportIndex",
        "type": "number",
        "required": false,
        "description": "Level viewport to act on (default the active one)"
      }
    ]
  },
  "set_viewport_view": {
    "category": "editor",
    "params": [
      {
        "name": "fov",
        "type": "number",
        "required": false,
        "description": "Field of view in degrees, greater than 0 and less than 180"
      },
      {
        "name": "nearClip",
        "type": "number",
        "required": false,
        "description": "Near clip plane; negative clears the override"
      },
      {
        "name": "farClip",
        "type": "number",
        "required": false,
        "description": "Far clip plane override"
      },
      {
        "name": "viewportType",
        "type": "string",
        "required": false,
        "description": "Perspective | Top | Bottom | Left | Right | Front | Back | OrthoFreelook"
      },
      {
        "name": "cameraSpeed",
        "type": "number",
        "required": false,
        "description": "Viewport camera speed, greater than 0"
      },
      {
        "name": "viewportIndex",
        "type": "number",
        "required": false,
        "description": "Level viewport to act on (default the active one)"
      }
    ]
  },
  "show_notification": {
    "category": "editor",
    "params": [
      {
        "name": "text",
        "type": "string",
        "required": true,
        "description": "Headline of the toast"
      },
      {
        "name": "subText",
        "type": "string",
        "required": false,
        "description": "Second line under the headline"
      },
      {
        "name": "durationS",
        "type": "number",
        "required": false,
        "description": "Seconds before the toast fades (default 8)",
        "minimum": 1,
        "maximum": 600
      },
      {
        "name": "severity",
        "type": "string",
        "required": false,
        "description": "Icon and colour of the toast (default info)",
        "enum": [
          "info",
          "success",
          "warning",
          "error"
        ]
      },
      {
        "name": "hyperlinkText",
        "type": "string",
        "required": false,
        "description": "Link label on the toast. Needs hyperlinkUrl"
      },
      {
        "name": "hyperlinkUrl",
        "type": "string",
        "required": false,
        "description": "http or https URL the link opens in the default browser"
      }
    ],
    "contractExempt": "shows an editor toast"
  },
  "snapshot_actor_hierarchy": {
    "category": "editor",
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
        "description": "SkeletalMeshComponent whose bones are read; omit for the first one"
      },
      {
        "name": "bones",
        "type": "array",
        "required": false,
        "description": "Bone or socket names; omit for every bone (up to 300)",
        "items": "string"
      },
      {
        "name": "includeChildActors",
        "type": "boolean",
        "required": false,
        "description": "List each ChildActorComponent with its attach socket, child actor and distance to the socket (default true)"
      },
      {
        "name": "includeCollision",
        "type": "boolean",
        "required": false,
        "description": "Collision of every primitive on the actor and its child actors (default true)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor | pie | auto. Each action names its own default"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
        "minimum": 0
      }
    ]
  },
  "stage_game_input": {
    "category": "editor",
    "params": [
      {
        "name": "inputMode",
        "type": "string",
        "required": false,
        "description": "gameOnly (default) | gameAndUI | uiOnly"
      },
      {
        "name": "showMouseCursor",
        "type": "boolean",
        "required": false,
        "description": "Show the mouse cursor (default false for gameOnly, true otherwise)"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE client whose player controller gets the input mode: its FWorldContext::PIEInstance (see pie(clients)). Omitted: the editor's own player, never the first world context, which is the server on a dedicated session",
        "minimum": 0
      }
    ],
    "contractExempt": "sets the running PIE player's input mode"
  },
  "start_csv_profile": {
    "category": "editor",
    "params": [
      {
        "name": "captureName",
        "type": "string",
        "required": false,
        "description": "File name for the capture, without extension (default <Project>_<timestamp>)"
      },
      {
        "name": "maxFrames",
        "type": "number",
        "required": false,
        "description": "End the capture by itself after this many frames (default: run until stop_csv_profile)"
      },
      {
        "name": "folder",
        "type": "string",
        "required": false,
        "description": "Output folder (default <Project>/Saved/Profiling/CSV)"
      }
    ],
    "contractExempt": "starts a CSV profiler capture"
  },
  "start_insights_trace": {
    "category": "editor",
    "params": [
      {
        "name": "channels",
        "type": "array",
        "required": false,
        "description": "Trace channels or a preset, as an array or a comma-separated string (default 'default'). list_trace_channels lists what this build registers",
        "items": "string",
        "orTypes": [
          "string"
        ]
      },
      {
        "name": "traceTarget",
        "type": "string",
        "required": false,
        "description": "file (default, writes a .utrace) | network (streams to a trace server) | none (memory only)"
      },
      {
        "name": "file",
        "type": "string",
        "required": false,
        "description": ".utrace path to write, absolute or relative (default a timestamped file under <Project>/Saved/Profiling)"
      },
      {
        "name": "host",
        "type": "string",
        "required": false,
        "description": "Trace server for traceTarget=network (default 127.0.0.1)"
      },
      {
        "name": "truncate",
        "type": "boolean",
        "required": false,
        "description": "Overwrite the target file if it exists (default true)"
      },
      {
        "name": "excludeTail",
        "type": "boolean",
        "required": false,
        "description": "Drop events buffered before the trace started (default false)"
      }
    ],
    "contractExempt": "starts an Insights trace"
  },
  "stop_csv_profile": {
    "category": "editor",
    "params": [],
    "contractExempt": "ends the running CSV profiler capture"
  },
  "stop_insights_trace": {
    "category": "editor",
    "params": [],
    "contractExempt": "stops the running Insights trace"
  },
  "stop_standalone_game": {
    "category": "editor",
    "params": [],
    "contractExempt": "terminates the standalone game process"
  },
  "teleport_runtime_actor": {
    "category": "editor",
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
        "description": "Destination; omit to keep the current location"
      },
      {
        "name": "rotation",
        "type": "rotator",
        "required": false,
        "description": "Destination rotation; omit to keep the current one"
      },
      {
        "name": "stopMovement",
        "type": "boolean",
        "required": false,
        "description": "Stop the movement component so the move is not undone (default true)"
      },
      {
        "name": "sweep",
        "type": "boolean",
        "required": false,
        "description": "Move along the way and stop at the first blocking hit, returned as blocked and hit (default false)"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "World scope: editor | pie | auto. Each action names its own default"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
        "minimum": 0
      }
    ]
  },
  "time_function_calls": {
    "category": "editor",
    "params": [
      {
        "name": "functionName",
        "type": "string",
        "required": true,
        "description": "BlueprintCallable or Exec UFUNCTION to call on each actor (or on component)"
      },
      {
        "name": "actorLabels",
        "type": "array",
        "required": false,
        "description": "Actors to call it on",
        "items": "string"
      },
      {
        "name": "actorClass",
        "type": "string",
        "required": false,
        "description": "Every actor of this class instead (up to maxActors)"
      },
      {
        "name": "labelContains",
        "type": "string",
        "required": false,
        "description": "Only actors whose label or name contains this"
      },
      {
        "name": "component",
        "type": "string",
        "required": false,
        "description": "Component subobject to call the function on instead of the actor"
      },
      {
        "name": "args",
        "type": "any",
        "required": false,
        "description": "Function arguments: an object mapping parameter name to value (a struct value takes a JSON object such as {X,Y,Z} or export text), an entry list [{name, value}], or a JSON string of either",
        "forms": [
          "argMap",
          "stringList",
          "argEntryList",
          "string"
        ]
      },
      {
        "name": "actorArgs",
        "type": "object",
        "required": false,
        "description": "UObject* parameter name -> actor label"
      },
      {
        "name": "repeat",
        "type": "integer",
        "required": false,
        "description": "Calls per actor (default 1, at most 1000)",
        "minimum": 1
      },
      {
        "name": "maxActors",
        "type": "integer",
        "required": false,
        "description": "Most actors matched by actorClass or labelContains (default 100)",
        "minimum": 1
      },
      {
        "name": "readProperties",
        "type": "array",
        "required": false,
        "description": "Actor properties to read back after the calls, as export text",
        "items": "string"
      },
      {
        "name": "world",
        "type": "string",
        "required": false,
        "description": "editor (default) | pie | auto"
      },
      {
        "name": "pieInstance",
        "type": "integer",
        "required": false,
        "description": "PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances",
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
            "actorClass"
          ],
          [
            "labelContains"
          ]
        ]
      }
    ],
    "contractExempt": "calls a UFUNCTION"
  },
  "trigger_hitch": {
    "category": "editor",
    "params": [
      {
        "name": "hitchMilliseconds",
        "type": "number",
        "required": false,
        "description": "How long to stall the game thread (default 250, max 5000)"
      },
      {
        "name": "bookmark",
        "type": "boolean",
        "required": false,
        "description": "Also drop a trace bookmark at the stall (default true)"
      }
    ],
    "contractExempt": "stalls the game thread"
  },
  "undo": {
    "category": "editor",
    "params": [],
    "contractExempt": "undoes the last editor transaction"
  },
  "undo_redo_steps": {
    "category": "editor",
    "params": [
      {
        "name": "steps",
        "type": "integer",
        "required": false,
        "description": "How many steps to apply (default 1)"
      },
      {
        "name": "direction",
        "type": "string",
        "required": false,
        "description": "undo (default) | redo"
      }
    ]
  },
  "validate_assets": {
    "category": "editor",
    "params": [
      {
        "name": "directory",
        "type": "string",
        "required": false,
        "description": "Package path validated recursively (default /Game/). Not with assetPath or assetPaths"
      },
      {
        "name": "assetPath",
        "type": "string",
        "required": false,
        "description": "One exact package or object path to validate"
      },
      {
        "name": "assetPaths",
        "type": "array",
        "required": false,
        "description": "Exact package or object paths to validate",
        "items": "string"
      }
    ]
  }
};

/** Every key the spec'd editor handlers declare, aliases included. */
export const schema: Record<string, z.ZodType> = {
  actorArgs: z.record(z.string(), z.unknown()).optional().describe("UObject* parameter name -> actor label, resolved against live actors in the selected world (invoke_function, invoke_static_function). UObject* parameter name -> actor label (time_function_calls)"),
  actorClass: z.string().optional().describe("Every actor of this class in the PIE world, bounded by maxTargets (set_runtime_visibility). Every actor of this class instead (up to maxActors) (time_function_calls)"),
  actorLabel: z.string().optional().describe("Actor editor label. Labels are not unique, so a label naming several actors is refused; pass actorPath then (add_sequence_section, add_sequence_track, focus_viewport_on_actor, get_runtime_value, get_sequence_channel_keys, invoke_function, read_bone_transforms, rebind_possessable, remove_sequence_section, set_movement_mode, set_pie_view_target, set_sequence_channel_keys, set_sequence_keyframes, snapshot_actor_hierarchy, teleport_runtime_actor). Report only the LevelSequenceActor with this label or name (get_sequence_runtime_bindings). Actor the message is about; the Message Log links to it (log_map_check_message)"),
  actorLabels: z.array(z.string()).optional().describe("Explicit actor labels; a label matching several actors is refused (set_runtime_visibility). Actors to call it on (time_function_calls)"),
  actorPath: z.string().optional().describe("Full actor object path, the unambiguous selector; wins over actorLabel (add_sequence_section, add_sequence_track, focus_viewport_on_actor, get_runtime_value, get_sequence_channel_keys, invoke_function, read_bone_transforms, rebind_possessable, remove_sequence_section, set_movement_mode, set_pie_view_target, set_sequence_channel_keys, set_sequence_keyframes, snapshot_actor_hierarchy, teleport_runtime_actor). Object path of that actor; preferred over actorLabel when known (log_map_check_message)"),
  actorPaths: z.array(z.string()).optional().describe("Explicit actor object paths, the unambiguous selector"),
  affectActor: z.boolean().optional().describe("Hide or show the actor itself (default true only without a component filter)"),
  affectComponents: z.boolean().optional().describe("Hide or show matched components (default true with a component filter)"),
  allowContent: z.boolean().optional().describe("Also clear project and plugin content, including never-saved /Temp maps, whose unsaved edits are then lost when the editor closes (default false)"),
  allViewports: z.boolean().optional().describe("Redraw every level viewport rather than one (default false)"),
  animation: z.string().optional().describe("AnimSequence, AnimComposite or AnimStreamable a SkeletalAnimation section plays. Without endSeconds the section spans the clip after offsets and play rate"),
  args: z.union([z.record(z.string(), z.union([z.union([z.string(), z.number(), z.boolean(), z.null()]), z.object({}).passthrough().meta({ additionalProperties: true }), z.array(z.union([z.union([z.string(), z.number(), z.boolean(), z.null()]), z.object({}).passthrough().meta({ additionalProperties: true }), z.array(z.union([z.string(), z.number(), z.boolean(), z.null()]))]))])), z.array(z.string()), z.array(z.object({ name: z.string(), value: z.union([z.union([z.string(), z.number(), z.boolean(), z.null()]), z.object({}).passthrough().meta({ additionalProperties: true }), z.array(z.union([z.union([z.string(), z.number(), z.boolean(), z.null()]), z.object({}).passthrough().meta({ additionalProperties: true }), z.array(z.union([z.string(), z.number(), z.boolean(), z.null()]))]))]).optional() })), z.string()], { error: "args must be an object mapping parameter name to value (e.g. {\"bEnabled\": true}), an array of positional strings, an entry list ([{\"name\": \"bEnabled\", \"value\": true}]), or a string" }).optional().describe("Function arguments: an object mapping parameter name to value (a struct value takes a JSON object such as {X,Y,Z} or export text), an entry list [{name, value}], or a JSON string of either (invoke_function, invoke_object_function, invoke_static_function, time_function_calls). Positional arguments, as sys.argv[1:] or, with entryPoint, the call's arguments: a list of strings, a JSON array string, or one string. A parameter map is refused (run_python_file)"),
  asMain: z.boolean().optional().describe("Shorthand for runName __main__ (default false)"),
  assetPath: z.string().optional().describe("Alias for sequencePath (add_sequence_section, get_sequence_binding_components, get_sequence_channel_keys, play_sequence, rebind_possessable, remove_sequence_section, render_sequence_frames, resolve_sequence_bindings, scrub_sequence, set_sequence_channel_keys, set_sequence_display_rate, set_sequence_keyframes, set_sequence_playback_range). Level Sequence asset path (add_sequence_track, get_sequence_info). Alias for objectPath (describe_object, get_property, set_property). Asset to open in its editor (open_asset). One exact package or object path to validate (validate_assets)"),
  assetPaths: z.array(z.string()).optional().describe("Exact package or object paths to validate"),
  assetRegistryTimeoutSeconds: z.number().optional().describe("start only: how long to wait for that scan (default 180)"),
  bakeSkyLight: z.boolean().optional().describe("Bake Real Time Capture sky lights statically for this capture and restore them after. Default: only when no editor window is drawing (minimized), since only a main view refreshes them"),
  bindingGuid: z.string().optional().describe("Report only this binding (get_sequence_binding_components, resolve_sequence_bindings). Look in this binding's tracks instead of the root tracks (get_sequence_channel_keys, remove_sequence_section, set_sequence_channel_keys). The possessable to retarget. Pass this or bindingName (rebind_possessable)"),
  bindingName: z.string().optional().describe("Report only the binding with this name (get_sequence_binding_components, resolve_sequence_bindings). Look in the binding with this name (get_sequence_channel_keys, remove_sequence_section, set_sequence_channel_keys). The possessable's name, when it is unique (rebind_possessable)"),
  blendTime: z.number().optional().describe("Seconds to blend from the current view (default 0, a cut)"),
  bones: z.array(z.string()).optional().describe("Bone or socket names; omit for every bone up to limit (read_bone_transforms). Bone or socket names; omit for every bone (up to 300) (snapshot_actor_hierarchy)"),
  bookmark: z.boolean().optional().describe("Also drop a trace bookmark at the stall (default true)"),
  bookmarkName: z.string().optional().describe("Label for the timeline marker"),
  buffer: z.string().optional().describe("Buffer to show full screen: Velocity, SceneDepth, BaseColor, WorldNormal and the rest this engine defines (an unknown name lists them); Overview for the grid of all buffers; off to leave buffer visualization"),
  buttonIndex: z.number().optional().describe("Index of the button to press, in the order list_windows reports (press_window_button). Index of the button to press, in the order list_dialogs reports (respond_to_dialog)"),
  buttonLabel: z.string().optional().describe("Label of the button to press, matched exactly first, then as a substring; refused when ambiguous (press_window_button). Label of the button to press, matched exactly first, then as a substring (respond_to_dialog). Button a matched dialog gets pressed for it, matched exactly first, then as a substring. Reaches buttons no response names, such as Don't Save (set_dialog_policy)"),
  calls: z.array(z.object({ functionName: z.string().describe("UFUNCTION to call"), objectPath: z.string().optional().describe("Object path of the live instance. Wins over target"), target: z.string().optional().describe("gameinstance | gamemode | gamestate | playercontroller | playerpawn | subsystem"), subsystemClass: z.string().optional().describe("Subsystem class name or /Script path, with target=subsystem: world, game instance, local player (by playerIndex), engine or editor"), playerIndex: z.number().int().optional().describe("Player index for target=playercontroller, playerpawn, or a LocalPlayer subsystem (default 0)"), propertyPath: z.string().optional().describe("Dotted chain of object-reference properties followed from objectPath or target to the object actually used, e.g. GameSettings.Game Settings; a segment may index an array (Items[2]) or name a component on an actor"), args: z.union([z.record(z.string(), z.union([z.union([z.string(), z.number(), z.boolean(), z.null()]), z.object({}).passthrough().meta({ additionalProperties: true }), z.array(z.union([z.union([z.string(), z.number(), z.boolean(), z.null()]), z.object({}).passthrough().meta({ additionalProperties: true }), z.array(z.union([z.string(), z.number(), z.boolean(), z.null()]))]))])), z.array(z.string()), z.array(z.object({ name: z.string(), value: z.union([z.union([z.string(), z.number(), z.boolean(), z.null()]), z.object({}).passthrough().meta({ additionalProperties: true }), z.array(z.union([z.union([z.string(), z.number(), z.boolean(), z.null()]), z.object({}).passthrough().meta({ additionalProperties: true }), z.array(z.union([z.string(), z.number(), z.boolean(), z.null()]))]))]).optional() })), z.string()], { error: "args must be an object mapping parameter name to value (e.g. {\"bEnabled\": true}), an array of positional strings, an entry list ([{\"name\": \"bEnabled\", \"value\": true}]), or a string" }).optional().describe("This call's arguments, in any form invoke_object_function takes") })).optional().describe("1 to 64 calls, run in order in one game-thread dispatch; the first failure stops the sequence"),
  cameraActorLabel: z.string().optional().describe("Camera actor to bind a CameraCut section to (add_sequence_section). Camera actor to render through instead of the camera cuts (render_sequence_frames)"),
  cameraActorPath: z.string().optional().describe("Full object path of the camera actor. Wins over cameraActorLabel (add_sequence_section). Full object path of that camera actor. Wins over cameraActorLabel (render_sequence_frames)"),
  cameraSpeed: z.number().optional().describe("Viewport camera speed, greater than 0"),
  cancel: z.boolean().optional().describe("With captureId, cancel an active warm capture and release its transient resources (default false)"),
  captureId: z.string().optional().describe("Query the latest warm capture instead of starting one; outputPath must be omitted"),
  captureLog: z.boolean().optional().describe("false drops everything the script logged except its errors (default true)"),
  captureMode: z.enum(["beauty","matte","both"]).optional().describe("beauty: opaque colour; matte: opaque coverage grayscale; both: colour with coverage alpha (default both)"),
  captureName: z.string().optional().describe("File name for the capture, without extension (default <Project>_<timestamp>)"),
  captures: z.array(z.object({ id: z.string().describe("Unique filename stem: letters, digits, underscore or hyphen"), meshPath: z.string().optional().describe("StaticMesh or SkeletalMesh asset path"), parts: z.array(z.object({ meshPath: z.string().describe("StaticMesh or SkeletalMesh asset path"), relativeTransform: z.object({ location: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Translation in centimetres, default zero"), rotation: z.object({ pitch: z.number(), yaw: z.number(), roll: z.number() }).optional().describe("Pitch, yaw and roll in degrees, default zero"), scale: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Scale, default one") }).optional().describe("Transform relative to the assembly origin") })).optional().describe("1-64 meshes forming one assembly"), aspect: z.object({ width: z.number().min(0.01).max(100).describe("Positive relative width"), height: z.number().min(0.01).max(100).describe("Positive relative height") }).optional().describe("Inventory aspect ratio; the longer output edge equals resolution") })).optional().describe("1-128 mesh captures, with unique filename-safe ids and exactly one of meshPath or parts"),
  captureTransform: z.object({ location: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Camera location"), rotation: z.object({ pitch: z.number(), yaw: z.number(), roll: z.number() }).optional().describe("Camera rotation"), scale: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Accepted for shape compatibility; a camera has no scale, so it is not applied") }).optional().describe("Camera pose as one object, the shape epic_capture_viewport takes. Each field conflicts with the matching top-level location or rotation"),
  category: z.string().optional().describe("Case-insensitive substring the log category must contain (get_output_log). Settings category, e.g. Engine (open_settings)"),
  centerNewWindow: z.boolean().optional().describe("Center new PIE windows; false places them at newWindowPosition"),
  channel: z.string().optional().describe("Channel name (Location.X, a parameter name such as Intensity or Tint.R); omit for every channel on the section (get_sequence_channel_keys). Channel name: Location.X, a parameter name such as Intensity, or Tint.R for a vector or color parameter (set_sequence_channel_keys). Location.X/Y/Z or Rotation.X/Y/Z (also x/y/z, yaw/pitch/roll) on a Transform track; the float channel on Fade or Float (set_sequence_keyframes)"),
  channels: z.union([z.array(z.string()), z.string()]).optional().describe("Trace channels or a preset, as an array or a comma-separated string. Passing it (or traceFile) adds -trace and -tracefile (launch_standalone_game). Trace channels or a preset, as an array or a comma-separated string (default 'default'). list_trace_channels lists what this build registers (start_insights_trace)"),
  classFilter: z.string().optional().describe("Actor or component class name substring; omit to match every actor"),
  className: z.string().optional().describe("Class to search for: a short name, a /Script path, a generated class name (WBP_Hud_C) or a Blueprint asset path (find_object). Reflected class declaring the static function, including project component classes: short name or /Script/Module.Class path (invoke_static_function)"),
  clearDefault: z.boolean().optional().describe("Remove the channel's default value"),
  clearExisting: z.boolean().optional().describe("Delete the channel's keys before writing (default false)"),
  clientWindowHeight: z.number().optional().describe("Height of each additional multiplayer client window"),
  clientWindowWidth: z.number().optional().describe("Width of each additional multiplayer client window"),
  combos: z.array(z.object({ index: z.number().describe("Picker index from list_dialogs"), option: z.string().optional().describe("Option to select, by its label, matched exactly first, then ignoring case"), optionIndex: z.number().optional().describe("Option to select, by its index in the picker's options") })).optional().describe("The dialog's pickers to set before anything else, through each picker's own list; indices and options come from list_dialogs, and the value each picker then shows is checked"),
  command: z.string().optional().describe("Console command to run (execute_command). Full console command; wins over name (run_stat_command)"),
  commands: z.array(z.string()).optional().describe("Several console commands, run in order in the same world; results[] reports each one"),
  commitDeletes: z.boolean().optional().describe("Use the editor's dirty-package save, which deletes the packages of deleted World Partition actors and reports written and deleted files (default false)"),
  component: z.string().optional().describe("Component subobject name to call the function on instead of the actor (invoke_function). Component subobject to call the function on instead of the actor (time_function_calls)"),
  componentClass: z.string().optional().describe("Report only components of this class or a subclass (ImagePlateComponent, CineCameraComponent, PrimitiveComponent)"),
  componentClasses: z.array(z.string()).optional().describe("Only SceneComponents of these classes; implies affectComponents"),
  componentMap: z.record(z.string(), z.unknown()).optional().describe("{childBindingNameOrGuid: componentName} for children whose component name differs from the binding name"),
  componentName: z.string().optional().describe("Root every path at the component with this instance name (get_runtime_values). SkeletalMeshComponent to read; omit for the first one (read_bone_transforms). SkeletalMeshComponent whose bones are read; omit for the first one (snapshot_actor_hierarchy)"),
  componentNames: z.array(z.string()).optional().describe("Only SceneComponents with these names; implies affectComponents"),
  container: z.string().optional().describe("Project (default) | Editor"),
  continueOnError: z.boolean().optional().describe("With commands: keep going after a command fails (default false, stop at the first failure)"),
  cpuGpuMarginPercent: z.number().optional().describe("How far ahead one side must be before the frame is called bound by it (default 10)"),
  crashFolder: z.string().optional().describe("Crash folder name, as list_crashes reports it"),
  cubemapPath: z.string().optional().describe("Skylight TextureCube (default /Engine/MapTemplates/Sky/DaylightAmbientCubemap.DaylightAmbientCubemap)"),
  cursor: z.string().optional().describe("Resume a paged read: pass back the nextCursor from the previous page, unmodified"),
  customMode: z.number().int().optional().describe("0-255, only with mode=custom"),
  cvars: z.union([z.array(z.object({ name: z.string().describe("Console variable name"), value: z.unknown().describe("Value to set; numbers and booleans are written as text") })), z.record(z.string(), z.unknown())]).optional().describe("Console variables to set, as [{name, value}] or a {name: value} object"),
  defaultValue: z.unknown().optional().describe("Value the channel holds where it has no keys"),
  deferToNextTick: z.boolean().optional().describe("Queue the call for the next engine tick, outside the editor script-execution guard, so a replicated UFUNCTION routes normally; return and out values are not reported"),
  description: z.string().optional().describe("Undo-stack label for the transaction (default MCP Edit)"),
  dialogAction: z.string().optional().describe("escape | close: dismiss the dialog without pressing a button, for a modal offering none that fits"),
  direction: z.string().optional().describe("undo (default) | redo"),
  directory: z.string().optional().describe("Package path validated recursively (default /Game/). Not with assetPath or assetPaths"),
  disable: z.union([z.array(z.string()), z.string()]).optional().describe("Channels to turn off, as an array or a comma-separated string"),
  discardUnsaved: z.boolean().optional().describe("Replace the open map even though it has unsaved changes, discarding them (default false) (create_new_level). For a map: switch even though the open map has unsaved changes, discarding them (default false) (open_asset)"),
  displayRate: z.unknown().optional().describe("Display rate: frames per second (24, 30, 60; 23.976, 29.97 and 59.94 map to the NTSC rates) or {numerator, denominator}. Bakes and display frames sample at this rate"),
  dryRun: z.boolean().optional().describe("Report what would happen to each package and clear nothing (default false) (discard_dirty). Report the targets without touching them (default TRUE; pass false to apply) (set_runtime_visibility)"),
  dumpToFile: z.boolean().optional().describe("Write the full analysis to a JSON file and return the headline numbers with its path (default false)"),
  durationS: z.number().min(1).max(600).optional().describe("Seconds before the toast fades (default 8)"),
  enable: z.union([z.array(z.string()), z.string()]).optional().describe("Channels to turn on, as an array or a comma-separated string"),
  enabled: z.boolean().optional().describe("true (default) ejects the debug camera if needed and poses it; false returns control to the player (pose_debug_camera). Hide editor-only overlays (default true); false shows them again (set_game_view). Realtime update on every level viewport (default true) (set_realtime)"),
  enabledOnly: z.boolean().optional().describe("Only channels that are currently on (default false)"),
  endFrame: z.number().optional().describe("End display frame of a custom range, exclusive (with startFrame) (mrq_create_job). Last display frame to render, inclusive. Not with endSeconds (render_sequence_frames)"),
  endFrameOffset: z.number().int().optional().describe("SkeletalAnimation only: ticks trimmed from the clip's end"),
  endPIE: z.boolean().optional().describe("End a running play session (Play, Simulate, ejected or queued) and create the level; without it the call is refused while one is up (default false) (create_new_level). For a map: end a running play session and switch; without it the switch is refused while one is up (default false) (open_asset)"),
  endSeconds: z.number().optional().describe("Section end in seconds (default one second after the start) (add_sequence_section). Window end, seconds from the start of the trace (default the end) (analyze_insights_trace). Range end in seconds, exclusive (render_sequence_frames). Range end in seconds (set_sequence_playback_range)"),
  entryNames: z.array(z.string()).optional().describe("Entries to remove"),
  entryPoint: z.string().optional().describe("Function in the file to call after loading it under runName (default ue_mcp_entry, so its main guard does not fire); its return value comes back as result"),
  ev100: z.number().optional().describe("Fixed EV100 to pin the viewport to; implies fixed exposure"),
  exactClass: z.boolean().optional().describe("Match className exactly instead of including subclasses (default false)"),
  excludeTail: z.boolean().optional().describe("Drop events buffered before the trace started (default false)"),
  extraArgs: z.string().optional().describe("Extra command-line arguments, appended verbatim"),
  factor: z.number().optional().describe("Time-scale factor, greater than 0 (e.g. 500)"),
  farClip: z.number().optional().describe("Far clip plane override"),
  file: z.string().optional().describe(".utrace to analyse, absolute or relative to Saved/Profiling (default the newest .utrace there) (analyze_insights_trace). .utrace path to write, absolute or relative (default a timestamped file under <Project>/Saved/Profiling) (start_insights_trace)"),
  filename: z.string().optional().describe("Alias for outputPath (capture_scene_png). Image path to write: absolute, or relative to the project folder (Saved/Renders/shot.png). A bare file name with no folder lands in Saved/Screenshots. .png is appended without an image extension (capture_screenshot)"),
  fileNameFormat: z.string().optional().describe("File name format, e.g. {sequence_name}.{frame_number}"),
  filePath: z.string().optional().describe("Path to the .py file: absolute, or relative to the project directory, such as Tools/import_assets.py"),
  filter: z.string().optional().describe("Case-insensitive substring the message must contain (get_output_log). Case-insensitive substring over channel name and description (list_trace_channels). Substring of the test names to run (run_automation_tests)"),
  fixed: z.boolean().optional().describe("Use a fixed exposure rather than eye adaptation"),
  focusActorLabel: z.string().optional().describe("Frame the camera on this actor's bounds"),
  focusActorPath: z.string().optional().describe("Full object path of the actor to frame. Wins over focusActorLabel"),
  focusDirection: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Framing direction from the focus actor (default front and above)"),
  focusMargin: z.number().optional().describe("Positive bounds fill margin; higher pulls back (default 1.5)"),
  folder: z.string().optional().describe("Output folder (default <Project>/Saved/Profiling/CSV)"),
  force: z.boolean().optional().describe("game mode, resuming only: clear the world's pauser when the game refuses to unpause (default false)"),
  format: z.string().optional().describe("png | jpg | exr | bmp; replaces the job's other image outputs (default png when the job has none) (mrq_create_job). Image format; only png (render_sequence_frames)"),
  fov: z.number().optional().describe("Capture FOV in degrees, greater than 0 and less than 180 (default 90) (capture_scene_png). Fixed camera FOV in degrees (default 90) (render_sequence_frames). Field of view in degrees, greater than 0 and less than 180 (set_viewport_view)"),
  frame: z.number().optional().describe("Playhead position as a frame number, read in timeUnit"),
  frameStep: z.number().optional().describe("Render every Nth frame (default 1)"),
  frameType: z.enum(["game","rendering"]).optional().describe("Frames to measure: game (default) or rendering"),
  fullyLoadTextures: z.boolean().optional().describe("Stream textures in and flush the render thread before the capture (default true) (capture_scene_png). Wait across real editor frames for requested texture mips (default true); a 60s item timeout reports blocked (render_mesh_studio). Stream textures in before each capture (default true) (render_sequence_frames)"),
  functionName: z.string().optional().describe("BlueprintCallable or Exec UFUNCTION on the actor, or on component (invoke_function). UFUNCTION to call; an unknown name lists the available ones (invoke_object_function). Static UFUNCTION on the class (invoke_static_function). BlueprintCallable or Exec UFUNCTION to call on each actor (or on component) (time_function_calls)"),
  gameView: z.boolean().optional().describe("Game view on or off: hides editor-only sprites, icons and selection, as G does"),
  graph: z.string().optional().describe("MovieGraphConfig asset: render through Movie Render Graph instead of a preset"),
  height: z.number().optional().describe("Capture height in pixels (default 720) (capture_scene_png). Viewport height to read y against, when picking from a screenshot of another resolution (hit_test_viewport_pixel). Output height in pixels (with width) (mrq_create_job). Frame height in pixels (default 720) (render_sequence_frames)"),
  hidden: z.boolean().optional().describe("true hides the target, false shows it"),
  hitchMilliseconds: z.number().optional().describe("How long to stall the game thread (default 250, max 5000)"),
  hitchThresholdMs: z.number().optional().describe("A frame at or over this many milliseconds is a hitch (default 50)"),
  host: z.string().optional().describe("Trace server for traceTarget=network (default 127.0.0.1)"),
  hyperlinkText: z.string().optional().describe("Link label on the toast. Needs hyperlinkUrl"),
  hyperlinkUrl: z.string().optional().describe("http or https URL the link opens in the default browser"),
  ignoreActors: z.array(z.string()).optional().describe("Actor labels to skip"),
  includeChildActors: z.boolean().optional().describe("List each ChildActorComponent with its attach socket, child actor and distance to the socket (default true)"),
  includeChildren: z.boolean().optional().describe("Also retarget the binding's component possessables to the new actor's components (default true)"),
  includeCollision: z.boolean().optional().describe("Collision of every primitive on the actor and its child actors (default true)"),
  includeContent: z.boolean().optional().describe("Include content packages (default true)"),
  includeDefaults: z.boolean().optional().describe("Include class default objects and archetypes (default false)"),
  includeEntries: z.boolean().optional().describe("Also list sections and entries for every matched menu (default false)"),
  includeFunctions: z.boolean().optional().describe("Include each library's static BlueprintCallable functions (default true)"),
  includeMaps: z.boolean().optional().describe("Include map packages (default true)"),
  includeProperties: z.boolean().optional().describe("Include reflected property metadata (default true)"),
  includeSectionDetails: z.boolean().optional().describe("Add each section's blend type, attach socket, first-key transform values and channels with key times. Without it every section still lists its class, range, isActive and rowIndex"),
  includeValues: z.boolean().optional().describe("Include current property values (default false)"),
  index: z.number().optional().describe("Which open transaction to cancel (default 0)"),
  inputMode: z.string().optional().describe("gameOnly (default) | gameAndUI | uiOnly"),
  interpolation: z.string().optional().describe("cubic (default) | linear | constant, for keys without their own (set_sequence_channel_keys). cubic (default) | linear | constant; a key's own interpolation wins (set_sequence_keyframes)"),
  invalidateHitProxies: z.boolean().optional().describe("Also invalidate hit proxies, needed before a hit test (default true)"),
  items: z.array(z.object({ index: z.number().describe("Row index from list_dialogs"), checked: z.boolean().describe("Whether the row ends up ticked") })).optional().describe("The dialog's own tickable rows to set before the button is pressed; indices come from list_dialogs, and rows left out keep their state"),
  jobId: z.string().optional().describe("Job id returned by render_mesh_studio; already-finished jobs are returned unchanged (cancel_mesh_studio_render). Job id returned by render_mesh_studio (get_mesh_studio_render)"),
  jobIndex: z.number().int().optional().describe("Queue index of the job to delete, when jobName is not given"),
  jobName: z.string().optional().describe("Job name, unique in the queue (default the sequence name) (mrq_create_job). Name of the job to delete (mrq_delete_job). List the files under this job's output folder (mrq_list_outputs)"),
  jobNames: z.array(z.string()).optional().describe("Jobs to render (default every enabled job in the queue)"),
  keyframes: z.array(z.record(z.string(), z.unknown())).optional().describe("Keys as [{seconds | frame | tick, value, interpolation?}]; frame is a display frame, value a number or boolean (set_sequence_channel_keys). Keys to add, as [{seconds | frame | tick, value, interpolation?}]; frame is read at the display rate. A key with no time is refused (set_sequence_keyframes)"),
  kwargs: z.record(z.string(), z.unknown()).optional().describe("Keyword arguments for the entryPoint call"),
  label: z.string().optional().describe("Alias for description"),
  labelContains: z.string().optional().describe("Only actors whose label or name contains this"),
  lastN: z.number().int().optional().describe("Alias for maxLines"),
  latentTimeoutSeconds: z.number().optional().describe("How long one test's latent command queue may take before it is reported abandoned (default 5, max 120)"),
  launchSeparateServer: z.boolean().optional().describe("Launch a separate dedicated server"),
  level: z.string().optional().describe("Low | Medium | High | Epic | Cinematic (default Epic)"),
  levelPath: z.string().optional().describe("Long package path of the new level, e.g. /Game/Maps/MyLevel. Validated before the engine is asked"),
  lightingPreset: z.enum(["studio"]).optional().describe("Studio lighting preset (default studio)"),
  limit: z.number().optional().describe("Most menus to return (default 200) (dump_tool_menus). Objects on this page (default 50, max 1000) (find_object). Max rows for a pattern search (default 100, max 1000) (get_cvars). Max properties returned (default 200) (get_object_properties). Lines on this page (default 200, max 4096) (get_output_log). Crash folders on this page (default 50, max 500) (list_crashes). Files to return, newest first (default 200, max 5000) (mrq_list_outputs). Max bones when bones is omitted (default 200) (read_bone_transforms). Matches on this page (default 100, max 4096) (search_log)"),
  location: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Camera location (capture_scene_png, set_viewport_camera). Camera location; omit to keep the current one (pose_debug_camera). Fixed camera location, when no camera actor is given (render_sequence_frames). Destination; omit to keep the current location (teleport_runtime_actor)"),
  logName: z.string().optional().describe("Listing to read (MapCheck, AssetCheck, PIE, LoadErrors...); omit to list the registered ones"),
  lookAtActorLabel: z.string().optional().describe("Aim at this PIE actor's bounds center; wins over rotation"),
  lookAtActorPath: z.string().optional().describe("Full path of the PIE actor to aim at. Wins over lookAtActorLabel"),
  map: z.string().optional().describe("World asset path to render in (default the level open in the editor)"),
  mapName: z.string().optional().describe("Map to open in the standalone process"),
  matchSubclasses: z.boolean().optional().describe("Match subclasses of actorClass and componentClasses (default true)"),
  materialParameterCollection: z.string().optional().describe("Material Parameter Collection asset a MaterialParameterCollection track animates (required for that track type)"),
  maxActors: z.number().int().min(1).optional().describe("Most actors matched by actorClass or labelContains (default 100)"),
  maxBookmarks: z.number().int().optional().describe("Bookmark rows returned; count covers them all (default 100, max 1000)"),
  maxButtons: z.number().int().optional().describe("Buttons reported per window (default 200)"),
  maxDistance: z.number().optional().describe("Max ray length in cm (default 200000)"),
  maxEntries: z.number().optional().describe("Cap on entries returned (default 50)"),
  maxFrames: z.number().optional().describe("Refuse a range with more frames than this (default 300, max 5000) (render_sequence_frames). End the capture by itself after this many frames (default: run until stop_csv_profile) (start_csv_profile)"),
  maxHitches: z.number().int().optional().describe("Hitch rows returned; count covers them all (default 50, max 500)"),
  maxLines: z.number().int().optional().describe("Messages to return (default 200) (get_message_log). How far back into the ring buffer to read (default 100, or the whole 4096-line buffer when filter or category is given) (get_output_log)"),
  maxLogChars: z.number().optional().describe("Keep only the last N characters of logged output"),
  maxMessages: z.number().int().optional().describe("Messages to return (default 500, max 5000)"),
  maxResults: z.number().int().optional().describe("Cap on matching lines collected out of the 4096-line ring buffer (default 4096)"),
  maxTargets: z.number().int().optional().describe("Upper bound on resolved actor and component targets; a larger set is refused rather than truncated"),
  maxTests: z.number().optional().describe("Cap on tests to run (default 50)"),
  maxTextChars: z.number().int().optional().describe("Characters kept per text (default 2000)"),
  maxTexts: z.number().int().optional().describe("Texts reported per window (default 200)"),
  maxValueLength: z.number().optional().describe("Truncate each exported value past this many characters (default 2000)"),
  menuPath: z.string().optional().describe("One menu, with every section and entry (e.g. ContentBrowser.ToolBar, LevelEditor.MainMenu.Window) (dump_tool_menus). Registered menu name, as dump_tool_menus lists it (remove_menu_entries)"),
  message: z.string().optional().describe("Message text"),
  mode: z.string().optional().describe("none | walking | navwalking | falling | swimming | flying | custom (set_movement_mode). game (default): the game's own pause, as SetGamePaused | debug: the editor's Pause/Resume play buttons, for every PIE world (set_pie_paused). fixed | auto (set_viewport_exposure)"),
  modify: z.object({ argument: z.string().describe("Struct parameter of functionName to fill"), getter: z.string().describe("Zero-argument UFUNCTION on the same object that returns that struct"), patch: z.record(z.string(), z.unknown()).optional().describe("Field name or dotted path to structured JSON value, applied to the struct the getter returned") }).optional().describe("Read-modify-write of a struct argument: the zero-argument getter's struct, with patch applied, is passed as that argument"),
  mountPointRoot: z.string().optional().describe("Package root, such as /MyPlugin/Python/Extra, that gives Python types generated from this path stable names"),
  name: z.string().optional().describe("Name of the new Level Sequence asset (create_level_sequence). Console variable to read (get_cvars). Bare stat name such as unit, fps, game or gpu, prefixed with 'stat ' (default fps) (run_stat_command)"),
  nameContains: z.string().optional().describe("Case-insensitive substring of the object name"),
  namePattern: z.string().optional().describe("Filter the registered menu names by wildcard or substring"),
  names: z.array(z.string()).optional().describe("Console variables to read"),
  nearClip: z.number().optional().describe("Near clip plane; negative clears the override"),
  netMode: z.string().optional().describe("standalone | listen | client"),
  newWindowHeight: z.number().optional().describe("Play-in-New-Window height"),
  newWindowPosition: z.object({ x: z.number().describe("Screen X in pixels"), y: z.number().describe("Screen Y in pixels") }).optional().describe("Screen position of a new PIE window; setting it turns centerNewWindow off unless that is also passed"),
  newWindowWidth: z.number().optional().describe("Play-in-New-Window width"),
  numClients: z.number().optional().describe("Number of PIE clients"),
  objectPath: z.string().optional().describe("Object, asset, class or Blueprint path. A class or Blueprint resolves to its default object (describe_object, get_property, set_property). Check one path: reports found and isValid rather than failing when it is gone. Wins over the search filters (find_object). Object path of the live instance. Wins over target (get_object_properties, invoke_object_function, set_object_property)"),
  onConflict: z.string().optional().describe("When the asset already exists: skip (default) returns it untouched | error refuses; it never overwrites (create_level_sequence). When the level exists: skip (default) returns it untouched, error refuses (create_new_level)"),
  orthoZoom: z.number().optional().describe("Orthographic zoom, within the engine's own limits"),
  outerPath: z.string().optional().describe("Only objects somewhere under this outer, such as one level or world"),
  outputDir: z.string().optional().describe("Absolute or project-relative directory for <id>.png and a job-specific JSON manifest (render_mesh_studio). Absolute or project-relative directory for the frames (default Saved/SequenceFrames/<sequence>) (render_sequence_frames)"),
  outputDirectory: z.string().optional().describe("Output folder; {project_dir} and the other Movie Render Queue tokens are kept as written (default {project_dir}/Saved/MovieRenders/) (mrq_create_job). List the files under this folder instead (mrq_list_outputs)"),
  outputPath: z.string().optional().describe("File for dumpToFile; relative paths resolve under Saved/ (default Saved/UE_MCP/TraceAnalysis/<trace>.analysis.json) (analyze_insights_trace). Absolute or project-relative PNG path to write; required when starting a capture (capture_scene_png). Alias for filename (capture_screenshot). JSON file to write, absolute or project-relative (dump_sequence_keys)"),
  owner: z.string().optional().describe("Name of what owns the path; remove_python_path with only owner removes all of its paths (add_python_path). Only the paths of this owner (default: every owner) (list_python_paths). Owner it was added under; alone, removes every path of that owner (remove_python_path)"),
  packagePath: z.string().optional().describe("Destination folder (default /Game/Cinematics)"),
  packages: z.array(z.string()).optional().describe("Long package names to clear, as editor(list_dirty_packages) reports them (e.g. /Engine/Maps/Entry). Only these are touched"),
  parameterType: z.string().optional().describe("scalar | bool | vector | vector2d | color: adds a missing parameter to a parameter section. Inferred from the collection on a Material Parameter Collection track"),
  path: z.string().optional().describe("Absolute path of an existing folder to put on sys.path (add_python_path). Alias for sequencePath (add_sequence_section, get_sequence_binding_components, get_sequence_channel_keys, play_sequence, rebind_possessable, remove_sequence_section, render_sequence_frames, resolve_sequence_bindings, scrub_sequence, set_sequence_channel_keys, set_sequence_display_rate, set_sequence_keyframes, set_sequence_playback_range). Alias for assetPath (add_sequence_track, get_sequence_info, open_asset). Alias for objectPath (describe_object, get_property, set_property). Path to remove, as it was added (remove_python_path). Alias for filePath (run_python_file)"),
  paths: z.array(z.string()).optional().describe("Level Sequences to dump (1 to 2000) (dump_sequence_keys). Dotted property or function paths to evaluate per match. A function segment may carry literal arguments, e.g. GetBalance(gold, 2) (get_runtime_values)"),
  pattern: z.string().optional().describe("Exact pattern of the policy to clear; omit to clear every policy (clear_dialog_policy). Substring matched against every registered console variable. Pass at least one of name, names and pattern (get_cvars). Case-insensitive substring of the library class name or its Python name (list_function_libraries). Substring matched case-insensitively against the dialog title and message (set_dialog_policy)"),
  paused: z.boolean().optional().describe("true pauses the running trace, false resumes it (default true) (pause_insights_trace). true pauses, false resumes (set_pie_paused)"),
  pieAction: z.string().optional().describe("start | stop | status (default status)"),
  pieInstance: z.number().int().min(0).optional().describe("PIE world to target: 0 = server/primary, 1..N = clients. See list_pie_instances (capture_scene_png, capture_screenshot, execute_command, find_object, get_object_properties, get_runtime_value, get_runtime_values, invoke_function, invoke_object_function, invoke_object_functions, invoke_static_function, pose_debug_camera, read_bone_transforms, restore_runtime_visibility, set_buffer_visualization, set_movement_mode, set_object_property, set_pie_paused, set_pie_view_target, set_runtime_visibility, snapshot_actor_hierarchy, teleport_runtime_actor, time_function_calls). PIE world to read (default: the primary world, or the first client world when the primary is a dedicated server). See list_pie_instances (get_pie_pawn). Which PIE world: 0 = server or primary, 1..N = clients. See editor(list_pie_instances) (get_sequence_runtime_bindings). PIE client whose player controller gets the input mode: its FWorldContext::PIEInstance (see pie(clients)). Omitted: the editor's own player, never the first world context, which is the server on a dedicated session (stage_game_input)"),
  pitch: z.number().optional().describe("Control-rotation pitch"),
  platform: z.string().optional().describe("Target platform (default Windows)"),
  playerIndex: z.number().optional().describe("Local player whose console runs a PIE command (default 0) (execute_command). Player index for target=playercontroller, playerpawn, or a LocalPlayer subsystem (default 0) (get_object_properties, invoke_object_function, set_object_property). 0-based player index (default 0) (get_pie_pawn). Local player whose debug camera is used (default 0) (pose_debug_camera). Player whose view target is set (default 0) (set_pie_view_target)"),
  playMode: z.string().optional().describe("viewport | new_window | standalone: where the Play button and every bridge PIE launch play. Actions that drive the PIE world play in the viewport when this is standalone"),
  playRate: z.number().optional().describe("SkeletalAnimation only: clip play rate, above 0 (default 1)"),
  postEditChange: z.boolean().optional().describe("Fire PostEditChangeProperty after the write (default false)"),
  prefix: z.string().optional().describe("Purge sys.modules entries starting with this prefix; must be non-empty"),
  preset: z.string().optional().describe("MoviePipelinePrimaryConfig asset to copy into the job's configuration"),
  projection: z.string().optional().describe("perspective | top | bottom | left | right | front | back | orthoFreelook. Switched before the pose is applied"),
  propagateToChildren: z.boolean().optional().describe("Also take each matched component's descendants (default true)"),
  propertyName: z.string().optional().describe("Property name; dotted and indexed paths reach component and struct fields"),
  propertyNames: z.array(z.string()).optional().describe("Dotted or indexed property paths to report instead of every property (describe_object). Only these properties. The Details-panel spelling is accepted, and a dotted or indexed path (StashWorld.KickRadiusCm, CharacterMovement.GroundFriction, Items[0].Count) reads into structs, subobjects and components (get_object_properties). Properties or dotted paths to read, in C++ or Python spelling (bHoldout, cast_shadow, LightingChannels.bChannel1); [\"*\"] reads every editable property. Default: the primitive rendering flags (CastShadow, bAffectDynamicIndirectLighting, bVisibleInRayTracing, bHoldout, LightingChannels, custom depth and stencil, visibility) (get_sequence_binding_components)"),
  propertyPath: z.string().optional().describe("Dotted chain of object-reference properties followed from objectPath or target to the object actually used, e.g. GameSettings.Game Settings; a segment may index an array (Items[2]) or name a component on an actor"),
  quality: z.string().optional().describe("Preview (default) | Medium | High | Production"),
  query: z.string().optional().describe("Case-insensitive substring to search the captured log for"),
  readProperties: z.array(z.string()).optional().describe("Actor properties to read back after the calls, as export text"),
  regionCategory: z.string().optional().describe("Category shown alongside the region in Unreal Insights"),
  regionName: z.string().optional().describe("Name the bracket is keyed by; end_profile_region closes it (begin_profile_region). Name the region was opened under (end_profile_region)"),
  relativeTo: z.string().optional().describe("Bone or socket whose live frame every sample is expressed in; supersedes space"),
  renameBinding: z.boolean().optional().describe("Rename the binding to the new actor's label (default false)"),
  repeat: z.number().int().min(1).optional().describe("Calls per actor (default 1, at most 1000)"),
  resolution: z.number().int().min(64).max(4096).optional().describe("Longest image edge in pixels (default 512); shorter edge at least 32"),
  response: z.string().optional().describe("yes | no | ok | cancel | retry | continue | yesall | noall. On a Slate modal it presses whichever button carries that meaning; an unknown keyword is refused"),
  restore: z.boolean().optional().describe("Put back the entries earlier calls removed from this menu in this session (the rollback of an entry removal)"),
  resultVariable: z.string().optional().describe("Top-level Python variable to return as result, separate from the log (default result with entryPoint)"),
  resX: z.number().optional().describe("Window width (default 1280)"),
  resY: z.number().optional().describe("Window height (default 720)"),
  roll: z.number().optional().describe("Control-rotation roll"),
  rollbackToken: z.string().optional().describe("Token from a non-dry-run set_runtime_visibility, valid for that PIE session only"),
  rotation: z.object({ pitch: z.number(), yaw: z.number(), roll: z.number() }).optional().describe("Camera rotation (capture_scene_png, set_viewport_camera). Camera rotation; omit to keep the current one (pose_debug_camera). Fixed camera rotation (render_sequence_frames). Destination rotation; omit to keep the current one (teleport_runtime_actor)"),
  runName: z.string().optional().describe("Module name to run the file under through runpy, with sys.argv set to the file plus args. __main__ makes an if __name__ == '__main__' guard fire"),
  runUnderOneProcess: z.boolean().optional().describe("Run every client in the editor process"),
  sampleEndFrame: z.number().optional().describe("Last display frame to evaluate, inclusive"),
  sampleStartFrame: z.number().optional().describe("Also evaluate the channel from this display frame"),
  sampleStep: z.number().optional().describe("Display frames between samples (default 1)"),
  save: z.boolean().optional().describe("Save the package to disk after the write (default true; false leaves it dirty)"),
  saveFirst: z.boolean().optional().describe("Save the open map and its dirty external actor packages before replacing it (default false) (create_new_level). For a map: save the open map's unsaved packages before switching (default false) (open_asset)"),
  seconds: z.number().optional().describe("Playhead position in seconds. Pass exactly one of seconds and frame"),
  section: z.string().optional().describe("Settings section, e.g. Physics, or a combined Engine.Physics (open_settings). Section to remove whole, or the section the entries are in (remove_menu_entries)"),
  sectionIndex: z.number().int().optional().describe("Section index on the track (default 0) (get_sequence_channel_keys, set_sequence_channel_keys). Index of the section to remove, as get_sequence_info lists them (remove_sequence_section). Target section index (default 0) (set_sequence_keyframes)"),
  sequence: z.string().optional().describe("Level Sequence asset path to render"),
  sequenceAction: z.string().optional().describe("play (default) | pause | stop"),
  sequencePath: z.string().optional().describe("Level Sequence asset path (add_sequence_section, get_sequence_binding_components, get_sequence_channel_keys, rebind_possessable, remove_sequence_section, resolve_sequence_bindings, set_sequence_channel_keys, set_sequence_display_rate, set_sequence_keyframes, set_sequence_playback_range). Report only actors playing this sequence (get_sequence_runtime_bindings). Level Sequence to open and drive; omit to drive the one already open (play_sequence). Level Sequence to render (render_sequence_frames). Level Sequence to open and scrub; omit to scrub the one already open (scrub_sequence)"),
  set: z.array(z.object({ row: z.string().optional().describe("Id of a table row from form.tables[].rows[].id"), checkbox: z.string().optional().describe("Id of a checkbox from form.checkboxes[].id"), checked: z.boolean().optional().describe("Whether the row or checkbox ends up ticked"), textField: z.number().optional().describe("Index of a text field from form.textFields[].index"), text: z.string().optional().describe("The text the field ends up holding"), combo: z.number().optional().describe("Index of a combo from form.combos[].index"), option: z.string().optional().describe("Combo option to select, by its label"), optionIndex: z.number().optional().describe("Combo option to select, by its index") })).optional().describe("The dialog's form controls to set before the button is pressed, named as list_dialogs reports them under form: a table row or checkbox by id, a text field or combo by index. Each is read back under setApplied, and a row id the dialog no longer has refuses the call with its current rows"),
  severity: z.string().optional().describe("Severity-name substring: Error | Warning | PerformanceWarning | Info (get_message_log, run_map_check). error | warning | info (log_map_check_message). Icon and colour of the toast (default info) (show_notification)"),
  showFlags: z.record(z.string(), z.unknown()).optional().describe("Show flag name to true or false, such as {\"Fog\": false, \"Bloom\": false}; names as the ShowFlag.<Name> console variables spell them"),
  showMouseCursor: z.boolean().optional().describe("Show the mouse cursor (default false for gameOnly, true otherwise)"),
  space: z.string().optional().describe("world (default) | component"),
  startFrame: z.number().optional().describe("First display frame of a custom range (with endFrame) (mrq_create_job). First display frame to render. Not with startSeconds (render_sequence_frames)"),
  startFrameOffset: z.number().int().optional().describe("SkeletalAnimation only: ticks (the sequence's tick resolution, 24000/s by default) trimmed from the clip's start. Half a display frame samples a Step-interpolated clip inside each key"),
  startSeconds: z.number().optional().describe("Section start in seconds (add_sequence_section). Window start, seconds from the start of the trace (default 0) (analyze_insights_trace). Range start in seconds (default the playback range) (render_sequence_frames). Range start in seconds (set_sequence_playback_range)"),
  steps: z.number().int().optional().describe("How many steps to apply (default 1)"),
  stopMovement: z.boolean().optional().describe("Stop the movement component so the move is not undone (default true)"),
  subsystemClass: z.string().optional().describe("Subsystem class name or /Script path, with target=subsystem: world, game instance, local player (by playerIndex), engine or editor"),
  subText: z.string().optional().describe("Second line under the headline"),
  sweep: z.boolean().optional().describe("Move along the way and stop at the first blocking hit, returned as blocked and hit (default false)"),
  tabId: z.string().optional().describe("Registered editor tab id, e.g. ProjectSettings, OutputLog or ContentBrowserTab1"),
  target: z.string().optional().describe("auto (default) | pie | editor | window (capture_screenshot). gameinstance | gamemode | gamestate | playercontroller | playerpawn | subsystem (get_object_properties, invoke_object_function, set_object_property). editor (default) for a level viewport, pie for the running game viewport (set_buffer_visualization)"),
  templateLevel: z.string().optional().describe("Level to copy; omit, Empty or None for a blank level"),
  text: z.string().optional().describe("Headline of the toast"),
  textFields: z.array(z.object({ index: z.number().describe("Text field index from list_dialogs"), text: z.string().describe("The text the field ends up holding") })).optional().describe("The dialog's text fields to set after the pickers, each committed as Enter commits it; indices come from list_dialogs"),
  threads: z.enum(["game","all"]).optional().describe("game (default): timers on the game thread only | all: every CPU thread"),
  timerSort: z.enum(["inclusive","exclusive"]).optional().describe("Order of topTimers: inclusive (default) or exclusive time"),
  timersPerFrame: z.number().int().optional().describe("Timers listed per worst frame, by exclusive time (default 5, max 20)"),
  timeUnit: z.string().optional().describe("How to read frame: display (default, the frame numbers Sequencer shows) | tick (the units get_sequence_info's playbackRange reports)"),
  topTimers: z.number().int().optional().describe("Timers to list over the window (default 20, max 200)"),
  traceFile: z.string().optional().describe(".utrace path for the standalone process to write"),
  traceTarget: z.string().optional().describe("file (default, writes a .utrace) | network (streams to a trace server) | none (memory only)"),
  trackIndex: z.number().int().optional().describe("Which matching track, when several match (default 0)"),
  trackName: z.string().optional().describe("Track display name; for a Material Parameter Collection track also the collection's name or path"),
  trackType: z.string().optional().describe("Transform | Float | SkeletalAnimation | CameraCut | Audio | Event | Fade | MaterialParameterCollection, or a track class name (add_sequence_section, add_sequence_track, set_sequence_keyframes). Track type or class name (Transform, Fade, MaterialParameterCollection, MovieSceneFloatTrack). Pass this or trackName (get_sequence_channel_keys, remove_sequence_section, set_sequence_channel_keys)"),
  truncate: z.boolean().optional().describe("Overwrite the target file if it exists (default true)"),
  value: z.unknown().optional().describe("New value as structured JSON, the form get_property returns under value"),
  velocity: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Velocity written to the CharacterMovementComponent"),
  viewDirection: z.object({ x: z.number(), y: z.number(), z: z.number() }).optional().describe("Direction from subject toward camera (default 1,-1.35,0.9), finite and nonzero"),
  viewMode: z.string().optional().describe("With buffer=off, the view mode to return to (default Lit) (set_buffer_visualization). Lit | Unlit | Wireframe | LightingOnly | DetailLighting | ShaderComplexity | ... get_viewport_state lists what this build supports (set_view_mode)"),
  viewportIndex: z.number().optional().describe("Level viewport to act on (default the active one)"),
  viewportType: z.string().optional().describe("Perspective | Top | Bottom | Left | Right | Front | Back | OrthoFreelook"),
  wait: z.boolean().optional().describe("Wait for the render and answer with its outputs, reporting progress (default true); false returns once it starts"),
  waitForAssetRegistry: z.boolean().optional().describe("start only: block until the AssetRegistry initial scan completes, since PIE silently no-ops during it on a cold editor (default true)"),
  waitUntilIdle: z.boolean().optional().describe("Poll between game-thread ticks until shaders are idle; timeoutMs is the server routing budget (default 60000)"),
  warmupFrames: z.number().optional().describe("0 (default) keeps synchronous capture; 1-240 starts a tick-driven normal-streaming capture and returns captureId"),
  warmupTimeoutSeconds: z.number().optional().describe("Warm capture deadline checked between frames and before export, 1-120 seconds (default 60)"),
  wholeMenu: z.boolean().optional().describe("Remove the whole menu"),
  width: z.number().optional().describe("Capture width in pixels (default 1280) (capture_scene_png). Viewport width to read x against, when picking from a screenshot of another resolution (hit_test_viewport_pixel). Output width in pixels (with height) (mrq_create_job). Frame width in pixels (default 1280) (render_sequence_frames)"),
  windowed: z.boolean().optional().describe("Run windowed rather than fullscreen (default true)"),
  windowId: z.number().int().optional().describe("Window to close, by the id list_windows reported (close_window). Describe only this window, by the id list_windows or list_dialogs reported (list_windows). Window to press a button on, by the id list_windows reported (press_window_button)"),
  world: z.string().optional().describe("World scope: editor | pie (default pie while PIE runs, else editor) (capture_scene_png). editor (default) | pie | auto: pie runs it as a PIE player, through that player's console, cheat manager and world (execute_command). World scope: any (default) | editor | pie. A scoped search includes objects outered to that world's GameInstance or LocalPlayers (UMG widgets, LocalPlayer subsystems) (find_object). World scope: editor | pie | auto. Each action names its own default (get_object_properties, get_runtime_value, get_runtime_values, invoke_object_function, invoke_object_functions, pose_debug_camera, read_bone_transforms, restore_runtime_visibility, set_movement_mode, set_object_property, set_pie_paused, set_pie_view_target, set_runtime_visibility, snapshot_actor_hierarchy, teleport_runtime_actor). auto (default: PIE when running, else editor) | pie | editor (get_sequence_runtime_bindings). editor (default) | pie | auto (invoke_function, time_function_calls). editor (default) | pie | game | auto (invoke_static_function)"),
  worldContextParam: z.string().optional().describe("UObject* parameter to fill with the selected world; detected from WorldContext metadata and for WorldContextObject when omitted"),
  worldPartition: z.boolean().optional().describe("Create a blank World Partition level with one file per actor (default false); a templateLevel decides this itself"),
  worldPath: z.string().optional().describe("Exact PIE UWorld path or name to capture"),
  worstFrames: z.number().int().optional().describe("Slowest frames to list with their top timers (default 10, max 50)"),
  x: z.number().optional().describe("Viewport pixel X"),
  y: z.number().optional().describe("Viewport pixel Y"),
  yaw: z.number().optional().describe("Control-rotation yaw"),
};

/** Declare an action for a spec'd bridge method: effect, summary, method. */
export const specBp = makeSpecBp(handlerSpecs);
