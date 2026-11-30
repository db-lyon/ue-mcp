// @session independent: Reads the views a plugin ships and indexes the actions a view may call. Pure over its arguments.
/**
 * The core side of plugin-provided UI (db-lyon/ue-mcp#1963): the views a
 * plugin's manifest declares under `ui:`, read from its package once at load
 * and served from memory as MCP Apps resources, and the index of the plugin's
 * own actions that the view call route checks ownership and visibility
 * against. Core knows nothing about any one plugin's UI; it serves the files
 * and bridges the calls.
 */
import * as crypto from "node:crypto";
import * as fs from "node:fs";
import type { ToolDef } from "../surface/tool-types.js";
import { pathInPackage } from "./package-paths.js";
import {
  UI_VIEW_URI_RE,
  uiViewUri,
  type ActionVisibility,
  type ManifestUiButton,
  type ManifestUiCsp,
  type PluginManifest,
  type UiPermission,
} from "./manifest.js";

/** The MIME type MCP Apps gives a view resource. */
export const MCP_APP_MIME = "text/html;profile=mcp-app";

/** The largest view served, so a read over a relay or stdio stays cheap. */
export const MAX_VIEW_BYTES = 2 * 1024 * 1024;

/** `_meta.ui` of a view resource, in the spec's shape. */
export interface UiResourceMeta {
  csp?: ManifestUiCsp;
  /** The spec's object form: `{ camera: {} }`. */
  permissions?: Partial<Record<UiPermission, Record<string, never>>>;
  prefersBorder?: boolean;
}

/** One view, read and hashed at load. */
export interface PluginUiView {
  uri: string;
  name: string;
  title?: string;
  /** sha256 of the HTML, hex. */
  hash: string;
  html: string;
  meta: UiResourceMeta;
}

/** One action of the plugin a view might call, and who may call it. */
export interface PluginActionRef {
  /** The category tool it is on, or `<actionPrefix>_app` for an app-only action. */
  category: string;
  /** The action name on that tool. */
  action: string;
  visibility: readonly ActionVisibility[];
}

/** What a loaded plugin brings to the UI routes. */
export interface PluginUiRecord {
  views: PluginUiView[];
  buttons: ManifestUiButton[];
  /** Every action the plugin added, model-visible or not. */
  actions: PluginActionRef[];
  /** The hidden tool holding the plugin's app-only actions; never advertised. */
  appTool?: ToolDef;
}

/** The hidden tool name for a plugin's app-only actions. */
export function appToolName(actionPrefix: string): string {
  return `${actionPrefix}_app`;
}

/** `_meta.ui` for a view as the manifest declares it; empty parts are left out. */
export function viewMeta(view: NonNullable<PluginManifest["ui"]>["views"][string]): UiResourceMeta {
  const meta: UiResourceMeta = {};
  if (view.csp) meta.csp = view.csp;
  if (view.permissions.length > 0) meta.permissions = Object.fromEntries(view.permissions.map((p) => [p, {}]));
  if (view.prefersBorder !== undefined) meta.prefersBorder = view.prefersBorder;
  return meta;
}

/**
 * Read a plugin's views and buttons. A view whose file is missing, outside
 * the package or too large is dropped with a reason in `degraded`, and so is
 * a button that names a view of another plugin or one that was dropped.
 */
export function loadPluginViews(
  manifest: PluginManifest,
  pkgDir: string,
  degraded: string[],
): { views: PluginUiView[]; buttons: ManifestUiButton[] } {
  const ui = manifest.ui;
  if (!ui) return { views: [], buttons: [] };
  const views: PluginUiView[] = [];
  for (const [name, view] of Object.entries(ui.views)) {
    const unit = `ui.views.${name}`;
    let html: string;
    try {
      const abs = pathInPackage(pkgDir, view.entry, "view entry");
      const stat = fs.statSync(abs);
      if (!stat.isFile()) throw new Error(`entry '${view.entry}' is not a file`);
      if (stat.size > MAX_VIEW_BYTES) throw new Error(`entry '${view.entry}' is ${stat.size} bytes; a view is at most ${MAX_VIEW_BYTES}`);
      html = fs.readFileSync(abs, "utf-8");
    } catch (e) {
      degraded.push(`${unit}: ${(e as NodeJS.ErrnoException).code === "ENOENT" ? `entry '${view.entry}' not found` : (e as Error).message}`);
      continue;
    }
    views.push({
      uri: uiViewUri(manifest.actionPrefix, name),
      name,
      ...(view.title ? { title: view.title } : {}),
      hash: crypto.createHash("sha256").update(html).digest("hex"),
      html,
      meta: viewMeta(view),
    });
  }
  const served = new Set(views.map((v) => v.uri));
  const buttons: ManifestUiButton[] = [];
  for (const b of ui.buttons) {
    const prefix = UI_VIEW_URI_RE.exec(b.view)?.[1];
    if (prefix !== manifest.actionPrefix) {
      degraded.push(`ui.buttons.${b.id}: '${b.view}' is not under this plugin's ui://${manifest.actionPrefix}/`);
    } else if (!served.has(b.view)) {
      degraded.push(`ui.buttons.${b.id}: its view '${b.view}' was dropped`);
    } else {
      buttons.push(b);
    }
  }
  return { views, buttons };
}

/** A fingerprint of a set of views, for `plugins.ui.changed`. */
export function viewsFingerprint(views: Iterable<{ uri: string; hash: string }>): string {
  const lines = [...views].map((v) => `${v.uri} ${v.hash}`).sort();
  return crypto.createHash("sha256").update(lines.join("\n")).digest("hex").slice(0, 16);
}
