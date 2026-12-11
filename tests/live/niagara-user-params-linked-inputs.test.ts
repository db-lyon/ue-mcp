// @live-editor render
/**
 * Niagara user parameters and the two other input modes (#2044): a User.Tint
 * colour added to a system, Initialize Particle's Color linked to it, its
 * Lifetime driven by an inline HLSL expression, the system compiling clean,
 * then the parameter removed and re-added by its rollback.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, TEST_PREFIX, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const DIR = `${TEST_PREFIX}/NiagaraUserParams`;
const SYSTEM = `${DIR}/NS_UserParams`;
const FOUNTAIN = "/Niagara/DefaultAssets/Templates/Emitters/Fountain";
const EMITTER = "Fountain";
const MODULE = { systemPath: SYSTEM, emitterName: EMITTER, stackContext: "ParticleSpawn", moduleName: "InitializeParticle" };

type Json = Record<string, any>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;

let bridge: EditorBridge;

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function userParams(): Promise<Array<{ name: string; type: string }>> {
  return (await call("list_niagara_system_parameters", { systemPath: SYSTEM })).parameters as Array<{ name: string; type: string }>;
}

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_asset", { assetPath: SYSTEM, force: true });
  await call("create_niagara_system", { name: "NS_UserParams", packagePath: DIR });
  await call("add_emitter_to_system", { systemPath: SYSTEM, emitterPath: FOUNTAIN });
}, 180_000);

afterAll(async () => {
  if (!bridge) return;
  await callBridge(bridge, "delete_asset", { assetPath: SYSTEM, force: true });
  disconnectBridge();
});

describe("niagara user parameters and linked inputs (#2044)", () => {
  it("adds a typed user parameter with its default, and a second add reports it", async () => {
    const added = await call("add_niagara_user_parameter", { systemPath: SYSTEM, name: "Tint", type: "color", defaultValue: { r: 1, g: 0.5, b: 0 } });
    expect(added.name).toBe("User.Tint");
    expect(added.alreadyExists).toBe(false);
    expect(added.value).toEqual([1, 0.5, 0, 1]);
    expect((await userParams()).some((p) => p.name === "User.Tint")).toBe(true);

    const again = await call("add_niagara_user_parameter", { systemPath: SYSTEM, name: "User.Tint", type: "color" });
    expect(again.alreadyExists).toBe(true);
    const clash = await callBridge(bridge, "add_niagara_user_parameter", { systemPath: SYSTEM, name: "Tint", type: "float" });
    expect(succeeded(clash)).toBe(false);
  }, 180_000);

  it("links a module input to the user parameter and drives another from an HLSL expression", async () => {
    const linked = await call("set_niagara_module_input_link", { ...MODULE, inputName: "Color", linkTo: "User.Tint" });
    expect(linked.mode).toBe("linkedParameter");
    expect((linked.override as Json).kind).toBe("linkedNode");

    const wrongType = await callBridge(bridge, "set_niagara_module_input_link", { ...MODULE, inputName: "Lifetime", linkTo: "User.Tint" });
    expect(succeeded(wrongType)).toBe(false);

    const expr = "Particles.NormalizedAge * 0 + 3.5";
    const driven = await call("set_niagara_module_input_link", { ...MODULE, inputName: "Lifetime", hlslExpression: expr });
    expect(driven.mode).toBe("customHlsl");
    const override = driven.override as Json;
    expect(override.kind).toBe("customHlsl");
    expect(override.wiredTo.hlsl).toBe(expr);

    const compiled = await call("compile_niagara_system", { systemPath: SYSTEM });
    expect(compiled.failedScriptCount, JSON.stringify(compiled.errors)).toBe(0);

    const cleared = await call(driven.rollback.method, driven.rollback.payload);
    expect(cleared.removedKind).toBe("customHlsl");
  }, 300_000);

  it("removes the user parameter, and its rollback restores type and value", async () => {
    const removed = await call("remove_niagara_user_parameter", { systemPath: SYSTEM, name: "Tint" });
    expect(removed.removed).toBe(true);
    expect((await userParams()).some((p) => p.name === "User.Tint")).toBe(false);

    const restored = await call(removed.rollback.method, removed.rollback.payload);
    expect(restored.type).toBe("color");
    expect(restored.value).toEqual([1, 0.5, 0, 1]);
  }, 180_000);
});
