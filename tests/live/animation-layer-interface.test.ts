// @live-editor headless
/**
 * An Animation Layer Interface built entirely through the bridge: the asset,
 * a layer with input poses, a second input pose added later, and an Anim
 * Blueprint that implements it. Each step is read back from the Blueprint's
 * graphs, not from the call's own answer. Refs #1917.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const DIR = "/Game/MCPTest/AnimLayers";
const ALI = `${DIR}/ALI_Locomotion`;
const ABP = `${DIR}/ABP_LayerUser`;
const SKELETON = "/Engine/Tutorial/SubEditors/TutorialAssets/Character/TutorialTPP_Skeleton";

type Json = Record<string, unknown>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;

let bridge: EditorBridge;

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function graphNames(path: string): Promise<string[]> {
  const listed = await call("list_blueprint_graphs", { assetPath: path });
  return ((listed.graphs as Json[]) ?? []).map((g) => String(g.name));
}

async function inputPoseNodes(path: string): Promise<Json[]> {
  const found = await call("search_blueprint_nodes", { assetPath: path, nodeClasses: ["AnimGraphNode_LinkedInputPose"] });
  return (found.nodes as Json[]) ?? [];
}

async function cleanup(): Promise<void> {
  for (const p of [ABP, ALI]) await callBridge(bridge, "delete_asset", { assetPath: p, force: true });
}

beforeAll(async () => {
  bridge = await getBridge();
  await cleanup();
}, 120_000);

afterAll(async () => {
  if (bridge) {
    await cleanup();
    disconnectBridge();
  }
}, 120_000);

describe("Animation Layer Interface authoring (#1917)", () => {
  it("creates the interface asset, and a second create returns it unchanged", async () => {
    const created = await call("create_anim_layer_interface", { name: "ALI_Locomotion", packagePath: DIR });
    expect(created.path).toBe(`${ALI}.ALI_Locomotion`);
    const again = await call("create_anim_layer_interface", { name: "ALI_Locomotion", packagePath: DIR });
    expect(String(again.path ?? again.assetPath)).toContain("ALI_Locomotion");
  }, 120_000);

  it("adds a layer with two input poses as a new graph holding two Linked Input Pose nodes", async () => {
    const before = await inputPoseNodes(ALI);
    const added = await call("add_anim_layer", { assetPath: ALI, layerName: "FullBody", inputPoses: ["BasePose", "Additive"] });
    expect(added.alreadyExists).toBe(false);
    expect(added.compiled).toBe(true);
    expect((added.layer as Json).inputPoses).toEqual(["BasePose", "Additive"]);
    expect(await graphNames(ALI)).toContain("FullBody");
    expect((await inputPoseNodes(ALI)).length).toBe(before.length + 2);

    const again = await call("add_anim_layer", { assetPath: ALI, layerName: "FullBody" });
    expect(again.alreadyExists).toBe(true);
  }, 120_000);

  it("a second layer gets its own graph GUID", async () => {
    const upper = await call("add_anim_layer", { assetPath: ALI, layerName: "UpperBody" });
    const layers = upper.layers as Json[];
    const guids = layers.map((l) => l.graphGuid);
    expect(new Set(guids).size).toBe(guids.length);
    expect(layers.map((l) => l.name)).toEqual(expect.arrayContaining(["FullBody", "UpperBody"]));
  }, 120_000);

  it("add_layer_input_pose adds a pose to an existing layer", async () => {
    const before = (await inputPoseNodes(ALI)).length;
    const added = await call("add_layer_input_pose", { assetPath: ALI, layerName: "UpperBody", poseName: "Arms" });
    expect((added.layer as Json).inputPoses).toEqual(["Arms"]);
    expect((await inputPoseNodes(ALI)).length).toBe(before + 1);
    const again = await call("add_layer_input_pose", { assetPath: ALI, layerName: "UpperBody", poseName: "Arms" });
    expect(again.alreadyExists).toBe(true);

    const missing = await callBridge(bridge, "add_layer_input_pose", { assetPath: ALI, layerName: "NoSuchLayer", poseName: "X" });
    expect(succeeded(missing)).toBe(false);
    expect(JSON.stringify(missing.result ?? missing.error)).toContain("FullBody");
  }, 120_000);

  it("an Anim Blueprint implements the interface and gains its layers", async () => {
    await call("create_anim_blueprint", { name: "ABP_LayerUser", skeletonPath: SKELETON, packagePath: DIR });
    await call("add_blueprint_interface", { blueprintPath: ABP, interfacePath: `${ALI}.ALI_Locomotion_C` });
    const graphs = await graphNames(ABP);
    expect(graphs).toEqual(expect.arrayContaining(["FullBody", "UpperBody"]));
  }, 180_000);
});
