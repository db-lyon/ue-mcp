// @live-editor headless
/**
 * Double-walled garments through the bridge alone. A sash built as two sheets
 * 1 cm apart measures as double-walled while the single-sheet poncho does not.
 * build_garment_proxy_section turns the sash into a single sheet that becomes a
 * new render section of the same mesh, and removing it puts the mesh back. The
 * wrap, a tube lined across its front and with two holes in its back, gives a
 * sheet with no double wall left, its holes filled and its openings kept, that
 * clothing is created from with removeFromMesh and bound to the wrap. A sheet
 * that misses a threshold is refused with the report and nothing is written.
 * Fixture: garment-fixture.ts.
 * Refs #2180
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";
import { importGarmentMesh, type GarmentMesh } from "./garment-fixture.js";

type Json = Record<string, any>;
const DIR = "/Game/MCPTest/GarmentLayers";
const CLOTH = "Cloth_WrapProxy";
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});

let bridge: EditorBridge;
let mesh: GarmentMesh;

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(r.ok && body(r).success !== false, `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function sectionCount(): Promise<number> {
  const read = await call("read_cloth_data", { skeletalMeshPath: mesh.meshPath });
  return (read.sections as Json[]).filter((s) => s.lodIndex === 0).length;
}

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  mesh = await importGarmentMesh(bridge, DIR, "SKM_GarmentLayers", false, true);
}, 600_000);

afterAll(async () => {
  if (bridge) {
    await callBridge(bridge, "delete_folder", { path: DIR, force: true });
    disconnectBridge();
  }
}, 120_000);

describe("measure_section_layers, build_garment_proxy_section and remove_skeletal_mesh_section", () => {
  it("measures the sash as double-walled, the poncho as single-walled and the wrap as partly double-walled", async () => {
    const sash = await call("measure_section_layers", { skeletalMeshPath: mesh.meshPath, garmentSection: mesh.sashSection });
    expect(sash.garment.materialSlotName.toLowerCase()).toContain("sash");
    expect(sash.doubleWalledAreaShare).toBeGreaterThan(0.8);
    expect(sash.doubleWalledShare).toBeGreaterThan(0.3);
    expect(sash.outerVertexIds.length).toBeGreaterThan(20);
    expect(sash.innerVertexIds.length).toBeGreaterThan(20);
    expect(sash.outerVertexIds.length + sash.innerVertexIds.length + sash.singleVertexIds.length).toBe(sash.vertexCount);
    expect(sash.doubleWalledVertexCount).toBe(sash.outerVertexIds.length + sash.innerVertexIds.length);

    const poncho = await call("measure_section_layers", { skeletalMeshPath: mesh.meshPath, garmentSection: mesh.ponchoSection, includeVertexIds: false });
    expect(poncho.doubleWalledShare).toBeLessThan(0.05);
    expect(poncho.outerVertexIds).toBeUndefined();

    // A gap narrower than the sash's thickness finds no double wall.
    const narrow = await call("measure_section_layers", { skeletalMeshPath: mesh.meshPath, garmentSection: mesh.sashSection, maxGapCm: 0.5 });
    expect(narrow.doubleWalledVertexCount).toBe(0);

    const wrap = await call("measure_section_layers", { skeletalMeshPath: mesh.meshPath, garmentSection: mesh.wrapSection, includeVertexIds: false });
    expect(wrap.doubleWalledShare).toBeGreaterThan(0.37);
    expect(wrap.doubleWalledShare).toBeLessThan(0.81);
    expect(wrap.outerVertexCount).toBe(wrap.innerVertexCount);
  }, 120_000);

  it("builds a single sheet from the closed sash, then removes it", async () => {
    const before = await call("read_skeletal_mesh_weight_report", { assetPath: mesh.meshPath, sectionIndex: mesh.sashSection });
    const built = await call("build_garment_proxy_section", { skeletalMeshPath: mesh.meshPath, garmentSection: mesh.sashSection });
    console.log(`sash sheet: ${JSON.stringify({ ...built.quality, checks: undefined })}`);
    expect(built.created).toBe(true);
    expect(built.materialSlotName.toLowerCase()).toContain("sash_proxy");
    // The thin sides between the walls are dropped, so the sheet is one panel with one outline.
    expect(built.rimVertexCount).toBeGreaterThan(0);
    expect(built.openingsKept).toBe(1);
    expect(built.quality.pass).toBe(true);
    expect(built.quality.doubleWalledShare).toBe(0);
    const proxy = Number(built.proxySectionIndex);
    expect(proxy).toBeGreaterThanOrEqual(0);
    expect(built.rollback.method).toBe("remove_skeletal_mesh_section");

    // The proxy is an ordinary render section: one wall, skinned like the sash.
    const layers = await call("measure_section_layers", { skeletalMeshPath: mesh.meshPath, garmentSection: proxy });
    expect(layers.garment.materialSlotName).toBe(built.materialSlotName);
    expect(layers.doubleWalledVertexCount).toBe(0);
    const weights = await call("read_skeletal_mesh_weight_report", { assetPath: mesh.meshPath, sectionIndex: proxy });
    expect(weights.vertexCount).toBe(built.proxyVertexCount);
    expect(weights.bones[0].boneName).toBe(before.bones[0].boneName);
    expect(weights.bones[0].share).toBeCloseTo(1, 3);
    const again = await callBridge(bridge, "build_garment_proxy_section", { skeletalMeshPath: mesh.meshPath, garmentSection: mesh.sashSection });
    expect(again.ok && body(again).success !== false).toBe(false);

    const removed = await call("remove_skeletal_mesh_section", { ...built.rollback.payload });
    expect(removed.deleted).toBe(true);
    expect(removed.removedTriangles).toBe(built.proxyTriangleCount);
    expect(removed.materialSlotRemoved).toBe(true);
    expect(removed.sectionCount).toBe(4);
    const sash = await call("read_skeletal_mesh_weight_report", { assetPath: mesh.meshPath, sectionIndex: mesh.sashSection });
    expect(sash.vertexCount).toBe(before.vertexCount);
  }, 300_000);

  it("refuses a sheet that misses a threshold, with the report, and writes nothing", async () => {
    const r = await callBridge(bridge, "build_garment_proxy_section", {
      skeletalMeshPath: mesh.meshPath, garmentSection: mesh.wrapSection, maxHolePerimeterCm: 15, minTriangleAngleDegrees: 59,
    });
    const refused = body(r);
    expect(r.ok && refused.success !== false).toBe(false);
    expect(String(refused.error)).toContain("minAngleDegrees");
    expect(refused.saved).toBe(false);
    expect(refused.quality.pass).toBe(false);
    expect(refused.quality.failed).toEqual(["minAngleDegrees"]);
    const row = (refused.quality.checks as Json[]).find((c) => c.check === "minAngleDegrees") as Json;
    expect(row.pass).toBe(false);
    expect(row.threshold).toBe(59);
    expect(String(row.why).length).toBeGreaterThan(0);
    expect(await sectionCount()).toBe(4);
  }, 300_000);

  it("builds a sheet from the partly double-walled wrap that clothing is created from and bound to the wrap", async () => {
    const params = { skeletalMeshPath: mesh.meshPath, garmentSection: mesh.wrapSection, maxHolePerimeterCm: 15, bodySections: [mesh.bodySection] };
    const dry = await call("build_garment_proxy_section", { ...params, dryRun: true });
    expect(dry.wouldPass, JSON.stringify(dry.quality)).toBe(true);
    expect(await sectionCount()).toBe(4);

    const built = await call("build_garment_proxy_section", params);
    const q = built.quality as Json;
    console.log(`wrap sheet: ${JSON.stringify({ ...q, checks: undefined, targetEdgeLengthCm: built.targetEdgeLengthCm, proxyTriangleCount: built.proxyTriangleCount })}`);
    expect(built.created).toBe(true);
    expect(built.sourceLayers.doubleWalledShare).toBeGreaterThan(0.37);
    expect(built.holesFilled).toBe(2);
    expect(built.openingsKept).toBe(2);
    expect(q.pass).toBe(true);
    expect(q.doubleWalledShare).toBe(0);
    expect(q.coverage).toBeGreaterThanOrEqual(0.95);
    expect(q.triangleQuality.minAngleDegrees).toBeGreaterThanOrEqual(10);
    expect(q.triangleQuality.edgeLengthSpread).toBeLessThanOrEqual(0.45);
    expect(q.maxBoundaryDeviationCm).toBeLessThanOrEqual(1.5 * built.targetEdgeLengthCm);
    expect(q.selfIntersections).toBe(0);
    expect(q.penetratingVertices).toBe(0);
    const proxy = Number(built.proxySectionIndex);
    expect(proxy).toBe(4);

    const layers = await call("measure_section_layers", { skeletalMeshPath: mesh.meshPath, garmentSection: proxy, includeVertexIds: false });
    expect(layers.doubleWalledVertexCount).toBe(0);
    const weights = await call("read_skeletal_mesh_weight_report", { assetPath: mesh.meshPath, sectionIndex: proxy });
    expect(weights.vertexCount).toBe(built.proxyVertexCount);
    for (const bone of weights.bones as Json[]) expect(["spine_01", "spine_02"]).toContain(bone.boneName);

    // The proxy route: clothing made from the sheet with removeFromMesh drives the wrap.
    const created = await call("create_clothing_from_section", {
      skeletalMeshPath: mesh.meshPath, lodIndex: 0, sectionIndex: proxy, clothingAsset: CLOTH, removeFromMesh: true,
    });
    expect(created.created).toBe(true);
    expect(created.removedFromMesh).toBe(true);
    expect(Number(created.vertexCount)).toBe(built.proxyVertexCount);
    const bound = await call("bind_cloth_to_section", { skeletalMeshPath: mesh.meshPath, lodIndex: 0, sectionIndex: mesh.wrapSection, clothingAsset: CLOTH });
    expect(bound.verification.verified).toBe(true);
    const read = await call("read_cloth_data", { skeletalMeshPath: mesh.meshPath });
    const sections = (read.sections as Json[]).filter((s) => s.lodIndex === 0);
    expect(sections.find((s) => s.sectionIndex === proxy)?.disabled).toBe(true);
    const wrap = sections.find((s) => s.sectionIndex === mesh.wrapSection) as Json;
    expect(wrap.usesCloth).toBe(true);
    expect(wrap.clothingAsset).toBe(CLOTH);
    expect(wrap.clothMappingVertexCount).toBe(wrap.renderVertexCount);
  }, 300_000);
});
