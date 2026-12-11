/**
 * Flat runtime params reach every step of a flow, and each action receives
 * only the ones it takes, so a capture flow run with `filename` no longer
 * stops at a `set_realtime` step that refuses it (#2227).
 */
import { describe, expect, it } from "vitest";
import type { TaskRegistry } from "@db-lyon/flowkit";
import { scopeRuntimeOptions, withScopedRuntimeParams } from "../../src/flow/runtime-params.js";

const capture = { filename: "shot.png", outputPath: "Shots/shot.png", target: "editor" };

describe("flat runtime params", () => {
  it("leave out the runtime keys an action does not take", () => {
    expect(scopeRuntimeOptions("editor.set_realtime", { enabled: true, ...capture }, capture)).toEqual({ enabled: true });
  });

  it("keep a runtime key the action takes", () => {
    expect(scopeRuntimeOptions("editor.set_realtime", { enabled: false }, { enabled: false })).toEqual({ enabled: false });
  });

  it("keep a key the step declares itself, so the action still refuses an author's typo", () => {
    expect(scopeRuntimeOptions("editor.set_realtime", { enabled: true, enabeld: true }, capture)).toEqual({ enabled: true, enabeld: true });
  });

  it("pass everything to a task whose parameters cannot be known", () => {
    const options = { ...capture, x: 1 };
    expect(scopeRuntimeOptions("project.my_custom_task", options, capture)).toBe(options);
  });

  it("are scoped on every task the wrapped registry creates", async () => {
    const seen: Array<Record<string, unknown>> = [];
    const registry = {
      async create(_name: string, _ctx: unknown, options: Record<string, unknown>) {
        seen.push(options);
        return { run: async () => ({ success: true }) };
      },
    } as unknown as TaskRegistry;
    const wrapped = withScopedRuntimeParams(registry, capture);
    await wrapped.create("editor.set_realtime", {} as never, { enabled: true, ...capture });
    expect(seen).toEqual([{ enabled: true }]);
  });
});
