#!/usr/bin/env node
// @session per-session: Scopes the deferred queue and the feedback mode with --editor.
/**
 * `npx ue-mcp feedback <list|show|approve|discard|review>` - review and act on
 * submissions that ue-mcp deferred to disk while running in
 * `feedback.mode = "defer"`. Pairs with src/feedback/feedback-deferred.ts.
 *
 * Argv layout after index.ts splices "feedback" out:
 *   argv[2] = subcommand (list, show, approve, discard, review)
 *   argv[3] = id (for show/approve/discard)
 */

import * as readline from "node:readline";
import {
  deleteDeferred,
  getPendingDir,
  listDeferred as listAllDeferred,
  loadDeferred,
  type DeferredFeedback,
} from "../feedback/feedback-deferred.js";
import { deleteFallbackReport } from "../feedback/feedback-fallback.js";
import { stripWorkaroundLog, workaroundLogCount } from "../feedback/workaround-log.js";
import { titleTooLong } from "../feedback/title-limit.js";
import { historyPath, readHistory, recordPosted } from "../feedback/feedback-history.js";
import { githubApiBase } from "../github/auth.js";
import * as path from "node:path";
import { selectProjectOrExit } from "./editor-flag.js";
import { modeHelpLines, modeValueLines, runModeSubcommand } from "./mode-cli.js";
import { submitFeedback } from "../feedback/github-app.js";
import {
  CORE_REPO,
  newIssueUrl,
  parseRepoSlug,
  repoSlug,
  type GitHubRepo,
} from "../github/repos.js";
import { FEEDBACK_MODE } from "../config/modes.js";
import {
  BOLD,
  CYAN,
  DIM,
  GREEN,
  RED,
  RESET,
  YELLOW,
  fail,
  info,
  ok,
  warn,
} from "../terminal/ansi.js";

function printHelp(): void {
  console.log("");
  console.log(`  ${BOLD}${CYAN}ue-mcp feedback${RESET}`);
  console.log("");
  console.log(`  Review submissions deferred while \`feedback.mode = "defer"\` was active.`);
  console.log(`  Pending submissions are stored in: ${DIM}${getPendingDir()}${RESET}`);
  console.log("");
  for (const line of modeHelpLines(FEEDBACK_MODE)) console.log(line);
  console.log(`  ${BOLD}list${RESET}            List every pending submission (id, project, title)`);
  console.log(`                    ${DIM}--posted lists the reports this machine posted, with each issue's state${RESET}`);
  console.log(`  ${BOLD}show${RESET} <id>         Print the full body and metadata for one entry`);
  console.log(`  ${BOLD}approve${RESET} <id>      POST the entry to GitHub, then delete it locally`);
  console.log(`                    ${DIM}--without-log posts it without the Session Workaround Log${RESET}`);
  console.log(`  ${BOLD}discard${RESET} <id>      Delete the entry without posting`);
  console.log(`  ${BOLD}review${RESET}            Walk the queue one entry at a time, approve/discard/skip per item ${DIM}(experimental)${RESET}`);
  console.log("");
  for (const line of modeValueLines(FEEDBACK_MODE)) console.log(line);
  console.log("");
}

/**
 * `--editor <name-or-path>` scopes every listing to the entries that
 * originated in that editor (#817). The deferred store is user-scoped, because
 * feedback files against the ue-mcp tracker rather than the user's project, so
 * the flag filters what is shown rather than pointing somewhere else.
 */
let editorFilter: string | null = null;

/** The deferred entries in scope: all of them, or one editor's. */
function listDeferred(): DeferredFeedback[] {
  const all = listAllDeferred();
  if (!editorFilter) return all;
  const needle = editorFilter.toLowerCase();
  return all.filter((e) => (e.project ?? "").toLowerCase() === needle);
}

function cmdList(): void {
  const entries = listDeferred();
  if (entries.length === 0) {
    const total = listAllDeferred().length;
    if (editorFilter && total > 0) {
      info(`No pending feedback submissions from '${editorFilter}'. ${total} pending from other editors.`);
    } else {
      info("No pending feedback submissions.");
    }
    info(getPendingDir());
    return;
  }
  console.log("");
  console.log(`  ${BOLD}${entries.length} pending feedback submission(s)${RESET}`);
  console.log("");
  const idWidth = Math.max(...entries.map((e) => e.id.length));
  const projWidth = Math.max(
    "project".length,
    ...entries.map((e) => (e.project ?? "(none)").length),
  );
  const repoWidth = Math.max("tracker".length, ...entries.map((e) => repoSlug(entryRepo(e)).length));
  console.log(
    `  ${DIM}${"id".padEnd(idWidth)}  ${"project".padEnd(projWidth)}  ${"tracker".padEnd(repoWidth)}  ${"author".padEnd(4)}  title${RESET}`,
  );
  for (const e of entries) {
    const projLabel = (e.project ?? "(none)").padEnd(projWidth);
    const repoLabel = repoSlug(entryRepo(e)).padEnd(repoWidth);
    const titlePreview = e.title.length > 70 ? `${e.title.slice(0, 67)}...` : e.title;
    console.log(`  ${e.id.padEnd(idWidth)}  ${projLabel}  ${repoLabel}  ${e.author.padEnd(4)}  ${titlePreview}`);
  }
  console.log("");
  console.log(`  ${DIM}Approve with: npx ue-mcp feedback approve <id>${RESET}`);
  console.log(`  ${DIM}Discard with: npx ue-mcp feedback discard <id>${RESET}`);
  console.log("");
}

/** An issue's state through the public API, or null when it cannot be read (offline, rate limited). */
async function issueState(repo: string, number: number): Promise<{ state: string; comments: number } | null> {
  try {
    const res = await fetch(`${githubApiBase()}/repos/${repo}/issues/${number}`, {
      headers: { Accept: "application/vnd.github+json", "User-Agent": "ue-mcp" },
      signal: AbortSignal.timeout(8000),
    });
    if (!res.ok) return null;
    const v = (await res.json()) as { state?: string; comments?: number };
    return { state: typeof v.state === "string" ? v.state : "unknown", comments: typeof v.comments === "number" ? v.comments : 0 };
  } catch {
    return null;
  }
}

/** `feedback list --posted`: every report this machine posted, with each issue's state now (#1996). */
async function cmdListPosted(): Promise<void> {
  const all = readHistory();
  const needle = editorFilter?.toLowerCase();
  const entries = needle ? all.filter((e) => (e.project ?? "").toLowerCase() === needle) : all;
  if (entries.length === 0) {
    info(editorFilter && all.length > 0 ? `No posted feedback from '${editorFilter}'. ${all.length} posted from other editors.` : "No posted feedback recorded on this machine.");
    info(historyPath());
    return;
  }
  const states = await Promise.all(entries.map((e) => issueState(e.repo, e.number)));
  console.log("");
  console.log(`  ${BOLD}${entries.length} posted feedback report(s)${RESET}`);
  console.log("");
  const refs = entries.map((e) => `${e.repo}#${e.number}`);
  const refWidth = Math.max("issue".length, ...refs.map((r) => r.length));
  console.log(`  ${DIM}${"issue".padEnd(refWidth)}  ${"state".padEnd(7)}  ${"replies".padEnd(7)}  ${"posted".padEnd(10)}  ${"as".padEnd(8)}  title${RESET}`);
  entries.forEach((e, i) => {
    const s = states[i];
    const state = s ? s.state : "?";
    const replies = s ? String(s.comments) : "?";
    const title = e.title.length > 60 ? `${e.title.slice(0, 57)}...` : e.title;
    const as = e.author.length > 8 ? `${e.author.slice(0, 7)}.` : e.author;
    console.log(`  ${refs[i].padEnd(refWidth)}  ${state.padEnd(7)}  ${replies.padEnd(7)}  ${e.postedAt.slice(0, 10)}  ${as.padEnd(8)}  ${title}`);
  });
  if (states.some((s) => s === null)) {
    console.log("");
    console.log(`  ${DIM}? means the issue's state could not be read from GitHub just now.${RESET}`);
  }
  console.log("");
  console.log(`  ${DIM}History: ${historyPath()}${RESET}`);
  console.log("");
}

function renderEntry(entry: DeferredFeedback, header?: string): void {
  console.log("");
  if (header) console.log(`  ${header}`);
  console.log(`  ${BOLD}id      ${RESET}${entry.id}`);
  console.log(`  ${BOLD}created ${RESET}${entry.createdAt}`);
  console.log(`  ${BOLD}project ${RESET}${entry.project ?? "(none)"}`);
  console.log(`  ${BOLD}author  ${RESET}${entry.author}`);
  console.log(`  ${BOLD}tracker ${RESET}${repoSlug(entryRepo(entry))}`);
  if (entry.routing) console.log(`  ${BOLD}routing ${RESET}${DIM}${entry.routing}${RESET}`);
  console.log(`  ${BOLD}labels  ${RESET}${entry.labels.join(", ") || "(none)"}`);
  const logged = workaroundLogCount(entry.body);
  console.log(
    `  ${BOLD}log     ${RESET}${logged === 0 ? "no logged execute_python calls" : `${logged} logged execute_python call(s) ${DIM}(approve with --without-log to leave them out)${RESET}`}`,
  );
  console.log(`  ${BOLD}title   ${RESET}${entry.title}`);
  const tooLong = titleTooLong(entry.title);
  if (tooLong) {
    warn(`${tooLong} It cannot be posted until it is shorter.`);
    info(titleFixHint(entry.id));
  }
  console.log("");
  console.log(`  ${BOLD}── BODY ─────────────────────────────────────${RESET}`);
  console.log(entry.body);
  console.log(`  ${BOLD}── END BODY ─────────────────────────────────${RESET}`);
  console.log("");
}

function cmdShow(id: string): void {
  const entry = loadDeferred(id);
  if (!entry) {
    fail(`No pending feedback with id "${id}".`);
    process.exit(1);
  }
  renderEntry(entry);
}

/** Outcome an interactive caller needs to distinguish from a bare success. */
type ApproveOutcome =
  | { kind: "posted"; number: number; url: string; repo: string }
  | { kind: "auth_required"; verification_uri: string; user_code: string }
  | { kind: "repo_unavailable"; repo: string; status: number; manualUrl: string }
  | { kind: "bot_unavailable"; message: string; manualUrl: string }
  | { kind: "title_too_long"; message: string }
  | { kind: "error"; message: string };

/** Where to shorten a saved report's title by hand. */
function titleFixHint(id: string): string {
  return `Edit the "title" field in ${path.join(getPendingDir(), `${id}.json`)}, then approve it again.`;
}

/** Where a deferred entry goes. Entries written before routing existed carry
 *  no repo and keep landing on the core tracker. */
function entryRepo(entry: DeferredFeedback): GitHubRepo {
  return parseRepoSlug(entry.repo) ?? CORE_REPO;
}

async function approveEntry(saved: DeferredFeedback, withoutLog = false): Promise<ApproveOutcome> {
  const entry = withoutLog ? { ...saved, body: stripWorkaroundLog(saved.body) } : saved;
  // The signing service refuses a long title with a bare 422; say which field and by how much (#1995).
  const tooLong = titleTooLong(entry.title);
  if (tooLong) return { kind: "title_too_long", message: tooLong };
  const repo = entryRepo(entry);
  let result: Awaited<ReturnType<typeof submitFeedback>>;
  try {
    result = await submitFeedback(entry.title, entry.body, entry.labels, {
      useBot: entry.author === "bot",
      repo,
    });
  } catch (e) {
    return { kind: "error", message: e instanceof Error ? e.message : String(e) };
  }
  if (result.kind === "auth_required") {
    return { kind: "auth_required", verification_uri: result.verification_uri, user_code: result.user_code };
  }
  if (result.kind === "repo_unavailable") {
    // Left on disk on purpose: the report is still valid, it just needs a
    // different door. The prefilled URL is that door.
    return {
      kind: "repo_unavailable",
      repo: result.repo,
      status: result.status,
      manualUrl: newIssueUrl(repo, entry.title, entry.body),
    };
  }
  if (result.kind === "bot_unavailable") {
    // Anonymous posting is off right now. Same treatment: the entry stays on
    // disk and the user gets a door that always works.
    return {
      kind: "bot_unavailable",
      message: result.message,
      manualUrl: newIssueUrl(repo, entry.title, entry.body),
    };
  }
  deleteDeferred(entry.id);
  deleteFallbackReport(entry.id);
  recordPosted({
    title: entry.title,
    repo: repoSlug(repo),
    number: result.number,
    url: result.url,
    author: result.authoredAs === "user" ? result.authoredBy : "bot",
    project: entry.project,
    savedId: entry.id,
  });
  return { kind: "posted", number: result.number, url: result.url, repo: result.repo };
}

async function cmdApprove(id: string, withoutLog: boolean): Promise<void> {
  const entry = loadDeferred(id);
  if (!entry) {
    fail(`No pending feedback with id "${id}".`);
    process.exit(1);
  }
  console.log("");
  const logged = workaroundLogCount(entry.body);
  if (withoutLog && logged > 0) info(`Leaving out the Session Workaround Log (${logged} call(s)).`);
  info(`Posting ${id} to ${repoSlug(entryRepo(entry))} as ${entry.author === "bot" ? "ue-mcp-feedback bot" : "your GitHub user"}...`);
  const outcome = await approveEntry(entry, withoutLog);
  if (outcome.kind === "title_too_long") {
    fail(`Not posted: ${outcome.message}`);
    info(titleFixHint(id));
    process.exit(1);
  }
  if (outcome.kind === "error") {
    fail(`GitHub POST failed: ${outcome.message}`);
    info(`Entry left on disk; retry with: npx ue-mcp feedback approve ${id}`);
    process.exit(1);
  }
  if (outcome.kind === "repo_unavailable") {
    warn(`${outcome.repo} would not accept the issue (HTTP ${outcome.status}).`);
    console.log(`  ${BOLD}Open it manually:${RESET} ${CYAN}${outcome.manualUrl}${RESET}`);
    info(`Entry left on disk. Discard with: npx ue-mcp feedback discard ${id}`);
    process.exit(1);
  }
  if (outcome.kind === "bot_unavailable") {
    warn(`Anonymous posting is unavailable: ${outcome.message}`);
    console.log(`  ${BOLD}Open it manually:${RESET} ${CYAN}${outcome.manualUrl}${RESET}`);
    info(`Or run \`npx ue-mcp auth\` and re-approve to post as your GitHub user.`);
    info(`Entry left on disk. Discard with: npx ue-mcp feedback discard ${id}`);
    process.exit(1);
  }
  if (outcome.kind === "auth_required") {
    warn("GitHub auth required to post as user.");
    console.log(`  ${BOLD}1.${RESET} Open: ${CYAN}${outcome.verification_uri}${RESET}`);
    console.log(`  ${BOLD}2.${RESET} Enter code: ${BOLD}${YELLOW}${outcome.user_code}${RESET}`);
    console.log(`  ${BOLD}3.${RESET} Authorize, then re-run: npx ue-mcp feedback approve ${id}`);
    info(`Or discard with: npx ue-mcp feedback discard ${id}`);
    process.exit(1);
  }
  ok(`Posted as ${outcome.repo}#${outcome.number} (${outcome.url})`);
  info(`Removed local entry ${id}.`);
  console.log("");
}

async function cmdReview(): Promise<void> {
  const entries = listDeferred();
  if (entries.length === 0) {
    info("No pending feedback submissions.");
    info(getPendingDir());
    return;
  }
  if (!process.stdin.isTTY) {
    fail("`feedback review` requires an interactive terminal. Use list/show/approve/discard for non-interactive workflows.");
    process.exit(1);
  }

  console.log("");
  console.log(`  ${BOLD}Reviewing ${entries.length} pending submission(s).${RESET}`);
  console.log(`  ${DIM}Choices per item: [a]pprove  [d]iscard  [s]kip  [q]uit${RESET}`);

  const rl = readline.createInterface({ input: process.stdin, output: process.stdout });
  const ask = (prompt: string): Promise<string> =>
    new Promise((resolve) => rl.question(prompt, (a) => resolve(a.trim().toLowerCase())));

  let approved = 0;
  let discarded = 0;
  let skipped = 0;
  let quit = false;

  try {
    for (let i = 0; i < entries.length; i++) {
      const entry = entries[i];
      renderEntry(entry, `${BOLD}[${i + 1}/${entries.length}]${RESET}`);

      let action: "a" | "d" | "s" | "q" | null = null;
      while (action === null) {
        const answer = await ask(`  ${BOLD}?${RESET} [a]pprove  [d]iscard  [s]kip  [q]uit > `);
        if (answer === "a" || answer === "approve") action = "a";
        else if (answer === "d" || answer === "discard") action = "d";
        else if (answer === "s" || answer === "skip" || answer === "") action = "s";
        else if (answer === "q" || answer === "quit" || answer === "exit") action = "q";
        else warn(`Unknown choice "${answer}". Type a, d, s, or q.`);
      }

      if (action === "q") { quit = true; break; }

      if (action === "s") {
        info(`Skipped (left on disk).`);
        skipped++;
        continue;
      }

      if (action === "d") {
        if (deleteDeferred(entry.id)) {
          deleteFallbackReport(entry.id);
          ok(`Discarded ${entry.id}.`);
          discarded++;
        } else {
          fail(`Failed to delete ${entry.id}.`);
        }
        continue;
      }

      info(`Posting ${entry.id} to ${repoSlug(entryRepo(entry))} as ${entry.author === "bot" ? "ue-mcp-feedback bot" : "your GitHub user"}...`);
      const outcome = await approveEntry(entry);
      if (outcome.kind === "posted") {
        ok(`Posted as ${outcome.repo}#${outcome.number} (${outcome.url})`);
        approved++;
        continue;
      }
      if (outcome.kind === "repo_unavailable") {
        warn(`${outcome.repo} would not accept the issue (HTTP ${outcome.status}).`);
        console.log(`  ${BOLD}Open it manually:${RESET} ${CYAN}${outcome.manualUrl}${RESET}`);
        info(`Entry left on disk; continuing with the rest of the queue.`);
        skipped++;
        continue;
      }
      if (outcome.kind === "bot_unavailable") {
        warn(`Anonymous posting is unavailable: ${outcome.message}`);
        console.log(`  ${BOLD}Open it manually:${RESET} ${CYAN}${outcome.manualUrl}${RESET}`);
        info(`Entry left on disk; continuing with the rest of the queue.`);
        skipped++;
        continue;
      }
      if (outcome.kind === "auth_required") {
        warn("GitHub auth required to post as user.");
        console.log(`  ${BOLD}1.${RESET} Open: ${CYAN}${outcome.verification_uri}${RESET}`);
        console.log(`  ${BOLD}2.${RESET} Enter code: ${BOLD}${YELLOW}${outcome.user_code}${RESET}`);
        console.log(`  ${BOLD}3.${RESET} Authorize, then re-run: npx ue-mcp feedback review`);
        info(`This entry and any remaining are left on disk. Stopping.`);
        quit = true;
        break;
      }
      if (outcome.kind === "title_too_long") {
        warn(`Not posted: ${outcome.message}`);
        info(titleFixHint(entry.id));
        skipped++;
        continue;
      }
      // outcome.kind === "error"
      fail(`GitHub POST failed: ${outcome.message}`);
      info(`Entry left on disk. Stopping the review loop so you can investigate; re-run to resume.`);
      quit = true;
      break;
    }
  } finally {
    rl.close();
  }

  const leftover = listDeferred().length;
  console.log("");
  console.log(
    `  ${BOLD}Done.${RESET}  approved: ${GREEN}${approved}${RESET}  discarded: ${YELLOW}${discarded}${RESET}  skipped: ${skipped}  remaining: ${leftover}`,
  );
  if (quit && leftover > 0) {
    info(`Re-run with: npx ue-mcp feedback review`);
  }
  console.log("");
}

function cmdDiscard(id: string): void {
  const entry = loadDeferred(id);
  if (!entry) {
    fail(`No pending feedback with id "${id}".`);
    process.exit(1);
  }
  if (deleteDeferred(id)) {
    deleteFallbackReport(id);
    ok(`Discarded ${id} (was: "${entry.title}").`);
  } else {
    fail(`Failed to delete ${id}.`);
    process.exit(1);
  }
}

async function main(argv: string[]): Promise<void> {
  // --editor scopes the deferred store to entries that originated in one of
  // this server's editors. The store itself is user-scoped (feedback files
  // against the ue-mcp tracker, not the project), so the flag is a filter
  // rather than a different location.
  const target = selectProjectOrExit(argv);
  editorFilter = target.label;
  const withoutLog = target.rest.includes("--without-log");
  const posted = target.rest.includes("--posted");
  const args = target.rest.filter((a) => a !== "--without-log" && a !== "--posted");
  const sub = args[0];
  const id = args[1];

  switch (sub) {
    case "mode": {
      const code = runModeSubcommand(FEEDBACK_MODE, id, target);
      if (code !== 0) process.exit(code);
      return;
    }
    case "list":
      if (posted) await cmdListPosted();
      else cmdList();
      return;
    case "show":
      if (!id) { fail("Usage: npx ue-mcp feedback show <id>"); process.exit(1); }
      cmdShow(id);
      return;
    case "approve":
      if (!id) { fail("Usage: npx ue-mcp feedback approve <id> [--without-log]"); process.exit(1); }
      await cmdApprove(id, withoutLog);
      return;
    case "discard":
      if (!id) { fail("Usage: npx ue-mcp feedback discard <id>"); process.exit(1); }
      cmdDiscard(id);
      return;
    case "review":
      await cmdReview();
      return;
    case undefined:
    case "help":
    case "--help":
    case "-h":
      printHelp();
      return;
    default:
      fail(`Unknown subcommand: feedback ${sub}`);
      printHelp();
      process.exit(1);
  }
}

/** Entry point for `ue-mcp feedback <subcommand>`. */
export async function run(argv: string[]): Promise<number | void> {
  try {
    await main(argv);
  } catch (e) {
    console.error(
      `\n  ${RED}Fatal error: ${e instanceof Error ? e.message : e}${RESET}\n`,
    );
    return 1;
  }
}
