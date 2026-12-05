/**
 * Installed plugins load through flowkit as host sources (Phase B of sources:).
 * Fixtures copy the shapes of the real plugins: Meshy and Tripo provide their
 * own category and both name `class_path: tasks/Generate`; Perforce injects
 * `p4_` actions into a built-in category and ships a flow over its tasks.
 */
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { z } from "zod";
import { loadPlugins } from "../../src/extensions/loader.js";
import { syncNativeModule, readNativeModulesState } from "../../src/extensions/native-deploy.js";
import { pluginSourceName } from "../../src/extensions/plugin-sources.js";
import { readLayeredPluginsList } from "../../src/extensions/plugins-list.js";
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

  it("installs a plugin's skills when it loads", async () => {
    provider("tripo", "0.1.0", [], { "skills/guide/SKILL.md": "---\nname: guide\ndescription: how to use tripo\n---\n# guide\n" });
    await load(["ue-mcp-tripo"]);
    expect(fs.existsSync(path.join(project, ".claude", "skills", "tripo-guide", "SKILL.md"))).toBe(true);
  });

  it("deploys a native module once per plugin version", async () => {
    const dir = provider("tripo", "0.1.0", [
      "nativeModule:",
      "  uePluginName: Tripo_Bridge",
      "  minBridgeApi: 0",
      "  source: native/Tripo_Bridge",
    ], { "native/Tripo_Bridge/Tripo_Bridge.uplugin": "{}" });
    await load(["ue-mcp-tripo"]);
    const deployed = path.join(project, "Plugins", "Tripo_Bridge", "Tripo_Bridge.uplugin");
    expect(fs.existsSync(deployed)).toBe(true);
    expect(readNativeModulesState(project)["ue-mcp-tripo"].pluginVersion).toBe("0.1.0");

    // The next load copies nothing: the state already records this version.
    fs.writeFileSync(deployed, "edited");
    await load(["ue-mcp-tripo"]);
    expect(fs.readFileSync(deployed, "utf-8")).toBe("edited");
    const native = { source: "native/Tripo_Bridge", uePluginName: "Tripo_Bridge" };
    expect(syncNativeModule(project, "ue-mcp-tripo", dir, native, "0.1.0")).toBeNull();
    // A new version copies again.
    expect(syncNativeModule(project, "ue-mcp-tripo", dir, native, "0.2.0")?.filesCopied).toBe(1);
    expect(fs.readFileSync(deployed, "utf-8")).toBe("{}");
  });

  it("takes a ^ pin from ue-mcp.local.yml over ue-mcp.yml's", async () => {
    provider("tripo", "0.2.4");
    write(path.join(project, "ue-mcp.yml"), "plugins:\n  - name: ue-mcp-tripo\n    version: 0.1.0\n");
    write(path.join(project, "ue-mcp.local.yml"), "plugins:\n  - name: ue-mcp-tripo\n    version: ^0.2.0\n  - name: ue-mcp-meshy\n");
    write(path.join(root, "global.yml"), "plugins:\n  - name: ue-mcp-perforce\n");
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
});
