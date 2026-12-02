// @live-editor headless
/**
 * animation(compare_rigs) on generated rigs: a reference mannequin imported as a
 * SkeletalMesh, the same rig read from its .glb, a foreign variant with matching
 * names but another height, facing, pose and bone frames, and a rig whose names
 * do not match. Files are read without leaving assets behind.
 * Fixture: rig-fixture.ts. Refs #2190
 */
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";
import { FOREIGN, REFERENCE, writeRigGlb } from "./rig-fixture.js";

type Json = Record<string, any>;
const DIR = "/Game/MCPTest/CompareRigs";
const SCRATCH = "/Game/__UEMCP_Scratch";
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});

let bridge: EditorBridge;
let tmp: string;
let referenceFile: string;
let foreignFile: string;
let renamedFile: string;
let referenceMesh: string;
let referenceSkeleton: string;

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(r.ok && body(r).success !== false, `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

const bone = (result: Json, name: string): Json => {
  const row = (result.bones as Json[]).find((b) => b.name === name);
  expect(row, `bone ${name}`).toBeDefined();
  return row!;
};

async function scratchAssets(): Promise<number> {
  const r = await callBridge(bridge, "list_assets", { directory: SCRATCH });
  return Number(body(r).totalMatched ?? 0);
}

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  tmp = fs.mkdtempSync(path.join(os.tmpdir(), "ue-mcp-compare-rigs-"));
  referenceFile = writeRigGlb("RigReference", REFERENCE, tmp);
  foreignFile = writeRigGlb("RigForeign", FOREIGN, tmp);
  renamedFile = writeRigGlb("RigRenamed", { namePrefix: "Other_" }, tmp);
  const imported = await call("import_skeletal_mesh", {
    filePath: referenceFile, packagePath: DIR, name: "SKM_RigReference", importer: "interchange",
    importMaterials: false, importTextures: false, importAnimations: false, createPhysicsAsset: false, save: true,
  });
  referenceMesh = String((imported.meshes as Json[])[0].assetPath);
  referenceSkeleton = String(imported.skeleton);
}, 300_000);

afterAll(async () => {
  if (bridge) {
    await callBridge(bridge, "delete_folder", { path: DIR, force: true });
    disconnectBridge();
  }
  if (tmp) fs.rmSync(tmp, { recursive: true, force: true });
}, 120_000);

describe("compare_rigs", () => {
  it("finds a mesh and the file it came from compatible, reading the file without leaving assets", async () => {
    const result = await call("compare_rigs", { a: referenceMesh, b: referenceFile });
    expect(result.verdict).toBe("compatible");
    expect(result.a.kind).toBe("SkeletalMesh");
    expect(result.b.kind).toBe("file");
    expect(result.a.heightCm).toBeCloseTo(180, 0);
    expect(result.b.heightCm).toBeCloseTo(180, 0);
    expect(result.a.heightSource).toBe("meshBounds");
    expect(result.a.upSource).toBe("feetToHead");
    expect(result.a.forwardSource).toBe("leftRightBones");
    expect(result.a.forward).toBe(result.b.forward);
    expect(result.a.boneCount).toBe(result.b.boneCount);
    expect(result.a.rootScaleUniform).toBe(true);
    expect(result.onlyInA).toEqual([]);
    expect(result.onlyInB).toEqual([]);
    expect(result.summary.maxDistanceCm).toBeLessThan(0.1);
    expect(result.summary.maxFrameAngleDegrees).toBeLessThan(0.1);
    expect(await scratchAssets()).toBe(0);
  });

  it("calls a foreign rig with the same names fitNeeded and reports what differs", async () => {
    const result = await call("compare_rigs", { a: referenceMesh, b: foreignFile });
    expect(result.verdict).toBe("fitNeeded");
    expect(result.b.heightCm).toBeCloseTo(100, 0);
    expect(result.normalization.scale).toBeCloseTo(1.8, 2);
    expect(result.b.forward).not.toBe(result.a.forward);
    expect(result.b.up).toBe(result.a.up);
    expect(result.onlyInB).toEqual([]);
    expect(result.onlyInA).toEqual(expect.arrayContaining(["upperarm_twist_01_l", "ik_foot_l", "ik_hand_root"]));
    expect(result.summary.sharedBoneCount).toBe(result.b.boneCount);
    // Legs keep their proportions once height and facing are matched; the T-posed, longer arm does not.
    expect(bone(result, "calf_l").distanceCm).toBeLessThan(1);
    expect(bone(result, "hand_l").distanceCm).toBeGreaterThan(20);
    // Every bone with a child points +Y down the limb in the foreign rig, so frames differ.
    expect(bone(result, "lowerarm_l").frameAngleDegrees).toBeGreaterThan(30);
    expect(result.reasons.join(" ")).toMatch(/Forward axes differ/);
    expect(result.reasons.join(" ")).toMatch(/Heights differ/);
    expect(await scratchAssets()).toBe(0);
  });

  it("reads a Skeleton asset and calls a rig with other names retargetNeeded", async () => {
    const same = await call("compare_rigs", { a: referenceSkeleton, b: referenceMesh });
    expect(same.a.kind).toBe("Skeleton");
    expect(same.summary.maxFrameAngleDegrees).toBeLessThan(0.1);
    const renamed = await call("compare_rigs", { a: referenceMesh, b: renamedFile });
    expect(renamed.verdict).toBe("retargetNeeded");
    expect(renamed.summary.sharedBoneCount).toBe(0);
    expect(renamed.onlyInB).toContain("Other_pelvis");
  });

  it("refuses an input that is neither a model file nor a rig asset", async () => {
    const r = await callBridge(bridge, "compare_rigs", { a: referenceMesh, b: "/Game/MCPTest/CompareRigs/NoSuchRig" });
    expect(r.ok && body(r).success !== false).toBe(false);
  });
});
