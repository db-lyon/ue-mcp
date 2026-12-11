// @live-editor headless
/**
 * blueprint(add_node) applies the nodeParams that decide a node's pins before the
 * pins are made, and names the keys it did not apply (#1914): Make/Break Struct
 * from structType, a Linked Anim Graph from instanceClass. Also the inverse
 * connect_pins_batch returns for a wire it made (#2067).
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, TEST_PREFIX, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const DIR = `${TEST_PREFIX}/AddNodeParams`;
const BP = `${DIR}/BP_AddNodeParams`;
const ABP_HOST = `${DIR}/ABP_LinkHost`;
const ABP_TARGET = `${DIR}/ABP_LinkTarget`;
const SKELETON = "/Engine/Tutorial/SubEditors/TutorialAssets/Character/TutorialTPP_Skeleton";
const ASSETS = [BP, ABP_HOST, ABP_TARGET];

type Json = Record<string, unknown>;
type Pin = { name: string; direction: string; type: string };
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;

let bridge: EditorBridge;

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

const pinNames = (j: Json, direction: string): string[] =>
  ((j.pins as Pin[]) ?? []).filter((p) => p.direction === direction).map((p) => p.name);

beforeAll(async () => {
  bridge = await getBridge();
  for (const path of ASSETS) await callBridge(bridge, "delete_asset", { assetPath: path, force: true });
  await call("create_blueprint", { assetPath: BP, parentClass: "Actor" });
}, 120_000);

afterAll(async () => {
  if (bridge) {
    for (const path of ASSETS) await callBridge(bridge, "delete_asset", { assetPath: path, force: true });
    disconnectBridge();
  }
});

describe("add_node nodeParams", () => {
  it("MakeStruct and BreakStruct take their pins from nodeParams.structType", async () => {
    const make = await call("add_node", { assetPath: BP, graphName: "EventGraph", nodeClass: "MakeStruct", nodeParams: { structType: "/Script/CoreUObject.Vector" }, deferCompile: true });
    expect(pinNames(make, "Input")).toEqual(expect.arrayContaining(["X", "Y", "Z"]));
    expect(make.nodeParamsNotRead).toBeUndefined();

    const brk = await call("add_node", { assetPath: BP, graphName: "EventGraph", nodeClass: "BreakStruct", nodeParams: { structType: "Vector" }, deferCompile: true });
    expect(pinNames(brk, "Output")).toEqual(expect.arrayContaining(["X", "Y", "Z"]));
  }, 120_000);

  it("refuses a struct node with no structType instead of placing it without pins", async () => {
    const r = await callBridge(bridge, "add_node", { assetPath: BP, graphName: "EventGraph", nodeClass: "MakeStruct", deferCompile: true });
    expect(succeeded(r)).toBe(false);
    expect(JSON.stringify(r.error ?? r.result)).toContain("structType");
  }, 60_000);

  it("names a nodeParams key the node class does not take", async () => {
    const added = await call("add_node", { assetPath: BP, graphName: "EventGraph", nodeClass: "Branch", nodeParams: { structType: "Vector", bogusKey1914: 1 }, deferCompile: true });
    expect(added.nodeParamsNotRead).toEqual(["bogusKey1914", "structType"]);
    expect(String(added.nodeParamsNote)).toContain("set_node_property");
  }, 60_000);

  it("connect_pins_batch returns disconnect_pins as the inverse of the wire it made (#2067)", async () => {
    const event = await call("add_node", { assetPath: BP, graphName: "EventGraph", nodeClass: "CustomEvent", nodeParams: { eventName: "Evt2067" }, deferCompile: true });
    const branch = await call("add_node", { assetPath: BP, graphName: "EventGraph", nodeClass: "Branch", deferCompile: true });
    const batch = await call("connect_pins_batch", {
      assetPath: BP, graphName: "EventGraph",
      connections: [{ sourceNode: event.nodeId, sourcePin: "then", targetNode: branch.nodeId, targetPin: "execute" }],
    });
    expect(batch.connected).toBe(1);
    const rollback = batch.rollback as { method: string; payload: Json };
    expect(rollback?.method).toBe("disconnect_pins");

    const undone = await call(rollback.method, rollback.payload);
    expect(undone.brokenLinkCount).toBe(1);
    const edges = await call("get_blueprint_connections", { assetPath: BP, graphName: "EventGraph", kind: "exec" });
    const strip = (s: unknown) => String(s ?? "").replace(/[^0-9a-f]/gi, "").toLowerCase();
    const stillLinked = ((edges.connections as Json[]) ?? []).some((e) => strip(e.fromNodeId) === strip(event.nodeId) && strip(e.toNodeId) === strip(branch.nodeId));
    expect(stillLinked).toBe(false);
  }, 120_000);

  it("a Linked Anim Graph given instanceClass grows the target's input pose pin", async () => {
    await call("create_anim_blueprint", { name: "ABP_LinkTarget", skeletonPath: SKELETON, packagePath: DIR });
    await call("create_anim_blueprint", { name: "ABP_LinkHost", skeletonPath: SKELETON, packagePath: DIR });
    // An input pose in the target's AnimGraph is what a linking node exposes as a pin.
    await call("add_node", { assetPath: ABP_TARGET, graphName: "AnimGraph", nodeClass: "AnimGraphNode_LinkedInputPose" });
    await call("compile_blueprint", { assetPath: ABP_TARGET });

    const linked = await call("add_node", { assetPath: ABP_HOST, graphName: "AnimGraph", nodeClass: "AnimGraphNode_LinkedAnimGraph", nodeParams: { instanceClass: ABP_TARGET } });
    expect(linked.nodeParamsNotRead).toBeUndefined();
    expect(pinNames(linked, "Input"), JSON.stringify(linked.pins)).toContain("InPose");
    expect(String(linked.title)).toContain("ABP_LinkTarget");
  }, 240_000);
});
