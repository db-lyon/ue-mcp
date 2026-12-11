// @session independent: Waits a fixed time; reads no session.
/**
 * `wait` as a flow task: pause for a number of milliseconds between steps, for
 * example to let PIE settle, with no shell process behind it (#2231).
 */
import { BaseTask, type OptionSpecs, type TaskResult } from "@db-lyon/flowkit";

/** The longest one wait step may pause, so a typo cannot park a flow for days. */
export const MAX_WAIT_MS = 3_600_000;

export class WaitTask extends BaseTask<{ ms?: unknown }> {
  static optionsSchema: OptionSpecs = { ms: { type: "number", required: true } };

  get taskName(): string {
    return "wait";
  }

  async execute(): Promise<TaskResult> {
    const ms = Number(this.options.ms);
    if (!Number.isFinite(ms) || ms < 0 || ms > MAX_WAIT_MS) {
      return { success: false, error: new Error(`wait needs ms between 0 and ${MAX_WAIT_MS}, got ${String(this.options.ms)}.`) };
    }
    const signal = this.ctx.signal;
    if (signal?.aborted) return { success: false, error: new Error("wait cancelled") };
    const completed = await new Promise<boolean>((resolve) => {
      const timer = setTimeout(() => {
        signal?.removeEventListener("abort", onAbort);
        resolve(true);
      }, ms);
      const onAbort = () => {
        clearTimeout(timer);
        resolve(false);
      };
      signal?.addEventListener("abort", onAbort, { once: true });
    });
    return completed ? { success: true, data: { waitedMs: ms } } : { success: false, error: new Error("wait cancelled") };
  }
}
