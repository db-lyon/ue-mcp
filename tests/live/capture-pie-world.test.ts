// @live-editor render
/**
 * capture_scene_png while PIE runs (#1863). An omitted world captured the
 * editor world and said nothing, so what the game had spawned was missing from
 * a frame that looked complete. It now defaults to the PIE world, names the
 * world it captured at the top level, and warns when an explicit editor
 * capture leaves PIE out.
 */
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

type Json = Record<string, unknown>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const sleep = (ms: number) => new Promise((r) => setTimeout(r, ms));

let bridge: EditorBridge;
let scratch = "";

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(r.ok && body(r).success !== false, `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function pieRunning(): Promise<boolean> {
  return body(await callBridge(bridge, "pie_control", { pieAction: "status" })).isPlaying === true;
}

async function waitForPie(playing: boolean): Promise<void> {
  for (let i = 0; i < 60 && (await pieRunning()) !== playing; i++) await sleep(500);
}

beforeAll(async () => {
  bridge = await getBridge();
  scratch = fs.mkdtempSync(path.join(os.tmpdir(), "capture-pie-"));
  if (await pieRunning()) {
    await callBridge(bridge, "pie_control", { pieAction: "stop" });
    await waitForPie(false);
  }
}, 120_000);

afterAll(async () => {
  try {
    if (bridge && (await pieRunning())) {
      await callBridge(bridge, "pie_control", { pieAction: "stop" });
      await waitForPie(false);
    }
  } finally {
    if (scratch) fs.rmSync(scratch, { recursive: true, force: true });
    disconnectBridge();
  }
}, 120_000);

describe("capture_scene_png and PIE", () => {
  it("captures the editor world with no PIE running, and says so", async () => {
    const shot = await call("capture_scene_png", { outputPath: path.join(scratch, "editor.png"), width: 64, height: 48 });
    expect(shot.capturedWorld).toBe("editor");
    expect(shot.worldWarning).toBeUndefined();
  }, 120_000);

  it("defaults to the PIE world while PIE runs, and warns when told to capture the editor", async () => {
    await call("pie_control", { pieAction: "start" });
    await waitForPie(true);
    expect(await pieRunning()).toBe(true);

    const defaulted = await call("capture_scene_png", { outputPath: path.join(scratch, "pie.png"), width: 64, height: 48 });
    expect(defaulted.capturedWorld).toBe("pie");
    expect(String(defaulted.worldPath)).toContain("UEDPIE");
    expect(defaulted.worldWarning).toBeUndefined();

    const editor = await call("capture_scene_png", { outputPath: path.join(scratch, "editor-during-pie.png"), width: 64, height: 48, world: "editor" });
    expect(editor.capturedWorld).toBe("editor");
    expect(String(editor.worldWarning)).toMatch(/PIE is running.*world=pie/);
  }, 180_000);
});
