// @session per-session: Changes how one project's bridge is installed: source, binary, or binaries with their source beside them.
/**
 * The bridge's install modes and the switches between them.
 *
 *   source  the plugin source, compiled with the project's editor target.
 *   binary  prebuilt binaries for the project's engine and platform.
 *   both    the prebuilt binaries with the plugin source beside them, for an
 *           editor built from source: the binaries load while they match, and
 *           the source is there for UnrealBuildTool when the editor is rebuilt.
 *
 * In `both` the source files are dated before the binaries, so a build that
 * compares timestamps finds the binaries current, and the install marker says
 * `source: true` so every check that refuses Source over binaries accepts it.
 */
import * as fs from "node:fs";
import * as path from "node:path";
import { packageRoot } from "../core/package-root.js";
import { deployPluginTree } from "./deployer.js";
import { INSTALL_MARKER_NAME, readInstallMarker, writeInstallMarker, type InstallMode } from "./install-marker.js";

/** The oldest engine prebuilt bridge binaries are published for. */
export const FIRST_BINARY_ENGINE = "5.7";

function majorMinor(v: string): [number, number] | null {
  const m = /^(\d+)\.(\d+)/.exec(v);
  return m ? [Number(m[1]), Number(m[2])] : null;
}

/**
 * The modes a project on `engine` can have: source always, binary and both
 * from FIRST_BINARY_ENGINE on. An unknown engine gets source only, since no
 * binaries can be picked for it.
 */
export function installModesFor(engine: string | null): InstallMode[] {
  const v = engine ? majorMinor(engine) : null;
  const first = majorMinor(FIRST_BINARY_ENGINE)!;
  const binaries = !!v && (v[0] > first[0] || (v[0] === first[0] && v[1] >= first[1]));
  return binaries ? ["binary", "source", "both"] : ["source"];
}

/** The newest modification time among the plugin's binaries, or null when it has none. */
function binariesTime(pluginDir: string): Date | null {
  const dir = path.join(pluginDir, "Binaries");
  let newest = 0;
  const walk = (d: string): void => {
    for (const e of fs.readdirSync(d, { withFileTypes: true })) {
      const p = path.join(d, e.name);
      if (e.isDirectory()) walk(p);
      else newest = Math.max(newest, fs.statSync(p).mtimeMs);
    }
  };
  try {
    walk(dir);
  } catch {
    return null;
  }
  return newest > 0 ? new Date(newest) : null;
}

/** Date every file under `dir` at `when`. */
function dateTree(dir: string, when: Date): void {
  for (const e of fs.readdirSync(dir, { withFileTypes: true })) {
    const p = path.join(dir, e.name);
    if (e.isDirectory()) dateTree(p, when);
    else fs.utimesSync(p, when, when);
  }
}

/**
 * Put this package's plugin source beside a binary install (mode `both`).
 * The source is dated a minute before the newest binary and the marker gains
 * `source: true`. Throws when the plugin is not a binary install.
 */
export function setSourceBeside(pluginDir: string, sourcePluginDir = path.join(packageRoot(), "plugin", "ue_mcp_bridge")): void {
  const marker = readInstallMarker(pluginDir);
  if (marker?.kind !== "binary") throw new Error(`${pluginDir} is not a binary install, so there are no binaries to put the source beside`);
  deployPluginTree(path.join(sourcePluginDir, "Source"), path.join(pluginDir, "Source"));
  const built = binariesTime(pluginDir);
  if (built) dateTree(path.join(pluginDir, "Source"), new Date(built.getTime() - 60_000));
  writeInstallMarker(pluginDir, { ...marker, source: true });
}

/** Take the source away from a binary install (mode `both` to `binary`). */
export function removeSourceBeside(pluginDir: string): void {
  fs.rmSync(path.join(pluginDir, "Source"), { recursive: true, force: true });
  fs.rmSync(path.join(pluginDir, "Intermediate"), { recursive: true, force: true });
  const marker = readInstallMarker(pluginDir);
  if (marker?.kind === "binary" && marker.source) {
    const { source: _source, ...rest } = marker;
    writeInstallMarker(pluginDir, rest);
  }
}

/**
 * Turn a binary install into one the next deploy writes source into: the
 * prebuilt binaries, their build products and the marker go, the descriptor
 * and everything else stay for the deploy to mirror over. A running editor
 * holding the DLLs makes this throw, and nothing else is removed.
 */
export function switchToSource(pluginDir: string): void {
  const binaries = path.join(pluginDir, "Binaries");
  if (fs.existsSync(binaries)) {
    // Renamed first: Windows refuses to move a folder whose DLL is loaded, before anything is deleted.
    const leaving = `${binaries}.removing-${process.pid}-${Date.now()}`;
    fs.renameSync(binaries, leaving);
    fs.rmSync(leaving, { recursive: true, force: true });
  }
  fs.rmSync(path.join(pluginDir, "Intermediate"), { recursive: true, force: true });
  fs.rmSync(path.join(pluginDir, INSTALL_MARKER_NAME), { force: true });
}
