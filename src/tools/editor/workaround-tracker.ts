// @session per-session: The workaround stack is partitioned per session, because it is posted publicly.
/**
 * Tracker for execute_python workaround calls, partitioned per editor session.
 *
 * The contents of this tracker are assembled into feedback(submit) payloads and
 * posted to a public issue tracker, and `clearWorkarounds()` fires on every
 * submit. While the stack was a single module-level array, both of those were
 * cross-project: a submit from one editor would carry another project's Python
 * source into a public issue, and would truncate the other editor's record on
 * the way out. So the stack is keyed by session (#817, plan item 6.4).
 *
 * The key is the session's registry key (its normalized project root). A
 * context with no session resolves to the empty key, which is also the key the
 * project-less default session uses and the one the bare module-level
 * functions read, so a single-editor server and a direct caller land on the
 * same partition they always did. The Python gate's remembered rulings are
 * keyed through workaroundScope too, so all three agree by construction.
 *
 * Within one editor, the daemon serves every MCP session on the machine, so
 * each entry also records which session made the call (its lease holder id).
 * Reads and clears see only the caller's own entries: a report from one agent
 * must not carry another agent's calls and asset names into a public issue,
 * and its submit must not wipe the other agent's record (#1997).
 */
import { DEFAULT_SESSION_KEY } from "../../sessions/session-key.js";
import type { EditorSession } from "../../sessions/session.js";

export interface WorkaroundEntry {
  code: string;
  timestamp: string;
  resultSnippet?: string;
  /** What the caller said they were trying to do (searchable for #704 overlap report). */
  taskSummary?: string;
  /** If a dedicated action matched at execute_python time, "tool(action)". */
  suggestedTool?: string;
  /** The MCP session that made the call. Set by pushWorkaround from the context. */
  holder?: string;
}

/** Anything carrying an editor session, such as a ToolContext. */
export interface WorkaroundScopeSource {
  session?: Pick<EditorSession, "key"> | undefined;
  /** The MCP session behind the call. Absent for a flow run or a direct caller. */
  leaseHolder?: { id: string } | undefined;
}

const DEFAULT_SCOPE = DEFAULT_SESSION_KEY;

/**
 * Entries kept per editor across every session. A session that never submits
 * would otherwise grow the stack for the life of the daemon; the oldest go first.
 */
export const MAX_WORKAROUNDS_PER_EDITOR = 200;

const stacks = new Map<string, WorkaroundEntry[]>();

/** The partition key for a tool context. Undefined context means the default. */
export function workaroundScope(ctx?: WorkaroundScopeSource): string {
  return ctx?.session?.key ?? DEFAULT_SCOPE;
}

function holderOf(ctx?: WorkaroundScopeSource): string | undefined {
  return ctx?.leaseHolder?.id;
}

function stackFor(scope: string): WorkaroundEntry[] {
  let stack = stacks.get(scope);
  if (!stack) {
    stack = [];
    stacks.set(scope, stack);
  }
  return stack;
}

export function pushWorkaround(entry: WorkaroundEntry, ctx?: WorkaroundScopeSource): void {
  const stack = stackFor(workaroundScope(ctx));
  const holder = holderOf(ctx);
  stack.push(holder === undefined ? { ...entry } : { ...entry, holder });
  if (stack.length > MAX_WORKAROUNDS_PER_EDITOR) stack.splice(0, stack.length - MAX_WORKAROUNDS_PER_EDITOR);
}

/** The caller's own entries on the caller's editor, oldest first. */
export function getWorkarounds(ctx?: WorkaroundScopeSource): readonly WorkaroundEntry[] {
  const holder = holderOf(ctx);
  return stackFor(workaroundScope(ctx)).filter((e) => e.holder === holder);
}

/** Drop the caller's own entries. Other sessions on the same editor keep theirs. */
export function clearWorkarounds(ctx?: WorkaroundScopeSource): void {
  const stack = stackFor(workaroundScope(ctx));
  const holder = holderOf(ctx);
  const kept = stack.filter((e) => e.holder !== holder);
  stack.length = 0;
  stack.push(...kept);
}

/** Drop every entry a closed MCP session left behind, on every editor. */
export function dropHolderWorkarounds(holder: string): void {
  for (const stack of stacks.values()) {
    const kept = stack.filter((e) => e.holder !== holder);
    stack.length = 0;
    stack.push(...kept);
  }
}

export function workaroundCount(ctx?: WorkaroundScopeSource): number {
  return getWorkarounds(ctx).length;
}

/** Drop every partition. Test-only; production never wants a global reset. */
export function resetAllWorkarounds(): void {
  stacks.clear();
}
