// @session independent: Pure text over a saved report body.
/**
 * The "Session Workaround Log" section of a saved feedback body (#1997).
 *
 * feedback(submit) appends the reporting session's execute_python calls under
 * this heading. A saved report keeps them until it is approved, so the CLI
 * says how many it carries and can post the report without them.
 */

export const WORKAROUND_LOG_HEADING = "## Session Workaround Log";

interface LogSpan {
  /** Line index of the heading, including the blank line before it when there is one. */
  start: number;
  /** First line index after the section. */
  end: number;
  calls: number;
}

/**
 * Find the section. It ends at the next level-2 heading or the `---` footer
 * outside a code fence, so a `## comment` inside logged Python does not end it.
 */
function findLog(lines: string[]): LogSpan | null {
  const heading = lines.findIndex((l) => l === WORKAROUND_LOG_HEADING);
  if (heading < 0) return null;
  let inFence = false;
  let calls = 0;
  let end = lines.length;
  for (let i = heading + 1; i < lines.length; i++) {
    const line = lines[i];
    if (line.startsWith("```")) {
      if (!inFence && line.startsWith("```python")) calls += 1;
      inFence = !inFence;
      continue;
    }
    if (inFence) continue;
    if (line.startsWith("## ") || line === "---") {
      end = i;
      break;
    }
  }
  const start = heading > 0 && lines[heading - 1] === "" ? heading - 1 : heading;
  return { start, end, calls };
}

/** How many logged execute_python calls a body carries. Zero when it has no log. */
export function workaroundLogCount(body: string): number {
  return findLog(body.split("\n"))?.calls ?? 0;
}

/** The body with the log section removed. Unchanged when it has none. */
export function stripWorkaroundLog(body: string): string {
  const lines = body.split("\n");
  const span = findLog(lines);
  if (!span) return body;
  // Keep the blank line that separated the log from what follows.
  const rest = lines.slice(span.end);
  const head = lines.slice(0, span.start);
  if (rest.length > 0 && head.length > 0 && rest[0] !== "") head.push("");
  return [...head, ...rest].join("\n");
}
