// @live-editor headless
/**
 * Double-walled garments through the bridge alone: a sash built as two sheets
 * 1 cm apart measures as double-walled while the single-sheet poncho does not,
 * a single-layer proxy built from the sash becomes a new render section of the
 * same mesh with one wall and the sash's skinning, and the proxy's removal puts
 * the mesh back to its three sections. Fixture: garment-fixture.ts.
 * Refs #2180
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";
import { importGarmentMesh, type GarmentMesh } from "./garment-fixture.js";

type Json = Record<string, any>;
const DIR = "/Game/MCPTest/GarmentLayers";
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});

let bridge: EditorBridge;
let mesh: GarmentMesh;

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(r.ok && body(r).success !== false, `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  mesh = await importGarmentMesh(bridge, DIR, "SKM_GarmentLayers", false);
}, 600_000);

afterAll(async () => {
  if (bridge) {
    await callBridge(bridge, "delete_folder", { path: DIR, force: true });
    disconnectBridge();
  }
}, 120_000);

describe("measure_section_layers, build_garment_proxy_section and remove_skeletal_mesh_section", () => {
  it("measures the sash as double-walled and the poncho as single-walled", async () => {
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
  }, 120_000);

  it("builds a single-layer proxy section skinned from the sash, then removes it", async () => {
    const dry = await call("build_garment_proxy_section", { skeletalMeshPath: mesh.meshPath, garmentSection: mesh.sashSection, dryRun: true });
    expect(dry.proxyTriangleCount).toBeGreaterThan(0);
    const before = await call("read_skeletal_mesh_weight_report", { assetPath: mesh.meshPath, sectionIndex: mesh.sashSection });

    const built = await call("build_garment_proxy_section", { skeletalMeshPath: mesh.meshPath, garmentSection: mesh.sashSection, cellSizeCm: 2 });
    expect(built.created).toBe(true);
    expect(built.materialSlotName.toLowerCase()).toContain("sash_proxy");
    const proxy = Number(built.proxySectionIndex);
    expect(proxy).toBeGreaterThanOrEqual(0);
    expect(built.proxyTriangleCount).toBeLessThan(built.sourceTriangleCount);
    expect(built.rollback.method).toBe("remove_skeletal_mesh_section");

    // The proxy is an ordinary render section: one wall, skinned like the sash.
    const layers = await call("measure_section_layers", { skeletalMeshPath: mesh.meshPath, garmentSection: proxy });
    expect(layers.garment.materialSlotName).toBe(built.materialSlotName);
    expect(layers.doubleWalledShare).toBeLessThan(0.1);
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
    expect(removed.sectionCount).toBe(3);
    const sash = await call("read_skeletal_mesh_weight_report", { assetPath: mesh.meshPath, sectionIndex: mesh.sashSection });
    expect(sash.vertexCount).toBe(before.vertexCount);
  }, 180_000);
});
