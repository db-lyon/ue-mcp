// @live-editor headless
/**
 * dataflow(evaluate_terminal) (#2234): a Geometry Collection made from one of
 * Epic's Dataflow templates has its embedded graph's terminal run, the result
 * reports the graph and terminal it used and the collection before and after,
 * and a second run over an unchanged graph leaves the asset unchanged.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const DIR = "/Game/MCPTest/DataflowEvaluate";
const NAME = "GC_DataflowEvaluate";
const ASSET = `${DIR}/${NAME}`;
const TOOLSET = "DataflowAgent.DataflowAgentToolset";

type Json = Record<string, any>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;

let bridge: EditorBridge;

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function epic(tool: string, input: Json): Promise<Json> {
  return call("epic_call_tool", { toolset: TOOLSET, tool: `${TOOLSET}.${tool}`, input });
}

/** Template ids from whatever shape the toolset answers with. */
function templateIds(listed: unknown): string[] {
  const out: string[] = [];
  const walk = (v: unknown): void => {
    if (typeof v === "string" && /^\s*[[{]/.test(v)) {
      try { walk(JSON.parse(v)); } catch { /* not JSON */ }
    } else if (Array.isArray(v)) v.forEach(walk);
    else if (v && typeof v === "object") {
      const o = v as Json;
      const id = o.templateId ?? o.id ?? o.TemplateId ?? o.Id;
      if (typeof id === "string" && id) out.push(id);
      else Object.values(o).forEach(walk);
    }
  };
  walk(listed);
  return out;
}

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  const listed = await epic("ListDataflowTemplatesForAssetClass", { className: "GeometryCollection", bIncludeBlank: false });
  const ids = templateIds(listed);
  expect(ids.length, JSON.stringify(listed)).toBeGreaterThan(0);
  await epic("CreateDataflowCompatibleAssetFromTemplate", { className: "GeometryCollection", name: NAME, path: DIR, templateId: ids[0] });
}, 180_000);

afterAll(async () => {
  if (bridge) {
    await callBridge(bridge, "delete_folder", { path: DIR, force: true });
    disconnectBridge();
  }
}, 120_000);

describe("dataflow evaluate_terminal (#2234)", () => {
  it("runs the asset's own graph and reports the collection before and after", async () => {
    const first = await call("dataflow_evaluate_terminal", { assetPath: ASSET });
    expect(first.assetClass).toBe("GeometryCollection");
    expect(String(first.dataflow)).toContain(NAME);
    expect(first.evaluated).toBe(true);
    expect(typeof first.changed).toBe("boolean");
    expect(typeof (first.before as Json).transformCount).toBe("number");
    expect(typeof (first.geometryCollection as Json).transformCount).toBe("number");

    // Nothing in the graph or its inputs moved, so a second run writes the same data.
    const second = await call("dataflow_evaluate_terminal", { assetPath: ASSET });
    expect(second.changed).toBe(false);
    expect((second.geometryCollection as Json).transformCount).toBe((first.geometryCollection as Json).transformCount);
    expect(String(second.warning ?? "")).not.toBe("");
  }, 180_000);
});
