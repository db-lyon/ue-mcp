// @live-editor headless
/**
 * Clothing authored entirely through the bridge on a copy of the engine's
 * SkeletalCube: clothing data created from a render section, bound through the
 * verified bind (including over a stale LodMap entry), configured, unbound and
 * removed again, and its point weight maps written by fill, per-vertex values
 * and regions and read back.
 * Refs #2169, #2173, #2174
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const DIR = "/Game/MCPTest/ClothAuthoring";
const MESH = `${DIR}/SKM_ClothCube`;
const SOURCE = "/Engine/EngineMeshes/SkeletalCube";
const CLOTH = "Cloth_Cube";

type Json = Record<string, unknown>;
type Section = { lodIndex: number; sectionIndex: number; usesCloth: boolean; clothingAsset: string | null; assetLodIndex?: number; disabled?: boolean };
type ClothAsset = { name: string; bound: boolean; lodMap: number[]; lods: Array<{ numVertices: number }>; configs: Record<string, Record<string, string>> };

const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;

let bridge: EditorBridge;

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function readCloth(): Promise<{ sections: Section[]; assets: ClothAsset[] }> {
  const read = await call("read_cloth_data", { skeletalMeshPath: MESH });
  return { sections: read.sections as Section[], assets: read.clothingAssets as ClothAsset[] };
}

async function section0(): Promise<Section> {
  const { sections } = await readCloth();
  return sections.find((s) => s.lodIndex === 0 && s.sectionIndex === 0) as Section;
}

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  await call("duplicate_asset", { sourcePath: SOURCE, destinationPath: MESH });
}, 120_000);

afterAll(async () => {
  if (bridge) {
    await callBridge(bridge, "delete_folder", { path: DIR, force: true });
    disconnectBridge();
  }
}, 120_000);

describe("clothing authored through the bridge", () => {
  it("create_clothing_from_section builds a clothing asset from the section and keeps the section", async () => {
    const created = await call("create_clothing_from_section", { skeletalMeshPath: MESH, lodIndex: 0, sectionIndex: 0, clothingAsset: CLOTH });
    expect(created.created).toBe(true);
    expect(created.clothingAsset).toBe(CLOTH);
    expect(Number(created.vertexCount)).toBeGreaterThan(0);
    expect(Number(created.lodCount)).toBe(1);
    expect((created.rollback as Json).method).toBe("remove_clothing_asset");

    const { sections, assets } = await readCloth();
    expect(sections.filter((s) => s.lodIndex === 0)).toHaveLength(1);
    const asset = assets.find((a) => a.name === CLOTH) as ClothAsset;
    expect(asset).toBeDefined();
    expect(asset.bound).toBe(false);
    expect(asset.lods[0].numVertices).toBe(Number(created.vertexCount));

    const again = await call("create_clothing_from_section", { skeletalMeshPath: MESH, lodIndex: 0, sectionIndex: 0, clothingAsset: CLOTH });
    expect(again.existed).toBe(true);
    expect((await readCloth()).assets).toHaveLength(1);
  }, 120_000);

  it("bind_cloth_to_section binds and read_cloth_data shows the section using the cloth", async () => {
    const bound = await call("bind_cloth_to_section", { skeletalMeshPath: MESH, lodIndex: 0, sectionIndex: 0, clothingAsset: CLOTH });
    expect((bound.verification as Json).verified).toBe(true);
    const s = await section0();
    expect(s.usesCloth).toBe(true);
    expect(s.clothingAsset).toBe(CLOTH);
    const asset = (await readCloth()).assets.find((a) => a.name === CLOTH) as ClothAsset;
    expect(asset.bound).toBe(true);
    expect(asset.lodMap[0]).toBe(0);
  }, 120_000);

  it("set_cloth_config writes a config property that read_cloth_data reads back", async () => {
    const before = (await readCloth()).assets.find((a) => a.name === CLOTH) as ClothAsset;
    const [configKey, props] = Object.entries(before.configs).find(([, p]) => "MassMode" in p || "Density" in p || "FrictionCoefficient" in p) ?? [];
    expect(configKey, `a Chaos config among ${Object.keys(before.configs).join(", ")}`).toBeDefined();
    const prop = "FrictionCoefficient" in (props as Json) ? "FrictionCoefficient" : "Density" in (props as Json) ? "Density" : "MassMode";
    const value = prop === "MassMode" ? "Density" : prop === "Density" ? 0.123 : 0.456;
    const set = await call("set_cloth_config", { skeletalMeshPath: MESH, clothingAsset: CLOTH, configType: configKey, properties: { [prop]: value } });
    expect(Number(set.applied)).toBeGreaterThan(0);
    const after = (await readCloth()).assets.find((a) => a.name === CLOTH) as ClothAsset;
    const text = (after.configs[configKey as string] as Record<string, string>)[prop];
    if (typeof value === "number") expect(Number(text)).toBeCloseTo(value, 3);
    else expect(text).toContain(value);
  }, 120_000);

  it("unbind_cloth_from_section releases the section", async () => {
    const unbound = await call("unbind_cloth_from_section", { skeletalMeshPath: MESH, lodIndex: 0, sectionIndex: 0, clothingAsset: CLOTH });
    expect((unbound.section as Json).usesCloth).toBe(false);
    expect((await section0()).usesCloth).toBe(false);
  }, 120_000);

  it("bind_cloth_to_section clears a stale LodMap entry and binds anyway (#2169)", async () => {
    // The state a failed Epic assign leaves: no section bound, yet the asset's
    // LodMap still maps mesh LOD 0 to clothing LOD 0.
    await call("set_object_property", { objectPath: `${MESH}.SKM_ClothCube:${CLOTH}`, propertyName: "LodMap", value: "(0)" });
    const stale = await readCloth();
    expect((stale.sections.find((s) => s.sectionIndex === 0) as Section).usesCloth).toBe(false);
    expect((stale.assets.find((a) => a.name === CLOTH) as ClothAsset).lodMap).toEqual([0]);

    const bound = await call("bind_cloth_to_section", { skeletalMeshPath: MESH, lodIndex: 0, sectionIndex: 0, clothingAsset: CLOTH, assetLodIndex: 0 });
    const verification = bound.verification as Json;
    expect(verification.verified).toBe(true);
    expect(verification.lodMapReset).toBe(true);
    expect(verification.staleLodMapEntry).toBe(0);
    expect((await section0()).usesCloth).toBe(true);
  }, 120_000);

  it("bind_cloth_to_section refuses an asset LOD the clothing asset does not have and keeps the binding", async () => {
    const r = await callBridge(bridge, "bind_cloth_to_section", { skeletalMeshPath: MESH, lodIndex: 0, sectionIndex: 0, clothingAsset: CLOTH, assetLodIndex: 3 });
    expect(succeeded(r)).toBe(false);
    expect(String(body(r).error)).toContain("assetLodIndex 3 out of range");
    expect((await section0()).usesCloth).toBe(true);
  }, 120_000);

  it("create_clothing_from_section refuses a section already driven by clothing", async () => {
    const r = await callBridge(bridge, "create_clothing_from_section", { skeletalMeshPath: MESH, lodIndex: 0, sectionIndex: 0, clothingAsset: "Cloth_Second" });
    expect(succeeded(r)).toBe(false);
    expect(String(body(r).error)).toContain("unbind_cloth_from_section");
    expect((await readCloth()).assets).toHaveLength(1);
  }, 120_000);

  it("remove_clothing_asset unbinds the section and removes the asset", async () => {
    const removed = await call("remove_clothing_asset", { skeletalMeshPath: MESH, clothingAsset: CLOTH });
    expect(removed.unboundSections).toEqual([{ lodIndex: 0, sectionIndex: 0 }]);
    const { sections, assets } = await readCloth();
    expect(assets).toHaveLength(0);
    expect((sections.find((s) => s.sectionIndex === 0) as Section).usesCloth).toBe(false);
  }, 120_000);

  it("create_clothing_from_section with bind=true creates and binds in one call", async () => {
    const created = await call("create_clothing_from_section", { skeletalMeshPath: MESH, lodIndex: 0, sectionIndex: 0, clothingAsset: CLOTH, bind: true });
    expect(created.clothingAsset).toBe(CLOTH);
    expect(created.bound).toBe(true);
    const s = await section0();
    expect(s.usesCloth).toBe(true);
    expect(s.clothingAsset).toBe(CLOTH);
  }, 120_000);
});

describe("the proxy route: one section's clothing drives another (#2179)", () => {
  const DRAGON = "/ControlRigModules/Modules/Meshes/SKM_Dragon_Template";
  const PROXY_MESH = `${DIR}/SKM_ClothProxy`;
  type ProxySection = Section & { renderVertexCount: number; clothMappingVertexCount?: number };

  it("a proxy made with removeFromMesh binds to a different section, and the engine maps every render vertex", async () => {
    await call("duplicate_asset", { sourcePath: DRAGON, destinationPath: PROXY_MESH });
    const lod0 = async () => ((await call("read_cloth_data", { skeletalMeshPath: PROXY_MESH })).sections as ProxySection[]).filter((s) => s.lodIndex === 0);
    const before = await lod0();
    expect(before.length).toBeGreaterThanOrEqual(2);
    const source = [...before].sort((a, b) => a.renderVertexCount - b.renderVertexCount)[0];
    const target = before.find((s) => s.sectionIndex !== source.sectionIndex) as ProxySection;

    const created = await call("create_clothing_from_section", {
      skeletalMeshPath: PROXY_MESH, lodIndex: 0, sectionIndex: source.sectionIndex, clothingAsset: "Cloth_Proxy", removeFromMesh: true,
    });
    expect(created.removedFromMesh).toBe(true);
    expect(created.rollbackLossy).toBe(true);
    // Remove from Mesh disables the source section, as the editor's checkbox does.
    const after = await lod0();
    expect(after).toHaveLength(before.length);
    expect(after.find((s) => s.sectionIndex === source.sectionIndex)?.disabled).toBe(true);
    const targetNow = after.find((s) => s.sectionIndex === target.sectionIndex) as ProxySection;
    expect(targetNow.disabled).toBe(false);

    const bound = await call("bind_cloth_to_section", { skeletalMeshPath: PROXY_MESH, lodIndex: 0, sectionIndex: targetNow.sectionIndex, clothingAsset: "Cloth_Proxy" });
    expect((bound.verification as Json).verified).toBe(true);
    const driven = (await lod0()).find((s) => s.sectionIndex === targetNow.sectionIndex) as ProxySection;
    expect(driven.usesCloth).toBe(true);
    expect(driven.clothingAsset).toBe("Cloth_Proxy");
    expect(driven.clothMappingVertexCount).toBe(driven.renderVertexCount);
  }, 180_000);
});

describe("cloth weight maps without painting (#2174)", () => {
  type Page = { vertexCount: number; min: number; max: number; weights: number[]; positions?: number[][]; source: string };

  async function readMap(mapName = "MaxDistance"): Promise<Page> {
    return (await call("read_cloth_weight_map", { skeletalMeshPath: MESH, clothingAsset: CLOTH, mapName, includePositions: true, limit: 10000 })) as unknown as Page;
  }

  async function setMap(params: Json): Promise<Json> {
    return call("set_cloth_weight_map", { skeletalMeshPath: MESH, clothingAsset: CLOTH, mapName: "MaxDistance", ...params });
  }

  const median = (xs: number[]): number => [...xs].sort((a, b) => a - b)[Math.floor(xs.length / 2)];

  it("fill 0 pins every vertex, and the simulation mesh reads back 0", async () => {
    await setMap({ fill: 10 });
    const set = await setMap({ fill: 0 });
    expect((set.readBack as Json).verified).toBe(true);
    expect(Number(set.changedCount)).toBe(Number(set.vertexCount));
    const page = await readMap();
    expect(page.source).toBe("simulationMesh");
    expect(page.weights).toHaveLength(page.vertexCount);
    expect(page.min).toBe(0);
    expect(page.max).toBe(0);
  }, 120_000);

  it("fill 0 then a height region of 3 frees only the vertices above the threshold", async () => {
    const before = await readMap();
    const zs = (before.positions as number[][]).map((p) => p[2]);
    const threshold = median(zs);
    const set = await setMap({ fill: 0, regions: [{ value: 3, axis: "z", above: threshold }] });
    const page = await readMap();
    const above = zs.filter((z) => z >= threshold).length;
    expect((set.regionVertexCounts as number[])[0]).toBe(above);
    page.weights.forEach((w, i) => expect(w).toBeCloseTo(zs[i] >= threshold ? 3 : 0, 4));
    expect(page.max).toBeCloseTo(3, 4);
  }, 120_000);

  it("a bone region selects the vertices skinned to those bones", async () => {
    const listed = await call("list_skeleton_bones", { assetPath: MESH });
    const bones = (listed.bones as Array<{ name: string }>).map((b) => b.name);
    const set = await setMap({ fill: 0, regions: [{ value: 5, bones, minWeight: 0.5 }] });
    const page = await readMap();
    // Every vertex's weights sum to 1 across the mesh's bones.
    expect((set.regionVertexCounts as number[])[0]).toBe(page.vertexCount);
    for (const w of page.weights) expect(w).toBeCloseTo(5, 4);

    const bad = await callBridge(bridge, "set_cloth_weight_map", { skeletalMeshPath: MESH, clothingAsset: CLOTH, mapName: "MaxDistance", regions: [{ value: 1, bones: ["NoSuchBone"] }] });
    expect(succeeded(bad)).toBe(false);
    expect(String(body(bad).error)).toContain("NoSuchBone");
  }, 120_000);

  it("a sphere region with falloff blends between the sphere and the existing value", async () => {
    const before = await readMap();
    const positions = before.positions as number[][];
    const dist = positions.map((p) => Math.hypot(p[0], p[1], p[2]));
    const radius = Math.min(...dist) + 1;
    const falloff = Math.max(...dist) - radius + 1;
    await setMap({ fill: 0, regions: [{ value: 4, center: [0, 0, 0], radius, falloff }] });
    const page = await readMap();
    page.weights.forEach((w, i) => {
      const t = dist[i] <= radius ? 1 : Math.min(1, Math.max(0, 1 - (dist[i] - radius) / falloff));
      expect(w).toBeCloseTo(4 * t, 3);
    });

    const near = await setMap({ fill: 0, regions: [{ value: 2, nearBone: (await call("list_skeleton_bones", { assetPath: MESH }) as { bones: Array<{ name: string }> }).bones[0].name, radius: 100000 }] });
    expect((near.regionVertexCounts as number[])[0]).toBe(page.vertexCount);
  }, 120_000);

  it("vertexWeights and weights set exact per-vertex values, and the rollback carries the previous ones", async () => {
    const before = await readMap();
    const set = await setMap({ vertexWeights: [{ index: 0, value: 7 }] });
    const rollback = set.rollback as { method: string; payload: { weights: number[] } };
    expect(rollback.method).toBe("set_cloth_weight_map");
    expect(rollback.payload.weights).toEqual(before.weights.map((w) => expect.closeTo(w, 4)));
    expect((await readMap()).weights[0]).toBeCloseTo(7, 4);

    const ramp = before.weights.map((_, i) => i % 3);
    await setMap({ weights: ramp });
    (await readMap()).weights.forEach((w, i) => expect(w).toBeCloseTo(i % 3, 4));

    await call("set_cloth_weight_map", rollback.payload as unknown as Json);
    (await readMap()).weights.forEach((w, i) => expect(w).toBeCloseTo(before.weights[i], 4));
  }, 120_000);

  it("refuses values outside the map's range and unknown map names, leaving the map as it was", async () => {
    const before = await readMap();
    const negative = await callBridge(bridge, "set_cloth_weight_map", { skeletalMeshPath: MESH, clothingAsset: CLOTH, mapName: "MaxDistance", fill: -1 });
    expect(succeeded(negative)).toBe(false);
    expect(String(body(negative).error)).toContain("out of range");
    const blend = await callBridge(bridge, "set_cloth_weight_map", { skeletalMeshPath: MESH, clothingAsset: CLOTH, mapName: "AnimDriveStiffness", fill: 2 });
    expect(succeeded(blend)).toBe(false);
    const unknown = await callBridge(bridge, "set_cloth_weight_map", { skeletalMeshPath: MESH, clothingAsset: CLOTH, mapName: "Wobble", fill: 0 });
    expect(succeeded(unknown)).toBe(false);
    expect(String(body(unknown).error)).toContain("MaxDistance");
    expect((await readMap()).weights).toEqual(before.weights);
  }, 120_000);

  it("writes a map the asset had no mask for and reads it back", async () => {
    const set = await setMap({ mapName: "AnimDriveStiffness", fill: 0.25 });
    expect((set.readBack as Json).verified).toBe(true);
    const page = await readMap("AnimDriveStiffness");
    expect(page.min).toBeCloseTo(0.25, 4);
    expect(page.max).toBeCloseTo(0.25, 4);
    const listed = (await readCloth()).assets.find((a) => a.name === CLOTH) as unknown as { lods: Array<{ pointWeightMaps: Array<{ name: string }> }> };
    expect(listed.lods[0].pointWeightMaps.map((m) => m.name)).toContain("AnimDriveStiffness");
  }, 120_000);
});
