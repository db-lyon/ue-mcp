/**
 * The built-in `wait` flow task pauses without a shell process, so a flow that
 * waits between PIE steps does not open a console window per wait (#2231).
 */
import { describe, expect, it } from "vitest";
import { TaskRegistry, type TaskResult } from "@db-lyon/flowkit";
import { registerBuiltinTasks, builtinTaskDefinitions } from "../../src/flow/builtins.js";
import { MAX_WAIT_MS } from "../../src/flow/wait-task.js";

async function runWait(options: Record<string, unknown>, signal?: AbortSignal): Promise<TaskResult> {
  const registry = new TaskRegistry();
  registerBuiltinTasks(registry);
  const task = await registry.create("wait", { registry, ...(signal ? { signal } : {}) } as never, options);
  return task.run();
}

describe("the wait flow task", () => {
  it("is built in and listed in the default config", () => {
    expect(builtinTaskDefinitions().wait).toMatchObject({ class_path: "wait", group: "util" });
  });

  it("pauses for the given milliseconds", async () => {
    const started = Date.now();
    const result = await runWait({ ms: 60 });
    expect(result).toMatchObject({ success: true, data: { waitedMs: 60 } });
    expect(Date.now() - started).toBeGreaterThanOrEqual(50);
  });

  it("refuses a missing, negative or oversized ms", async () => {
    for (const ms of [undefined, -1, MAX_WAIT_MS + 1, "soon"]) {
      expect((await runWait({ ms })).success, String(ms)).toBe(false);
    }
  });

  it("stops at once when the run is cancelled", async () => {
    const controller = new AbortController();
    const pending = runWait({ ms: 60_000 }, controller.signal);
    controller.abort();
    const result = await pending;
    expect(result.success).toBe(false);
    expect(result.error?.message).toMatch(/cancelled/);
  });
});
