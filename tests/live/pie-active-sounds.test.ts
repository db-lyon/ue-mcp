// @live-editor headless
/**
 * pie_active_sounds (#2273): a looping cue on a placed AmbientSound is listed
 * as playing in the PIE world, read from that world's audio device rather
 * than the editor's, and the list is refused when PIE is not running.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const DIR = "/Game/MCPTest/PieAudio";
const CUE = `${DIR}/SC_PieLoop`;
const AMBIENT = "MCP_PieAudio_Ambient";
const WAVE = "/Engine/EngineSounds/1kSineTonePing";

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

async function pieRunning(): Promise<boolean> {
  return body(await callBridge(bridge, "pie_control", { pieAction: "status" })).isPlaying === true;
}

async function waitForPie(playing: boolean): Promise<void> {
  for (let i = 0; i < 120 && (await pieRunning()) !== playing; i++) await sleep(500);
}

async function wipe(): Promise<void> {
  if (await pieRunning()) {
    await callBridge(bridge, "pie_control", { pieAction: "stop" });
    await waitForPie(false);
  }
  await callBridge(bridge, "delete_actor", { actorLabel: AMBIENT });
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
}

beforeAll(async () => {
  bridge = await getBridge();
  await wipe();
  await call("soundcue_author", {
    name: "SC_PieLoop", packagePath: DIR,
    nodes: [{ id: "loop", type: "looping" }, { id: "wave", type: "WavePlayer", soundWavePath: WAVE }],
    connections: [{ child: "loop" }, { child: "wave", parent: "loop" }],
  });
  await call("spawn_ambient_sound", { soundPath: CUE, label: AMBIENT, location: { x: 0, y: 0, z: 200 } });
}, 120_000);

afterAll(async () => {
  if (bridge) {
    await wipe();
    disconnectBridge();
  }
}, 120_000);

describe("pie_active_sounds (#2273)", () => {
  it("is refused when PIE is not running", async () => {
    const r = await callBridge(bridge, "pie_active_sounds", {});
    expect(succeeded(r)).toBe(false);
  }, 60_000);

  it("lists the looping ambient sound playing in the PIE world", async () => {
    await call("pie_control", { pieAction: "start" });
    await waitForPie(true);
    let listed: Json = {};
    let row: Json | undefined;
    for (let i = 0; i < 40 && !row; i++) {
      listed = await call("pie_active_sounds", {});
      // An editor with no audio device plays nothing; the cue is then listed as silent, with the reason.
      const all = [...(listed.playingComponents as Json[]), ...((listed.silentComponents as Json[]) ?? [])];
      row = all.find((c) => String(c.sound).startsWith(CUE));
      if (!row) await sleep(500);
    }
    expect(row, JSON.stringify(listed)).toBeDefined();
    expect(row!.ownerClass).toBe("AmbientSound");
    expect(String(listed.world)).not.toBe("");
    const device = listed.audioDevice as Json;
    if (device.available) expect(row!.playing, JSON.stringify(listed)).toBe(true);
    else expect(String(row!.reason)).toMatch(/no audio device/);
    if (device.available && Array.isArray(device.activeSounds)) {
      const active = (device.activeSounds as Json[]).find((s) => String(s.sound).startsWith(CUE));
      expect(active, JSON.stringify(device)).toBeDefined();
      expect(Number(active!.playbackTime)).toBeGreaterThanOrEqual(0);
    }
    await callBridge(bridge, "pie_control", { pieAction: "stop" });
    await waitForPie(false);
  }, 180_000);
});
