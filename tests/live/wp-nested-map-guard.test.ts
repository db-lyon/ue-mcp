// @live-editor headless
/**
 * create_new_level refuses a World Partition map that would share another
 * map's external actor folder (#2043). A map at <Outer>/<Name> keeps its
 * actors under __ExternalActors__/<Outer>/<Name>, inside the folder of the map
 * at <Outer>. Creating the inner one while the outer exists asserted in
 * WorldPartitionHandle.cpp and took the editor down; creating the outer one
 * over an inner map cleared the inner map's actors.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, TEST_PREFIX, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const HOME = "/Game/MCP_Home";
const DIR = `${TEST_PREFIX}/WpNestedGuard`;
const OUTER = `${DIR}/L_Outer`;
const INNER = `${OUTER}/L_Inner`;

type Json = Record<string, unknown>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;

let bridge: EditorBridge;

async function call(method: string, params: Json = {}): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function cleanup(): Promise<void> {
  await callBridge(bridge, "load_level", { levelPath: HOME, discardUnsaved: true });
  for (const p of [INNER, OUTER]) await callBridge(bridge, "delete_asset", { assetPath: p, force: true });
}

beforeAll(async () => {
  bridge = await getBridge();
  await cleanup();
}, 300_000);

afterAll(async () => {
  if (!bridge) return;
  await cleanup();
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  disconnectBridge();
}, 300_000);

describe("create_new_level and nested World Partition maps", () => {
  it("refuses a map inside an existing map's path, and the editor stays up", async () => {
    await call("create_new_level", { levelPath: OUTER, worldPartition: true, discardUnsaved: true });
    await call("save_level");
    await call("load_level", { levelPath: HOME, discardUnsaved: true });

    const nested = await callBridge(bridge, "create_new_level", { levelPath: INNER, worldPartition: true, discardUnsaved: true });
    expect(body(nested).success).toBe(false);
    expect(String(body(nested).error ?? nested.error)).toContain(`sits inside the map '${OUTER}'`);
    expect(String(body(nested).error ?? nested.error)).toContain("Nothing was created");

    // Still connected, still on the home level, and the inner map does not exist.
    expect((await call("get_current_level", {})).mapPackagePath).toBe(HOME);
    expect(succeeded(await callBridge(bridge, "read_asset", { assetPath: INNER }))).toBe(false);
  }, 300_000);

  it("refuses an outer map over an existing inner one", async () => {
    await cleanup();
    await call("create_new_level", { levelPath: INNER, worldPartition: true, discardUnsaved: true });
    await call("save_level");
    await call("load_level", { levelPath: HOME, discardUnsaved: true });

    const outer = await callBridge(bridge, "create_new_level", { levelPath: OUTER, worldPartition: true, discardUnsaved: true });
    expect(body(outer).success).toBe(false);
    expect(String(body(outer).error ?? outer.error)).toContain(`The map '${INNER}' already sits under '${OUTER}'`);
  }, 300_000);
});
