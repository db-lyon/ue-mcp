// @live-editor headless
/**
 * A generated character's poncho measured against its torso and offset out of
 * it, through the bridge alone: the penetrating vertices found at the reference
 * pose and in an animation's pose, moved out until none penetrates, re-measured
 * by a second call with their skin weights unchanged, and put back by the
 * rollback. Fixture: garment-fixture.ts.
 * Refs #2176
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";
import { importGarmentMesh, type GarmentMesh } from "./garment-fixture.js";

type Json = Record<string, any>;
const DIR = "/Game/MCPTest/GarmentPenetration";
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});

let bridge: EditorBridge;
let fit: GarmentMesh;

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(r.ok && body(r).success !== false, `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function penetration(extra: Json = {}): Promise<Json> {
  return call("measure_section_penetration", {
    skeletalMeshPath: fit.meshPath, garmentSection: fit.ponchoSection, bodySections: [fit.bodySection], ...extra,
  });
}

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  fit = await importGarmentMesh(bridge, DIR, "SKM_GarmentFit", false);
}, 600_000);

afterAll(async () => {
  if (bridge) {
    await callBridge(bridge, "delete_folder", { path: DIR, force: true });
    disconnectBridge();
  }
}, 120_000);

describe("measure_section_penetration and offset_section_outward", () => {
  it("finds the poncho's front panel inside the torso, then offsets it out until no vertex penetrates", async () => {
    const measured = await penetration({ limit: 5 });
    const count = Number(measured.penetratingCount);
    expect(count).toBeGreaterThan(20);
    expect(measured.maxDepthCm).toBeGreaterThan(1);
    expect(measured.maxDepthCm).toBeLessThan(4);
    expect(measured.pose).toBe("reference");
    expect(measured.vertices).toHaveLength(5);
    expect(measured.hasMore).toBe(true);
    const depths = (measured.vertices as Json[]).map((v) => v.depthCm as number);
    expect([...depths].sort((a, b) => b - a)).toEqual(depths);
    const all = await penetration({ limit: 20000 });
    expect(all.vertexIds).toHaveLength(count);
    const probe = all.vertexIds[0] as number;
    const weightsBefore = (await call("read_skeletal_mesh_skin_weights", { assetPath: fit.meshPath, vertexIndices: [probe] })).vertices[0];

    const dry = await call("offset_section_outward", {
      skeletalMeshPath: fit.meshPath, garmentSection: fit.ponchoSection, bodySections: [fit.bodySection], dryRun: true,
    });
    expect(dry.penetratingBefore).toBe(count);
    expect(dry.penetratingAfter).toBe(0);
    expect((await penetration()).penetratingCount).toBe(count);

    const offset = await call("offset_section_outward", {
      skeletalMeshPath: fit.meshPath, garmentSection: fit.ponchoSection, bodySections: [fit.bodySection], clearance: 0.5,
    });
    expect(offset.penetratingBefore).toBe(count);
    expect(offset.penetratingAfter).toBe(0);
    expect(offset.movedVertices).toBeGreaterThanOrEqual(count);
    expect(offset.saved).toBe(true);
    expect((await penetration()).penetratingCount).toBe(0);
    const weightsAfter = (await call("read_skeletal_mesh_skin_weights", { assetPath: fit.meshPath, vertexIndices: [probe] })).vertices[0];
    expect(weightsAfter.influences).toEqual(weightsBefore.influences);

    expect(offset.rollback.method).toBe("restore_skeletal_mesh_snapshot");
    const restored = await call("restore_skeletal_mesh_snapshot", offset.rollback.payload);
    expect(restored.positionsRestored).toBe(offset.movedVertices);
    expect((await penetration()).penetratingCount).toBe(count);

    const refused = await callBridge(bridge, "measure_section_penetration", {
      skeletalMeshPath: fit.meshPath, garmentSection: fit.ponchoSection, bodySections: [fit.ponchoSection],
    });
    expect(refused.ok && body(refused).success !== false).toBe(false);
  }, 180_000);

  it("measures in an animation's pose: arms pulled out drag the arm-weighted panel out of the torso", async () => {
    const reference = Number((await penetration()).penetratingCount);
    const bones = (await call("list_skeleton_bones", { assetPath: fit.meshPath })).bones as Json[];
    const created = await call("create_sequence", { name: "AS_GarmentArmsOut", skeletonPath: fit.meshPath, packagePath: DIR, numFrames: 2 });
    const anim = String(created.path ?? `${DIR}/AS_GarmentArmsOut`);
    // Each upper arm moves out along its own offset from the clavicle, to three times its rest distance.
    for (const name of ["upperarm_l", "upperarm_r"]) {
      const rest = bones.find((b) => b.name === name)!.localTransform.location;
      const location = { x: rest.x * 3, y: rest.y * 3, z: rest.z * 3 };
      await call("set_bone_keyframes", { assetPath: anim, boneName: name, keyframes: [{ location }, { location }] });
    }
    const posed = await penetration({ animationPath: anim, time: 0 });
    expect(posed.pose.animationPath).toContain("AS_GarmentArmsOut");
    expect(Number(posed.penetratingCount)).toBeLessThan(reference);
  }, 120_000);
});
