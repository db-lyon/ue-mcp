// @live-editor headless
/**
 * regenerate_skeletal_lods (#1816): LODs past 0 that hold their own source
 * geometry (imported, or written by an earlier call) are rebuilt from an edited
 * LOD 0, with skin weights, build settings and LOD count kept.
 */
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";
import { REFERENCE, writeRigGlb } from "./rig-fixture.js";

const DIR = "/Game/MCPTest/SkeletalLodRegen";
const NAME = "SKM_LodRegen";

type Json = Record<string, any>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;

let bridge: EditorBridge;
let tmp = "";
let mesh = "";

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

/** Bind-pose bounds of the source vertices skinned to the head on one LOD. */
async function headBounds(lodIndex: number): Promise<{ min: Json; max: Json }> {
  const read = await call("read_skeletal_mesh_vertices", { assetPath: mesh, lodIndex, boneNames: ["head"], limit: 1 });
  expect(read.selectedVertexCount, `head vertices on LOD ${lodIndex}`).toBeGreaterThan(0);
  return read.selectedBounds;
}

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  tmp = fs.mkdtempSync(path.join(os.tmpdir(), "ue-mcp-lod-regen-"));
  // Every box face a 4 by 4 grid, so there are triangles to take away.
  const file = writeRigGlb("LodRegen", { ...REFERENCE, subdivisions: 4 }, tmp);
  const imported = await call("import_skeletal_mesh", {
    filePath: file, packagePath: DIR, name: NAME, importer: "interchange",
    importMaterials: false, importTextures: false, importAnimations: false, createPhysicsAsset: false, save: true,
  });
  mesh = String((imported.meshes as Json[])[0].assetPath);
}, 300_000);

afterAll(async () => {
  if (bridge) {
    await callBridge(bridge, "delete_folder", { path: DIR, force: true });
    disconnectBridge();
  }
  if (tmp) fs.rmSync(tmp, { recursive: true, force: true });
}, 120_000);

describe("regenerate_skeletal_lods (#1816)", () => {
  it("adds LODs reduced from LOD 0 that keep their skin weights, after a dry run that changes nothing", async () => {
    const bare = await callBridge(bridge, "regenerate_skeletal_lods", { assetPath: mesh });
    expect(succeeded(bare)).toBe(false);
    const badShare = await callBridge(bridge, "regenerate_skeletal_lods", { assetPath: mesh, shares: [1.5] });
    expect(succeeded(badShare)).toBe(false);

    const dry = await call("regenerate_skeletal_lods", { assetPath: mesh, shares: [0.5, 0.25], dryRun: true });
    expect(dry.lodCountAfter).toBe(3);
    expect((dry.lods as Json[]).length).toBe(1);
    const base = dry.baseTriangles as number;
    expect((dry.regenerated as Json[])[0].targetTriangles).toBe(Math.round(base * 0.5));

    const done = await call("regenerate_skeletal_lods", { assetPath: mesh, shares: [0.5, 0.25], preserveVertexPositions: true });
    expect(done.lodCountAfter).toBe(3);
    const lods = done.lods as Json[];
    expect(lods).toHaveLength(3);
    expect(lods[1].triangles).toBeGreaterThan(0);
    const rows = done.regenerated as Json[];
    expect(rows[0].reducedTriangles, JSON.stringify(rows)).toBeLessThan(base);
    expect(lods[1].triangles, JSON.stringify(lods)).toBeLessThan(lods[0].triangles);
    expect(lods[2].triangles).toBeLessThanOrEqual(lods[1].triangles);
    for (const row of done.regenerated as Json[]) {
      expect(row.created).toBe(true);
      expect(row.screenSize).toBeLessThan(1);
    }
    // The head's box is skinned to the head only, so its vertices on LOD 1 prove the weights came along.
    await headBounds(1);
  }, 300_000);

  it("rebuilds the LODs past 0 from an edited LOD 0 and keeps each LOD's build settings", async () => {
    const lod1Read = await call("read_skeletal_mesh_build_settings", { assetPath: mesh, lodIndex: 1 });
    const lod1Before = (lod1Read.lods as Json[])[0].beforeBuildSettings as Json;
    const authored = !lod1Before.bRemoveDegenerates;
    await call("set_skeletal_mesh_build_settings", { assetPath: mesh, lodIndex: 1, settings: { bRemoveDegenerates: authored } });

    const lod1Old = await headBounds(1);
    await call("transform_skinned_part", {
      assetPath: mesh, boneName: "head", translation: { x: 0, y: 0, z: 20 }, space: "component", moveBone: false, lods: [0],
    });
    const lod0New = await headBounds(0);
    // The edit touched LOD 0 only: LOD 1 still holds the old head.
    expect((await headBounds(1)).min.z).toBeCloseTo(lod1Old.min.z, 2);

    const regen = await call("regenerate_skeletal_lods", { assetPath: mesh, preserveVertexPositions: true });
    expect(regen.lodCountBefore).toBe(3);
    expect(regen.lodCountAfter).toBe(3);
    expect((regen.regenerated as Json[]).map((r) => r.share)).toEqual([0.5, 0.25]);

    const lod1New = await headBounds(1);
    expect(lod1New.min.z).toBeGreaterThan(lod1Old.min.z + 10);
    expect(lod1New.min.z).toBeGreaterThanOrEqual(lod0New.min.z - 0.01);
    expect(lod1New.max.z).toBeLessThanOrEqual(lod0New.max.z + 0.01);
    await headBounds(2);

    const after = await call("read_skeletal_mesh_build_settings", { assetPath: mesh, lodIndex: 1 });
    expect(((after.lods as Json[])[0].beforeBuildSettings as Json).bRemoveDegenerates).toBe(authored);
  }, 300_000);
});
