// @live-editor headless
/**
 * execute_python's scope (#1913). Every script runs in the interpreter's one
 * __main__, so a variable a script bound used to outlive the call and keep what
 * it held alive: a deleted asset stayed loaded, and one session's names reached
 * another's scripts. isolated, the default, drops the variables a script binds
 * once its result is read and keeps its imports and definitions, which a
 * callback it registered still needs. shared keeps every name.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

type Json = Record<string, unknown>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const TAG = `pyscope_${process.pid}`;

let bridge: EditorBridge;

async function py(code: string, extra: Json = {}): Promise<Json> {
  const r = await callBridge(bridge, "execute_python", { code, ...extra });
  expect(r.ok && body(r).success !== false, `execute_python: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function present(name: string): Promise<string> {
  const r = await py(`${TAG}_present = '${name}' in globals()`, { resultVariable: `${TAG}_present` });
  return String(r.result);
}

beforeAll(async () => {
  bridge = await getBridge();
}, 60_000);

afterAll(async () => {
  try {
    await callBridge(bridge, "execute_python", {
      code: `for n in [k for k in list(globals()) if k.startswith('${TAG}')]:\n    globals().pop(n, None)`,
      scope: "shared",
    });
  } finally {
    disconnectBridge();
  }
}, 60_000);

describe("execute_python scope", () => {
  it("drops the variables an isolated script binds, after its result is read", async () => {
    const r = await py(`${TAG}_value = 40 + 2`, { resultVariable: `${TAG}_value` });
    expect(r.scope).toBe("isolated");
    expect(String(r.result)).toBe("42");
    expect(await present(`${TAG}_value`)).toBe("False");
  }, 60_000);

  it("releases a UObject an isolated script held, so nothing in __main__ keeps it", async () => {
    const made = await py(
      `import unreal\n${TAG}_obj = unreal.new_object(unreal.MaterialInstanceConstant)\n${TAG}_path = ${TAG}_obj.get_path_name()`,
      { resultVariable: `${TAG}_path` },
    );
    const objectPath = String(made.result).replace(/^'|'$/g, "");
    expect(objectPath).toContain("MaterialInstanceConstant");
    expect(await present(`${TAG}_obj`)).toBe("False");
    // CollectGarbage runs on a later tick, so the check waits a few of them.
    let alive = "True";
    for (let i = 0; i < 10 && alive !== "False"; i++) {
      await py(`import unreal\nunreal.SystemLibrary.collect_garbage()`);
      await new Promise((r) => setTimeout(r, 300));
      const after = await py(
        `import unreal\n${TAG}_alive = unreal.find_object(None, '${objectPath}') is not None`,
        { resultVariable: `${TAG}_alive` },
      );
      alive = String(after.result);
    }
    expect(alive).toBe("False");
  }, 60_000);

  it("keeps the modules and functions an isolated script defines, for a callback it registered", async () => {
    await py(`import json as ${TAG}_mod\ndef ${TAG}_fn():\n    return ${TAG}_mod.dumps(1)`);
    expect(await present(`${TAG}_mod`)).toBe("True");
    expect(await present(`${TAG}_fn`)).toBe("True");
    const r = await py(`${TAG}_out = ${TAG}_fn()`, { resultVariable: `${TAG}_out` });
    expect(String(r.result)).toContain("1");
  }, 60_000);

  it("keeps a variable a function it defines reads as a global, and still drops the others", async () => {
    // The callback pattern: a slate tick that reads a state dict bound beside it.
    await py(`${TAG}_state = {'n': 5}\n${TAG}_loose = 1\ndef ${TAG}_tick():\n    return ${TAG}_state['n']`);
    expect(await present(`${TAG}_state`)).toBe("True");
    expect(await present(`${TAG}_loose`)).toBe("False");
    const r = await py(`${TAG}_got = ${TAG}_tick()`, { resultVariable: `${TAG}_got` });
    expect(String(r.result)).toBe("5");
  }, 60_000);

  it("keeps every name a shared script binds", async () => {
    const r = await py(`${TAG}_shared = 7`, { scope: "shared" });
    expect(r.scope).toBe("shared");
    expect(await present(`${TAG}_shared`)).toBe("True");
  }, 60_000);

  it("refuses a scope it does not know", async () => {
    const r = await callBridge(bridge, "execute_python", { code: "pass", scope: "global" });
    expect(JSON.stringify(r.result ?? r.error)).toMatch(/isolated.*shared/);
  }, 60_000);
});
