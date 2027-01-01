#!/usr/bin/env node
// @session per-session: Reports every project the configured invocation names.
/**
 * `ue-mcp doctor` - diagnose every ue-mcp version source and flag the failure
 * mode nothing else surfaces: a project-local `node_modules/ue-mcp` that
 * silently shadows the global install (npx prefers the local copy, so updating
 * the global one changes nothing the server actually runs). (#550)
 *
 * Read-only: never mutates anything.
 */
import * as fs from "node:fs";
import * as path from "node:path";
import { execSync } from "node:child_process";

import { selectProjectOrExit } from "./editor-flag.js";
import { distTagForVersion, isNewer, npmResolvedLatest } from "../core/version-check.js";
import {
  NPX_AGE_GATE_OVERRIDE,
  UE_MCP_LAUNCH,
  detectMcpClients,
  isNpxCommand,
  liftAgeGateInEntry,
  liftsAgeGate,
  pinnedVersionOf,
  readUeMcpEntry,
  removeUeMcpEntry,
} from "../integrations/mcp-clients/mcp-client-config.js";
import { packageVersion } from "../core/package-root.js";
import { powershellEnv } from "../core/powershell-env.js";
import { findUProject, isUProjectPath, projectDirOf } from "../config/uproject-path.js";
import { RESET, BOLD, DIM, GREEN, RED, CYAN, YELLOW } from "../terminal/ansi.js";
import { cliCommandNames } from "./cli-commands.js";
import type { CliUsage } from "./cli-main.js";
import { defaultPluginDir, installKindOf, resolvePluginDir, type InstallKind } from "../editor/install-marker.js";
import { ProjectContext } from "../config/project.js";
import { projectEpicIntegrations } from "../integrations/epic/project-status.js";
import { describeUnrealMcpServer, type UnrealMcpServerStatus } from "../integrations/epic/unreal-mcp-server.js";
import type { UnrealAssistantStatus } from "../integrations/epic/unreal-assistant.js";
import { UNREAL_CANVAS_BRIDGE_PLUGIN, type UnrealCanvasStatus } from "../integrations/epic/unreal-canvas.js";
import { loadProjectSources, readSourceLayers } from "../flow/sources.js";

export interface DoctorReport {
  selfVersion: string;            // the ue-mcp currently executing this command
  registryLatest: string | null;
  npmGlobal: { version: string | null; dir: string | null };
  localShadow: { version: string; dir: string } | null; // nearest node_modules/ue-mcp from cwd up
  effectiveNpx: string | null;    // what `npx ue-mcp` would run: shadow ?? global ?? registry latest
  /** Where effectiveNpx comes from; with nothing installed npx fetches the registry's latest. */
  effectiveNpxSource?: "local" | "global" | "registry" | null;
  runningServers: Array<{
    pid: number;
    version: string | null;
    script: string;
    /** First project positional; the one a single-editor server drives. */
    project: string | null;
    /** Every project positional, so a multi-editor server reports all of them (#817). */
    projects?: string[];
    servesTarget: boolean;
  }>;
  targetProjectDir: string | null;   // dir of the .uproject doctor is reporting for
  bridgePlugin: { version: string | null; project: string; pluginDir?: string | null; installKind?: InstallKind | null } | null;
  bareNpxConfigs: string[];       // .mcp.json paths using bare `npx ue-mcp`
  /** .mcp.json entries pinned to an exact version, which must match the bridge. */
  pinnedConfigs?: Array<{ config: string; version: string }>;
  /** Client configs whose ue-mcp entry serves a project that is gone or has no bridge. */
  deadClientEntries?: DeadClientEntry[];
  /** npm's release-age gate as this machine's npm applies it, or null when none is set. */
  npmAgeGate?: NpmAgeGate | null;
  /** Client entries whose npx launch that gate refuses for a new release. */
  ageGatedLaunches?: AgeGatedLaunch[];
  /** Epic's Unreal MCP server for the target project; null when its engine has none. */
  unrealMcpServer?: UnrealMcpServerStatus | null;
  /** Epic's Unreal Assistant for the target project, and whether ue-mcp is attached to it. */
  unrealAssistant?: UnrealAssistantStatus | null;
  /** Unreal Canvas for the target project: whether its Bridge is enabled and which ue-mcp ports clash with its own. */
  unrealCanvas?: UnrealCanvasStatus | null;
  /** The project's `sources:` as a frozen load sees them; absent when it declares none. */
  sources?: SourceHealth;
}

export interface SourceHealth {
  /** Why the sources did not load, as the server would warn at startup. */
  error?: string;
  warnings: string[];
}

/**
 * Load a project's sources against the committed lockfile without writing it.
 * Undefined when the project has no `sources:`, so a project without them
 * pays nothing.
 */
export async function collectSourceHealth(projectDir: string): Promise<SourceHealth | undefined> {
  const layers = readSourceLayers(projectDir);
  if (Object.keys(layers.sources).length + Object.keys(layers.localSources).length === 0) return undefined;
  try {
    const loaded = await loadProjectSources(projectDir, { lock: "frozen" });
    return { warnings: loaded.warnings };
  } catch (e) {
    return { error: (e as Error).message, warnings: [] };
  }
}

type EpicStatusFields = Pick<DoctorReport, "unrealMcpServer" | "unrealAssistant" | "unrealCanvas">;

/** Epic's Unreal MCP server, Unreal Assistant and Unreal Canvas for a project, or nulls when it cannot be read. */
function epicStatus(uproject: string | null): EpicStatusFields {
  const none: EpicStatusFields = { unrealMcpServer: null, unrealAssistant: null, unrealCanvas: null };
  if (!uproject) return none;
  try {
    const project = new ProjectContext();
    project.setProject(uproject);
    const epic = projectEpicIntegrations(project);
    return { unrealMcpServer: epic.unrealMcp, unrealAssistant: epic.unrealAssistant, unrealCanvas: epic.unrealCanvas };
  } catch {
    return none;
  }
}

export interface NpmAgeGate {
  npm: string;
  /** min-release-age in days, when this npm applies it. */
  minReleaseAge: number | null;
  /** The before cutoff, when one is set. */
  before: string | null;
  /** Whether NPX_AGE_GATE_OVERRIDE lifts the gate: npm 11.10 and later know the key. */
  overridable: boolean;
}

export interface AgeGatedLaunch {
  client: string;
  config: string;
  /** The package spec the entry runs, e.g. ue-mcp@1.4.11. */
  spec: string;
  /** Whether the entry already carries the override, which this npm cannot honour. */
  lifted: boolean;
}

/** First npm release that knows min-release-age, and so honours the override. */
const NPM_MIN_RELEASE_AGE = "11.10.0";

/**
 * The release-age gate this machine's npm applies to npx, read from
 * `npm config get`. An older npm reads min-release-age from .npmrc without
 * applying it, so only `before` counts there.
 */
export function readNpmAgeGate(query: (cmd: string) => string | null = safeExec): NpmAgeGate | null {
  const npm = query("npm --version");
  if (!npm) return null;
  const values = new Map<string, string>();
  for (const line of (query("npm config get min-release-age before") ?? "").split(/\r?\n/)) {
    const eq = line.indexOf("=");
    if (eq > 0) values.set(line.slice(0, eq).trim(), line.slice(eq + 1).trim());
  }
  const set = (v: string | undefined) => (v && v !== "null" && v !== "undefined" ? v : null);
  const overridable = !isNewer(NPM_MIN_RELEASE_AGE, npm);
  const days = Number(set(values.get("min-release-age")));
  const minReleaseAge = overridable && Number.isFinite(days) && days > 0 ? days : null;
  const before = set(values.get("before"));
  if (minReleaseAge === null && before === null) return null;
  return { npm, minReleaseAge, before, overridable };
}

/**
 * Client entries (this project's and the machine-wide ones) that launch ue-mcp
 * through npx under `gate` without lifting it. npx ignores
 * min-release-age-exclude (npm/cli#9765), so excluding ue-mcp does not help.
 */
export function findAgeGatedLaunches(projectDir: string, gate: NpmAgeGate | null): AgeGatedLaunch[] {
  if (!gate) return [];
  const hits: AgeGatedLaunch[] = [];
  for (const client of detectMcpClients(projectDir)) {
    const entry = readUeMcpEntry(client);
    if (!entry.configured || !isNpxCommand(entry.command)) continue;
    const spec = entry.args.find((a) => a === "ue-mcp" || a.startsWith("ue-mcp@"));
    if (!spec) continue;
    const lifted = liftsAgeGate(entry.args);
    if (lifted && gate.overridable) continue;
    hits.push({ client: client.name, config: client.configPath, spec, lifted });
  }
  return hits;
}

/** Add the override to exactly the given launches. Returns the configs changed. */
export function liftAgeGatedLaunches(projectDir: string, launches: AgeGatedLaunch[]): string[] {
  const changed: string[] = [];
  for (const client of detectMcpClients(projectDir)) {
    if (!launches.some((l) => l.config === client.configPath && !l.lifted)) continue;
    if (liftAgeGateInEntry(client)) changed.push(client.configPath);
  }
  return changed;
}

function describeGate(gate: NpmAgeGate): string {
  return gate.minReleaseAge !== null ? `min-release-age=${gate.minReleaseAge}` : `before=${gate.before}`;
}

export interface DeadClientEntry {
  client: string;
  config: string;
  project: string;
  reason: "project missing" | "no bridge installed";
}

/**
 * Client configs (this project's and the machine-wide ones) whose ue-mcp entry
 * points at a .uproject that no longer exists or no longer has the bridge.
 * An entry that names no project is not judged.
 */
export function findDeadClientEntries(projectDir: string): DeadClientEntry[] {
  const dead: DeadClientEntry[] = [];
  for (const client of detectMcpClients(projectDir)) {
    const entry = readUeMcpEntry(client);
    if (!entry.configured || !entry.project) continue;
    const project = path.resolve(entry.project);
    if (!fs.existsSync(project)) {
      dead.push({ client: client.name, config: client.configPath, project, reason: "project missing" });
    } else if (!resolvePluginDir(path.dirname(project))) {
      dead.push({ client: client.name, config: client.configPath, project, reason: "no bridge installed" });
    }
  }
  return dead;
}

/** Remove exactly the given dead entries. Returns the configs changed. */
export function removeDeadClientEntries(projectDir: string, dead: DeadClientEntry[]): string[] {
  const changed: string[] = [];
  for (const client of detectMcpClients(projectDir)) {
    if (!dead.some((d) => d.config === client.configPath)) continue;
    if (removeUeMcpEntry(client)) changed.push(client.configPath);
  }
  return changed;
}

function safeExec(cmd: string): string | null {
  try {
    return execSync(cmd, { windowsHide: true, encoding: "utf-8", stdio: ["pipe", "pipe", "pipe"], env: powershellEnv() }).trim();
  } catch {
    return null;
  }
}

function readJsonVersion(pkgJsonPath: string): string | null {
  try {
    const raw = fs.readFileSync(pkgJsonPath, "utf-8");
    const v = JSON.parse(raw).version;
    return typeof v === "string" ? v : null;
  } catch {
    return null;
  }
}

function npmGlobal(): { version: string | null; dir: string | null } {
  const root = safeExec("npm root -g");
  if (!root) return { version: null, dir: null };
  const dir = path.join(root, "ue-mcp");
  return { version: readJsonVersion(path.join(dir, "package.json")), dir };
}

/** Walk up from cwd; the first node_modules/ue-mcp is what npx resolves locally. */
export function findLocalShadow(startDir: string): { version: string; dir: string } | null {
  let dir = path.resolve(startDir);
  for (;;) {
    const candidate = path.join(dir, "node_modules", "ue-mcp");
    const pkg = path.join(candidate, "package.json");
    if (fs.existsSync(pkg)) {
      const version = readJsonVersion(pkg);
      if (version) return { version, dir: candidate };
    }
    const parent = path.dirname(dir);
    if (parent === dir) return null;
    dir = parent;
  }
}

/**
 * From a running script path, walk up to the ue-mcp package.json and read its
 * version. Only accepts a package.json whose name is "ue-mcp", so a deleted
 * copy (stale process) returns null rather than picking up an unrelated
 * package.json higher in the tree (e.g. the host project's own).
 */
function versionForScript(scriptPath: string): string | null {
  let dir = path.dirname(scriptPath);
  for (let i = 0; i < 4; i++) {
    const pkg = path.join(dir, "package.json");
    if (fs.existsSync(pkg)) {
      try {
        const parsed = JSON.parse(fs.readFileSync(pkg, "utf-8"));
        if (parsed && parsed.name === "ue-mcp") return typeof parsed.version === "string" ? parsed.version : null;
      } catch { /* keep walking */ }
    }
    const parent = path.dirname(dir);
    if (parent === dir) break;
    dir = parent;
  }
  return null;
}

// First arguments of `ue-mcp <x>` that are NOT a running server: every command
// in the CLI table, plus the help spellings, which are never a project either.
const NON_SERVER_ARGS = new Set([...cliCommandNames(), "--help", "-h", "help"]);

/**
 * Parse a `node .../ue-mcp/dist/index.js <project> [<project>...]` command line
 * into the script path and every project argument. Returns null when the
 * command line is not a running server (a flag/subcommand invocation, or no
 * ue-mcp index.js). Exported for tests. (#550, #817)
 *
 * `project` is the first positional and is what a single-editor report reads.
 * `projects` is all of them, so a server driving several editors is reported
 * as driving several rather than as driving the first one only.
 */
export function parseServerInvocation(
  cmd: string,
): { script: string; project: string | null; projects: string[] } | null {
  const scriptMatch = cmd.match(/([A-Za-z]:[\\/].*?|\/.*?)ue-mcp[\\/]dist[\\/]index\.js/i);
  if (!scriptMatch) return null;
  const script = path.normalize((scriptMatch[1] ?? "") + path.join("ue-mcp", "dist", "index.js"));

  // First argument after index.js decides server-vs-CLI. The char right after
  // "index.js" may be the script path's own closing quote - drop it first.
  const idx = cmd.toLowerCase().indexOf("index.js");
  const rest = cmd.slice(idx + "index.js".length).replace(/^"/, "").trim();
  const tokens = tokenizeArgs(rest);
  const firstArg = (tokens[0] ?? "").trim();
  if (!firstArg || firstArg.startsWith("-") || NON_SERVER_ARGS.has(firstArg)) return null;
  const projects = tokens.filter((t) => !t.startsWith("-"));
  return { script: script.replace(/\\/g, "/"), project: projects[0] ?? null, projects };
}

/** Split a command-line tail into arguments, honouring double quotes. */
function tokenizeArgs(rest: string): string[] {
  const out: string[] = [];
  let current = "";
  let quoted = false;
  let started = false;
  for (const ch of rest) {
    if (ch === '"') {
      quoted = !quoted;
      started = true;
      continue;
    }
    if (!quoted && /\s/.test(ch)) {
      if (started) out.push(current);
      current = "";
      started = false;
      continue;
    }
    current += ch;
    started = true;
  }
  if (started) out.push(current);
  return out.map((t) => t.trim()).filter((t) => t !== "");
}


/** Best-effort scan of running node processes for a ue-mcp server. */
function findRunningServers(): Array<{ pid: number; version: string | null; script: string; project: string | null; projects: string[] }> {
  const out: Array<{ pid: number; version: string | null; script: string; project: string | null; projects: string[] }> = [];
  const selfPid = process.pid;
  let lines: string[] = [];

  if (process.platform === "win32") {
    // PowerShell CIM gives the full command line, which tasklist does not.
    const raw = safeExec(
      'powershell -NoProfile -Command "Get-CimInstance Win32_Process -Filter \\"Name=\'node.exe\'\\" | ForEach-Object { $_.ProcessId.ToString() + \'|\' + $_.CommandLine }"',
    );
    if (raw) lines = raw.split(/\r?\n/);
  } else {
    const raw = safeExec("ps -eo pid=,args=");
    if (raw) lines = raw.split(/\n/).map((l) => l.trim().replace(/^(\d+)\s+/, "$1|"));
  }

  for (const line of lines) {
    if (!line) continue;
    const sep = line.indexOf("|");
    if (sep < 0) continue;
    const pid = parseInt(line.slice(0, sep), 10);
    const cmd = line.slice(sep + 1);
    if (!Number.isFinite(pid) || pid === selfPid) continue;
    // Only count actual servers (index.js <project>), not flag/subcommand
    // invocations. We do NOT require the script to exist on disk: a stale server
    // still running after its node_modules copy was deleted is the single most
    // important thing to surface (version comes back null = "deleted files").
    const parsed = parseServerInvocation(cmd);
    if (!parsed) continue;
    if (out.some((s) => s.pid === pid)) continue;
    out.push({ pid, version: versionForScript(parsed.script), script: parsed.script, project: parsed.project, projects: parsed.projects });
  }
  return out;
}

/** A named .uproject that exists, else the nearest one at or up to three levels above cwd. */
function findUproject(projectArg: string | undefined, cwd: string): string | null {
  const named = projectArg && isUProjectPath(projectArg) ? findUProject(projectArg) : null;
  return named ?? findUProject(cwd, { walkUp: 3 });
}

function bridgePluginVersion(projectArg: string | undefined, cwd: string): NonNullable<DoctorReport["bridgePlugin"]> | null {
  const uproject = findUproject(projectArg, cwd);
  if (!uproject) return null;
  const located = resolvePluginDir(path.dirname(uproject));
  const pluginDir = located?.dir ?? defaultPluginDir(path.dirname(uproject));
  const upluginPath = path.join(pluginDir, "UE_MCP_Bridge.uplugin");
  if (!fs.existsSync(upluginPath)) return { version: null, project: uproject, pluginDir: null, installKind: null };
  const installKind = installKindOf(pluginDir);
  try {
    const parsed = JSON.parse(fs.readFileSync(upluginPath, "utf-8"));
    return { version: typeof parsed.VersionName === "string" ? parsed.VersionName : null, project: uproject, pluginDir, installKind };
  } catch {
    return { version: null, project: uproject, pluginDir, installKind };
  }
}

/**
 * Scan cwd + parents for a .mcp.json that launches the server via bare
 * `npx ue-mcp` (an npx server whose args include "ue-mcp" with no @version pin
 * and no -y) - the configuration that lets a local copy shadow the global one.
 */
export function findBareNpxConfigs(cwd: string): string[] {
  const hits: string[] = [];
  let dir = path.resolve(cwd);
  for (let i = 0; i < 4; i++) {
    const cfg = path.join(dir, ".mcp.json");
    if (fs.existsSync(cfg)) {
      try {
        const parsed = JSON.parse(fs.readFileSync(cfg, "utf-8"));
        const servers = (parsed && typeof parsed === "object" && parsed.mcpServers) || {};
        for (const key of Object.keys(servers)) {
          const s = servers[key] || {};
          const command = String(s.command ?? "");
          const args: string[] = Array.isArray(s.args) ? s.args.map((a: unknown) => String(a)) : [];
          const isNpx = /(^|[\\/])npx(\.cmd)?$/i.test(command) || command.toLowerCase() === "npx";
          const targetsUeMcp = args.some((a) => a === "ue-mcp");
          const pinned = args.some((a) => a.startsWith("ue-mcp@"));
          const selfHealing = args.includes("-y") || args.includes("--yes");
          if (isNpx && targetsUeMcp && !pinned && !selfHealing) { hits.push(cfg); break; }
        }
      } catch { /* ignore malformed config */ }
    }
    const parent = path.dirname(dir);
    if (parent === dir) break;
    dir = parent;
  }
  return hits;
}

/** .mcp.json files from cwd up whose ue-mcp entry pins an exact version. */
export function findPinnedConfigs(cwd: string): Array<{ config: string; version: string }> {
  const hits: Array<{ config: string; version: string }> = [];
  let dir = path.resolve(cwd);
  for (let i = 0; i < 4; i++) {
    const cfg = path.join(dir, ".mcp.json");
    try {
      const parsed = JSON.parse(fs.readFileSync(cfg, "utf-8"));
      const entry = parsed?.mcpServers?.["ue-mcp"];
      const args: string[] = Array.isArray(entry?.args) ? entry.args.map((a: unknown) => String(a)) : [];
      const version = pinnedVersionOf(args);
      if (version) hits.push({ config: cfg, version });
    } catch { /* absent or malformed */ }
    const parent = path.dirname(dir);
    if (parent === dir) break;
    dir = parent;
  }
  return hits;
}

export function collectDoctor(projectArg?: string, cwd: string = process.cwd()): DoctorReport {
  const global = npmGlobal();
  const gate = readNpmAgeGate();
  const shadow = findLocalShadow(cwd);
  const uproject = findUproject(projectArg, cwd);
  const targetProjectDir = uproject ? projectDirOf(uproject) : null;
  const servers = findRunningServers().map((s) => {
    // A server serves the target when ANY of its projects is the target: a
    // multi-editor server driving the project doctor was asked about is
    // serving it, and reporting otherwise reads as "no server is running".
    const candidates = s.projects.length > 0 ? s.projects : [s.project];
    const servesTarget = !!(
      targetProjectDir &&
      candidates.some((p) => {
        return p !== null && projectDirOf(p).toLowerCase() === targetProjectDir.toLowerCase();
      })
    );
    return { ...s, servesTarget };
  });
  const latest = npmResolvedLatest();
  const effectiveNpxSource = shadow ? "local" : global.version ? "global" : latest ? "registry" : null;
  return {
    selfVersion: packageVersion(),
    registryLatest: latest,
    npmGlobal: global,
    localShadow: shadow,
    effectiveNpx: shadow ? shadow.version : global.version ?? latest,
    effectiveNpxSource,
    runningServers: servers,
    targetProjectDir,
    bridgePlugin: uproject
      ? { ...(bridgePluginVersion(projectArg, cwd) ?? { version: null }), project: uproject }
      : null,
    bareNpxConfigs: findBareNpxConfigs(cwd),
    pinnedConfigs: findPinnedConfigs(cwd),
    deadClientEntries: findDeadClientEntries(targetProjectDir ?? cwd),
    npmAgeGate: gate,
    ageGatedLaunches: findAgeGatedLaunches(targetProjectDir ?? cwd, gate),
    ...epicStatus(uproject),
  };
}

function row(label: string, value: string): string {
  return `  ${label.padEnd(16)}${value}`;
}

/**
 * True when `version` is older than the registry's stable `latest`.
 *
 * Every alignment verdict below asks this rather than "differs from latest".
 * A prerelease install is ahead of the stable line, not behind it, so plain
 * inequality would flag a beta tester's entire setup as stale and tell them to
 * update onto an older release.
 */
function behindLatest(version: string | null | undefined, latest: string | null): boolean {
  return !!latest && !!version && isNewer(latest, version);
}

export function formatDoctor(d: DoctorReport): string {
  const latest = d.registryLatest;
  const lines: string[] = [];
  lines.push("");
  lines.push(`  ${BOLD}${CYAN}ue-mcp doctor${RESET}`);
  lines.push("");

  lines.push(row("registry latest:", latest ? `${BOLD}${latest}${RESET}` : `${DIM}(offline)${RESET}`));
  lines.push(row("npm global:", d.npmGlobal.version ?? `${DIM}(not installed)${RESET}`));

  if (d.localShadow) {
    const rel = path.relative(process.cwd(), d.localShadow.dir).replace(/\\/g, "/") || d.localShadow.dir;
    const warn = `${RED}<-- WARN npx runs THIS, not global${RESET}`;
    lines.push(row("local shadow:", `${YELLOW}./${rel} @ ${d.localShadow.version}${RESET}  ${warn}`));
  } else {
    lines.push(row("local shadow:", `${GREEN}none${RESET}`));
  }

  const effLabel = d.effectiveNpx ?? "unknown";
  const effSource = d.effectiveNpxSource === "registry" ? `  ${DIM}(registry latest; nothing installed)${RESET}` : "";
  const effMismatch = behindLatest(d.effectiveNpx, latest);
  lines.push(row("effective (npx):", effMismatch ? `${RED}${effLabel}  (behind latest ${latest})${RESET}` : `${GREEN}${effLabel}${RESET}${effSource}`));

  // Show servers, putting the one serving the target project first and naming
  // the project each serves so an unrelated dev server can't be mistaken for it.
  const servers = [...d.runningServers].sort((a, b) => Number(b.servesTarget) - Number(a.servesTarget));
  if (servers.length === 0) {
    lines.push(row("running server:", `${DIM}none detected${RESET}`));
  } else {
    for (const s of servers) {
      const deleted = s.version === null;
      const v = deleted ? `${RED}deleted files${RESET}` : (s.version as string);
      const names = (s.projects && s.projects.length > 0 ? s.projects : [s.project])
        .filter((p): p is string => !!p)
        .map((p) => path.basename(p.replace(/[\\/]+$/, "")) || p);
      const proj = names.length > 0 ? names.join(", ") : "?";
      const scope = s.servesTarget
        ? names.length > 1
          ? `${BOLD}this project${RESET} ${DIM}(with ${names.length - 1} more: ${proj})${RESET}`
          : `${BOLD}this project${RESET}`
        : `${DIM}${proj}${RESET}`;
      const mismatch = behindLatest(s.version, latest);
      const tag = deleted
        ? `${RED}(running pruned files - relaunch)${RESET}`
        : mismatch
          ? `${RED}(MISMATCH with latest ${latest})${RESET}`
          : `${GREEN}ok${RESET}`;
      lines.push(row("running server:", `${v}  ${DIM}pid ${s.pid}${RESET}  ${scope}  ${tag}`));
    }
  }

  if (d.bridgePlugin) {
    const v = d.bridgePlugin.version ?? `${DIM}(not deployed)${RESET}`;
    const kind = d.bridgePlugin.installKind ? `  ${DIM}${d.bridgePlugin.installKind}${RESET}` : "";
    lines.push(row("bridge plugin:", `${v}${kind}  ${DIM}${path.basename(d.bridgePlugin.project)}${RESET}`));
  }

  const epicMcp = d.unrealMcpServer;
  if (epicMcp) {
    const text = describeUnrealMcpServer(epicMcp);
    lines.push(row("epic mcp:", epicMcp.runsBeside ? `${YELLOW}${text}${RESET}` : `${DIM}${text}${RESET}`));
  }
  const ua = d.unrealAssistant;
  if (ua?.available) {
    lines.push(row("epic assistant:", ua.attached
      ? `${GREEN}ue-mcp attached${RESET}  ${DIM}${ua.configPath}${RESET}`
      : `${DIM}ue-mcp not attached (ue-mcp init --unreal-assistant)${RESET}`));
  }

  const canvas = d.unrealCanvas;
  if (canvas?.bridgeEnabled) {
    const ports = canvas.reservedPorts.map((r) => r.port).join(" and ");
    const by = canvas.enabledBy && canvas.enabledBy !== "uproject" ? ` (through ${canvas.enabledBy})` : "";
    lines.push(row("epic canvas:", canvas.portConflicts.length > 0
      ? `${YELLOW}${UNREAL_CANVAS_BRIDGE_PLUGIN} enabled${by}; it claims ${ports}${RESET}`
      : `${DIM}${UNREAL_CANVAS_BRIDGE_PLUGIN} enabled${by}; it claims ${ports}, which ue-mcp keeps off${RESET}`));
  }

  lines.push("");

  // Facts worth knowing that are not wrong, so they do not spoil the verdict.
  const notes: string[] = [];
  if (epicMcp?.runsBeside && epicMcp.startedBy === "canvas-bridge") {
    notes.push(
      `Epic's Unreal MCP server is set not to auto-start for this project, but the Unreal Canvas Bridge starts it anyway, on ${epicMcp.url}, ` +
      `because the Canvas panel's tools are served from it. \`ue-mcp init --yes --no-unreal-mcp-autostart\` sets the Canvas Bridge's ` +
      `"Always Use a Free MCP Port" too, so the server it starts takes a port the OS picks and ${epicMcp.url} stays free. ` +
      `Disabling UnrealCanvasBridge in the .uproject stops the server altogether.`,
    );
  } else if (epicMcp?.runsBeside) {
    notes.push(
      `Epic's Unreal MCP server starts with this project's editor on ${epicMcp.url}, beside ue-mcp. ` +
      `Both read the same Toolset Registry, so they can run together: ue-mcp reaches every registered toolset too, ` +
      `including ones it has no epic_* action for, through epic(list_toolsets) and epic(call_tool). ` +
      `\`ue-mcp init --yes --no-unreal-mcp-autostart\` stops it starting for this project, and \`--unreal-mcp-port <n>\` moves it.`,
    );
  }

  const problems: string[] = [];
  if (d.localShadow && behindLatest(d.localShadow.version, latest)) {
    problems.push(
      `A project-local node_modules/ue-mcp@${d.localShadow.version} shadows the global install. ` +
      `npx runs it, so global updates do nothing. Fix: remove the dependency from package.json and delete node_modules/ue-mcp, ` +
      `or pin .mcp.json to \`${UE_MCP_LAUNCH}\`. Then run \`ue-mcp update --build\`.`,
    );
  } else if (behindLatest(d.npmGlobal.version, latest)) {
    // No shadow, but the global package is behind latest: a bare `npx ue-mcp`
    // (or any fresh launch) would run an old version next time. This must keep
    // the verdict from claiming "aligned" even when the running server happens
    // to be current (e.g. launched via `npx -y ue-mcp@latest`).
    problems.push(
      `npm global is ${d.npmGlobal.version}, latest is ${latest}. The running server is fine, but the next launch via bare \`npx ue-mcp\` would be stale. ` +
      `Run \`ue-mcp update\` (or npm i -g ue-mcp@latest).`,
    );
  }
  const bridgeVersion = d.bridgePlugin?.version;
  if (bridgeVersion && d.bridgePlugin?.installKind === "binary" && d.effectiveNpx && isNewer(bridgeVersion, d.effectiveNpx)) {
    problems.push(
      `The bridge is ${bridgeVersion}, but a bare \`npx ue-mcp\` runs ${d.effectiveNpx}. ` +
      `Run commands as \`npx ue-mcp@${distTagForVersion(bridgeVersion)} <command>\` to stay on the bridge's channel.`,
    );
  }
  for (const pin of d.pinnedConfigs ?? []) {
    const bridge = d.bridgePlugin?.version;
    if (!bridge || bridge === pin.version) continue;
    const rel = path.relative(process.cwd(), pin.config).replace(/\\/g, "/") || pin.config;
    problems.push(`${rel} pins ue-mcp@${pin.version} but the bridge plugin is ${bridge}. Run \`ue-mcp update\` so both move together.`);
  }
  for (const dead of d.deadClientEntries ?? []) {
    const what = dead.reason === "project missing" ? "no longer exists" : "has no bridge installed";
    problems.push(`${dead.client} (${dead.config}) serves ${dead.project}, which ${what}. Run \`ue-mcp doctor --fix\` to remove the entry.`);
  }
  for (const launch of d.ageGatedLaunches ?? []) {
    const gate = d.npmAgeGate;
    if (!gate) continue;
    problems.push(
      launch.lifted
        ? `${launch.client} (${launch.config}) runs \`npx ${launch.spec}\` under npm's ${describeGate(gate)}, which \`${NPX_AGE_GATE_OVERRIDE}\` cannot lift on npm ${gate.npm}. Update npm to ${NPM_MIN_RELEASE_AGE} or later, or remove before from your npm config.`
        : `${launch.client} (${launch.config}) runs \`npx ${launch.spec}\`, which npm's ${describeGate(gate)} refuses for a release newer than the cutoff, even when ue-mcp is in min-release-age-exclude (npx ignores it). Run \`ue-mcp doctor --fix\` to add \`${NPX_AGE_GATE_OVERRIDE}\` to the launch.`,
    );
  }
  for (const conflict of epicMcp?.portConflicts ?? []) {
    problems.push(`Epic's Unreal MCP server listens on ${epicMcp!.port}, and ${conflict}. Move it with \`ue-mcp init --yes --unreal-mcp-port <n>\`.`);
  }
  for (const conflict of canvas?.portConflicts ?? []) {
    problems.push(
      `This project enables ${UNREAL_CANVAS_BRIDGE_PLUGIN}, and ${conflict}. The two cannot share a port: ` +
      `remove the bridge.port pin or UE_MCP_PORT (ue-mcp then uses the port derived from the project path), ` +
      `and restart the editor so the bridge binds again.`,
    );
  }
  if (ua?.available && ua.attached && ua.shadowedBy) {
    problems.push(`The Unreal Assistant reads ${ua.shadowedBy} first and ignores ${ua.configPath}, where ue-mcp is attached. Add the ue-mcp entry there, or remove that file.`);
  }
  if (d.sources?.error) {
    problems.push(`sources: did not load, so no flow from a source can run: ${d.sources.error} Run \`ue-mcp sources update\` after fixing it.`);
  }
  for (const w of d.sources?.warnings ?? []) notes.push(`sources: ${w}`);
  for (const cfg of d.bareNpxConfigs) {
    const rel = path.relative(process.cwd(), cfg).replace(/\\/g, "/") || cfg;
    problems.push(`${rel} launches with bare \`npx ue-mcp\`. Use \`${UE_MCP_LAUNCH}\` so the server self-heals to latest on each launch.`);
  }

  // The verdict on running servers is scoped to the target project. A server
  // serving a *different* project being on latest tells us nothing about this
  // one, and must not produce a false "aligned".
  const targetServers = d.targetProjectDir ? d.runningServers.filter((s) => s.servesTarget) : d.runningServers;
  for (const s of targetServers) {
    const label = s.servesTarget && d.bridgePlugin ? `for ${path.basename(d.bridgePlugin.project)}` : "(this project)";
    if (s.version === null) {
      problems.push(`Running server (pid ${s.pid}) ${label} is executing pruned/old files - a stale process the file deletion did not kill. Quit your MCP client fully (not --resume) and relaunch so a fresh ${latest ?? "latest"} server spawns.`);
    } else if (behindLatest(s.version, latest)) {
      problems.push(`Running server (pid ${s.pid}) ${label} is ${s.version}, not ${latest}. Quit your MCP client and relaunch to swap it.`);
    }
  }
  if (d.targetProjectDir && targetServers.length === 0 && d.runningServers.length > 0) {
    problems.push(`No running server detected for ${d.bridgePlugin ? path.basename(d.bridgePlugin.project) : "this project"} (other ue-mcp servers are running for different projects). If your client says it's connected, it may be a stale process - quit and relaunch.`);
  }

  if (problems.length === 0) {
    lines.push(`  ${GREEN}✓ Everything aligned.${RESET}`);
  } else {
    lines.push(`  ${BOLD}${YELLOW}Findings${RESET}`);
    for (const p of problems) lines.push(`  ${RED}!${RESET} ${p}`);
  }
  if (notes.length > 0) {
    lines.push("");
    lines.push(`  ${BOLD}${CYAN}Notes${RESET}`);
    for (const n of notes) lines.push(`  ${CYAN}i${RESET} ${n}`);
  }
  lines.push("");
  return lines.join("\n");
}

export const usage: CliUsage = {
  usage: "ue-mcp doctor [project.uproject] [flags]",
  summary: "Report what is installed and running.",
  strict: true,
  flags: [
    { name: "--fix", description: "Remove MCP client entries that point at nothing, and lift npm's release-age gate from npx launches" },
    { name: "--editor", value: "<name-or-path>", description: "Target one of the editors this server drives" },
  ],
};

/** Entry point for `ue-mcp doctor [project.uproject] [--editor <name-or-path>]`. */
export async function run(argv: string[]): Promise<number | void> {
  const target = selectProjectOrExit(argv, { positional: true });
  const projectArg = target.projectPath;
  const report = collectDoctor(projectArg);
  if (report.targetProjectDir) report.sources = await collectSourceHealth(report.targetProjectDir);
  console.log(formatDoctor(report));
  if (!target.rest.includes("--fix")) return;
  const dir = report.targetProjectDir ?? process.cwd();
  const removed = removeDeadClientEntries(dir, report.deadClientEntries ?? []);
  for (const config of removed) console.log(`  ${GREEN}Removed the ue-mcp entry from ${config}${RESET}`);
  // A removed entry is gone, so it is not lifted as well.
  const gated = (report.ageGatedLaunches ?? []).filter((l) => report.npmAgeGate?.overridable && !removed.includes(l.config));
  const lifted = liftAgeGatedLaunches(dir, gated);
  for (const config of lifted) console.log(`  ${GREEN}Added ${NPX_AGE_GATE_OVERRIDE} to the ue-mcp launch in ${config}${RESET}`);
  if (removed.length + lifted.length > 0) console.log("");
}
