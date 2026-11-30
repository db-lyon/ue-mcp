/**
 * Plugin-provided UI, the core side (#1963): the manifest's `ui:`, `secrets:`,
 * `displayName` and per-action `visibility`; reading views from the package;
 * the list, view and call routes with the ownership and visibility rules; and
 * the sandbox proxy listener.
 */
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { afterEach, beforeEach, describe, expect, it } from "vitest";
import { parseManifest, type PluginManifest } from "../../src/extensions/manifest.js";
import { loadPluginViews, MCP_APP_MIME, MAX_VIEW_BYTES, viewsFingerprint, type PluginUiRecord } from "../../src/extensions/plugin-ui.js";
import { pluginUiList, pluginUiRoutes, type PluginUiDeps } from "../../src/daemon/plugin-ui-routes.js";
import { handleSandboxRequest, parseProxyCsp, proxyCspHeader, startSandboxProxy, SANDBOX_PROXY_PATH } from "../../src/daemon/sandbox-proxy.js";
import type { PluginRecord } from "../../src/extensions/loader.js";
import type { RouteRequest } from "../../src/daemon/router.js";
import type { ToolDef } from "../../src/surface/tool-types.js";

const base = { actionPrefix: "demo" };

describe("manifest: ui, buttons, secrets, displayName, visibility", () => {
  it("parses a view, a row button, secrets and app-only visibility", () => {
    const { manifest, dropped } = parseManifest({
      ...base,
      displayName: "Demo Connector",
      ui: {
        views: { "settings.html": { entry: "ui/settings.html", title: "Demo", csp: { connectDomains: ["https://api.demo.example"] }, permissions: ["clipboardWrite"] } },
        buttons: [{ id: "settings", label: "Settings", view: "ui://demo/settings.html" }],
      },
      secrets: [{ name: "DEMO_API_KEY", label: "Demo API key", url: "https://demo.example/keys" }],
      provides: { demo: { actions: { status: { task: "t", visibility: ["app"] }, run: { task: "t" } } } },
    });
    expect(dropped).toEqual([]);
    expect(manifest.displayName).toBe("Demo Connector");
    expect(manifest.ui!.views["settings.html"].csp!.connectDomains).toEqual(["https://api.demo.example"]);
    expect(manifest.ui!.views["settings.html"].csp!.resourceDomains).toEqual([]);
    expect(manifest.ui!.buttons).toEqual([{ id: "settings", label: "Settings", view: "ui://demo/settings.html" }]);
    expect(manifest.secrets).toEqual([{ name: "DEMO_API_KEY", label: "Demo API key", url: "https://demo.example/keys" }]);
    expect(manifest.provides.demo.actions.status.visibility).toEqual(["app"]);
    expect(manifest.provides.demo.actions.run.visibility).toBeUndefined();
  });

  it("drops a button naming a view the plugin does not declare, and keeps the views", () => {
    const { manifest, dropped } = parseManifest({
      ...base,
      ui: { views: { a: { entry: "a.html" } }, buttons: [{ id: "x", label: "X", view: "ui://demo/missing" }] },
    });
    expect(manifest.ui!.views.a).toBeDefined();
    expect(manifest.ui!.buttons).toEqual([]);
    expect(dropped.map((d) => d.path)).toEqual(["ui.buttons"]);
  });

  it("drops a view whose CSP names something other than an origin, and only that view", () => {
    const { manifest, dropped } = parseManifest({
      ...base,
      ui: { views: { good: { entry: "g.html" }, bad: { entry: "b.html", csp: { connectDomains: ["*"] } } } },
    });
    expect(Object.keys(manifest.ui!.views)).toEqual(["good"]);
    expect(dropped.map((d) => d.path)).toEqual(["ui.views.bad"]);
  });

  it("drops a secret list with a bad name or a duplicate, and the plugin still loads", () => {
    expect(parseManifest({ ...base, secrets: [{ name: "1BAD", label: "x" }] }).dropped.map((d) => d.path)).toEqual(["secrets"]);
    const dup = parseManifest({ ...base, secrets: [{ name: "K", label: "a" }, { name: "k", label: "b" }] });
    expect(dup.manifest.secrets).toEqual([]);
    expect(dup.dropped.map((d) => d.path)).toEqual(["secrets"]);
  });

  it("drops an action with an unknown visibility value, not the category", () => {
    const { manifest, dropped } = parseManifest({
      ...base,
      provides: { demo: { actions: { a: { task: "t", visibility: ["agent"] }, b: { task: "t" } } } },
    });
    expect(Object.keys(manifest.provides.demo.actions)).toEqual(["b"]);
    expect(dropped.map((d) => d.path)).toEqual(["provides.demo.actions.a"]);
  });
});

describe("loadPluginViews", () => {
  let dir: string;
  beforeEach(() => {
    dir = fs.mkdtempSync(path.join(os.tmpdir(), "ue-mcp-views-"));
  });
  afterEach(() => fs.rmSync(dir, { recursive: true, force: true }));

  const manifestWith = (views: Record<string, unknown>, buttons: unknown[] = []): PluginManifest =>
    parseManifest({ ...base, ui: { views, buttons } }).manifest;

  it("reads, hashes and serves a view at ui://<prefix>/<name>", () => {
    fs.mkdirSync(path.join(dir, "ui"));
    fs.writeFileSync(path.join(dir, "ui", "s.html"), "<p>hi</p>");
    const degraded: string[] = [];
    const { views, buttons } = loadPluginViews(
      manifestWith({ "s.html": { entry: "ui/s.html", prefersBorder: true, permissions: ["camera"] } }, [{ id: "s", label: "S", view: "ui://demo/s.html" }]),
      dir,
      degraded,
    );
    expect(degraded).toEqual([]);
    expect(views).toHaveLength(1);
    expect(views[0]).toMatchObject({ uri: "ui://demo/s.html", name: "s.html", html: "<p>hi</p>", meta: { prefersBorder: true, permissions: { camera: {} } } });
    expect(views[0].hash).toMatch(/^[0-9a-f]{64}$/);
    expect(buttons).toEqual([{ id: "s", label: "S", view: "ui://demo/s.html" }]);
  });

  it("drops a missing, escaping or oversized view, and the button that opened it", () => {
    fs.writeFileSync(path.join(dir, "big.html"), Buffer.alloc(MAX_VIEW_BYTES + 1, 32));
    const degraded: string[] = [];
    const { views, buttons } = loadPluginViews(
      manifestWith(
        { gone: { entry: "nope.html" }, out: { entry: "../outside.html" }, big: { entry: "big.html" } },
        [{ id: "g", label: "G", view: "ui://demo/gone" }],
      ),
      dir,
      degraded,
    );
    expect(views).toEqual([]);
    expect(buttons).toEqual([]);
    expect(degraded.join("\n")).toMatch(/ui\.views\.gone: entry 'nope\.html' not found/);
    expect(degraded.join("\n")).toMatch(/ui\.views\.out: .*outside the plugin package/);
    expect(degraded.join("\n")).toMatch(/ui\.views\.big: .*at most/);
    expect(degraded.join("\n")).toMatch(/ui\.buttons\.g: its view 'ui:\/\/demo\/gone' was dropped/);
  });

  it("drops a button that names a view under another plugin's prefix", () => {
    fs.writeFileSync(path.join(dir, "a.html"), "a");
    const degraded: string[] = [];
    const m = manifestWith({ a: { entry: "a.html" } });
    m.ui!.buttons = [{ id: "x", label: "X", view: "ui://other/a" }];
    expect(loadPluginViews(m, dir, degraded).buttons).toEqual([]);
    expect(degraded).toEqual(["ui.buttons.x: 'ui://other/a' is not under this plugin's ui://demo/"]);
  });
});

// ── Routes ──────────────────────────────────────────────────────────

const appTool = { name: "demo_app" } as ToolDef;

function record(name: string, prefix: string, ui: Partial<PluginUiRecord>, extra: Partial<PluginRecord> = {}): PluginRecord {
  return {
    name,
    version: "1.0.0",
    actionPrefix: prefix,
    pkgDir: "/x",
    manifestPath: "/x/ue-mcp.plugin.yml",
    injected: {},
    provided: {},
    knowledge: {},
    flows: [],
    tasks: [],
    status: "active",
    degraded: [],
    ui: { views: [], buttons: [], actions: [], ...ui },
    ...extra,
  };
}

const demo = record(
  "ue-mcp-demo",
  "demo",
  {
    views: [{ uri: "ui://demo/settings.html", name: "settings.html", title: "Demo", hash: "a".repeat(64), html: "<p>demo</p>", meta: { csp: { connectDomains: [], resourceDomains: [], frameDomains: [], baseUriDomains: [] } } }],
    buttons: [{ id: "settings", label: "Settings", view: "ui://demo/settings.html" }],
    actions: [
      { category: "demo", action: "run", visibility: ["model", "app"] },
      { category: "demo", action: "secret_model_only", visibility: ["model"] },
      { category: "demo_app", action: "status", visibility: ["app"] },
    ],
    appTool,
  },
  { displayName: "Demo Connector" },
);
const other = record("ue-mcp-other", "other", {
  views: [{ uri: "ui://other/v", name: "v", hash: "b".repeat(64), html: "<p>other</p>", meta: {} }],
  actions: [{ category: "other", action: "wipe", visibility: ["model", "app"] }],
});

function deps(calls: Array<{ via: string; category: string; action: string; args: Record<string, unknown> }>): PluginUiDeps {
  return {
    records: () => [demo, other, record("ue-mcp-skipped", "sk", {}, { status: "skipped" })],
    callAction: async (category, action, args) => {
      calls.push({ via: "action", category, action, args });
      return { content: [{ type: "text", text: `${category}.${action}` }] };
    },
    callTool: async (tool, input) => {
      const { action, ...args } = input;
      calls.push({ via: "tool", category: tool.name, action: String(action), args });
      return { content: [{ type: "text", text: `${tool.name}.${String(action)}` }], isError: false };
    },
    proxy: () => ({ origin: "http://127.0.0.1:5", url: "http://127.0.0.1:5/sandbox/app-proxy.html" }),
  };
}

function req(opts: { query?: Record<string, string>; body?: unknown; headers?: Record<string, string> } = {}): RouteRequest {
  return {
    method: "GET",
    path: "/",
    url: new URL("http://127.0.0.1/"),
    params: {},
    query: new URLSearchParams(opts.query ?? {}),
    body: async () => opts.body,
    req: { headers: opts.headers ?? {} } as RouteRequest["req"],
    res: {} as RouteRequest["res"],
  };
}

describe("plugin UI routes", () => {
  it("lists active plugins' views, buttons and the proxy", () => {
    const list = pluginUiList(deps([]).records(), deps([]).proxy());
    expect(list.proxy).toEqual({ origin: "http://127.0.0.1:5", url: "http://127.0.0.1:5/sandbox/app-proxy.html" });
    expect(list.plugins.map((p) => p.plugin)).toEqual(["ue-mcp-demo", "ue-mcp-other"]);
    expect(list.plugins[0]).toEqual({
      plugin: "ue-mcp-demo",
      displayName: "Demo Connector",
      version: "1.0.0",
      actionPrefix: "demo",
      views: [{
        uri: "ui://demo/settings.html",
        name: "settings.html",
        title: "Demo",
        mimeType: MCP_APP_MIME,
        hash: "a".repeat(64),
        csp: { connectDomains: [], resourceDomains: [], frameDomains: [], baseUriDomains: [] },
        permissions: {},
      }],
      buttons: [{ id: "settings", label: "Settings", view: "ui://demo/settings.html" }],
    });
    expect(list.plugins[1].displayName).toBeNull();
  });

  it("serves a view with its ETag, answers 304 on a match and 404 for an unknown URI", async () => {
    const routes = pluginUiRoutes(deps([]));
    const got = await routes["plugins.ui.view"](req({ query: { uri: "ui://demo/settings.html" } }));
    expect(got).toMatchObject({ status: 200, headers: { etag: `"${"a".repeat(64)}"` } });
    const body = JSON.parse((got as { raw: string }).raw);
    expect(body).toEqual({ uri: "ui://demo/settings.html", mimeType: MCP_APP_MIME, text: "<p>demo</p>", hash: "a".repeat(64), _meta: { ui: demo.ui!.views[0].meta } });
    expect(await routes["plugins.ui.view"](req({ query: { uri: "ui://demo/settings.html" }, headers: { "if-none-match": `"${"a".repeat(64)}"` } }))).toMatchObject({ status: 304 });
    expect(await routes["plugins.ui.view"](req({ query: { uri: "ui://sk/x" } }))).toMatchObject({ status: 404, body: { code: "unknown_view" } });
    expect(await routes["plugins.ui.view"](req())).toMatchObject({ status: 400, body: { code: "bad_request" } });
  });

  it("runs a view's call to its own app action on the hidden tool, and to a both-visible one on its category", async () => {
    const calls: Parameters<typeof deps>[0] = [];
    const routes = pluginUiRoutes(deps(calls));
    const app = await routes["plugins.ui.call"](req({ body: { uri: "ui://demo/settings.html", action: "status", args: { verbose: true, action: "smuggled" } } }));
    expect(app).toEqual({ status: 200, body: { content: [{ type: "text", text: "demo_app.status" }], isError: false } });
    const model = await routes["plugins.ui.call"](req({ body: { uri: "ui://demo/settings.html", action: "demo.run" } }));
    expect(model).toMatchObject({ status: 200, body: { isError: false } });
    expect(calls).toEqual([
      { via: "tool", category: "demo_app", action: "status", args: { verbose: true } },
      { via: "action", category: "demo", action: "run", args: {} },
    ]);
  });

  it("refuses another plugin's action, a core action, a model-only action and an unknown one", async () => {
    const calls: Parameters<typeof deps>[0] = [];
    const routes = pluginUiRoutes(deps(calls));
    const call = (action: string, uri = "ui://demo/settings.html") => routes["plugins.ui.call"](req({ body: { uri, action } }));
    expect(await call("other.wipe")).toMatchObject({ status: 403, body: { code: "not_own_action" } });
    expect(await call("wipe")).toMatchObject({ status: 403, body: { code: "not_own_action" } });
    expect(await call("project.get_status")).toMatchObject({ status: 403, body: { code: "not_own_action" } });
    expect(await call("secret_model_only")).toMatchObject({ status: 403, body: { code: "not_app_visible" } });
    expect(await call("nothing")).toMatchObject({ status: 404, body: { code: "unknown_action" } });
    expect(await call("demo.nothing")).toMatchObject({ status: 404, body: { code: "unknown_action" } });
    expect(await call("status", "ui://nobody/v")).toMatchObject({ status: 404, body: { code: "unknown_view" } });
    // The other plugin's view cannot reach demo's app action either.
    expect(await call("status", "ui://other/v")).toMatchObject({ status: 403, body: { code: "not_own_action" } });
    expect(await routes["plugins.ui.call"](req({ body: { uri: "ui://demo/settings.html" } }))).toMatchObject({ status: 400, body: { code: "bad_request" } });
    expect(await routes["plugins.ui.call"](req({ body: { uri: "ui://demo/settings.html", action: "status", args: [1] } }))).toMatchObject({ status: 400 });
    expect(calls).toEqual([]);
  });

  it("fingerprints a view set by URI and hash, in any order", () => {
    const a = { uri: "ui://a/x", hash: "1" };
    const b = { uri: "ui://b/y", hash: "2" };
    expect(viewsFingerprint([a, b])).toBe(viewsFingerprint([b, a]));
    expect(viewsFingerprint([a, b])).not.toBe(viewsFingerprint([a, { ...b, hash: "3" }]));
  });
});

// ── Sandbox proxy ───────────────────────────────────────────────────

describe("sandbox proxy", () => {
  it("builds the spec default CSP, widened only by declared origins", () => {
    const none = proxyCspHeader({});
    expect(none).toContain("default-src 'none'");
    expect(none).toContain("connect-src 'none'");
    expect(none).toContain("frame-ancestors http://127.0.0.1:* http://localhost:*");
    const wide = proxyCspHeader({ connectDomains: ["https://api.example.com"], resourceDomains: ["https://cdn.example.com"] });
    expect(wide).toContain("connect-src https://api.example.com");
    expect(wide).toContain("script-src 'self' 'unsafe-inline' https://cdn.example.com");
    expect(() => parseProxyCsp(JSON.stringify({ connectDomains: ["javascript:alert(1)"] }))).toThrow(/not an origin/);
    expect(() => parseProxyCsp("{")).toThrow(/JSON object/);
  });

  it("serves the proxy page on its own loopback origin with no token, and nothing else", async () => {
    const proxy = await startSandboxProxy();
    try {
      expect(proxy.url).toBe(`http://127.0.0.1:${proxy.port}${SANDBOX_PROXY_PATH}`);
      const csp = encodeURIComponent(JSON.stringify({ connectDomains: ["https://api.example.com"] }));
      const page = await fetch(`${proxy.url}?csp=${csp}`);
      expect(page.status).toBe(200);
      expect(page.headers.get("content-security-policy")).toContain("connect-src https://api.example.com");
      const html = await page.text();
      expect(html).toContain("ui/notifications/sandbox-proxy-ready");
      expect(html).toContain("ui/notifications/sandbox-resource-ready");
      expect((await fetch(`${proxy.origin}/v1/health`)).status).toBe(404);
      expect((await fetch(`${proxy.url}?csp=${encodeURIComponent('{"frameDomains":["*"]}')}`)).status).toBe(400);
    } finally {
      await proxy.close();
    }
  });

  it("refuses a request that names it by another host", () => {
    let status = 0;
    const res = { writeHead: (s: number) => ((status = s), { end: () => {} }), end: () => {} } as never;
    handleSandboxRequest({ url: SANDBOX_PROXY_PATH, method: "GET", headers: { host: "rebind.example:9" } } as never, res, 9);
    expect(status).toBe(403);
  });
});
