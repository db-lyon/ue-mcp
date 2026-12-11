// @session independent: A user-scoped append-only file; every session reads and appends the same history.
import * as fs from "node:fs";
import * as path from "node:path";
import { userDir } from "../core/user-dir.js";

/**
 * The local record of every feedback report this machine posted (#1996).
 *
 * A report posted as the anonymous bot carries no trace of who filed it, so
 * without this a user cannot list their own reports or see which were closed.
 * Every post appends one line, from the MCP action and the CLI alike:
 *
 *   ~/.ue-mcp/feedback-history.jsonl
 *
 * `npx ue-mcp feedback list --posted` reads it back, and feedback(submit)
 * checks a new title against it so the same gap is not filed twice.
 */

export interface PostedFeedback {
  postedAt: string;
  title: string;
  /** owner/name of the tracker it went to. */
  repo: string;
  number: number;
  url: string;
  /** "bot" or the GitHub login it was posted as. */
  author: string;
  project: string | null;
  /** The saved report it came from, when it was approved from the queue. */
  savedId?: string;
}

export function historyPath(): string {
  return path.join(userDir(), "feedback-history.jsonl");
}

/** Append one posted report. Never throws: a full disk must not turn a post into a failure. */
export function recordPosted(entry: Omit<PostedFeedback, "postedAt"> & { postedAt?: string }): void {
  try {
    const line: PostedFeedback = { postedAt: entry.postedAt ?? new Date().toISOString(), ...entry } as PostedFeedback;
    fs.mkdirSync(path.dirname(historyPath()), { recursive: true });
    fs.appendFileSync(historyPath(), `${JSON.stringify(line)}\n`, "utf8");
  } catch {
    // The issue exists on the tracker either way; the history is a convenience.
  }
}

/** Every recorded post, oldest first. Lines that do not parse are skipped. */
export function readHistory(): PostedFeedback[] {
  let text: string;
  try {
    text = fs.readFileSync(historyPath(), "utf8");
  } catch {
    return [];
  }
  const out: PostedFeedback[] = [];
  for (const line of text.split("\n")) {
    if (!line.trim()) continue;
    try {
      const v = JSON.parse(line) as PostedFeedback;
      if (typeof v.title === "string" && typeof v.number === "number" && typeof v.repo === "string") out.push(v);
    } catch {
      // A torn last line from a crash mid-append.
    }
  }
  return out;
}

const STOP = new Set(["a", "an", "the", "and", "or", "of", "to", "in", "on", "for", "with", "no", "not", "is", "it", "its", "as", "by", "at", "from"]);

function words(title: string): Set<string> {
  return new Set(
    title
      .toLowerCase()
      .split(/[^a-z0-9_]+/)
      .filter((w) => w.length > 1 && !STOP.has(w)),
  );
}

/** How alike two titles are, 0 to 1: the share of their meaningful words they have in common. */
export function titleSimilarity(a: string, b: string): number {
  const wa = words(a);
  const wb = words(b);
  if (wa.size === 0 || wb.size === 0) return 0;
  let shared = 0;
  for (const w of wa) if (wb.has(w)) shared++;
  return shared / (wa.size + wb.size - shared);
}

/** Reports already posted from this machine whose title is close to `title`, closest first. */
export function similarPosted(title: string, threshold = 0.5, history: PostedFeedback[] = readHistory()): Array<PostedFeedback & { similarity: number }> {
  return history
    .map((h) => ({ ...h, similarity: Math.round(titleSimilarity(title, h.title) * 100) / 100 }))
    .filter((h) => h.similarity >= threshold)
    .sort((x, y) => y.similarity - x.similarity)
    .slice(0, 5);
}
