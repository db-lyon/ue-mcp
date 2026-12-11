// @live-editor render
/**
 * The person's own keys during a playtest (ue-mcp-studio#188). pie(arrangement_play) keeps the person's keyboard out
 * of the PIE game only while a clip on the editor's own player covers the playhead, so only the clip moves it. Before
 * this, it locked the keyboard for the whole run, and holding W in the PIE window did nothing.
 *
 * pie(send_key) sends W through Slate as the player's Slate user, the path a real key press takes, so the replay
 * input lock sees it as the person's. render: the key needs the PIE viewport's Slate widget to take focus.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";
import { setupProbeArena, teardownProbeArena, type ProbeActions } from "./clip-fixture.js";

const DIR = "/Game/MCPTest/HubPersonInput";

type Json = Record<string, unknown>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;
const sleep = (ms: number) => new Promise((resolve) => setTimeout(resolve, ms));

let bridge: EditorBridge;
let ia: ProbeActions;

async function call(method: string, params: Json = {}): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function pieRunning(): Promise<boolean> {
  return body(await callBridge(bridge, "pie_control", { pieAction: "status" })).isPlaying === true;
}

async function stopPie(): Promise<void> {
  if (await pieRunning()) {
    await callBridge(bridge, "pie_control", { pieAction: "stop" });
    for (let i = 0; i < 60 && (await pieRunning()); i++) await sleep(500);
  }
}

async function until(runId: string, states: string[], polls = 600): Promise<Json> {
  let run: Json = {};
  for (let i = 0; i < polls; i++) {
    run = await call("pie_arrangement_status", { runId });
    if (states.includes(String(run.state))) break;
    await sleep(100);
  }
  return run;
}

async function pawnAt(): Promise<{ x: number; y: number }> {
  const p = (await call("get_pie_pawn", {})).location as { x: number; y: number };
  return { x: Number(p.x), y: Number(p.y) };
}

/** Holds W for a second as the person would, and answers how far the pawn went on the ground plane. */
async function holdW(): Promise<number> {
  const before = await pawnAt();
  const down = await call("pie_send_key", { key: "W", event: "down" });
  await sleep(1000);
  const after = await pawnAt();
  await call("pie_send_key", { key: "W", event: "up" });
  expect(down.key).toBe("W");
  return Math.hypot(after.x - before.x, after.y - before.y);
}

// Ten seconds of play, so the run is still going while W is held; the check only keeps it judged.
const ON_FLOOR = { id: "floor", title: "On the floor", at: 0, length: 600, mode: "throughout", expect: { value: "pos_z", op: "gt", target: -100000 } };

function arrangement(instances: Json[]): Json {
  return {
    id: "hub-person-input",
    title: "Person input",
    level: null,
    rate: 60,
    tracks: [{ id: "hero", title: "Hero", performer: { kind: "player", client: 0 }, mute: false, solo: false, instances }],
    checks: [ON_FLOOR],
    regions: [],
  };
}

// A clip that holds the player still for the whole run: its span is the clip's, so the person's keys stay out.
const clips = (): Json => ({
  still: { performer: "player", rate: 60, length: 600, input: [{ action: ia.move, type: "axis2d", notes: [], keys: [{ id: "k1", t: 0, v: [0, 0], interp: "constant" }] }] },
});

beforeAll(async () => {
  bridge = await getBridge();
  await stopPie();
  ia = await setupProbeArena(bridge, DIR, "HubPersonInput", { chaser: false });
}, 240_000);

afterAll(async () => {
  if (!bridge) return;
  try {
    await stopPie();
  } finally {
    await teardownProbeArena(bridge, DIR);
    disconnectBridge();
  }
}, 120_000);

describe("the person's keys during a playtest", () => {
  it("move the player when no clip drives it", async () => {
    const runId = "live-person-free";
    expect((await call("pie_arrangement_play", { runId, arrangement: arrangement([]), clips: {} })).pieStarted).toBe(true);
    const run = await until(runId, ["running", "finished", "stopped", "error"]);
    expect(run.state, JSON.stringify(run)).toBe("running");
    const walked = await holdW();
    await call("pie_arrangement_stop", { runId, reason: "the test held W" });
    expect(walked, "holding W during a playtest with no clip on the player should walk it").toBeGreaterThan(50);
    await stopPie();
  }, 240_000);

  it("stay out while a clip on the player covers the playhead", async () => {
    const runId = "live-person-locked";
    await call("pie_arrangement_play", { runId, arrangement: arrangement([{ id: "i1", clip: "still", at: 0 }]), clips: clips() });
    const run = await until(runId, ["running", "finished", "stopped", "error"]);
    expect(run.state, JSON.stringify(run)).toBe("running");
    const walked = await holdW();
    await call("pie_arrangement_stop", { runId, reason: "the test held W" });
    expect(walked, "the clip holds the player still; the person's W should not reach it").toBeLessThan(10);
    await stopPie();
  }, 240_000);
});
