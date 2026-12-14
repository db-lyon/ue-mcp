// @session per-session: Remembers which candidate actions a session ruled out, partitioned the same way the workaround stack is.
/**
 * The execute_python gate: matching a caller's rulings against the candidate
 * actions a tool search returned (#960, #938).
 *
 * The gate is the front door to this project's feedback pipeline. Every Python
 * escape hatch is a recorded gap, and the record only exists if the agent gets
 * through the gate and runs the code. Two separate reporters found that it
 * could not be satisfied at all, for two different reasons:
 *
 *  1. The refusal printed the qualified spelling, `editor(invoke_function)`,
 *     and then matched what came back against the bare `invoke_function`.
 *     Passing back exactly the strings the tool had just printed did not
 *     satisfy it. Matching is now spelling-insensitive: bare, `tool(action)`
 *     and `tool.action` all resolve to the same key.
 *
 *  2. The candidate set is recomputed from the taskSummary on every call, so
 *     rewording the summary swapped in candidates that then had to be ruled out
 *     as well. One reporter needed five re-justifications for one unchanged
 *     intent. Accepted rulings are now remembered for the session, so a reword
 *     can only ever add the candidates that are genuinely new, and the refusal
 *     hands back the exact `ruledOut` array to send.
 *
 * A reason shorter than MIN_REASON_LENGTH used to be dropped in silence, which
 * left the caller re-sending an entry the gate had thrown away without saying
 * so. Those are now reported back by name.
 *
 * A candidate the connected plugin does not register cannot do the task, so
 * it is never owed a ruling. It is listed apart with the upgrade pointer
 * instead (#1167).
 */
import { PLUGIN_UPGRADE_POINTER } from "../../bridge/bridge.js";
import { workaroundScope, type WorkaroundScopeSource } from "./workaround-tracker.js";

/** A ruling has to say something. Twelve characters is the long-standing bar. */
export const MIN_REASON_LENGTH = 12;

/** How many rulings one session remembers. Oldest are dropped first. */
const RULING_HISTORY = 64;

/** A candidate action the tool search returned for the caller's taskSummary. */
export interface GateCandidate {
  tool: string;
  action: string;
  description?: string;
  score?: number;
}

/** An entry the gate refused to count, and why, so the caller can fix it. */
export interface RejectedRuling {
  entry: string;
  why: string;
}

export interface ParsedRulings {
  /** Normalized action key to the reason given. */
  accepted: Map<string, string>;
  rejected: RejectedRuling[];
}

/**
 * Reduce any spelling of an action reference to the bare action name.
 *
 * Accepted: `invoke_function`, `editor(invoke_function)`, `editor.invoke_function`,
 * `editor:invoke_function`, `editor/invoke_function`, with any surrounding
 * whitespace and in any case. Deliberately liberal: this is a gate that has to
 * be passable, and an agent that names the right action in the wrong shape has
 * done the thinking the gate exists to force.
 */
export function ruledOutKey(raw: unknown): string {
  let s = String(raw ?? "").trim().toLowerCase();
  if (!s) return "";
  // tool(action) - keep what is inside the parentheses.
  const call = /^[^()]*\(\s*([^()]*?)\s*\)$/.exec(s);
  if (call) s = call[1].trim();
  // tool.action / tool:action / tool/action - keep the last segment.
  const cut = Math.max(s.lastIndexOf("."), s.lastIndexOf(":"), s.lastIndexOf("/"));
  if (cut >= 0) s = s.slice(cut + 1);
  return s.trim();
}


/** Read the caller's `ruledOut` parameter, separating what counts from what does not. */
export function parseRulings(raw: unknown): ParsedRulings {
  const accepted = new Map<string, string>();
  const rejected: RejectedRuling[] = [];
  if (!Array.isArray(raw)) return { accepted, rejected };

  for (const item of raw) {
    // A bare string is a common spelling. It carries no reason, so it cannot
    // pass, but saying so beats ignoring it.
    if (typeof item === "string") {
      rejected.push({
        entry: item,
        why: `no reason given - send {action: "${item}", reason: "<why it does not fit>"}`,
      });
      continue;
    }
    const record = (item ?? {}) as Record<string, unknown>;
    const label = String(record.action ?? record.tool ?? "").trim();
    const key = ruledOutKey(label);
    const reason = String(record.reason ?? "").trim();
    if (!key) {
      rejected.push({ entry: label || JSON.stringify(item), why: "no 'action' named" });
      continue;
    }
    if (reason.length < MIN_REASON_LENGTH) {
      rejected.push({
        entry: label,
        why: `reason is ${reason.length} characters, at least ${MIN_REASON_LENGTH} are required`,
      });
      continue;
    }
    accepted.set(key, reason);
  }
  return { accepted, rejected };
}

// ── Code that cannot reach the editor ──────────────────────────────────────────

/**
 * Standard-library modules that cannot reach the editor. A script importing
 * only these and never naming `unreal` is arithmetic or text work.
 */
const ENGINE_FREE_MODULES = new Set([
  "math", "cmath", "statistics", "decimal", "fractions", "random", "itertools", "functools", "operator",
  "collections", "heapq", "bisect", "string", "textwrap", "re", "json", "datetime", "time", "typing",
  "dataclasses", "enum", "pprint", "hashlib", "base64", "uuid", "struct", "copy", "numbers", "array",
]);

/** Ways a script could reach the editor or run code the gate cannot read. */
const ENGINE_REACH = /\bunreal\b|\bue_mcp\b|__import__|\bimportlib\b|\bsys\b|\bexec\s*\(|\beval\s*\(|\bcompile\s*\(|\bglobals\s*\(|\bgetattr\s*\(/;

/**
 * True when the script cannot touch the editor: it never names the `unreal`
 * module or any way to load one by name, imports only engine-free standard
 * library modules, and reads no name it does not bind itself. No native action
 * can stand in for such a script, so asking the caller to rule out candidates
 * is friction with nothing to find (#2096).
 *
 * The interpreter's `__main__` outlives a call in either scope: a shared call
 * keeps every name, and an isolated one keeps definitions, imports and the
 * globals they read. A script that reads a name an earlier call left behind can
 * be handed an editor object without naming `unreal`, so it is not engine-free.
 * `resultVariable`, when given, is read back after the script and must be one
 * of its own names too.
 */
export function isEngineFreePython(code: string, resultVariable?: string): boolean {
  const source = String(code ?? "");
  if (!source.trim() || ENGINE_REACH.test(source)) return false;
  if (!readsOnlyOwnNames(source, resultVariable)) return false;
  for (const line of source.split(/\r?\n/)) {
    const statement = line.trim();
    const from = /^from\s+([\w.]+)\s+import\b/.exec(statement);
    if (from) {
      if (!ENGINE_FREE_MODULES.has(from[1].split(".")[0])) return false;
      continue;
    }
    const imp = /^import\s+(.+)$/.exec(statement);
    if (imp) {
      for (const part of imp[1].split(",")) {
        const name = part.trim().split(/\s+/)[0].split(".")[0];
        if (!ENGINE_FREE_MODULES.has(name)) return false;
      }
    }
  }
  // An import inside a compound statement (`if x: import y`) is not parsed above.
  return !/[:;]\s*(import|from)\s/.test(source);
}

/** Names a script may read without binding them: keywords and the builtins that cannot list or fetch other names. */
const PYTHON_OWN_NAMES = new Set([
  "False", "None", "True", "and", "as", "assert", "async", "await", "break", "case", "class", "continue", "def",
  "del", "elif", "else", "except", "finally", "for", "from", "global", "if", "import", "in", "is", "lambda", "match",
  "nonlocal", "not", "or", "pass", "raise", "return", "try", "while", "with", "yield", "__name__",
  "abs", "all", "any", "ascii", "bin", "bool", "bytearray", "bytes", "callable", "chr", "classmethod", "complex",
  "dict", "divmod", "enumerate", "filter", "float", "format", "frozenset", "hasattr", "hash", "hex", "id", "int",
  "isinstance", "issubclass", "iter", "len", "list", "map", "max", "min", "next", "object", "oct", "open", "ord",
  "pow", "print", "property", "range", "repr", "reversed", "round", "set", "slice", "sorted", "staticmethod", "str",
  "sum", "super", "tuple", "type", "zip", "NotImplemented", "Ellipsis",
  "BaseException", "Exception", "ArithmeticError", "AssertionError", "AttributeError", "IndexError", "KeyError",
  "LookupError", "NameError", "NotImplementedError", "OverflowError", "RuntimeError", "StopIteration", "TypeError",
  "ValueError", "ZeroDivisionError",
]);

/**
 * Replace comments and string literals with `""`, keeping the expressions inside
 * f-string braces as code, so the names an f-string reads are still seen.
 */
function stripStringsAndComments(source: string): string {
  let out = "";
  let i = 0;
  while (i < source.length) {
    const ch = source[i];
    if (ch === "#") {
      while (i < source.length && source[i] !== "\n") i++;
      continue;
    }
    if (ch !== "'" && ch !== '"') {
      out += ch;
      i++;
      continue;
    }
    const prefix = /(?:^|[^\w])([rRbBuUfF]{1,2})$/.exec(out);
    const isF = !!prefix && /f/i.test(prefix[1]);
    if (prefix) out = out.slice(0, out.length - prefix[1].length);
    const quote = source.startsWith(ch.repeat(3), i) ? ch.repeat(3) : ch;
    i += quote.length;
    const exprs: string[] = [];
    let expr = "";
    let depth = 0;
    while (i < source.length && !(depth === 0 && source.startsWith(quote, i))) {
      const c = source[i];
      if (c === "\\" && depth === 0) {
        i += 2;
        continue;
      }
      if (isF && depth === 0 && c === "{") {
        if (source[i + 1] === "{") {
          i += 2;
          continue;
        }
        depth = 1;
        expr = "";
      } else if (isF && depth > 0) {
        if (c === "{") depth++;
        if (c === "}") depth--;
        if (depth === 0) exprs.push(expr);
        else expr += c;
      }
      i++;
    }
    i += quote.length;
    out += '""';
    for (const e of exprs) {
      // Drop a conversion (`!r`), format spec (`:.1f`) or debug `=` after the expression.
      let cut = e.length;
      let d = 0;
      for (let k = 0; k < e.length; k++) {
        const c = e[k];
        if ("([{".includes(c)) d++;
        else if (")]}".includes(c)) d--;
        else if (d === 0 && (c === ":" || (c === "!" && e[k + 1] !== "=") || (c === "=" && !"=!<>".includes(e[k - 1] ?? "") && e[k + 1] !== "="))) {
          cut = k;
          break;
        }
      }
      out += ` (${e.slice(0, cut)})`;
    }
  }
  return out;
}

/** Split stripped source into logical statements: newlines and `;` outside brackets, minus continuations. */
function logicalStatements(stripped: string): string[] {
  const statements: string[] = [];
  let current = "";
  let depth = 0;
  for (let i = 0; i < stripped.length; i++) {
    const c = stripped[i];
    if ("([{".includes(c)) depth++;
    else if (")]}".includes(c)) depth = Math.max(0, depth - 1);
    if (depth === 0 && (c === ";" || (c === "\n" && !current.endsWith("\\")))) {
      statements.push(current);
      current = "";
      continue;
    }
    current += c === "\n" ? " " : c;
  }
  statements.push(current);
  return statements.map((s) => s.trim()).filter(Boolean);
}

/** Split at a character found outside brackets. */
function splitTopLevel(text: string, at: (text: string, index: number) => boolean): string[] {
  const parts: string[] = [];
  let depth = 0;
  let start = 0;
  for (let i = 0; i < text.length; i++) {
    const c = text[i];
    if ("([{".includes(c)) depth++;
    else if (")]}".includes(c)) depth--;
    else if (depth === 0 && at(text, i)) {
      parts.push(text.slice(start, i));
      start = i + 1;
    }
  }
  parts.push(text.slice(start));
  return parts;
}

const isAssignEquals = (t: string, i: number): boolean =>
  t[i] === "=" && t[i + 1] !== "=" && !"=!<>:+-*/%&|^@".includes(t[i - 1] ?? "");

const COMPOUND_HEADER = /^(?:async\s+)?(?:if|elif|else|while|for|with|try|except|finally|def|class)\b/;

/** Add the names a statement binds: assignment targets, loop and `as` targets, definitions, parameters and imports. */
function collectBindings(statement: string, bound: Set<string>): void {
  let s = statement;
  // A compound header with its body on the same line: bind from both halves.
  if (COMPOUND_HEADER.test(s)) {
    const parts = splitTopLevel(s, (t, i) => t[i] === ":" && t[i + 1] !== "=");
    if (parts.length > 1) {
      collectBindings(parts[0], bound);
      const body = parts.slice(1).join(":").trim();
      if (body) collectBindings(body, bound);
      return;
    }
  }
  const def = /^(?:async\s+)?def\s+(\w+)\s*\((.*)\)/.exec(s);
  if (def) {
    bound.add(def[1]);
    for (const p of splitTopLevel(def[2], (t, i) => t[i] === ",")) {
      const name = /^\s*\**\s*(\w+)/.exec(p);
      if (name) bound.add(name[1]);
    }
  }
  const cls = /^class\s+(\w+)/.exec(s);
  if (cls) bound.add(cls[1]);
  const imp = /^import\s+(.+)$/.exec(s);
  if (imp) {
    for (const part of imp[1].split(",")) {
      const m = /^\s*([\w.]+)(?:\s+as\s+(\w+))?/.exec(part);
      if (m) bound.add(m[2] ?? m[1].split(".")[0]);
    }
    return;
  }
  const from = /^from\s+\S+\s+import\s+(.+)$/.exec(s);
  if (from) {
    for (const part of from[1].replace(/[()]/g, "").split(",")) {
      const m = /^\s*(\w+)(?:\s+as\s+(\w+))?/.exec(part);
      if (m) bound.add(m[2] ?? m[1]);
    }
    return;
  }
  for (const m of s.matchAll(/\bfor\s+(.+?)\s+in\b/g)) for (const n of m[1].matchAll(/\w+/g)) bound.add(n[0]);
  for (const m of s.matchAll(/\bas\s+(\w+)/g)) bound.add(m[1]);
  for (const m of s.matchAll(/(\w+)\s*:=/g)) bound.add(m[1]);
  for (const m of s.matchAll(/\blambda\b([^:]*):/g)) for (const n of m[1].matchAll(/\w+/g)) bound.add(n[0]);
  const annotated = /^(\w+)\s*:(?!=)/.exec(s);
  if (annotated && !COMPOUND_HEADER.test(s)) bound.add(annotated[1]);
  // Plain assignment, chained or unpacking: every segment before the last `=` is a target list. A target
  // with an attribute or subscript binds nothing; its names are reads, checked with the rest.
  const segments = splitTopLevel(s, isAssignEquals);
  for (const target of segments.slice(0, -1)) {
    const bare = target.replace(/:[^,]*$/, "");
    if (/^[\s\w,()[\]*]*$/.test(bare) && !/\w\s*[[(]/.test(bare)) for (const n of bare.matchAll(/\w+/g)) bound.add(n[0]);
  }
}

/**
 * True when every name the script reads is one it binds itself, a keyword, or
 * a builtin that cannot list or fetch other names. A conservative scan: what it
 * cannot place counts as a read, which sends the script through the gate.
 */
function readsOnlyOwnNames(source: string, resultVariable?: string): boolean {
  const stripped = stripStringsAndComments(source);
  const statements = logicalStatements(stripped);
  const bound = new Set<string>();
  for (const statement of statements) collectBindings(statement, bound);
  if (resultVariable && !bound.has(resultVariable)) return false;
  for (const statement of statements) {
    // An import names modules, not variables; isEngineFreePython vets the modules.
    if (/^(?:import|from)\s/.test(statement)) continue;
    for (const m of statement.matchAll(/(?<![\w.])([A-Za-z_]\w*)\b(?!\s*=(?!=))/g)) {
      const name = m[1];
      if (!bound.has(name) && !PYTHON_OWN_NAMES.has(name)) return false;
    }
  }
  return true;
}

// ── Which candidates are relevant ──────────────────────────────────────────────

/**
 * Tool names that name a subsystem a task can be about. A summary that says "pcg" or "niagara" is about that
 * subsystem; one that says "level" or "asset" is not narrowed, because those words describe almost any task.
 */
const GENERIC_TOOLS = new Set([
  "project", "asset", "level", "editor", "reflection", "gameplay", "feedback", "plugins", "epic", "demo",
  "conversation", "networking", "source_control", "fab",
]);

/** Words that name a subsystem by another name than its tool's. */
const DOMAIN_ALIASES: Record<string, string> = {
  metasound: "audio", metasounds: "audio", sound: "audio", umg: "widget", anim: "animation", montage: "animation",
  ability: "gas", abilities: "gas", procedural: "pcg", vfx: "niagara", particle: "niagara", particles: "niagara",
};

/** A candidate scoring under this share of the best one is noise beside it, not a rival worth a ruling. */
const RELATIVE_SCORE_FLOOR = 0.5;

/**
 * Narrow a tool search to the candidates that bear on the summary. When the summary names a subsystem
 * ("PCG node pin labels"), a candidate from another subsystem that merely shares a word ("pin" on a MetaSound or
 * Blueprint action) is dropped unless its own description mentions the subsystem; then anything scoring under half
 * the best remaining candidate is dropped. The gate asks for rulings on what is left.
 */
export function relevantCandidates(
  candidates: GateCandidate[],
  taskSummary: string,
  toolNames: readonly string[],
): GateCandidate[] {
  const words = new Set(String(taskSummary ?? "").toLowerCase().split(/[^a-z0-9_]+/).filter(Boolean));
  const domains = new Set<string>();
  for (const name of toolNames) {
    if (!GENERIC_TOOLS.has(name) && (words.has(name) || words.has(`${name}s`))) domains.add(name);
  }
  for (const word of words) {
    const tool = DOMAIN_ALIASES[word];
    if (tool && toolNames.includes(tool)) domains.add(tool);
  }
  let kept = candidates;
  if (domains.size > 0) {
    const mentions = (c: GateCandidate): boolean => {
      const own = new Set(`${c.action} ${c.description ?? ""}`.toLowerCase().split(/[^a-z0-9_]+/));
      return [...domains].some((d) => own.has(d));
    };
    kept = candidates.filter((c) => domains.has(c.tool) || mentions(c));
  }
  const best = Math.max(0, ...kept.map((c) => c.score ?? 0));
  return kept.filter((c) => (c.score ?? 0) >= best * RELATIVE_SCORE_FLOOR);
}

// ── Session-scoped memory ──────────────────────────────────────────────────────
// Keyed the same way the workaround stack is, so one editor's rulings never
// answer for another's.

const remembered = new Map<string, Map<string, string>>();

function storeFor(scope: string): Map<string, string> {
  let store = remembered.get(scope);
  if (!store) {
    store = new Map();
    remembered.set(scope, store);
  }
  return store;
}

/**
 * Fold this call's rulings into what the session already knows, and return the
 * union. This is what makes the gate converge: a reworded taskSummary produces
 * a different candidate set, and without this every earlier justification would
 * have to be typed again.
 */
function recordRulings(
  ctx: WorkaroundScopeSource | undefined,
  rulings: Map<string, string>,
): Map<string, string> {
  const store = storeFor(workaroundScope(ctx));
  for (const [key, reason] of rulings) {
    // Re-insert so a repeated key moves to the newest end of the eviction order.
    store.delete(key);
    store.set(key, reason);
  }
  while (store.size > RULING_HISTORY) {
    const oldest = store.keys().next();
    if (oldest.done) break;
    store.delete(oldest.value);
  }
  return new Map(store);
}


/** Drop every partition. Test-only. */
export function resetRulings(): void {
  remembered.clear();
}

// ── The gate itself ────────────────────────────────────────────────────────────

export interface GateVerdict {
  /** Candidates with no accepted ruling. Empty means Python may run. */
  unresolved: GateCandidate[];
  /** Advertised candidates the running plugin does not register. Owed no ruling. */
  notInPlugin: GateCandidate[];
  /** Entries the caller sent that did not count, with the reason they did not. */
  rejected: RejectedRuling[];
  /** Candidates already covered, in the spelling the caller will recognise. */
  satisfied: string[];
  /** The exact array to send back, one entry per unresolved candidate. */
  ruledOutTemplate: Array<{ action: string; reason: string }>;
}

/**
 * Decide whether the caller has cleared the gate, and if not, say precisely
 * what is still needed.
 */
export function evaluateGate(
  candidates: GateCandidate[],
  rawRuledOut: unknown,
  ctx?: WorkaroundScopeSource,
  notRegistered: (c: GateCandidate) => boolean = () => false,
): GateVerdict {
  const parsed = parseRulings(rawRuledOut);
  const known = recordRulings(ctx, parsed.accepted);

  const notInPlugin = candidates.filter((c) => notRegistered(c));
  const unresolved = candidates.filter((c) => !notRegistered(c) && !known.has(ruledOutKey(c.action)));
  const satisfied = candidates
    .filter((c) => known.has(ruledOutKey(c.action)))
    .map((c) => `${c.tool}(${c.action})`);

  return {
    unresolved,
    notInPlugin,
    rejected: parsed.rejected,
    satisfied,
    ruledOutTemplate: unresolved.map((c) => ({
      action: `${c.tool}(${c.action})`,
      reason: `<why ${c.tool}(${c.action}) does not do this task>`,
    })),
  };
}

/**
 * The refusal text. It has one job: make the next call the successful one, so
 * it states the accepted spellings, names what is still missing, and shows the
 * array to send rather than describing it.
 */
export function gateRefusalMessage(
  taskSummary: string,
  candidates: GateCandidate[],
  verdict: GateVerdict,
): string {
  const lines: string[] = [
    `execute_python is GATED. A tool search for "${taskSummary}" returned ${candidates.length} candidate action(s).`,
    `Still need a reason for: ${verdict.unresolved.map((c) => `${c.tool}(${c.action})`).join(", ")}.`,
  ];
  if (verdict.notInPlugin.length > 0) {
    lines.push(
      `Advertised but not in the running plugin, so no reason is needed: ${verdict.notInPlugin.map((c) => `${c.tool}(${c.action})`).join(", ")}. ${PLUGIN_UPGRADE_POINTER}`,
    );
  }
  if (verdict.satisfied.length > 0) {
    lines.push(`Already ruled out this session (no need to repeat): ${verdict.satisfied.join(", ")}.`);
  }
  if (verdict.rejected.length > 0) {
    lines.push(
      `These entries did not count: ${verdict.rejected.map((r) => `${r.entry} (${r.why})`).join("; ")}.`,
    );
  }
  lines.push(
    `Re-call with the SAME taskSummary plus this ruledOut array, replacing each placeholder with a real reason of at least ${MIN_REASON_LENGTH} characters:`,
    JSON.stringify({ ruledOut: verdict.ruledOutTemplate }),
    `The action field accepts any of "${candidates[0].action}", "${candidates[0].tool}(${candidates[0].action})" or "${candidates[0].tool}.${candidates[0].action}".`,
    `Rulings are remembered for this session, so rewording the taskSummary does not ask you to justify the same action twice.`,
    `If one of these actually does the task, call it instead of Python.`,
  );
  return lines.join(" ");
}
