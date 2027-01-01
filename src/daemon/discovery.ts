// @session per-session: Publishes and reads the discovery record of one project root's daemon.
/**
 * Where a project's daemon publishes itself: one file per project root under
 * the user config dir, readable only by the user, holding the address and the
 * bearer token every request must carry.
 */
import * as crypto from "node:crypto";
import * as discovery from "@db-lyon/flowkit/daemon";
import * as http from "node:http";
import * as path from "node:path";
import { normalizeProjectRoot } from "../bridge/wire-contract.js";
import { isPidAlive } from "../bridge/editor-target.js";
import { readEnv } from "../core/env.js";
import { userDir } from "../core/user-dir.js";
import { routePath, type DaemonDiscovery } from "../contract/daemon.js";
import { bearer } from "./client.js";

export function daemonDir(): string {
  return readEnv("daemonDir") ?? path.join(userDir(), "daemons");
}

export function projectKey(projectDir: string): string {
  return crypto.createHash("sha1").update(normalizeProjectRoot(projectDir)).digest("hex").slice(0, 16);
}

export function discoveryPath(projectDir: string): string {
  return path.join(daemonDir(), `${projectKey(projectDir)}.json`);
}

export function readDiscovery(projectDir: string): DaemonDiscovery | null {
  const raw = discovery.readDiscovery(discoveryPath(projectDir));
  if (!raw || raw.projectRoot !== normalizeProjectRoot(projectDir)) return null;
  return {
    pid: raw.pid,
    port: raw.port,
    token: raw.token,
    version: typeof raw.version === "string" ? raw.version : "0.0.0",
    apiVersion: typeof raw.apiVersion === "number" ? raw.apiVersion : 0,
    projectRoot: raw.projectRoot,
    startedAt: typeof raw.startedAt === "string" ? raw.startedAt : "",
  };
}

/** The discovery record when its process is still alive, else null. */
export function readLiveDiscovery(projectDir: string, isAlive: (pid: number) => boolean = isPidAlive): DaemonDiscovery | null {
  const d = readDiscovery(projectDir);
  return d && isAlive(d.pid) ? d : null;
}

/**
 * Is this record proven not to be a running daemon? Its port refuses, or what
 * answers there is not the daemon the record names (wrong status, another
 * pid). A timeout is not proof: a daemon holding its event loop answers late.
 */
export function discoveryIsStale(d: DaemonDiscovery, timeoutMs = 2000): Promise<boolean> {
  return new Promise((resolve) => {
    let settled = false;
    const done = (stale: boolean): void => {
      if (settled) return;
      settled = true;
      req.destroy();
      resolve(stale);
    };
    const req = http.get(
      { host: "127.0.0.1", port: d.port, path: routePath("health"), headers: bearer(d), timeout: timeoutMs },
      (res) => {
        if (res.statusCode !== 200) {
          res.resume();
          return done(true);
        }
        let body = "";
        res.setEncoding("utf-8");
        res.on("data", (chunk: string) => (body += chunk));
        res.on("end", () => {
          try {
            done((JSON.parse(body) as { pid?: unknown }).pid !== d.pid);
          } catch {
            done(true);
          }
        });
        res.on("error", () => done(false));
      },
    );
    req.on("timeout", () => done(false));
    req.on("error", (e: NodeJS.ErrnoException) => done(e.code === "ECONNREFUSED" || e.code === "HPE_INVALID_CONSTANT"));
  });
}

export interface AnsweringDiscoveryOptions {
  isAlive?: (pid: number) => boolean;
  isStale?: (d: DaemonDiscovery) => Promise<boolean>;
}

/**
 * The live discovery record, once the daemon it names has answered for it.
 *
 * A pid check alone is fooled when the dead daemon's pid has been reused by an
 * unrelated process: the record looks live, nothing is on its port, and every
 * connect is refused for good (#1460). A record proven stale is removed, unless
 * it was rewritten meanwhile, so the caller can start a daemon in its place.
 */
export async function readAnsweringDiscovery(projectDir: string, opts: AnsweringDiscoveryOptions = {}): Promise<DaemonDiscovery | null> {
  const d = readLiveDiscovery(projectDir, opts.isAlive);
  if (!d) return null;
  if (!(await (opts.isStale ?? discoveryIsStale)(d))) return d;
  const now = readDiscovery(projectDir);
  if (now && now.pid === d.pid && now.port === d.port && now.token === d.token) {
    removeDiscovery(projectDir, d.pid);
  }
  return null;
}

/** Publish by write-then-rename so a reader never sees half a file. Mode 600. */
export function writeDiscovery(projectDir: string, d: DaemonDiscovery): void {
  discovery.writeDiscovery(discoveryPath(projectDir), d);
}

/** Remove only the record for this project and process. */
export function removeDiscovery(projectDir: string, pid: number = process.pid): void {
  if (readDiscovery(projectDir)?.pid === pid) discovery.removeDiscovery(discoveryPath(projectDir), pid);
}

export { newToken } from "@db-lyon/flowkit/daemon";
