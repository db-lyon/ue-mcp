/**
 * The workaround log is partitioned per editor (#817, plan item 6.4).
 *
 * Two properties are load-bearing, and both are privacy properties rather than
 * correctness ones: a submit from one editor must not carry another editor's
 * Python source into a public issue, and a submit from one editor must not
 * truncate another editor's log on its way out. Both were broken while the
 * stack was a single module-level array.
 */
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import * as path from "node:path";
import type { ToolContext } from "../../src/surface/tool-types.js";
import type { ElicitFn } from "../../src/core/elicit.js";
import {
  pushWorkaround,
  getWorkarounds,
  clearWorkarounds,
  workaroundCount,
  resetAllWorkarounds,
  dropHolderWorkarounds,
  MAX_WORKAROUNDS_PER_EDITOR,
} from "../../src/tools/editor/workaround-tracker.js";
import { SessionRegistry } from "../../src/sessions/session.js";
import { ProjectFixture } from "../helpers/project-fixture.js";

const mockSubmitFeedback = vi.fn();
vi.mock("../../src/feedback/github-app.js", () => ({
  submitFeedback: (...args: unknown[]) => mockSubmitFeedback(...args),
}));

const mockReadUserAuth = vi.fn();
vi.mock("../../src/github/auth.js", () => ({
  readUserAuth: () => mockReadUserAuth(),
}));

const { feedbackTool } = await import("../../src/tools/feedback.js");

let root: string;
let fixture: ProjectFixture;

beforeEach(() => {
  fixture = new ProjectFixture("ue-mcp-workaround-");
  root = fixture.root;
  resetAllWorkarounds();
  process.env.UE_MCP_FEEDBACK_ROUTING = "off";
  // Redirect ~/.ue-mcp/state.json into the same temp root. resolveFeedbackMode
  // falls back to the user-scoped preference when no env override is set, so
  // without this the submit path reads the developer's real feedback mode and
  // a machine set to auto-approve bypasses the elicitation this asserts on.
  process.env.UE_MCP_USER_STATE = path.join(root, "state.json");
  mockSubmitFeedback.mockReset();
  mockReadUserAuth.mockReset();
  mockReadUserAuth.mockResolvedValue({
    token: "ghu_abc",
    login: "tester",
    authorized_at: "2026-05-20T00:00:00Z",
  });
});

afterEach(() => {
  fixture.cleanup();
  resetAllWorkarounds();
  delete process.env.UE_MCP_FEEDBACK_ROUTING;
  delete process.env.UE_MCP_USER_STATE;
});

describe("workaround tracker partitioning", () => {
  it("keeps each session's entries to itself", () => {
    const a = { session: { key: "c:/proj/alpha" } };
    const b = { session: { key: "c:/proj/beta" } };

    pushWorkaround({ code: "alpha_only()", timestamp: "t1" }, a);
    pushWorkaround({ code: "beta_only()", timestamp: "t2" }, b);
    pushWorkaround({ code: "beta_again()", timestamp: "t3" }, b);

    expect(workaroundCount(a)).toBe(1);
    expect(workaroundCount(b)).toBe(2);
    expect(getWorkarounds(a).map((w) => w.code)).toEqual(["alpha_only()"]);
  });

  it("clears only the session that submitted", () => {
    const a = { session: { key: "c:/proj/alpha" } };
    const b = { session: { key: "c:/proj/beta" } };
    pushWorkaround({ code: "alpha_only()", timestamp: "t1" }, a);
    pushWorkaround({ code: "beta_only()", timestamp: "t2" }, b);

    clearWorkarounds(a);

    expect(workaroundCount(a)).toBe(0);
    expect(workaroundCount(b)).toBe(1);
  });

  it("routes a context with no session to the same partition as a bare call", () => {
    pushWorkaround({ code: "bare()", timestamp: "t1" });
    expect(workaroundCount({})).toBe(1);
    expect(getWorkarounds().map((w) => w.code)).toEqual(["bare()"]);
  });
});

describe("workaround tracker scoping per MCP session (#1997)", () => {
  const editor = { key: "c:/proj/shared" };
  const mine = { session: editor, leaseHolder: { id: "mcp-a" } };
  const theirs = { session: editor, leaseHolder: { id: "mcp-b" } };

  it("shows each MCP session only its own calls on a shared editor", () => {
    pushWorkaround({ code: "mine()", timestamp: "t1" }, mine);
    pushWorkaround({ code: "theirs()", timestamp: "t2" }, theirs);

    expect(getWorkarounds(mine).map((w) => w.code)).toEqual(["mine()"]);
    expect(getWorkarounds(theirs).map((w) => w.code)).toEqual(["theirs()"]);
    // A flow run or direct caller has no holder and sees neither.
    expect(workaroundCount({ session: editor })).toBe(0);
  });

  it("clears only the caller's calls", () => {
    pushWorkaround({ code: "mine()", timestamp: "t1" }, mine);
    pushWorkaround({ code: "theirs()", timestamp: "t2" }, theirs);
    clearWorkarounds(mine);
    expect(workaroundCount(mine)).toBe(0);
    expect(workaroundCount(theirs)).toBe(1);
  });

  it("drops a closed session's calls on every editor", () => {
    pushWorkaround({ code: "mine()", timestamp: "t1" }, mine);
    pushWorkaround({ code: "elsewhere()", timestamp: "t2" }, { session: { key: "c:/proj/other" }, leaseHolder: { id: "mcp-a" } });
    pushWorkaround({ code: "theirs()", timestamp: "t3" }, theirs);
    dropHolderWorkarounds("mcp-a");
    expect(workaroundCount(mine)).toBe(0);
    expect(workaroundCount({ session: { key: "c:/proj/other" }, leaseHolder: { id: "mcp-a" } })).toBe(0);
    expect(workaroundCount(theirs)).toBe(1);
  });

  it("keeps at most the newest entries per editor", () => {
    for (let i = 0; i < MAX_WORKAROUNDS_PER_EDITOR + 5; i++) {
      pushWorkaround({ code: `c${i}()`, timestamp: `t${i}` }, mine);
    }
    const kept = getWorkarounds(mine);
    expect(kept).toHaveLength(MAX_WORKAROUNDS_PER_EDITOR);
    expect(kept[0].code).toBe("c5()");
  });
});

describe("feedback(submit) and another session's calls (#1997)", () => {
  const title = "blueprint.set_class_default does not save the asset it edits";
  const summary =
    "blueprint.set_class_default marks the asset dirty but never saves it, so every call needs an execute_python flush afterwards to persist.";

  function ctxFor(holder: string, elicit: ElicitFn): ToolContext {
    const sessions = new SessionRegistry();
    const s = sessions.register({ projectPath: fixture.makeProject("Shared") });
    return { bridge: {} as never, project: s.project, session: s, sessions, elicit, leaseHolder: { id: holder, label: holder } };
  }

  it("bundles only the reporting session's calls", async () => {
    let prompted = "";
    const elicit: ElicitFn = async (p) => {
      prompted = p.message;
      return { action: "decline" };
    };
    const ctx = ctxFor("mcp-a", elicit);
    pushWorkaround({ code: "unreal.my_call()", timestamp: "t1" }, ctx);
    pushWorkaround({ code: "unreal.other_agent_call('/Game/Secret/Asset')", timestamp: "t2" }, { ...ctx, leaseHolder: { id: "mcp-b", label: "b" } });

    await feedbackTool.actions.submit.handler!(ctx, { action: "submit", title, summary });

    expect(prompted).toContain("unreal.my_call()");
    expect(prompted).not.toContain("other_agent_call");
    expect(prompted).not.toContain("/Game/Secret/Asset");
  });

  it("leaves the log out with includeWorkarounds none", async () => {
    let prompted = "";
    const elicit: ElicitFn = async (p) => {
      prompted = p.message;
      return { action: "decline" };
    };
    const ctx = ctxFor("mcp-a", elicit);
    pushWorkaround({ code: "unreal.my_call()", timestamp: "t1" }, ctx);

    await feedbackTool.actions.submit.handler!(ctx, { action: "submit", title, summary, includeWorkarounds: "none" });

    expect(prompted).not.toContain("Session Workaround Log");
    expect(prompted).not.toContain("unreal.my_call()");
  });

  it("empties the log once a report carrying it is saved", async () => {
    process.env.UE_MCP_PENDING_DIR = path.join(root, "pending");
    process.env.UE_MCP_ELICIT_MIN_HUMAN_MS = "1000";
    try {
      // An instant decline is a client that never rendered the form: the report is saved.
      const ctx = ctxFor("mcp-a", async () => ({ action: "decline" }));
      pushWorkaround({ code: "unreal.my_call()", timestamp: "t1" }, ctx);
      pushWorkaround({ code: "unreal.their_call()", timestamp: "t2" }, { ...ctx, leaseHolder: { id: "mcp-b", label: "b" } });

      const r = (await feedbackTool.actions.submit.handler!(ctx, { action: "submit", title, summary })) as { result?: { code?: string } };
      expect(r.result?.code).toBe("form_not_presented");
      expect(workaroundCount(ctx)).toBe(0);
      expect(workaroundCount({ ...ctx, leaseHolder: { id: "mcp-b" } })).toBe(1);
    } finally {
      delete process.env.UE_MCP_PENDING_DIR;
      delete process.env.UE_MCP_ELICIT_MIN_HUMAN_MS;
    }
  });
});

describe("feedback(submit) payload isolation", () => {
  it("bundles only the submitting editor's workarounds and scrubs the other's identifiers", async () => {
    const alpha = fixture.makeProject("Alpha");
    const beta = fixture.makeProject("BetaProjectName");
    const sessions = new SessionRegistry();
    const sa = sessions.register({ projectPath: alpha });
    const sb = sessions.register({ projectPath: beta });

    pushWorkaround({ code: "unreal.alpha_secret_call()", timestamp: "t1" }, { session: sa });
    pushWorkaround({ code: "unreal.beta_secret_call()", timestamp: "t2" }, { session: sb });

    let prompted = "";
    const elicit: ElicitFn = async (p) => {
      prompted = p.message;
      return { action: "decline" };
    };

    const ctx: ToolContext = {
      bridge: {} as never,
      project: sa.project,
      session: sa,
      sessions,
      elicit,
    };

    await feedbackTool.actions.submit.handler!(ctx, {
      action: "submit",
      title: "blueprint.set_class_default does not save the asset it edits",
      summary:
        "blueprint.set_class_default marks the asset dirty but never saves it, so every call needs an execute_python flush afterwards to persist.",
      pythonWorkaround: "import unreal\nunreal.do_thing()",
    });

    expect(prompted).toContain("unreal.alpha_secret_call()");
    // The other editor's Python never reaches the body that gets posted.
    expect(prompted).not.toContain("unreal.beta_secret_call()");
    // Nor does the other editor's project name or root.
    expect(prompted).not.toContain("BetaProjectName");
    expect(prompted).not.toContain(path.dirname(beta));
  });
});
