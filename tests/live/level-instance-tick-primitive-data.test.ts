// @live-editor headless
/**
 * Per-instance settings a placed actor saves with its level:
 * set_actor_tick turns tick off or slows it on one placed actor (#2274), and
 * set_custom_primitive_data writes the component's saved Custom Primitive Data
 * rather than the runtime copy a save drops (#2275). Each is read back from
 * the actor itself, then rolled back.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const CUBE = "MCP_InstanceSettings_Cube";

type Json = Record<string, any>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;

let bridge: EditorBridge;

async function call(method: string, params: Json = {}): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function tickText(): Promise<string> {
  const details = await call("get_actor_details", { actorLabel: CUBE, includeProperties: true, propertyName: "PrimaryActorTick" });
  return JSON.stringify(details);
}

async function primitiveData(): Promise<Json> {
  const found = await call("query_components", { actorLabelContains: CUBE, componentClass: "StaticMeshComponent", fields: ["customPrimitiveData"] });
  return (found.rows as Json[])[0]?.customPrimitiveData ?? {};
}

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_actor", { actorLabel: CUBE });
  await call("place_actor", { actorClass: "StaticMeshActor", staticMesh: "/Engine/BasicShapes/Cube", label: CUBE, location: { x: 0, y: -14000, z: 300 } });
}, 120_000);

afterAll(async () => {
  if (bridge) {
    await callBridge(bridge, "delete_actor", { actorLabel: CUBE });
    disconnectBridge();
  }
});

describe("set_actor_tick (#2274)", () => {
  it("turns tick off and sets an interval on one placed actor, then rolls back", async () => {
    const before = await tickText();
    const set = await call("set_actor_tick", { actorLabel: CUBE, startWithTickEnabled: false, tickInterval: 0.5 });
    expect(set.tick.startWithTickEnabled).toBe(false);
    expect(set.tick.tickInterval).toBeCloseTo(0.5, 5);
    const after = await tickText();
    // Export text lists only the fields that differ from the struct default,
    // so the interval is the field the read can always show.
    expect(after).toMatch(/TickInterval=0\.5/);
    expect(after).not.toMatch(/bStartWithTickEnabled=True/);
    expect(after).not.toBe(before);

    const again = await call("set_actor_tick", { actorLabel: CUBE, startWithTickEnabled: false, tickInterval: 0.5 });
    expect(again.existed).toBe(true);

    await call(set.rollback.method, set.rollback.payload);
    expect(await tickText()).toBe(before);
  }, 120_000);

  it("refuses a negative interval", async () => {
    const bad = await callBridge(bridge, "set_actor_tick", { actorLabel: CUBE, tickInterval: -1 });
    expect(succeeded(bad)).toBe(false);
  }, 60_000);
});

describe("set_custom_primitive_data (#2275)", () => {
  it("writes the saved default, which query_components reads back, and rolls back", async () => {
    const set = await call("set_custom_primitive_data", { actorLabel: CUBE, index: 1, values: [0.25, 0.75] });
    expect(set.defaults.slice(0, 3)).toEqual([0, 0.25, 0.75]);
    const read = await primitiveData();
    expect(JSON.stringify(read.defaults)).toMatch(/0\.25/);
    expect(JSON.stringify(read.defaults)).toMatch(/0\.75/);

    await call(set.rollback.method, set.rollback.payload);
    const rolled = await call("set_custom_primitive_data", { actorLabel: CUBE, index: 1, values: [0] });
    expect(rolled.defaults[1]).toBe(0);
    expect(rolled.defaults[2]).toBe(0);
  }, 120_000);

  it("refuses an index out of range", async () => {
    const bad = await callBridge(bridge, "set_custom_primitive_data", { actorLabel: CUBE, index: 300, values: [1] });
    expect(succeeded(bad)).toBe(false);
  }, 60_000);
});
