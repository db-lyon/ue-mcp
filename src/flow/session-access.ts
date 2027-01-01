// @session independent: An MCP session's access mode, carried per call; two clients of one editor hold their own, so it is not per editor.
/**
 * A session's access mode: whether the calls one client sends may change
 * anything (#1484).
 *
 * The mode belongs to the MCP session, not to the editor or the project: two
 * clients on one editor can hold different modes, so it travels with each call
 * in its `CallAsker` rather than living on the shared guard pipeline.
 *
 * It is enforced at two seams, both reading the same effect declarations:
 * dispatch refuses an action whose declared effect is `mutate` or `unknown`
 * before it runs (which covers actions served in this process), and the
 * bridge pipeline runs `readOnlyGuard` ahead of every other guard, which
 * covers a bridge call made from inside a declared read, a flow step or a
 * batch whose arguments decide its effect.
 */
import { McpError, ErrorCode } from "../core/errors.js";
import { describeRoute } from "../contract/daemon.js";
import type { ActionEffect, ToolDef } from "../surface/tool-types.js";
import { bridgeMethodEffect, mayChangeState, taskEffect } from "../surface/action-effects.js";
import { currentCallAsker } from "./call-elicit.js";
import { mutationScope, type BridgeGuard, type CallContext } from "./guard.js";

/** The modes a session can be in. `read-write` is what a session starts in. */
import { readOnlyGuard as accessGuard } from "@db-lyon/flowkit/guard";
export { SESSION_ACCESS_MODES, DEFAULT_SESSION_ACCESS, SessionAccess, parseSessionAccessMode, type SessionAccessMode } from "@db-lyon/flowkit/guard";

/** True when the call in flight was sent by a session in read-only mode. */
export function callIsReadOnly(): boolean {
  return currentCallAsker()?.access?.() === "read-only";
}

/** `blueprint(create)` from `blueprint.create`. */
function label(taskName: string): string {
  const dot = taskName.indexOf(".");
  return dot > 0 ? `${taskName.slice(0, dot)}(${taskName.slice(dot + 1)})` : taskName;
}

function refusal(what: string, effect: ActionEffect): string {
  const why = effect === "unknown"
    ? "its parameters decide what it does, so it counts as a change"
    : "it is declared to change state";
  return `read-only session mode refuses ${what}: ${why}. Reads still run. `
    + `The session's access mode is set through the daemon (${describeRoute("sessions.access", "PUT")}).`;
}

/**
 * The refusal for running `taskName` in read-only mode, or null when it reads.
 *
 * Reads the effect the action declares in `graph`; a name the graph does not
 * carry is `mutate`, so it is refused.
 */
export function readOnlyRefusal(taskName: string, graph?: readonly ToolDef[]): string | null {
  const { effect } = taskEffect(taskName, graph);
  return mayChangeState(effect) ? refusal(label(taskName), effect) : null;
}

/**
 * The bridge half: refuses a bridge call that may change state when the call
 * in flight came from a read-only session. The pipeline runs it first, so no
 * other guard acts (a checkout, say) on a call that is about to be refused.
 */
export const readOnlyGuard: BridgeGuard = accessGuard({
  readOnly: callIsReadOnly,
  mutates: mutationScope,
  deny(cc: CallContext) {
    const subject = currentCallAsker()?.subject;
    const what = subject ? `${label(subject)} (bridge method ${cc.method})` : `bridge method ${cc.method}`;
    const { effect } = bridgeMethodEffect(cc.method, cc.params, cc.session?.toolGraph);
    return new McpError(ErrorCode.WRITE_BLOCKED, refusal(what, effect));
  },
});
