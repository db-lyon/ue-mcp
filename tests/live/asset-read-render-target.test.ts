// @live-editor render
/**
 * read_render_target (#1896): a float render target cleared to signed values
 * through KismetRenderingLibrary, read back as per-channel stats and points.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, TEST_PREFIX, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

const DIR = `${TEST_PREFIX}/ReadRenderTarget`;
const RT = `${DIR}/RT_ReadBack`;

type Json = Record<string, any>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});
const succeeded = (r: TestResult): boolean => r.ok && body(r).success !== false;

let bridge: EditorBridge;

async function call(method: string, params: Json = {}): Promise<Json> {
  const r = await callBridge(bridge, method, params);
  expect(succeeded(r), `${method}: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
  return body(r);
}

beforeAll(async () => {
  bridge = await getBridge();
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  await call("create_render_target_2d", { name: "RT_ReadBack", packagePath: DIR, width: 16, height: 8, format: "RGBA16F" });
}, 60_000);

afterAll(async () => {
  if (!bridge) return;
  await callBridge(bridge, "delete_folder", { path: DIR, force: true });
  disconnectBridge();
}, 60_000);

describe("read_render_target", () => {
  it("reads signed float pixels with stats, a region and points, and refuses bad channels", async () => {
    await call("invoke_static_function", {
      className: "KismetRenderingLibrary",
      functionName: "ClearRenderTarget2D",
      world: "editor",
      args: { TextureRenderTarget: RT, ClearColor: { R: -0.5, G: 2, B: 0, A: 1 } },
    });

    const read = await call("read_render_target", { assetPath: RT, points: [{ x: 3, y: 2 }] });
    expect(read.width).toBe(16);
    expect(read.height).toBe(8);
    expect(read.format).toBe("RGBA16F");
    expect(read.pixelsRead).toBe(true);
    expect(read.sampleCount).toBe(128);
    expect(read.channels.r.min).toBeCloseTo(-0.5, 2);
    expect(read.channels.r.max).toBeCloseTo(-0.5, 2);
    expect(read.channels.r.negativeCount).toBe(128);
    expect(read.channels.g.mean).toBeCloseTo(2, 2);
    expect(read.channels.b.nonZeroCount).toBe(0);
    expect(read.points[0].r).toBeCloseTo(-0.5, 2);
    expect(read.points[0].g).toBeCloseTo(2, 2);

    const region = await call("read_render_target", { assetPath: RT, rgbaChannels: "g", region: { x: 4, y: 2, width: 4, height: 4 }, stride: 2 });
    expect(region.region).toEqual({ x: 4, y: 2, width: 4, height: 4 });
    expect(region.sampleCount).toBe(4);
    expect(Object.keys(region.channels)).toEqual(["g"]);

    const outside = await callBridge(bridge, "read_render_target", { assetPath: RT, region: { x: 12, y: 0, width: 8, height: 2 } });
    expect(succeeded(outside)).toBe(false);
    const badChannels = await callBridge(bridge, "read_render_target", { assetPath: RT, rgbaChannels: "xyz" });
    expect(succeeded(badChannels)).toBe(false);
  }, 60_000);
});
