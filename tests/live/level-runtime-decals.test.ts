// @live-editor headless
/**
 * Decals spawned at runtime by GameplayStatics.SpawnDecalAtLocation have no
 * actor of their own: they are components of WorldSettings. query_components
 * finds them in the PIE world, narrows them by component tag, and reads their
 * material, size, fade settings and remaining lifespan. Refs #1863.
 *
 * Runs only against the dedicated disposable test project.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const MATERIAL = "/Engine/EngineMaterials/DefaultDeferredDecalMaterial.DefaultDeferredDecalMaterial";
const TAG = "McpCrackDecal";
const LIFE = 18;

type Json = Record<string, unknown>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;
const sleep = (ms: number) => new Promise((r) => setTimeout(r, ms));

let bridge: EditorBridge;

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function pieRunning(): Promise<boolean> {
  return body(await callBridge(bridge, "pie_control", { pieAction: "status" })).isPlaying === true;
}

async function waitForPie(playing: boolean): Promise<boolean> {
  for (let i = 0; i < 60; i++) {
    if ((await pieRunning()) === playing) return true;
    await sleep(500);
  }
  return false;
}

async function stopPie(): Promise<void> {
  if (await pieRunning()) {
    await callBridge(bridge, "pie_control", { pieAction: "stop" });
    await waitForPie(false);
  }
}

/** Spawns one decal in the PIE world and answers its object path. */
async function spawnDecal(x: number, lifeSpan: number): Promise<string> {
  const spawned = await call("invoke_static_function", {
    className: "GameplayStatics",
    functionName: "SpawnDecalAtLocation",
    world: "pie",
    args: {
      DecalMaterial: MATERIAL,
      DecalSize: { X: 32, Y: 64, Z: 96 },
      Location: { X: x, Y: 0, Z: 0 },
      Rotation: { Pitch: -90, Yaw: 0, Roll: 0 },
      LifeSpan: lifeSpan,
    },
  });
  const path = String((spawned.returnValues as Json).ReturnValue ?? "").replace(/^[^']+'(.*)'$/, "$1");
  expect(path, JSON.stringify(spawned)).toContain("DecalComponent");
  return path;
}

beforeAll(async () => {
  bridge = await getBridge();
  await stopPie();
  await call("pie_control", { pieAction: "start" });
  expect(await waitForPie(true)).toBe(true);
}, 180_000);

afterAll(async () => {
  if (!bridge) return;
  try {
    await stopPie();
  } finally {
    disconnectBridge();
  }
}, 120_000);

describe("runtime decals in PIE (#1863)", () => {
  it("finds spawned decals as WorldSettings components, picks the tagged one, and reads its lifespan", async () => {
    const tagged = await spawnDecal(100, LIFE);
    await spawnDecal(400, 0);
    await call("set_object_property", { world: "pie", objectPath: tagged, propertyName: "ComponentTags", value: [TAG] });

    const all = await call("query_components", { world: "pie", componentClass: "DecalComponent", fields: ["decal"] });
    const allRows = all.rows as Json[];
    expect(allRows.length).toBeGreaterThanOrEqual(2);
    expect(allRows.filter((r) => r.actorClass === "WorldSettings").length).toBeGreaterThanOrEqual(2);

    const read = await call("query_components", {
      world: "pie", componentClass: "DecalComponent", componentTag: TAG, fields: ["decal"],
    });
    const rows = read.rows as Json[];
    expect(rows).toHaveLength(1);
    const row = rows[0];
    expect(row.componentPath).toBe(tagged);
    expect(row.componentTags).toEqual([TAG]);
    expect(row.actorClass).toBe("WorldSettings");

    const decal = row.decal as Json;
    expect(decal.materialPath).toBe(MATERIAL);
    expect(decal.decalSize).toEqual({ x: 32, y: 64, z: 96 });
    expect(decal.visible).toBe(true);
    expect(decal.lifeSpanActive).toBe(true);
    expect(Number(decal.remainingLife)).toBeGreaterThan(0);
    expect(Number(decal.remainingLife)).toBeLessThanOrEqual(LIFE);
    expect(typeof decal.fadeStartDelay).toBe("number");
    expect(typeof decal.fadeDuration).toBe("number");

    const untagged = allRows.find((r) => r.componentPath !== tagged && r.actorClass === "WorldSettings") as Json;
    expect((untagged.decal as Json).lifeSpanActive).toBe(false);
    expect((untagged.decal as Json).remainingLife).toBeUndefined();
  }, 120_000);
});
