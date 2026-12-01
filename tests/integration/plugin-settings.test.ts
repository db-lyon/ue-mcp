/**
 * A plugin's `config:` defaults with the project's `pluginConfig.<slug>`
 * overrides over them, read by a task as `this.config` through a real tool call.
 */
import * as path from "node:path";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { covers } from "../helpers/covers.js";
import { FakeBridge } from "../fake-bridge.js";
import { json, McpServer, Sandbox } from "./harness.js";
import { FLOWKIT_URL, placeInstalled, pluginsYml, writePluginPackage } from "./plugin-fixtures.js";

let sb: Sandbox;
let bridge: FakeBridge;
let server: McpServer;

const PLUGIN = "ue-mcp-cfgfix";

const manifest = `actionPrefix: cfg
inject:
  project:
    show:
      task: cfg_show
      description: Reports the plugin's merged settings
config:
  model: v2
  limits: { a: 1, b: 2 }
  tags: [x]
  drop: me
tasks:
  cfg_show:
    class_path: tasks/show
`;

const showTask = `import { BaseTask } from ${JSON.stringify(FLOWKIT_URL)};
export default class Show extends BaseTask {
  get taskName() { return "cfgfix.show"; }
  async execute() {
    let writeRefused = false;
    try { "use strict"; this.config.limits.a = 99; } catch { writeRefused = true; }
    return { success: true, data: { config: this.config, frozen: Object.isFrozen(this.config), writeRefused } };
  }
}
`;

beforeAll(async () => {
  sb = new Sandbox();
  const uproject = sb.makeProject("Game", {
    config: pluginsYml([PLUGIN], `  pluginConfig:\n    cfgfix:\n      groups: { off: false }\n      model: v3\n      limits: { b: 9 }\n      tags: [y, z]\n      drop: null\n`),
  });
  const projectDir = path.dirname(uproject);
  placeInstalled(projectDir, writePluginPackage(sb.path("src", "cfgfix"), {
    name: PLUGIN,
    version: "1.0.0",
    manifest,
    files: { "tasks/show.js": showTask },
  }));
  bridge = await FakeBridge.start({ projectDir, handlers: {} });
  server = await McpServer.start(sb, { projects: [uproject], strategy: "full", port: null });
}, 60_000);

afterAll(async () => {
  await server?.close();
  await bridge?.stop();
  sb?.cleanup();
});

describe("plugin settings", () => {
  it("hands a task the defaults with the project's overrides merged over them, frozen", async () => {
    covers("plugin.load.settings");
    const r = await server.call("project", { action: "cfg_show" });
    expect(r.isError, r.text).toBe(false);
    const out = json<{ config: Record<string, unknown>; frozen: boolean; writeRefused: boolean }>(r);
    expect(out.config).toEqual({ model: "v3", limits: { a: 1, b: 9 }, tags: ["y", "z"] });
    expect(out.frozen).toBe(true);
    expect(out.writeRefused).toBe(true);
  });
});
