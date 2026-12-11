// @session independent: Generated parameter declarations from the recorded C++ specs; data only, with no editor state.
// GENERATED FILE - do not edit.
//
// Written by scripts/generate-handler-specs.mjs from tests/golden/handler-specs.json,
// which is recorded from the parameter specs the C++ handlers register with
// (npm run specs:record). To change a parameter, change its RegisterHandler
// spec, re-record, and regenerate (#1057).
import { z } from "zod";
import { makeSpecBp, type HandlerSpecs } from "../../surface/handler-spec.js";

/** The recorded contract of every spec'd dataflow handler. */
export const handlerSpecs: HandlerSpecs = {
  "dataflow_evaluate_terminal": {
    "category": "dataflow",
    "params": [
      {
        "name": "assetPath",
        "type": "string",
        "required": true,
        "description": "The asset the graph generates, such as a Geometry Collection"
      },
      {
        "name": "dataflowPath",
        "type": "string",
        "required": false,
        "description": "Dataflow graph to run, an asset or an embedded object path; default the graph the asset has assigned"
      },
      {
        "name": "terminalName",
        "type": "string",
        "required": false,
        "description": "Terminal node to evaluate; default the asset's own terminal, else every terminal"
      },
      {
        "name": "save",
        "type": "boolean",
        "required": false,
        "description": "Save the asset when the evaluation changed it (default true)",
        "default": true
      }
    ]
  }
};

/** Every key the spec'd dataflow handlers declare, aliases included. */
export const schema: Record<string, z.ZodType> = {
  assetPath: z.string().optional().describe("The asset the graph generates, such as a Geometry Collection"),
  dataflowPath: z.string().optional().describe("Dataflow graph to run, an asset or an embedded object path; default the graph the asset has assigned"),
  save: z.boolean().optional().describe("Save the asset when the evaluation changed it (default true)"),
  terminalName: z.string().optional().describe("Terminal node to evaluate; default the asset's own terminal, else every terminal"),
};

/** Declare an action for a spec'd bridge method: effect, summary, method. */
export const specBp = makeSpecBp(handlerSpecs);
