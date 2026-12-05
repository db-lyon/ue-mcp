// @session per-session: Lists and updates the sources of the project in the working directory.
/**
 * `ue-mcp sources list|update` - the project's `sources:` from a terminal.
 *
 *   list            each source, where it comes from, its pin, the commit it is
 *                   locked to, and every warning the load gave. Read-only: a
 *                   source missing from the lockfile fails it, pointing at update
 *   update [name]   resolve every git source again (or only `name`) and write
 *                   ue-mcp-sources.lock
 *
 * `--frozen` is for CI: list fails on a missing or stale lockfile entry, as
 * it always does, without the hint. The server loads sources the same way at
 * startup, so a source changed here takes effect when ue-mcp restarts.
 */
import * as fs from "node:fs";
import * as path from "node:path";
import type { LoadedSource, LockMode } from "@db-lyon/flowkit";
import type { CliUsage } from "./cli-main.js";
import { findPluginProject } from "../extensions/plugin-install.js";
import { ensureGitignoreEntry } from "./init-core.js";
import {
  loadProjectSources,
  readSourceLayers,
  SOURCES_GITIGNORE_ENTRY,
  SOURCES_LOCKFILE,
  type ProjectSources,
} from "../flow/sources.js";
import { BOLD, DIM, RED, RESET, YELLOW } from "../terminal/ansi.js";

export const usage: CliUsage = {
  usage: "ue-mcp sources <list|update> [name] [flags]",
  summary:
    "List or update the sources: of the project in the working directory.\n" +
    "  list           Each source, where it comes from, its pin and locked commit, and any warnings\n" +
    `  update [name]  Resolve every git source again, or only name, and write ${SOURCES_LOCKFILE}`,
  strict: true,
  flags: [
    { name: "--frozen", description: "Fail on a missing or stale lockfile entry and never write the lockfile (for CI)" },
    { name: "--json", description: "Print JSON only" },
  ],
};

export interface SourceRow {
  name: string;
  kind: LoadedSource["origin"]["kind"];
  from: string;
  pin?: string;
  commit?: string;
}

/** One row per loaded source, nested ones included, in load order. */
export function sourceRows(loaded: ProjectSources): SourceRow[] {
  return Object.values(loaded.sources).map((s) => ({
    name: s.name,
    kind: s.origin.kind,
    from: s.origin.kind === "git" ? s.origin.url : s.origin.path,
    pin: s.origin.kind === "git" ? s.origin.pin : undefined,
    commit: s.commit,
  }));
}

/**
 * Drop the lockfile entries of `name` and the sources nested in it, so the
 * next `auto` load resolves only those again. False when the lockfile has none.
 */
export function forgetLockEntries(projectDir: string, name: string): boolean {
  const file = path.join(projectDir, SOURCES_LOCKFILE);
  if (!fs.existsSync(file)) return false;
  const data = JSON.parse(fs.readFileSync(file, "utf-8")) as { sources?: Record<string, unknown> };
  const sources = data.sources ?? {};
  const doomed = Object.keys(sources).filter((chain) => chain === name || chain.startsWith(`${name}:`));
  if (doomed.length === 0) return false;
  for (const chain of doomed) delete sources[chain];
  fs.writeFileSync(file, `${JSON.stringify(data, null, 2)}\n`);
  return true;
}

function printRows(loaded: ProjectSources): void {
  const rows = sourceRows(loaded);
  if (rows.length === 0) {
    console.log("  No sources. Add a sources: key to ue-mcp.yml to borrow another project's flows.");
  }
  for (const r of rows) {
    const pin = r.pin ? ` ${DIM}(${r.pin})${RESET}` : "";
    const commit = r.commit ? ` ${DIM}@ ${r.commit.slice(0, 12)}${RESET}` : "";
    console.log(`  ${BOLD}${r.name}${RESET}  ${r.kind} ${r.from}${pin}${commit}`);
  }
  for (const w of loaded.warnings) console.log(`  ${YELLOW}warning:${RESET} ${w}`);
}

export async function run(argv: string[]): Promise<number> {
  const json = argv.includes("--json");
  const frozen = argv.includes("--frozen");
  const [sub, name, ...extra] = argv.filter((a) => !a.startsWith("-"));
  const fail = (message: string): number => {
    if (json) console.log(JSON.stringify({ ok: false, error: message }));
    else console.error(`  ${RED}${message}${RESET}`);
    return 1;
  };
  if (sub !== "list" && sub !== "update") return fail(`Unknown subcommand '${sub ?? ""}'. Use list or update.`);
  if (extra.length > 0 || (sub === "list" && name !== undefined)) return fail(`Unexpected argument '${extra[0] ?? name}'.`);
  if (sub === "update" && frozen) return fail("update writes the lockfile, so it cannot run --frozen.");

  let projectDir: string;
  try {
    projectDir = findPluginProject(process.cwd()).projectDir;
  } catch (e) {
    return fail((e as Error).message);
  }

  // list only reads: it never writes the lockfile, and a source missing from it is reported, not resolved.
  let lock: LockMode = "frozen";
  if (sub === "update") {
    lock = "auto";
    if (name === undefined) lock = "refresh";
    else {
      const layers = readSourceLayers(projectDir);
      if (!(name in layers.sources)) {
        return fail(`'${name}' is not in the sources: of ${path.join(projectDir, "ue-mcp.yml")}.`);
      }
      forgetLockEntries(projectDir, name);
    }
  }

  let loaded: ProjectSources;
  try {
    loaded = await loadProjectSources(projectDir, { lock });
  } catch (e) {
    const hint = sub === "list" && !frozen
      ? ` Run \`ue-mcp sources update\` to resolve the sources and write ${SOURCES_LOCKFILE}.`
      : "";
    return fail(`${(e as Error).message}${hint}`);
  }
  if (sub === "update" && Object.values(loaded.sources).some((s) => s.origin.kind === "git")) {
    ensureGitignoreEntry(projectDir, SOURCES_GITIGNORE_ENTRY);
  }

  if (json) {
    console.log(JSON.stringify({ ok: true, sources: sourceRows(loaded), warnings: loaded.warnings }));
  } else {
    printRows(loaded);
    if (sub === "update") console.log(`  ${DIM}Restart ue-mcp for a running server to use the update.${RESET}`);
  }
  return 0;
}
