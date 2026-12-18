// @session per-session: One checkpoint state per editor session: its toggle, its bridge's save recording and its project's history.
/**
 * Checkpoints per editor session (#1482): whether they are on, the bridge's
 * save recording, and the checkpoint, changes, restore and clear operations
 * the editor(...) actions and the daemon routes share.
 *
 * Off unless `checkpoints: on` is in ue-mcp.yml or the daemon turned them on
 * for the session. While off, no shadow repository is created and the bridge
 * is told not to intercept saves.
 *
 * The bridge records from UPackage::PreSavePackageWithContextEvent into the
 * pending generation it was armed with. Arming happens on every connect, and
 * each checkpoint re-arms it with a fresh generation, so a checkpoint folds in
 * exactly the copies made before it.
 */
import * as crypto from "node:crypto";
import * as fs from "node:fs";
import * as path from "node:path";
import { warn, info } from "../core/log.js";
import type { EditorSession } from "../sessions/session.js";
import {
  CheckpointError,
  DEFAULT_LARGE_FILE_BYTES,
  ShadowRepo,
  changeKind,
} from "./shadow-repo.js";
import {
  ASSET_DIFF_FORMAT,
  thumbnailFile,
  pictureId,
  MAX_ASSET_DIFFS,
  assetDiffDeferred,
  assetDiffError,
  assetDiffFromBridge,
  graphPictureId,
} from "./asset-diff.js";
import {
  describeRoute,
  routePath,
  type AssetDiff,
  type AssetThumbnail,
  type ChangeEntry,
  type ChangesResult,
  type CheckpointInfo,
  type CheckpointResult,
  type CheckpointState,
  type CheckpointTrigger,
  type NativeDiffResult,
  type RestoreResult,
} from "../contract/daemon.js";

export { CheckpointError } from "./shadow-repo.js";

/** How many Blueprint packages one list_changes diffs in the editor. */
const MAX_BLUEPRINT_DIFFS = 25;

/** A package diff the editor is asked for: its versions, exported files and cache entry. */
interface DiffJob {
  index: number;
  c: ChangeEntry;
  a: string | null;
  b: string | null;
  cacheFile: string;
  /** The cache key of the pair, which a graph picture's id is made from: it pictures the pair, not one version. */
  key: string;
  fromFile: string | null;
  toFile: string | null;
  params: Json;
}

export type CheckpointEvent =
  | { type: "toggled"; data: { editor: string; enabled: boolean; source: "config" | "session" } }
  | { type: "created"; data: { editor: string; id: string; label: string; trigger: CheckpointTrigger; files: number } }
  | { type: "restored"; data: { editor: string; checkpoint: string; before: string; after: string; restored: string[]; refused: Array<{ path: string; reason: string }> } }
  | { type: "cleared"; data: { editor: string } };

const listeners = new Set<(e: CheckpointEvent) => void>();

/** Every session's checkpoint events. The daemon republishes them as checkpoint.* and checkpoints.*. */
export function subscribeCheckpointEvents(listener: (e: CheckpointEvent) => void): () => void {
  listeners.add(listener);
  return () => listeners.delete(listener);
}

function emit(e: CheckpointEvent): void {
  for (const l of listeners) {
    try {
      l(e);
    } catch (err) {
      warn("checkpoints", "event listener failed", err);
    }
  }
}

type Json = Record<string, unknown>;

/** `on`, `true` and the object form's `enabled` read as on; anything else as off. */
/**
 * The project-relative .uasset a Blueprint asset path is saved to, the key the
 * checkpoint history records it under: /Game under Content, a plugin's mount
 * under that plugin's Content. Null for a mount outside the project.
 */
export function blueprintPackageKey(projectDir: string, assetPath: string): string | null {
  const pkg = assetPath.trim().replace(/\\/g, "/").replace(/:.*$/, "").replace(/\.uasset$/i, "").replace(/\.[^/.]*$/, "");
  const m = /^\/([^/]+)\/(.+)$/.exec(pkg);
  if (!m) return null;
  const [, mount, rest] = m;
  if (mount === "Game") return `Content/${rest}.uasset`;
  const plugin = findPluginDir(path.join(projectDir, "Plugins"), mount, 4);
  if (!plugin) return null;
  return `${path.relative(projectDir, plugin).split(path.sep).join("/")}/Content/${rest}.uasset`;
}

/** The folder holding `<name>.uplugin` under `dir`, at most `depth` levels down. */
function findPluginDir(dir: string, name: string, depth: number): string | null {
  let entries: fs.Dirent[];
  try {
    entries = fs.readdirSync(dir, { withFileTypes: true });
  } catch {
    return null;
  }
  if (entries.some((e) => e.isFile() && e.name.toLowerCase() === `${name.toLowerCase()}.uplugin`)) return dir;
  if (depth <= 0) return null;
  for (const e of entries) {
    if (!e.isDirectory() || ["binaries", "intermediate", "content", "source"].includes(e.name.toLowerCase())) continue;
    const found = findPluginDir(path.join(dir, e.name), name, depth - 1);
    if (found) return found;
  }
  return null;
}

export function configuredCheckpoints(value: unknown): { enabled: boolean; largeFileBytes: number } {
  const on = (v: unknown) => v === true || v === "on";
  if (value && typeof value === "object") {
    const o = value as { enabled?: unknown; largeFileBytes?: unknown };
    return {
      enabled: on(o.enabled),
      largeFileBytes: typeof o.largeFileBytes === "number" && o.largeFileBytes > 0 ? o.largeFileBytes : DEFAULT_LARGE_FILE_BYTES,
    };
  }
  return { enabled: on(value), largeFileBytes: DEFAULT_LARGE_FILE_BYTES };
}

export class SessionCheckpoints {
  private override: boolean | null = null;
  private repoCache: ShadowRepo | null = null;
  /** The generation the connected bridge records into, which a checkpoint must not fold in. */
  private activeGeneration: string | null = null;
  private warnedNoRecorder = false;

  constructor(private readonly session: EditorSession) {
    session.bridge.onConnectionChanged((change) => {
      if (change.connected) void this.arm().catch((e) => warn("checkpoints", `arming ${session.name} failed`, e));
    });
  }

  private get projectDir(): string {
    const dir = this.session.project.projectDir;
    if (!dir) throw new CheckpointError(400, "Checkpoints need a project; this session has none");
    return dir;
  }

  private configured(): { enabled: boolean; largeFileBytes: number } {
    return configuredCheckpoints(this.session.project.config.checkpoints);
  }

  enabled(): boolean {
    return this.override ?? this.configured().enabled;
  }

  private repo(): ShadowRepo {
    const dir = this.projectDir;
    if (!this.repoCache || this.repoCache.projectDir !== dir) {
      this.repoCache = new ShadowRepo(dir, { largeFileBytes: this.configured().largeFileBytes });
    }
    return this.repoCache;
  }

  private requireEnabled(): void {
    if (!this.enabled()) {
      throw new CheckpointError(409, `Checkpoints are off for this session. Set \`checkpoints: on\` in ue-mcp.yml, or turn them on through the daemon (${describeRoute("checkpoints.setEnabled")}).`);
    }
  }

  async state(limit = 50): Promise<CheckpointState> {
    const configured = this.configured().enabled;
    const hasProject = !!this.session.project.projectDir;
    const repo = hasProject ? this.repo() : null;
    return {
      editor: this.session.name,
      enabled: this.enabled(),
      source: this.override === null ? "config" : "session",
      configured,
      repository: repo?.exists() ? repo.gitdir : null,
      checkpoints: repo ? await repo.list(limit) : [],
    };
  }

  /** The daemon's per-session override; null goes back to ue-mcp.yml. */
  async setEnabled(enabled: boolean | null): Promise<CheckpointState> {
    const was = this.enabled();
    this.override = enabled;
    const now = this.enabled();
    if (now !== was || enabled === null) {
      await this.arm().catch((e) => warn("checkpoints", `arming ${this.session.name} failed`, e));
      emit({ type: "toggled", data: { editor: this.session.name, enabled: now, source: this.override === null ? "config" : "session" } });
    }
    return this.state();
  }

  /**
   * Tell the connected bridge whether to record saves, and where. On means a
   * fresh generation; the previous one is left for the next checkpoint.
   */
  private async arm(): Promise<{ dirtyPackages: string[] } | null> {
    if (!this.session.bridge.isConnected || !this.session.project.projectDir) return null;
    if (!this.enabled()) {
      if (this.activeGeneration === null) return null;
      this.activeGeneration = null;
      await this.callBridge("checkpoint_arm", { enabled: false });
      return null;
    }
    const repo = this.repo();
    await repo.ensure();
    const generation = repo.newGeneration("bridge");
    const answer = await this.callBridge("checkpoint_arm", { enabled: true, pendingDir: generation, projectDir: repo.projectDir });
    if (!answer) {
      fs.rmSync(generation, { recursive: true, force: true });
      this.activeGeneration = null;
      return null;
    }
    this.activeGeneration = generation;
    const dirty = Array.isArray(answer.dirtyPackages) ? answer.dirtyPackages.map(String) : [];
    return { dirtyPackages: dirty };
  }

  /** A bridge call that reports failure as null, warning once when the plugin predates the recorder. */
  private async callBridge(method: string, params: Json): Promise<Json | null> {
    try {
      const r = (await this.session.bridge.call(method, params)) as Json | null;
      if (r && r.success === false) {
        if (method !== "checkpoint_arm") throw new CheckpointError(409, String(r.error ?? `${method} failed`));
        warn("checkpoints", `${method}: ${String(r.error ?? "failed")}`);
        return null;
      }
      return r ?? {};
    } catch (e) {
      if (e instanceof CheckpointError) throw e;
      const message = e instanceof Error ? e.message : String(e);
      if (/unknown method/i.test(message)) {
        if (!this.warnedNoRecorder) {
          this.warnedNoRecorder = true;
          warn("checkpoints", `The editor's bridge plugin predates checkpoints (${method}); package saves are not recorded until it is updated.`);
        }
        return null;
      }
      if (method === "checkpoint_arm") {
        warn("checkpoints", `${method} failed`, e);
        return null;
      }
      throw e;
    }
  }

  /** Copy a file's bytes into the history before the server writes it. A no-op while off. */
  recordBeforeWrite(file: string): void {
    if (!this.enabled() || !this.session.project.projectDir) return;
    try {
      this.repo().recordBeforeWrite(file);
    } catch (e) {
      warn("checkpoints", `could not record ${file} before writing it`, e);
    }
  }

  create(label?: string): Promise<CheckpointResult> {
    this.requireEnabled();
    return this.repo().serialize(() => this.createUnlocked(label ?? "", "client"));
  }

  private async createUnlocked(label: string, trigger: CheckpointTrigger, expected?: string[]): Promise<CheckpointResult> {
    const repo = this.repo();
    // Re-arm first, so every save before this point is in a generation this checkpoint folds in.
    const armed = await this.arm();
    const connected = armed !== null;
    const out = await repo.checkpoint({
      label,
      trigger,
      activeGeneration: connected ? this.activeGeneration : null,
      expected,
    });
    emit({ type: "created", data: { editor: this.session.name, id: out.info.id, label: out.info.label, trigger, files: out.info.files } });
    return {
      ...out.info,
      editor: this.session.name,
      changes: out.changes,
      dirtyPackages: armed?.dirtyPackages ?? [],
      editorConnected: connected,
    };
  }

  async changes(from: string, to?: string | null, opts: { blueprintDiffs?: boolean; assetDiffs?: boolean } = {}): Promise<ChangesResult> {
    if (!from) throw new CheckpointError(400, "from is required: the checkpoint id to compare against");
    const repo = this.repo();
    return repo.serialize(async () => {
      const result: ChangesResult = { editor: this.session.name, ...(await repo.changes(from, to ?? null)) };
      if (opts.assetDiffs !== false) {
        const legacy = await this.addAssetDiffs(result);
        if (legacy && opts.blueprintDiffs !== false && this.session.bridge.isConnected) await this.addBlueprintDiffs(result);
      } else if (opts.blueprintDiffs !== false && this.session.bridge.isConnected) {
        await this.addBlueprintDiffs(result);
      }
      return result;
    });
  }

  /**
   * One package's asset diff between two checkpoints (to null: the project
   * now), for a path list_changes deferred or a client asks for again.
   */
  async assetDiff(from: string, to: string | null | undefined, key: string): Promise<AssetDiff> {
    if (!from) throw new CheckpointError(400, "from is required: the checkpoint id to compare against");
    if (!key) throw new CheckpointError(400, "path is required: the project-relative path of the package");
    const repo = this.repo();
    const rel = key.replace(/\\/g, "/").toLowerCase();
    return repo.serialize(async () => {
      const result = await repo.changes(from, to ?? null);
      const change = result.changes.find((c) => c.path.toLowerCase() === rel);
      if (!change) throw new CheckpointError(404, `${key} did not change between those checkpoints`);
      if (change.kind !== "package") throw new CheckpointError(400, `${key} is not a package; its diff is the text diff list_changes gives`);
      return (await this.diffPackage(result.from, result.to, change)).diff;
    });
  }

  /** A picture asset diffs refer to, by id, as a file path. */
  thumbnail(id: string): { file: string; type: string } | null {
    if (!/^[0-9a-f]{40}$/.test(id) || !this.session.project.projectDir) return null;
    const file = thumbnailFile(this.repo().thumbsDir, id);
    return fs.existsSync(file) ? { file, type: "image/png" } : null;
  }

  /**
   * Open Unreal's own diff of a package between two checkpoints (to omitted:
   * the asset as loaded now) and bring the editor to the front. On an added or
   * deleted package, the asset editor opens on the one version there is.
   */
  async openNativeDiff(key: string, from: string, to?: string | null): Promise<NativeDiffResult> {
    if (!from) throw new CheckpointError(400, "from is required: the checkpoint id to compare against");
    if (!key) throw new CheckpointError(400, "path is required: the project-relative path of the package");
    if (!this.session.bridge.isConnected) throw new CheckpointError(409, "The editor is not connected, so Unreal cannot open its diff.");
    const repo = this.repo();
    const rel = key.replace(/\\/g, "/");
    return repo.serialize(async () => {
      const a = await repo.versionOf(from, rel);
      const b = to ? await repo.versionOf(to, rel) : undefined;
      if (a === undefined && (!to || b === undefined)) throw new CheckpointError(404, `Nothing recorded ${rel} by checkpoint ${from}`);
      const dir = this.diffDir("native");
      this.pruneNative(dir);
      const ext = path.extname(rel);
      const base = path.basename(rel, ext);
      const fromFile = a ? path.join(dir, `${base}-${a.slice(0, 12)}${ext}`) : null;
      const toFile = to && b ? path.join(dir, `${base}-${b.slice(0, 12)}${ext}`) : null;
      if (fromFile && a) await repo.exportVersion(a, fromFile);
      if (toFile && b) await repo.exportVersion(b, toFile);
      const labels = await this.labels(from, to ?? null);
      const current = !to && fs.existsSync(path.join(this.projectDir, rel));
      const answer = await this.callBridge("checkpoint_open_native_diff", {
        originalFile: path.join(this.projectDir, rel),
        ...(fromFile ? { fromFile } : {}),
        ...(toFile ? { toFile } : {}),
        ...(current ? { current: true } : {}),
        fromLabel: labels.from,
        toLabel: labels.to,
        ...(labels.fromTime ? { fromTime: labels.fromTime } : {}),
        ...(labels.toTime ? { toTime: labels.toTime } : {}),
      });
      if (!answer) throw new CheckpointError(409, "The editor's bridge plugin predates checkpoint_open_native_diff; update it.");
      return {
        editor: this.session.name,
        path: rel,
        opened: String(answer.opened) as NativeDiffResult["opened"],
        ...(typeof answer.windowTitle === "string" ? { windowTitle: answer.windowTitle } : {}),
        ...(typeof answer.tool === "string" ? { tool: answer.tool } : {}),
        ...(answer.revisions && typeof answer.revisions === "object" ? { revisions: answer.revisions as NativeDiffResult["revisions"] } : {}),
        ...(answer.unloadsOnClose === true ? { unloadsOnClose: true } : {}),
        ...(Array.isArray(answer.tempPackages) ? { tempPackages: answer.tempPackages.map(String) } : {}),
      };
    });
  }

  /** Each side's name and, for the diff window's revision date, when its checkpoint was taken (#1606). */
  private async labels(from: string, to: string | null): Promise<{ from: string; to: string; fromTime?: string; toTime?: string }> {
    const list = await this.repo().list(Number.MAX_SAFE_INTEGER);
    const find = (id: string) => list.find((x) => x.id.startsWith(id.toLowerCase()));
    const name = (id: string) => {
      const c = find(id);
      return c ? `Checkpoint ${c.id.slice(0, 7)}${c.label ? `: ${c.label}` : ""}` : `Checkpoint ${id.slice(0, 7)}`;
    };
    const fromTime = find(from)?.createdAt;
    const toTime = to ? find(to)?.createdAt : undefined;
    return { from: name(from), to: to ? name(to) : "Current", ...(fromTime ? { fromTime } : {}), ...(toTime ? { toTime } : {}) };
  }

  /** Saved/Diff maps to /Temp, which is where the editor loads a package for diffing. */
  private diffDir(sub: string): string {
    return path.join(this.projectDir, "Saved", "Diff", "UE_MCP_Checkpoints", sub);
  }

  /** Copies an open diff window loaded stay while it may be open; a day later they go. */
  private pruneNative(dir: string): void {
    try {
      const cutoff = Date.now() - 24 * 3600_000;
      for (const n of fs.readdirSync(dir)) {
        const f = path.join(dir, n);
        if (fs.statSync(f).mtimeMs < cutoff) fs.rmSync(f, { force: true });
      }
    } catch {
      // No folder yet.
    }
  }

  /**
   * Asset diffs for the first MAX_ASSET_DIFFS packages, the rest marked
   * deferred. True when the bridge predates checkpoint_diff_asset, so the
   * caller falls back to Blueprint diffs alone.
   */
  private async addAssetDiffs(result: ChangesResult): Promise<boolean> {
    const packages = result.changes.filter((c) => c.kind === "package");
    const now = packages.slice(0, MAX_ASSET_DIFFS);
    const later = packages.slice(MAX_ASSET_DIFFS);
    const { diffs, unknownMethod } = await this.diffPackages(result.from, result.to, now);
    now.forEach((c, i) => {
      c.assetDiff = diffs[i];
      if (diffs[i].blueprint) c.blueprintDiff = diffs[i].blueprint;
    });
    for (const c of later) c.assetDiff = assetDiffDeferred();
    result.assetDiffs = { limit: MAX_ASSET_DIFFS, diffed: now.length, deferred: later.map((c) => c.path) };
    return unknownMethod;
  }

  /** One package's diff, from the cache when these two versions were diffed before. */
  private async diffPackage(from: string, to: string | null, c: ChangeEntry): Promise<{ diff: AssetDiff; unknownMethod?: boolean }> {
    const { diffs, unknownMethod } = await this.diffPackages(from, to, [c]);
    return { diff: diffs[0], unknownMethod };
  }

  /**
   * Packages' diffs, in order. The ones not cached go to the editor in one
   * checkpoint_diff_asset call, which unloads the versions once at the end:
   * every unload is a full garbage collection in the editor.
   */
  private async diffPackages(from: string, to: string | null, cs: ChangeEntry[]): Promise<{ diffs: AssetDiff[]; unknownMethod: boolean }> {
    const diffs: AssetDiff[] = new Array(cs.length);
    const jobs: DiffJob[] = [];
    const repo = this.repo();
    for (const [i, c] of cs.entries()) {
      if (c.large) {
        diffs[i] = assetDiffError("The package is over the large-file size and kept as a plain copy, so it is not loaded to diff it.");
        continue;
      }
      if (!this.session.bridge.isConnected) {
        diffs[i] = assetDiffError("The editor is not connected, so Unreal cannot load the versions to diff them.");
        continue;
      }
      const a = c.status === "added" ? null : await repo.versionOf(from, c.path);
      const b = c.status === "deleted" ? null : await repo.versionOf(to, c.path);
      if (a === undefined || b === undefined) {
        diffs[i] = assetDiffError("The shadow history has no record of one version of this package.");
        continue;
      }
      const key = `${ASSET_DIFF_FORMAT}\n${c.path.toLowerCase()}\n${a ?? "-"}\n${b ?? "-"}`;
      const cacheFile = path.join(repo.diffsDir, `${crypto.createHash("sha1").update(key).digest("hex")}.json`);
      try {
        diffs[i] = this.withUrls(JSON.parse(fs.readFileSync(cacheFile, "utf-8")) as AssetDiff);
        continue;
      } catch {
        // Not diffed yet.
      }
      jobs.push({ index: i, c, a, b, cacheFile, key, fromFile: null, toFile: null, params: {} });
    }
    if (!jobs.length) return { diffs, unknownMethod: false };

    const dir = this.diffDir("diff");
    const thumb = (v: string) => thumbnailFile(repo.thumbsDir, v);
    const want = (v: string | null) => (v && !fs.existsSync(thumb(v)) ? thumb(v) : null);
    const ready: DiffJob[] = [];
    let unknownMethod = false;
    try {
      fs.mkdirSync(repo.thumbsDir, { recursive: true });
      for (const job of jobs) {
        const ext = path.extname(job.c.path);
        const base = path.basename(job.c.path, ext);
        job.fromFile = job.a ? path.join(dir, `${base}-${job.a.slice(0, 12)}${ext}`) : null;
        job.toFile = job.b ? path.join(dir, `${base}-${job.b.slice(0, 12)}${ext}`) : null;
        try {
          if (job.fromFile && job.a) await repo.exportVersion(job.a, job.fromFile);
          if (job.toFile && job.b) await repo.exportVersion(job.b, job.toFile);
        } catch (e) {
          diffs[job.index] = assetDiffError(`Preparing the diff failed: ${e instanceof Error ? e.message : String(e)}`);
          continue;
        }
        const fromThumbnail = want(pictureId(job.c.path, job.a, job.b, "before"));
        const toThumbnail = want(pictureId(job.c.path, job.a, job.b, "after"));
        // Drawn only for a graph-only Blueprint change, and only on a cache miss, so always asked for.
        const graphs = job.a && job.b
          ? { fromGraphPicture: thumb(graphPictureId(job.key, "before")), toGraphPicture: thumb(graphPictureId(job.key, "after")) }
          : {};
        job.params = {
          originalFile: path.join(this.projectDir, job.c.path),
          ...(job.fromFile ? { fromFile: job.fromFile } : {}),
          ...(job.toFile ? { toFile: job.toFile } : {}),
          ...(fromThumbnail ? { fromThumbnail } : {}),
          ...(toThumbnail ? { toThumbnail } : {}),
          ...graphs,
        };
        ready.push(job);
      }
      const answers = await this.callDiffs(ready);
      for (const [n, job] of ready.entries()) {
        const answer = answers[n];
        if ("error" in answer) {
          if (/unknown method/i.test(answer.error)) {
            unknownMethod = true;
            diffs[job.index] = assetDiffError("The editor's bridge plugin predates asset diffs (checkpoint_diff_asset); update the plugin.");
          } else {
            diffs[job.index] = assetDiffError(`The editor did not answer the diff: ${answer.error}`);
          }
          continue;
        }
        diffs[job.index] = this.finishDiff(job, answer.raw);
      }
    } finally {
      for (const job of jobs) {
        if (job.fromFile) fs.rmSync(job.fromFile, { force: true });
        if (job.toFile) fs.rmSync(job.toFile, { force: true });
      }
    }
    return { diffs, unknownMethod };
  }

  /**
   * checkpoint_diff_asset for the jobs: one call with items, or one call per
   * job on a bridge that answers items without results.
   */
  private async callDiffs(jobs: DiffJob[]): Promise<Array<{ raw: Json | null } | { error: string }>> {
    const one = async (params: Json): Promise<{ raw: Json | null } | { error: string }> => {
      try {
        return { raw: (await this.session.bridge.call("checkpoint_diff_asset", params)) as Json | null };
      } catch (e) {
        return { error: e instanceof Error ? e.message : String(e) };
      }
    };
    if (jobs.length <= 1) return Promise.all(jobs.map((j) => one(j.params)));
    const batch = await one({ items: jobs.map((j) => j.params) });
    if ("error" in batch && /unknown method/i.test(batch.error)) return jobs.map(() => batch);
    const results = "raw" in batch && Array.isArray(batch.raw?.results) ? (batch.raw.results as Array<Json | null>) : null;
    if (results && results.length === jobs.length) return results.map((raw) => ({ raw }));
    const answers: Array<{ raw: Json | null } | { error: string }> = [];
    for (const j of jobs) answers.push(await one(j.params));
    return answers;
  }

  /** The editor's answer for one job, with its pictures recorded, cached. */
  private finishDiff(job: DiffJob, raw: Json | null): AssetDiff {
    if (!raw || raw.success === false) return assetDiffError(String(raw?.error ?? "The editor returned no diff and no reason."));
    const repo = this.repo();
    const thumb = (v: string) => thumbnailFile(repo.thumbsDir, v);
    try {
      const picture = (side: "before" | "after", t: Json | undefined): AssetThumbnail | undefined => {
        const version = pictureId(job.c.path, job.a, job.b, side);
        if (!version) return undefined;
        const meta = thumbnailFile(repo.thumbsDir, version, "json");
        if (t && typeof t.file === "string") {
          const info: { source: "rendered" | "saved"; note?: string } = { source: t.source === "saved" ? "saved" : "rendered" };
          if (typeof t.note === "string" && t.note) info.note = t.note;
          fs.writeFileSync(meta, JSON.stringify(info));
          return { id: version, url: "", ...info };
        }
        if (t && typeof t.error === "string") return { error: t.error };
        try {
          const info = JSON.parse(fs.readFileSync(meta, "utf-8")) as { source: "rendered" | "saved"; note?: string };
          if (fs.existsSync(thumb(version))) return { id: version, url: "", ...info };
        } catch {
          // No picture kept for this version.
        }
        return { error: "No picture was kept for this version." };
      };
      const graphPicture = (side: "before" | "after", g: Json): AssetThumbnail | undefined => {
        const graph = typeof g.graph === "string" && g.graph ? g.graph : undefined;
        if (typeof g.file === "string" && fs.existsSync(g.file)) {
          return {
            id: graphPictureId(job.key, side),
            url: "",
            source: "graph",
            ...(graph ? { graph } : {}),
            note: `The ${graph ?? "changed"} graph of this version, framed on the changed nodes, which are highlighted.`,
          };
        }
        return typeof g.error === "string" && g.error ? { error: g.error } : undefined;
      };
      const diff = assetDiffFromBridge(raw, job.c.path, picture, graphPicture);
      fs.mkdirSync(repo.diffsDir, { recursive: true });
      fs.writeFileSync(job.cacheFile, JSON.stringify(diff));
      return this.withUrls(diff);
    } catch (e) {
      return assetDiffError(`Preparing the diff failed: ${e instanceof Error ? e.message : String(e)}`);
    }
  }

  /** Picture URLs on the daemon, for this session. */
  private withUrls(d: AssetDiff): AssetDiff {
    for (const v of [d.before, d.after]) {
      for (const t of [v?.thumbnail, v?.classThumbnail]) {
        if (t && "id" in t) t.url = `${routePath("checkpoints.thumbnail", { file: `${t.id}.png` })}?editor=${encodeURIComponent(this.session.name)}`;
      }
    }
    return d;
  }

  /** blueprint(diff) against the checkpoint, for modified Blueprint packages, run in the editor. */
  private async addBlueprintDiffs(result: { from: string; to: string | null; changes: ChangeEntry[] }): Promise<void> {
    const repo = this.repo();
    const modified = result.changes.filter((c) => c.status === "modified" && !c.large && c.path.toLowerCase().endsWith(".uasset"));
    const candidates = modified.slice(0, MAX_BLUEPRINT_DIFFS);
    for (const c of modified.slice(MAX_BLUEPRINT_DIFFS)) {
      c.blueprintDiffDeferred =
        `list_changes runs blueprint(diff) on the first ${MAX_BLUEPRINT_DIFFS} modified packages only. ` +
        `For a Blueprint, blueprint(diff, assetPath, against="checkpoint:${result.from}") diffs it against the project now, ` +
        `and checkpoints(diff_checkpoint_asset, from, to, changedPath) diffs it between two checkpoints.`;
    }
    // Saved/Diff maps to /Temp, which is where the editor loads a package for diffing.
    const tempDir = path.join(this.projectDir, "Saved", "Diff", "UE_MCP_Checkpoints");
    for (const c of candidates) {
      const base = path.basename(c.path, path.extname(c.path));
      const fromFile = path.join(tempDir, `${base}-${result.from.slice(0, 10)}.uasset`);
      const toFile = result.to ? path.join(tempDir, `${base}-${result.to.slice(0, 10)}.uasset`) : null;
      try {
        if (!(await repo.exportAt(result.from, c.path, fromFile))) continue;
        if (toFile && !(await repo.exportAt(result.to!, c.path, toFile))) continue;
        const answer = await this.callBridge("checkpoint_diff_blueprint", {
          originalFile: path.join(this.projectDir, c.path),
          fromFile,
          ...(toFile ? { toFile } : {}),
        });
        if (answer && answer.isBlueprint === true) {
          const { success: _s, isBlueprint: _b, ...diff } = answer;
          c.blueprintDiff = diff;
        }
      } catch (e) {
        warn("checkpoints", `blueprint diff of ${c.path} failed`, e);
      } finally {
        fs.rmSync(fromFile, { force: true });
        if (toFile) fs.rmSync(toFile, { force: true });
      }
    }
  }

  /** Whether `id` is a prefix of at least one checkpoint in this project's history. */
  async hasCheckpoint(id: string): Promise<boolean> {
    const needle = id.trim().toLowerCase();
    if (!/^[0-9a-f]{4,40}$/.test(needle) || !this.session.project.projectDir) return false;
    const repo = this.repo();
    if (!repo.exists()) return false;
    return (await repo.list(Number.MAX_SAFE_INTEGER)).some((c) => c.id.startsWith(needle));
  }

  /**
   * The package of the Blueprint `assetPath` as checkpoint `checkpoint` recorded it, written
   * under Saved/Diff, which the editor loads as a /Temp diff package, for `use` and removed
   * after it. `purpose` is what the caller does with it (diff, export), for the refusals.
   * blueprint(diff) and blueprint(export_nodes_t3d) share it.
   */
  private async withBlueprintAsOf<T>(
    checkpoint: string,
    assetPath: string,
    purpose: string,
    use: (earlier: { fromFile: string; originalFile: string; checkpoint: CheckpointInfo; short: string }) => Promise<T>,
  ): Promise<T> {
    if (!checkpoint.trim()) throw new CheckpointError(400, "against names no checkpoint");
    if (!this.session.bridge.isConnected) throw new CheckpointError(409, `The editor is not connected, so it cannot load the Blueprint to ${purpose}.`);
    const key = blueprintPackageKey(this.projectDir, assetPath);
    if (!key) {
      throw new CheckpointError(400, `${assetPath} is not under /Game or the content of one of this project's plugins, so the checkpoint history holds no file for it.`);
    }
    const repo = this.repo();
    return repo.serialize(async () => {
      const fromFile = path.join(this.diffDir("blueprint"), `${path.basename(key, ".uasset")}-${crypto.randomBytes(4).toString("hex")}.uasset`);
      try {
        const out = await repo.exportAsOf(checkpoint, key, fromFile);
        const short = out.checkpoint.id.slice(0, 10);
        if (out.state === "unrecorded") {
          throw new CheckpointError(404, `No checkpoint from ${short} on holds ${key}, and no save since recorded it: it was never written through ue-mcp or saved in the editor while checkpoints were on, so its state at that checkpoint is unknown.`);
        }
        if (out.state === "absent") {
          throw new CheckpointError(409, `${key} did not exist at checkpoint ${short}, so there is no earlier Blueprint to ${purpose} from.`);
        }
        return await use({ fromFile, originalFile: path.join(this.projectDir, key), checkpoint: out.checkpoint, short });
      } finally {
        fs.rmSync(fromFile, { force: true });
      }
    });
  }

  /**
   * blueprint(diff, against=checkpoint) (#1487): the Blueprint as checkpoint `checkpoint`
   * recorded it, loaded as a diff package, against the Blueprint as loaded now, unsaved
   * edits included. The delta is blueprint(diff)'s, keyed on node GUIDs.
   */
  async blueprintDiffAgainst(checkpoint: string, assetPath: string): Promise<Json> {
    return this.withBlueprintAsOf(checkpoint, assetPath, "diff", async ({ fromFile, originalFile, checkpoint: found, short }) => {
      const answer = await this.callBridge("checkpoint_diff_blueprint", { originalFile, fromFile });
      if (!answer) throw new CheckpointError(409, "The editor's bridge plugin predates checkpoint_diff_blueprint; update it.");
      if (answer.isBlueprint !== true) throw new CheckpointError(400, `${assetPath} at checkpoint ${short} did not load as a Blueprint.`);
      const { isBlueprint: _b, ...diff } = answer;
      const label = `${assetPath}@checkpoint:${short}`;
      diff.from = label;
      if (typeof diff.summary === "string") diff.summary = diff.summary.split(fromFile).join(label);
      diff.against = { kind: "checkpoint", ...found };
      return diff;
    });
  }

  /**
   * blueprint(export_nodes_t3d, against=checkpoint): the T3D of a graph of the Blueprint as
   * checkpoint `checkpoint` recorded it. The copy is loaded as a diff package, exported and
   * unloaded; the text names the asset's own package, not the /Temp one it was loaded into.
   */
  async blueprintExportNodesT3DAgainst(checkpoint: string, assetPath: string, select: { graphName?: string; nodeIds?: string[] } = {}): Promise<Json> {
    return this.withBlueprintAsOf(checkpoint, assetPath, "export", async ({ fromFile, originalFile, checkpoint: found, short }) => {
      const answer = await this.callBridge("checkpoint_export_nodes_t3d", {
        originalFile,
        fromFile,
        label: `checkpoint ${short}`,
        ...(select.graphName ? { graphName: select.graphName } : {}),
        ...(select.nodeIds && select.nodeIds.length > 0 ? { nodeIds: select.nodeIds } : {}),
      });
      if (!answer) throw new CheckpointError(409, "The editor's bridge plugin predates checkpoint_export_nodes_t3d; update it.");
      if (answer.isBlueprint !== true) throw new CheckpointError(400, `${assetPath} at checkpoint ${short} did not load as a Blueprint.`);
      const { isBlueprint: _b, ...exported } = answer;
      exported.path = assetPath;
      exported.against = { kind: "checkpoint", ...found };
      return exported;
    });
  }

  restore(checkpoint: string, opts: { paths?: string[]; force?: boolean } = {}): Promise<RestoreResult> {
    this.requireEnabled();
    if (!checkpoint) throw new CheckpointError(400, "checkpoint is required: the id to restore to");
    const repo = this.repo();
    return repo.serialize(async () => {
      const connected = this.session.bridge.isConnected;
      // Refuse during PIE before anything is recorded or written.
      if (connected) await this.callBridge("checkpoint_prepare_restore", { files: [], checkOnly: true });

      const needle = checkpoint.trim().toLowerCase();
      const matches = (await repo.list(Number.MAX_SAFE_INTEGER)).filter((c) => c.id.startsWith(needle));
      if (matches.length !== 1) {
        throw new CheckpointError(400, matches.length === 0 ? `No checkpoint '${checkpoint}' in this project's history` : `'${checkpoint}' matches ${matches.length} checkpoints; give more of the id`);
      }
      const target = matches[0];
      const before = await this.createUnlocked(`before restore to ${target.label}`, "restore-before");
      const { plan, refused } = await repo.planRestore(target.id, before.id, opts.paths, opts.force === true);

      const prepared = connected && plan.length > 0
        ? await this.callBridge("checkpoint_prepare_restore", { files: plan.map((p) => p.file) })
        : null;
      const restored: RestoreResult["restored"] = [];
      for (const entry of plan) {
        try {
          restored.push({ path: entry.path, action: await repo.apply(entry) });
        } catch (e) {
          refused.push({ path: entry.path, reason: "write-failed", detail: e instanceof Error ? e.message : String(e) });
        }
      }
      const finished = connected && plan.length > 0
        ? await this.callBridge("checkpoint_finish_restore", {
          files: restored.map((r) => ({ file: path.join(repo.projectDir, r.path), exists: r.action === "written", kind: changeKind(r.path) })),
          reopen: Array.isArray(prepared?.closedEditors) ? prepared!.closedEditors : [],
        })
        : null;

      const after = await this.createUnlocked(`restored to ${target.label}`, "restore-after", restored.map((r) => r.path));
      const strings = (v: unknown): string[] => (Array.isArray(v) ? v.map(String) : []);
      const result: RestoreResult = {
        editor: this.session.name,
        checkpoint: target.id,
        before: before.id,
        after: after.id,
        restored,
        refused,
        reloaded: strings(finished?.reloaded),
        unloaded: strings(finished?.unloaded),
        configsReloaded: strings(finished?.configsReloaded),
        reopened: strings(finished?.reopened),
      };
      emit({
        type: "restored",
        data: {
          editor: this.session.name,
          checkpoint: result.checkpoint,
          before: result.before,
          after: result.after,
          restored: restored.map((r) => r.path),
          refused: refused.map((r) => ({ path: r.path, reason: r.reason })),
        },
      });
      info("checkpoints", `${this.session.name}: restored ${restored.length} path(s) to ${result.checkpoint.slice(0, 10)}, refused ${refused.length}`);
      return result;
    });
  }

  /** Delete the history. Allowed while off, which is how history kept from before is removed. */
  async clear(): Promise<{ editor: string; cleared: true }> {
    const repo = this.repo();
    await repo.serialize(async () => {
      repo.clear();
      this.activeGeneration = null;
      if (this.enabled()) await this.arm().catch((e) => warn("checkpoints", "re-arming after clear failed", e));
    });
    emit({ type: "cleared", data: { editor: this.session.name } });
    return { editor: this.session.name, cleared: true };
  }
}

const bySession = new WeakMap<EditorSession, SessionCheckpoints>();

/** The session's checkpoints, created on first use; creating them creates nothing on disk. */
export function checkpointsFor(session: EditorSession): SessionCheckpoints {
  let c = bySession.get(session);
  if (!c) {
    c = new SessionCheckpoints(session);
    bySession.set(session, c);
  }
  return c;
}

/** Record a file the server is about to write, for the session a tool call runs in. */
export function recordBeforeWrite(session: EditorSession | undefined, file: string): void {
  if (session) checkpointsFor(session).recordBeforeWrite(file);
}
