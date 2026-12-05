/**
 * Installed plugins load through flowkit as host sources (Phase B of sources:).
 * Fixtures copy the shapes of the real plugins: Meshy and Tripo provide their
 * own category and both name `class_path: tasks/Generate`; Perforce injects
 * `p4_` actions into a built-in category and ships a flow over its tasks.
 */
import { execFileSync } from "node:child_process";
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { pathToFileURL } from "node:url";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { z } from "zod";
import { loadPlugins, withOwnNames } from "../../src/extensions/loader.js";
import { syncNativeModule, readNativeModulesState } from "../../src/extensions/native-deploy.js";
import { pluginSourceName } from "../../src/extensions/plugin-sources.js";
import { readLayeredPluginsList } from "../../src/extensions/plugins-list.js";
import { installSkillSet, recordedSkillVersion } from "../../src/extensions/skills.js";
import { loadProjectSources, SOURCES_LOCKFILE } from "../../src/flow/sources.js";
import { startupInstructions } from "../../src/server/startup-instructions.js";
import { buildLoadRegistry, flowContribution, type SessionLoad } from "../../src/sessions/session-load.js";
import { createFlowTool } from "../../src/flow/flow-tool.js";
import { loadFlowConfig } from "../../src/flow/loader.js";
import { categoryTool } from "../../src/surface/category-tool.js";
import { ProjectContext } from "../../src/config/project.js";
import type { ToolContext, ToolDef } from "../../src/surface/tool-types.js";
import type { IBridge } from "../../src/bridge/bridge.js";

const bridge: IBridge = {
  isConnected: false,
  connect: async () => {},
  retargetProject: () => ({ projectPath: null, port: 0, portSource: "default" as const, verified: true }),
  getTarget: () => ({ projectPath: null, port: 0, portSource: "default" as const, verified: true }),
  call: async () => ({}),
};

let root: string;
let project: string;

function write(file: string, text: string): void {
  fs.mkdirSync(path.dirname(file), { recursive: true });
  fs.writeFileSync(file, text);
}

/** A task class file that reports which plugin ran it and what its context carried. */
function taskFile(plugin: string): string {
  return [
    'import { BaseTask } from "@db-lyon/flowkit";',
    "export default class Generate extends BaseTask {",
    `  get taskName() { return "${plugin}"; }`,
    "  async execute() {",
    // get() refuses a name the manifest does not declare; only the Tripo fixture that declares it asks.
    '    const key = this.secrets.status().some((s) => s.name === "TRIPO_API_KEY") ? this.secrets.get("TRIPO_API_KEY") : null;',
    `    return { success: true, data: { plugin: "${plugin}", config: this.config, fromCtx: this.ctx.config === this.config, key, options: this.options } };`,
    "  }",
    "}",
    "",
  ].join("\n");
}

function pkg(name: string, version: string, manifest: string[], files: Record<string, string> = {}): string {
  const dir = path.join(project, "node_modules", name);
  write(path.join(dir, "package.json"), JSON.stringify({ name, version, type: "module" }));
  write(path.join(dir, "ue-mcp.plugin.yml"), manifest.join("\n") + "\n");
  for (const [rel, text] of Object.entries(files)) write(path.join(dir, rel), text);
  return dir;
}

function provider(prefix: string, version = "0.1.0", extra: string[] = [], files: Record<string, string> = {}): string {
  return pkg(`ue-mcp-${prefix}`, version, [
    `actionPrefix: ${prefix}`,
    "provides:",
    `  ${prefix}:`,
    `    description: ${prefix} generation`,
    "    actions:",
    "      generate:",
    `        task: ${prefix}.generate`,
    "        description: Generate a model",
    "tasks:",
    `  ${prefix}.generate:`,
    "    class_path: tasks/Generate",
    "    description: Generate a model",
    ...extra,
  ], { "dist/tasks/Generate.js": taskFile(prefix), ...files });
}

function perforce(): void {
  pkg("ue-mcp-perforce", "0.3.0", [
    "actionPrefix: p4",
    "inject:",
    "  source_control:",
    "    where:",
    "      task: p4.where",
    "      effect: read",
    "      description: Map a path",
    "      schema:",
    "        path: { type: string, required: true }",
    "tasks:",
    "  p4.where:",
    "    class_path: tasks/Where",
    "flows:",
    "  p4_sweep:",
    "    description: Two steps over the plugin's task",
    "    steps:",
    "      1:",
    "        task: p4.where",
    "        options: { path: a }",
    "      2:",
    "        task: p4.where",
    "        options: { path: b }",
  ], { "dist/tasks/Where.js": taskFile("perforce") });
}

const sourceControl = categoryTool(
  "source_control",
  "Source control",
  { status: { kind: "handler", effect: "read", description: "Status", handler: async () => ({}) } },
  { path: z.string().optional() } as Record<string, z.ZodType>,
);
const TOOLS = (): ToolDef[] => [sourceControl];

beforeEach(() => {
  root = fs.mkdtempSync(path.join(os.tmpdir(), "ue-mcp-plugin-sources-"));
  project = path.join(root, "Game");
  fs.mkdirSync(project, { recursive: true });
  vi.stubEnv("UE_MCP_GLOBAL_CONFIG", path.join(root, "global.yml"));
  vi.stubEnv("UE_MCP_ENV", "");
});

afterEach(() => {
  vi.unstubAllEnvs();
  fs.rmSync(root, { recursive: true, force: true });
});

type Load = Awaited<ReturnType<typeof loadPlugins>>;

async function load(names: string[], pluginConfig?: Record<string, unknown>): Promise<Load> {
  return loadPlugins(TOOLS(), names.map((name) => ({ name })), project, "1.4.16", pluginConfig as never);
}

function session(pluginLoad: Load): Pick<SessionLoad, "pluginLoad" | "configDir" | "sources"> {
  return { pluginLoad, configDir: project, sources: pluginLoad.sources };
}

async function dispatch(pluginLoad: Load, name: string, params: Record<string, unknown> = {}): Promise<Record<string, unknown>> {
  const registry = buildLoadRegistry([...pluginLoad.tools], session(pluginLoad));
  const task = await registry.create(name, { bridge, project: new ProjectContext() } as never, params);
  const result = await task.run();
  expect(result.success, JSON.stringify(result.error)).toBe(true);
  return result.data as Record<string, unknown>;
}

describe("plugins as host sources", () => {
  it("loads Meshy, Tripo and Perforce together, each running its own class", async () => {
    provider("meshy");
    provider("tripo");
    perforce();
    const pl = await load(["ue-mcp-meshy", "ue-mcp-tripo", "ue-mcp-perforce"]);
    expect(pl.records.map((r) => r.status)).toEqual(["active", "active", "active"]);
    expect(Object.keys(pl.sources!.sources).sort()).toEqual(["ue-mcp-meshy", "ue-mcp-perforce", "ue-mcp-tripo"]);
    expect(pl.sources!.sources["ue-mcp-meshy"].origin.kind).toBe("host");

    // Dispatch names are today's: provided `<category>.<action>`, injected `<category>.<prefix>_<bare>`.
    expect((await dispatch(pl, "meshy.generate")).plugin).toBe("meshy");
    expect((await dispatch(pl, "tripo.generate")).plugin).toBe("tripo");
    expect((await dispatch(pl, "source_control.p4_where", { path: "x" })).plugin).toBe("perforce");
    expect(pl.records[2].injected).toEqual({ source_control: ["p4_where"] });
  });

  it("names a scoped package's source deterministically", () => {
    expect(pluginSourceName("ue-mcp-meshy")).toBe("ue-mcp-meshy");
    expect(pluginSourceName("@studio/ue-mcp-x")).toBe("studio-ue-mcp-x");
  });

  it("keeps each plugin task's flat name as an alias of its identity", async () => {
    provider("tripo");
    const pl = await load(["ue-mcp-tripo"]);
    expect(pl.sources!.aliases["tripo.generate"]).toBe("ue-mcp-tripo:tripo.generate");
    // The identity resolves in the plugin's package too.
    const registry = buildLoadRegistry([...pl.tools], session(pl));
    expect(registry.resolveName("tripo.generate")).toBe("ue-mcp-tripo:tripo.generate");
  });

  it("keeps the first plugin's claim on a flat name and warns about the second", async () => {
    provider("meshy", "0.1.0", ["  shared.task:", "    class_path: tasks/Generate"]);
    provider("tripo", "0.1.0", ["  shared.task:", "    class_path: tasks/Generate"]);
    const pl = await load(["ue-mcp-meshy", "ue-mcp-tripo"]);
    expect(pl.sources!.aliases["shared.task"]).toBe("ue-mcp-meshy:shared.task");
    expect(pl.sources!.warnings).toContainEqual(expect.stringMatching(/^ue-mcp-tripo: alias "shared\.task".*keeping the earlier name/));
    // The flat name runs the first plugin's class, and each identity its own plugin's.
    expect((await dispatch(pl, "shared.task")).plugin).toBe("meshy");
    expect((await dispatch(pl, "ue-mcp-meshy:shared.task")).plugin).toBe("meshy");
    expect((await dispatch(pl, "ue-mcp-tripo:shared.task")).plugin).toBe("tripo");
    expect(pl.records[1].degraded).toContainEqual(expect.stringContaining("tasks.shared.task: the name is taken by ue-mcp-meshy"));
  });

  it("runs a later plugin's own flow step by identity when an earlier plugin owns the task name", async () => {
    provider("meshy", "0.1.0", ["  shared.task:", "    class_path: tasks/Generate"]);
    provider("tripo", "0.1.0", [
      "  shared.task:",
      "    class_path: tasks/Generate",
      "flows:",
      "  tripo_shared:",
      "    description: Runs the shared task",
      "    steps:",
      "      1: { task: shared.task }",
      "  meshy_dup:",
      "    description: Named like Meshy's",
      "    steps:",
      "      1: { task: shared.task }",
    ]);
    // Meshy gets a flow named like one of Tripo's, to show the first plugin keeps a flow name.
    fs.appendFileSync(path.join(project, "node_modules", "ue-mcp-meshy", "ue-mcp.plugin.yml"), "flows:\n  meshy_dup:\n    description: Meshy's\n    steps:\n      1: { task: shared.task }\n");
    const pl = await load(["ue-mcp-meshy", "ue-mcp-tripo"]);
    expect(pl.flowDefs.tripo_shared.steps["1"]).toMatchObject({ task: "ue-mcp-tripo:shared.task" });
    expect(pl.flowDefs.meshy_dup.steps["1"]).toMatchObject({ task: "shared.task" });
    expect(pl.records[1].degraded).toContainEqual(expect.stringContaining("flows.meshy_dup"));
  });

  it("points hook steps and flow targets at a later plugin's identity names", async () => {
    provider("meshy", "0.1.0", [
      "  shared.task:",
      "    class_path: tasks/Generate",
      "flows:",
      "  shared_flow:",
      "    description: Meshy's",
      "    steps:",
      "      1: { task: shared.task }",
    ]);
    provider("tripo", "0.1.0", [
      "  shared.task:",
      "    class_path: tasks/Generate",
      "flows:",
      "  shared_flow:",
      "    description: Tripo's, named like Meshy's",
      "    steps:",
      "      1: { task: shared.task }",
      "  tripo_main:",
      "    description: Runs its own flow",
      "    steps:",
      "      1: { flow: shared_flow }",
      "      2: { task: shared.task }",
    ]);
    const pl = await load(["ue-mcp-meshy", "ue-mcp-tripo"]);
    expect(pl.flowDefs.shared_flow.description).toBe("Meshy's");
    expect(pl.flowDefs["ue-mcp-tripo:shared_flow"]).toMatchObject({ description: "Tripo's, named like Meshy's", steps: { 1: { task: "ue-mcp-tripo:shared.task" } } });
    expect(pl.flowDefs.tripo_main.steps).toMatchObject({ 1: { flow: "ue-mcp-tripo:shared_flow" }, 2: { task: "ue-mcp-tripo:shared.task" } });
    expect(pl.records[1].degraded).toContainEqual(expect.stringContaining("flows.shared_flow: an earlier plugin already provides a flow of that name; it runs as ue-mcp-tripo:shared_flow"));

    // Hook steps get the same rewrite (the manifest schema carries none yet).
    const rename = (m: Record<string, string>) => (n: string) => m[n];
    const main = withOwnNames({
      description: "hooks",
      steps: { 1: { task: "keep" } },
      on_start: [{ task: "shared.task" }],
      on_success: [{ flow: "shared_flow" }],
      on_failure: [{ task: "shared.task" }],
      finally: [{ task: "keep" }],
    } as never, rename({ "shared.task": "ue-mcp-tripo:shared.task" }), rename({ shared_flow: "ue-mcp-tripo:shared_flow" })) as unknown as Record<string, unknown>;
    expect(main.steps).toEqual({ 1: { task: "keep" } });
    expect(main.on_start).toEqual([{ task: "ue-mcp-tripo:shared.task" }]);
    expect(main.on_success).toEqual([{ flow: "ue-mcp-tripo:shared_flow" }]);
    expect(main.on_failure).toEqual([{ task: "ue-mcp-tripo:shared.task" }]);
    expect(main.finally).toEqual([{ task: "keep" }]);
  });

  it("records a skill install's version only after the copy succeeds", () => {
    const dir = provider("tripo", "0.1.0", [], { "skills/guide/SKILL.md": "---\nname: guide\ndescription: how to use tripo\n---\n# guide\n" });
    write(path.join(project, ".claude", "skills"), "a file where the skills folder goes");
    expect(() => installSkillSet(project, "ue-mcp-tripo", path.join(dir, "skills"), "0.1.0")).toThrow();
    expect(recordedSkillVersion(project, "ue-mcp-tripo")).toBeUndefined();
  });

  it("prunes a lockfile left from removed sources, except on a read-only load", async () => {
    const lock = JSON.stringify({ version: 1, sources: { gone: { commit: "a".repeat(40), fetch: "0000000000000000", origin: "acme/gone", pin: "tag v1.0.0" } } }, null, 2) + "\n";
    write(path.join(project, SOURCES_LOCKFILE), lock);
    await loadPlugins(TOOLS(), [], project, "1.4.16", undefined, { readOnly: true });
    expect(fs.readFileSync(path.join(project, SOURCES_LOCKFILE), "utf-8")).toBe(lock);
    await load([]);
    const after = JSON.parse(fs.readFileSync(path.join(project, SOURCES_LOCKFILE), "utf-8")) as { sources: Record<string, unknown> };
    expect(after.sources).toEqual({});
  });

  it("never lets a plugin task name replace a built-in", async () => {
    provider("tripo", "0.1.0", ["  source_control.status:", "    class_path: tasks/Generate"]);
    const pl = await load(["ue-mcp-tripo"]);
    expect(pl.taskRegistrations.map((r) => r.name)).not.toContain("source_control.status");
    expect(pl.taskRegistrations.map((r) => r.name)).toContain("ue-mcp-tripo:source_control.status");
  });

  it("skips the second of two packages that fold to one source name, and renames a plugin a project source shadows", async () => {
    pkg("@a/b-c", "0.1.0", ["actionPrefix: one", "tasks:", "  one.t:", "    class_path: tasks/Generate"], { "dist/tasks/Generate.js": taskFile("one") });
    pkg("a-b-c", "0.1.0", ["actionPrefix: two", "tasks:", "  two.t:", "    class_path: tasks/Generate"], { "dist/tasks/Generate.js": taskFile("two") });
    let pl = await loadPlugins(TOOLS(), [{ name: "@a/b-c" }, { name: "a-b-c" }], project, "1.4.16");
    expect(pl.records.map((r) => r.status)).toEqual(["active", "skipped"]);
    expect(pl.records[1].statusReason).toMatch(/source name "a-b-c" is also @a\/b-c's/);

    provider("tripo");
    write(path.join(root, "flows", "ue-mcp.yml"), "flows: {}\n");
    write(path.join(project, "ue-mcp.yml"), "sources:\n  ue-mcp-tripo:\n    path: ../flows\n");
    pl = await load(["ue-mcp-tripo"]);
    expect(pl.records[0].status).toBe("active");
    expect(pl.sources!.sources["ue-mcp-tripo"].origin.kind).toBe("path");
    expect(pl.sources!.sources["ue-mcp-tripo-plugin"].origin.kind).toBe("host");
    expect((await dispatch(pl, "ue-mcp-tripo-plugin:tripo.generate")).plugin).toBe("tripo");
  });

  it("runs a user flow that names a plugin task by its old flat name", async () => {
    provider("tripo");
    perforce();
    write(path.join(project, "ue-mcp.yml"), [
      "flows:",
      "  mine:",
      "    steps:",
      "      1:",
      "        task: tripo.generate",
      "        options: { prompt: a crate }",
      "",
    ].join("\n"));
    const pl = await load(["ue-mcp-tripo", "ue-mcp-perforce"]);
    const s = session(pl);
    const tool = createFlowTool(buildLoadRegistry([...pl.tools], s), () => loadFlowConfig(pl.tools, project, flowContribution(s)).config);
    const ctx: ToolContext = { bridge, project: new ProjectContext() };

    const mine = (await tool.handler(ctx, { action: "run", flowName: "mine" })) as { success: boolean; steps: Array<{ data?: Record<string, unknown> }> };
    expect(mine.success, JSON.stringify(mine)).toBe(true);
    expect(mine.steps[0].data).toMatchObject({ plugin: "tripo", options: { prompt: "a crate" } });

    // A plugin's own flow keeps its flat name and its rollback default.
    const cfg = loadFlowConfig(pl.tools, project, flowContribution(s)).config;
    expect(cfg.flows.p4_sweep.rollback_on_failure).toBe(true);
    expect(Object.keys(cfg.flows).some((n) => n.startsWith("ue-mcp-perforce:"))).toBe(false);
    const sweep = (await tool.handler(ctx, { action: "run", flowName: "p4_sweep" })) as { success: boolean };
    expect(sweep.success).toBe(true);
  });

  it("gives a plugin task its settings and secrets through the task context", async () => {
    provider("tripo", "0.1.0", [
      "config:",
      "  loadouts:",
      "    prop: { faceLimit: 5000 }",
      "secrets:",
      "  - name: TRIPO_API_KEY",
      "    label: Tripo API key",
    ]);
    vi.stubEnv("TRIPO_API_KEY", "k-123");
    const pl = await load(["ue-mcp-tripo"], { tripo: { loadouts: { prop: { faceLimit: 800 } } } });
    const data = await dispatch(pl, "tripo.generate");
    expect(data.config).toEqual({ loadouts: { prop: { faceLimit: 800 } } });
    expect(data.fromCtx).toBe(true);
    expect(data.key).toBe("k-123");
  });

  it("reinstalls a plugin's skills on load only when its version moved since the last install", async () => {
    const skill = "---\nname: guide\ndescription: how to use tripo\n---\n# guide\n";
    provider("tripo", "0.1.0", [], { "skills/guide/SKILL.md": skill });
    const installed = path.join(project, ".claude", "skills", "tripo-guide", "SKILL.md");

    // No install recorded (a plain npm install): the start leaves skills to `ue-mcp plugin install`.
    await load(["ue-mcp-tripo"]);
    expect(fs.existsSync(installed)).toBe(false);

    // An earlier install of 0.0.9 is recorded: the start follows the package to 0.1.0.
    installSkillSet(project, "ue-mcp-tripo", path.join(project, "node_modules", "ue-mcp-tripo", "skills"), "0.0.9");
    fs.rmSync(path.join(project, ".claude"), { recursive: true });
    await load(["ue-mcp-tripo"]);
    expect(fs.existsSync(installed)).toBe(true);
    expect(recordedSkillVersion(project, "ue-mcp-tripo")).toBe("0.1.0");

    // A skill the user deleted stays deleted while the version holds.
    fs.rmSync(path.dirname(installed), { recursive: true });
    await load(["ue-mcp-tripo"]);
    expect(fs.existsSync(installed)).toBe(false);
  });

  it("redeploys a native module on load only over a recorded install of another version", async () => {
    const dir = provider("tripo", "0.1.0", [
      "nativeModule:",
      "  uePluginName: Tripo_Bridge",
      "  minBridgeApi: 0",
      "  source: native/Tripo_Bridge",
    ], { "native/Tripo_Bridge/Tripo_Bridge.uplugin": "{}" });
    const deployed = path.join(project, "Plugins", "Tripo_Bridge", "Tripo_Bridge.uplugin");

    // Never installed with `ue-mcp plugin install`: nothing is copied.
    await load(["ue-mcp-tripo"]);
    expect(fs.existsSync(deployed)).toBe(false);

    const native = { source: "native/Tripo_Bridge", uePluginName: "Tripo_Bridge" };
    syncNativeModule(project, "ue-mcp-tripo", dir, native, "0.0.9", true);
    fs.writeFileSync(deployed, "old");
    await load(["ue-mcp-tripo"]);
    expect(fs.readFileSync(deployed, "utf-8")).toBe("{}");
    expect(readNativeModulesState(project)["ue-mcp-tripo"].pluginVersion).toBe("0.1.0");

    // The next load copies nothing: the state already records this version.
    fs.writeFileSync(deployed, "edited");
    await load(["ue-mcp-tripo"]);
    expect(fs.readFileSync(deployed, "utf-8")).toBe("edited");
  });

  it("syncs nothing for a plugin that ends up skipped", async () => {
    const dir = provider("tripo", "0.1.0", [
      "nativeModule:",
      "  uePluginName: Tripo_Bridge",
      "  minBridgeApi: 0",
      "  source: native/Tripo_Bridge",
    ], { "native/Tripo_Bridge/Tripo_Bridge.uplugin": "{}" });
    syncNativeModule(project, "ue-mcp-tripo", dir, { source: "native/Tripo_Bridge", uePluginName: "Tripo_Bridge" }, "0.0.9", true);
    fs.writeFileSync(path.join(project, "Plugins", "Tripo_Bridge", "Tripo_Bridge.uplugin"), "old");
    fs.rmSync(path.join(dir, "dist"), { recursive: true });
    const pl = await load(["ue-mcp-tripo"]);
    expect(pl.records[0].status).toBe("skipped");
    expect(fs.readFileSync(path.join(project, "Plugins", "Tripo_Bridge", "Tripo_Bridge.uplugin"), "utf-8")).toBe("old");
  });

  it("takes a ^ pin from ue-mcp.local.yml over ue-mcp.yml's", async () => {
    provider("tripo", "0.2.4");
    perforce();
    write(path.join(project, "ue-mcp.yml"), "plugins:\n  - name: ue-mcp-tripo\n    version: 0.1.0\n");
    write(path.join(project, "ue-mcp.local.yml"), "plugins:\n  - name: ue-mcp-tripo\n    version: ^0.2.0\n  - name: ue-mcp-meshy\n");
    // The global file serves every project: a plugin this one has not installed is left out quietly.
    write(path.join(root, "global.yml"), "plugins:\n  - name: ue-mcp-perforce\n  - name: ue-mcp-elsewhere\n");
    const entries = readLayeredPluginsList(project);
    expect(entries).toEqual([
      { name: "ue-mcp-tripo", version: "^0.2.0" },
      { name: "ue-mcp-meshy" },
      { name: "ue-mcp-perforce" },
    ]);
    const pl = await loadPlugins(TOOLS(), entries.slice(0, 1), project, "1.4.16");
    expect(pl.records[0]).toMatchObject({ status: "active", version: "0.2.4" });
  });

  it("skips only the plugin whose class does not resolve", async () => {
    provider("meshy");
    provider("tripo");
    fs.rmSync(path.join(project, "node_modules", "ue-mcp-tripo", "dist"), { recursive: true });
    const pl = await load(["ue-mcp-meshy", "ue-mcp-tripo"]);
    expect(pl.records.map((r) => r.status)).toEqual(["active", "skipped"]);
    expect(pl.records[1].statusReason).toMatch(/task 'tripo\.generate' load failed: .*dist[\\/]tasks[\\/]tasks[\\/]Generate\.js/s);
    expect((await dispatch(pl, "meshy.generate")).plugin).toBe("meshy");
  });

  it("loads the plugins alone when the project's sources: cannot load", async () => {
    provider("tripo");
    write(path.join(project, "ue-mcp.yml"), "sources:\n  broken:\n    path: ../nowhere\n");
    const pl = await load(["ue-mcp-tripo"]);
    expect(pl.records[0].status).toBe("active");
    expect(Object.keys(pl.sources!.sources)).toEqual(["ue-mcp-tripo"]);
  });

  it("leaves the lockfile byte for byte when a git source fails and the plugins load alone", async () => {
    provider("tripo");
    write(path.join(project, "ue-mcp.yml"), [
      "sources:",
      "  pinned:",
      "    github: acme/pinned-flows",
      "    tag: v1.0.0",
      "  broken:",
      `    git: ${pathToFileURL(path.join(root, "no-such-repo")).href}`,
      "    branch: main",
      "",
    ].join("\n"));
    const lock = JSON.stringify({ version: 1, sources: { pinned: { commit: "a".repeat(40), fetch: "0000000000000000", origin: "acme/pinned-flows", pin: "tag v1.0.0" } } }, null, 2) + "\n";
    write(path.join(project, SOURCES_LOCKFILE), lock);
    const pl = await load(["ue-mcp-tripo"]);
    expect(pl.records[0].status).toBe("active");
    expect(fs.readFileSync(path.join(project, SOURCES_LOCKFILE), "utf-8")).toBe(lock);
  }, 60_000);

  it("ignores everything in the cache folder once a git source is fetched", async () => {
    const repo = path.join(root, "repo");
    write(path.join(repo, "ue-mcp.yml"), "flows:\n  bake:\n    steps:\n      1: { task: source_control.status }\n");
    const git = (...args: string[]) => execFileSync("git", args, { cwd: repo, stdio: "ignore" });
    git("init", "-q", "-b", "main");
    git("add", ".");
    git("-c", "user.email=t@example.com", "-c", "user.name=t", "commit", "-q", "-m", "init");
    write(path.join(project, "ue-mcp.yml"), `sources:\n  repo:\n    git: ${pathToFileURL(repo).href}\n    branch: main\n`);
    const loaded = await loadProjectSources(project);
    expect(loaded.sources.repo.origin.kind).toBe("git");
    expect(fs.readFileSync(path.join(project, ".ue-mcp", "sources", ".gitignore"), "utf-8")).toBe("*\n");
  }, 60_000);

  it("builds the stdio shim's instructions without fetching, writing the lockfile or syncing a plugin", async () => {
    const dir = provider("tripo", "0.1.0", [
      "nativeModule:",
      "  uePluginName: Tripo_Bridge",
      "  minBridgeApi: 0",
      "  source: native/Tripo_Bridge",
    ], {
      "native/Tripo_Bridge/Tripo_Bridge.uplugin": "{}",
      "skills/guide/SKILL.md": "---\nname: guide\ndescription: how to use tripo\n---\n# guide\n",
    });
    syncNativeModule(project, "ue-mcp-tripo", dir, { source: "native/Tripo_Bridge", uePluginName: "Tripo_Bridge" }, "0.0.9", true);
    fs.writeFileSync(path.join(project, "Plugins", "Tripo_Bridge", "Tripo_Bridge.uplugin"), "old");
    installSkillSet(project, "ue-mcp-tripo", path.join(dir, "skills"), "0.0.9");
    fs.rmSync(path.join(project, ".claude"), { recursive: true });
    write(path.join(project, "ue-mcp.yml"), [
      "plugins:",
      "  - name: ue-mcp-tripo",
      "sources:",
      "  shared:",
      "    github: acme/shared-flows",
      "    tag: v1.0.0",
      "",
    ].join("\n"));
    const uproject = path.join(project, "Game.uproject");
    write(uproject, JSON.stringify({ FileVersion: 3, Plugins: [] }));

    const text = await startupInstructions(uproject);
    expect(typeof text).toBe("string");
    expect(fs.existsSync(path.join(project, SOURCES_LOCKFILE))).toBe(false);
    expect(fs.existsSync(path.join(project, ".ue-mcp", "sources"))).toBe(false);
    expect(fs.readFileSync(path.join(project, "Plugins", "Tripo_Bridge", "Tripo_Bridge.uplugin"), "utf-8")).toBe("old");
    expect(fs.existsSync(path.join(project, ".claude", "skills", "tripo-guide"))).toBe(false);
    expect(recordedSkillVersion(project, "ue-mcp-tripo")).toBe("0.0.9");
  });

  it("drops an override of a source that did not load, instead of failing every flow", () => {
    write(path.join(project, "ue-mcp.yml"), [
      "sources:",
      "  studio:",
      "    path: ../studio",
      "flows:",
      "  studio:bake:",
      "    steps:",
      "      1:",
      "        options: { note: x }",
      "  mine:",
      "    steps:",
      "      1: { task: source_control.status }",
      "",
    ].join("\n"));
    const cfg = loadFlowConfig(TOOLS(), project).config;
    expect(Object.keys(cfg.flows)).toContain("mine");
    expect(Object.keys(cfg.flows)).not.toContain("studio:bake");
  });

  it("skips a config layer whose plugins: does not parse and keeps the others", () => {
    provider("tripo");
    write(path.join(project, "ue-mcp.yml"), "plugins:\n  - name: ue-mcp-tripo\n");
    write(path.join(project, "ue-mcp.local.yml"), "plugins: [\n");
    expect(readLayeredPluginsList(project)).toEqual([{ name: "ue-mcp-tripo" }]);
  });

  it("reads no file and writes no lockfile when there are no plugins and no sources", async () => {
    const pl = await load([]);
    expect(pl.sources).toBeUndefined();
    expect(fs.existsSync(path.join(project, SOURCES_LOCKFILE))).toBe(false);
    expect(fs.existsSync(path.join(project, ".ue-mcp"))).toBe(false);
  });
});
