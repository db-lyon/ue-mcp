/**
 * Wait for a pull request's checks to appear, so `gh pr checks --watch` has
 * something to watch (#2199).
 *
 * `gh pr checks --watch` exits at once with "no checks reported" while GitHub
 * has registered none, and in one release run GitHub never started CI for the
 * bump PR until it was closed and reopened. So the wait is as long as the other
 * lanes take, and when no check has appeared after `retriggerAfterMs` the pull
 * request is closed and reopened once, which makes GitHub start its workflows.
 *
 * Dependencies are injected so the policy is testable without GitHub.
 */

/**
 * @param {object} deps
 * @param {() => Promise<boolean>} deps.hasChecks  whether any check is registered on the PR
 * @param {() => Promise<void>} deps.retrigger     close and reopen the PR
 * @param {(ms: number) => Promise<void>} [deps.sleep]
 * @param {() => number} [deps.now]
 * @param {(line: string) => void} [deps.log]
 * @param {{ pollMs?: number, retriggerAfterMs?: number, timeoutMs?: number }} [opts]
 * @returns {Promise<{ ok: true, retriggered: boolean } | { ok: false, retriggered: boolean, reason: string }>}
 */
export async function waitForChecks(deps, opts = {}) {
  const pollMs = opts.pollMs ?? 5_000;
  const retriggerAfterMs = opts.retriggerAfterMs ?? 180_000;
  const timeoutMs = opts.timeoutMs ?? 1_200_000;
  const sleep = deps.sleep ?? ((ms) => new Promise((r) => setTimeout(r, ms)));
  const now = deps.now ?? (() => Date.now());
  const log = deps.log ?? (() => {});
  const started = now();
  let retriggered = false;
  for (;;) {
    if (await deps.hasChecks()) return { ok: true, retriggered };
    const waited = now() - started;
    if (waited >= timeoutMs) {
      return {
        ok: false,
        retriggered,
        reason: `no check appeared on the pull request within ${Math.round(timeoutMs / 1000)}s${retriggered ? ", even after it was closed and reopened" : ""}`,
      };
    }
    if (!retriggered && waited >= retriggerAfterMs) {
      log(`no check on the pull request after ${Math.round(waited / 1000)}s; closing and reopening it so GitHub starts CI`);
      retriggered = true;
      try {
        await deps.retrigger();
      } catch (e) {
        log(`reopening the pull request failed: ${e instanceof Error ? e.message : String(e)}`);
      }
    }
    await sleep(pollMs);
  }
}
