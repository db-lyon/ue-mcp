// @live-editor headless
/**
 * Skeletal mesh LOD build settings (#1816): set_skeletal_mesh_build_settings
 * writes a LOD's settings and rolls back, and import_skeletal_mesh with
 * keepLodBuildSettings puts back what a re-import over the mesh would reset.
 */
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";
import { REFERENCE, writeRigGlb } from "./rig-fixture.js";

const DIR = "/Game/MCPTest/SkeletalLodBuild";
const NAME = "SKM_LodBuild";

type Json = Record<string, any>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;

let bridge: EditorBridge;
let tmp = "";
let file = "";
let mesh = "";

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function lod0(): Promise<Json> {
  const read = await call("read_skeletal_mesh_build_settings", { assetPath: mesh, lodIndex: 0 });
  return (read.lods as Json[])[0].beforeBuildSettings as Json;
}

function importParams(extra: Json = {}): Json {
  return {
    filePath: file, packagePath: DIR, name: NAME, importer: "interchange",
    importMaterials: false, importTextures: false, importAnimations: false, createPhysicsAsset: false, save: true, ...extra,
  };
}

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  tmp = fs.mkdtempSync(path.join(os.tmpdir(), "ue-mcp-lod-build-"));
  file = writeRigGlb("LodBuild", REFERENCE, tmp);
  const imported = await call("import_skeletal_mesh", importParams());
  mesh = String((imported.meshes as Json[])[0].assetPath);
}, 300_000);

afterAll(async () => {
  if (bridge) {
    await callBridge(bridge, "delete_folder", { path: DIR, force: true });
    disconnectBridge();
  }
  if (tmp) fs.rmSync(tmp, { recursive: true, force: true });
}, 120_000);

describe("skeletal mesh LOD build settings (#1816)", () => {
  it("set_skeletal_mesh_build_settings writes named fields, refuses an unknown one, and rolls back", async () => {
    const before = await lod0();
    const refused = await callBridge(bridge, "set_skeletal_mesh_build_settings", { assetPath: mesh, lodIndex: 0, settings: { noSuchSetting: true } });
    expect(succeeded(refused)).toBe(false);
    expect(await lod0()).toEqual(before);

    const set = await call("set_skeletal_mesh_build_settings", {
      assetPath: mesh, lodIndex: 0, settings: { recompute_normals: !before.bRecomputeNormals, bRemoveDegenerates: !before.bRemoveDegenerates },
    });
    expect(set.changedLods).toBe(1);
    const after = await lod0();
    expect(after.bRecomputeNormals).toBe(!before.bRecomputeNormals);
    expect(after.bRemoveDegenerates).toBe(!before.bRemoveDegenerates);

    await call(set.rollback.method, set.rollback.payload);
    expect(await lod0()).toEqual(before);
  }, 240_000);

  it("a re-import with keepLodBuildSettings keeps the settings the mesh held", async () => {
    const before = await lod0();
    const authored = { bRecomputeNormals: !before.bRecomputeNormals, bRemoveDegenerates: !before.bRemoveDegenerates };
    await call("set_skeletal_mesh_build_settings", { assetPath: mesh, lodIndex: 0, settings: authored });

    const kept = await call("import_skeletal_mesh", importParams({ replaceExisting: true, keepLodBuildSettings: true }));
    expect(kept.keptLodBuildSettings).toBeGreaterThanOrEqual(1);
    const after = await lod0();
    expect(after.bRecomputeNormals).toBe(authored.bRecomputeNormals);
    expect(after.bRemoveDegenerates).toBe(authored.bRemoveDegenerates);
  }, 300_000);
});
