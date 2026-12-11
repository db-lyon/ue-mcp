/**
 * The release runner's ci lane waits for the bump PR's checks to appear, and
 * reopens the PR once when GitHub never starts CI, instead of failing when the
 * first check takes over three minutes (#2199).
 */
import { describe, expect, it } from "vitest";
import { waitForChecks } from "../../scripts/lib/ci-wait.mjs";

/** A clock that only moves when the waiter sleeps. */
function fakeClock() {
  let t = 0;
  return { now: () => t, sleep: async (ms: number) => { t += ms; } };
}

describe("waiting for a pull request's checks", () => {
  it("returns as soon as a check is registered", async () => {
    const clock = fakeClock();
    let polls = 0;
    const r = await waitForChecks({ ...clock, hasChecks: async () => ++polls >= 3, retrigger: async () => { throw new Error("not expected"); } });
    expect(r).toEqual({ ok: true, retriggered: false });
  });

  it("keeps waiting past three minutes, and reopens the PR once when CI has not started", async () => {
    const clock = fakeClock();
    let reopened = 0;
    let started = false;
    const r = await waitForChecks(
      {
        ...clock,
        hasChecks: async () => started,
        retrigger: async () => { reopened++; started = true; },
      },
      { pollMs: 5_000, retriggerAfterMs: 180_000, timeoutMs: 1_200_000 },
    );
    expect(r).toEqual({ ok: true, retriggered: true });
    expect(reopened).toBe(1);
    expect(clock.now()).toBeGreaterThanOrEqual(180_000);
  });

  it("fails with the reason once the wait runs out, after reopening only once", async () => {
    const clock = fakeClock();
    let reopened = 0;
    const r = await waitForChecks(
      { ...clock, hasChecks: async () => false, retrigger: async () => { reopened++; } },
      { pollMs: 10_000, retriggerAfterMs: 60_000, timeoutMs: 300_000 },
    );
    expect(r.ok).toBe(false);
    expect(reopened).toBe(1);
    if (!r.ok) expect(r.reason).toMatch(/within 300s, even after it was closed and reopened/);
  });

  it("keeps waiting when reopening fails", async () => {
    const clock = fakeClock();
    let polls = 0;
    const r = await waitForChecks(
      { ...clock, hasChecks: async () => ++polls > 50, retrigger: async () => { throw new Error("gh down"); } },
      { pollMs: 5_000, retriggerAfterMs: 60_000, timeoutMs: 1_200_000 },
    );
    expect(r).toEqual({ ok: true, retriggered: true });
  });
});
