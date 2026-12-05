/**
 * Two plugins shaped like Meshy and Tripo both name `class_path:
 * tasks/Generate`. The class path is a file inside each package, so each
 * plugin's `generate` must run its own class: registering the path globally
 * let the second plugin's class replace the first's.
 */
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { loadPlugins } from "../../src/extensions/loader.js";
import { buildLoadRegistry } from "../../src/sessions/session-load.js";
import { categoryTool } from "../../src/surface/category-tool.js";
import type { ToolDef } from "../../src/surface/tool-types.js";

let projectDir: string;

function plugin(prefix: string): void {
  const pkg = path.join(projectDir, "node_modules", `ue-mcp-${prefix}`);
  fs.mkdirSync(path.join(pkg, "dist", "tasks"), { recursive: true });
  fs.writeFileSync(path.join(pkg, "package.json"), JSON.stringify({ name: `ue-mcp-${prefix}`, version: "0.1.0", type: "module" }));
  fs.writeFileSync(path.join(pkg, "ue-mcp.plugin.yml"), [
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
    "",
  ].join("\n"));
  // The package has no flowkit of its own: flowkit's import hook gives a host
  // source the server's copy, as a published plugin's peer dependency resolves.
  fs.writeFileSync(path.join(pkg, "dist", "tasks", "Generate.js"), [
    'import { BaseTask } from "@db-lyon/flowkit";',
    "export default class Generate extends BaseTask {",
    `  get taskName() { return "${prefix}.generate"; }`,
    `  async execute() { return { success: true, data: { plugin: "${prefix}" } }; }`,
    "}",
    "",
  ].join("\n"));
}

beforeAll(() => {
  projectDir = fs.mkdtempSync(path.join(os.tmpdir(), "ue-mcp-class-path-"));
  plugin("meshy");
  plugin("tripo");
});

afterAll(() => {
  fs.rmSync(projectDir, { recursive: true, force: true });
});

function baseTools(): ToolDef[] {
  return [categoryTool("gameplay", "Gameplay", { noop: { kind: "handler", effect: "read", description: "n", handler: async () => ({}) } })];
}

describe("plugins sharing a class_path", () => {
  it("runs each plugin's own class for its task", async () => {
    const pluginLoad = await loadPlugins(baseTools(), [{ name: "ue-mcp-meshy" }, { name: "ue-mcp-tripo" }], projectDir, "1.4.16");
    expect(pluginLoad.records.map((r) => r.status)).toEqual(["active", "active"]);
    const registry = buildLoadRegistry(pluginLoad.tools, { pluginLoad, configDir: projectDir, sources: undefined });

    for (const prefix of ["meshy", "tripo"]) {
      // The task definition names the plugin's own registration, not the shared file path.
      const def = pluginLoad.taskDefs[`${prefix}.generate`];
      const task = await registry.create(def.class_path!, {}, {});
      const result = (await task.run()) as { data?: { plugin?: string } };
      expect(result.data?.plugin).toBe(prefix);
    }
  });
});
