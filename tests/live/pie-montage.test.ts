// @live-editor headless
/**
 * pie_montage (#1810): play, seek, pause, resume and stop an AnimMontage on a
 * PIE actor, read back through the action's own status and pie_anim_state.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const DIR = "/Game/MCPTest/PieMontage";
const MONTAGE = `${DIR}/AM_PieMontageWalk`;
const SEQUENCE = "/Engine/Tutorial/SubEditors/TutorialAssets/Character/Tutorial_Walk_Fwd";
const MESH = "/Engine/Tutorial/SubEditors/TutorialAssets/Character/TutorialTPP.TutorialTPP";
const ACTOR = "PieMontage_Skel";
const HOME = "/Game/MCP_Home";

type Json = Record<string, unknown>;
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

async function waitForPie(playing: boolean, tries = 60): Promise<boolean> {
  for (let i = 0; i < tries; i++) {
    if ((await pieRunning()) === playing) return true;
    await sleep(500);
  }
  return false;
}

async function stopPie(): Promise<void> {
  if (await pieRunning()) {
    await callBridge(bridge, "pie_control", { pieAction: "stop" });
    await waitForPie(false);
  }
}

beforeAll(async () => {
  bridge = await getBridge();
  await stopPie();
  await call("demo_go_home", { discardUnsaved: true });
  await callBridge(bridge, "delete_actor", { actorLabel: ACTOR });
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  await call("create_anim_montage", { name: "AM_PieMontageWalk", animSequencePath: SEQUENCE, packagePath: DIR });
  await call("place_actor", { actorClass: "SkeletalMeshActor", label: ACTOR, location: { x: 400, y: -14200, z: 300 } });
  await call("set_component_property", { actorLabel: ACTOR, componentName: "SkeletalMeshComponent0", propertyName: "SkeletalMeshAsset", value: MESH });
  await call("set_component_property", { actorLabel: ACTOR, componentName: "SkeletalMeshComponent0", propertyName: "AnimationMode", value: "AnimationSingleNode" });
}, 120_000);

afterAll(async () => {
  if (!bridge) return;
  await stopPie();
  await callBridge(bridge, "delete_actor", { actorLabel: ACTOR });
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  await callBridge(bridge, "demo_go_home", { discardUnsaved: true });
  await callBridge(bridge, "open_level", { levelPath: HOME, discardUnsaved: true });
  disconnectBridge();
}, 120_000);

describe("pie_montage", () => {
  it("plays a montage paused at a position, seeks, resumes and stops it on a PIE actor", async () => {
    await call("pie_control", { pieAction: "start" });
    expect(await waitForPie(true)).toBe(true);

    const noMontage = await callBridge(bridge, "pie_montage", { actorLabel: ACTOR, op: "play" });
    expect(succeeded(noMontage)).toBe(false);

    const held = await call("pie_montage", { actorLabel: ACTOR, op: "play", montagePath: MONTAGE, position: 0.3, pause: true });
    expect(held.montage).toContain("AM_PieMontageWalk");
    expect(held.active).toBe(true);
    expect(held.playing).toBe(false);
    expect(held.position as number).toBeCloseTo(0.3, 2);
    expect(held.section).toBe("Default");
    expect(held.length as number).toBeGreaterThan(0.6);

    // Paused, so the position holds across frames.
    await sleep(300);
    const status = await call("pie_montage", { actorLabel: ACTOR });
    expect(status.op).toBe("status");
    expect(status.position as number).toBeCloseTo(0.3, 2);
    const state = await call("pie_anim_state", { actorLabel: ACTOR });
    expect(String(state.currentMontage)).toContain("AM_PieMontageWalk");

    const seeked = await call("pie_montage", { actorLabel: ACTOR, op: "seek", position: 0.6 });
    expect(seeked.position as number).toBeCloseTo(0.6, 2);
    expect(seeked.playing).toBe(false);
    expect(seeked.updated).toBe(true);
    // The seek's inverse holds the montage back at 0.3, still paused.
    const undoSeek = seeked.rollback as { method: string; payload: Json };
    expect(undoSeek.method).toBe("pie_montage");
    const undone = await call(undoSeek.method, undoSeek.payload);
    expect(undone.position as number).toBeCloseTo(0.3, 2);
    expect(undone.playing).toBe(false);
    await call("pie_montage", { actorLabel: ACTOR, op: "seek", position: 0.6 });

    const badSection = await callBridge(bridge, "pie_montage", { actorLabel: ACTOR, op: "seek", section: "NoSuchSection" });
    expect(succeeded(badSection)).toBe(false);
    expect(JSON.stringify(badSection.result ?? badSection.error)).toContain("Default");

    const resumed = await call("pie_montage", { actorLabel: ACTOR, op: "resume", rate: 0.5 });
    expect(resumed.playing).toBe(true);
    expect(resumed.playRate as number).toBeCloseTo(0.5, 3);

    const stopped = await call("pie_montage", { actorLabel: ACTOR, op: "stop", blendOutTime: 0 });
    expect(stopped.op).toBe("stop");
    await sleep(300);
    const after = await call("pie_montage", { actorLabel: ACTOR, montagePath: MONTAGE });
    expect(after.active).toBe(false);
  }, 120_000);
});
