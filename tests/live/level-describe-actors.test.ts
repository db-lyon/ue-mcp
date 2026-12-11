// @live-editor headless
/**
 * level(describe_actors) reads back what other level actions wrote: a cube's bounds and the material set on
 * its slot, and a spot light's intensity, colour, temperature, attenuation, source radius and cones. Actors
 * are labelled DescribeActors_* in the open map and deleted afterwards. Refs #2226.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const PREFIX = "DescribeActors_";
const CUBE = "/Engine/BasicShapes/Cube.Cube";
const GRID_MATERIAL = "/Engine/EngineMaterials/WorldGridMaterial.WorldGridMaterial";

type Json = Record<string, unknown>;
type Vec = { x: number; y: number; z: number };
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;

let bridge: EditorBridge;

async function call(method: string, params: Json = {}): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

const cleanup = () => callBridge(bridge, "delete_actors", { labelPrefix: PREFIX });

beforeAll(async () => {
  bridge = await getBridge();
  await cleanup();
}, 120_000);

afterAll(async () => {
  if (bridge) {
    await cleanup();
    disconnectBridge();
  }
}, 120_000);

describe("describe_actors", () => {
  const CUBE_LABEL = `${PREFIX}Cube`;
  const SPOT_LABEL = `${PREFIX}Spot`;

  it("dumps bounds, material slots and light parameters for every actor under a label prefix", async () => {
    await call("place_actor", {
      actorClass: "/Script/Engine.StaticMeshActor", label: CUBE_LABEL, staticMesh: CUBE,
      location: { x: 1000, y: 61000, z: 50 }, scale: { x: 2, y: 1, z: 1 },
    });
    await call("set_actor_material", { actorLabel: CUBE_LABEL, materialPath: GRID_MATERIAL, slotIndex: 0 });
    await call("spawn_light", { lightType: "spot", label: SPOT_LABEL, location: { x: 1000, y: 61000, z: 400 }, attenuationRadius: 900 });
    await call("set_light_properties", {
      actorLabel: SPOT_LABEL, intensity: 150, color: { r: 255, g: 128, b: 0 },
      sourceRadius: 6, innerConeAngle: 10, outerConeAngle: 30,
    });

    const out = await call("describe_actors", { labelPrefix: PREFIX });
    expect(out.total).toBe(2);
    expect(out.truncated).toBe(false);
    const rows = out.actors as Json[];
    expect(rows.map((r) => r.label)).toEqual([CUBE_LABEL, SPOT_LABEL]);

    const cube = rows[0];
    expect(cube.class).toBe("StaticMeshActor");
    const bounds = cube.bounds as Json;
    expect(bounds.source).toBe("components");
    // The engine cube is 100 cm on a side, scaled 2x on X.
    expect((bounds.extent as Vec).x).toBeCloseTo(100, 0);
    expect((bounds.extent as Vec).y).toBeCloseTo(50, 0);
    expect((bounds.origin as Vec).x).toBeCloseTo(1000, 0);
    const meshes = cube.materials as Json[];
    expect(meshes).toHaveLength(1);
    expect(meshes[0].componentClass).toBe("StaticMeshComponent");
    const slot = (meshes[0].slots as Json[])[0];
    expect(slot.index).toBe(0);
    expect(slot.material).toBe(GRID_MATERIAL);
    expect(slot.overridden).toBe(true);
    expect(cube.lights).toEqual([]);

    const spot = rows[1];
    const lights = spot.lights as Json[];
    expect(lights).toHaveLength(1);
    const light = lights[0];
    expect(light.componentClass).toBe("SpotLightComponent");
    expect(Number(light.intensity)).toBeCloseTo(150, 3);
    // color reads back in the units set_light_properties took; lightColorSRGB is the stored FColor.
    const color = light.color as { r: number; g: number; b: number };
    expect(color.r).toBeCloseTo(255, 0);
    expect(Math.abs(color.g - 128)).toBeLessThan(2);
    expect(color.b).toBeCloseTo(0, 0);
    expect(light.lightColorSRGB).toMatchObject({ r: 255, b: 0, a: 255 });
    expect(Number(light.attenuationRadius)).toBeCloseTo(900, 3);
    expect(Number(light.sourceRadius)).toBeCloseTo(6, 3);
    expect(Number(light.innerConeAngle)).toBeCloseTo(10, 3);
    expect(Number(light.outerConeAngle)).toBeCloseTo(30, 3);
    expect(typeof light.intensityUnits).toBe("string");
    expect(typeof light.temperature).toBe("number");
    expect(typeof light.useTemperature).toBe("boolean");
  }, 120_000);

  it("narrows by actorLabels, trims sections and reports labels that matched nothing", async () => {
    const out = await call("describe_actors", {
      actorLabels: [SPOT_LABEL, `${PREFIX}Missing`], includeBounds: false, includeMaterials: false,
    });
    expect(out.total).toBe(1);
    const row = (out.actors as Json[])[0];
    expect(row.label).toBe(SPOT_LABEL);
    expect(row.bounds).toBeUndefined();
    expect(row.materials).toBeUndefined();
    expect((row.lights as Json[])[0].componentClass).toBe("SpotLightComponent");
    expect(out.missingLabels).toEqual([`${PREFIX}Missing`]);
  }, 120_000);

  it("pages by startIndex and limit in label order", async () => {
    const first = await call("describe_actors", { labelPrefix: PREFIX, limit: 1 });
    expect((first.actors as Json[]).map((r) => r.label)).toEqual([CUBE_LABEL]);
    expect(first.truncated).toBe(true);
    const second = await call("describe_actors", { labelPrefix: PREFIX, limit: 1, startIndex: 1 });
    expect((second.actors as Json[]).map((r) => r.label)).toEqual([SPOT_LABEL]);
    expect(second.truncated).toBe(false);
  }, 120_000);

  it("refuses a call with no selector rather than dumping the whole map", async () => {
    const r = await callBridge(bridge, "describe_actors", {});
    expect(succeeded(r)).toBe(false);
  }, 120_000);
});
