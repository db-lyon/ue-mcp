// @session per-session: Turns one project's installed plugins into flowkit host sources.
/**
 * Installed plugins load through flowkit as host sources, beside the
 * project's own `sources:`, in one `loadSources` call. ue-mcp still resolves
 * each package, checks it is not superseded and that this server is new
 * enough, and validates its manifest (extensions/loader.ts). flowkit then
 * reads the plugin's tasks and flows under the source name, resolves each
 * task's class path inside the package, and gives every task the plugin runs
 * the plugin's settings and secrets through `contextFor`.
 *
 * Old flat names stay: `meshy.generate` is an alias of
 * `ue-mcp-meshy:meshy.generate`, and the first plugin to claim a name keeps it.
 */
import * as path from "node:path";
import type { FlowDefinition, LoadedSource, SourceProfile, TaskDefinition } from "@db-lyon/flowkit";
import { warn } from "../core/log.js";
import { UE_MCP_SOURCE_PROFILE } from "../flow/sources.js";
import { PluginManifestSchema, type PluginManifest } from "./manifest.js";
import { readNativeModulesState, syncNativeModule } from "./native-deploy.js";
import { conflictMessages, installSkillSet, recordedSkillVersion } from "./skills.js";
import { pluginSkillsRoot } from "./skill-file.js";
import type { PluginSecrets } from "./plugin-secrets.js";

/**
 * The source name of a plugin package: `ue-mcp-meshy` stays as it is,
 * `@studio/ue-mcp-x` becomes `studio-ue-mcp-x`. Deterministic, so identities
 * (`ue-mcp-meshy:meshy.generate`) are stable across loads and machines.
 */
export function pluginSourceName(pkgName: string): string {
  return pkgName.replace(/^@/, "").replace(/\//g, "-").replace(/[^A-Za-z0-9_-]/g, "-");
}

/** What one active plugin brings to the sources load. */
export interface PluginSourceInfo {
  /** The npm package name. */
  pkgName: string;
  version: string;
  pkgDir: string;
  /** Manifest file name inside the package (`ue-mcp.plugin.yml`). */
  manifestFile: string;
  /** The manifest after validation dropped what it refused. */
  manifest: PluginManifest;
  /** The flows the project's group toggles leave on. */
  enabledFlows: string[];
  /** The plugin's settings: its defaults with the project's `pluginConfig.<slug>` over them, frozen. */
  config: Readonly<Record<string, unknown>>;
  secrets: PluginSecrets;
}

/** The class-path files tried inside a plugin package, in order. */
export function pluginClassPathCandidates(classPath: string): string[] {
  return [
    path.join("dist", `${classPath}.js`),
    path.join("dist", "tasks", `${classPath}.js`),
    `${classPath}.js`,
    path.join("dist", classPath, "index.js"),
  ];
}

/** flowkit's own candidates, for the project's `sources:`. */
function sourceClassPathCandidates(classPath: string): string[] {
  return [`${classPath}.ts`, `${classPath}.js`, path.join(classPath, "index.ts"), path.join(classPath, "index.js")];
}

/**
 * The flows a plugin contributes: those its group toggles leave on, each
 * rolling back on failure when it has more than one step, unless the manifest
 * says otherwise. The same definitions are listed under their flat names and
 * read by flowkit under the plugin's source name.
 */
export function pluginFlows(info: Pick<PluginSourceInfo, "manifest" | "enabledFlows">): Record<string, FlowDefinition> {
  const flows: Record<string, FlowDefinition> = {};
  for (const name of info.enabledFlows) {
    const def = info.manifest.flows[name];
    const stepCount = Object.keys(def.steps).length;
    flows[name] = {
      description: def.description,
      steps: def.steps as FlowDefinition["steps"],
      rollback_on_failure: def.rollback_on_failure ?? (stepCount > 1 ? true : undefined),
    };
  }
  return flows;
}

/** A plugin's tasks and flows as a source manifest. */
function pluginEngineConfig(info: PluginSourceInfo): { tasks: Record<string, TaskDefinition>; flows: Record<string, FlowDefinition> } {
  const tasks: Record<string, TaskDefinition> = {};
  for (const [name, entry] of Object.entries(info.manifest.tasks)) {
    tasks[name] = { class_path: entry.class_path, description: entry.description, group: info.pkgName, options: {} };
  }
  return { tasks, flows: pluginFlows(info) };
}

/** Each old flat task name, as an alias of its identity in the plugin's source. */
function flatAliases(source: string, info: PluginSourceInfo): Record<string, string> {
  const aliases: Record<string, string> = {};
  for (const name of Object.keys(info.manifest.tasks)) aliases[name] = `${source}:${name}`;
  return aliases;
}

/**
 * Follow a package update made outside `ue-mcp plugin update` (an `npm install`
 * that moved the version): reinstall the plugin's skills and redeploy its
 * native module, each only when an earlier install recorded another version.
 * A plugin installed without a record (plain `npm install`) is left to
 * `ue-mcp plugin install`, and a skill the user deleted stays deleted until
 * the version changes. Called for plugins that loaded, never for one skipped.
 */
export function syncPlugin(projectDir: string, info: PluginSourceInfo): void {
  const recordedSkills = recordedSkillVersion(projectDir, info.pkgName);
  if (recordedSkills !== undefined && recordedSkills !== info.version) {
    try {
      const skillsRoot = pluginSkillsRoot(info.pkgDir);
      for (const line of conflictMessages(installSkillSet(projectDir, info.pkgName, skillsRoot, info.version))) warn("plugin", `${info.pkgName}: ${line}`);
    } catch (e) {
      warn("plugin", `${info.pkgName}: skills were not synced: ${(e as Error).message}`);
    }
  }
  const native = info.manifest.nativeModule;
  const recordedNative = readNativeModulesState(projectDir)[info.pkgName];
  if (native && recordedNative) {
    try {
      const deployed = syncNativeModule(projectDir, info.pkgName, info.pkgDir, native, info.version);
      if (deployed) {
        warn("plugin", `${info.pkgName}: deployed native module ${native.uePluginName} ${info.version} (${deployed.filesCopied} files); rebuild the editor target to load it`);
      }
    } catch (e) {
      warn("plugin", `${info.pkgName}: native module ${native.uePluginName} was not deployed: ${(e as Error).message}`);
    }
  }
}

/**
 * The profile one project's sources load with: ue-mcp's own for its
 * `sources:`, and for each plugin source its manifest's tasks and flows,
 * class paths under `dist/`, and its settings and secrets in every task's
 * context. There is no `onSourceReady`: flowkit calls it before ue-mcp knows
 * whether the plugin's classes resolve, so the loader runs `syncPlugin` itself
 * for each plugin that ends up active.
 *
 * The manifest keys beyond `tasks` and `flows` (`inject`, `provides`,
 * `nativeModule`, `ui` and the rest) have handlers that add nothing: ue-mcp
 * builds its tool surface from the validated manifest, because an injected
 * or provided action is an MCP action with a schema and a collision rule of
 * its own, not a flowkit entry. The `actionPrefix` handler, which every
 * manifest has, carries the plugin's flat-name aliases.
 */
export function pluginSourceProfile(plugins: ReadonlyMap<string, PluginSourceInfo>): SourceProfile {
  const pluginOf = (source: LoadedSource): PluginSourceInfo | undefined =>
    source.origin.kind === "host" ? plugins.get(source.name) : undefined;
  const pluginRoots = new Set([...plugins.values()].map((p) => path.resolve(p.pkgDir)));

  const sections: NonNullable<SourceProfile["sections"]> = { ...UE_MCP_SOURCE_PROFILE.sections };
  for (const key of Object.keys(PluginManifestSchema.shape)) {
    if (key === "tasks" || key === "flows" || sections[key]) continue;
    sections[key] = (_entries, source) => {
      const info = pluginOf(source);
      // A project source's ue-mcp.yml may hold `guards:` too; like a key with no handler, it is not loaded.
      if (!info) return { entries: {}, warnings: [`ignoring manifest key "${key}"`] };
      return key === "actionPrefix" ? { entries: {}, aliases: flatAliases(source.name, info) } : { entries: {} };
    };
  }

  return {
    ...UE_MCP_SOURCE_PROFILE,
    sections,
    aliasConflicts: "first-wins",
    parse: (raw, source) => {
      const info = pluginOf(source);
      return info ? { config: pluginEngineConfig(info) } : UE_MCP_SOURCE_PROFILE.parse!(raw, source);
    },
    classPathCandidates: (classPath, root) =>
      pluginRoots.has(path.resolve(root)) ? pluginClassPathCandidates(classPath) : sourceClassPathCandidates(classPath),
    contextFor: (source) => {
      const info = pluginOf(source);
      return info ? { config: info.config, secrets: info.secrets } : undefined;
    },
  };
}
