/**
 * Plugin-provided UI through a real daemon (#1963): a fixture plugin ships a
 * settings view, a row button, a declared secret and app-only actions; the
 * daemon lists and serves the view, runs the view's calls with core's
 * ownership and visibility rules, serves the sandbox proxy on its own origin,
 * and the plugin's secret store reaches a child process's environment.
 */
import * as fs from "node:fs";
import * as path from "node:path";
import { afterAll, beforeAll, describe, expect, it } from "vitest";
import { covers } from "../helpers/covers.js";
import { Sandbox, stopSandboxDaemons } from "./harness.js";
import { base, bearer, call, startDaemonCli, type Discovery } from "./daemon-fakes.js";
import { FLOWKIT_URL, placeInstalled, pluginsYml, writePluginPackage } from "./plugin-fixtures.js";

const DEMO = "ue-mcp-demo-ui";
const OTHER = "ue-mcp-other-ui";
const KEY = "UE_MCP_INTEG_DEMO_KEY";
const VALUE = "demo-4f8e2a91c7b3d605";
const VIEW_HTML = "<!doctype html><html><body><p>demo settings</p></body></html>";

let sb: Sandbox;
let d: Discovery;

/**
 * The fixture's tasks. `secret` reports the declared secret's status, sets or
 * clears it, and `probe` starts a child process that says only whether it saw
 * the variable and how long it was, never the value.
 */
const tasks = {
  "tasks/secret.js": `import { BaseTask } from ${JSON.stringify(FLOWKIT_URL)};
export default class Secret extends BaseTask {
  get taskName() { return "demo.secret"; }
  async execute() {
    const op = this.options && this.options.op;
    if (op === "set") await this.secrets.set(${JSON.stringify(KEY)}, this.options.apiKey);
    if (op === "clear") await this.secrets.clear(${JSON.stringify(KEY)});
    return { success: true, data: { status: this.secrets.status(${JSON.stringify(KEY)}) } };
  }
}
`,
  "tasks/probe.js": `import { BaseTask } from ${JSON.stringify(FLOWKIT_URL)};
import { execFileSync } from "node:child_process";
export default class Probe extends BaseTask {
  get taskName() { return "demo.probe"; }
  async execute() {
    const out = execFileSync(process.execPath, ["-e", "const v = process.env[" + JSON.stringify(${JSON.stringify(KEY)}) + "]; process.stdout.write(JSON.stringify({ seen: !!v, length: v ? v.length : 0 }))"], { encoding: "utf8" });
    return { success: true, data: JSON.parse(out) };
  }
}
`,
  "ui/settings.html": VIEW_HTML,
};

const demoManifest = `actionPrefix: demoui
displayName: Demo Connector
secrets:
  - { name: ${KEY}, label: Demo API key, url: "https://demo.example/keys" }
ui:
  views:
    settings.html: { entry: ui/settings.html, title: Demo, csp: { connectDomains: ["https://api.demo.example"] } }
  buttons:
    - { id: settings, label: Settings, view: "ui://demoui/settings.html" }
provides:
  demoui:
    description: The demo plugin's category
    actions:
      probe: { task: demo_probe, effect: read, description: Whether a child process sees the key }
      model_only: { task: demo_probe, effect: read, visibility: [model], description: Not for views }
      secret: { task: demo_secret, effect: read, visibility: [app], schema: { op: { type: string }, apiKey: { type: string } } }
tasks:
  demo_secret: { class_path: tasks/secret }
  demo_probe: { class_path: tasks/probe }
`;

const otherManifest = `actionPrefix: otherui
ui:
  views:
    v: { entry: ui/v.html }
provides:
  otherui:
    actions:
      wipe: { task: other_probe, effect: read }
tasks:
  other_probe: { class_path: tasks/probe }
`;

beforeAll(async () => {
  sb = new Sandbox();
  const project = sb.makeProject("UiGame", { config: pluginsYml([DEMO, OTHER]) });
  const projectDir = path.dirname(project);
  placeInstalled(projectDir, writePluginPackage(sb.path("pkgs", "demo"), { name: DEMO, version: "1.2.3", manifest: demoManifest, files: tasks }));
  placeInstalled(projectDir, writePluginPackage(sb.path("pkgs", "other"), {
    name: OTHER,
    version: "0.1.0",
    manifest: otherManifest,
    files: { "tasks/probe.js": tasks["tasks/probe.js"], "ui/v.html": "<p>other</p>" },
  }));
  d = await startDaemonCli(sb, project, { [KEY]: undefined });
}, 90_000);

afterAll(async () => {
  await stopSandboxDaemons(sb);
  sb?.cleanup();
});

const DEMO_VIEW = "ui://demoui/settings.html";
const viewCall = (action: string, args?: Record<string, unknown>, uri = DEMO_VIEW) => call(d, "POST", "/v1/plugins/ui/call", { uri, action, ...(args ? { args } : {}) });
const data = (r: { body: { content: Array<{ text: string }> } }): any => JSON.parse(r.body.content[0].text);

describe("plugin UI routes", () => {
  it("lists each plugin's views and row buttons, with its display name, and the sandbox proxy", async () => {
    covers("daemon.plugin-ui");
    const health = await call(d, "GET", "/v1/health");
    expect(health.body.features).toContain("plugins.ui");

    const installed = await call(d, "GET", "/v1/plugins");
    const row = (installed.body.plugins as Array<Record<string, unknown>>).find((p) => p.name === DEMO);
    expect(row).toMatchObject({ displayName: "Demo Connector", buttons: [{ id: "settings", label: "Settings", view: DEMO_VIEW }] });

    const list = await call(d, "GET", "/v1/plugins/ui");
    expect(list.status).toBe(200);
    expect(list.body.plugins.map((p: { plugin: string }) => p.plugin).sort()).toEqual([DEMO, OTHER].sort());
    const demo = list.body.plugins.find((p: { plugin: string }) => p.plugin === DEMO);
    expect(demo).toMatchObject({
      displayName: "Demo Connector",
      version: "1.2.3",
      actionPrefix: "demoui",
      buttons: [{ id: "settings", label: "Settings", view: DEMO_VIEW }],
      views: [{ uri: DEMO_VIEW, name: "settings.html", title: "Demo", mimeType: "text/html;profile=mcp-app", permissions: {} }],
    });
    expect(demo.views[0].csp.connectDomains).toEqual(["https://api.demo.example"]);
    expect(demo.views[0].hash).toMatch(/^[0-9a-f]{64}$/);

    // The proxy is on its own loopback origin, needs no token, and serves only its page.
    const proxy = list.body.proxy as { origin: string; url: string };
    expect(proxy.origin).toMatch(/^http:\/\/127\.0\.0\.1:\d+$/);
    expect(proxy.origin).not.toBe(base(d));
    const csp = encodeURIComponent(JSON.stringify(demo.views[0].csp));
    const page = await fetch(`${proxy.url}?csp=${csp}`);
    expect(page.status).toBe(200);
    expect(page.headers.get("content-security-policy")).toContain("connect-src https://api.demo.example");
    expect(await page.text()).toContain("ui/notifications/sandbox-proxy-ready");
    expect((await fetch(`${proxy.origin}/v1/health`, { headers: bearer(d) })).status).toBe(404);
  });

  it("serves a view's HTML and _meta.ui with its ETag", async () => {
    covers("daemon.plugin-ui");
    const res = await fetch(`${base(d)}/v1/plugins/ui/view?uri=${encodeURIComponent(DEMO_VIEW)}`, { headers: bearer(d) });
    expect(res.status).toBe(200);
    const body = (await res.json()) as Record<string, any>;
    expect(body).toMatchObject({ uri: DEMO_VIEW, mimeType: "text/html;profile=mcp-app", text: VIEW_HTML });
    expect(body._meta.ui.csp.connectDomains).toEqual(["https://api.demo.example"]);
    const etag = res.headers.get("etag")!;
    expect(etag).toBe(`"${body.hash}"`);
    const again = await fetch(`${base(d)}/v1/plugins/ui/view?uri=${encodeURIComponent(DEMO_VIEW)}`, { headers: { ...bearer(d), "if-none-match": etag } });
    expect(again.status).toBe(304);
    expect((await call(d, "GET", `/v1/plugins/ui/view?uri=${encodeURIComponent("ui://nobody/x")}`)).body).toMatchObject({ code: "unknown_view" });
  });

  it("keeps an app-only action off the agent's surface", async () => {
    covers("daemon.plugin-ui");
    const actions = await call(d, "GET", "/v1/actions?categories=demoui");
    const names = (actions.body.actions as Array<{ category: string; action: string }>).map((a) => `${a.category}.${a.action}`);
    expect(names).toContain("demoui.probe");
    expect(names).not.toContain("demoui.secret");
  });

  it("refuses a view's call to another plugin's action, a core action and a model-only action", async () => {
    covers("daemon.plugin-ui");
    expect(await viewCall("otherui.wipe")).toMatchObject({ status: 403, body: { code: "not_own_action" } });
    expect(await viewCall("wipe")).toMatchObject({ status: 403, body: { code: "not_own_action" } });
    expect(await viewCall("project.get_status")).toMatchObject({ status: 403, body: { code: "not_own_action" } });
    expect(await viewCall("model_only")).toMatchObject({ status: 403, body: { code: "not_app_visible" } });
    expect(await viewCall("secret", undefined, "ui://otherui/v")).toMatchObject({ status: 403, body: { code: "not_own_action" } });
    expect(await viewCall("nothing")).toMatchObject({ status: 404, body: { code: "unknown_action" } });
  });
});

describe("plugin secret store", () => {
  it("stores a secret from a view's call, delivers it to a child process at once, and never returns it", async () => {
    covers("plugin.secrets");
    covers("daemon.plugin-ui");
    const before = await viewCall("secret");
    expect(before.status, before.text).toBe(200);
    expect(data(before).status).toEqual({ name: KEY, label: "Demo API key", url: "https://demo.example/keys", set: false, source: null });
    expect(data(await viewCall("demoui.probe"))).toEqual({ seen: false, length: 0 });

    const set = await viewCall("secret", { op: "set", apiKey: VALUE });
    expect(set.status, set.text).toBe(200);
    expect(set.text).not.toContain(VALUE);
    expect(data(set).status).toMatchObject({ set: true, source: "store" });
    // A child process the plugin starts sees it with no restart.
    expect(data(await viewCall("probe"))).toEqual({ seen: true, length: VALUE.length });

    const file = path.join(sb.home, ".ue-mcp", "plugin-secrets.json");
    expect(JSON.parse(fs.readFileSync(file, "utf8")).plugins[DEMO]).toEqual({ [KEY]: VALUE });
    if (process.platform !== "win32") expect(fs.statSync(file).mode & 0o777).toBe(0o600);

    const cleared = await viewCall("secret", { op: "clear" });
    expect(data(cleared).status).toMatchObject({ set: false, source: null });
    expect(data(await viewCall("probe"))).toEqual({ seen: false, length: 0 });
  });
});
