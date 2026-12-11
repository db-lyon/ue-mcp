// @live-editor scm
/**
 * Source control category with a provider configured (#1357), against the test
 * project's editor.
 *
 * Every action here goes through the editor's own provider, and every
 * assertion reads the effect back: the provider's state, the file on disk, or
 * the repository history. It submits to whatever repository the test project
 * is under, so it runs only when UE_MCP_LIVE_SCM=1 says that repository is a
 * throwaway one. tests/live/source-control.test.ts covers the same actions
 * with no provider.
 *
 * The sync case needs a change upstream of the workspace. Staging one is the
 * only provider-specific step, and it is done here, in the test, with the
 * provider's own command line; where no stager applies the case skips and
 * says why.
 */
import { execFileSync } from "node:child_process";
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";
import { liveTarget } from "./harness.js";

type Json = Record<string, unknown>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const norm = (p: string): string => path.resolve(p).replace(/\\/g, "/").toLowerCase();

const OPTED_IN = process.env.UE_MCP_LIVE_SCM === "1";
const PROBE_REL = "ScmProbe/probe.txt";

let bridge: EditorBridge;
let probe = "";
let provider: Json = {};
let ready = false;
let skipReason = "";

beforeAll(async () => {
  if (!OPTED_IN) {
    skipReason = "UE_MCP_LIVE_SCM=1 is not set; this suite submits to the test project's repository";
    return;
  }
  const target = await liveTarget();
  bridge = await getBridge();
  const answered = await callBridge(bridge, "source_control_get_provider", {});
  expect(answered.ok, answered.error).toBe(true);
  provider = body(answered);
  if (provider.enabled !== true) {
    skipReason = "no source control provider is enabled in this editor";
    return;
  }
  probe = path.join(target.projectDir, PROBE_REL);
  fs.mkdirSync(path.dirname(probe), { recursive: true });
  fs.writeFileSync(probe, `probe created ${new Date().toISOString()}\n`);
  ready = true;
}, 120_000);

afterAll(async () => {
  if (bridge) disconnectBridge();
});

async function call(method: string, params: Json): Promise<Json> {
  const answered = await callBridge(bridge, method, params);
  expect(answered.ok, answered.error).toBe(true);
  return body(answered);
}

async function probeState(): Promise<Json> {
  const status = await call("source_control_get_status", { paths: [PROBE_REL] });
  expect(status.success, String(status.error)).toBe(true);
  const files = status.files as Json[];
  expect(files).toHaveLength(1);
  return files[0];
}

const includesProbe = (list: unknown): boolean =>
  Array.isArray(list) && list.some((f) => typeof f === "string" && norm(f) === norm(probe));

/** Commit a change to the probe upstream of the workspace, where the provider's repository allows it. */
function stageUpstreamChange(content: string): string | null {
  const info = (provider.info ?? {}) as Json;
  const remote = typeof info.remote === "string" ? info.remote : "";
  const repository = typeof info.repository === "string" ? info.repository : "";
  if (!remote || !repository || !fs.existsSync(path.join(repository, ".git"))) return null;
  // A submit on a distributed provider commits locally and pushes nothing, so the probe the earlier
  // cases recorded reaches the remote first; the upstream edit is then a plain fast-forward to sync.
  execFileSync("git", ["push", "-q", "origin", "HEAD"], { cwd: repository, stdio: "pipe" });
  const clone = fs.mkdtempSync(path.join(os.tmpdir(), "ue-mcp-scm-upstream-"));
  const git = (...args: string[]) => execFileSync("git", args, { cwd: clone, stdio: "pipe" }).toString();
  execFileSync("git", ["clone", "-q", remote, clone], { stdio: "pipe" });
  const relInRepo = path.relative(repository, probe);
  fs.mkdirSync(path.dirname(path.join(clone, relInRepo)), { recursive: true });
  fs.writeFileSync(path.join(clone, relInRepo), content);
  git("add", relInRepo);
  git("-c", "user.name=ue-mcp-live", "-c", "user.email=live@ue-mcp.invalid", "commit", "-q", "-m", "upstream probe change");
  git("push", "-q", "origin", "HEAD");
  fs.rmSync(clone, { recursive: true, force: true });
  return content;
}

describe("source control with a provider (#1357)", () => {
  it("get_provider reports the operations the provider can run", (ctx) => {
    if (!ready) ctx.skip(skipReason);
    expect(provider.success).toBe(true);
    const operations = provider.operations as Json;
    for (const action of ["checkout", "add", "mark_for_delete", "revert", "sync", "submit", "history", "connect"]) {
      expect(typeof operations[action], action).toBe("boolean");
    }
    // Every provider the editor ships reads status, which history runs on.
    expect(operations.history).toBe(true);
  });

  it("connect leaves the provider connected and never echoes the password", async (ctx) => {
    if (!ready) ctx.skip(skipReason);
    const connected = await call("source_control_connect", { password: "not-a-real-secret" });
    expect(connected.success, String(connected.error)).toBe(true);
    expect(connected.connected).toBe(true);
    expect(connected.passwordSent).toBe(true);
    expect(JSON.stringify(connected)).not.toContain("not-a-real-secret");
    const after = await call("source_control_get_provider", {});
    expect(after.connected).toBe(true);
  });

  it("history lists the revision a submit just recorded", async (ctx) => {
    if (!ready) ctx.skip(skipReason);
    const added = await call("source_control_add", { paths: [PROBE_REL] });
    expect(added.success, String(added.error)).toBe(true);
    const description = `ue-mcp live history probe ${Date.now()}`;
    const submitted = await call("source_control_submit", { paths: [PROBE_REL], description });
    expect(submitted.success, String(submitted.error)).toBe(true);
    expect(includesProbe(submitted.submitted)).toBe(true);

    const history = await call("source_control_history", { path: PROBE_REL, limit: 5 });
    expect(history.success, String(history.error)).toBe(true);
    const revisions = history.revisions as Json[];
    expect(revisions.length).toBeGreaterThanOrEqual(1);
    expect(String(revisions[0].description)).toContain(description);
    expect(history.total as number).toBeGreaterThanOrEqual(revisions.length);
  });

  it("mark_for_delete marks the file deleted, and its rollback restores it", async (ctx) => {
    if (!ready) ctx.skip(skipReason);
    const before = fs.readFileSync(probe, "utf8");
    const marked = await call("source_control_mark_for_delete", { paths: [PROBE_REL] });
    expect(marked.success, String(marked.error)).toBe(true);
    expect(includesProbe(marked.markedForDelete)).toBe(true);
    expect((await probeState()).deleted).toBe(true);

    const rollback = marked.rollback as { method: string; payload: Json };
    expect(rollback.method).toBe("source_control_revert");
    const reverted = await call(rollback.method, rollback.payload);
    expect(reverted.success, String(reverted.error)).toBe(true);
    expect((await probeState()).deleted).toBe(false);
    // Restored from the repository, so line endings follow its checkout settings.
    expect(fs.readFileSync(probe, "utf8").replace(/\r\n/g, "\n")).toBe(before.replace(/\r\n/g, "\n"));
  });

  it("blueprint diff against a submitted revision reports a node added since, by GUID (#1487)", async (ctx) => {
    if (!ready) ctx.skip(skipReason);
    const bp = "/Game/MCPTest/ScmDiff/BP_ScmDiff";
    await callBridge(bridge, "delete_asset", { assetPath: bp, force: true });
    const created = await call("create_blueprint", { assetPath: bp, parentClass: "Actor" });
    expect(created.success, String(created.error)).toBe(true);
    const saved = await call("save_asset", { assetPath: bp });
    expect(saved.success, String(saved.error)).toBe(true);
    const added = await call("source_control_add", { paths: [bp] });
    expect(added.success, String(added.error)).toBe(true);
    const description = `ue-mcp live blueprint revision ${Date.now()}`;
    const submitted = await call("source_control_submit", { paths: [bp], description });
    expect(submitted.success, String(submitted.error)).toBe(true);
    const history = await call("source_control_history", { path: bp, limit: 1 });
    const revision = String((history.revisions as Json[])[0].revision);
    expect(revision).not.toBe("");

    const node = await call("add_node", { assetPath: bp, graphName: "EventGraph", nodeClass: "Branch" });
    expect(node.success, String(node.error)).toBe(true);
    const nodeGuid = String(node.nodeId).replace(/[^0-9a-f]/gi, "").toLowerCase();
    const nodesAddedIn = (diff: Json): string[] => ((diff.graphs as Json[]) ?? [])
      .flatMap((g) => (g.nodesAdded as Json[]) ?? [])
      .map((n) => String(n.id).replace(/[^0-9a-f]/gi, "").toLowerCase());

    const diff = await call("diff_blueprint", { assetPath: bp, against: `revision:${revision}` });
    expect(diff.success, String(diff.error)).toBe(true);
    expect((diff.against as Json).kind).toBe("revision");
    expect((diff.against as Json).revision).toBe(revision);
    expect(String((diff.against as Json).description)).toContain(description);
    expect(nodesAddedIn(diff)).toContain(nodeGuid);

    const head = await call("diff_blueprint", { assetPath: bp, against: "head" });
    expect((head.against as Json).revision).toBe(revision);
    expect(nodesAddedIn(head)).toContain(nodeGuid);

    const missing = await call("diff_blueprint", { assetPath: bp, against: "revision:no-such-revision" });
    expect(missing.success).toBe(false);
    expect(String(missing.error)).toContain("No revision");

    // add_node saved the Blueprint; the sync case pulls with rebase, which refuses a dirty workspace.
    const reverted = await call("source_control_revert", { paths: [bp] });
    expect(reverted.success, String(reverted.error)).toBe(true);
  });

  it("blueprint export_nodes_t3d against a submitted revision exports the graph as it was then", async (ctx) => {
    if (!ready) ctx.skip(skipReason);
    const bp = "/Game/MCPTest/ScmExport/BP_ScmExport";
    const hex = (id: unknown): string => String(id).replace(/[^0-9a-f]/gi, "").toLowerCase();
    await callBridge(bridge, "delete_asset", { assetPath: bp, force: true });
    const created = await call("create_blueprint", { assetPath: bp, parentClass: "Actor" });
    expect(created.success, String(created.error)).toBe(true);
    const first = await call("add_node", {
      assetPath: bp,
      graphName: "EventGraph",
      nodeClass: "CallFunction",
      nodeParams: { functionName: "PrintString", targetClass: "/Script/Engine.KismetSystemLibrary" },
    });
    expect(first.success, String(first.error)).toBe(true);
    const saved = await call("save_asset", { assetPath: bp });
    expect(saved.success, String(saved.error)).toBe(true);
    // What the asset in place exports at the state about to be submitted.
    const atSubmit = await call("export_nodes_t3d", { assetPath: bp, graphName: "EventGraph" });
    expect(atSubmit.success, String(atSubmit.error)).toBe(true);
    expect(atSubmit.against).toBeUndefined();

    const added = await call("source_control_add", { paths: [bp] });
    expect(added.success, String(added.error)).toBe(true);
    const description = `ue-mcp live blueprint export revision ${Date.now()}`;
    const submitted = await call("source_control_submit", { paths: [bp], description });
    expect(submitted.success, String(submitted.error)).toBe(true);
    const history = await call("source_control_history", { path: bp, limit: 1 });
    const revision = String((history.revisions as Json[])[0].revision);
    expect(revision).not.toBe("");

    const later = await call("add_node", { assetPath: bp, graphName: "EventGraph", nodeClass: "Branch" });
    expect(later.success, String(later.error)).toBe(true);
    const laterFn = await call("create_function", { assetPath: bp, functionName: "LaterFn" });
    expect(laterFn.success, String(laterFn.error)).toBe(true);
    const now = await call("export_nodes_t3d", { assetPath: bp, graphName: "EventGraph" });
    expect(String(now.t3d).toLowerCase()).toContain(hex(later.nodeId));

    const before = await call("export_nodes_t3d", { assetPath: bp, graphName: "EventGraph", against: `revision:${revision}` });
    expect(before.success, String(before.error)).toBe(true);
    const against = before.against as Json;
    expect(against.kind).toBe("revision");
    expect(against.revision).toBe(revision);
    expect(String(against.description)).toContain(description);
    expect(String(against.provider)).not.toBe("");
    expect(typeof against.user).toBe("string");
    expect(String(against.date)).toMatch(/^\d{4}-\d{2}-\d{2}T/);
    const text = String(before.t3d);
    // The revision is loaded into a /Temp package; the text names the package the asset lives in instead,
    // so it is what the asset in place exported at that state, and differs from now only by the node added since.
    expect(String(before.loadedPackage)).toMatch(/^\/Temp\//);
    expect(text).not.toContain("/Temp/");
    expect(before.packageReferencesRewritten as number).toBeGreaterThanOrEqual(before.count as number);
    expect(text).toBe(String(atSubmit.t3d));
    expect(text.toLowerCase()).toContain(hex(first.nodeId));
    expect(text.toLowerCase()).not.toContain(hex(later.nodeId));

    const head = await call("export_nodes_t3d", { assetPath: bp, graphName: "EventGraph", against: "head" });
    expect((head.against as Json).revision).toBe(revision);
    expect(String(head.t3d)).toBe(text);

    const one = await call("export_nodes_t3d", { assetPath: bp, graphName: "EventGraph", nodeIds: [String(first.nodeId)], against: `revision:${revision}` });
    expect(one.success, String(one.error)).toBe(true);
    expect(one.count).toBe(1);

    const noNode = await call("export_nodes_t3d", { assetPath: bp, graphName: "EventGraph", nodeIds: [String(later.nodeId)], against: `revision:${revision}` });
    expect(noNode.success).toBe(false);
    expect(String(noNode.error)).toContain("did not exist");
    expect(String(noNode.error)).toContain(`revision ${revision}`);
    const noGraph = await call("export_nodes_t3d", { assetPath: bp, graphName: "LaterFn", against: `revision:${revision}` });
    expect(noGraph.success).toBe(false);
    expect(String(noGraph.error)).toContain("'LaterFn' did not exist");
    expect(String(noGraph.error)).toContain(`revision ${revision}`);
    const missing = await call("export_nodes_t3d", { assetPath: bp, graphName: "EventGraph", against: "revision:no-such-revision" });
    expect(missing.success).toBe(false);
    expect(String(missing.error)).toContain("No revision");

    // The asset as loaded now is as it was before the calls: it still exports the node added since.
    const after = await call("export_nodes_t3d", { assetPath: bp, graphName: "EventGraph" });
    expect(String(after.t3d)).toBe(String(now.t3d));

    // The edits since the submit saved the Blueprint; the sync case pulls with rebase, which refuses a dirty workspace.
    const reverted = await call("source_control_revert", { paths: [bp] });
    expect(reverted.success, String(reverted.error)).toBe(true);
  });

  it("sync brings a change made upstream into the workspace file", async (ctx) => {
    if (!ready) ctx.skip(skipReason);
    const content = `upstream change ${Date.now()}\n`;
    if (!stageUpstreamChange(content)) ctx.skip("no local repository and remote to stage an upstream change in");
    expect(fs.readFileSync(probe, "utf8")).not.toBe(content);

    const synced = await call("source_control_sync", { paths: [PROBE_REL] });
    expect(synced.success, String(synced.error)).toBe(true);
    expect(synced.synced).toBe(true);
    expect(includesProbe(synced.changedFiles)).toBe(true);
    expect(fs.readFileSync(probe, "utf8").replace(/\r\n/g, "\n")).toBe(content);

    const history = await call("source_control_history", { path: PROBE_REL, limit: 1 });
    expect(String((history.revisions as Json[])[0].description)).toContain("upstream probe change");
  });

  it("diff compares against a named older revision, by id and by prefix (#1483)", async (ctx) => {
    if (!ready) ctx.skip(skipReason);
    const history = await call("source_control_history", { path: PROBE_REL, limit: 5 });
    const revisions = history.revisions as Json[];
    if (revisions.length < 2) ctx.skip("the probe has one revision; the sync case stages the second");
    const older = String(revisions[1].revision);
    const now = fs.readFileSync(probe, "utf8");

    const latest = await call("source_control_diff", { path: PROBE_REL });
    expect((latest.against as Json).revision).toBe(String(revisions[0].revision));

    const byId = await call("source_control_diff", { path: PROBE_REL, revision: older });
    expect(byId.success, String(byId.error)).toBe(true);
    expect((byId.against as Json).revision).toBe(older);
    expect(byId.identical).toBe(false);
    expect(String(byId.diff)).toContain(`+${now.split(/\r?\n/)[0]}`);

    if (older.length > 8) {
      const byPrefix = await call("source_control_diff", { path: PROBE_REL, revision: older.slice(0, 8) });
      expect((byPrefix.against as Json).revision).toBe(older);
    }
    const missing = await callBridge(bridge, "source_control_diff", { path: PROBE_REL, revision: "zzzzzzzz" });
    expect(body(missing).success).toBe(false);
    expect(String(body(missing).error)).toContain("No revision 'zzzzzzzz'");
  });
});
