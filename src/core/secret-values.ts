// @session independent: One process-wide set of secret values to redact, filled by the plugin secret store.
/**
 * Literal secret values this process knows, so redaction can remove them
 * whatever shape they have. The plugin secret store (extensions/plugin-secrets.ts)
 * adds each value it holds or delivers into the environment, and removes one
 * when it is cleared. Log lines (core/redact-credentials.ts) and feedback
 * bodies (feedback/secret-scrub.ts) replace every occurrence.
 *
 * A pattern only catches the token shapes it was written for; a plugin's key
 * for a service nobody wrote a rule for would pass straight through without
 * this.
 */

/** Values shorter than this are not redacted: they would match ordinary text. */
export const MIN_SECRET_VALUE_LENGTH = 6;

const values = new Map<string, number>();

/** Remember a value to redact. Counted, so two holders of one value each release it. */
export function addSecretValue(value: string | undefined): void {
  if (!value || value.length < MIN_SECRET_VALUE_LENGTH) return;
  values.set(value, (values.get(value) ?? 0) + 1);
}

/** Forget a value added with addSecretValue, once every holder has released it. */
export function removeSecretValue(value: string | undefined): void {
  if (!value) return;
  const n = values.get(value);
  if (n === undefined) return;
  if (n <= 1) values.delete(value);
  else values.set(value, n - 1);
}

/**
 * The text with every known secret value replaced by `replacement`, and how
 * many were replaced. Longest first, so a value that contains another is
 * removed whole.
 */
export function redactSecretValues(text: string, replacement: string): { text: string; count: number } {
  if (values.size === 0 || text.length === 0) return { text, count: 0 };
  let out = text;
  let count = 0;
  for (const v of [...values.keys()].sort((a, b) => b.length - a.length)) {
    if (!out.includes(v)) continue;
    const parts = out.split(v);
    count += parts.length - 1;
    out = parts.join(replacement);
  }
  return { text: out, count };
}

/** For tests: forget every value. */
export function clearSecretValues(): void {
  values.clear();
}
