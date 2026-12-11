// @live-editor headless
/**
 * The probe arena's menu (#2099): AMCPProbeArena::OpenMenu shows a code-built UMG menu with UI-only input and its
 * first button focused, and Enter sent through pie(send_key), the Slate key path, presses that button once. Ten
 * presses count ten clicks, so the menu measures the key path the way the timeline probe needs.
 * Refs #2099
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";
import { setupProbeArena, teardownProbeArena } from "./clip-fixture.js";

const DIR = "/Game/MCPTest/ProbeMenu";
const NAME = "ProbeMenu";

type Json = Record<string, unknown>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const sleep = (ms: number) => new Promise((resolve) => setTimeout(resolve, ms));

let bridge: EditorBridge;

async function call(method: string, params: Json = {}): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(r.ok && body(r).success !== false, `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function pieRunning(): Promise<boolean> {
  return body(await callBridge(bridge, "pie_control", { pieAction: "status" })).isPlaying === true;
}

async function arenaPath(): Promise<string> {
  for (let i = 0; i < 40; i++) {
    const r = body(await callBridge(bridge, "get_actors_by_class", { className: "MCPProbeArena", world: "pie" }));
    const actors = Array.isArray(r.actors) ? (r.actors as Json[]) : [];
    const path = actors.map((a) => String(a.path ?? a.actorPath ?? "")).find((p) => p.length > 0);
    if (path) return path;
    await sleep(250);
  }
  throw new Error("no MCPProbeArena in the PIE world");
}

async function clicks(objectPath: string): Promise<number> {
  const r = await call("get_object_properties", { objectPath, propertyNames: ["MenuClicks"], world: "pie" });
  const props = (r.properties ?? {}) as Json;
  return Number(props.MenuClicks);
}

beforeAll(async () => {
  bridge = await getBridge();
  await setupProbeArena(bridge, DIR, NAME);
}, 180_000);

afterAll(async () => {
  if (bridge) {
    if (await pieRunning()) await callBridge(bridge, "pie_control", { pieAction: "stop" });
    await teardownProbeArena(bridge, DIR);
    await disconnectBridge(bridge);
  }
}, 120_000);

describe("probe arena menu (#2099)", () => {
  it("counts exactly one click per Enter sent through the Slate key path", async () => {
    await call("pie_control", { pieAction: "start" });
    for (let i = 0; i < 60 && !(await pieRunning()); i++) await sleep(250);
    const arena = await arenaPath();
    await call("invoke_object_function", { objectPath: arena, functionName: "OpenMenu", world: "pie" });
    await sleep(300);
    expect(await clicks(arena)).toBe(0);
    for (let n = 1; n <= 10; n++) {
      const sent = await call("pie_send_key", { key: "Enter" });
      expect(sent.down_handled, JSON.stringify(sent)).toBe(true);
      // MenuClicks is copied from the menu on the arena's tick.
      let got = -1;
      for (let i = 0; i < 20; i++) {
        got = await clicks(arena);
        if (got >= n) break;
        await sleep(100);
      }
      expect(got, `after Enter ${n}: ${JSON.stringify(sent)}`).toBe(n);
    }
    await call("invoke_object_function", { objectPath: arena, functionName: "CloseMenu", world: "pie" });
  }, 180_000);
});
