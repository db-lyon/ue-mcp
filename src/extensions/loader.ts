// @session per-session: Loads each project's plugins into that session's graph.
import * as fs from "node:fs";
import type { GuardDeclarations } from "../flow/guard-schema.js";
import * as path from "node:path";
import { TaskRegistry, type TaskConstructor, type TaskDefinition, type FlowDefinition, type SourceProfile } from "@db-lyon/flowkit";
import type { ToolDef } from "../surface/tool-types.js";
import type { PluginEntry } from "../flow/schema.js";
import { warn, info } from "../core/log.js";
import {
  loadManifest,
  pluginVersionRefusal,
  type PluginManifest,
  type ManifestInjectAction,
  type ManifestProvidedAction,
} from "./manifest.js";
import { bridgeTaskClass } from "../flow/task-factory.js";
import {
  flatContractShape,
  recordedSpecsProblems,
  type HandlerSpecs,
  type RecordedHandlerSpecs,
} from "../surface/handler-spec.js";
import type { NativeContractExtras } from "./native-contract.js";
import { resolvePackage, type ResolvedPackage } from "./resolver.js";
import {
  supersededByName,
  supersededByUePlugin,
  supersededMessage,
  type SupersededPlugin,
} from "./superseded.js";
import { mergeInjectionsIntoTool, type InjectionPlan } from "./injection.js";
import { buildProvidedTool, type ProvisionPlan } from "./provision.js";
import { readDeployedBridgeApiVersion } from "./bridge-api.js";
import { resolveServerImportsToSelf } from "./self-resolve.js";
import { pathInPackage } from "./package-paths.js";
import { requiredFieldNames, requiringParams, reservedParamName, reservedParamReason } from "./manifest-params.js";
import { ROUTING_PARAM_NAMES } from "../surface/routing-params.js";
import {
  partitionFlowsByGroup,
  runtimeConfigFor,
  type PluginConfigMap,
} from "./plugin-groups.js";
import { deepFreeze, mergePluginConfig, pluginOverrides } from "./plugin-settings.js";
import { actionVisibility, type ManifestUiButton } from "./manifest.js";
import { appToolName, loadPluginViews, type PluginActionRef, type PluginUiRecord, type PluginUiView } from "./plugin-ui.js";
import { loadPluginSecrets, type PluginSecrets } from "./plugin-secrets.js";
import { pluginFlows, pluginSourceName, pluginSourceProfile, syncPlugin, type PluginSourceInfo } from "./plugin-sources.js";
import { registeredTaskNames } from "../flow/registry.js";
import { loadProjectSources, readSourceLayers, SOURCES_LOCKFILE, type LoadProjectSourcesOptions, type ProjectSources } from "../flow/sources.js";

/** Per-plugin record surfaced to the `plugins` introspection category. */
export interface PluginRecord {
  name: string;
  version: string;
  actionPrefix: string;
  pkgDir: string;
  manifestPath: string;
  minServerVersion?: string;
  uePluginDependency?: string;
  /** Final injected action names, by category. */
  injected: Record<string, string[]>;
  /** Categories this plugin contributes as new top-level MCP tools. Map
   *  category name -> action names provided. */
  provided: Record<string, string[]>;
  /** Knowledge files attached, by category. */
  knowledge: Record<string, string>;
  /** Plugin-supplied flow names. */
  flows: string[];
  /** Plugin-supplied task names registered in the flow registry. */
  tasks: string[];
  /** Validation status: "active" if loaded; anything else means skipped. */
  status: "active" | "skipped";
  statusReason?: string;
  /** Units the manifest declared that did not survive validation, while the
   *  rest of the plugin loaded. `"<manifest path>: <reason>"` each. Present
   *  and non-empty means the plugin is active but narrower than authored. */
  degraded: string[];
  /** The manifest's `displayName`, what a client shows instead of the package name. */
  displayName?: string;
  /** Names of the secrets the manifest declares (never their values). */
  secrets?: string[];
  /** The plugin's views, row buttons and callable actions; set on an active plugin. */
  ui?: PluginUiRecord;
}

export interface PluginLoadResult {
  /** Tools with plugin actions merged into target categories. */
  tools: ToolDef[];
  /** Per-plugin records for introspection. */
  records: PluginRecord[];
  /** Task constructors to register with the flow registry. */
  taskRegistrations: Array<{ name: string; ctor: TaskConstructor }>;
  /** Plugin-contributed task definitions to merge into the FlowConfig. */
  taskDefs: Record<string, TaskDefinition>;
  /** Plugin-contributed flow definitions to merge into the FlowConfig. */
  flowDefs: Record<string, FlowDefinition>;
  /**
   * Guards each plugin declared, keyed by the plugin that declared them.
   *
   * Kept per plugin rather than merged, so a guard that cannot be built names
   * the manifest to open, and so two plugins choosing the same guard name are
   * distinguishable rather than one silently replacing the other.
   */
  guardsByPlugin: Array<{ plugin: string; guards: GuardDeclarations }>;
  /** Task names per plugin, so a name that used to mean "guard" can be refused. */
  taskNamesByPlugin: Array<{ plugin: string; taskNames: string[] }>;
  /** Per-category markdown to append to AI-facing docs. */
  knowledgeByCategory: Record<string, string[]>;
  /**
   * The project's `sources:` and its active plugins, loaded through flowkit in
   * one call. Undefined without a project, or when nothing could load.
   */
  sources?: ProjectSources;
  /** The profile `sources` loaded with; a registry over them uses it too. */
  sourceProfile: SourceProfile;
}

export interface PluginLoadOptions {
  /** Prefixes the sources' log lines, to say which editor they are about. */
  label?: string;
  /**
   * Load without touching the project or the network: the plugins load as
   * sources alone, without the project's `sources:` (so nothing is fetched)
   * and without writing the lockfile, failures stay quiet, and no plugin's
   * skills or native module are synced. For a caller that only reads the
   * surface while a server may be starting on the same project.
   */
  readOnly?: boolean;
}

const EMPTY_RESULT: Omit<PluginLoadResult, "sourceProfile"> = {
  tools: [],
  records: [],
  taskRegistrations: [],
  taskDefs: {},
  flowDefs: {},
  guardsByPlugin: [],
  taskNamesByPlugin: [],
  knowledgeByCategory: {},
};

/**
 * Main plugin loading entry point. Walks the user's `plugins:` array, resolves
 * each package from node_modules, loads its manifest and validates it. The
 * active plugins then load through flowkit as host sources, in the same call
 * as the project's `sources:`, which resolves their task classes. Last, the
 * injection and provision plans are computed.
 *
 * Failures are isolated per-plugin: a broken plugin is skipped with a loud
 * warning, never partially injected.
 */
export async function loadPlugins(
  tools: ToolDef[],
  entries: PluginEntry[],
  projectDir: string | undefined,
  serverVersion: string,
  pluginConfig?: PluginConfigMap,
  opts: PluginLoadOptions = {},
): Promise<PluginLoadResult> {
  if (!projectDir) {
    if (entries && entries.length > 0) {
      warn("plugin", `'plugins:' set in ue-mcp.yml but no project directory is loaded - plugins will not load. Pass the .uproject path as a server argument.`);
    }
    return { ...EMPTY_RESULT, tools, sourceProfile: pluginSourceProfile(new Map()) };
  }
  if (!entries || entries.length === 0) {
    const { sources, profile } = await loadPluginSources(tools, projectDir, [], pluginConfig, opts);
    return { ...EMPTY_RESULT, tools, sources, sourceProfile: profile };
  }

  const builtInCategories = new Set(tools.map((t) => t.name));
  const bridgeApiVersion = readDeployedBridgeApiVersion(projectDir);
  const records: PluginRecord[] = [];
  const taskRegistrations: Array<{ name: string; ctor: TaskConstructor }> = [];
  const taskDefs: Record<string, TaskDefinition> = {};
  const flowDefs: Record<string, FlowDefinition> = {};
  const guardsByPlugin: Array<{ plugin: string; guards: GuardDeclarations }> = [];
  const taskNamesByPlugin: Array<{ plugin: string; taskNames: string[] }> = [];
  const knowledgeByCategory: Record<string, string[]> = {};
  // For each category, accumulate injection plans across all plugins.
  const plansByCategory = new Map<string, InjectionPlan[]>();
  // Provided categories: first writer wins. Tracks the owning plugin name
  // so cross-plugin collisions surface as skip reasons on the loser.
  const provisionByCategory = new Map<string, ProvisionPlan>();
  // What each active plugin brings to the UI routes, finished once every tool is built.
  const appByPlugin = new Map<string, {
    manifest: PluginManifest;
    appCategory: string;
    appActions: ProvisionPlan["spec"]["actions"];
    views: PluginUiView[];
    buttons: ManifestUiButton[];
  }>();

  const active: ActiveLoad[] = [];
  for (const entry of entries) {
    const record = await loadOne(
      entry,
      projectDir,
      serverVersion,
      builtInCategories,
      bridgeApiVersion,
    );
    records.push(record.record);
    if (record.record.status === "active" && record.payload) active.push({ record: record.record, payload: record.payload });
  }

  const { sources, profile, plugins } = await loadPluginSources(tools, projectDir, active, pluginConfig, opts);
  // Plugin task name to the plugin that registered it first, and the names
  // built-in tasks and actions hold, which no plugin task name replaces.
  const flatOwners = new Map<string, string>();
  const reservedNames = new Set(registeredTaskNames(tools));

  for (const record of active) {
    const { manifest, pkg, nativeSpecs, views, buttons } = record.payload;
    // A plugin whose task classes did not resolve was skipped by loadPluginSources.
    const loaded = plugins.get(pkg.name);
    if (!loaded) continue;
    const { taskCtors, disabledFlows } = loaded;
    const enabledFlows = loaded.info.enabledFlows;

    // Actions without `model` visibility go on a hidden tool of their own, so
    // no strategy advertises them; only a view of this plugin reaches them.
    const appCategory = appToolName(manifest.actionPrefix);
    const appActions: ProvisionPlan["spec"]["actions"] = {};
    const addAppAction = (unit: string, name: string, spec: ProvisionPlan["spec"]["actions"][string]): void => {
      if (appActions[name]) {
        record.record.degraded.push(`${unit}: app-only action '${name}' is declared twice`);
        warn("plugin", `${pkg.name}: dropped ${unit} - app-only action '${name}' is declared twice`);
        return;
      }
      const ctor = taskCtors.get(spec.task);
      if (!ctor) return;
      appActions[name] = spec;
      const dispatchName = `${appCategory}.${name}`;
      taskRegistrations.push({ name: dispatchName, ctor: requiringParams(ctor, dispatchName, requiredFieldNames(spec.schema)) });
    };
    const modelVisible = (spec: { visibility?: readonly ("model" | "app")[] }): boolean => actionVisibility(spec).includes("model");
    for (const [category, actions] of Object.entries(manifest.inject)) {
      for (const [bare, spec] of Object.entries(actions)) {
        if (modelVisible(spec)) continue;
        addAppAction(`inject.${category}.${bare}`, bare, spec);
        delete actions[bare];
      }
      if (Object.keys(actions).length === 0) delete manifest.inject[category];
    }
    for (const [category, provided] of Object.entries(manifest.provides)) {
      for (const [action, spec] of Object.entries(provided.actions)) {
        if (modelVisible(spec)) continue;
        addAppAction(`provides.${category}.actions.${action}`, action, spec);
        delete provided.actions[action];
      }
      if (Object.keys(provided.actions).length === 0) delete manifest.provides[category];
    }
    appByPlugin.set(pkg.name, { manifest, appCategory, appActions, views, buttons });

    // Register each task constructor under its identity (`<source>:<task>`),
    // which is this plugin's alone, and under the plugin task name, which the
    // first plugin to claim it keeps (flowkit's alias for it warns about the
    // later one). The task's class_path is that name. A manifest class_path is
    // a file path inside the plugin package: two plugins may both say
    // `tasks/Generate`, so registering it globally let one class replace the other.
    const ownName = (task: string): string => (flatOwners.get(task) === pkg.name ? task : `${loaded.source}:${task}`);
    for (const [pluginTaskName, ctor] of taskCtors) {
      const taskEntry = manifest.tasks[pluginTaskName];
      if (!taskEntry) continue;
      taskRegistrations.push({ name: `${loaded.source}:${pluginTaskName}`, ctor });
      if (flatOwners.has(pluginTaskName) || reservedNames.has(pluginTaskName)) {
        record.record.degraded.push(`tasks.${pluginTaskName}: the name is taken by ${flatOwners.get(pluginTaskName) ?? "a built-in task"}; it runs as ${loaded.source}:${pluginTaskName}`);
        continue;
      }
      flatOwners.set(pluginTaskName, pkg.name);
      taskRegistrations.push({ name: pluginTaskName, ctor });
      taskDefs[pluginTaskName] = {
        class_path: pluginTaskName,
        description: taskEntry.description,
        group: pkg.name,
        options: {},
      };
    }

    // Guards this plugin declares. They are not tasks and are not registered
    // as tasks: they are built into pipeline guards directly.
    if (Object.keys(manifest.guards).length > 0) {
      guardsByPlugin.push({ plugin: pkg.name, guards: guardsByTaskName(manifest.guards, manifest.tasks, taskCtors, ownName) });
    }
    taskNamesByPlugin.push({ plugin: pkg.name, taskNames: Object.keys(manifest.tasks) });

    // Plugin flows, filtered by the user's group toggles, keep their flat
    // names. A flow whose group is disabled in `ue-mcp.pluginConfig.<slug>.groups`
    // was dropped before the sources load, so the surface shrinks to what the
    // user opted into. The first plugin to name a flow keeps it; a later
    // plugin's flow of that name runs under its identity. A step or hook step
    // naming one of this plugin's tasks or flows whose flat name another
    // plugin owns is pointed at the identity.
    const ownFlows = pluginFlows(loaded.info);
    const flowName = new Map<string, string>();
    for (const name of Object.keys(ownFlows)) {
      if (!flowDefs[name]) {
        flowName.set(name, name);
        continue;
      }
      flowName.set(name, `${loaded.source}:${name}`);
      record.record.degraded.push(`flows.${name}: an earlier plugin already provides a flow of that name; it runs as ${loaded.source}:${name}`);
      warn("plugin", `${pkg.name}: flows.${name} runs as ${loaded.source}:${name} - an earlier plugin already provides ${name}`);
    }
    const taskAs = (task: string): string | undefined =>
      Object.hasOwn(manifest.tasks, task) && ownName(task) !== task ? ownName(task) : undefined;
    const flowAs = (flow: string): string | undefined => {
      const as = flowName.get(flow);
      return as !== undefined && as !== flow ? as : undefined;
    };
    for (const [name, def] of Object.entries(ownFlows)) {
      flowDefs[flowName.get(name)!] = withOwnNames(def, taskAs, flowAs);
    }
    // Reflect the filtered set on the record so introspection matches what
    // actually loaded, and note how many were held back by config.
    record.record.flows = enabledFlows;
    if (disabledFlows.length > 0) {
      info(
        "plugin",
        `${pkg.name}: ${disabledFlows.length} flow(s) disabled by pluginConfig groups (${disabledFlows.length} of ${enabledFlows.length + disabledFlows.length})`,
      );
    }

    // Per-category: build injection plans + queue knowledge attachment.
    for (const [category, actions] of Object.entries(manifest.inject)) {
      const plan: InjectionPlan = {
        category,
        prefix: manifest.actionPrefix,
        pluginName: pkg.name,
        actions,
      };
      const list = plansByCategory.get(category) ?? [];
      list.push(plan);
      plansByCategory.set(category, list);

      // Also register the injected dispatch name `<category>.<prefixed>` so
      // that index.ts's `${tool}.${action}` registry lookup finds the same
      // plugin task constructor.
      for (const [bareName, injectSpec] of Object.entries(actions)) {
        const pluginTaskName = injectSpec.task;
        const ctor = taskCtors.get(pluginTaskName);
        if (!ctor) continue; // skipped task - collision logged elsewhere
        const dispatchName = `${category}.${manifest.actionPrefix}_${bareName}`;
        taskRegistrations.push({ name: dispatchName, ctor: requiringParams(ctor, dispatchName, requiredFieldNames(injectSpec.schema)) });
      }
    }

    // Native handler auto-surfacing: when `nativeModule.category` is set, every
    // declared handler becomes an MCP action dispatching to the bare bridge
    // method the C++ module registers. No TS task class is needed - a generic
    // BridgeTask carries the method. A built-in category is injected into;
    // a new category is provisioned as a tool the plugin owns. Without
    // `category`, handlers stay bridge-only (back-compat).
    const nativeSurface = nativeHandlerSurface(manifest, pkg.name, builtInCategories, nativeSpecs);
    if (nativeSurface?.kind === "inject") {
      taskRegistrations.push(...nativeSurface.taskRegistrations);
      const list = plansByCategory.get(nativeSurface.plan.category) ?? [];
      list.push(nativeSurface.plan);
      plansByCategory.set(nativeSurface.plan.category, list);
    } else if (nativeSurface?.kind === "provide") {
      const cat = nativeSurface.plan.category;
      const existing = provisionByCategory.get(cat);
      if (existing) {
        warn(
          "plugin",
          `${pkg.name}: nativeModule.category '${cat}' already claimed by '${existing.pluginName}'; skipping this provider`,
        );
      } else {
        provisionByCategory.set(cat, nativeSurface.plan);
        taskRegistrations.push(...nativeSurface.taskRegistrations);
        record.record.provided[cat] = Object.keys(nativeSurface.plan.spec.actions);
      }
    }

    // Provided categories: claim each name (first writer wins). Subsequent
    // plugins that try to provide the same name are skipped with a clear
    // reason. Actions land in the task registry under `<category>.<action>`
    // with no prefix - the provider owns the namespace.
    for (const [category, providedSpec] of Object.entries(manifest.provides)) {
      const existing = provisionByCategory.get(category);
      if (existing) {
        warn(
          "plugin",
          `${pkg.name}: provides target '${category}' already claimed by '${existing.pluginName}'; skipping this provider`,
        );
        continue;
      }
      const plan: ProvisionPlan = {
        category,
        pluginName: pkg.name,
        description: providedSpec.description,
        spec: providedSpec,
      };
      provisionByCategory.set(category, plan);

      for (const [actionName, actionSpec] of Object.entries(providedSpec.actions)) {
        const ctor = taskCtors.get(actionSpec.task);
        if (!ctor) continue;
        const dispatchName = `${category}.${actionName}`;
        taskRegistrations.push({ name: dispatchName, ctor: requiringParams(ctor, dispatchName, requiredFieldNames(actionSpec.schema)) });
      }

      record.record.provided[category] = Object.keys(providedSpec.actions);
    }

    // Knowledge: load file contents now; the loader returns text so the
    // server can attach to instructions before the bridge connects.
    for (const [category, relPath] of Object.entries(manifest.knowledge)) {
      let abs: string;
      try {
        abs = pathInPackage(pkg.pkgDir, relPath, "knowledge file");
      } catch (e) {
        warn("plugin", `plugin ${pkg.name}: ${e instanceof Error ? e.message : e}, skipping`);
        continue;
      }
      if (!fs.existsSync(abs)) {
        warn("plugin", `plugin ${pkg.name}: knowledge file ${relPath} not found, skipping`);
        continue;
      }
      const content = fs.readFileSync(abs, "utf-8");
      const list = knowledgeByCategory[category] ?? [];
      list.push(`<!-- ${pkg.name} -->\n${content}`);
      knowledgeByCategory[category] = list;
      record.record.knowledge[category] = relPath;
    }
  }

  // Apply merged injection plans to each target category tool. Plans are
  // applied left-to-right, so earlier-listed plugins win on action-name
  // collisions, matching the layered-config rule "later wins" for tasks but
  // intentionally INVERTED here so users get a stable surface.
  const modifiedTools = tools.map((t) => {
    const plans = plansByCategory.get(t.name);
    if (!plans || plans.length === 0) return t;
    const { tool: merged, added, skipped } = mergeInjectionsIntoTool(t, plans);
    for (const plan of plans) {
      const rec = records.find((r) => r.name === plan.pluginName);
      if (!rec) continue;
      // Filter `added` down to entries from THIS plugin only.
      const ownAdded = added.filter((a) => a.startsWith(`${plan.prefix}_`));
      if (ownAdded.length > 0) {
        rec.injected[t.name] = (rec.injected[t.name] ?? []).concat(ownAdded);
      }
    }
    for (const s of skipped) {
      warn("plugin", `injection collision skipped on ${t.name}: ${s.action} - ${s.reason}`);
    }
    return merged;
  });

  // Append provided categories as new top-level tools. By this point we
  // have already rejected names that collide with built-ins (in loadOne)
  // and with other plugins (first-wins above), so we can safely build and
  // push each plan's ToolDef.
  const providedTools: ToolDef[] = [];
  for (const plan of provisionByCategory.values()) {
    providedTools.push(buildProvidedTool(plan));
  }

  // Each active plugin's UI record: its views and buttons, every action it
  // ended up adding with who may call it, and the hidden tool for app-only ones.
  for (const [pluginName, app] of appByPlugin) {
    const rec = records.find((r) => r.name === pluginName);
    if (!rec) continue;
    const actions: PluginActionRef[] = [];
    for (const [category, names] of Object.entries(rec.injected)) {
      for (const action of names) {
        const bare = action.slice(app.manifest.actionPrefix.length + 1);
        const spec = app.manifest.inject[category]?.[bare];
        actions.push({ category, action, visibility: actionVisibility(spec ?? {}) });
      }
    }
    for (const [category, names] of Object.entries(rec.provided)) {
      for (const action of names) {
        const spec = app.manifest.provides[category]?.actions[action];
        actions.push({ category, action, visibility: actionVisibility(spec ?? {}) });
      }
    }
    for (const [action, spec] of Object.entries(app.appActions)) {
      actions.push({ category: app.appCategory, action, visibility: actionVisibility(spec) });
    }
    const hasApp = Object.keys(app.appActions).length > 0;
    rec.ui = {
      views: app.views,
      buttons: app.buttons,
      actions,
      ...(hasApp
        ? {
            appTool: buildProvidedTool({
              category: app.appCategory,
              pluginName,
              description: `Actions of ${pluginName} only its own views call`,
              spec: { actions: app.appActions },
            }),
          }
        : {}),
    };
  }

  info(
    "plugin",
    `loaded ${records.filter((r) => r.status === "active").length}/${records.length} plugin(s)`,
  );

  return {
    tools: [...modifiedTools, ...providedTools],
    records,
    taskRegistrations,
    taskDefs,
    flowDefs,
    guardsByPlugin,
    taskNamesByPlugin,
    knowledgeByCategory,
    sources,
    sourceProfile: profile,
  };
}

interface LoadOnePayload {
  manifest: PluginManifest;
  pkg: ResolvedPackage;
  /** The manifest file's absolute path. */
  manifestPath: string;
  /** The native module's recorded handler specs, when its manifest names a file (#1282). */
  nativeSpecs?: HandlerSpecs;
  views: PluginUiView[];
  buttons: ManifestUiButton[];
  secrets: PluginSecrets;
}

/** A plugin that passed validation, before its task classes are resolved. */
interface ActiveLoad {
  record: PluginRecord;
  payload: LoadOnePayload;
}

/** A plugin whose source loaded and whose task classes resolved. */
interface LoadedPlugin {
  info: PluginSourceInfo;
  /** The plugin's source name, the prefix of its identities. */
  source: string;
  /** Each manifest task's class, with the plugin's settings and secrets in its context. */
  taskCtors: Map<string, TaskConstructor>;
  /** Flows the project's group toggles turned off. */
  disabledFlows: string[];
}

/**
 * Load the project's `sources:` and the active plugins as host sources in one
 * flowkit call, then resolve each plugin task's class in its own package. A
 * plugin whose classes do not resolve is skipped, as before; the others load.
 */
async function loadPluginSources(
  tools: ToolDef[],
  projectDir: string,
  active: ActiveLoad[],
  pluginConfig: PluginConfigMap | undefined,
  opts: PluginLoadOptions,
): Promise<{ sources?: ProjectSources; profile: SourceProfile; plugins: Map<string, LoadedPlugin> }> {
  const label = opts.label ?? "";
  const infos = new Map<string, PluginSourceInfo>();
  const disabled = new Map<string, string[]>();
  let projectNames = new Set<string>();
  if (!opts.readOnly) {
    try {
      const layers = readSourceLayers(projectDir);
      projectNames = new Set([...Object.keys(layers.sources), ...Object.keys(layers.localSources)]);
    } catch {
      // An unreadable config file. The empty name matches no plugin and keeps
      // the load below from being skipped, so it reports the error.
      projectNames.add("");
    }
  }
  for (const { payload, record } of active) {
    const { manifest, pkg } = payload;
    // Two packages can fold to one source name (`@a/b-c` and `a-b-c`): the
    // second is skipped rather than replacing the first. A project source of
    // the same name would replace a host source in flowkit, so the plugin
    // loads under `<name>-plugin` instead, with a warning.
    let name = pluginSourceName(pkg.name);
    if (projectNames.has(name)) {
      warn("plugin", `${label}${pkg.name}: sources: already has a source named "${name}", so this plugin loads as source "${name}-plugin"`);
      name = `${name}-plugin`;
    }
    const taken = infos.get(name);
    if (taken) {
      skipLoaded(record, `its source name "${name}" is also ${taken.pkgName}'s, which loaded first`);
      continue;
    }
    const runtimeCfg = runtimeConfigFor(pluginConfig, pkg.name);
    const { enabled, disabled: off } = partitionFlowsByGroup(manifest.flows, runtimeCfg);
    disabled.set(pkg.name, off);
    infos.set(name, {
      pkgName: pkg.name,
      version: pkg.version,
      pkgDir: pkg.pkgDir,
      manifestFile: path.basename(payload.manifestPath),
      manifest,
      enabledFlows: enabled,
      config: deepFreeze(mergePluginConfig(manifest.config, pluginOverrides(runtimeCfg))),
      secrets: payload.secrets,
    });
  }
  const profile = pluginSourceProfile(infos);
  const plugins = new Map<string, LoadedPlugin>();
  // Nothing to load: no file is read and no lockfile is touched. A lockfile
  // left from removed sources still goes through the load, which prunes it,
  // unless this load is read-only.
  const staleLock = !opts.readOnly && fs.existsSync(path.join(projectDir, SOURCES_LOCKFILE));
  if (infos.size === 0 && projectNames.size === 0 && !staleLock) return { profile, plugins };

  const hostSources = Object.fromEntries([...infos].map(([name, i]) => [name, { path: i.pkgDir, manifest: i.manifestFile }]));
  const sources = await loadSourcesIsolated(
    projectDir,
    { hostSources, profile, registeredTasks: registeredTaskNames(tools), hostSourcesOnly: opts.readOnly, lock: opts.readOnly ? "frozen" : "auto" },
    label,
    opts.readOnly ?? false,
  );

  const registry = sources && new TaskRegistry({ baseDir: projectDir, hostDir: projectDir }).useSources(sources, profile);
  // module.register hooks run last-registered first, so registering ue-mcp's
  // after flowkit's lets it answer `ue-mcp/*` before flowkit's hook sees the
  // import. Each passes through what it does not handle, so the order matters
  // only if both ever claimed the same specifier.
  resolveServerImportsToSelf();
  for (const [name, info] of infos) {
    const rec = active.find((a) => a.payload.pkg.name === info.pkgName)!.record;
    if (!registry || !sources?.sources[name]) {
      skipLoaded(rec, "its source did not load, so its task classes could not be resolved");
      continue;
    }
    const values = registry.scopeContext(name);
    const taskCtors = new Map<string, TaskConstructor>();
    let failed: string | undefined;
    for (const [taskName, entry] of Object.entries(info.manifest.tasks)) {
      const classPath = (sources.config.tasks?.[`${name}:${taskName}`] as TaskDefinition | undefined)?.class_path ?? `${name}:${entry.class_path}`;
      try {
        taskCtors.set(taskName, withSourceContext(await registry.resolve(classPath), values));
      } catch (e) {
        failed = `task '${taskName}' load failed: ${(e as Error).message}`;
        break;
      }
    }
    if (failed) {
      skipLoaded(rec, failed);
      continue;
    }
    plugins.set(info.pkgName, { info, source: name, taskCtors, disabledFlows: disabled.get(info.pkgName) ?? [] });
    if (!opts.readOnly) syncPlugin(projectDir, info);
  }
  return { sources, profile, plugins };
}

const FLOW_HOOKS = ["on_start", "on_success", "on_failure", "finally"] as const;

/**
 * A plugin flow with every step, hook steps included, naming one of the
 * plugin's own tasks or flows by the name it is registered under. The plugin
 * manifest schema has no hook fields yet, so today only `steps` carry any;
 * the hooks are covered so a manifest that gains them needs no change here.
 */
export function withOwnNames(
  def: FlowDefinition,
  taskAs: (task: string) => string | undefined,
  flowAs: (flow: string) => string | undefined,
): FlowDefinition {
  let changed = false;
  const rewrite = (step: unknown): unknown => {
    if (!step || typeof step !== "object") return step;
    const { task, flow } = step as { task?: unknown; flow?: unknown };
    const newTask = typeof task === "string" ? taskAs(task) : undefined;
    const newFlow = typeof flow === "string" ? flowAs(flow) : undefined;
    if (newTask === undefined && newFlow === undefined) return step;
    changed = true;
    return { ...step, ...(newTask !== undefined && { task: newTask }), ...(newFlow !== undefined && { flow: newFlow }) };
  };
  const steps = Object.fromEntries(Object.entries(def.steps ?? {}).map(([key, step]) => [key, rewrite(step)]));
  const hooks: Record<string, unknown> = {};
  for (const hook of FLOW_HOOKS) {
    const list = (def as Record<string, unknown>)[hook];
    if (Array.isArray(list)) hooks[hook] = list.map(rewrite);
  }
  return changed ? ({ ...def, ...hooks, steps } as FlowDefinition) : def;
}

/** Skip a plugin that passed validation but could not load its task classes. */
function skipLoaded(rec: PluginRecord, reason: string): void {
  warn("plugin", `${rec.name}: ${reason}`);
  rec.status = "skipped";
  rec.statusReason = reason;
  rec.tasks = [];
  rec.flows = [];
}

/**
 * Load sources for a session. When the project's `sources:` cannot load, the
 * plugins load alone, so a broken source never takes the plugins down; when
 * even that fails, nothing from a source runs and the session still starts.
 * `ue-mcp sources list` shows the same error.
 */
async function loadSourcesIsolated(
  projectDir: string,
  opts: LoadProjectSourcesOptions,
  label: string,
  /** Say nothing: the caller only reads the surface. */
  quiet: boolean,
): Promise<ProjectSources | undefined> {
  const say = (emit: typeof warn, topic: string, text: string): void => {
    if (!quiet) emit(topic, `${label}${text}`);
  };
  const report = (loaded: ProjectSources): ProjectSources => {
    for (const w of loaded.warnings) say(warn, "sources", w);
    const own = Object.keys(loaded.sources).filter((n) => loaded.sources[n].origin.kind !== "host");
    if (own.length > 0) say(info, "sources", `${own.length} source(s) loaded: ${own.join(", ")}`);
    return loaded;
  };
  try {
    return report(await loadProjectSources(projectDir, opts));
  } catch (e) {
    say(warn, "sources", `sources: did not load, so no flow or task from a source can run: ${(e as Error).message}`);
  }
  if (opts.hostSourcesOnly || Object.keys(opts.hostSources ?? {}).length === 0) return undefined;
  try {
    // Frozen, so this load never writes the lockfile: with the project's
    // sources left out, an `auto` load would rewrite it with no entries.
    return report(await loadProjectSources(projectDir, { ...opts, hostSourcesOnly: true, lock: "frozen" }));
  } catch (e) {
    say(warn, "plugin", `plugins: did not load as sources: ${(e as Error).message}`);
    return undefined;
  }
}

/**
 * A task class whose instances get `values` on their context, as a flow step
 * in the plugin's source does: a tool call, a view call and a guard reach the
 * class by a name registered in code, which flowkit does not scope. The task
 * reads the plugin's settings as `this.config` and its secrets as
 * `this.secrets` from there, whether it extends UeMcpTask or flowkit's
 * BaseTask. A guard keeps its own `this.config`, the options it was declared with.
 */
function withSourceContext(ctor: TaskConstructor, values: Record<string, unknown>): TaskConstructor {
  const Base = ctor as unknown as new (ctx: object, ...rest: unknown[]) => object;
  class InSource extends Base {
    constructor(ctx: object, ...rest: unknown[]) {
      super({ ...ctx, ...values }, ...rest);
    }
  }
  const fromContext = (key: string) => ({
    get(this: { ctx?: Record<string, unknown> }) { return this.ctx?.[key]; },
    configurable: true,
    enumerable: false,
  });
  if (!("config" in Base.prototype)) Object.defineProperty(InSource.prototype, "config", fromContext("config"));
  Object.defineProperty(InSource.prototype, "secrets", fromContext("secrets"));
  Object.defineProperty(InSource, "name", { value: ctor.name });
  return InSource as unknown as TaskConstructor;
}

interface LoadOneResult {
  record: PluginRecord;
  payload?: LoadOnePayload;
}

async function loadOne(
  entry: PluginEntry,
  projectDir: string,
  serverVersion: string,
  builtInCategories: Set<string>,
  bridgeApiVersion: number | null,
): Promise<LoadOneResult> {
  const base = baseRecord(entry);
  const supersededEntry = supersededByName(entry.name);
  if (supersededEntry) return skipSuperseded(base, ...supersededEntry);
  let pkg: ResolvedPackage;
  try {
    pkg = resolvePackage(entry.name, entry.version, projectDir);
  } catch (e) {
    return skip(base, `resolve failed: ${(e as Error).message}`);
  }
  base.pkgDir = pkg.pkgDir;
  base.version = pkg.version;

  let parsed: ReturnType<typeof loadManifest>;
  try {
    parsed = loadManifest(pkg.pkgDir);
  } catch (e) {
    return skip(base, `manifest invalid: ${(e as Error).message}`);
  }
  const manifest = parsed.manifest;
  // A renamed or forked package that still ships the superseded native module.
  const supersededNative = supersededByUePlugin(manifest.nativeModule?.uePluginName);
  if (supersededNative) return skipSuperseded(base, ...supersededNative);
  // Salvaged units: the plugin loads, minus whatever failed validation on its
  // own. Each one is warned individually so the log names the handler rather
  // than leaving the reader to diff the manifest against the live surface.
  for (const d of parsed.dropped) {
    base.degraded.push(`${d.path}: ${d.reason}`);
    warn("plugin", `${entry.name}: dropped ${d.path} - ${d.reason}`);
  }
  base.manifestPath = parsed.manifestPath;
  base.actionPrefix = manifest.actionPrefix;
  base.minServerVersion = manifest.minServerVersion;
  base.uePluginDependency = manifest.uePluginDependency;

  const refusal = pluginVersionRefusal(entry.name, manifest, serverVersion, bridgeApiVersion);
  if (refusal) return skip(base, refusal);
  // No bridge deployed yet: the manifest loads, but its C++ side won't run until one is.
  if (manifest.nativeModule && bridgeApiVersion === null) {
    warn(
      "plugin",
      `${entry.name}: declares nativeModule but no UE_MCP_Bridge is deployed yet - run \`ue-mcp init\` or \`ue-mcp deploy\` to deploy the bridge before invoking its native actions`,
    );
  }

  // #1282: the native module's recorded contracts. A file that is named and
  // unusable takes the plugin down: surfacing its handlers without their
  // contracts would advertise parameters nothing checks.
  let nativeSpecs: HandlerSpecs | undefined;
  if (manifest.nativeModule?.specs) {
    let raw: unknown;
    try {
      const specsPath = pathInPackage(pkg.pkgDir, manifest.nativeModule.specs, "nativeModule.specs");
      raw = JSON.parse(fs.readFileSync(specsPath, "utf-8"));
    } catch (e) {
      return skip(base, `nativeModule.specs '${manifest.nativeModule.specs}' could not be read: ${(e as Error).message}`);
    }
    const problems = recordedSpecsProblems(raw);
    if (problems.length > 0) {
      return skip(base, `nativeModule.specs '${manifest.nativeModule.specs}' is invalid: ${problems.slice(0, 5).join("; ")}`);
    }
    nativeSpecs = (raw as RecordedHandlerSpecs).handlers;
    for (const hName of Object.keys(manifest.nativeModule.handlers)) {
      if (nativeSpecs[hName]) continue;
      delete manifest.nativeModule.handlers[hName];
      base.degraded.push(`nativeModule.handlers.${hName}: no recorded spec in ${manifest.nativeModule.specs}`);
      warn("plugin", `${entry.name}: dropped nativeModule.handlers.${hName} - no recorded spec; run ue-mcp plugin record-specs`);
    }
    for (const method of Object.keys(nativeSpecs)) {
      if (manifest.nativeModule.handlers[method]) continue;
      base.degraded.push(`${manifest.nativeModule.specs}: spec for '${method}', which nativeModule.handlers does not declare`);
    }
  }

  // #1216: a parameter named after a routing key can never reach the plugin,
  // so the action declaring it is refused here rather than failing every call.
  const reserved = (names: Iterable<string>) => reservedParamName(names, ROUTING_PARAM_NAMES);
  const refuse = (unit: string, param: string, drop: () => void) => {
    drop();
    base.degraded.push(`${unit}: ${reservedParamReason(param)}`);
    warn("plugin", `${entry.name}: dropped ${unit} - ${reservedParamReason(param)}`);
  };
  for (const [category, actions] of Object.entries(manifest.inject)) {
    for (const [bare, spec] of Object.entries(actions)) {
      const bad = reserved(Object.keys(spec.schema ?? {}));
      if (bad) refuse(`inject.${category}.${bare}`, bad, () => delete actions[bare]);
    }
  }
  for (const [category, provided] of Object.entries(manifest.provides)) {
    for (const [action, spec] of Object.entries(provided.actions)) {
      const bad = reserved(Object.keys(spec.schema ?? {}));
      if (bad) refuse(`provides.${category}.actions.${action}`, bad, () => delete provided.actions[action]);
    }
  }
  if (manifest.nativeModule) {
    const handlers = manifest.nativeModule.handlers;
    for (const [hName, hSpec] of Object.entries(handlers)) {
      const recorded = nativeSpecs?.[hName]?.params ?? [];
      const bad = reserved([...Object.keys(hSpec.schema ?? {}), ...recorded.flatMap((p) => [p.name, ...(p.aliases ?? [])])]);
      if (bad) refuse(`nativeModule.handlers.${hName}`, bad, () => delete handlers[hName]);
    }
  }

  // Target validation: every inject target must be a registered category.
  for (const target of Object.keys(manifest.inject)) {
    if (!builtInCategories.has(target)) {
      return skip(
        base,
        `inject target '${target}' is not a registered category. Valid: ${[...builtInCategories].sort().join(", ")}`,
      );
    }
  }

  // The native-handler surfacing target is either a built-in category (handlers
  // inject into it) or a new category the plugin provisions. A new category must
  // be a legal category name; cross-plugin collisions are resolved first-wins in
  // loadPlugins.
  const nativeCategory = manifest.nativeModule?.category;
  if (
    nativeCategory &&
    !builtInCategories.has(nativeCategory) &&
    !/^[a-z][a-z0-9_]*$/.test(nativeCategory)
  ) {
    return skip(
      base,
      `nativeModule.category '${nativeCategory}' must be a built-in category or a valid new category name (lowercase identifier, /^[a-z][a-z0-9_]*$/)`,
    );
  }

  // Provided categories must not collide with built-in category names.
  // Cross-plugin collisions are detected in the second pass in loadPlugins,
  // where all active plugins' provides: blocks are visible.
  for (const provided of Object.keys(manifest.provides)) {
    if (builtInCategories.has(provided)) {
      return skip(
        base,
        `provides target '${provided}' collides with a built-in category; plugins may not override built-ins`,
      );
    }
  }

  // The task classes are resolved once every plugin is validated, when the
  // plugins load as sources (loadPluginSources); one that fails skips the plugin.
  base.tasks = Object.keys(manifest.tasks);

  // Every inject and provides entry must point to one of the manifest's tasks.
  // One that does not is dropped rather than fatal: an action with no task
  // behind it cannot dispatch, but the plugin's other actions still can, and
  // the reason travels on the record instead of taking the category down.
  const hasTask = (name: string): boolean => Object.hasOwn(manifest.tasks, name);
  for (const [category, actions] of Object.entries(manifest.inject)) {
    for (const [bareName, spec] of Object.entries(actions)) {
      if (hasTask(spec.task)) continue;
      delete actions[bareName];
      base.degraded.push(
        `inject.${category}.${bareName}: references unknown task '${spec.task}'`,
      );
      warn("plugin", `${entry.name}: dropped inject.${category}.${bareName} - unknown task '${spec.task}'`);
    }
  }

  for (const [category, providedSpec] of Object.entries(manifest.provides)) {
    for (const [actionName, actionSpec] of Object.entries(providedSpec.actions)) {
      if (hasTask(actionSpec.task)) continue;
      delete providedSpec.actions[actionName];
      base.degraded.push(
        `provides.${category}.actions.${actionName}: references unknown task '${actionSpec.task}'`,
      );
      warn("plugin", `${entry.name}: dropped provides.${category}.${actionName} - unknown task '${actionSpec.task}'`);
    }
  }

  // The plugin's secrets: delivered into the environment now, before any of
  // its tasks runs, and handed to its task code as `this.secrets` through the
  // context its source gives every task (extensions/plugin-sources.ts).
  const secrets = loadPluginSecrets(pkg.name, manifest.secrets);
  if (manifest.secrets.length > 0) base.secrets = manifest.secrets.map((s) => s.name);
  if (manifest.displayName) base.displayName = manifest.displayName;

  const { views, buttons } = loadPluginViews(manifest, pkg.pkgDir, base.degraded);

  base.flows = Object.keys(manifest.flows);
  base.status = "active";
  return { record: base, payload: { manifest, pkg, manifestPath: parsed.manifestPath, nativeSpecs, views, buttons, secrets } };
}

/**
 * A plugin's guards with each hook's class_path, the file path of one of the
 * manifest's tasks, replaced by that task's name. The name is registered for
 * this plugin alone; the file path may also be another plugin's. A class_path
 * no loaded task has is left as written, and fails at guard build naming it.
 */
export function guardsByTaskName(
  guards: GuardDeclarations,
  tasks: Record<string, { class_path: string }>,
  loaded: ReadonlyMap<string, unknown>,
  /** The name the task is registered under for this plugin; its identity when another plugin owns the flat name. */
  registeredAs: (task: string) => string = (task) => task,
): GuardDeclarations {
  const byClassPath = new Map<string, string>();
  for (const [name, task] of Object.entries(tasks)) {
    if (loaded.has(name) && !byClassPath.has(task.class_path)) byClassPath.set(task.class_path, registeredAs(name));
  }
  const out: GuardDeclarations = {};
  for (const [name, guard] of Object.entries(guards)) {
    const copy = { ...guard };
    for (const phase of ["before", "after"] as const) {
      const h = copy[phase];
      if (h) copy[phase] = { ...h, class_path: byClassPath.get(h.class_path) ?? h.class_path };
    }
    out[name] = copy;
  }
  return out;
}

function baseRecord(entry: PluginEntry): PluginRecord {
  return {
    name: entry.name,
    version: entry.version ?? "(unresolved)",
    actionPrefix: "(unresolved)",
    pkgDir: "(unresolved)",
    manifestPath: "(unresolved)",
    injected: {},
    provided: {},
    knowledge: {},
    flows: [],
    tasks: [],
    status: "skipped",
    degraded: [],
  };
}

function skip(rec: PluginRecord, reason: string): LoadOneResult {
  warn("plugin", `${rec.name}: ${reason}`);
  rec.status = "skipped";
  rec.statusReason = reason;
  return { record: rec };
}

function skipSuperseded(rec: PluginRecord, name: string, s: SupersededPlugin): LoadOneResult {
  const reason = supersededMessage(name, s);
  warn("plugin", reason);
  rec.status = "skipped";
  rec.statusReason = reason;
  return { record: rec };
}

type TaskReg = { name: string; ctor: TaskConstructor };

/**
 * What a native module's handlers surface into. `inject` merges into an
 * existing built-in category (actions prefixed with `actionPrefix`); `provide`
 * provisions a new top-level category the plugin owns (actions unprefixed - the
 * category is the namespace).
 */
export type NativeHandlerSurface =
  | { kind: "inject"; plan: InjectionPlan; taskRegistrations: TaskReg[] }
  | { kind: "provide"; plan: ProvisionPlan; taskRegistrations: TaskReg[] };

/**
 * Surface a native module's handlers as MCP actions. Returns null when the
 * manifest declares no `nativeModule.category` (handlers stay bridge-only).
 *
 * When `category` is a built-in (per `builtInCategories`) the result is an
 * `inject` plan: each handler `h` becomes `<category>(action="<prefix>_h")`.
 * Otherwise it's a `provide` plan that owns a new `<category>` tool with
 * unprefixed actions `<category>(action="h")`. Either way `h` dispatches to the
 * bare bridge method `h` via a generic BridgeTask, carrying the handler's
 * `timeoutSeconds`. Pure and disk-free so it can be unit-tested directly.
 */
export function nativeHandlerSurface(
  manifest: PluginManifest,
  pluginName: string,
  builtInCategories: Set<string>,
  specs?: HandlerSpecs,
): NativeHandlerSurface | null {
  const native = manifest.nativeModule;
  if (!native?.category) return null;

  const cat = native.category;
  const taskRegistrations: TaskReg[] = [];

  const timeoutMs = (seconds?: number) =>
    seconds ? seconds * 1000 : undefined;

  // #1282: a handler with a recorded spec takes its parameters, Params clause
  // and per-call contract from it. The category keys are built from every
  // spec at once, so a key two handlers declare differently accepts either and
  // the contract holds each call to its own handler's declaration.
  const specced = Object.keys(native.handlers).filter((h) => specs?.[h]).map((h) => [h, specs![h]] as const);
  const zodSchema = specced.length > 0 ? flatContractShape(specced) : undefined;
  const surfaced = (hName: string, hSpec: { description?: string; schema?: ManifestInjectAction["schema"] }):
    { description?: string; schema?: ManifestInjectAction["schema"] } & NativeContractExtras => {
    const spec = specs?.[hName];
    // Injection and provisioning lift every key optional; the action keeps its required flags.
    if (!spec) return { description: hSpec.description, schema: hSpec.schema };
    return {
      description: hSpec.description,
      contract: { method: hName, spec },
      zodSchema,
    };
  };
  const prepFor = (action: string, hName: string) => {
    const spec = specs?.[hName];
    return spec
      ? { action, paramContract: { params: spec.params, choices: spec.choices, strict: true }, liveSpecMethod: hName }
      : undefined;
  };

  if (builtInCategories.has(cat)) {
    const actions: Record<string, ManifestInjectAction & NativeContractExtras> = {};
    for (const [hName, hSpec] of Object.entries(native.handlers)) {
      // `task` is synthetic - mergeInjectionsIntoTool reads only description
      // and schema; dispatch is wired through the registry registration below.
      actions[hName] = {
        task: `${manifest.actionPrefix}.${hName}`,
        ...surfaced(hName, hSpec),
      };
      const dispatchName = `${cat}.${manifest.actionPrefix}_${hName}`;
      taskRegistrations.push({
        name: dispatchName,
        ctor: bridgeTaskClass(dispatchName, hName, undefined, timeoutMs(hSpec.timeoutSeconds),
          prepFor(`${manifest.actionPrefix}_${hName}`, hName)),
      });
    }
    return {
      kind: "inject",
      plan: { category: cat, prefix: manifest.actionPrefix, pluginName, actions },
      taskRegistrations,
    };
  }

  // New category: provision a tool the plugin owns; actions are unprefixed.
  const actions: Record<string, ManifestProvidedAction & NativeContractExtras> = {};
  for (const [hName, hSpec] of Object.entries(native.handlers)) {
    actions[hName] = {
      task: `${cat}.${hName}`, // synthetic; buildProvidedTool ignores it
      ...surfaced(hName, hSpec),
    };
    const dispatchName = `${cat}.${hName}`;
    taskRegistrations.push({
      name: dispatchName,
      ctor: bridgeTaskClass(dispatchName, hName, undefined, timeoutMs(hSpec.timeoutSeconds), prepFor(hName, hName)),
    });
  }
  const spec: ProvisionPlan["spec"] = {
    description: native.categoryDescription,
    actions,
  };
  return {
    kind: "provide",
    plan: { category: cat, pluginName, description: native.categoryDescription, spec },
    taskRegistrations,
  };
}
