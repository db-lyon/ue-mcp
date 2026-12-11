// @live-editor render
/**
 * capture_scene_png and a Real Time Capture sky light (#2276). The renderer
 * refreshes such a sky light only from a main view, so with the editor
 * minimized a scene capture was lit without it. bakeSkyLight bakes it the
 * static way for the capture and sets Real Time Capture back afterwards.
 */
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const SKY = "MCP_CaptureSky_Light";
const ATMOSPHERE = "MCP_CaptureSky_Atmosphere";

type Json = Record<string, any>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;

let bridge: EditorBridge;
let scratch = "";
let skyComponent = "";

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function realTimeCapture(): Promise<string> {
  const details = await call("get_component_details", { actorLabel: SKY, includeValues: true, propertyNames: ["bRealTimeCapture"] });
  const comp = (details.components as Json[]).find((c) => c.class === "SkyLightComponent");
  return String(comp?.values?.bRealTimeCapture);
}

beforeAll(async () => {
  bridge = await getBridge();
  scratch = fs.mkdtempSync(path.join(os.tmpdir(), "capture-sky-"));
  await callBridge(bridge, "delete_actor", { actorLabel: SKY });
  await callBridge(bridge, "delete_actor", { actorLabel: ATMOSPHERE });
  await call("place_actor", { actorClass: "SkyAtmosphere", label: ATMOSPHERE, location: { x: 0, y: 0, z: 0 } });
  await call("place_actor", { actorClass: "SkyLight", label: SKY, location: { x: 0, y: 0, z: 500 } });
  const details = await call("get_component_details", { actorLabel: SKY });
  skyComponent = String((details.components as Json[]).find((c) => c.class === "SkyLightComponent")?.name ?? "");
  expect(skyComponent).not.toBe("");
  await call("set_component_property", { actorLabel: SKY, componentName: skyComponent, propertyName: "bRealTimeCapture", value: true });
}, 120_000);

afterAll(async () => {
  try {
    if (bridge) {
      await callBridge(bridge, "delete_actor", { actorLabel: SKY });
      await callBridge(bridge, "delete_actor", { actorLabel: ATMOSPHERE });
    }
  } finally {
    if (scratch) fs.rmSync(scratch, { recursive: true, force: true });
    disconnectBridge();
  }
}, 120_000);

describe("capture_scene_png bakeSkyLight (#2276)", () => {
  it("bakes the Real Time Capture sky light for the capture and restores it", async () => {
    expect(await realTimeCapture()).toMatch(/true/i);
    const shot = await call("capture_scene_png", {
      outputPath: path.join(scratch, "sky.png"), width: 64, height: 48, bakeSkyLight: true, world: "editor",
      location: { x: -800, y: 0, z: 300 }, rotation: { pitch: 10, yaw: 0, roll: 0 },
    });
    expect(shot.skyLightsBaked).toBeGreaterThanOrEqual(1);
    expect(fs.statSync(String(shot.path)).size).toBeGreaterThan(0);
    expect(await realTimeCapture()).toMatch(/true/i);
  }, 120_000);

  it("leaves the sky light alone with bakeSkyLight false", async () => {
    const shot = await call("capture_scene_png", { outputPath: path.join(scratch, "nobake.png"), width: 64, height: 48, bakeSkyLight: false, world: "editor" });
    expect(shot.skyLightsBaked).toBeUndefined();
    expect(await realTimeCapture()).toMatch(/true/i);
  }, 120_000);
});
