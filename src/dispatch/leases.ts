// @session per-session: Leases are keyed by the editor session the asset lives in.
/**
 * Asset leases: several agents sharing one editor without editing the same
 * asset at once.
 *
 * A lease is an exclusive claim on one asset path (or a folder, written with a
 * trailing slash) in one editor, held by one MCP session until it is released,
 * runs out, or the session ends. Every server process holds its own registry,
 * so the sharing point is the daemon: each client connected to it is a
 * session, and they all dispatch through the one registry here.
 *
 * Dispatch reads it before any action whose declared effect is `mutate` or
 * `unknown` and whose parameters name asset paths. A path another session
 * holds refuses the call, naming the holder and when the lease runs out.
 *
 * Modes (`ue-mcp.leases.mode` in ue-mcp.yml):
 *   auto  (default) leases taken with project(acquire_lease) are honoured, and
 *         while more than one session is connected a mutating call also takes
 *         a lease on the paths it names, for its own session, so a second
 *         agent is kept off an asset the first one is working on. With one
 *         session nothing is taken implicitly: there is nobody to coordinate
 *         with, and a solo agent pays nothing.
 *   on    as auto, with implicit leases even for a single session.
 *   off   nothing is checked; acquire_lease is refused.
 *
 * Separate from asset locking (locking.ts), which wraps each mutating call in
 * a lock held by the editor for that one call. A lease spans calls: an agent
 * claims a blueprint, makes twenty edits to it, and releases it.
 */
import { McpError, ErrorCode } from "../core/errors.js";

import { ResourceLeaseRegistry, type ResourceLease, type LeaseConfig, type LeaseHolder } from "@db-lyon/flowkit/daemon";

export {
  DEFAULT_LEASE_TTL_SECONDS, MAX_LEASE_TTL_SECONDS, LEASE_MODES, resolveLeaseConfig,
  type LeaseConfig, type LeaseHolder, type LeaseMode,
} from "@db-lyon/flowkit/daemon";

export interface Lease extends Omit<ResourceLease, "scope"> {
  editor: string;
}

function editorLease({ scope, ...lease }: ResourceLease): Lease {
  return { editor: scope, ...lease };
}

/**
 * A content path reduced to its package: `/Game/A/B.B` and `/Game/A/B.B:Sub`
 * are `/Game/A/B`. A trailing slash is kept, since it is what makes a folder
 * lease. Null for anything that is not a mounted content path.
 */
export function normalizeLeasePath(raw: unknown): string | null {
  if (typeof raw !== "string") return null;
  let p = raw.trim().replace(/\\/g, "/");
  if (!/^\/[A-Za-z0-9_]/.test(p) || p.startsWith("//")) return null;
  if (p.endsWith("/*")) p = p.slice(0, -1);
  const folder = p.endsWith("/");
  if (!folder) {
    const colon = p.indexOf(":");
    if (colon >= 0) p = p.slice(0, colon);
    const slash = p.lastIndexOf("/");
    const dot = p.indexOf(".", slash);
    if (dot > slash) p = p.slice(0, dot);
  }
  return p.length > 1 ? p : null;
}

/** Whether two normalised paths name overlapping content: equal, or one a folder holding the other. */
function overlaps(a: string, b: string): boolean {
  const x = a.toLowerCase();
  const y = b.toLowerCase();
  if (x === y) return true;
  if (x.endsWith("/") && (y.startsWith(x) || `${y}/` === x)) return true;
  if (y.endsWith("/") && (x.startsWith(y) || `${x}/` === y)) return true;
  return false;
}

/** The refusal for a call that would touch a path another session holds. */
export function leaseConflictMessage(lease: Lease, path: string, now: number): string {
  const left = Math.max(0, Math.ceil((lease.expiresAt - now) / 1000));
  const what = lease.path.toLowerCase() === path.toLowerCase() ? `'${path}'` : `'${path}' (under the lease on '${lease.path}')`;
  return `Asset ${what} is leased by session '${lease.holderLabel}' (${lease.holder}) `
    + `until ${new Date(lease.expiresAt).toISOString()}, about ${left}s from now`
    + `${lease.implicit ? ", taken when that session last changed it" : ""}. `
    + "Wait for it to run out, ask that session to release it with project(action='release_lease'), or work on another asset. "
    + "project(action='list_leases') shows every lease.";
}

export class LeaseRegistry {
  private readonly registry = new ResourceLeaseRegistry({
    normalize: normalizeLeasePath,
    key: (path) => path.toLowerCase(),
    overlaps,
    invalidPath: (p) => new McpError(ErrorCode.INVALID_PARAMS, `'${p}' is not a content path. A lease names an asset such as /Game/Characters/BP_Hero, or a folder with a trailing slash.`),
    conflictError: (lease, path, now) => new McpError(ErrorCode.ASSET_LEASED, leaseConflictMessage(editorLease(lease), path, now)),
  });

  get config(): LeaseConfig { return this.registry.config; }
  set config(value: LeaseConfig) { this.registry.config = value; }
  get liveSessions(): () => number { return this.registry.liveSessions; }
  set liveSessions(value: () => number) { this.registry.liveSessions = value; }
  get now(): () => number { return this.registry.now; }
  set now(value: () => number) { this.registry.now = value; }
  get enforcing(): boolean { return this.registry.enforcing; }
  get implicit(): boolean { return this.registry.implicit; }

  conflict(editor: string, paths: readonly string[], holder: string): { lease: Lease; path: string } | null {
    const hit = this.registry.conflict(editor, paths, holder);
    return hit && { lease: editorLease(hit.lease), path: hit.path };
  }

  acquire(editor: string, rawPaths: readonly string[], holder: LeaseHolder, ttlSeconds?: number, implicit = false): Lease[] {
    return this.registry.acquire(editor, rawPaths, holder, ttlSeconds, implicit).map(editorLease);
  }

  release(holder: string, editor?: string, rawPaths?: readonly string[]): Lease[] {
    return this.registry.release(holder, editor, rawPaths).map(editorLease);
  }

  releaseHolder(holder: string): number {
    return this.registry.releaseHolder(holder);
  }

  list(editor?: string): Lease[] {
    return this.registry.list(editor).map(editorLease);
  }
}
