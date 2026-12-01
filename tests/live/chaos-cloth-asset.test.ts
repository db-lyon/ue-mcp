// @live-editor headless
/**
 * The dataflow Chaos Cloth Asset route (UE 5.9): legacy clothing made from a
 * section, converted to a CA_* asset by Epic's toolset, and that asset read,
 * snapshotted and saved through every path that captures an asset's state.
 * The editor crashed with a stack overflow after a checkpoint diff loaded a
 * copy of one of these.
 * Refs #2170, #2179
 */
import fs from "node:fs";
import path from "node:path";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import { liveTarget } from "./harness.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const DIR = "/Game/MCPTest/ChaosClothAsset";
const MESH = `${DIR}/SKM_CACube`;
const CA = `${DIR}/CA_Cube`;
const SOURCE = "/Engine/EngineMeshes/SkeletalCube";
const CLOTH = "Cloth_Legacy";
const TOOLSET = "ChaosClothAssetToolset.ChaosClothAssetToolset";

type Json = Record<string, unknown>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;

let bridge: EditorBridge;

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function epic(tool: string, input: Json): Promise<Json> {
  return call("epic_call_tool", { toolset: TOOLSET, tool: `${TOOLSET}.${tool}`, input });
}

async function alive(): Promise<void> {
  const read = await call("read_cloth_data", { skeletalMeshPath: MESH });
  expect(Array.isArray(read.sections)).toBe(true);
}

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  await call("duplicate_asset", { sourcePath: SOURCE, destinationPath: MESH });
  await call("create_clothing_from_section", { skeletalMeshPath: MESH, lodIndex: 0, sectionIndex: 0, clothingAsset: CLOTH });
  await epic("ConvertClothingAssetCommonToChaosClothAsset", {
    skeletalMeshPath: MESH, clothingAssetName: CLOTH, outputPackagePath: DIR, assetName: "CA_Cube",
  });
}, 180_000);

afterAll(async () => {
  if (bridge) {
    await callBridge(bridge, "delete_folder", { path: DIR, force: true });
    disconnectBridge();
  }
}, 120_000);

describe("a dataflow Chaos Cloth Asset", () => {
  it("read_cloth_data reports it as a Chaos Cloth Asset with its LOD count", async () => {
    const read = await call("read_cloth_data", { skeletalMeshPath: CA });
    expect(read.assetKind).toBe("chaosClothAsset");
    expect(read.className).toBe("ChaosClothAsset");
    expect(typeof read.lodCount).toBe("number");
    expect(Number(read.lodCount)).toBeGreaterThanOrEqual(1);
  }, 120_000);

  it("survives every reflected read of the asset", async () => {
    await call("read_asset", { assetPath: CA });
    const deep = await call("get_asset_properties", { assetPath: CA, includeValues: true, expandDepth: 5, maxExpandedObjects: 512 });
    expect(Number(deep.propertyCount)).toBeGreaterThan(0);
    await call("get_asset_properties", { assetPath: CA, includeValues: true, valueFormat: "json", expandDepth: 5, expandExternal: true, maxExpandedObjects: 512 });
    expect((await callBridge(bridge, "bulk_read_asset_properties", { assetPaths: [CA], propertyNames: ["DataflowInstance"] })).ok).toBe(true);
    await call("asset_health_check", { assetPath: CA });
    await alive();
  }, 180_000);

  it("survives a save and a diff against a copy", async () => {
    await call("save_asset", { assetPaths: [CA], force: true });
    await call("duplicate_asset", { sourcePath: CA, destinationPath: `${CA}_Copy` });
    const diff = await callBridge(bridge, "diff_asset", { assetPath: CA, otherPath: `${CA}_Copy` });
    expect(diff.ok).toBe(true);
    await alive();
  }, 180_000);

  it("checkpoint_diff_asset refuses to load a copy of it instead of overflowing the stack (#2179)", async () => {
    // Before the guard this exact call loaded the copy under /Temp and the
    // editor died with EXCEPTION_STACK_OVERFLOW inside UnrealEd's diff.
    await call("save_asset", { assetPaths: [CA], force: true });
    const projectDir = (await liveTarget()).projectDir;
    const original = path.join(projectDir, "Content", "MCPTest", "ChaosClothAsset", "CA_Cube.uasset");
    const copyDir = path.join(projectDir, "Saved", "Diff", "UE_MCP_Checkpoints", "cloth");
    fs.mkdirSync(copyDir, { recursive: true });
    const copy = path.join(copyDir, "CA_Cube.uasset");
    fs.copyFileSync(original, copy);
    try {
      const r = await callBridge(bridge, "checkpoint_diff_asset", { originalFile: original, fromFile: copy });
      expect(succeeded(r)).toBe(false);
      expect(String(body(r).error)).toContain("checkpoint diffs do not load copies");
      await alive();
    } finally {
      fs.rmSync(copyDir, { recursive: true, force: true });
    }
  }, 180_000);

  it("becomes clothing on the mesh that read_cloth_data lists with its LODs, and binds", async () => {
    await epic("CreateClothingAsset", { skeletalMeshPath: MESH, chaosClothAssetPath: CA });
    const read = await call("read_cloth_data", { skeletalMeshPath: MESH });
    const assets = read.clothingAssets as Array<{ name: string; className: string; lodCount: number; editable: boolean }>;
    const dataflow = assets.find((a) => a.editable === false);
    expect(dataflow, JSON.stringify(assets)).toBeDefined();
    expect(dataflow?.lodCount).toBeGreaterThanOrEqual(1);

    const bound = await call("bind_cloth_to_section", { skeletalMeshPath: MESH, lodIndex: 0, sectionIndex: 0, clothingAsset: dataflow?.name });
    expect((bound.verification as Json).verified).toBe(true);
    const after = await call("read_cloth_data", { skeletalMeshPath: MESH });
    const section = (after.sections as Array<{ sectionIndex: number; usesCloth: boolean; clothingAsset: string }>)[0];
    expect(section.usesCloth).toBe(true);
    expect(section.clothingAsset).toBe(dataflow?.name);
    await call("get_asset_properties", { assetPath: MESH, includeValues: true, expandDepth: 5, maxExpandedObjects: 512 });
    await call("save_asset", { assetPaths: [MESH], force: true });
    await alive();
  }, 180_000);
});
