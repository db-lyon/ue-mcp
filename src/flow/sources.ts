// @session per-session: The `sources:` one project borrows, read from that project's own config layers.
/**
 * flowkit `sources:` for ue-mcp. A project's ue-mcp.yml can borrow the tasks
 * and flows of another project's ue-mcp.yml, from a git repository or a
 * folder, addressed as `<source>:<name>`:
 *
 *   sources:
 *     studio:
 *       github: acme/studio-flows
 *       tag: v1.4.0
 *
 * Sources load once per session (sessions/session-load.ts). The flow config is
 * read again on every call, so the entries loaded here are layered into it by
 * `loadFlowConfig`, between the plugin layer and the user-global file.
 */
import * as fs from "node:fs";
import * as path from "node:path";
import {
  loadSources,
  type AgentDefinition,
  type FlowDefinition,
  type HostSourceDefinition,
  type LoadedSources,
  type LockMode,
  type ParsedManifest,
  type SourceDefinition,
  type SourceProfile,
  type TaskDefinition,
} from "@db-lyon/flowkit";
import { SourceConfigSchema } from "./schema.js";
import {
  CONFIG_FILE,
  globalConfigPath,
  localConfigPath,
  projectLayerFiles,
  readConfigDoc,
  readGlobalConfigDoc,
  selectedOverlay,
  type ConfigDoc,
} from "../config/ue-mcp-config.js";
import { nearestActions } from "../surface/action-schema.js";
import { warn } from "../core/log.js";

/** The lockfile beside ue-mcp.yml. Committed: it pins every git source to a commit. */
export const SOURCES_LOCKFILE = "ue-mcp-sources.lock";

/** Where fetched sources are kept, under the project folder. Ignored by git. */
export const SOURCES_CACHE_DIR = ".ue-mcp/sources";

/** The .gitignore line that keeps the cache out of the repository. */
export const SOURCES_GITIGNORE_ENTRY = `${SOURCES_CACHE_DIR}/`;

/** Parse a source's ue-mcp.yml with ue-mcp's schema, so `on_editor_loss` and the step fields survive. */
function parseSourceManifest(raw: unknown): ParsedManifest {
  const r = SourceConfigSchema.safeParse(raw);
  if (!r.success) {
    const issues = r.error.issues.map((i) => `  - ${i.path.join(".") || "(root)"}: ${i.message}`);
    throw new Error(`invalid ${CONFIG_FILE}:\n${issues.join("\n")}`);
  }
  return { config: r.data as ParsedManifest["config"] };
}

/**
 * How flowkit reads a ue-mcp source. The `ue-mcp:` and `project:` blocks
 * describe the source's own project and are skipped without a warning;
 * `plugins:` is skipped with one, because a source's plugins are not installed
 * here. Any other key flowkit does not handle is skipped with its own warning.
 */
export const UE_MCP_SOURCE_PROFILE: SourceProfile = {
  manifest: CONFIG_FILE,
  lockfile: SOURCES_LOCKFILE,
  parse: parseSourceManifest,
  sections: {
    "ue-mcp": () => ({ entries: {} }),
    project: () => ({ entries: {} }),
    plugins: () => ({
      entries: {},
      warnings: ["its plugins: are not loaded; install the plugins its flows need in this project"],
    }),
  },
};

/** A local source: a folder on this machine. */
export type LocalSourceDefinition = { path: string; manifest?: string };

export interface SourceLayers {
  /** `sources:` from ue-mcp.yml and the selected ue-mcp.<env>.yml, shared by everyone who clones the project. */
  sources: Record<string, SourceDefinition>;
  /** `sources:` from the user-global file and ue-mcp.local.yml: `path` sources on this machine only. */
  localSources: Record<string, LocalSourceDefinition>;
}

function sourcesOf(doc: ConfigDoc): Record<string, unknown> {
  const s = doc.sources;
  return s && typeof s === "object" && !Array.isArray(s) ? (s as Record<string, unknown>) : {};
}

/**
 * The `sources:` of a project's layers. A later layer replaces a source of the
 * same name whole, so an overlay that changes a pin does not inherit the
 * other pin. A relative `path` in the user-global file is relative to that
 * file's folder; in ue-mcp.local.yml, to the project.
 */
export function readSourceLayers(projectDir: string): SourceLayers {
  const sources: Record<string, SourceDefinition> = {};
  for (const layer of projectLayerFiles(projectDir, selectedOverlay(projectDir))) {
    if (layer.target === "local") continue;
    Object.assign(sources, sourcesOf(readConfigDoc(layer.file)));
  }
  const localSources: Record<string, LocalSourceDefinition> = {};
  const globalDir = path.dirname(globalConfigPath());
  for (const [name, def] of Object.entries(sourcesOf(readGlobalConfigDoc()))) {
    const p = (def as { path?: unknown } | null)?.path;
    localSources[name] = (typeof p === "string" && !path.isAbsolute(p)
      ? { ...(def as object), path: path.resolve(globalDir, p) }
      : def) as LocalSourceDefinition;
  }
  Object.assign(localSources, sourcesOf(readConfigDoc(localConfigPath(projectDir))));
  return { sources, localSources };
}

/** The config handed to `loadSources`: sources only, so the result's entries are the sources' own. */
export interface SourcedConfig {
  sources: Record<string, SourceDefinition>;
  tasks: Record<string, TaskDefinition>;
  flows: Record<string, FlowDefinition>;
  agents: Record<string, AgentDefinition>;
}

export type ProjectSources = LoadedSources<SourcedConfig>;

export interface LoadProjectSourcesOptions {
  /** `auto` by default; `refresh` re-resolves every git source; `frozen` fails on a missing or stale lockfile entry. */
  lock?: LockMode;
  /** Names the registry registered in code, so an alias that shadows one is caught. */
  registeredTasks?: Iterable<string>;
  /** Packages the host loads as sources itself, keyed by source name. */
  hostSources?: Record<string, HostSourceDefinition>;
  /** The profile to load with. Defaults to `UE_MCP_SOURCE_PROFILE`. */
  profile?: SourceProfile;
  /** Load the host sources alone, leaving out the project's `sources:` and its local overrides. */
  hostSourcesOnly?: boolean;
}

/**
 * Load a project's sources: fetch what the lockfile does not have, read each
 * source's ue-mcp.yml and rewrite its names to identities. Without any
 * `sources:`, local source or host source this reads no file beyond the
 * config layers and touches no network.
 */
export async function loadProjectSources(projectDir: string, opts: LoadProjectSourcesOptions = {}): Promise<ProjectSources> {
  const layers = opts.hostSourcesOnly ? { sources: {}, localSources: {} } : readSourceLayers(projectDir);
  const cacheDir = path.join(projectDir, SOURCES_CACHE_DIR);
  try {
    return await loadSources<SourcedConfig>(
      { sources: layers.sources, tasks: {}, flows: {}, agents: {} },
      {
        configDir: projectDir,
        filename: CONFIG_FILE,
        profile: opts.profile ?? UE_MCP_SOURCE_PROFILE,
        localSources: layers.localSources,
        hostSources: opts.hostSources,
        lock: opts.lock ?? "auto",
        cacheDir,
        registeredTasks: opts.registeredTasks,
      },
    );
  } finally {
    ignoreCache(cacheDir);
  }
}

/**
 * Keep fetched sources out of git wherever the load is run from, not only
 * after `init` or `sources update` added the root `.gitignore` entry: once a
 * fetch has made the cache folder, it ignores everything in itself.
 */
function ignoreCache(cacheDir: string): void {
  const file = path.join(cacheDir, ".gitignore");
  try {
    if (fs.existsSync(cacheDir) && !fs.existsSync(file)) fs.writeFileSync(file, "*\n");
  } catch {
    // A read-only checkout: the root .gitignore entry still covers it.
  }
}

/** What a project's sources add to its flow config. */
export interface SourceEntries {
  tasks: Record<string, unknown>;
  flows: Record<string, unknown>;
  /** Every loaded source name (`studio`, `studio:lib`). A host entry named `<source>:<x>` overrides that source's `x`. */
  names: readonly string[];
}

/** The entries a load brought in, or undefined when it loaded no source. */
export function sourceEntriesOf(loaded: ProjectSources | undefined): SourceEntries | undefined {
  // Plugins are host sources. Their flows and tasks stay listed under the flat
  // names they always had (extensions/loader.ts), so their identities are left
  // out here rather than listed twice; the registry still resolves them.
  const names = Object.keys(loaded?.sources ?? {}).filter((n) => loaded!.sources[n].origin.kind !== "host");
  if (!loaded || names.length === 0) return undefined;
  const own = (entries: Record<string, unknown> | undefined): Record<string, unknown> =>
    Object.fromEntries(Object.entries(entries ?? {}).filter(([id]) => names.some((n) => id.startsWith(`${n}:`))));
  return { tasks: own(loaded.config.tasks), flows: own(loaded.config.flows), names };
}

const PATH_REF = /\$\{path\.([^}]+)\}/g;

/**
 * In the host config a bare `${path.x}` means the project folder. Written as
 * `${path.host:x}` it keeps that meaning in an override of a source's task,
 * which runs in the source. The same rewrite flowkit's own merge applies.
 */
function hostPaths(value: unknown): unknown {
  if (typeof value === "string") {
    return value.replace(PATH_REF, (m, ref: string) =>
      ref === "host" || ref.startsWith("host:") || ref.includes(":") ? m : `\${path.host:${ref}}`);
  }
  if (Array.isArray(value)) return value.map(hostPaths);
  if (value && typeof value === "object") {
    const out: Record<string, unknown> = {};
    for (const [k, v] of Object.entries(value)) out[k] = hostPaths(v);
    return out;
  }
  return value;
}

/** The longest loaded source name that prefixes `name`, or undefined. */
function owningSource(name: string, names: readonly string[]): string | undefined {
  let best: string | undefined;
  for (const s of names) {
    if (name.startsWith(`${s}:`) && (!best || s.length > best.length)) best = s;
  }
  return best;
}

/**
 * One host config layer, ready to merge over the sources' entries: bare
 * `${path.x}` made explicit, and every entry named `<source>:<name>` checked
 * to name something that source defines. Throws, naming `file`, on a bad
 * override.
 */
const warnedDropped = new Set<string>();

/**
 * A host layer when the project's sources did not load: an entry that
 * overrides a declared source's task or flow (`studio:bake`) has nothing to
 * merge over, and on its own is usually not a whole definition, so it would
 * fail the schema for every flow. It is dropped, with a warning once per entry.
 */
export function withoutUnloadedOverrides(doc: ConfigDoc, declared: ReadonlySet<string>, file: string): ConfigDoc {
  if (declared.size === 0) return doc;
  const out: ConfigDoc = { ...doc };
  for (const section of ["tasks", "flows"] as const) {
    const own = doc[section];
    if (!own || typeof own !== "object" || Array.isArray(own)) continue;
    const kept: Record<string, unknown> = {};
    for (const [key, def] of Object.entries(own as Record<string, unknown>)) {
      const i = key.indexOf(":");
      if (i > 0 && declared.has(key.slice(0, i))) {
        const id = `${file}\u0000${section}\u0000${key}`;
        if (!warnedDropped.has(id)) {
          warnedDropped.add(id);
          warn("sources", `${file}: ${section}: ignoring "${key}", which overrides source "${key.slice(0, i)}", because that source did not load`);
        }
        continue;
      }
      kept[key] = def;
    }
    out[section] = kept;
  }
  return out;
}

/** Every source name the given config documents declare under `sources:`. */
export function declaredSourceNames(docs: readonly ConfigDoc[]): Set<string> {
  return new Set(docs.flatMap((doc) => Object.keys(sourcesOf(doc))));
}

export function hostLayer(doc: ConfigDoc, entries: SourceEntries, file: string): ConfigDoc {
  const out: ConfigDoc = { ...doc };
  for (const section of ["tasks", "flows"] as const) {
    const own = doc[section];
    if (!own || typeof own !== "object" || Array.isArray(own)) continue;
    const written: Record<string, unknown> = {};
    for (const [key, def] of Object.entries(own as Record<string, unknown>)) {
      const owner = owningSource(key, entries.names);
      if (owner !== undefined) checkOverride(section, key, owner, entries, file);
      written[key] = hostPaths(def);
    }
    out[section] = written;
  }
  return out;
}

function checkOverride(
  section: "tasks" | "flows",
  key: string,
  owner: string,
  entries: SourceEntries,
  file: string,
): void {
  if (key in entries[section]) return;
  const singular = section.slice(0, -1);
  const local = key.slice(owner.length + 1);
  const theirs = Object.keys(entries[section])
    .filter((id) => owningSource(id, entries.names) === owner)
    .map((id) => id.slice(owner.length + 1));
  const near = nearestActions(local, theirs, 3).map((n) => `${owner}:${n}`);
  throw new Error(
    `${file}: ${section}: "${key}" overrides a ${singular} source "${owner}" does not define. `
    + (near.length > 0 ? `Closest: ${near.join(", ")}.` : `It defines no ${section}.`),
  );
}
