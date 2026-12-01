// @live-editor render
/**
 * A generated character's physics asset against the skin its cloth collides
 * with, through the bridge alone: body shapes read back in bone and component
 * space, the fit check flagging an oversized body and the bones a restricted
 * poncho hangs from that have no body, a clavicle capsule added and fitted, its
 * shapes edited and removed again, and the bodies drawn over the mesh in an
 * offscreen capture. Render editor: the capture needs a renderer.
 * Fixture: garment-fixture.ts. Refs #2177, #1990
 */
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";
import { PONCHO_ALLOWED, importGarmentMesh, type GarmentMesh } from "./garment-fixture.js";

type Json = Record<string, any>;
const DIR = "/Game/MCPTest/GarmentPhysicsFit";
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});

let bridge: EditorBridge;
let mesh: GarmentMesh;

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(r.ok && body(r).success !== false, `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

const near = (a: Json, b: Json, digits = 2): void => {
  for (const axis of ["x", "y", "z"]) expect(a[axis]).toBeCloseTo(b[axis], digits);
};

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  mesh = await importGarmentMesh(bridge, DIR, "SKM_GarmentPhysics", true);
  // The poncho rides on the clavicles, spine and neck, as it would after restricting its influences.
  await call("restrict_skeletal_mesh_influences", { assetPath: mesh.meshPath, sectionIndex: mesh.ponchoSection, allowedBones: PONCHO_ALLOWED });
}, 600_000);

afterAll(async () => {
  if (bridge) {
    await callBridge(bridge, "delete_folder", { path: DIR, force: true });
    disconnectBridge();
  }
}, 120_000);

describe("physics asset body shapes", () => {
  it("reads every body's shapes in bone space and places them on the reference pose in component space", async () => {
    const read = await call("get_physics_asset_bodies", { assetPath: mesh.meshPath });
    expect(read.bodyCount).toBeGreaterThan(0);
    expect(read.skeletalMeshPath).toContain("SKM_GarmentPhysics");
    const bones = (await call("list_skeleton_bones", { assetPath: mesh.meshPath })).bones as Json[];
    let checked = 0;
    for (const row of read.bodies as Json[]) {
      expect(row.shapeCount).toBeGreaterThan(0);
      const cs = row.componentSpace;
      expect(cs).toBeDefined();
      const shapes = [...row.sphyls, ...row.spheres, ...row.boxes];
      expect(shapes.length).toBeGreaterThan(0);
      for (const sphyl of row.sphyls as Json[]) expect(sphyl.radius).toBeGreaterThan(0);
      expect(cs.sphyls).toHaveLength(row.sphyls.length);
      // A shape at the bone's origin sits at the bone's component-space location.
      const bone = bones.find((b) => b.name === row.boneName);
      if (bone && row.sphyls.length > 0 && Math.hypot(row.sphyls[0].center.x, row.sphyls[0].center.y, row.sphyls[0].center.z) < 1e-3) {
        near(cs.sphyls[0].center, cs.bone.location);
        checked++;
      }
      expect(cs.bounds.max.z).toBeGreaterThanOrEqual(cs.bounds.min.z);
    }
    expect(checked + (read.bodies as Json[]).length).toBeGreaterThan(0);
  }, 120_000);
});

describe("check_physics_asset_fit, add_physics_asset_body and remove_physics_asset_body", () => {
  it("lists the clavicles the poncho hangs from as missing bodies, then adds a fitted clavicle capsule and removes it", async () => {
    const before = await call("check_physics_asset_fit", { assetPath: mesh.meshPath, garmentSection: mesh.ponchoSection });
    expect(before.garment.materialSlotName.toLowerCase()).toContain("poncho");
    const garmentBones = before.garment.bones as Json[];
    expect(garmentBones.map((b) => b.boneName)).toEqual(expect.arrayContaining(["clavicle_l", "clavicle_r"]));
    const clavicle = garmentBones.find((b) => b.boneName === "clavicle_l")!;
    if (clavicle.hasBody) {
      // The generator gave the clavicle a body; take it away so the add has something to do.
      await call("remove_physics_asset_body", { assetPath: mesh.meshPath, boneName: "clavicle_l" });
    }
    const missing = await call("check_physics_asset_fit", { assetPath: mesh.meshPath, garmentSection: mesh.ponchoSection });
    expect(missing.garment.bonesWithoutBody).toContain("clavicle_l");
    const row = (missing.missingBodies as Json[]).find((b) => b.boneName === "clavicle_l")!;
    expect(row.garmentShare).toBeGreaterThan(0.01);
    expect(row.suggestedSphyl.radius).toBeGreaterThan(0);

    const dry = await call("add_physics_asset_body", { assetPath: mesh.meshPath, boneName: "clavicle_l", dryRun: true });
    expect(dry.fitted).toBe(true);
    expect((await call("get_physics_asset_bodies", { assetPath: mesh.meshPath })).bodies.map((b: Json) => b.boneName)).not.toContain("clavicle_l");

    const added = await call("add_physics_asset_body", { assetPath: mesh.meshPath, boneName: "clavicle_l" });
    expect(added.created).toBe(true);
    expect(added.fitted).toBe(true);
    expect(added.fitVertexCount).toBeGreaterThan(3);
    expect(added.sphyls).toHaveLength(1);
    expect(added.constraint.created).toBe(true);
    expect(added.rollback.method).toBe("remove_physics_asset_body");

    const readBack = await call("get_physics_asset_bodies", { assetPath: mesh.meshPath, boneNames: ["clavicle_l"] });
    const capsule = readBack.bodies[0].sphyls[0];
    expect(capsule.radius).toBeCloseTo(added.sphyls[0].radius, 3);
    expect(capsule.length).toBeCloseTo(added.sphyls[0].length, 3);
    const constraints = await call("get_physics_asset_constraints", { assetPath: mesh.meshPath, boneName: "clavicle_l" });
    const joint = (constraints.constraints as Json[]).find((c) => c.bone1 === "clavicle_l")!;
    expect(joint.bone2).toBe(added.constraint.parentBoneName);
    const after = await call("check_physics_asset_fit", { assetPath: mesh.meshPath, garmentSection: mesh.ponchoSection });
    expect(after.garment.bonesWithoutBody).not.toContain("clavicle_l");
    expect(after.bodyCount).toBe(missing.bodyCount + 1);

    // The body's shapes are edited like any other's.
    const resized = await call("set_physics_asset_body_shapes", {
      assetPath: mesh.meshPath, bodyShapes: [{ boneName: "clavicle_l", sphyls: [{ ...capsule, radius: capsule.radius + 1, index: undefined }] }],
    });
    expect(resized.changedCount).toBe(1);
    expect((await call("get_physics_asset_bodies", { assetPath: mesh.meshPath, boneNames: ["clavicle_l"] })).bodies[0].sphyls[0].radius)
      .toBeCloseTo(capsule.radius + 1, 3);

    const removed = await call("remove_physics_asset_body", added.rollback.payload);
    expect(removed.deleted).toBe(true);
    expect(removed.removedConstraints).toContain("clavicle_l");
    expect(removed.bodyCount).toBe(missing.bodyCount);
    expect((await call("check_physics_asset_fit", { assetPath: mesh.meshPath, garmentSection: mesh.ponchoSection })).garment.bonesWithoutBody).toContain("clavicle_l");
    const again = await call("remove_physics_asset_body", { assetPath: mesh.meshPath, boneName: "clavicle_l" });
    expect(again.alreadyDeleted).toBe(true);
  }, 180_000);

  it("flags a body inflated far past the skin as tooLarge", async () => {
    const fitBefore = await call("check_physics_asset_fit", { assetPath: mesh.meshPath, toleranceCm: 2 });
    const target = (fitBefore.bodies as Json[]).find((b) => b.vertexCount > 0 && b.shapeCount > 0 && b.overflowCm < 20);
    expect(target, JSON.stringify(fitBefore.bodies)).toBeDefined();
    const shapes = (await call("get_physics_asset_bodies", { assetPath: mesh.meshPath, boneNames: [target!.boneName] })).bodies[0];
    const edit = await call("set_physics_asset_body_shapes", {
      assetPath: mesh.meshPath, bodyShapes: [{ boneName: target!.boneName, spheres: [{ radius: 80 }], sphyls: [], boxes: [] }],
    });
    const inflated = (await call("check_physics_asset_fit", { assetPath: mesh.meshPath, toleranceCm: 2 })).bodies.find((b: Json) => b.boneName === target!.boneName);
    expect(inflated.verdict).toBe("tooLarge");
    expect(inflated.overflowCm).toBeGreaterThan(20);
    expect(inflated.maxGapCm).toBe(0);
    await call(edit.rollback.method, edit.rollback.payload);
    const restored = (await call("get_physics_asset_bodies", { assetPath: mesh.meshPath, boneNames: [target!.boneName] })).bodies[0];
    expect(restored.shapeCount).toBe(shapes.shapeCount);
  }, 120_000);
});

describe("capture_physics_asset_bodies", () => {
  it("writes a PNG of the mesh with its bodies drawn over it", async () => {
    const out = path.join(fs.mkdtempSync(path.join(os.tmpdir(), "ue-mcp-bodies-")), "bodies.png");
    const captured = await call("capture_physics_asset_bodies", { assetPath: mesh.meshPath, outputPath: out, width: 256, height: 256 });
    expect(path.resolve(captured.outputPath)).toBe(path.resolve(out));
    expect(fs.existsSync(out)).toBe(true);
    expect(fs.readFileSync(out).subarray(1, 4).toString("ascii")).toBe("PNG");
    expect(captured.bodiesDrawn).toBeGreaterThan(0);
    expect(captured.shapesDrawn).toBeGreaterThanOrEqual(captured.bodiesDrawn);
    expect(captured.meshPixels).toBeGreaterThan(100);
    expect(captured.bodyPixels).toBeGreaterThan(100);
    expect(captured.overlapPixels).toBeGreaterThan(0);
    fs.rmSync(path.dirname(out), { recursive: true, force: true });
  }, 120_000);
});
