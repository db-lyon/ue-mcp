// @live-editor headless
/**
 * time_function_calls (#1945): one UFUNCTION called on several actors, repeated, with timing per
 * call and the named properties read back afterwards.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const PREFIX = "MCPTimeCalls_";
const CUBE = "/Engine/BasicShapes/Cube.Cube";

type Json = Record<string, unknown>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;

let bridge: EditorBridge;

async function call(method: string, params: Json = {}): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_actors", { labelPrefix: PREFIX });
  for (const i of [0, 1]) {
    await call("place_actor", { actorClass: "/Script/Engine.StaticMeshActor", label: `${PREFIX}${i}`, staticMesh: CUBE, location: { x: i * 300, y: 46000, z: 100 } });
  }
}, 120_000);

afterAll(async () => {
  if (bridge) {
    await callBridge(bridge, "delete_actors", { labelPrefix: PREFIX });
    disconnectBridge();
  }
}, 120_000);

describe("time_function_calls (#1945)", () => {
  it("calls a function on every matched actor repeat times, times each call, and reads properties back", async () => {
    const out = await call("time_function_calls", {
      functionName: "SetActorHiddenInGame",
      labelContains: PREFIX,
      actorClass: "StaticMeshActor",
      args: { bNewHidden: true },
      repeat: 3,
      readProperties: ["bHidden"],
    });
    expect(out.actors).toBe(2);
    expect(out.calls).toBe(6);
    expect(out.failedActors).toBe(0);
    expect(Number(out.maxMs)).toBeGreaterThanOrEqual(Number(out.p50Ms));
    for (const row of out.results as Array<{ calls: number; meanMs: number; properties: Json }>) {
      expect(row.calls).toBe(3);
      expect(row.meanMs).toBeGreaterThanOrEqual(0);
      expect(row.properties.bHidden).toBe("True");
    }

    const byLabel = await call("time_function_calls", { functionName: "NoSuchFunction_1945", actorLabels: [`${PREFIX}0`] });
    expect(byLabel.failedActors).toBe(1);
    expect(String((byLabel.results as Json[])[0].error)).not.toBe("");
  }, 120_000);

  it("a map<StaticMesh, StaticMesh> Blueprint default is set and read back on the CDO", async () => {
    const bp = "/Game/MCPTest/TimeCalls/BP_MCPMeshMap";
    await callBridge(bridge, "delete_asset", { assetPath: bp, force: true });
    await call("create_blueprint", { assetPath: bp });
    await call("add_variable", { assetPath: bp, name: "MeshSwap", varType: "map<object:/Script/Engine.StaticMesh,object:/Script/Engine.StaticMesh>" });
    await call("compile_blueprint", { assetPath: bp });
    await call("set_variable_default", { assetPath: bp, name: "MeshSwap", value: '(("/Engine/BasicShapes/Cube.Cube", "/Engine/BasicShapes/Sphere.Sphere"))' });
    const cdo = await call("get_cdo_properties", { className: bp, propertyNames: ["MeshSwap"] });
    const text = JSON.stringify(cdo);
    expect(text).toContain("Cube");
    expect(text).toContain("Sphere");
    await callBridge(bridge, "delete_asset", { assetPath: bp, force: true });
  }, 120_000);
});
