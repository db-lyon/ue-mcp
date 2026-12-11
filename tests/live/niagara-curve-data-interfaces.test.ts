// @live-editor render
/**
 * Niagara curve data interfaces (#1862): a colour curve user parameter added
 * to a system with the Fountain emitter, its curves read, rewritten with the
 * lookup table rebuilt, the system recompiled, the write rolled back, and the
 * parameter removed.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, TEST_PREFIX, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const DIR = `${TEST_PREFIX}/NiagaraCurves`;
const SYSTEM = `${DIR}/NS_Curves`;
const FOUNTAIN = "/Niagara/DefaultAssets/Templates/Emitters/Fountain";

type Json = Record<string, any>;
type CurveDI = { dataInterfacePath: string; name: string; class: string; emitter: string; kind: string; lutValueCount?: number; curves: Record<string, { keyCount: number; keys?: Array<{ time: number; value: number; interp: string }> }> };
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;

let bridge: EditorBridge;

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function colorCurves(): Promise<CurveDI[]> {
  const read = await call("read_niagara_curve_data_interfaces", { systemPath: SYSTEM });
  return (read.dataInterfaces as CurveDI[]).filter((d) => d.class === "NiagaraDataInterfaceColorCurve" && d.kind === "user");
}

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_asset", { assetPath: SYSTEM, force: true });
  await call("create_niagara_system", { name: "NS_Curves", packagePath: DIR });
  await call("add_emitter_to_system", { systemPath: SYSTEM, emitterPath: FOUNTAIN });
}, 180_000);

afterAll(async () => {
  if (!bridge) return;
  await callBridge(bridge, "delete_asset", { assetPath: SYSTEM, force: true });
  disconnectBridge();
});

describe("niagara curve data interfaces", () => {
  it("reads a colour curve user parameter, rewrites its keys with the LUT rebuilt, and rolls back", async () => {
    const before = (await colorCurves()).map((d) => d.dataInterfacePath);
    const param = await call("add_niagara_user_parameter", { systemPath: SYSTEM, name: "FadeColor", type: "colorCurve" });
    expect(param.type).toBe("colorCurve");
    const added = (await colorCurves()).filter((d) => !before.includes(d.dataInterfacePath));
    expect(added.length, JSON.stringify(await call("read_niagara_curve_data_interfaces", { systemPath: SYSTEM }))).toBe(1);
    const target = added[0];
    expect(Object.keys(target.curves)).toEqual(expect.arrayContaining(["RedCurve", "GreenCurve", "BlueCurve", "AlphaCurve"]));

    const missing = await callBridge(bridge, "set_niagara_curve_data_interface", {
      systemPath: SYSTEM, dataInterfacePath: target.dataInterfacePath, curves: { q: [{ time: 0, value: 1 }] },
    });
    expect(succeeded(missing)).toBe(false);

    const written = await call("set_niagara_curve_data_interface", {
      systemPath: SYSTEM, dataInterfacePath: target.dataInterfacePath,
      curves: { r: [{ time: 0, value: 1, interp: "linear" }, { time: 1, value: 0.25, interp: "linear" }], b: [{ time: 0, value: 0, interp: "constant" }] },
    });
    expect(written.updated).toBe(true);
    expect(written.compiled, JSON.stringify(written)).toBe(true);
    const after = (written.dataInterfaces as CurveDI[])[0];
    expect(after.curves.RedCurve.keys).toEqual([
      { time: 0, value: 1, interp: "linear" },
      { time: 1, value: 0.25, interp: "linear" },
    ]);
    expect(after.curves.BlueCurve.keyCount).toBe(1);
    expect(after.lutValueCount).toBeGreaterThan(0);

    const reread = (await colorCurves()).find((d) => d.dataInterfacePath === target.dataInterfacePath)!;
    expect(reread.curves.RedCurve.keys?.[1].value).toBeCloseTo(0.25, 5);

    const rollback = written.rollback as { method: string; payload: Json };
    await call(rollback.method, rollback.payload);
    const restored = (await colorCurves()).find((d) => d.dataInterfacePath === target.dataInterfacePath)!;
    expect(restored.curves.RedCurve.keyCount).toBe(target.curves.RedCurve.keyCount);

    const removed = await call("remove_niagara_user_parameter", { systemPath: SYSTEM, name: "FadeColor" });
    expect(removed.removed).toBe(true);
    expect((await colorCurves()).some((d) => d.dataInterfacePath === target.dataInterfacePath)).toBe(false);
  }, 300_000);
});
