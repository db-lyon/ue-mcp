// @session independent: The static, data-free sandbox proxy page on its own loopback listener. Holds no state beyond the socket.
/**
 * The sandbox proxy origin MCP Apps requires of a web host (db-lyon/ue-mcp#1963):
 * a view is never rendered in the host page's origin, but in an inner iframe
 * of a proxy page served from another one. The daemon serves that page on a
 * second listener on 127.0.0.1, so every local web host it serves gets a
 * distinct origin without a new host name.
 *
 * The listener serves `GET /sandbox/app-proxy.html` and nothing else. It
 * needs no token, because it holds no data: the host hands the view's HTML to
 * the page over postMessage. The page speaks the spec's handshake
 * (`ui/notifications/sandbox-proxy-ready`, `ui/notifications/sandbox-resource-ready`)
 * and relays every other message both ways, accepting a parent only on a
 * loopback origin. `?csp=` carries the view's declared CSP, which becomes the
 * page's Content-Security-Policy header and so the inner document's too.
 */
import * as http from "node:http";
import type { PluginUiCsp } from "../contract/daemon.js";
import { UI_CSP_ORIGIN_RE } from "../extensions/manifest.js";
import { warn } from "../core/log.js";

export const SANDBOX_PROXY_PATH = "/sandbox/app-proxy.html";

const CSP_KEYS = ["connectDomains", "resourceDomains", "frameDomains", "baseUriDomains"] as const;

/** Parse `?csp=`: a JSON object of origin lists. Throws on anything else. */
export function parseProxyCsp(raw: string | null): Partial<PluginUiCsp> {
  if (raw === null || raw === "") return {};
  let parsed: unknown;
  try {
    parsed = JSON.parse(raw);
  } catch {
    throw new Error("csp must be a JSON object");
  }
  if (!parsed || typeof parsed !== "object" || Array.isArray(parsed)) throw new Error("csp must be a JSON object");
  const out: Partial<PluginUiCsp> = {};
  for (const key of CSP_KEYS) {
    const list = (parsed as Record<string, unknown>)[key];
    if (list === undefined) continue;
    if (!Array.isArray(list) || list.length > 32) throw new Error(`csp.${key} must be a list of at most 32 origins`);
    for (const d of list) {
      if (typeof d !== "string" || !UI_CSP_ORIGIN_RE.test(d)) throw new Error(`csp.${key} holds '${String(d)}', which is not an origin`);
    }
    out[key] = list as string[];
  }
  return out;
}

/**
 * The Content-Security-Policy for a view: the MCP Apps default (nothing
 * remote; inline and same-origin scripts and styles; data: images and media)
 * widened only by the domains the view declared.
 */
export function proxyCspHeader(csp: Partial<PluginUiCsp>): string {
  const res = (csp.resourceDomains ?? []).join(" ");
  const withRes = (base: string): string => (res ? `${base} ${res}` : base);
  const list = (domains: string[] | undefined, none: string): string => (domains && domains.length ? domains.join(" ") : none);
  return [
    "default-src 'none'",
    `script-src ${withRes("'self' 'unsafe-inline'")}`,
    `style-src ${withRes("'self' 'unsafe-inline'")}`,
    `img-src ${withRes("'self' data: blob:")}`,
    `media-src ${withRes("'self' data: blob:")}`,
    `font-src ${withRes("'self' data:")}`,
    `connect-src ${list(csp.connectDomains, "'none'")}`,
    `frame-src ${list(csp.frameDomains, "'none'")}`,
    `base-uri ${list(csp.baseUriDomains, "'self'")}`,
    "form-action 'none'",
    "frame-ancestors http://127.0.0.1:* http://localhost:*",
  ].join("; ");
}

/** The proxy page. Static: the same bytes for every view. */
export const SANDBOX_PROXY_HTML = `<!doctype html>
<html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Sandbox</title>
<style>html,body{margin:0;padding:0;height:100%;overflow:hidden;background:transparent}iframe{display:block;width:100%;height:100%;border:0}</style>
</head><body><script>
(function () {
  "use strict";
  var LOOPBACK = /^http:\\/\\/(127\\.0\\.0\\.1|localhost)(:\\d+)?$/;
  if (window.self === window.top) throw new Error("The sandbox proxy only runs inside a host's iframe.");
  var host = document.referrer ? new URL(document.referrer).origin : "";
  if (!LOOPBACK.test(host)) throw new Error("The sandbox proxy only serves a host on this computer.");
  var own = window.location.origin;
  var PERMS = { camera: "camera", microphone: "microphone", geolocation: "geolocation", clipboardWrite: "clipboard-write" };
  var inner = document.createElement("iframe");
  inner.setAttribute("sandbox", "allow-scripts allow-same-origin allow-forms");
  document.body.appendChild(inner);
  window.addEventListener("message", function (event) {
    if (event.source === window.parent) {
      if (event.origin !== host) return;
      var data = event.data;
      if (data && data.method === "ui/notifications/sandbox-resource-ready") {
        var p = data.params || {};
        if (typeof p.sandbox === "string") inner.setAttribute("sandbox", p.sandbox);
        var allow = Object.keys(p.permissions || {}).filter(function (k) { return PERMS[k]; }).map(function (k) { return PERMS[k]; });
        if (allow.length) inner.setAttribute("allow", allow.join("; "));
        if (typeof p.html === "string") {
          var doc = inner.contentDocument || (inner.contentWindow && inner.contentWindow.document);
          if (doc) { doc.open(); doc.write(p.html); doc.close(); } else { inner.srcdoc = p.html; }
        }
        return;
      }
      if (inner.contentWindow) inner.contentWindow.postMessage(data, "*");
    } else if (event.source === inner.contentWindow) {
      if (event.origin !== own && event.origin !== "null") return;
      window.parent.postMessage(event.data, host);
    }
  });
  window.parent.postMessage({ jsonrpc: "2.0", method: "ui/notifications/sandbox-proxy-ready", params: {} }, host);
})();
</script></body></html>
`;

export interface SandboxProxy {
  origin: string;
  url: string;
  port: number;
  close(): Promise<void>;
}

/** Whether a request names this listener by a loopback host, so a rebinding name cannot reach it. */
function loopbackHost(req: http.IncomingMessage, port: number): boolean {
  const host = req.headers.host;
  return host === `127.0.0.1:${port}` || host === `localhost:${port}`;
}

/** Answer one request to the proxy listener. Exported for tests. */
export function handleSandboxRequest(req: http.IncomingMessage, res: http.ServerResponse, port: number): void {
  const url = new URL(req.url ?? "/", "http://127.0.0.1");
  if (!loopbackHost(req, port)) {
    res.writeHead(403).end();
    return;
  }
  if (url.pathname !== SANDBOX_PROXY_PATH) {
    res.writeHead(404).end();
    return;
  }
  if (req.method !== "GET" && req.method !== "HEAD") {
    res.writeHead(405, { allow: "GET, HEAD" }).end();
    return;
  }
  let csp: Partial<PluginUiCsp>;
  try {
    csp = parseProxyCsp(url.searchParams.get("csp"));
  } catch (e) {
    res.writeHead(400, { "content-type": "text/plain; charset=utf-8" }).end((e as Error).message);
    return;
  }
  res.writeHead(200, {
    "content-type": "text/html; charset=utf-8",
    "content-security-policy": proxyCspHeader(csp),
    "cache-control": "no-store",
    "referrer-policy": "no-referrer",
    "x-content-type-options": "nosniff",
  });
  res.end(req.method === "HEAD" ? undefined : SANDBOX_PROXY_HTML);
}

/** Start the proxy listener on a free loopback port. */
export async function startSandboxProxy(): Promise<SandboxProxy> {
  let port = 0;
  const server = http.createServer((req, res) => handleSandboxRequest(req, res, port));
  await new Promise<void>((resolve, reject) => {
    server.once("error", reject);
    server.listen(0, "127.0.0.1", () => resolve());
  });
  server.on("error", (e) => warn("daemon", "sandbox proxy error", e));
  port = (server.address() as { port: number }).port;
  const origin = `http://127.0.0.1:${port}`;
  return {
    origin,
    url: `${origin}${SANDBOX_PROXY_PATH}`,
    port,
    close: () => new Promise<void>((resolve) => {
      server.close(() => resolve());
      server.closeAllConnections?.();
    }),
  };
}
