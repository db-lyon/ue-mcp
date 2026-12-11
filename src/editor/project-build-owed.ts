// @session independent: Reads one project's source and binary timestamps; holds no state.
/**
 * Whether a C++ project's editor modules are older than their source.
 *
 * Unreal rebuilds a project's modules on start only when a DLL is missing or
 * was built for another engine, never because the source is newer, and an
 * editor launched with -unattended cannot offer the rebuild at all. So after
 * an agent edits the project's C++ or turns on a project plugin with source,
 * start_editor opened the old build or failed (ue-mcp-studio#550). A start
 * through ue-mcp builds first when this says a build is owed.
 */
import * as fs from "node:fs";
import * as path from "node:path";
import { unrealPlatform } from "./install-marker.js";

const SOURCE_FILE = /\.(cpp|cc|c|h|hpp|inl|cs)$/i;

/** The newest modification time under `dir` among files `keep` accepts, or 0. */
function newestUnder(dir: string, keep: (name: string) => boolean): { ms: number; file: string | null } {
  let best = { ms: 0, file: null as string | null };
  const walk = (d: string): void => {
    let entries: fs.Dirent[];
    try {
      entries = fs.readdirSync(d, { withFileTypes: true });
    } catch {
      return;
    }
    for (const e of entries) {
      const p = path.join(d, e.name);
      if (e.isDirectory()) walk(p);
      else if (keep(e.name)) {
        try {
          const ms = fs.statSync(p).mtimeMs;
          if (ms > best.ms) best = { ms, file: p };
        } catch {
          /* gone meanwhile */
        }
      }
    }
  };
  walk(dir);
  return best;
}

const mtime = (p: string): number => {
  try {
    return fs.statSync(p).mtimeMs;
  } catch {
    return 0;
  }
};

/**
 * Written after a build through ue-mcp succeeds. UnrealBuildTool leaves the
 * binaries untouched when nothing needed compiling, so without it a .uproject
 * edited for any other reason would read as newer than the build forever.
 */
export function buildStampPath(uprojectPath: string): string {
  return path.join(path.dirname(path.resolve(uprojectPath)), "Saved", "UE_MCP_Bridge", "project-built.stamp");
}

export function markProjectBuilt(uprojectPath: string): void {
  const stamp = buildStampPath(uprojectPath);
  try {
    fs.mkdirSync(path.dirname(stamp), { recursive: true });
    fs.writeFileSync(stamp, new Date().toISOString());
  } catch {
    /* a stamp not written costs one extra up-to-date build */
  }
}

const failedPath = (uprojectPath: string): string => path.join(path.dirname(buildStampPath(uprojectPath)), "project-build-failed.json");

/**
 * Build the project before a launch when its modules are older than their
 * source. A failed build refuses that launch with the compiler's error; the
 * next start for the same reason opens the previous build and says so,
 * rather than failing the same build again. Never throws.
 */
export async function buildProjectIfOwed(
  uprojectPath: string,
  build: (uprojectPath: string) => Promise<{ success: boolean; message: string }>,
): Promise<{ ok: true; note?: string } | { ok: false; message: string }> {
  const reason = projectBuildOwed(uprojectPath);
  if (!reason) return { ok: true };
  let failed: { reason?: string; message?: string } | null = null;
  try {
    failed = JSON.parse(fs.readFileSync(failedPath(uprojectPath), "utf-8"));
  } catch {
    failed = null;
  }
  if (failed?.reason === reason) {
    return { ok: true, note: `The project's C++ did not build last time (${failed.message ?? "see build_project"}), so the editor opened on its previous build. Fix the error and run build_project, or start the editor again after the next change. ` };
  }
  let built: { success: boolean; message: string };
  try {
    built = await build(uprojectPath);
  } catch (e) {
    built = { success: false, message: e instanceof Error ? e.message : String(e) };
  }
  if (!built.success) {
    try {
      fs.mkdirSync(path.dirname(failedPath(uprojectPath)), { recursive: true });
      fs.writeFileSync(failedPath(uprojectPath), JSON.stringify({ reason, message: built.message.slice(0, 2000) }));
    } catch {
      /* the next start tries the build again */
    }
    return {
      ok: false,
      message: `the project's C++ changed since its last build (${reason}), and building it failed: ${built.message} ` +
        "Fix the error and start the editor again, or start it again unchanged to open the previous build.",
    };
  }
  fs.rmSync(failedPath(uprojectPath), { force: true });
  markProjectBuilt(uprojectPath);
  return { ok: true, note: `Built the project's C++ first (${reason}). ` };
}

/** One module tree: a Source folder and the Binaries folder its build writes. */
function owedFor(root: string, label: string, platform: string, builtAt: number, extraInputs: string[] = []): string | null {
  const source = path.join(root, "Source");
  if (!fs.existsSync(source)) return null;
  const binaries = newestUnder(path.join(root, "Binaries", platform), (n) => /\.(dll|so|dylib|modules)$/i.test(n));
  if (binaries.ms === 0 && builtAt === 0) return `${label} has C++ source and no editor build for ${platform}`;
  const built = Math.max(binaries.ms, builtAt);
  const src = newestUnder(source, (n) => SOURCE_FILE.test(n));
  const inputs = [src, ...extraInputs.map((f) => ({ ms: mtime(f), file: f }))];
  const newest = inputs.reduce((a, b) => (b.ms > a.ms ? b : a), { ms: 0, file: null as string | null });
  if (newest.ms > built && newest.file) return `${path.relative(path.dirname(root), newest.file).replace(/\\/g, "/")} is newer than ${label}'s last build`;
  return null;
}

/** Whether a project plugin is enabled: by the .uproject's entry, else by its own EnabledByDefault (true when unset). */
function pluginEnabled(uproject: { Plugins?: Array<{ Name?: string; Enabled?: boolean }> }, name: string, descriptorFile: string): boolean {
  const entry = uproject.Plugins?.find((p) => p.Name?.toLowerCase() === name.toLowerCase());
  if (entry && typeof entry.Enabled === "boolean") return entry.Enabled;
  try {
    return (JSON.parse(fs.readFileSync(descriptorFile, "utf-8")) as { EnabledByDefault?: boolean }).EnabledByDefault !== false;
  } catch {
    return true;
  }
}

/**
 * Why the project's editor modules need a build before the editor opens, or
 * null when they are current or the project has no C++. Covers the project's
 * own Source and every project plugin with source, except the bridge, whose
 * own pending build pending-build.ts tracks.
 */
export function projectBuildOwed(uprojectPath: string, platform: string = unrealPlatform()): string | null {
  const projectDir = path.dirname(path.resolve(uprojectPath));
  const builtAt = mtime(buildStampPath(uprojectPath));
  // A plugin enabled in the .uproject changes what the editor target links.
  const own = owedFor(projectDir, "the project", platform, builtAt, [path.resolve(uprojectPath)]);
  if (own) return own;
  let uproject: { Plugins?: Array<{ Name?: string; Enabled?: boolean }> } = {};
  try {
    uproject = JSON.parse(fs.readFileSync(uprojectPath, "utf-8"));
  } catch {
    /* an unreadable .uproject enables nothing extra */
  }
  const pluginsDir = path.join(projectDir, "Plugins");
  let plugins: fs.Dirent[] = [];
  try {
    plugins = fs.readdirSync(pluginsDir, { withFileTypes: true });
  } catch {
    return null;
  }
  for (const p of plugins) {
    if (!p.isDirectory() || /^UE_MCP_Bridge$/i.test(p.name)) continue;
    const dir = path.join(pluginsDir, p.name);
    const descriptor = fs.readdirSync(dir).find((n) => n.toLowerCase().endsWith(".uplugin"));
    if (!descriptor || !pluginEnabled(uproject, path.basename(descriptor, path.extname(descriptor)), path.join(dir, descriptor))) continue;
    const owed = owedFor(dir, `plugin ${p.name}`, platform, builtAt, [path.join(dir, descriptor)]);
    if (owed) return owed;
  }
  return null;
}
