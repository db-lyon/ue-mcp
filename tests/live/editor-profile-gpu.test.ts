// @live-editor render
/**
 * editor(profile_gpu) (#2224): one frame's GPU passes as a tree, from UE 5.9's
 * GPU profiler capture callback. A rendering editor draws frames, so the
 * profile has at least one queue whose passes carry time; maxDepth trims it.
 * The tree building itself is covered against a fixture by the
 * UE.MCP.Editor.ProfileGpu automation test.
 */
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { callBridge, disconnectBridge, getBridge, type TestResult } from "../setup.js";
import type { EditorBridge } from "../../src/bridge/bridge.js";

type Json = Record<string, any>;
const body = (r: TestResult): Json => (r.result && typeof r.result === "object" ? (r.result as Json) : {});

let bridge: EditorBridge;
let engineMinor = 0;

function depth(node: Json): number {
  const children = (node.children ?? []) as Json[];
  return children.length === 0 ? 0 : 1 + Math.max(...children.map(depth));
}

beforeAll(async () => {
  bridge = await getBridge();
  const caps = body(await callBridge(bridge, "get_bridge_capabilities", {}));
  const m = String(caps.engineVersion).match(/^5\.(\d+)/);
  engineMinor = m ? Number(m[1]) : 0;
}, 60_000);

afterAll(() => disconnectBridge());

describe("profile_gpu", () => {
  it("returns the frame's passes as a tree with exclusive times and a ranking", async () => {
    const r = await callBridge(bridge, "profile_gpu", { minInclusiveMs: 0, timeoutSeconds: 30 });
    if (engineMinor > 0 && engineMinor < 9) {
      expect(r.ok && body(r).success !== false).toBe(false);
      expect(String(r.error ?? body(r).error)).toContain("5.9");
      return;
    }
    expect(r.ok && body(r).success !== false, `profile_gpu: ${r.error ?? JSON.stringify(r.result)}`).toBe(true);
    const out = body(r);
    expect(out.queues.length).toBeGreaterThan(0);
    expect(out.passCount).toBeGreaterThan(out.queues.length);
    expect(out.gpuFrameMs).toBeGreaterThan(0);
    const graphics = out.queues[0] as Json;
    expect(typeof graphics.queue).toBe("string");
    expect(graphics.children.length).toBeGreaterThan(0);
    for (const child of graphics.children as Json[]) {
      expect(child.exclusiveMs).toBeLessThanOrEqual(child.inclusiveMs + 1e-9);
    }
    expect(out.topPasses.length).toBeGreaterThan(0);
    const ranked = (out.topPasses as Json[]).map((p) => p.exclusiveMs as number);
    expect([...ranked].sort((a, b) => b - a)).toEqual(ranked);

    const shallow = body(await callBridge(bridge, "profile_gpu", { minInclusiveMs: 0, maxDepth: 1, timeoutSeconds: 30 }));
    expect(shallow.success).not.toBe(false);
    for (const queue of shallow.queues as Json[]) expect(depth(queue)).toBeLessThanOrEqual(1);
  }, 120_000);
});
