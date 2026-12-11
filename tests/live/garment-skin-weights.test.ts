// @live-editor headless
/**
 * A generated character's poncho reweighted through the bridge alone: its
 * per-bone weight share over the whole section, its influences restricted off
 * the arms onto the clavicles, spine and neck, read back by a second call,
 * kept through another rebuild, and undone exactly by the rollback.
 * Fixture: garment-fixture.ts.
 * Refs #2175
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";
import { ARM_BONES, PONCHO_ALLOWED, importGarmentMesh, type GarmentMesh } from "./garment-fixture.js";

type Json = Record<string, any>;
const DIR = "/Game/MCPTest/GarmentSkinWeights";
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});

let bridge: EditorBridge;
let weights: GarmentMesh;

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(r.ok && body(r).success !== false, `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

const armGroup = [{ name: "arms", bones: ARM_BONES }];
const groupShare = (report: Json, name = "arms"): number => (report.groups as Json[]).find((g) => g.name === name)!.share;

async function armShare(mesh: GarmentMesh): Promise<{ source: number; render: number }> {
  const report = await call("read_skeletal_mesh_weight_report", { assetPath: mesh.meshPath, sectionIndex: mesh.ponchoSection, boneGroups: armGroup });
  return { source: groupShare(report), render: groupShare(report.render) };
}

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  weights = await importGarmentMesh(bridge, DIR, "SKM_GarmentWeights", false);
}, 600_000);

afterAll(async () => {
  if (bridge) {
    await callBridge(bridge, "delete_folder", { path: DIR, force: true });
    disconnectBridge();
  }
}, 120_000);

describe("read_skeletal_mesh_weight_report", () => {
  it("reports per-bone and per-group weight share over a whole section and over vertex IDs", async () => {
    const report = await call("read_skeletal_mesh_weight_report", {
      assetPath: weights.meshPath, sectionIndex: weights.ponchoSection, boneGroups: armGroup,
    });
    expect(report.selection.kind).toBe("section");
    expect(report.selection.materialSlotName.toLowerCase()).toContain("poncho");
    const vertexCount = Number(report.vertexCount);
    expect(vertexCount).toBeGreaterThan(256);
    const bones = report.bones as Json[];
    const shareSum = bones.reduce((sum, b) => sum + b.share, 0);
    expect(shareSum).toBeCloseTo(1, 3);
    for (const bone of bones) expect(bone.meanWeight).toBeCloseTo(bone.summedWeight / vertexCount, 6);
    const arms = bones.filter((b) => ARM_BONES.includes(b.boneName)).reduce((sum, b) => sum + b.share, 0);
    expect(arms).toBeGreaterThan(0.3);
    expect(groupShare(report)).toBeCloseTo(arms, 6);
    expect(groupShare(report.render)).toBeGreaterThan(0.3);

    // The same totals over an explicit vertex list, uncapped: the poncho's vertices from the bulk read.
    const all = await call("read_skeletal_mesh_vertices", { assetPath: weights.meshPath, include: ["weights"], limit: 20000 });
    const bodyReport = await call("read_skeletal_mesh_weight_report", { assetPath: weights.meshPath, sectionIndex: weights.bodySection });
    const sashReport = await call("read_skeletal_mesh_weight_report", { assetPath: weights.meshPath, sectionIndex: weights.sashSection });
    expect(Number(bodyReport.vertexCount) + Number(sashReport.vertexCount) + vertexCount).toBe(Number(all.vertexCount));
    const ids = (all.vertices as Json[]).map((v) => v.vertexIndex as number).slice(0, 300);
    const byIds = await call("read_skeletal_mesh_weight_report", { assetPath: weights.meshPath, vertexIds: ids, boneGroups: armGroup });
    expect(byIds.selection.kind).toBe("vertices");
    expect(byIds.vertexCount).toBe(300);

    const refused = await callBridge(bridge, "read_skeletal_mesh_weight_report", {
      assetPath: weights.meshPath, sectionIndex: weights.ponchoSection, boneGroups: [{ name: "x", bones: ["NoSuchBone_2175"] }],
    });
    expect(refused.ok && body(refused).success !== false).toBe(false);
  }, 120_000);

  it("narrows the report to a spatial box and bands the weight across a joint (#2210)", async () => {
    const whole = await call("read_skeletal_mesh_weight_report", { assetPath: weights.meshPath, sectionIndex: weights.bodySection });
    const huge = { min: { x: -1e6, y: -1e6, z: -1e6 }, max: { x: 1e6, y: 1e6, z: 1e6 } };
    const all = await call("read_skeletal_mesh_weight_report", { assetPath: weights.meshPath, sectionIndex: weights.bodySection, box: huge });
    expect(all.verticesInBox).toBe((whole.selection as Json).vertexCount ?? all.verticesInBox);
    expect(all.bones).toEqual(whole.bones);
    const far = { min: { x: 5e5, y: 5e5, z: 5e5 }, max: { x: 6e5, y: 6e5, z: 6e5 } };
    const none = await call("read_skeletal_mesh_weight_report", { assetPath: weights.meshPath, sectionIndex: weights.bodySection, box: far });
    expect(none.verticesInBox).toBe(0);

    const banded = await call("read_skeletal_mesh_weight_report", { assetPath: weights.meshPath, jointBands: { joint: ARM_BONES[0], from: -10, to: 10, step: 5 } });
    const bands = (banded.jointBands as { bands: Array<{ from: number; vertices: number; jointShare: number }> }).bands;
    expect(bands.map((b) => b.from)).toEqual([-10, -5, 0, 5]);
    for (const b of bands) {
      expect(b.jointShare).toBeGreaterThanOrEqual(0);
      expect(b.jointShare).toBeLessThanOrEqual(1 + 1e-6);
    }
    expect(bands.reduce((n, b) => n + b.vertices, 0)).toBeGreaterThan(0);
    const badJoint = await callBridge(bridge, "read_skeletal_mesh_weight_report", { assetPath: weights.meshPath, jointBands: { joint: "NoSuchBone_2210" } });
    expect(badJoint.ok && body(badJoint).success !== false).toBe(false);
  }, 120_000);
});

describe("restrict_skeletal_mesh_influences", () => {
  it("moves the poncho's arm weight onto the clavicles, spine and neck, keeps it through a rebuild, and rolls back", async () => {
    const before = await armShare(weights);
    expect(before.source).toBeGreaterThan(0.3);

    const dry = await call("restrict_skeletal_mesh_influences", {
      assetPath: weights.meshPath, sectionIndex: weights.ponchoSection, allowedBones: PONCHO_ALLOWED, dryRun: true,
    });
    expect(dry.wouldChangeVertices).toBeGreaterThan(0);
    expect((await armShare(weights)).source).toBeCloseTo(before.source, 6);

    const restricted = await call("restrict_skeletal_mesh_influences", {
      assetPath: weights.meshPath, sectionIndex: weights.ponchoSection, allowedBones: PONCHO_ALLOWED,
      boneGroups: [...armGroup, { name: "clavicles", bones: ["clavicle_l", "clavicle_r"] }],
    });
    expect(restricted.changedVertices).toBeGreaterThan(0);
    expect(restricted.disallowedInfluencesAfter).toBe(0);
    expect(groupShare(restricted.before)).toBeCloseTo(before.source, 6);
    expect(groupShare(restricted.after)).toBe(0);
    // nearestAncestor: upper and lower arm weight lands on the clavicle above it.
    expect(groupShare(restricted.after, "clavicles")).toBeCloseTo(before.source, 2);
    expect(groupShare(restricted.render)).toBe(0);
    expect(restricted.saved).toBe(true);
    expect(restricted.rollback.method).toBe("restore_skeletal_mesh_snapshot");

    // Every poncho vertex still sums to 1 and touches only allowed bones.
    const report = await call("read_skeletal_mesh_weight_report", { assetPath: weights.meshPath, sectionIndex: weights.ponchoSection });
    expect(report.totalWeight).toBeCloseTo(report.vertexCount, 2);
    for (const bone of report.bones as Json[]) expect(PONCHO_ALLOWED).toContain(bone.boneName);

    // Another edit rebuilds the mesh from source; the restriction is still there after it.
    const bodyVertex = (await call("read_skeletal_mesh_vertices", { assetPath: weights.meshPath, boneNames: ["spine_01"], minWeight: 0.99, limit: 1 })).vertices[0].vertexIndex;
    await call("set_skeletal_mesh_skin_weights", { assetPath: weights.meshPath, edits: [{ vertexIndex: bodyVertex, influences: [{ boneName: "spine_01", weight: 0.9 }, { boneName: "pelvis", weight: 0.1 }] }] });
    const rebuilt = await armShare(weights);
    expect(rebuilt.source).toBe(0);
    expect(rebuilt.render).toBe(0);

    // The rollback puts every weight back exactly.
    const restored = await call("restore_skeletal_mesh_snapshot", restricted.rollback.payload);
    expect(restored.weightsRestored).toBe(restricted.changedVertices);
    expect((await armShare(weights)).source).toBeCloseTo(before.source, 6);
  }, 180_000);

  it("spreads removed weight over the remaining allowed weights in proportional mode", async () => {
    const result = await call("restrict_skeletal_mesh_influences", {
      assetPath: weights.meshPath, sectionIndex: weights.ponchoSection, allowedBones: ["spine_01"], includeChildBones: true,
      removedWeight: "proportional", boneGroups: armGroup, save: false,
    });
    // spine_01 with its children allows the whole upper body, arms included: nothing to remove.
    expect(result.changedVertices).toBe(0);
    expect(result.rollbackPossible).toBe(false);

    const spineOnly = await call("restrict_skeletal_mesh_influences", {
      assetPath: weights.meshPath, sectionIndex: weights.ponchoSection, allowedBones: ["spine_01", "spine_02"],
      removedWeight: "proportional", boneGroups: [{ name: "spine", bones: ["spine_01", "spine_02"] }], save: false,
    });
    expect(spineOnly.changedVertices).toBeGreaterThan(0);
    expect(groupShare(spineOnly.after, "spine")).toBeCloseTo(1, 4);
    // Vertices weighted only to arm bones have nothing to scale and fall back to the nearest ancestor.
    expect(spineOnly.proportionalFallbackVertices).toBeGreaterThan(0);
    await call(spineOnly.rollback.method, { ...spineOnly.rollback.payload, save: false });
    expect((await armShare(weights)).source).toBeGreaterThan(0.3);
  }, 180_000);
});
