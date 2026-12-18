// @session per-session: Reads and writes Epic's Unreal MCP server settings for the one project it is handed.
/**
 * Epic's Unreal MCP server (the ModelContextProtocol plugin, UE 5.8 and later)
 * as it is set up for one project, read from files alone.
 *
 * The plugin is EnabledByDefault, so it runs in every project that does not
 * turn it off in the .uproject. Its settings are per user per project
 * (UModelContextProtocolSettings, config=EditorPerProjectUserSettings):
 * Engine/Config/BaseEditorPerProjectUserSettings.ini, then the project's
 * Config/DefaultEditorPerProjectUserSettings.ini, then
 * Saved/Config/<Platform>Editor/EditorPerProjectUserSettings.ini, each later
 * file winning. UE 5.9's Base ini turns bAutoStartServer on; the class
 * default, and UE 5.8, leave it off. The port defaults to 8000 and the URL
 * path to /mcp (ModelContextProtocol.h), and `-ModelContextProtocolPort=` on
 * the command line overrides the port for one launch. In 5.8 the class lived
 * in the ModelContextProtocolEngine module, so its section had that name.
 *
 * bAutoStartServer is not the only thing that starts it (#1826). UE 5.9's
 * Unreal Canvas Bridge serves its own tools from this server, and its
 * EnsureMCPServer (UnrealCanvasBridgeModule.h) starts the server after engine
 * init whatever bAutoStartServer says: it adopts the configured port when the
 * server already runs there, otherwise takes the configured port when it is
 * free, otherwise an ephemeral one. Its bUseAnyFreeMCPPort setting
 * (UUnrealCanvasBridgeSettings, the same per-user ini) makes it skip the
 * configured port and always take an ephemeral one, but only while
 * bAutoStartServer is off. So with the Canvas Bridge enabled, auto-start off
 * keeps the configured port free only together with bUseAnyFreeMCPPort, and
 * the server still runs, on a port the OS picks, for the Canvas panel.
 */
import * as fs from "node:fs";
import * as path from "node:path";
import { parseIni } from "../../codeintel/ue-ini.js";
import { engineHas } from "./engine-features.js";

export const UNREAL_MCP_PLUGIN = "ModelContextProtocol";
export const UNREAL_MCP_SECTION = "/Script/ModelContextProtocol.ModelContextProtocolSettings";
/** The section name before UE 5.9 moved the class out of ModelContextProtocolEngine. */
export const UNREAL_MCP_SECTION_58 = "/Script/ModelContextProtocolEngine.ModelContextProtocolSettings";
/** UUnrealCanvasBridgeSettings, in the same per-user ini as the server's own settings. */
export const CANVAS_BRIDGE_SECTION = "/Script/UnrealCanvasBridge.UnrealCanvasBridgeSettings";
export const UNREAL_MCP_DEFAULT_PORT = 8000;
export const UNREAL_MCP_DEFAULT_URL_PATH = "/mcp";

export type SettingSource = "user" | "project" | "engine" | "default";

export interface UnrealMcpServerInputs {
  uprojectPath: string;
  projectDir: string;
  /** Major.minor, or null when unknown. */
  engineVersion: string | null;
  /** The folder holding Engine/, or null when it could not be resolved. */
  engineRoot: string | null;
  platform?: NodeJS.Platform;
  /** Whether the project enables UE 5.9's Unreal Canvas Bridge (unreal-canvas.ts canvasBridgeEnabled); off when omitted. */
  canvasBridge?: { enabled: boolean; by: string | null };
}

/** What the Unreal Canvas Bridge does to the server for this project, when the project enables it. */
export interface CanvasBridgeServerEffect {
  /** "uproject", or the project plugin that enables it. */
  enabledBy: string | null;
  /** bUseAnyFreeMCPPort: serve on an OS-picked port instead of the configured one. */
  useAnyFreePort: boolean;
  useAnyFreePortSource: SettingSource;
  /** True when the Canvas Bridge starts the server although bAutoStartServer is off. */
  startsServer: boolean;
  /** True when the server it starts stays off the configured port. */
  leavesConfiguredPortFree: boolean;
}

export interface UnrealMcpServerStatus {
  engineVersion: string | null;
  /** False when the .uproject turns the plugin off. */
  pluginEnabled: boolean;
  /** "uproject" when the .uproject lists the plugin, "default" when EnabledByDefault decides. */
  enabledBy: "uproject" | "default";
  /** Whether the editor starts the server on launch, from the settings files. */
  autoStart: boolean;
  autoStartSource: SettingSource;
  /** What starts the server when the editor launches: its auto-start, the Canvas Bridge, or nothing. */
  startedBy: "auto-start" | "canvas-bridge" | null;
  /** Set when the project enables the Unreal Canvas Bridge, which starts the server itself (#1826). */
  canvasBridge: CanvasBridgeServerEffect | null;
  port: number;
  portSource: SettingSource;
  urlPath: string;
  url: string;
  /** The per-user per-project ini that init writes. */
  userIni: string;
  /** The section the running engine reads its settings from. */
  section: string;
  /** True when the server will be listening beside ue-mcp's bridge whenever this project's editor runs. */
  runsBeside: boolean;
  /** Ports ue-mcp uses that this server's port collides with, as sentences. */
  portConflicts: string[];
}

/** The editor's saved-config folder for a platform, as UE names it. */
export function editorPlatformDir(platform: NodeJS.Platform = process.platform): string {
  if (platform === "win32") return "WindowsEditor";
  if (platform === "darwin") return "MacEditor";
  return "LinuxEditor";
}

export function userIniPath(projectDir: string, platform: NodeJS.Platform = process.platform): string {
  return path.join(projectDir, "Saved", "Config", editorPlatformDir(platform), "EditorPerProjectUserSettings.ini");
}

/** The .uproject's own entry for a plugin: true, false, or null when it does not list it. */
export function uprojectPluginState(uprojectPath: string, name: string): boolean | null {
  try {
    const plugins = JSON.parse(fs.readFileSync(uprojectPath, "utf-8"))?.Plugins;
    if (!Array.isArray(plugins)) return null;
    const entry = plugins.find((p: { Name?: unknown }) => typeof p?.Name === "string" && p.Name.toLowerCase() === name.toLowerCase());
    if (!entry) return null;
    return entry.Enabled !== false;
  } catch {
    return null;
  }
}

/** Whether an experimental plugin ships with the engine. Null when the engine root is unknown. */
export function enginePluginPresent(engineRoot: string | null, name: string): boolean | null {
  if (!engineRoot) return null;
  return fs.existsSync(path.join(engineRoot, "Engine", "Plugins", "Experimental", name, `${name}.uplugin`));
}

/** UE's bool parsing for config values: true, yes, on and any non-zero number. */
export function iniBool(raw: string | undefined): boolean | undefined {
  if (raw === undefined) return undefined;
  const v = raw.trim().toLowerCase();
  if (v === "true" || v === "yes" || v === "on") return true;
  if (v === "false" || v === "no" || v === "off" || v === "") return false;
  const n = Number(v);
  return Number.isFinite(n) ? n !== 0 : false;
}

/** The keys of `sections` in one ini file, later sections winning; null when there are none. */
function readSection(
  file: string,
  // The 5.8 section is redirected to the 5.9 one, so both count; the newer name wins.
  sections: string[] = [UNREAL_MCP_SECTION_58, UNREAL_MCP_SECTION],
): Record<string, string> | null {
  let raw: string;
  try {
    raw = fs.readFileSync(file, "utf-8");
  } catch {
    return null;
  }
  const ini = parseIni(raw.replace(/^﻿/, ""));
  const merged = Object.assign({}, ...sections.map((s) => ini[s] ?? {})) as Record<string, string>;
  return Object.keys(merged).length > 0 ? merged : null;
}

/**
 * The server's state for a project, or null when its engine has no such
 * server (before 5.8, or an engine root without the plugin).
 */
export function readUnrealMcpServer(inputs: UnrealMcpServerInputs, uePorts: { bridge?: number; flow?: number } = {}): UnrealMcpServerStatus | null {
  const { uprojectPath, projectDir, engineVersion, engineRoot } = inputs;
  const platform = inputs.platform ?? process.platform;
  const present = enginePluginPresent(engineRoot, UNREAL_MCP_PLUGIN);
  const recent = engineHas("unrealMcpServer", engineVersion);
  // The project's own version wins: an engine root resolved by fallback can be a newer install.
  if (recent === false || present === false || (present === null && recent !== true)) return null;

  const listed = uprojectPluginState(uprojectPath, UNREAL_MCP_PLUGIN);
  const pluginEnabled = listed ?? true;

  const userIni = userIniPath(projectDir, platform);
  const layers: Array<[Exclude<SettingSource, "default">, Record<string, string> | null]> = [
    ["user", readSection(userIni)],
    ["project", readSection(path.join(projectDir, "Config", "DefaultEditorPerProjectUserSettings.ini"))],
    ["engine", engineRoot ? readSection(path.join(engineRoot, "Engine", "Config", "BaseEditorPerProjectUserSettings.ini")) : null],
  ];
  const pick = (key: string): { value: string; source: SettingSource } | null => {
    for (const [source, values] of layers) {
      const hit = values ? Object.entries(values).find(([k]) => k.toLowerCase() === key.toLowerCase()) : undefined;
      if (hit) return { value: hit[1], source };
    }
    return null;
  };

  const auto = pick("bAutoStartServer");
  let autoStart: boolean;
  let autoStartSource: SettingSource;
  if (auto) {
    autoStart = iniBool(auto.value) ?? false;
    autoStartSource = auto.source;
  } else if (!engineRoot && engineHas("unrealMcpServerAutoStart", engineVersion)) {
    // No engine tree to read: UE 5.9's Base ini is known to turn it on.
    autoStart = true;
    autoStartSource = "engine";
  } else {
    autoStart = false;
    autoStartSource = "default";
  }

  const portSetting = pick("ServerPortNumber");
  const parsedPort = portSetting ? Number.parseInt(portSetting.value, 10) : NaN;
  const port = parsedPort >= 1 && parsedPort <= 65535 ? parsedPort : UNREAL_MCP_DEFAULT_PORT;
  const portSource: SettingSource = parsedPort >= 1 && parsedPort <= 65535 ? portSetting!.source : "default";
  const pathSetting = pick("ServerUrlPath")?.value.trim();
  const urlPath = pathSetting ? (pathSetting.startsWith("/") ? pathSetting : `/${pathSetting}`) : UNREAL_MCP_DEFAULT_URL_PATH;

  let canvasBridge: CanvasBridgeServerEffect | null = null;
  if (pluginEnabled && inputs.canvasBridge?.enabled) {
    const canvasLayers: Array<[Exclude<SettingSource, "default">, Record<string, string> | null]> = [
      ["user", readSection(userIni, [CANVAS_BRIDGE_SECTION])],
      ["project", readSection(path.join(projectDir, "Config", "DefaultEditorPerProjectUserSettings.ini"), [CANVAS_BRIDGE_SECTION])],
      ["engine", engineRoot ? readSection(path.join(engineRoot, "Engine", "Config", "BaseEditorPerProjectUserSettings.ini"), [CANVAS_BRIDGE_SECTION]) : null],
    ];
    let freePort: { value: string; source: SettingSource } | null = null;
    for (const [source, values] of canvasLayers) {
      const hit = values ? Object.entries(values).find(([k]) => k.toLowerCase() === "buseanyfreemcpport") : undefined;
      if (hit) {
        freePort = { value: hit[1], source };
        break;
      }
    }
    const useAnyFreePort = iniBool(freePort?.value) ?? false;
    canvasBridge = {
      enabledBy: inputs.canvasBridge.by,
      useAnyFreePort,
      useAnyFreePortSource: freePort?.source ?? "default",
      startsServer: !autoStart,
      // bUseAnyFreeMCPPort has no effect while auto-start is on: the server is already on the configured port.
      leavesConfiguredPortFree: !autoStart && useAnyFreePort,
    };
  }

  const startedBy: UnrealMcpServerStatus["startedBy"] = !pluginEnabled ? null : autoStart ? "auto-start" : canvasBridge ? "canvas-bridge" : null;
  // On a port the OS picks it serves only the Canvas panel, which no MCP client is pointed at.
  const runsBeside = startedBy !== null && !canvasBridge?.leavesConfiguredPortFree;
  // A manual start still takes the configured port, so it counts unless the Canvas Bridge keeps off it.
  const holdsPort = pluginEnabled && !canvasBridge?.leavesConfiguredPortFree;
  const portConflicts: string[] = [];
  if (holdsPort && uePorts.bridge === port) portConflicts.push(`ue-mcp's bridge port for this project is also ${port}`);
  if (holdsPort && uePorts.flow === port) portConflicts.push(`ue-mcp's flow HTTP port is also ${port}`);

  return {
    engineVersion,
    pluginEnabled,
    enabledBy: listed === null ? "default" : "uproject",
    autoStart,
    autoStartSource,
    startedBy,
    canvasBridge,
    port,
    portSource,
    urlPath,
    url: `http://127.0.0.1:${port}${urlPath}`,
    userIni,
    section: engineHas("unrealMcpServerAutoStart", engineVersion) === false ? UNREAL_MCP_SECTION_58 : UNREAL_MCP_SECTION,
    runsBeside,
    portConflicts,
  };
}

/**
 * Set keys in one section of an ini file, keeping every other line, the line
 * endings and a byte order mark. A key already in the section is rewritten in
 * place, a missing one goes after the section's last line, and a missing
 * section is appended. Writes only when something changes. True when it did.
 */
export function setIniValues(file: string, section: string, values: Record<string, string>): boolean {
  const before = fs.existsSync(file) ? fs.readFileSync(file, "utf-8") : "";
  const bom = before.startsWith("﻿") ? "﻿" : "";
  const body = bom ? before.slice(1) : before;
  const eol = body.includes("\r\n") ? "\r\n" : "\n";
  const lines = body.length > 0 ? body.split(/\r?\n/) : [];
  if (lines.length > 0 && lines[lines.length - 1] === "") lines.pop();

  const isHeader = (l: string) => /^\s*\[.*\]\s*$/.test(l);
  let start = lines.findIndex((l) => l.trim().toLowerCase() === `[${section.toLowerCase()}]`);
  if (start < 0) {
    if (lines.length > 0 && lines[lines.length - 1].trim() !== "") lines.push("");
    lines.push(`[${section}]`);
    start = lines.length - 1;
  }
  for (const [key, value] of Object.entries(values)) {
    let end = lines.findIndex((l, i) => i > start && isHeader(l));
    if (end < 0) end = lines.length;
    const keyRe = new RegExp(`^\\s*${key.replace(/[.*+?^${}()|[\]\\]/g, "\\$&")}\\s*=`, "i");
    const at = lines.findIndex((l, i) => i > start && i < end && keyRe.test(l));
    if (at >= 0) {
      lines[at] = `${key}=${value}`;
      continue;
    }
    let insert = end;
    while (insert - 1 > start && lines[insert - 1].trim() === "") insert--;
    lines.splice(insert, 0, `${key}=${value}`);
  }
  const after = bom + lines.join(eol) + eol;
  if (after === before) return false;
  fs.mkdirSync(path.dirname(file), { recursive: true });
  fs.writeFileSync(file, after);
  return true;
}

export interface UnrealMcpServerChange {
  autoStart?: boolean;
  port?: number;
}

/**
 * Write the requested settings to the project's per-user ini. True when the file changed.
 *
 * Turning auto-start off for a project with the Canvas Bridge enabled also
 * turns on the bridge's bUseAnyFreeMCPPort, because the bridge starts the
 * server itself and would otherwise take the configured port; turning
 * auto-start back on turns it off again (#1826).
 */
export function writeUnrealMcpServerSettings(
  status: Pick<UnrealMcpServerStatus, "userIni" | "section"> & { canvasBridge?: CanvasBridgeServerEffect | null },
  change: UnrealMcpServerChange,
): boolean {
  const values: Record<string, string> = {};
  if (change.autoStart !== undefined) values.bAutoStartServer = change.autoStart ? "True" : "False";
  if (change.port !== undefined) values.ServerPortNumber = String(change.port);
  if (Object.keys(values).length === 0) return false;
  let changed = setIniValues(status.userIni, status.section, values);
  if (status.canvasBridge && change.autoStart !== undefined) {
    changed = setIniValues(status.userIni, CANVAS_BRIDGE_SECTION, { bUseAnyFreeMCPPort: change.autoStart ? "False" : "True" }) || changed;
  }
  return changed;
}

/** One line on what the server does for this project, for doctor and init. */
export function describeUnrealMcpServer(s: UnrealMcpServerStatus): string {
  if (!s.pluginEnabled) return "plugin disabled in the .uproject";
  const from = (src: SettingSource) => (src === "user" ? "your project user settings" : src === "project" ? "the project's Config" : src === "engine" ? "the engine's Base ini" : "the plugin default");
  if (s.autoStart) return `starts with the editor on ${s.url} (auto-start from ${from(s.autoStartSource)}, port from ${from(s.portSource)})`;
  const canvas = s.canvasBridge;
  if (canvas?.startsServer) {
    return canvas.leavesConfiguredPortFree
      ? `auto-start off, but the Unreal Canvas Bridge starts it for its own panel on a port the OS picks; ${s.url} stays free`
      : `auto-start off, but the Unreal Canvas Bridge starts it on ${s.url}; \`ue-mcp init --yes --no-unreal-mcp-autostart\` moves it to a port the OS picks`;
  }
  return `enabled, does not auto-start (${from(s.autoStartSource)}); its URL would be ${s.url}`;
}
