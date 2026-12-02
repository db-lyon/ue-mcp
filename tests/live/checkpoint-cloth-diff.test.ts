// @live-editor headless
/**
 * Checkpoint diffs of a skeletal mesh that carries clothing. The engine's
 * details diff walked into the mesh's subobjects and came back to a pair it was
 * already comparing until the editor died with EXCEPTION_STACK_OVERFLOW, both in
 * the two-version diff and in the one-version diff against class defaults.
 * The mesh is built here: a copy of the engine's SkeletalCube given legacy
 * clothing, then a dataflow Chaos Cloth Asset made from it and added as
 * clothing too.
 * Refs #2186
 */
import fs from "node:fs";
import path from "node:path";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import { liveTarget } from "./harness.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const DIR = "/Game/MCPTest/CkClothDiff";
const MESH = `${DIR}/SKM_CkCloth`;
const SOURCE = "/Engine/EngineMeshes/SkeletalCube";
const CLOTH = "Cloth_CkLegacy";
const TOOLSET = "ChaosClothAssetToolset.ChaosClothAssetToolset";

type Json = Record<string, unknown>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;

let bridge: EditorBridge;
let original = "";
let copyDir = "";
let before = "";
let after = "";

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function epic(tool: string, input: Json): Promise<Json> {
  return call("epic_call_tool", { toolset: TOOLSET, tool: `${TOOLSET}.${tool}`, input });
}

/** The mesh saved and its file copied where checkpoint diffs load versions from. */
async function snapshot(name: string): Promise<string> {
  await call("save_asset", { assetPaths: [MESH], force: true });
  const file = path.join(copyDir, `${name}.uasset`);
  fs.copyFileSync(original, file);
  return file;
}

const entries = (diff: Json): Json[] =>
  ((diff.sections as Json[]) ?? []).flatMap((s) => (s.entries as Json[]) ?? []);

async function alive(): Promise<void> {
  const read = await call("read_cloth_data", { skeletalMeshPath: MESH });
  expect(Array.isArray(read.sections)).toBe(true);
}

beforeAll(async () => {
  bridge = await getBridge();
  const projectDir = (await liveTarget()).projectDir;
  original = path.join(projectDir, "Content", "MCPTest", "CkClothDiff", "SKM_CkCloth.uasset");
  copyDir = path.join(projectDir, "Saved", "Diff", "UE_MCP_Checkpoints", "ckclothdiff");
  fs.rmSync(copyDir, { recursive: true, force: true });
  fs.mkdirSync(copyDir, { recursive: true });
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });

  // Before: legacy clothing made from the section and bound to it.
  await call("duplicate_asset", { sourcePath: SOURCE, destinationPath: MESH });
  await call("create_clothing_from_section", { skeletalMeshPath: MESH, lodIndex: 0, sectionIndex: 0, clothingAsset: CLOTH, bind: true });
  before = await snapshot("before");

  // After: a config changed, and a dataflow Chaos Cloth Asset added as clothing as well.
  const read = await call("read_cloth_data", { skeletalMeshPath: MESH });
  const legacy = (read.clothingAssets as Array<{ name: string; configs: Record<string, Record<string, string>> }>).find((a) => a.name === CLOTH);
  const [configKey, props] = Object.entries(legacy?.configs ?? {}).find(([, p]) => "FrictionCoefficient" in p || "Density" in p) ?? [];
  expect(configKey, `a Chaos config among ${Object.keys(legacy?.configs ?? {}).join(", ")}`).toBeDefined();
  const prop = "FrictionCoefficient" in (props as Json) ? "FrictionCoefficient" : "Density";
  await call("set_cloth_config", { skeletalMeshPath: MESH, clothingAsset: CLOTH, configType: configKey, properties: { [prop]: 0.321 } });
  await epic("ConvertClothingAssetCommonToChaosClothAsset", {
    skeletalMeshPath: MESH, clothingAssetName: CLOTH, outputPackagePath: DIR, assetName: "CA_CkCloth",
  });
  await epic("CreateClothingAsset", { skeletalMeshPath: MESH, chaosClothAssetPath: `${DIR}/CA_CkCloth` });
  after = await snapshot("after");
}, 240_000);

afterAll(async () => {
  if (bridge) {
    await callBridge(bridge, "delete_folder", { path: DIR, force: true });
    disconnectBridge();
  }
  if (copyDir) fs.rmSync(copyDir, { recursive: true, force: true });
}, 120_000);

describe("checkpoint diff of a skeletal mesh with clothing (#2186)", () => {
  it("diffs two versions without overflowing the stack and reports the clothing change", async () => {
    const diff = await call("checkpoint_diff_asset", { originalFile: original, fromFile: before, toFile: after });
    expect(diff.status).toBe("modified");
    expect(diff.assetClass).toBe("SkeletalMesh");
    const paths = entries(diff).map((e) => String(e.path));
    expect(paths.some((p) => p.startsWith("MeshClothingAssets")), paths.join(", ")).toBe(true);
    await alive();
  }, 180_000);

  it("diffs one version against class defaults without overflowing the stack", async () => {
    const diff = await call("checkpoint_diff_asset", { originalFile: original, toFile: after });
    expect(diff.status).toBe("added");
    const section = ((diff.sections as Json[]) ?? []).find((s) => s.category === "Properties (against class defaults)");
    expect(section, JSON.stringify(diff.sections)).toBeDefined();
    const paths = entries(diff).map((e) => String(e.path));
    expect(paths.some((p) => p.startsWith("MeshClothingAssets")), paths.join(", ")).toBe(true);
    await alive();
  }, 180_000);

  it("diffs the version before the change against class defaults too", async () => {
    const diff = await call("checkpoint_diff_asset", { originalFile: original, fromFile: before });
    expect(diff.status).toBe("deleted");
    expect(entries(diff).length).toBeGreaterThan(0);
    await alive();
  }, 180_000);
});
