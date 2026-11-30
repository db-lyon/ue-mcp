// @session independent: Serves the views of the plugins the daemon loaded and bridges their calls. Reads the loaded records; holds no state.
/**
 * The plugin UI routes (feature `plugins.ui`, db-lyon/ue-mcp#1963): the list
 * of every active plugin's views and row buttons, one view's HTML, and the
 * call route a view's `tools/call` is forwarded to.
 *
 * Core enforces the call policy itself rather than trusting the host: a view
 * calls only actions its own plugin added, and only those whose `visibility`
 * includes `app`. Nothing here knows any plugin; the manifest says it all.
 */
import { MCP_APP_MIME, type PluginActionRef, type PluginUiView } from "../extensions/plugin-ui.js";
import type { PluginRecord } from "../extensions/loader.js";
import type { ToolDef } from "../surface/tool-types.js";
import type {
  PluginUiCallRefusal,
  PluginUiInfo,
  PluginUiList,
  PluginUiViewResource,
} from "../contract/daemon.js";
import type { RouteHandlers, RouteResult } from "./router.js";
import { objectBody } from "./router.js";

/** What the call route hands back: an MCP CallToolResult. */
export interface UiCallResult {
  content: unknown[];
  isError?: boolean;
}

export interface PluginUiDeps {
  /** Every plugin the daemon loaded, one record per package. */
  records(): PluginRecord[];
  /** Run an action on a category the session's graph has, as an MCP call would. */
  callAction(category: string, action: string, args: Record<string, unknown>): Promise<UiCallResult>;
  /** Run an action on a tool outside the graph (a plugin's hidden app tool). */
  callTool(tool: ToolDef, input: Record<string, unknown>): Promise<UiCallResult>;
  /** The sandbox proxy, once it listens. */
  proxy(): { origin: string; url: string } | null;
}

type PluginUiRouteName = "plugins.ui" | "plugins.ui.view" | "plugins.ui.call";

const refuse = (status: number, code: PluginUiCallRefusal, error: string): RouteResult => ({ status, body: { error, code } });

/** Active plugins with a UI record, first record per package. */
function uiPlugins(records: PluginRecord[]): Array<PluginRecord & { ui: NonNullable<PluginRecord["ui"]> }> {
  const seen = new Set<string>();
  const out: Array<PluginRecord & { ui: NonNullable<PluginRecord["ui"]> }> = [];
  for (const r of records) {
    if (r.status !== "active" || !r.ui || seen.has(r.name)) continue;
    seen.add(r.name);
    out.push(r as PluginRecord & { ui: NonNullable<PluginRecord["ui"]> });
  }
  return out;
}

/** The view a URI names, with the plugin that owns it. */
export function findView(records: PluginRecord[], uri: string): { plugin: PluginRecord & { ui: NonNullable<PluginRecord["ui"]> }; view: PluginUiView } | null {
  for (const plugin of uiPlugins(records)) {
    const view = plugin.ui.views.find((v) => v.uri === uri);
    if (view) return { plugin, view };
  }
  return null;
}

/** GET /v1/plugins/ui, built from the loaded records. */
export function pluginUiList(records: PluginRecord[], proxy: PluginUiList["proxy"]): PluginUiList {
  const plugins: PluginUiInfo[] = uiPlugins(records)
    .filter((p) => p.ui.views.length > 0)
    .map((p) => ({
      plugin: p.name,
      displayName: p.displayName ?? null,
      version: p.version,
      actionPrefix: p.actionPrefix,
      views: p.ui.views.map((v) => ({
        uri: v.uri,
        name: v.name,
        ...(v.title ? { title: v.title } : {}),
        mimeType: MCP_APP_MIME,
        hash: v.hash,
        ...(v.meta.prefersBorder !== undefined ? { prefersBorder: v.meta.prefersBorder } : {}),
        ...(v.meta.csp ? { csp: v.meta.csp } : {}),
        permissions: v.meta.permissions ?? {},
      })),
      buttons: p.ui.buttons.map((b) => ({ id: b.id, label: b.label, view: b.view })),
    }));
  return { proxy, plugins };
}

/**
 * Resolve the action a view asked for against its own plugin's actions:
 * `<category>.<action>`, or a bare name that is unique among them. Returns the
 * refusal when it is not the plugin's or is not callable from a view.
 */
export function resolveViewAction(
  plugin: PluginRecord & { ui: NonNullable<PluginRecord["ui"]> },
  records: PluginRecord[],
  requested: string,
): { ref: PluginActionRef } | { refusal: RouteResult } {
  const own = plugin.ui.actions;
  const dot = requested.indexOf(".");
  let matches: PluginActionRef[];
  if (dot > 0) {
    const category = requested.slice(0, dot);
    const action = requested.slice(dot + 1);
    matches = own.filter((a) => a.category === category && a.action === action);
  } else {
    matches = own.filter((a) => a.action === requested);
  }
  if (matches.length > 1) {
    return { refusal: refuse(400, "bad_request", `'${requested}' names more than one of ${plugin.name}'s actions; call it as <category>.<action> (${matches.map((m) => `${m.category}.${m.action}`).join(", ")})`) };
  }
  const ref = matches[0];
  if (!ref) {
    // Someone else's: another plugin's action, or a core one.
    const elsewhere = dot > 0
      ? !own.some((a) => a.category === requested.slice(0, dot))
      : records.some((r) => r.name !== plugin.name && r.ui?.actions.some((a) => a.action === requested));
    if (elsewhere) {
      return { refusal: refuse(403, "not_own_action", `a view of ${plugin.name} may call only ${plugin.name}'s own actions, and '${requested}' is not one of them`) };
    }
    return { refusal: refuse(404, "unknown_action", `${plugin.name} has no action '${requested}'`) };
  }
  if (!ref.visibility.includes("app")) {
    return { refusal: refuse(403, "not_app_visible", `${plugin.name}'s action '${ref.category}.${ref.action}' is not callable from a view: its visibility does not include app`) };
  }
  return { ref };
}

/** The /v1/plugins/ui routes. */
export function pluginUiRoutes(deps: PluginUiDeps): Pick<RouteHandlers, PluginUiRouteName> {
  return {
    "plugins.ui": () => ({ status: 200, body: pluginUiList(deps.records(), deps.proxy()) }),
    "plugins.ui.view": ({ query, req }) => {
      const uri = query.get("uri");
      if (!uri) return refuse(400, "bad_request", "uri is required: ?uri=ui://<actionPrefix>/<view>");
      const hit = findView(deps.records(), uri);
      if (!hit) return refuse(404, "unknown_view", `no loaded plugin serves ${uri}`);
      const etag = `"${hit.view.hash}"`;
      if (req.headers["if-none-match"] === etag) return { status: 304, headers: { etag }, raw: "" };
      const body: PluginUiViewResource = {
        uri: hit.view.uri,
        mimeType: MCP_APP_MIME,
        text: hit.view.html,
        hash: hit.view.hash,
        _meta: { ui: hit.view.meta },
      };
      return { status: 200, headers: { "content-type": "application/json", etag, "cache-control": "no-cache" }, raw: JSON.stringify(body) };
    },
    "plugins.ui.call": async (r) => {
      let raw: unknown;
      try {
        raw = await r.body();
      } catch {
        return refuse(400, "bad_request", "the body must be JSON: { uri, action, args? }");
      }
      const b = objectBody(raw);
      if (typeof b.uri !== "string" || typeof b.action !== "string" || b.action === "") {
        return refuse(400, "bad_request", "the body must be { uri, action, args? }");
      }
      if (b.args !== undefined && (typeof b.args !== "object" || b.args === null || Array.isArray(b.args))) {
        return refuse(400, "bad_request", "args must be an object");
      }
      const records = deps.records();
      const hit = findView(records, b.uri);
      if (!hit) return refuse(404, "unknown_view", `no loaded plugin serves ${b.uri}`);
      const resolved = resolveViewAction(hit.plugin, records, b.action);
      if ("refusal" in resolved) return resolved.refusal;
      const { ref } = resolved;
      const args = { ...((b.args as Record<string, unknown> | undefined) ?? {}) };
      // The routing key is the route's to set, never the view's.
      delete args.action;
      const appTool = hit.plugin.ui.appTool;
      const result = appTool && ref.category === appTool.name
        ? await deps.callTool(appTool, { ...args, action: ref.action })
        : await deps.callAction(ref.category, ref.action, args);
      return { status: 200, body: { content: result.content, isError: result.isError === true } };
    },
  };
}
