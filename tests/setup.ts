import * as path from "node:path";
import { EditorBridge } from "../src/bridge/bridge.js";
import {
  assertLoopbackHost,
  bridgePortCandidates,
  describeMissingBridge,
  verifyTestProjectTarget,
} from "../scripts/bridge-target.mjs";

// One connection per project, not one per process (#817, plan item 7.1).
// The single module-global bridge is what made "drive two editors from one
// test process" unexpressible; keying by project root makes it ordinary.
const _bridges = new Map<string, EditorBridge>();
let _targetVerified = false;

/** The key a project's connection is cached under. */
function bridgeKey(projectDir?: string): string {
  return (projectDir ?? "")
    .split(path.sep)
    .join("/")
    .replace(/\/+$/, "")
    .toLowerCase();
}

// 127.0.0.1 rather than "localhost": on hosts where the IPv6 stack wins DNS,
// "localhost" resolves to ::1 and the client waits on an empty socket while the
// bridge owns the IPv4 loopback.
const TEST_BRIDGE_HOST = process.env.UE_MCP_TEST_HOST ?? "127.0.0.1";
const ENV_PORT = Number.parseInt(process.env.UE_MCP_TEST_PORT ?? "", 10);

/**
 * Connect to the bridge for tests/ue_mcp. The bridge binds a per-project port
 * and publishes it to that project's Saved/UE_MCP_Bridge/port.json, so the port
 * is discovered rather than assumed; UE_MCP_TEST_PORT still pins it when set.
 * The connected editor is then challenged for its project directory, and any
 * project other than tests/ue_mcp aborts the run before a single mutation.
 */
export async function getBridge(): Promise<EditorBridge> {
  return getBridgeFor();
}

/** Which editor a harness wants, and whether to enforce the test-project guard. */
export interface BridgeTarget {
  /**
   * Project root to find a bridge for. Omitted means the repo's own test
   * project, which is what every smoke file wants and the only target the
   * guard below permits.
   */
  projectDir?: string;
  /**
   * Verify the connected editor has the repo's test project open. On by
   * default, and only ever turned off for a harness talking to a bridge that
   * is not an editor at all.
   */
  verifyTarget?: boolean;
}

/**
 * Connect to one project's bridge. Repeat calls for the same project reuse the
 * connection; different projects get different ones, so a single test process
 * can drive several editors at once.
 */
export async function getBridgeFor(target: BridgeTarget = {}): Promise<EditorBridge> {
  const key = bridgeKey(target.projectDir);
  const cached = _bridges.get(key);
  if (cached?.isConnected) return cached;

  assertLoopbackHost(TEST_BRIDGE_HOST);
  // UE_MCP_TEST_PORT pins the repo's own test project, so it must not be
  // applied to a harness that named a different project.
  const { candidates, lockfile } = bridgePortCandidates({
    explicitPort: !target.projectDir && Number.isInteger(ENV_PORT) ? ENV_PORT : null,
    projectDir: target.projectDir,
  });

  let lastError: string | null = null;
  for (const candidate of candidates) {
    const bridge = new EditorBridge(TEST_BRIDGE_HOST, candidate.port);
    try {
      await bridge.connect(5000);
    } catch (e: unknown) {
      lastError = e instanceof Error ? e.message : String(e);
      bridge.disconnect();
      continue;
    }
    _bridges.set(key, bridge);
    if (target.verifyTarget !== false && !_targetVerified) {
      await verifyTestProjectTarget((method, params, timeoutMs) => bridge.call(method, params, timeoutMs));
      _targetVerified = true;
    }
    return bridge;
  }

  throw new Error(
    describeMissingBridge({ host: TEST_BRIDGE_HOST, candidates, lockfile, lastError }),
  );
}

export function disconnectBridge(): void {
  for (const bridge of _bridges.values()) bridge.disconnect();
  _bridges.clear();
}

/** Drop every cached connection. Test-only; a smoke run wants them kept. */
export function resetTestBridges(): void {
  disconnectBridge();
  _targetVerified = false;
}

export interface TestResult {
  method: string;
  ok: boolean;
  ms: number;
  error?: string;
  result?: unknown;
}

/**
 * Whether the bridge refused the call because the editor is not ready yet.
 * Only the refusal's own fields count: a result may carry the words in its
 * payload, as UE 5.9.0's toolset catalog does in a tool description.
 */
export function editorNotReady(result: unknown): boolean {
  if (!result || typeof result !== "object") return false;
  const { reason, error } = result as { reason?: unknown; error?: unknown };
  if (reason === "not_ready") return true;
  return typeof error === "string" && (error.includes("not ready") || error.includes("still initializing"));
}

export async function callBridge(
  bridge: EditorBridge,
  method: string,
  params: Record<string, unknown> = {},
): Promise<TestResult> {
  const start = performance.now();
  for (let attempt = 0; attempt < 3; attempt++) {
    try {
      const result = await bridge.call(method, params);
      if (editorNotReady(result)) {
        await new Promise((r) => setTimeout(r, 2000));
        continue;
      }
      return { method, ok: true, ms: Math.round(performance.now() - start), result };
    } catch (e: unknown) {
      const message = e instanceof Error ? e.message : String(e);
      if (message.includes("connection lost") && attempt < 2) {
        await new Promise((r) => setTimeout(r, 2000));
        try { await bridge.connect(5000); } catch { /* retry */ }
        continue;
      }
      return { method, ok: false, ms: Math.round(performance.now() - start), error: message };
    }
  }
  return { method, ok: false, ms: Math.round(performance.now() - start), error: "Failed after retries" };
}

export const TEST_PREFIX = "/Game/MCPTest";

/** Every dirty content and map package the editor reports, as editor(list_dirty_packages) names them. */
export async function listDirtyPackages(bridge: EditorBridge): Promise<string[]> {
  const r = await callBridge(bridge, "list_dirty_packages", {});
  const out = (r.result ?? {}) as { content?: Array<{ package: string }>; maps?: Array<{ package: string }> };
  return [...(out.content ?? []), ...(out.maps ?? [])].map((e) => e.package);
}

/**
 * Clear the dirty flag on every package under one of the prefixes, without
 * saving. Live files share one editor, so unsaved assets a file leaves behind
 * make the next file's dirty-refusing actions fail (#1444). Call it from the
 * file's afterAll on the folders it created. Returns what is still dirty under
 * the prefixes afterwards.
 */
export async function discardDirtyTestPackages(
  bridge: EditorBridge,
  prefixes: string[] = [TEST_PREFIX],
): Promise<string[]> {
  const under = (name: string) => prefixes.some((p) => name === p || name.startsWith(p.endsWith("/") ? p : `${p}/`));
  const owned = (await listDirtyPackages(bridge)).filter(under);
  for (let i = 0; i < owned.length; i += 256) {
    await callBridge(bridge, "discard_dirty", { packages: owned.slice(i, i + 256), allowContent: true });
  }
  return (await listDirtyPackages(bridge)).filter(under);
}

/**
 * Close the floating Project Settings, Content Browser and similar windows a
 * test opened. Every editor saves them to one per-user layout and restores
 * them at startup, so a test that leaves one open opens it in the developer's
 * own editor next time. Returns the titles closed.
 */
export async function closeEditorTabWindows(bridge: EditorBridge): Promise<string[]> {
  const { closeEditorTabWindows: close } = await import("../scripts/user-layout-guard.mjs");
  return close(async (method: string, params: Record<string, unknown>) => (await callBridge(bridge, method, params)).result);
}

/** Safely extract an array field from an untyped bridge result. */
export function resultArray(
  result: unknown,
  ...keys: string[]
): unknown[] | undefined {
  if (Array.isArray(result)) return result;
  if (result && typeof result === "object") {
    const obj = result as Record<string, unknown>;
    for (const key of keys) {
      const val = obj[key];
      if (Array.isArray(val)) return val;
    }
  }
  return undefined;
}

/** Safely extract a field from an untyped bridge result. */
export function resultField(result: unknown, key: string): unknown {
  if (result && typeof result === "object") {
    return (result as Record<string, unknown>)[key];
  }
  return undefined;
}

// ---------------------------------------------------------------------------
// Feature gating - skip tests when required UE plugins are not loaded
// ---------------------------------------------------------------------------

export type Feature =
  | "GameplayAbilities"
  | "Niagara"
  | "PCG"
  | "MetaSounds"
  | "EQS"
  | "StateTree"
  | "SmartObjects";

const FEATURE_CLASS: Record<Feature, string> = {
  GameplayAbilities: "GameplayAbility",
  Niagara: "NiagaraSystem",
  PCG: "PCGComponent",
  MetaSounds: "MetaSoundSource",
  EQS: "EnvironmentQuery",
  StateTree: "StateTree",
  SmartObjects: "SmartObjectDefinition",
};

const _cache = new Map<Feature, boolean>();

export async function checkFeature(
  bridge: EditorBridge,
  feature: Feature,
): Promise<boolean> {
  if (_cache.has(feature)) return _cache.get(feature)!;
  const cls = FEATURE_CLASS[feature];
  try {
    const r = await callBridge(bridge, "execute_python", {
      code: `import unreal\nprint("FEATURE_CHECK:" + str(hasattr(unreal, "${cls}")))`,
    });
    const available =
      r.ok && JSON.stringify(r.result).includes("FEATURE_CHECK:True");
    _cache.set(feature, available);
    return available;
  } catch {
    _cache.set(feature, false);
    return false;
  }
}
