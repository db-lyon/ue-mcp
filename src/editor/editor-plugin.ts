// @session per-session: Installs an extension's editor plugin into the one project it is handed.
/**
 * An editor plugin an extension declares through its manifest's
 * `pluginChannel`. The channel lists one build per engine with its SHA-256:
 *
 *   { "version": "0.1.7", "files": { "5.7": { "url": "...zip", "sha256": "..." } } }
 *
 * The build for the project's engine is verified, unpacked and swapped into
 * the project's Plugins/ folder the way the bridge binaries are.
 */
import * as fs from "node:fs";
import * as os from "node:os";
import * as path from "node:path";
import { downloadVerified, extractZip, fetchNamed } from "../core/archive.js";
import { isNewer } from "../core/version-check.js";
import { ProjectContext } from "../config/project.js";
import { projectEngineVersion } from "./engine-root.js";
import { findProjectPlugin, unrealPlatform } from "./install-marker.js";
import { stagingDir, swapIn } from "./bridge-binaries.js";

interface PluginChannel {
  version: string;
  files: Record<string, { url: string; sha256: string }>;
}

export interface InstalledEditorPlugin {
  /** The plugin's folder and descriptor name, e.g. UE_MCP_Bridge. */
  name: string;
  /** The descriptor's FriendlyName, else its name. */
  title: string;
  version: string;
  dir: string;
  /** False when that version was already in place. */
  changed: boolean;
  /**
   * The build has no binaries for this platform but carries the plugin's source,
   * so Unreal compiles it in the project when the project opens.
   */
  compiles: boolean;
}

/** The plugin carries its C++ source: a module under Source/ with its .Build.cs. */
function hasSource(pluginDir: string): boolean {
  const source = path.join(pluginDir, "Source");
  if (!fs.existsSync(source)) return false;
  for (const module of fs.readdirSync(source, { withFileTypes: true })) {
    if (!module.isDirectory()) continue;
    const dir = path.join(source, module.name);
    if (fs.readdirSync(dir).some((f) => f.endsWith(".Build.cs"))) return true;
  }
  return false;
}

interface Descriptor {
  name: string;
  dir: string;
  version: string | null;
  title: string;
}

/** The plugin in `dir`: a .uplugin at its root or in its only folder. */
function descriptorIn(dir: string): Descriptor | null {
  const read = (d: string): Descriptor | null => {
    const file = fs.readdirSync(d).find((f) => f.toLowerCase().endsWith(".uplugin"));
    if (!file) return null;
    const json = JSON.parse(fs.readFileSync(path.join(d, file), "utf-8")) as { VersionName?: unknown; FriendlyName?: unknown };
    const name = file.slice(0, -".uplugin".length);
    return {
      name,
      dir: d,
      version: typeof json.VersionName === "string" ? json.VersionName : null,
      title: typeof json.FriendlyName === "string" && json.FriendlyName ? json.FriendlyName : name,
    };
  };
  const top = read(dir);
  if (top) return top;
  const folders = fs.readdirSync(dir, { withFileTypes: true }).filter((e) => e.isDirectory());
  return folders.length === 1 ? read(path.join(dir, folders[0].name)) : null;
}

async function readChannel(url: string): Promise<PluginChannel> {
  const res = await fetchNamed(url);
  if (!res.ok) throw new Error(`editor plugin channel download failed (${res.status} ${res.statusText}): ${url}`);
  const c = (await res.json()) as Partial<PluginChannel>;
  if (typeof c.version !== "string" || !c.files || typeof c.files !== "object") {
    throw new Error(`${url} is not an editor plugin channel (needs version and files)`);
  }
  return c as PluginChannel;
}

/** The build a channel offers for one project's engine, read before anything is written. */
export interface EditorPluginPick {
  project: ProjectContext;
  engine: string;
  channel: PluginChannel;
  build: { url: string; sha256: string };
}

/**
 * The build `channelUrl` offers for the project's engine, without touching
 * the project. `min` refuses a channel older than the extension needs. An
 * install calls this first, so a project whose engine has no build is left
 * exactly as it was.
 */
export async function pickEditorPluginBuild(channelUrl: string, uproject: string, min?: string): Promise<EditorPluginPick> {
  const project = new ProjectContext();
  project.setProject(uproject);
  const engine = projectEngineVersion(project);
  if (!engine || !/^\d+\.\d+$/.test(engine)) {
    throw new Error(
      `cannot pick an editor plugin build: the engine version of ${project.projectName} is unknown (${engine ?? "unset"}). ` +
        `Open the project once in Unreal, or pick its engine with Switch Unreal Engine Version on the .uproject, then install again.`,
    );
  }

  const channel = await readChannel(channelUrl);
  if (min && isNewer(min, channel.version)) {
    throw new Error(`${channelUrl} offers ${channel.version}, older than the ${min} this needs`);
  }
  const build = channel.files[engine];
  if (!build?.url || !build.sha256) {
    const have = Object.keys(channel.files).sort().join(", ") || "none";
    throw new Error(
      `no editor plugin build for UE ${engine} (builds exist for ${have}). Nothing in ${project.projectName} was changed. ` +
        `Move the project to one of those engines with Switch Unreal Engine Version on the .uproject and install again, ` +
        `or set up ue-mcp on its own with \`ue-mcp init "${uproject}"\`.`,
    );
  }
  return { project, engine, channel, build };
}

/**
 * Install the build `channelUrl` offers for the project's engine into the
 * project's Plugins/ folder. `min` refuses a channel older than the
 * extension needs. `picked` is a pickEditorPluginBuild result already read.
 */
export async function installEditorPlugin(channelUrl: string, uproject: string, min?: string, picked?: EditorPluginPick): Promise<InstalledEditorPlugin> {
  const { project, channel, build } = picked ?? (await pickEditorPluginBuild(channelUrl, uproject, min));

  const work = fs.mkdtempSync(path.join(os.tmpdir(), "ue-mcp-plugin-"));
  try {
    const zip = path.join(work, "plugin.zip");
    await downloadVerified(new URL(build.url, channelUrl).href, zip, build.sha256);
    extractZip(zip, path.join(work, "x"));
    const found = descriptorIn(path.join(work, "x"));
    if (!found || !/^[A-Za-z0-9_]+$/.test(found.name)) throw new Error(`${build.url} holds no plugin descriptor`);
    const platform = unrealPlatform();
    // A build made on another platform still installs when it carries the plugin's source:
    // Unreal compiles it in the project when it opens, as the bridge's source install does.
    const compiles = !fs.existsSync(path.join(found.dir, "Binaries", platform));
    if (compiles && !hasSource(found.dir)) {
      throw new Error(`${found.title} ${channel.version} has no build for ${platform}`);
    }

    const projectDir = project.projectDir!;
    const target = findProjectPlugin(projectDir, found.name) ?? path.join(projectDir, "Plugins", found.name);
    const current = fs.existsSync(target) ? descriptorIn(target) : null;
    const changed = current?.version !== channel.version;
    if (changed) {
      const staging = stagingDir(target);
      fs.cpSync(found.dir, staging, { recursive: true });
      swapIn(staging, target);
    }
    return { name: found.name, title: found.title, version: channel.version, dir: target, changed, compiles };
  } finally {
    fs.rmSync(work, { recursive: true, force: true });
  }
}
