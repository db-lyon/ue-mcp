// @live-editor headless
/**
 * Clothing authored entirely through the bridge on a copy of the engine's
 * SkeletalCube: clothing data created from a render section, bound through the
 * verified bind (including over a stale LodMap entry), configured, unbound and
 * removed again.
 * Refs #2169, #2173
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const DIR = "/Game/MCPTest/ClothAuthoring";
const MESH = `${DIR}/SKM_ClothCube`;
const SOURCE = "/Engine/EngineMeshes/SkeletalCube";
const CLOTH = "Cloth_Cube";

type Json = Record<string, unknown>;
type Section = { lodIndex: number; sectionIndex: number; usesCloth: boolean; clothingAsset: string | null; assetLodIndex?: number };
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
