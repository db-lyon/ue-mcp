// @session independent: The one semver precedence every version comparison in ue-mcp uses.
/**
 * Semver precedence, the one comparison for every version gate: plugin and
 * extension minimums, the npm upgrade check, daemon succession and client
 * quirks. Accepts X, X.Y or X.Y.Z with an optional prerelease; build metadata
 * is ignored, as semver requires.
 */

export interface ParsedVersion {
  major: number;
  minor: number;
  patch: number;
  pre?: string;
}

export function parseVersion(v: string): ParsedVersion | null {
  const m = /^(\d+)(?:\.(\d+))?(?:\.(\d+))?(?:-([0-9A-Za-z.-]+))?(?:\+[0-9A-Za-z.-]+)?$/.exec(v.trim());
  if (!m) return null;
  return {
    major: Number(m[1]),
    minor: m[2] ? Number(m[2]) : 0,
    patch: m[3] ? Number(m[3]) : 0,
    pre: m[4],
  };
}

/**
 * Prerelease precedence per semver 11.4: dot-separated identifiers compared
 * left to right, numeric ones numerically and below alphanumeric ones, and a
 * shorter list lower when its identifiers all match. No prerelease ranks highest.
 */
export function comparePrerelease(a: string | undefined, b: string | undefined): number {
  if (a === b) return 0;
  if (a === undefined) return 1;
  if (b === undefined) return -1;
  const left = a.split(".");
  const right = b.split(".");
  for (let i = 0; i < Math.max(left.length, right.length); i++) {
    const l = left[i];
    const r = right[i];
    if (l === undefined) return -1;
    if (r === undefined) return 1;
    const lNum = /^\d+$/.test(l);
    const rNum = /^\d+$/.test(r);
    if (lNum && rNum) {
      const d = Number(l) - Number(r);
      if (d !== 0) return d < 0 ? -1 : 1;
      continue;
    }
    if (lNum !== rNum) return lNum ? -1 : 1;
    if (l !== r) return l < r ? -1 : 1;
  }
  return 0;
}

/** -1 if a<b, 0 if a==b, 1 if a>b. Unparseable input falls back to a string compare. */
export function compareVersions(a: string, b: string): number {
  const av = parseVersion(a);
  const bv = parseVersion(b);
  if (!av || !bv) {
    return a === b ? 0 : a < b ? -1 : 1;
  }
  return compareParsed(av, bv);
}

function compareParsed(av: ParsedVersion, bv: ParsedVersion): number {
  if (av.major !== bv.major) return av.major < bv.major ? -1 : 1;
  if (av.minor !== bv.minor) return av.minor < bv.minor ? -1 : 1;
  if (av.patch !== bv.patch) return av.patch < bv.patch ? -1 : 1;
  return comparePrerelease(av.pre, bv.pre);
}

/** Returns true if `current` satisfies `>= required`. */
export function satisfiesMinimum(current: string, required: string): boolean {
  return compareVersions(current, required) >= 0;
}

export type Op = ">=" | ">" | "<=" | "<" | "=";

/** One plain comparison a range is made of: `>=1.2.0`. */
export interface Comparator {
  op: Op;
  version: ParsedVersion;
}

/** A partial version: a missing or `x`/`*` part is null. */
interface PartialVersion {
  major: number | null;
  minor: number | null;
  patch: number | null;
  pre?: string;
}

const WILDCARD = /^[xX*]$/;

function parsePartial(v: string): PartialVersion | null {
  const m = /^v?(\d+|[xX*])(?:\.(\d+|[xX*]))?(?:\.(\d+|[xX*]))?(?:-([0-9A-Za-z.-]+))?(?:\+[0-9A-Za-z.-]+)?$/.exec(v);
  if (!m) return null;
  const part = (s: string | undefined): number | null => (s === undefined || WILDCARD.test(s) ? null : Number(s));
  const major = part(m[1]);
  const minor = major === null ? null : part(m[2]);
  const patch = minor === null ? null : part(m[3]);
  return { major, minor, patch, pre: patch === null ? undefined : m[4] };
}

function ver(major: number, minor: number, patch: number, pre?: string): ParsedVersion {
  return { major, minor, patch, pre };
}

/**
 * The first version after every version starting `major.minor`, or `major`.
 * As an upper bound npm writes it `-0`, so no prerelease of it gets in.
 */
function nextFloor(p: PartialVersion, pre?: string): ParsedVersion {
  if (p.minor === null) return ver(p.major! + 1, 0, 0, pre);
  return ver(p.major!, p.minor + 1, 0, pre);
}

/** One comparator token (`^1.2`, `>=2`, `1.x`) as the plain comparators it stands for. */
function desugar(token: string): Comparator[] | null {
  const m = /^(\^|~>?|>=|<=|>|<|=)?(.*)$/.exec(token);
  if (!m) return null;
  const op = m[1] ?? "";
  const p = parsePartial(m[2]);
  if (!p) return null;
  if (p.major === null) {
    // `*`, `x`: any release; `<*` and `>*` match nothing.
    return op === "<" || op === ">" ? [{ op: "<", version: ver(0, 0, 0, "0") }] : [];
  }
  const low = ver(p.major, p.minor ?? 0, p.patch ?? 0, p.pre);
  const exact = p.patch !== null;
  switch (op) {
    case "^": {
      let high: ParsedVersion;
      if (p.major > 0 || p.minor === null) high = ver(p.major + 1, 0, 0, "0");
      else if (p.minor > 0 || p.patch === null) high = ver(0, p.minor + 1, 0, "0");
      else high = ver(0, 0, p.patch + 1, "0");
      return [{ op: ">=", version: low }, { op: "<", version: high }];
    }
    case "~":
    case "~>":
      return [{ op: ">=", version: low }, { op: "<", version: nextFloor(p, "0") }];
    case ">=":
      return [{ op: ">=", version: low }];
    case "<":
      return [{ op: "<", version: exact ? low : ver(low.major, low.minor, low.patch, "0") }];
    case ">":
      return [exact ? { op: ">", version: low } : { op: ">=", version: nextFloor(p) }];
    case "<=":
      return [exact ? { op: "<=", version: low } : { op: "<", version: nextFloor(p, "0") }];
    default:
      // `1.2.3` or `=1.2.3` is that version; `1.2` and `1` are every version starting so.
      return exact ? [{ op: "=", version: low }] : [{ op: ">=", version: low }, { op: "<", version: nextFloor(p, "0") }];
  }
}

/**
 * Parse an npm-style range into OR'd sets of AND'd comparators: exact versions,
 * `^`, `~`, `>=`, `>`, `<=`, `<`, `x`/`*` and partial versions, comparators
 * separated by spaces, sets by `||`. Hyphen ranges are not supported. Null when
 * the range does not parse.
 */
export function parseRange(range: string): Comparator[][] | null {
  const sets: Comparator[][] = [];
  for (const raw of range.split("||")) {
    // `>= 1.2` is `>=1.2`.
    const text = raw.trim().replace(/(\^|~>?|>=|<=|>|<|=)\s+/g, "$1");
    const set: Comparator[] = [];
    for (const token of text === "" ? [] : text.split(/\s+/)) {
      const comparators = desugar(token);
      if (!comparators) return null;
      set.push(...comparators);
    }
    sets.push(set);
  }
  return sets;
}

/** Whether `range` parses as a range `satisfiesRange` understands. */
export function isValidRange(range: string): boolean {
  return parseRange(range) !== null;
}

function test(c: Comparator, v: ParsedVersion): boolean {
  const d = compareParsed(v, c.version);
  switch (c.op) {
    case ">=": return d >= 0;
    case ">": return d > 0;
    case "<=": return d <= 0;
    case "<": return d < 0;
    default: return d === 0;
  }
}

/**
 * Whether `version` satisfies the npm-style `range` (see `parseRange`). As npm
 * does, a prerelease version satisfies a set only when one of its comparators
 * names a prerelease of the same major.minor.patch: `^1.2.3-beta.1` takes
 * `1.2.3-beta.4` but not `1.3.0-beta.1`. An unparseable version or range never
 * satisfies.
 */
export function satisfiesRange(version: string, range: string): boolean {
  const v = parseVersion(version);
  const sets = parseRange(range);
  if (!v || !sets) return false;
  return sets.some((set) => {
    if (!set.every((c) => test(c, v))) return false;
    if (!v.pre) return true;
    return set.some((c) =>
      c.version.pre !== undefined
      && c.version.major === v.major && c.version.minor === v.minor && c.version.patch === v.patch,
    );
  });
}
