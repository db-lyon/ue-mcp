// @session per-session: Every category tool is cloned per session and dispatches against the addressed editor.
/**
 * blueprint(diff) with `against` (#1487). A checkpoint lives in this process's
 * shadow history, so the call is answered here: the checkpoint's copy is
 * exported and diffed in the editor with checkpoint_diff_blueprint. Every other
 * form, a source control revision included, goes to diff_blueprint, which
 * fetches the revision through the editor's provider.
 *
 * blueprint(export_nodes_t3d) reads `against` the same way, to export a graph
 * as it was in that earlier state.
 */
import type { BridgeActionSpec, ToolContext } from "../surface/tool-types.js";
import { checkpointsFor } from "../checkpoints/service.js";

export type DiffAgainst = { kind: "checkpoint"; id: string } | { kind: "revision"; revision: string };

/**
 * What `against` names. checkpoint:<id> and revision:<rev> say so; a bare id is a
 * checkpoint when the project's history has one with that prefix, else a revision.
 */
export async function resolveAgainst(against: string, hasCheckpoint: (id: string) => Promise<boolean>): Promise<DiffAgainst> {
  const value = against.trim();
  const prefixed = /^(checkpoint|revision):\s*(.*)$/i.exec(value);
  if (prefixed) {
    const id = prefixed[2].trim();
    if (!id) throw new Error(`against '${value}' names no ${prefixed[1].toLowerCase()}`);
    return prefixed[1].toLowerCase() === "checkpoint" ? { kind: "checkpoint", id } : { kind: "revision", revision: id };
  }
  return (await hasCheckpoint(value)) ? { kind: "checkpoint", id: value } : { kind: "revision", revision: value };
}

/**
 * The checkpoint `against` names, with the service that holds it and the Blueprint
 * it is asked of. Undefined when the editor answers the call: no against, or a revision.
 */
async function checkpointAgainst(ctx: ToolContext, params: Record<string, unknown>, doing: string, verb: string) {
  const against = typeof params.against === "string" ? params.against.trim() : "";
  if (!against) return undefined;
  const checkpoints = ctx.session ? checkpointsFor(ctx.session) : null;
  const target = await resolveAgainst(against, async (id) => (checkpoints ? checkpoints.hasCheckpoint(id) : false));
  if (target.kind !== "checkpoint") return undefined;
  if (!checkpoints) throw new Error(`${doing} against a checkpoint needs an editor session; this call has none`);
  const assetPath = String(params.assetPath ?? params.path ?? "");
  if (!assetPath) throw new Error(`assetPath is required: the Blueprint to ${verb}`);
  return { checkpoints, id: target.id, assetPath };
}

/** The checkpoint form's answer; undefined sends the call to the editor as it is. */
export async function interceptCheckpointDiff(ctx: ToolContext, params: Record<string, unknown>): Promise<unknown> {
  const target = await checkpointAgainst(ctx, params, "Diffing", "diff");
  return target ? target.checkpoints.blueprintDiffAgainst(target.id, target.assetPath) : undefined;
}

export function blueprintDiffAction(spec: BridgeActionSpec): BridgeActionSpec {
  return { ...spec, intercept: interceptCheckpointDiff };
}

/**
 * blueprint(export_nodes_t3d) with `against`: a checkpoint's copy is exported from
 * the shadow history here and its graph read in the editor with
 * checkpoint_export_nodes_t3d. Without against, or with a revision, the editor
 * answers export_nodes_t3d itself.
 */
export async function interceptCheckpointExport(ctx: ToolContext, params: Record<string, unknown>): Promise<unknown> {
  const target = await checkpointAgainst(ctx, params, "Exporting", "export");
  if (!target) return undefined;
  const nodeIds = Array.isArray(params.nodeIds) ? params.nodeIds.filter((id): id is string => typeof id === "string" && id.length > 0) : [];
  return target.checkpoints.blueprintExportNodesT3DAgainst(target.id, target.assetPath, {
    ...(typeof params.graphName === "string" && params.graphName ? { graphName: params.graphName } : {}),
    ...(nodeIds.length > 0 ? { nodeIds } : {}),
  });
}

export function blueprintExportT3DAction(spec: BridgeActionSpec): BridgeActionSpec {
  return { ...spec, intercept: interceptCheckpointExport };
}
