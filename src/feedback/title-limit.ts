// @session independent: A length rule over a string.
/**
 * The longest feedback title the signing service accepts (#1995).
 *
 * It answers a longer one with HTTP 422 and does not name the field, so a
 * report saved for later approval failed only when approved, often after the
 * session that wrote it had ended. Studio refuses past the same length before
 * posting to the same service.
 */
export const FEEDBACK_TITLE_MAX = 200;

/** Why a title is too long to post, or null when it fits. */
export function titleTooLong(title: string): string | null {
  const length = title.trim().length;
  if (length <= FEEDBACK_TITLE_MAX) return null;
  return `Title must be at most ${FEEDBACK_TITLE_MAX} characters (got ${length}). Shorten it to name the gap and move the detail into the summary.`;
}
