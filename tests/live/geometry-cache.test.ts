// @live-editor headless
/**
 * Geometry Cache (#2089): the engine's default cache copied into the project,
 * read for its frame range, tracks and slots, its slot filled with a material,
 * and placed on a GeometryCacheActor through SetGeometryCache so the component
 * reports tracks, duration and bounds, then cleared by its rollback.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const DIR = "/Game/MCPTest/GeometryCache";
const SOURCE = "/Niagara/DefaultAssets/GeometryCache/DefaultGeometryCacheAsset";
const CACHE = `${DIR}/GC_Default`;
const RED = "/Niagara/DefaultAssets/GeometryCache/M_DefaultGeometryCacheMaterial_Red";
const LABEL = "MCP_GeometryCache_Actor";

type Json = Record<string, any>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;

let bridge: EditorBridge;

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_actor", { actorLabel: LABEL });
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  await call("duplicate_asset", { sourcePath: SOURCE, destinationPath: CACHE });
  await call("place_actor", { actorClass: "/Script/GeometryCache.GeometryCacheActor", label: LABEL, location: { x: 0, y: -4600, z: 100 } });
}, 180_000);

afterAll(async () => {
  if (bridge) {
    await callBridge(bridge, "delete_actor", { actorLabel: LABEL });
    await callBridge(bridge, "delete_folder", { path: DIR, force: true });
    disconnectBridge();
  }
}, 120_000);

describe("geometry cache", () => {
  it("read_geometry_cache reports the frame range, tracks and material slots", async () => {
    const read = await call("read_geometry_cache", { assetPath: CACHE });
    expect(read.trackCount).toBeGreaterThan(0);
    expect(read.endFrame).toBeGreaterThanOrEqual(read.startFrame);
    expect(read.frameCount).toBe(read.endFrame - read.startFrame + 1);
    expect((read.materialSlots as Json[]).length).toBeGreaterThan(0);
  }, 120_000);

  it("set_geometry_cache_materials fills a slot by index and rolls back", async () => {
    const before = (await call("read_geometry_cache", { assetPath: CACHE })).materialSlots as Json[];
    const set = await call("set_geometry_cache_materials", { assetPath: CACHE, materials: { "0": RED } });
    expect(set.changedSlots).toBe(1);
    expect((set.materialSlots as Json[])[0].material).toContain("M_DefaultGeometryCacheMaterial_Red");
    const refused = await callBridge(bridge, "set_geometry_cache_materials", { assetPath: CACHE, materials: { NoSuchSlot_2089: RED } });
    expect(succeeded(refused)).toBe(false);
    if (set.rollback?.method) {
      await call(set.rollback.method, set.rollback.payload);
      const after = (await call("read_geometry_cache", { assetPath: CACHE })).materialSlots as Json[];
      expect(after[0].material).toBe(before[0].material);
    }
  }, 120_000);

  it("set_geometry_cache loads the tracks on a placed component and reads the state back", async () => {
    const empty = await call("get_geometry_cache_state", { actorLabel: LABEL });
    expect(empty.trackCount).toBe(0);

    const set = await call("set_geometry_cache_component", { actorLabel: LABEL, geometryCachePath: CACHE, looping: true });
    expect(set.geometryCache).toContain("GC_Default");
    expect(set.trackCount).toBeGreaterThan(0);
    expect(set.duration).toBeGreaterThan(0);
    expect(set.looping).toBe(true);

    const state = await call("get_geometry_cache_state", { actorLabel: LABEL });
    expect(state.trackCount).toBe(set.trackCount);
    expect(state.frameCount).toBeGreaterThan(0);

    await call(set.rollback.method, set.rollback.payload);
    expect((await call("get_geometry_cache_state", { actorLabel: LABEL })).geometryCache).toBe("");
  }, 120_000);
});
