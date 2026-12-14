/**
 * The execute_python gate has to be passable (#960, #938).
 *
 * Two users reported the same wall independently. The refusal printed
 * `editor(invoke_function)` and then matched what came back against the bare
 * `invoke_function`, so sending back exactly what the tool had just printed did
 * not satisfy it. And because the candidate set is recomputed from the
 * taskSummary on every call, rewording the summary swapped in candidates that
 * had to be justified all over again: one reporter needed five rounds for a
 * single unchanged intent.
 *
 * This gate is the front door to the whole feedback pipeline, so "unusable"
 * means the gaps that Python papers over stop being recorded at all.
 */
import { afterEach, beforeEach, describe, expect, it } from "vitest";
import {
  MIN_REASON_LENGTH,
  evaluateGate,
  gateRefusalMessage,
  isEngineFreePython,

  parseRulings,
  relevantCandidates,
  resetRulings,
  ruledOutKey,
  type GateCandidate,
} from "../../src/tools/editor/python-gate.js";
import { editorTool } from "../../src/tools/editor.js";
import { resetAllWorkarounds, workaroundCount } from "../../src/tools/editor/workaround-tracker.js";
import { PLUGIN_UPGRADE_POINTER } from "../../src/bridge/bridge.js";
import { ALL_TOOLS } from "../../src/tools.js";
import { handlerFailure } from "../../src/flow/handler-outcome.js";
import type { IBridge } from "../../src/bridge/bridge.js";
import type { ToolContext } from "../../src/surface/tool-types.js";

const CANDIDATES: GateCandidate[] = [
  { tool: "editor", action: "invoke_function", description: "Call a UFUNCTION", score: 9 },
  { tool: "asset", action: "set_property", description: "Set a property", score: 6 },
];

const REASON = "the function is on a component this call cannot reach";

/** A script that reaches the editor, so the gate applies to it (#2096). */
const UNREAL_CODE = "import unreal\nprint(1)";

beforeEach(() => {
  resetRulings();
  resetAllWorkarounds();
});
afterEach(() => {
  resetRulings();
  resetAllWorkarounds();
});

describe("ruledOutKey spellings (#938)", () => {
  it("reduces every spelling of an action reference to the bare name", () => {
    for (const spelling of [
      "invoke_function",
      "  invoke_function  ",
      "INVOKE_FUNCTION",
      "editor(invoke_function)",
      "editor( invoke_function )",
      "editor.invoke_function",
      "editor:invoke_function",
      "editor/invoke_function",
    ]) {
      expect(ruledOutKey(spelling), spelling).toBe("invoke_function");
    }
  });

  it("keeps distinct actions distinct", () => {
    expect(ruledOutKey("editor(execute_command)")).toBe("execute_command");
    expect(ruledOutKey("editor")).toBe("editor");
    expect(ruledOutKey("")).toBe("");
    expect(ruledOutKey(undefined)).toBe("");
  });
});

describe("parseRulings", () => {
  it("accepts a well-formed ruling under any spelling", () => {
    const { accepted, rejected } = parseRulings([
      { action: "editor(invoke_function)", reason: REASON },
      { action: "set_property", reason: REASON },
    ]);
    expect([...accepted.keys()].sort()).toEqual(["invoke_function", "set_property"]);
    expect(rejected).toEqual([]);
  });

  it("reports a too-short reason instead of dropping it in silence", () => {
    const { accepted, rejected } = parseRulings([{ action: "invoke_function", reason: "no" }]);
    expect(accepted.size).toBe(0);
    expect(rejected).toHaveLength(1);
    expect(rejected[0].entry).toBe("invoke_function");
    expect(rejected[0].why).toContain(String(MIN_REASON_LENGTH));
  });

  it("reports a bare string entry, which carries no reason", () => {
    const { accepted, rejected } = parseRulings(["editor(invoke_function)"]);
    expect(accepted.size).toBe(0);
    expect(rejected[0].why).toContain("no reason given");
  });

  it("tolerates a non-array ruledOut", () => {
    expect(parseRulings(undefined).accepted.size).toBe(0);
    expect(parseRulings("nope").accepted.size).toBe(0);
  });
});

describe("evaluateGate (#960)", () => {
  it("is satisfied by exactly the strings the refusal printed", () => {
    const first = evaluateGate(CANDIDATES, undefined);
    expect(first.unresolved).toHaveLength(2);

    // Feed the printed array straight back, filling in real reasons.
    const answer = first.ruledOutTemplate.map((entry) => ({ action: entry.action, reason: REASON }));
    expect(answer.map((a) => a.action)).toEqual(["editor(invoke_function)", "asset(set_property)"]);

    const second = evaluateGate(CANDIDATES, answer);
    expect(second.unresolved).toEqual([]);
  });

  it("remembers rulings so a reworded summary does not restart the round trip", () => {
    const ctx = { session: { key: "c:/proj/alpha" } };
    evaluateGate(CANDIDATES, [{ action: "editor(invoke_function)", reason: REASON }], ctx);

    // A reword pulls in a candidate that was not in the first search. Only the
    // new one is still outstanding; the earlier justification still counts.
    const reworded: GateCandidate[] = [
      CANDIDATES[0],
      { tool: "level", action: "spawn_actor", description: "Spawn", score: 5 },
    ];
    const verdict = evaluateGate(reworded, undefined, ctx);
    expect(verdict.unresolved.map((c) => c.action)).toEqual(["spawn_actor"]);
    expect(verdict.satisfied).toEqual(["editor(invoke_function)"]);
  });

  it("converges: each round only ever adds the genuinely new candidate", () => {
    const ctx = { session: { key: "c:/proj/converge" } };
    let pool: GateCandidate[] = [];
    let rounds = 0;
    for (const extra of ["a_one", "a_two", "a_three"]) {
      pool = [...pool, { tool: "editor", action: extra, score: 5 }];
      const verdict = evaluateGate(pool, undefined, ctx);
      expect(verdict.unresolved.map((c) => c.action)).toEqual([extra]);
      evaluateGate(
        pool,
        verdict.ruledOutTemplate.map((e) => ({ action: e.action, reason: REASON })),
        ctx,
      );
      rounds++;
    }
    expect(rounds).toBe(3);
    expect(evaluateGate(pool, undefined, ctx).unresolved).toEqual([]);
  });

  it("keeps one editor's rulings out of another's gate", () => {
    const a = { session: { key: "c:/proj/alpha" } };
    const b = { session: { key: "c:/proj/beta" } };
    evaluateGate(CANDIDATES, [{ action: "invoke_function", reason: REASON }], a);
    expect(evaluateGate(CANDIDATES, undefined, a).unresolved.map((c) => c.action)).toEqual(["set_property"]);
    expect(evaluateGate(CANDIDATES, undefined, b).unresolved).toHaveLength(2);
  });
});

describe("gateRefusalMessage", () => {
  it("states the accepted spellings and shows the array to send", () => {
    const verdict = evaluateGate(CANDIDATES, undefined);
    const message = gateRefusalMessage("read a component property", CANDIDATES, verdict);
    expect(message).toContain("editor(invoke_function)");
    expect(message).toContain("editor.invoke_function");
    expect(message).toContain('"ruledOut"');
    expect(message).toContain(String(MIN_REASON_LENGTH));
  });

  it("names the entries that did not count", () => {
    const verdict = evaluateGate(CANDIDATES, [{ action: "invoke_function", reason: "no" }]);
    const message = gateRefusalMessage("read a component property", CANDIDATES, verdict);
    expect(message).toContain("did not count");
    expect(message).toContain("invoke_function");
  });
});

describe("candidates the running plugin does not register (#1167)", () => {
  const absent = (c: GateCandidate) => c.action === "invoke_function";

  it("does not require a ruling for them", () => {
    const verdict = evaluateGate(CANDIDATES, undefined, { session: { key: "c:/proj/absent" } }, absent);
    expect(verdict.unresolved.map((c) => c.action)).toEqual(["set_property"]);
    expect(verdict.notInPlugin.map((c) => c.action)).toEqual(["invoke_function"]);
    expect(verdict.ruledOutTemplate.map((e) => e.action)).toEqual(["asset(set_property)"]);
  });

  it("lists them apart with the upgrade pointer", () => {
    const verdict = evaluateGate(CANDIDATES, undefined, { session: { key: "c:/proj/absent2" } }, absent);
    const message = gateRefusalMessage("call a function", CANDIDATES, verdict);
    expect(message).toContain("Advertised but not in the running plugin");
    expect(message).toContain("editor(invoke_function)");
    expect(message).toContain(PLUGIN_UPGRADE_POINTER);
    expect(message).toContain("Still need a reason for: asset(set_property).");
  });

  it("passes the gate when every candidate is absent", () => {
    const verdict = evaluateGate(CANDIDATES, undefined, { session: { key: "c:/proj/absent3" } }, () => true);
    expect(verdict.unresolved).toEqual([]);
  });
});

describe("relevantCandidates: the gate asks only about candidates that bear on the summary", () => {
  const TOOLS = ["pcg", "audio", "blueprint", "gameplay", "level", "editor"];
  const pcgRead: GateCandidate = { tool: "pcg", action: "read_graph", description: "Read graph structure", score: 17 };
  const metasoundPins: GateCandidate = { tool: "audio", action: "metasound_list_node_pins", description: "List a MetaSound node's pins", score: 15 };
  const bpSignature: GateCandidate = { tool: "blueprint", action: "read_function_signature", description: "Pins of a function", score: 12 };
  const levelPcg: GateCandidate = { tool: "level", action: "set_spline_points", description: "Spline points a PCG graph reads", score: 10 };

  it("drops another subsystem's actions when the summary names one", () => {
    const kept = relevantCandidates([pcgRead, metasoundPins, bpSignature], "Read PCG node pin labels", TOOLS);
    expect(kept.map((c) => c.action)).toEqual(["read_graph"]);
  });

  it("keeps a candidate from another tool whose own text names the subsystem", () => {
    const kept = relevantCandidates([pcgRead, levelPcg, metasoundPins], "PCG spline input labels", TOOLS);
    expect(kept.map((c) => c.action)).toEqual(["read_graph", "set_spline_points"]);
  });

  it("reads a subsystem's other names (metasound is audio)", () => {
    const kept = relevantCandidates([pcgRead, metasoundPins], "list metasound node pins", TOOLS);
    expect(kept.map((c) => c.action)).toEqual(["metasound_list_node_pins"]);
  });

  it("does not narrow by a generic tool word, but drops a candidate under half the best score", () => {
    const weak: GateCandidate = { tool: "editor", action: "get_selection", description: "Selected actors", score: 5 };
    const kept = relevantCandidates([pcgRead, metasoundPins, weak], "read the level pins", TOOLS);
    expect(kept.map((c) => c.action)).toEqual(["read_graph", "metasound_list_node_pins"]);
  });
});

describe("editor.execute_python end to end", () => {
  const calls: Array<{ method: string; params?: Record<string, unknown> }> = [];
  const bridge = {
    isConnected: true,
    call: async (method: string, params?: Record<string, unknown>) => {
      calls.push({ method, params });
      return { success: true };
    },
    connect: async () => undefined,
    retargetProject: () => ({ projectPath: null, port: 0, portSource: "default", verified: false }),
    getTarget: () => ({ projectPath: null, port: 0, portSource: "default", verified: false }),
  } as unknown as IBridge;

  const ctx = {
    bridge,
    project: {} as ToolContext["project"],
    session: { key: "c:/proj/e2e" },
    getToolGraph: () => ALL_TOOLS,
  } as unknown as ToolContext;

  const run = (params: Record<string, unknown>): Promise<Record<string, unknown>> =>
    editorTool.actions.execute_python.handler!(ctx, params) as Promise<Record<string, unknown>>;

  beforeEach(() => {
    calls.length = 0;
  });

  it("accepts the strings it printed, on the very next call", async () => {
    const summary = "invoke a ufunction on an actor component";
    const blocked = await run({ code: UNREAL_CODE, taskSummary: summary });
    expect(blocked.blocked).toBe(true);

    // The exact array the refusal handed over, with real reasons filled in.
    const template = (blocked.sendThisBack as { ruledOut: Array<{ action: string }> }).ruledOut;
    expect(template.length).toBeGreaterThan(0);
    const answer = template.map((entry) => ({ action: entry.action, reason: REASON }));

    const passed = await run({ code: UNREAL_CODE, taskSummary: summary, ruledOut: answer });
    expect(passed.blocked).toBeUndefined();
    expect(calls.map((c) => c.method)).toContain("execute_python");
  });

  it("also accepts the bare spelling the refusal used to demand", async () => {
    const summary = "invoke a ufunction on an actor component";
    const blocked = await run({ code: UNREAL_CODE, taskSummary: summary });
    const bare = (blocked.needReasonFor as string[]).map((qualified) => ({
      action: ruledOutKey(qualified),
      reason: REASON,
    }));
    const passed = await run({ code: UNREAL_CODE, taskSummary: summary, ruledOut: bare });
    expect(passed.blocked).toBeUndefined();
  });

  it("does not re-ask for a candidate already justified under a different summary", async () => {
    const blocked = await run({ code: UNREAL_CODE, taskSummary: "invoke a ufunction on an actor component" });
    const answer = (blocked.sendThisBack as { ruledOut: Array<{ action: string }> }).ruledOut
      .map((entry) => ({ action: entry.action, reason: REASON }));
    await run({ code: UNREAL_CODE, taskSummary: "invoke a ufunction on an actor component", ruledOut: answer });

    // Same intent, different words. Anything still outstanding must be a
    // candidate the first search never returned.
    const reworded = await run({ code: UNREAL_CODE, taskSummary: "call a ufunction on an actor component" });
    if (reworded.blocked) {
      const outstanding = (reworded.needReasonFor as string[]).map(ruledOutKey);
      const alreadyDone = new Set(
        (blocked.needReasonFor as string[]).map(ruledOutKey),
      );
      for (const action of outstanding) expect(alreadyDone.has(action)).toBe(false);
    }
  });

  it("excludes candidates whose bridge method the running plugin lacks (#1167)", async () => {
    const summary = "invoke a ufunction on an actor component";
    const first = await run({ code: UNREAL_CODE, taskSummary: summary });
    const candidates = (first.candidates as GateCandidate[]).map((c) => `${c.tool}(${c.action})`);
    expect(candidates.length).toBeGreaterThan(0);
    resetRulings();

    // A plugin that registers every advertised method except the first
    // bridge-backed candidate's.
    const graph = ALL_TOOLS;
    const methodOf = (qualified: string): string | undefined => {
      const [tool, action] = qualified.replace(")", "").split("(");
      const spec = graph.find((t) => t.name === tool)?.actions[action];
      return spec?.kind === "bridge" ? spec.bridge : undefined;
    };
    const target = candidates.find((c) => methodOf(c));
    expect(target).toBeDefined();
    const dropped = methodOf(target!)!;
    const registered = graph
      .flatMap((t) => Object.values(t.actions))
      .flatMap((spec) => (spec.kind === "bridge" ? [spec.bridge] : []))
      .filter((m) => m !== dropped);
    const lagging = {
      ...ctx,
      bridge: { ...bridge, capabilities: { protocolVersion: 2, legacy: false, actions: registered } },
      getToolGraph: () => graph,
    } as unknown as ToolContext;

    const result = (await editorTool.actions.execute_python.handler!(lagging, {
      code: UNREAL_CODE,
      taskSummary: summary,
    })) as Record<string, unknown>;
    if (result.blocked) {
      expect(result.needReasonFor as string[]).not.toContain(target);
      expect(result.notInRunningPlugin as string[]).toContain(target);
      expect(result.upgrade).toBe(PLUGIN_UPGRADE_POINTER);
    } else {
      // The absent method was the only candidate, so nothing was owed.
      expect(candidates).toEqual([target]);
    }
  });

  it("asks a PCG pin lookup about PCG actions only, not MetaSound or Blueprint ones", async () => {
    const blocked = await run({ code: UNREAL_CODE, taskSummary: "Read PCG node input and output pin labels for a graph" });
    expect(blocked.blocked).toBe(true);
    const candidates = blocked.candidates as GateCandidate[];
    expect(candidates.length).toBeGreaterThan(0);
    for (const c of candidates) {
      expect(c.tool === "pcg" || `${c.action} ${c.description}`.toLowerCase().includes("pcg")).toBe(true);
    }
    expect(candidates.some((c) => c.tool === "audio" || c.tool === "blueprint")).toBe(false);
  });

  it("still refuses a call with no taskSummary at all", async () => {
    const refused = await run({ code: UNREAL_CODE });
    expect(refused.blocked).toBe(true);
    expect(refused.reason).toBe("missing_task_summary");
    expect(calls).toEqual([]);
  });

  it("reports every refusal as success:false, so a task or flow step fails (#1269)", async () => {
    const missing = await run({ code: UNREAL_CODE });
    expect(missing.success).toBe(false);
    expect(handlerFailure(missing)).toMatch(/taskSummary/);

    resetRulings();
    const gated = await run({ code: UNREAL_CODE, taskSummary: "invoke a ufunction on an actor component" });
    expect(gated.blocked).toBe(true);
    expect(gated.success).toBe(false);
    expect(handlerFailure(gated)).toBeTruthy();
    expect(calls).toEqual([]);
  });

  it("runs a script that cannot reach the editor without asking for rulings (#2096)", async () => {
    const summary = "invoke a ufunction on an actor component";
    const code = "import math\nprint(f'Distance from A to B: {math.dist((0, 0), (3, 4)):.1f}')";
    const result = await run({ code, taskSummary: summary });
    expect(result.blocked).toBeUndefined();
    expect(result.gate).toBe("engine_free");
    expect(calls.map((c) => c.method)).toEqual(["execute_python"]);
    expect(calls[0].params?.code).toBe(code);
  });

  it("runs an engine-free shared-scope script without the gate and logs no workaround", async () => {
    const code = "total = sum(range(10))\nprint(total)";
    const result = await run({ code, taskSummary: "invoke a ufunction on an actor component", scope: "shared", resultVariable: "total" });
    expect(result.blocked).toBeUndefined();
    expect(result.gate).toBe("engine_free");
    expect(calls.map((c) => c.method)).toEqual(["execute_python"]);
    expect(calls[0].params?.scope).toBe("shared");
    expect(workaroundCount(ctx)).toBe(0);
  });

  it("gates a shared-scope script that reads a name an earlier call left behind", async () => {
    // `actor` is not bound here: it is whatever an earlier shared call stored, possibly an editor object.
    const code = "print(actor.get_name())";
    const result = await run({ code, taskSummary: "invoke a ufunction on an actor component", scope: "shared" });
    expect(result.blocked).toBe(true);
    expect(result.reason).toBe("candidates_not_ruled_out");
    expect(result.gate).not.toBe("engine_free");
    expect(calls).toEqual([]);
  });

  it("gates a script whose resultVariable is a name it does not bind", async () => {
    const result = await run({ code: "x = 1 + 1", taskSummary: "invoke a ufunction on an actor component", scope: "shared", resultVariable: "actor" });
    expect(result.blocked).toBe(true);
    expect(calls).toEqual([]);
  });
});

describe("isEngineFreePython (#2096)", () => {
  it("accepts arithmetic and engine-free standard library imports", () => {
    expect(isEngineFreePython("print(9 * 2 + 5 * 4)")).toBe(true);
    expect(isEngineFreePython("import math, json\nfrom collections import Counter\nprint(math.pi)")).toBe(true);
  });

  it("refuses anything that names unreal or can load a module by name", () => {
    for (const code of [
      "import unreal\nprint(1)",
      "x = unreal.EditorLevelLibrary",
      "import os",
      "from pathlib import Path",
      "m = __import__('un' + 'real')",
      "import importlib",
      "exec('import unreal')",
      "if True: import os",
      "",
    ]) {
      expect(isEngineFreePython(code), code).toBe(false);
    }
  });

  it("accepts a script that reads only the names it binds itself", () => {
    for (const code of [
      "total = sum(range(10))\nprint(total)",
      "a, (b, c) = 1, (2, 3)\nprint(a + b + c)",
      "def area(w, h=2, *rest, **kw):\n    return w * h\nprint(area(3))",
      "squares = [n * n for n in range(5) if n % 2]\nprint(squares)",
      "from collections import Counter as C\nprint(C('abc'))",
      "import math\nr = 2  # radius\nprint(f'{math.pi * r ** 2:.2f} {r!r} {{x}}')",
      "s = 'leftover'\nprint(s)",
      "try:\n    v = 1 / 0\nexcept ZeroDivisionError as err:\n    print(err)",
      "if (n := 5) > 3: print(n)",
    ]) {
      expect(isEngineFreePython(code), code).toBe(true);
    }
    expect(isEngineFreePython("x = 1 + 1", "x")).toBe(true);
  });

  it("refuses a script that reads a name an earlier call may have left", () => {
    for (const code of [
      "print(actor)",
      "print(actor.get_name())",
      "print(f'{actor}')",
      "total += 1",
      "items[0] = 1",
      "for x in leftover: print(x)",
      "obj.label = 'a'",
      "print(vars())",
      "del actor",
    ]) {
      expect(isEngineFreePython(code), code).toBe(false);
    }
    expect(isEngineFreePython("x = 1 + 1", "actor")).toBe(false);
  });
});
