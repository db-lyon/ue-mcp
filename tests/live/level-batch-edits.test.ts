// @live-editor headless
/**
 * Batch edits of placed actors that land as one undo step: level(convert_lights) turns point lights into
 * spot lights with their settings carried over (#1811), and level(batch_set_transforms) applies a planned set
 * of rotations with a guard against actors changed since the plan (#1812). Every actor is labelled
 * BCov_Batch* and deleted afterwards.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const PREFIX = "BCov_Batch";
const CUBE = "/Engine/BasicShapes/Cube.Cube";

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

const details = (label: string) => call("get_actor_details", { actorLabel: label });
const near = (a: number, b: number, eps = 0.5) => expect(Math.abs(a - b)).toBeLessThan(eps);

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_actors", { labelPrefix: PREFIX });
}, 120_000);

afterAll(async () => {
  if (!bridge) return;
  await callBridge(bridge, "delete_actors", { labelPrefix: PREFIX });
  disconnectBridge();
}, 120_000);

describe("convert_lights (#1811)", () => {
  const SRC = `${PREFIX}_Lamp`;

  it("turns a point light into a downward spot light with its settings, hides the source and skips on a re-run", async () => {
    const source = await call("spawn_light", { lightType: "point", label: SRC, location: { x: 0, y: 63000, z: 300 }, intensity: 1234, attenuationRadius: 777, color: { r: 255, g: 128, b: 0 } });
    const dry = await call("convert_lights", { actorLabels: [SRC], dryRun: true });
    expect(dry.convertedCount).toBe(1);
    expect(((await call("get_world_outliner", { classFilter: "SpotLight" })).actors as Json[] ?? []).some((a) => a.label === `${SRC}_Spot`)).toBe(false);

    const done = await call("convert_lights", { actorLabels: [SRC], innerConeAngle: 40, outerConeAngle: 44, castShadows: false });
    expect(done.convertedCount).toBe(1);
    const row = (done.converted as Json[])[0];
    expect(row.newLabel).toBe(`${SRC}_Spot`);
    near(Number(row.intensity), 1234);
    expect(row.castShadows).toBe(false);
    near(Number(row.innerConeAngle), 40);
    near(Number(row.outerConeAngle), 44);
    expect(Number(row.copiedSettings)).toBeGreaterThan(5);

    const spot = await details(`${SRC}_Spot`);
    expect(String(spot.class)).toContain("SpotLight");
    expect(Math.abs(Number((spot.rotation as Json).pitch) + 90), JSON.stringify({ spot: spot.rotation, row: row.rotation })).toBeLessThan(0.5);
    near(Number((spot.location as Json).z), 300);
    const radius = await call("get_property", { objectPath: `${String(row.newPath)}.LightComponent0`, propertyName: "AttenuationRadius" });
    near(Number(radius.value), 777);
    const visible = await call("get_property", { objectPath: `${String(source.actorPath)}.LightComponent0`, propertyName: "bVisible" });
    expect(visible.value).toBe(false);

    const again = await call("convert_lights", { actorLabels: [SRC] });
    expect(again.convertedCount).toBe(0);
    expect(JSON.stringify(again.skipped)).toContain("already exists");
  });
});

describe("batch_set_transforms (#1812)", () => {
  const A = `${PREFIX}_PropA`;
  const B = `${PREFIX}_PropB`;

  it("applies a rotation about the bounds centre, skips an actor that moved since the plan, and reverts", async () => {
    await call("place_actor", { actorClass: "/Script/Engine.StaticMeshActor", label: A, staticMesh: CUBE, location: { x: 0, y: 63400, z: 100 } });
    await call("place_actor", { actorClass: "/Script/Engine.StaticMeshActor", label: B, staticMesh: CUBE, location: { x: 400, y: 63400, z: 100 }, rotation: { pitch: 0, yaw: 30, roll: 0 } });
    const before = await call("get_actor_bounds", { actorLabel: A });
    const centre = before.origin as Vec;

    const plan = {
      items: [
        { actorLabel: A, expectRotation: { pitch: 0, yaw: 0, roll: 0 }, rotation: { pitch: 0, yaw: 90, roll: 0 }, pivot: "boundsCenter", offset: { x: 0, y: 0, z: 10 } },
        // The plan thinks B is at yaw 0; it is at 30, so it is left alone.
        { actorLabel: B, expectRotation: { pitch: 0, yaw: 0, roll: 0 }, rotation: { pitch: 0, yaw: 90, roll: 0 } },
      ],
    };
    const dry = await call("batch_set_transforms", { ...plan, dryRun: true });
    expect(dry.applied).toBe(0);
    near(Number(((await details(A)).rotation as Json).yaw), 0);

    const done = await call("batch_set_transforms", plan);
    expect(done.applied).toBe(1);
    expect(done.skipped).toBe(1);
    const rows = done.results as Json[];
    expect(rows[0].status).toBe("applied");
    expect(rows[0].packageDirty).toBe(true);
    expect(rows[1].status).toBe("skipped");
    expect(String(rows[1].reason)).toContain("expected");

    const a = await details(A);
    near(Number((a.rotation as Json).yaw), 90);
    const after = await call("get_actor_bounds", { actorLabel: A });
    const moved = after.origin as Vec;
    near(moved.x, centre.x, 1);
    near(moved.y, centre.y, 1);
    near(moved.z, centre.z + 10, 1);
    near(Number(((await details(B)).rotation as Json).yaw), 30);

    const back = await call("batch_set_transforms", { items: done.revertItems });
    expect(back.applied).toBe(1);
    near(Number(((await details(A)).rotation as Json).yaw), 0);
    near(Number(((await details(A)).location as Json).z), 100);
  });
});

describe("duplicate_actors (#2235)", () => {
  const SRC = `${PREFIX}_Dup`;

  it("copies an actor several times along an offset, labels the copies, and its rollback removes only them", async () => {
    await call("place_actor", { actorClass: "/Script/Engine.StaticMeshActor", label: SRC, staticMesh: CUBE, location: { x: 0, y: 64000, z: 100 } });
    const done = await call("duplicate_actors", { actorLabels: [SRC, `${PREFIX}_Missing`], offset: { x: 200, y: 0, z: 0 }, count: 3 });
    expect(done.createdCount).toBe(3);
    expect(done.notFound).toEqual([`${PREFIX}_Missing`]);
    const labels = (done.created as Json[]).map((r) => r.label);
    expect(labels).toEqual([`${SRC}_Copy1`, `${SRC}_Copy2`, `${SRC}_Copy3`]);
    near(Number(((await details(`${SRC}_Copy3`)).location as Json).x), 600);
    near(Number(((await details(`${SRC}_Copy3`)).location as Json).y), 64000);

    const rollback = done.rollback as Json;
    expect(rollback.method).toBe("delete_actors");
    await call("delete_actors", rollback.payload as Json);
    const left = await callBridge(bridge, "get_actor_details", { actorLabel: `${SRC}_Copy1` });
    expect(succeeded(left)).toBe(false);
    expect(succeeded(await callBridge(bridge, "get_actor_details", { actorLabel: SRC }))).toBe(true);
  });
});
