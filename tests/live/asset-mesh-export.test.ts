// @live-editor render
/**
 * asset(export) for meshes: glTF output through the engine's glTF exporter,
 * the FBX options, and the counts the result reports, each checked against
 * the written file or a second read of the asset (#2189).
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { existsSync, mkdtempSync, readFileSync, rmSync, statSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const SKELETAL = "/Engine/Tutorial/SubEditors/TutorialAssets/Character/TutorialTPP";
const CUBE = "/Engine/BasicShapes/Cube";

type Json = Record<string, unknown>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;

let bridge: EditorBridge;
let scratch = "";

async function dispatch(method: string, params: Json): Promise<TestResult> {
  try {
    return { method, ok: true, ms: 0, result: await bridge.call(method, params, 300_000) };
  } catch (e) {
    return { method, ok: false, ms: 0, error: e instanceof Error ? e.message : String(e) };
  }
}

async function call(method: string, params: Json): Promise<Json> {
  const r = await dispatch(method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function refused(method: string, params: Json): Promise<string> {
  const r = await dispatch(method, params);
  expect(r.ok, r.error).toBe(true);
  expect(body(r).success, JSON.stringify(r.result)).toBe(false);
  return String(body(r).error ?? "");
}

/** The JSON chunk of a binary glTF file. */
function glbJson(file: string): Json {
  const data = readFileSync(file);
  expect(data.toString("ascii", 0, 4)).toBe("glTF");
  expect(data.readUInt32LE(4)).toBe(2);
  const chunkLength = data.readUInt32LE(12);
  expect(data.toString("ascii", 16, 20)).toBe("JSON");
  return JSON.parse(data.toString("utf8", 20, 20 + chunkLength).replace(/[\s\0]+$/, "")) as Json;
}

beforeAll(async () => {
  bridge = await getBridge();
  scratch = mkdtempSync(join(tmpdir(), "mesh-export-"));
});

afterAll(async () => {
  rmSync(scratch, { recursive: true, force: true });
  await disconnectBridge();
});

describe("skeletal mesh export", () => {
  it("writes a .glb whose skin and meshes match the reported counts", async () => {
    const file = join(scratch, "tpp.glb");
    const out = await call("export_asset", { assetPath: SKELETAL, outputPath: file, lod: 0, includeMorphTargets: false });
    expect(out.format).toBe("glb");
    expect(out.bytes).toBe(statSync(file).size);

    const bones = await call("list_skeleton_bones", { assetPath: SKELETAL, includeBones: false });
    expect(out.boneCount).toBe(bones.boneCount);
    expect(Number(out.vertexCount)).toBeGreaterThan(0);
    expect(Number(out.triangleCount)).toBeGreaterThan(0);
    expect(Number(out.materialCount)).toBeGreaterThan(0);
    expect(out.lod).toBe(0);

    const gltf = glbJson(file);
    const skins = gltf.skins as Array<{ joints: number[] }>;
    expect(skins.length).toBe(1);
    expect(skins[0].joints.length).toBe(out.boneCount);
    const meshes = gltf.meshes as Array<{ primitives: Array<{ attributes: Json; indices: number }> }>;
    const accessors = gltf.accessors as Array<{ count: number }>;
    const indexCount = meshes[0].primitives.reduce((sum, p) => sum + accessors[p.indices].count, 0);
    expect(indexCount).toBe(Number(out.triangleCount) * 3);
  }, 300_000);

  it("writes FBX with the requested options and refuses ones that do not apply", async () => {
    const file = join(scratch, "tpp.fbx");
    const out = await call("export_asset", {
      assetPath: SKELETAL, outputPath: file, levelOfDetail: false, includeMorphTargets: false,
    });
    expect(out.format).toBe("fbx");
    expect(out.allLods).toBe(false);
    expect(existsSync(file)).toBe(true);
    expect(statSync(file).size).toBe(out.bytes);
    expect(Number(out.boneCount)).toBeGreaterThan(1);

    expect(await refused("export_asset", { assetPath: SKELETAL, outputPath: join(scratch, "lod.fbx"), lod: 1 }))
      .toMatch(/out of range|\.glb/);
    expect(await refused("export_asset", { assetPath: SKELETAL, outputPath: join(scratch, "col.fbx"), collision: true }))
      .toContain("static meshes");
    expect(await refused("export_asset", { assetPath: SKELETAL, outputPath: join(scratch, "x.glb"), levelOfDetail: true }))
      .toContain("FBX");
    expect(await refused("export_asset", { assetPath: SKELETAL, outputPath: join(scratch, "x.glb"), lod: 99 }))
      .toContain("out of range");
    expect(await refused("export_asset", { assetPath: SKELETAL, outputPath: join(scratch, "x.glb"), format: "fbx" }))
      .toContain("does not match");
    expect(existsSync(join(scratch, "x.glb"))).toBe(false);
  }, 300_000);
});

describe("static mesh export", () => {
  it("exports the cube to .glb and FBX, with collision changing the FBX", async () => {
    const glb = join(scratch, "cube.glb");
    const out = await call("export_asset", { assetPath: CUBE, outputPath: glb });
    expect(out.triangleCount).toBe(48);
    expect(out.materialCount).toBe(1);
    expect(out.boneCount).toBeUndefined();
    const gltf = glbJson(glb);
    expect((gltf.meshes as unknown[]).length).toBe(1);
    expect(gltf.skins).toBeUndefined();

    const withCollision = join(scratch, "cube-ucx.fbx");
    const without = join(scratch, "cube.fbx");
    await call("export_asset", { assetPath: CUBE, outputPath: withCollision, collision: true });
    await call("export_asset", { assetPath: CUBE, outputPath: without, collision: false });
    expect(readFileSync(withCollision).includes(Buffer.from("UCX_"))).toBe(true);
    expect(readFileSync(without).includes(Buffer.from("UCX_"))).toBe(false);

    expect(await refused("export_asset", { assetPath: CUBE, outputPath: join(scratch, "m.fbx"), includeMorphTargets: true }))
      .toContain("skeletal meshes");
  }, 300_000);
});
