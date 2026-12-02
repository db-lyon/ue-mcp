// @live-editor headless
/**
 * asset(fit_rigged_mesh_to_skeleton) on generated rigs: a reference mannequin
 * imported as a SkeletalMesh supplies the skeleton, and a foreign variant with
 * the same bone names (a metre tall, facing another axis, T-posed, longer arms,
 * bone frames along the limbs) is fitted onto it, as one mesh and as two pieces.
 * Height, joint error, kept frames and placed bones are read back from the
 * built assets. Fixture: rig-fixture.ts. Refs #2191
 */
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";
import { FOREIGN, REFERENCE, writeRigGlb } from "./rig-fixture.js";

type Json = Record<string, any>;
type Vec = { x: number; y: number; z: number };
const DIR = "/Game/MCPTest/FitRig";
const OUT = `${DIR}/Fitted`;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});

let bridge: EditorBridge;
let tmp: string;
let foreignFile: string;
let splitFile: string;
let referenceMesh: string;
let referenceSkeleton: string;

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(r.ok && body(r).success !== false, `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

/** Component-space joint positions of a mesh's reference skeleton. */
async function joints(meshPath: string): Promise<Map<string, Vec>> {
  const info = await call("get_bone_transforms", { assetPath: meshPath, space: "component" });
  const bones = (info.bones ?? info.transforms) as Json[];
  return new Map(bones.map((b) => [String(b.name ?? b.boneName), (b.location ?? b.translation ?? b.transform?.location) as Vec]));
}
const dist = (a: Vec, b: Vec): number => Math.hypot(a.x - b.x, a.y - b.y, a.z - b.z);

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  tmp = fs.mkdtempSync(path.join(os.tmpdir(), "ue-mcp-fit-rig-"));
  const referenceFile = writeRigGlb("RigReference", REFERENCE, tmp);
  foreignFile = writeRigGlb("Foreign", FOREIGN, tmp);
  splitFile = writeRigGlb("ForeignSplit", { ...FOREIGN, splitNodes: true }, tmp);
  const imported = await call("import_skeletal_mesh", {
    filePath: referenceFile, packagePath: DIR, name: "SKM_FitReference", importer: "interchange",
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

describe("fit_rigged_mesh_to_skeleton", () => {
  let fit: Json;

  it("fits the reference skeleton onto a foreign rig at the reference's height", async () => {
    fit = await call("fit_rigged_mesh_to_skeleton", {
      sourceFile: foreignFile, referenceMesh, targetSkeleton: referenceSkeleton, destination: OUT, namePrefix: "SKM_Fit_",
    });
    expect(fit.verdictBefore).toBe("fitNeeded");
    expect(fit.assets).toHaveLength(1);
    const meshPath = String(fit.assets[0].assetPath);
    expect(meshPath).toContain(`${OUT}/SKM_Fit_Foreign`);
    expect(fit.assets[0].skeleton).toBe(referenceSkeleton);
    expect(fit.source.heightCm).toBeCloseTo(100, 0);
    expect(fit.alignment.scale).toBeCloseTo(1.8, 2);
    expect(Math.abs(fit.finalHeightCm - 180)).toBeLessThan(180 * 0.01);
    expect(fit.jointErrorSummary.maxErrorCm).toBeLessThan(0.5);
    expect(fit.jointErrorSummary.maxFrameAngleToReferenceDegrees).toBeLessThan(0.5);
    expect(fit.unmatchedWeightGroups).toEqual([]);
    expect(fit.keptBones).toEqual(expect.arrayContaining(["pelvis", "upperarm_l", "hand_r", "foot_l"]));
    const rules = new Map((fit.placedBones as Json[]).map((b) => [b.bone, b.rule]));
    expect(rules.get("upperarm_twist_01_l")).toBe("limb");
    expect(rules.get("lowerarm_twist_01_r")).toBe("limb");
    expect(rules.get("ik_foot_l")).toBe("ik");
    expect(rules.get("ik_hand_r")).toBe("ik");
    expect(fit.saved).toBe(true);
  });

  it("builds an asset whose frames are the reference's and whose joints sit on the source limbs", async () => {
    const meshPath = String(fit.assets[0].assetPath);
    const compared = await call("compare_rigs", { a: referenceMesh, b: meshPath });
    expect(compared.summary.maxFrameAngleDegrees).toBeLessThan(0.5);
    expect(compared.onlyInA).toEqual([]);
    expect(compared.onlyInB).toEqual([]);
    expect(compared.b.forward).toBe(compared.a.forward);
    expect(Math.abs(compared.b.heightCm - 180)).toBeLessThan(2);
    // The longer foreign arm is kept: the hand ends further from the shoulder than the reference's.
    const fitted = await joints(meshPath);
    const reference = await joints(referenceMesh);
    const arm = (j: Map<string, Vec>): number => dist(j.get("upperarm_l")!, j.get("hand_l")!);
    expect(arm(fitted) / arm(reference)).toBeCloseTo(1.15, 1);
    // Twist bones lie on the fitted limb at the reference's fraction; IK bones sit on what they follow.
    const mid = (a: Vec, b: Vec): Vec => ({ x: (a.x + b.x) / 2, y: (a.y + b.y) / 2, z: (a.z + b.z) / 2 });
    expect(dist(fitted.get("upperarm_twist_01_l")!, mid(fitted.get("upperarm_l")!, fitted.get("lowerarm_l")!))).toBeLessThan(0.5);
    expect(dist(fitted.get("ik_foot_l")!, fitted.get("foot_l")!)).toBeLessThan(0.01);
    expect(dist(fitted.get("ik_hand_r")!, fitted.get("hand_r")!)).toBeLessThan(0.01);
  });

  it("writes one mesh per piece from the file's mesh nodes and refuses to overwrite without replaceExisting", async () => {
    const pieces = await call("fit_rigged_mesh_to_skeleton", {
      sourceFile: splitFile, referenceMesh, targetSkeleton: referenceSkeleton, destination: OUT, namePrefix: "SKM_Piece_",
      pieceNodes: { Body: ["Body"], Arms: ["Arms"] }, targetHeight: 175,
    });
    expect(pieces.assets.map((a: Json) => a.piece).sort()).toEqual(["Arms", "Body"]);
    expect(Math.abs(pieces.finalHeightCm - 175)).toBeLessThan(175 * 0.01);
    for (const asset of pieces.assets as Json[]) expect(asset.skeleton).toBe(referenceSkeleton);
    const arms = (pieces.assets as Json[]).find((a) => a.piece === "Arms")!;
    const bodyPiece = (pieces.assets as Json[]).find((a) => a.piece === "Body")!;
    expect(arms.heightCm).toBeLessThan(bodyPiece.heightCm);

    const again = await callBridge(bridge, "fit_rigged_mesh_to_skeleton", {
      sourceFile: splitFile, referenceMesh, targetSkeleton: referenceSkeleton, destination: OUT, namePrefix: "SKM_Piece_",
      pieceNodes: { Body: ["Body"], Arms: ["Arms"] },
    });
    expect(again.ok && body(again).success !== false).toBe(false);
    const missing = await callBridge(bridge, "fit_rigged_mesh_to_skeleton", {
      sourceFile: splitFile, referenceMesh, targetSkeleton: referenceSkeleton, destination: OUT, namePrefix: "SKM_Bad_",
      pieceNodes: { Body: ["NoSuchNode"] },
    });
    expect(missing.ok && body(missing).success !== false).toBe(false);
  });
});
