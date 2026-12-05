/**
 * A project's `sources:` (flowkit 0.19): loaded once per session, layered into
 * the flow config read on every call, and run through the session registry.
 * Engine-free: the "host action" is a handler category the registry registers
 * in code, which is what a bridge action is to flowkit.
 */
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { z } from "zod";
import { categoryTool } from "../../src/surface/category-tool.js";
import { createFlowTool } from "../../src/flow/flow-tool.js";
import { loadFlowConfig } from "../../src/flow/loader.js";
import { loadProjectSources, readSourceLayers, sourceEntriesOf, SOURCES_LOCKFILE } from "../../src/flow/sources.js";
import { buildLoadRegistry, flowContribution, type SessionLoad } from "../../src/sessions/session-load.js";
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

/** Echoes what it was called with, standing in for a bridge action. */
const probe = categoryTool(
  "probe",
  "Test-only category.",
  {
    echo: {
      kind: "handler",
      effect: "read",
      description: "Return the params.",
      handler: async (_ctx, params) => ({ file: params.file ?? null, note: params.note ?? null }),
    },
  },
  { file: z.string().optional(), note: z.string().optional() } as Record<string, z.ZodType>,
);
const TOOLS: ToolDef[] = [probe];

let root: string;
let project: string;

function write(file: string, text: string): void {
  fs.mkdirSync(path.dirname(file), { recursive: true });
  fs.writeFileSync(file, text);
}

beforeEach(() => {
  root = fs.mkdtempSync(path.join(os.tmpdir(), "ue-mcp-sources-"));
  project = path.join(root, "Game");
  vi.stubEnv("UE_MCP_GLOBAL_CONFIG", path.join(root, "global.yml"));
  vi.stubEnv("UE_MCP_ENV", "");
  write(path.join(root, "studio", "ue-mcp.yml"), [
    "ue-mcp:",
    "  version: 1",
    "plugins:",
    "  - name: ue-mcp-something",
    "flows:",
    "  bake:",
    "    description: Bake from the studio",
    "    on_editor_loss: fail",
    "    steps:",
    "      1:",
    "        task: probe.echo",
    "        options:",
    "          note: from-studio",
    "",
  ].join("\n"));
});

afterEach(() => {
  vi.unstubAllEnvs();
  fs.rmSync(root, { recursive: true, force: true });
});

async function session(): Promise<Pick<SessionLoad, "pluginLoad" | "configDir" | "sources">> {
  const sources = await loadProjectSources(project);
  return {
    configDir: project,
    sources,
    pluginLoad: { taskDefs: {}, flowDefs: {}, taskRegistrations: [], classPathRegistrations: [] } as unknown as SessionLoad["pluginLoad"],
  };
}

async function run(load: Awaited<ReturnType<typeof session>>, flowName: string): Promise<{ success: boolean; steps: Array<{ data?: Record<string, unknown>; error?: unknown }> }> {
  const tool = createFlowTool(buildLoadRegistry(TOOLS, load), () => loadFlowConfig(TOOLS, project, flowContribution(load)).config);
  const ctx: ToolContext = { bridge, project: new ProjectContext() };
  return (await tool.handler(ctx, { action: "run", flowName })) as never;
}

describe("project sources", () => {
  it("lists a path source's flow by identity and runs a host action from it", async () => {
    write(path.join(project, "ue-mcp.yml"), "sources:\n  studio:\n    path: ../studio\n");
    const load = await session();

    const cfg = loadFlowConfig(TOOLS, project, flowContribution(load)).config;
    expect(Object.keys(cfg.flows)).toContain("studio:bake");
    // ue-mcp's own flow field survives the source parse.
    expect(cfg.flows["studio:bake"].on_editor_loss).toBe("fail");

    const result = await run(load, "studio:bake");
    expect(result.success).toBe(true);
    expect(result.steps[0].data).toMatchObject({ note: "from-studio" });
  });

  it("skips the source's ue-mcp: block quietly and names its plugins: as not loaded", async () => {
    write(path.join(project, "ue-mcp.yml"), "sources:\n  studio:\n    path: ../studio\n");
    const loaded = await loadProjectSources(project);
    expect(loaded.warnings.some((w) => w.includes("ue-mcp"))).toBe(false);
    expect(loaded.warnings).toEqual([expect.stringMatching(/^studio: its plugins: are not loaded/)]);
  });

  it("deep-merges a host override over the source's flow", async () => {
    write(path.join(project, "ue-mcp.yml"), [
      "sources:",
      "  studio:",
      "    path: ../studio",
      "flows:",
      "  studio:bake:",
      "    steps:",
      "      1:",
      "        options:",
      "          note: from-host",
      "",
    ].join("\n"));
    const result = await run(await session(), "studio:bake");
    expect(result.steps[0].data).toMatchObject({ note: "from-host" });
  });

  it("refuses a host override of a flow the source does not define, naming the closest", async () => {
    write(path.join(project, "ue-mcp.yml"), "sources:\n  studio:\n    path: ../studio\nflows:\n  studio:bak:\n    steps: {}\n");
    const load = await session();
    expect(() => loadFlowConfig(TOOLS, project, flowContribution(load))).toThrow(/studio:bak.*Closest: studio:bake/);
  });

  it("resolves ${path.x} in ue-mcp.yml against the project folder", async () => {
    write(path.join(project, "ue-mcp.yml"), [
      "flows:",
      "  where:",
      "    steps:",
      "      1:",
      "        task: probe.echo",
      "        options:",
      "          file: ${path.Content/hero.fbx}",
      "",
    ].join("\n"));
    const load = await session();
    expect(sourceEntriesOf(load.sources)).toBeUndefined();
    const result = await run(load, "where");
    expect(result.success).toBe(true);
    expect(path.resolve(String(result.steps[0].data?.file))).toBe(path.join(project, "Content", "hero.fbx"));
  });

  it("keeps a host override's ${path.x} on the project folder when the task runs in the source", async () => {
    write(path.join(project, "ue-mcp.yml"), [
      "sources:",
      "  studio:",
      "    path: ../studio",
      "flows:",
      "  studio:bake:",
      "    steps:",
      "      1:",
      "        options:",
      "          file: ${path.Content/hero.fbx}",
      "",
    ].join("\n"));
    const result = await run(await session(), "studio:bake");
    expect(path.resolve(String(result.steps[0].data?.file))).toBe(path.join(project, "Content", "hero.fbx"));
  });

  it("lets ue-mcp.local.yml point a committed source at a local folder, with a warning", async () => {
    write(path.join(project, "ue-mcp.yml"), "sources:\n  studio:\n    github: acme/studio-flows\n    tag: v1.0.0\n");
    write(path.join(project, "ue-mcp.local.yml"), "sources:\n  studio:\n    path: ../studio\n");
    expect(readSourceLayers(project).localSources).toEqual({ studio: { path: "../studio" } });

    const loaded = await loadProjectSources(project);
    expect(loaded.sources.studio.origin.kind).toBe("local");
    expect(loaded.warnings.some((w) => w.includes("studio") && w.includes("../studio"))).toBe(true);
  });

  it("resolves a relative path in the user-global file from that file's folder", () => {
    write(path.join(root, "global.yml"), "sources:\n  studio:\n    path: studio\n");
    expect(readSourceLayers(project).localSources.studio.path).toBe(path.join(root, "studio"));
  });

  it("fails a frozen load on a missing or stale lockfile entry", async () => {
    write(path.join(project, "ue-mcp.yml"), "sources:\n  studio:\n    github: acme/studio-flows\n    tag: v1.0.0\n");
    await expect(loadProjectSources(project, { lock: "frozen" })).rejects.toThrow(/studio/);

    write(path.join(project, SOURCES_LOCKFILE), JSON.stringify({
      version: 1,
      sources: { studio: { commit: "a".repeat(40), fetch: "0000000000000000", origin: "acme/studio-flows", pin: "tag v0.9.0" } },
    }));
    await expect(loadProjectSources(project, { lock: "frozen" })).rejects.toThrow(/stale/i);
  });

  it("keeps the sources when the registry is rebuilt over other categories", async () => {
    // What applyCategories and a context projection do: a new registry over a
    // different tool list, from the same session load.
    write(path.join(project, "ue-mcp.yml"), "sources:\n  studio:\n    path: ../studio\n");
    const load = await session();
    const first = buildLoadRegistry(TOOLS, load);
    const rebuilt = buildLoadRegistry([], load);
    expect(Object.keys(rebuilt.sources)).toEqual(Object.keys(first.sources));
    expect(Object.keys(rebuilt.sources)).toContain("studio");
    expect(rebuilt.hostDir).toBe(path.resolve(project));
  });

  it("gives a registry the project folder as its host folder without any source", () => {
    const load = { configDir: project, sources: undefined, pluginLoad: { taskRegistrations: [], classPathRegistrations: [] } } as unknown as SessionLoad;
    expect(buildLoadRegistry(TOOLS, load).hostDir).toBe(project);
  });

  it("loads nothing and touches no lockfile without sources", async () => {
    write(path.join(project, "ue-mcp.yml"), "flows: {}\n");
    const loaded = await loadProjectSources(project);
    expect(loaded.sources).toEqual({});
    expect(fs.existsSync(path.join(project, SOURCES_LOCKFILE))).toBe(false);
  });
});
