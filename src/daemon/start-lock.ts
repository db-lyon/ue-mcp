// @session per-session: Holds the start lock of one project root's daemon, so that project gets one daemon.
/**
 * One daemon per project. A starter holds an exclusive lock beside the
 * discovery file from before it starts until it has published, and anyone
 * else who arrives meanwhile waits for that daemon instead of starting one.
 */
import * as lock from "@db-lyon/flowkit/daemon";
import * as path from "node:path";
import { isPidAlive } from "../bridge/editor-target.js";
import { info } from "../core/log.js";
import type { DaemonDiscovery } from "../contract/daemon.js";
import { daemonDir, projectKey, readAnsweringDiscovery, readLiveDiscovery } from "./discovery.js";

export { START_LOCK_STALE_MS, type StartLock } from "@db-lyon/flowkit/daemon";
export type StartTurn = lock.StartTurn<DaemonDiscovery>;

export interface StartLockOptions extends lock.StartLockOptions {
  isStale?: (d: DaemonDiscovery) => Promise<boolean>;
}

export function startLockPath(projectDir: string): string {
  return path.join(daemonDir(), `${projectKey(projectDir)}.start.lock`);
}

export function liveStartLock(projectDir: string, opts: StartLockOptions = {}): lock.StartLock | null {
  return lock.liveStartLock(startLockPath(projectDir), { isAlive: isPidAlive, ...opts });
}

export function tryTakeStartLock(projectDir: string, opts: StartLockOptions = {}): boolean {
  return lock.tryTakeStartLock(startLockPath(projectDir), { isAlive: isPidAlive, ...opts });
}

export function releaseStartLock(projectDir: string, pid: number = process.pid): void {
  lock.releaseStartLock(startLockPath(projectDir), pid);
}

export function waitForStartTurn(
  projectDir: string,
  satisfies: (d: DaemonDiscovery) => boolean,
  opts: StartLockOptions = {},
): Promise<StartTurn> {
  const read = async () => opts.isStale
    ? readAnsweringDiscovery(projectDir, opts)
    : readLiveDiscovery(projectDir, opts.isAlive);
  return lock.waitForStartTurn(startLockPath(projectDir), read, satisfies, {
    isAlive: isPidAlive,
    onWait: (holder) => info("daemon", `another daemon is starting${holder?.pid ? ` (pid ${holder.pid})` : ""}; waiting for it`),
    ...opts,
  });
}
