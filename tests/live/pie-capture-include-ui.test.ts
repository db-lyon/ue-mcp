// @live-editor render
/**
 * A PIE acceptance step's capture with include_ui (#1934): the run's own
 * player's composited viewport, HUD and UMG layer included, is written as a
 * JPEG beside the step, and include_ui on a remote client is refused before
 * the run starts.
 */
import * as fs from "node:fs";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, TEST_PREFIX, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const DIR = `${TEST_PREFIX}/PieCaptureUi`;
const MAP = `${DIR}/L_CaptureUi`;

type Json = Record<string, any>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;
const sleep = (ms: number) => new Promise((resolve) => setTimeout(resolve, ms));

let bridge: EditorBridge;

async function call(method: string, params: Json = {}): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function stopPie(): Promise<void> {
  if (body(await callBridge(bridge, "pie_control", { pieAction: "status" })).isPlaying === true) {
    await callBridge(bridge, "pie_control", { pieAction: "stop" });
    for (let i = 0; i < 60; i++) {
      if (body(await callBridge(bridge, "pie_control", { pieAction: "status" })).isPlaying !== true) return;
      await sleep(500);
    }
  }
}

const scenario = (name: string, capture: Json) => ({
  name, map: MAP, pie: { players: 1, net_mode: "listen", one_process: true }, join_timeout_s: 60,
  steps: [{ name: "hud", do: [{ wait_ms: 300 }, { capture }], window_ms: 2000 }],
});

beforeAll(async () => {
  bridge = await getBridge();
  await stopPie();
  // The run's own saved map, so the file depends on no map another test makes.
  await callBridge(bridge, "delete_asset", { assetPath: MAP, force: true });
  await call("create_new_level", { levelPath: MAP, discardUnsaved: true });
}, 180_000);

afterAll(async () => {
  if (bridge) {
    await stopPie();
    await callBridge(bridge, "create_new_level", { levelPath: `${DIR}/L_CaptureUiAfter`, discardUnsaved: true });
    await callBridge(bridge, "delete_folder", { path: DIR, force: true });
    disconnectBridge();
  }
}, 180_000);

describe("PIE capture include_ui (#1934)", () => {
  it("writes the composited viewport for a capture step with include_ui", async () => {
    await call("pie_uat_run", { scenario: scenario("capture_ui", { name: "hud_frame", include_ui: true }) });
    let status: Json = {};
    for (let i = 0; i < 240; i++) {
      status = (await call("pie_uat_status")).status as Json;
      if (status.state === "finished") break;
      await sleep(500);
    }
    expect(status.state).toBe("finished");
    expect(status.verdict, JSON.stringify(status.results)).toBe("PASS");
    const captures = ((status.results as Json[])[0].captures as string[]) ?? [];
    expect(captures.length).toBe(1);
    expect(captures[0]).toContain("hud_frame");
    expect(fs.existsSync(captures[0])).toBe(true);
    expect(fs.statSync(captures[0]).size).toBeGreaterThan(1000);
    await stopPie();
  }, 240_000);

  it("refuses include_ui on a remote client before the run starts", async () => {
    const bad = scenario("capture_ui_client", { name: "remote", include_ui: true });
    (bad.steps[0].do[1] as Json).client = 1;
    const refused = await callBridge(bridge, "pie_uat_run", { scenario: bad });
    expect(succeeded(refused)).toBe(false);
    expect(JSON.stringify(refused.result ?? refused.error)).toContain("include_ui");
  }, 60_000);
});
