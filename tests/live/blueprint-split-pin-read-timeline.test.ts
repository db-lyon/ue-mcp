// @live-editor headless
/**
 * Two Blueprint graph actions read back from the graph they changed:
 * - split_pin splits a struct pin into member pins a wire can reach, and
 *   recombine_pin puts it back, breaking that wire (#1916);
 * - read_timeline returns the settings, tracks and keys add_timeline_track
 *   wrote (#1919).
 * Refs #1916 #1919
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const DIR = "/Game/MCPTest/BlueprintSplitPin";
const SPLIT_BP = `${DIR}/BP_SplitPin`;
const TIMELINE_BP = `${DIR}/BP_ReadTimeline`;
const GRAPH = "EventGraph";
const KML = "/Script/Engine.KismetMathLibrary";

type Json = Record<string, unknown>;
type Row = Record<string, unknown>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;
const guid = (s: unknown): string => String(s ?? "").replace(/[^0-9a-f]/gi, "").toLowerCase();

let bridge: EditorBridge;

async function call(method: string, params: Json): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

async function addNode(path: string, nodeClass: string, nodeParams?: Json): Promise<string> {
  const added = await call("add_node", { assetPath: path, graphName: GRAPH, nodeClass, nodeParams });
  return String(added.nodeId);
}

async function edges(path: string): Promise<Row[]> {
  const read = await call("get_blueprint_connections", { assetPath: path, graphName: GRAPH, kind: "data" });
  return (read.connections as Row[]) ?? [];
}

async function cleanup(): Promise<void> {
  for (const p of [SPLIT_BP, TIMELINE_BP]) await callBridge(bridge, "delete_asset", { assetPath: p, force: true });
}

beforeAll(async () => {
  bridge = await getBridge();
  await cleanup();
  await call("create_blueprint", { assetPath: SPLIT_BP, parentClass: "Actor" });
  await call("create_blueprint", { assetPath: TIMELINE_BP, parentClass: "Actor" });
}, 180_000);

afterAll(async () => {
  if (bridge) {
    await cleanup();
    disconnectBridge();
  }
}, 120_000);

describe("split_pin and recombine_pin (#1916)", () => {
  let vsize = "";
  let random = "";

  beforeAll(async () => {
    vsize = await addNode(SPLIT_BP, "CallFunction", { functionName: "VSize", targetClass: KML });
    random = await addNode(SPLIT_BP, "CallFunction", { functionName: "RandomFloat", targetClass: KML });
  }, 120_000);

  it("splits a vector input into X, Y and Z pins that a float wire connects to", async () => {
    const split = await call("split_pin", { assetPath: SPLIT_BP, graphName: GRAPH, nodeId: vsize, pinName: "A" });
    expect(split.alreadySplit).toBe(false);
    const names = (split.subPins as Row[]).map((p) => String(p.name));
    expect(names).toEqual(["A_X", "A_Y", "A_Z"]);

    await call("connect_pins", { assetPath: SPLIT_BP, graphName: GRAPH, sourceNodeId: random, sourcePin: "ReturnValue", targetNodeId: vsize, targetPin: "A_X" });
    const wired = (await edges(SPLIT_BP)).find((e) => guid(e.toNodeId) === guid(vsize));
    expect(wired?.toPin).toBe("A_X");

    const again = await call("split_pin", { assetPath: SPLIT_BP, graphName: GRAPH, nodeId: vsize, pinName: "A" });
    expect(again.alreadySplit).toBe(true);
  }, 120_000);

  it("recombines through a sub-pin's name, breaking the wire on it", async () => {
    const combined = await call("recombine_pin", { assetPath: SPLIT_BP, graphName: GRAPH, nodeId: vsize, pinName: "A_X" });
    expect(combined.pinName).toBe("A");
    expect(combined.linksBroken).toBe(1);
    expect((await edges(SPLIT_BP)).some((e) => guid(e.toNodeId) === guid(vsize))).toBe(false);

    const again = await call("recombine_pin", { assetPath: SPLIT_BP, graphName: GRAPH, nodeId: vsize, pinName: "A" });
    expect(again.alreadyCombined).toBe(true);
  }, 120_000);

  it("refuses a pin that is not a struct", async () => {
    const r = await callBridge(bridge, "split_pin", { assetPath: SPLIT_BP, graphName: GRAPH, nodeId: random, pinName: "ReturnValue" });
    expect(succeeded(r)).toBe(false);
    expect(JSON.stringify(r.result ?? r.error)).toContain("cannot be split");
  }, 60_000);
});

describe("read_timeline (#1919)", () => {
  const NAME = "DoorTimeline";

  beforeAll(async () => {
    await addNode(TIMELINE_BP, "Timeline", { timelineName: NAME });
    await call("add_timeline_track", {
      assetPath: TIMELINE_BP, timelineName: NAME, trackName: "Alpha", trackType: "float",
      keyframes: [{ time: 0, value: 0 }, { time: 2, value: 5 }],
    });
    await call("add_timeline_track", {
      assetPath: TIMELINE_BP, timelineName: NAME, trackName: "Offset", trackType: "vector",
      keyframes: [{ time: 1, value: { x: 1, y: 2, z: 3 } }],
    });
    await call("add_timeline_track", {
      assetPath: TIMELINE_BP, timelineName: NAME, trackName: "Clack", trackType: "event",
      keyframes: [{ time: 1.5, value: 0 }],
    });
  }, 180_000);

  it("returns the timeline's settings, its tracks and their keys", async () => {
    const read = await call("read_timeline", { assetPath: TIMELINE_BP, timelineName: NAME });
    expect(read.count).toBe(1);
    const t = (read.timelines as Json[])[0];
    expect(t.name).toBe(NAME);
    // Adding tracks does not change the timeline's length; a new timeline is 5 s long.
    expect(Number(t.length)).toBeCloseTo(5, 4);
    expect(typeof t.loop).toBe("boolean");
    expect(typeof t.tickGroup).toBe("string");
    const tracks = t.tracks as Json[];
    expect(tracks.map((x) => `${x.type}:${x.name}`).sort()).toEqual(["event:Clack", "float:Alpha", "vector:Offset"]);

    const alpha = tracks.find((x) => x.name === "Alpha") as Json;
    expect(alpha.external).toBe(false);
    const keys = alpha.keys as Json[];
    expect(keys.map((k) => [Number(k.time), Number(k.value)])).toEqual([[0, 0], [2, 5]]);
    expect(typeof keys[0].interpMode).toBe("string");

    const offset = tracks.find((x) => x.name === "Offset") as Json;
    const channels = offset.channels as Record<string, Json[]>;
    expect(Number(channels.x[0].value)).toBeCloseTo(1, 4);
    expect(Number(channels.y[0].value)).toBeCloseTo(2, 4);
    expect(Number(channels.z[0].value)).toBeCloseTo(3, 4);

    const clack = tracks.find((x) => x.name === "Clack") as Json;
    expect(Number((clack.keys as Json[])[0].time)).toBeCloseTo(1.5, 4);
  }, 60_000);

  it("includeKeys=false gives counts only, and an unknown name lists the timelines", async () => {
    const counts = await call("read_timeline", { assetPath: TIMELINE_BP, includeKeys: false });
    const alpha = ((counts.timelines as Json[])[0].tracks as Json[]).find((x) => x.name === "Alpha") as Json;
    expect(alpha.keyCount).toBe(2);
    expect(alpha.keys).toBeUndefined();

    const r = await callBridge(bridge, "read_timeline", { assetPath: TIMELINE_BP, timelineName: "Nope" });
    expect(succeeded(r)).toBe(false);
    expect(JSON.stringify(r.result ?? r.error)).toContain(NAME);
  }, 60_000);
});
