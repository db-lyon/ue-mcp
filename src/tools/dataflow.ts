// @session per-session: Every category tool is cloned per session and dispatches against the addressed editor.
import type { ToolDef } from "../surface/tool-types.js";
import { categoryTool } from "../surface/category-tool.js";
import { actions as epicActions, schema as epicSchema } from "./epic/dataflow.generated.js";
import { specBp, schema as specSchema } from "./specs/dataflow.generated.js";

/**
 * Dataflow graphs. Graph authoring is contributed by Unreal's own toolsets:
 * every `epic_*` action here is a generated declaration wrapping an engine
 * tool, advertised on every engine and explaining what is missing on one that
 * cannot serve it.
 *
 * The native actions cover what those toolsets leave out: running a graph's
 * terminal node so the asset it builds is actually written (#2234).
 */
export const dataflowTool: ToolDef = categoryTool(
  "dataflow",
  "Dataflow graphs: node and pin authoring, variables, comment boxes, templates, creation of Dataflow-compatible assets (Chaos geometry and simulation graphs), and evaluating a graph's terminal node to write the asset it generates. Graph authoring requires UE 5.8+ with the Dataflow toolsets available.",
  {
    evaluate_terminal: specBp("mutate", "Run a Dataflow graph's terminal node against the asset it generates and write the result, as the Dataflow editor's Evaluate does: a Voronoi-fractured Geometry Collection, for one. assetPath is the generated asset; the graph defaults to the one it has assigned (its DataflowInstance, or an embedded graph) and the terminal to the asset's own terminal name, else every terminal is evaluated. Returns changed (whether the asset's data differs afterwards), and for a Geometry Collection its rootIndex and transformCount before and after. An unchanged asset carries a warning naming the terminal, since a terminal that does not exist evaluates silently. The package is written to disk only when its data changed. Assign the result to a placed or Blueprint GeometryCollectionComponent with level(set_actor_property) or blueprint(set_component_property) on RestCollection, which goes through SetRestCollection (#2234).", "dataflow_evaluate_terminal"),
    ...epicActions,
  },
  { ...specSchema, ...epicSchema }, { label: { description: "Dataflow graphs, Chaos geometry and simulation assets (UE 5.8+)" } },
);
