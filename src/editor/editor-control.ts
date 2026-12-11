// @session per-session: Starts and stops one project's editor process.
import * as path from "node:path";
import { spawnOutsideTree } from "../core/spawn-outside-tree.js";
import * as net from "net";
import { bridgeReplyAccepted, callBridgeOnce, type BridgeReply } from "../bridge/bridge.js";
import { readUeMcpConfig, ueMcpConfigRejections, type ProjectContext } from "../config/project.js";
import {
  buildEditorLaunchArgs,
  hasNoIdeArg,
  hasOffscreenSwitch,
  launchConfigRefusal,
  renderWindowsCommandLine,
  resolveIdeMode,
  resolveWindowMode,
  type EditorIdeMode,
  type EditorWindowMode,
} from "./launch-args.js";
import { EngineResolutionError, engineLookupFor, resolveEngineRoot, selectEngine, trySelectEngine } from "./engine-root.js";
import {
  editorOwnsProject,
  findEditorByPid,
  findInteractiveEditors,
  findProjectEditors,
  sameProjectFile,
  readEngineState,
  readEngineSnapshot,
  readLogState,
  readEngineRootFromLog,
  modalBlocksGameThread,
  MISSING_MODULE_PROMPT,
  type EngineState,
  type LogState,
} from "./engine-observer.js";
import { findLiveInstanceRecord, isPidAlive, lockfileIsFromThisLaunch, readBridgeInstanceRecords, resolveBridgeTarget } from "../bridge/editor-target.js";
import { oneLine } from "./dialog-guard.js";
import { findModuleOwners, type ModuleOwner } from "./module-owner.js";
import { prepareBridgeForLaunch } from "./bridge-update.js";
import { buildProject } from "./editor-build.js";
import { buildProjectIfOwed, markProjectBuilt } from "./project-build-owed.js";
import type { ProgressDisplay, ProgressFn } from "../core/progress.js";
import { findUProject } from "../config/uproject-path.js";
import { ENV_VARS, resolveSetting } from "../core/env.js";
import {
  crashReporterCleanupIsEmpty,
  describeCrashReporterCleanup,
  endProjectCrashReporters,
  type CrashReporterCleanup,
  type CrashReporterDeps,
} from "./crash-reporter.js";

const NO_EDITOR_BINARY_MSG =
  "Unreal Editor executable not found. Set UE_EDITOR_PATH to the editor binary (on macOS that is inside UnrealEditor.app/Contents/MacOS/), or install the engine to a default location.";

/**
 * The editor binary this project launches, or null.
 *
 * The whole order lives in `engine-root.ts` now: env pins, the per-project
 * config, the EngineAssociation (as a path, a registered GUID or a launcher
 * version), an engine tree beside or above the project, the engine the project
 * was last opened with, then the default install locations. The build tool goes
 * through the same list, so the editor this launches and the engine
 * `build_project` compiles with are the same tree by construction.
 *
 * #766/#790: the binary lives at a different path per platform, which is what
 * `engineEditorBinaries` covers. On macOS the launchable one is inside the .app
 * bundle.
 */
export function findEditorExecutable(project?: ProjectContext): string | null {
  // Same rule as the build tool: the env var is the global default and wins,
  // `editor.path` is how one project names its own binary (#817).
  const pinned = resolveSetting("editorPath", { config: project?.config.editor?.path }).value;
  if (pinned) return pinned;

  const lookup = engineLookupFor(project?.projectPath, project?.engineAssociation, project?.config.editor);
  return trySelectEngine(lookup, "editor")?.editorExecutable ?? null;
}

/**
 * Why no editor binary was found, naming every path probed.
 *
 * A user who is told only to set an env var cannot tell a missing install from
 * a wrong root from a layout the resolver does not understand (#974).
 */
function editorExecutableFailure(project?: ProjectContext): string {
  try {
    selectEngine(
      engineLookupFor(project?.projectPath, project?.engineAssociation, project?.config.editor),
      "editor",
    );
  } catch (err) {
    if (err instanceof EngineResolutionError) return err.message;
  }
  return NO_EDITOR_BINARY_MSG;
}

/**
 * The host the client talks to one project's bridge on.
 *
 * UE_MCP_HOST covers remote setups and stays a global default: it is one value
 * for the process, so with more than one project it points every editor at the
 * same machine. It still wins. `bridge.host` in a project's ue-mcp.yml is how
 * that project differs when it is unset (#817).
 */
function bridgeHost(projectDir?: string | null): string {
  let configured: unknown;
  if (projectDir) {
    try {
      configured = readUeMcpConfig(projectDir).bridge?.host;
    } catch {
      // A project whose config cannot be read is not a reason to fail a
      // liveness probe; the default host is the answer it had before.
    }
  }
  return resolveSetting("bridgeHost", { config: configured }).value!;
}

/**
 * Is anything answering on this port? Exported so a session can be reported as
 * reachable or not without opening a bridge connection to find out (#817).
 */
export function isBridgeReachable(port: number, host?: string, timeoutMs = 1000): Promise<boolean> {
  return isBridgeAvailable(host, port, timeoutMs);
}

async function isBridgeAvailable(host = bridgeHost(), port = 0, timeoutMs = 1000): Promise<boolean> {
  if (!port) return false;
  return new Promise((resolve) => {
    const socket = new net.Socket();
    let resolved = false;

    const timer = setTimeout(() => {
      if (!resolved) {
        resolved = true;
        socket.destroy();
        resolve(false);
      }
    }, timeoutMs);

    socket.once("connect", () => {
      if (!resolved) {
        resolved = true;
        clearTimeout(timer);
        socket.destroy();
        resolve(true);
      }
    });

    socket.once("error", () => {
      if (!resolved) {
        resolved = true;
        clearTimeout(timer);
        resolve(false);
      }
    });

    socket.connect(port, host);
  });
}

/**
 * How long startup must show no change before we suspect something is holding
 * it rather than working. Generous: shader compilation and asset registry scans
 * legitimately sit on one phase for a long time, and the check that follows
 * costs a couple of seconds.
 */
const STALLED_STARTUP_MS = 45_000;
const WINDOW_PROBE_INTERVAL_MS = 60_000;

export interface ReadyPhase {
  phase: string;
  atSeconds: number;
  detail?: string;
}

export interface ReadyResult {
  ready: boolean;
  elapsedSeconds: number;
  /** Phase transitions with the second each happened, oldest first. */
  timeline: ReadyPhase[];
  reason?: string;
  state?: EngineState;
}

/**
 * Block until the editor is genuinely usable, rendering progress to the
 * terminal while it happens.
 *
 * "The bridge socket answers" is not the same as "the editor is ready": the
 * socket comes up mid-startup, while shaders compile and the map loads. A tool
 * that returned there left the caller polling in a loop, burning tokens to
 * rediscover state the plugin already publishes four times a second. So this
 * waits for the snapshot to say `ready` and reports the whole startup as a
 * progress bar rather than handing control back early.
 */
export async function waitForEditorReady(
  projectPath: string | null | undefined,
  projectDir: string | undefined,
  maxWaitSeconds: number,
  opts: {
    /** Draws the wait in a terminal. Omitted, nothing is drawn. */
    openDisplay?: (title: string) => ProgressDisplay;
    onProgress?: ProgressFn;
    launchedAtMs?: number;
    /** Ends the wait early, for a caller that has its own verdict (the process exited). */
    signal?: AbortSignal;
  } = {},
): Promise<ReadyResult> {
  const startTime = Date.now();
  const maxWaitMs = maxWaitSeconds * 1000;
  const timeline: ReadyPhase[] = [];
  let lastPhase = "";
  let sawSnapshot = false;
  let socketUpSince: number | null = null;
  /** Highest progress value already sent; the stream must never go backwards. */
  let lastReportedProgress = -1;
  /** When startup last visibly moved, for detecting a wait that has gone quiet. */
  let lastChangeAt = Date.now();
  let lastActivity = "";
  let lastWindowProbeAt = 0;

  const bar = opts.openDisplay?.("Starting Unreal Editor") ?? null;
  const elapsed = (): number => (Date.now() - startTime) / 1000;

  const finish = (result: ReadyResult): ReadyResult => {
    bar?.stop(
      result.ready
        ? `Editor ready in ${result.elapsedSeconds.toFixed(1)}s`
        : `Editor did not become ready: ${result.reason ?? "timed out"}`,
    );
    return result;
  };

  while (Date.now() - startTime < maxWaitMs) {
    if (opts.signal?.aborted) {
      return finish({ ready: false, elapsedSeconds: elapsed(), timeline, reason: "the wait was cancelled" });
    }
    const snapshot = readEngineSnapshot(projectPath);
    const logState = readLogState(projectPath);

    // Until the plugin's snapshot exists, the log is the only sensor - but the
    // log on disk at launch is the PREVIOUS session's, still ending in "editor
    // exited" or a crash from last time. Trust it only once it has been written
    // since this launch, and hand over to the snapshot as soon as there is one,
    // otherwise the timeline walks backwards through two different sessions.
    const logIsCurrent = (logState.secondsSinceWrite ?? Infinity) < elapsed() + 1;
    // Written by this launch: a previous session's last snapshot can be seconds old and still name its modal.
    const snapshotWrittenAt = Date.now() - (snapshot?.ageSeconds ?? 999) * 1000;
    const snapshotIsCurrent =
      snapshot !== null && (snapshot.ageSeconds ?? 999) < 10 && snapshotWrittenAt >= (opts.launchedAtMs ?? startTime) - 1000;
    if (snapshotIsCurrent) sawSnapshot = true;

    // Once the snapshot has spoken, it owns the phase. A momentarily missed
    // read is not news, and falling back to the log there made the timeline
    // flip between two vocabularies mid-startup.
    const phase = snapshotIsCurrent
      ? snapshot!.phase
      : sawSnapshot
        ? lastPhase
        : logIsCurrent
          ? logState.phase
          : "launching";
    if (phase && phase !== lastPhase) {
      lastPhase = phase;
      timeline.push({
        phase,
        atSeconds: Number(elapsed().toFixed(1)),
        detail: typeof snapshot?.modulesLoaded === "number" ? `${snapshot.modulesLoaded} modules` : undefined,
      });
    }

    const label = snapshot?.slowTask?.name ?? phase ?? "launching";
    const detail =
      typeof snapshot?.modulesLoaded === "number" && snapshot.modulesLoaded > 0
        ? `${snapshot.modulesLoaded} modules · ${elapsed().toFixed(0)}s`
        : `${elapsed().toFixed(0)}s`;

    bar?.update({ fraction: snapshot?.slowTask?.fraction ?? null, message: label, detail });

    // The channel the user actually sees.
    //
    // ONE scale, and it only ever goes up. The spec requires progress to
    // increase monotonically, and clients that draw a bar from it (or drop
    // out-of-order updates) are entitled to rely on that. An earlier version
    // switched between two scales - percent-of-slow-task when the engine had
    // one, elapsed-seconds-of-timeout when it did not - which alternate
    // constantly during startup, so the value swung 68 -> 12 -> 33 and any
    // strict client discarded the stream. The reference SDK client just fires
    // its callback and hid the bug.
    //
    // Elapsed seconds against the timeout is the only quantity that is
    // monotonic for the whole wait. The engine's own percentage is far more
    // interesting, so it goes in the message, where it can jump around freely.
    if (opts.onProgress) {
      const update = nextProgressUpdate({
        elapsedSeconds: elapsed(),
        maxWaitSeconds,
        lastReportedProgress,
        label,
        detail,
        slowTaskFraction: snapshot?.slowTask?.fraction,
      });
      if (update) {
        lastReportedProgress = update.progress;
        opts.onProgress(update);
      }
    }

    // Waiting cannot fix a prompt that needs a human, or a crash. Both verdicts
    // come from the log, so they only count once the log is this session's.
    if (logIsCurrent && logState.phase === "crashed") {
      return finish({ ready: false, elapsedSeconds: elapsed(), timeline, reason: "the editor crashed during startup", state: await readEngineState(projectPath ?? null) });
    }
    if (snapshotIsCurrent && snapshot?.modal && modalBlocksGameThread(snapshot.modal)) {
      // No bridge yet, so no gate and no press: name the prompt as the reason the
      // launch did not finish. dialogPolicy is how a caller answers one this early.
      //
      // Only a prompt the game thread is parked behind ends the wait. A window
      // the editor raised without AddModalWindow does not stop startup, and
      // failing a launch that went on to finish is worse than saying nothing
      // about the window at all (#1118).
      const buttons = (snapshot.modal.buttons ?? []).filter((b) => b !== "");
      const shown = snapshot.modal.message ? `: ${oneLine(snapshot.modal.message)}` : "";
      const offered = buttons.length > 0 ? ` Buttons: ${buttons.join(", ")}.` : "";
      return finish({
        ready: false,
        elapsedSeconds: elapsed(),
        timeline,
        reason:
          `blocked on a modal dialog during startup: "${snapshot.modal.title}"${shown}.${offered}`,
        state: await readEngineState(projectPath ?? null),
      });
    }
    if (logIsCurrent && logState.blocking) {
      const state = await readEngineState(projectPath ?? null, { probeWindows: true });
      const owners = logState.phase === MISSING_MODULE_PROMPT && logState.missingModules.length > 0
        ? findModuleOwners(logState.missingModules, {
            projectDir: projectPath ? path.dirname(projectPath) : projectDir,
            engineRoot: readEngineRootFromLog(projectPath) ?? resolveEngineRoot(engineLookupFor(projectPath)),
          })
        : undefined;
      return finish({ ready: false, elapsedSeconds: elapsed(), timeline, reason: blockedStartupReason(logState, state, owners, projectPath), state });
    }
    if (logIsCurrent && logState.phase === "editor exited") {
      return finish({ ready: false, elapsedSeconds: elapsed(), timeline, reason: "the editor exited during startup", state: await readEngineState(projectPath ?? null) });
    }

    // A prompt raised before the bridge module loads - the "modules are missing
    // or built with a different engine version" box is the common one - is a
    // native window, invisible to the snapshot (which has no Slate access that
    // early) and silent in the log unless the engine happened to write about
    // it. Waiting out the full timeout to discover that is useless, so once
    // startup has visibly stopped moving, look at the actual windows. The probe
    // costs a couple of seconds, hence the stall gate and the rate limit.
    // Fingerprint what is MOVING, never a clock. An earlier version folded the
    // log's age into this - a value that ticks every second - so the wait always
    // looked busy and the stall check never fired once in five minutes.
    // Absolute write time is stable while the log sits still and changes the
    // moment the engine writes again.
    const logWrittenAt =
      logState.secondsSinceWrite === null ? "" : Math.round(Date.now() / 1000 - logState.secondsSinceWrite);
    const activity = `${phase}|${snapshot?.slowTask?.name ?? ""}|${snapshot?.slowTask?.fraction ?? ""}|${snapshot?.modulesLoaded ?? ""}|${logWrittenAt}`;
    if (activity !== lastActivity) {
      lastActivity = activity;
      lastChangeAt = Date.now();
    } else if (Date.now() - lastChangeAt > STALLED_STARTUP_MS && Date.now() - lastWindowProbeAt > WINDOW_PROBE_INTERVAL_MS) {
      lastWindowProbeAt = Date.now();
      const stalledState = await readEngineState(projectPath ?? null, { probeWindows: true });
      if (stalledState.dialogs.length > 0) {
        const dialog = stalledState.dialogs[0];
        const text = (dialog.text ?? []).slice(0, 4).join(" | ");
        return finish({
          ready: false,
          elapsedSeconds: elapsed(),
          timeline,
          reason: `blocked on a native dialog before the bridge loaded: "${dialog.title || dialog.className}" ${text}`.trim(),
          state: stalledState,
        });
      }
      if (!stalledState.running) {
        return finish({
          ready: false,
          elapsedSeconds: elapsed(),
          timeline,
          reason: "the editor process is gone - it exited during startup",
          state: stalledState,
        });
      }
    }

    // Ready means both: the plugin says so, and the socket actually answers.
    // #758: the port is re-read every pass rather than resolved once, because
    // the bridge binds a per-project port and only publishes it to
    // Saved/UE_MCP_Bridge/port.json once it starts, so there is nothing to
    // resolve up front. #819: only that file is consulted, and only once it has
    // been written by this launch - a lockfile left behind by a crashed session
    // can point at a port some unrelated editor has since taken, and answering
    // "ready" on the strength of that is how a wait ends up watching the wrong
    // process.
    const target = resolveBridgeTarget(projectDir);
    const socketUp =
      target.ok &&
      lockfileIsFromThisLaunch(target.writtenAtMs, opts.launchedAtMs) &&
      (await isBridgeAvailable(bridgeHost(projectDir), target.port));
    if (socketUp) {
      if (snapshot?.phase === "ready") {
        return finish({ ready: true, elapsedSeconds: elapsed(), timeline });
      }
      if (!sawSnapshot) {
        // A project on a plugin build without the status module never publishes
        // one. Give it a few seconds to appear before falling back to the old,
        // weaker signal - a single failed read must not be mistaken for that,
        // which is how a mid-startup editor got declared ready.
        if (socketUpSince === null) socketUpSince = Date.now();
        if (Date.now() - socketUpSince > 8000) {
          return finish({ ready: true, elapsedSeconds: elapsed(), timeline, reason: "bridge answered; this plugin build publishes no status snapshot" });
        }
      }
    }

    await new Promise((resolve) => setTimeout(resolve, 250));
  }

  return finish({
    ready: false,
    elapsedSeconds: elapsed(),
    timeline,
    reason: `still not ready after ${maxWaitSeconds}s`,
    state: await readEngineState(projectPath ?? null, { probeWindows: true }),
  });
}

/**
 * Why a launch stopped, from a log that ended on a prompt. The engine's rebuild
 * prompt comes before the bridge loads, so nothing can answer it but the person
 * at the editor window; the reason names the modules and the process (#1384).
 * A module an engine plugin declares cannot come from a project build, so it
 * gets the fixes that work instead (#1627).
 */
export function blockedStartupReason(
  logState: LogState,
  state?: Pick<EngineState, "processes"> | null,
  owners?: ReadonlyMap<string, ModuleOwner>,
  projectPath?: string | null,
): string {
  if (logState.phase !== MISSING_MODULE_PROMPT) return logState.phase;
  const pids = (state?.processes ?? []).map((p) => p.pid);
  const pid = pids.length > 0 ? ` (PID ${pids.join(", ")})` : "";
  const prompt =
    `the editor${pid} is stopped at the engine's "modules are missing or built with a different engine version, `
    + "rebuild them now?\" prompt before the bridge loads.";

  const engineOwned = logState.missingModules
    .map((m) => owners?.get(m))
    .filter((o): o is ModuleOwner => o?.scope === "engine");
  const projectModules = logState.missingModules.filter((m) => owners?.get(m)?.scope !== "engine");

  const parts: string[] = [prompt];
  if (engineOwned.length > 0) {
    const uproject = projectPath ? path.basename(projectPath) : "the .uproject";
    const plugins = [...new Set(engineOwned.map((o) => o.plugin))];
    for (const owner of engineOwned) {
      parts.push(
        `Missing: ${owner.module}, a module of the engine plugin ${owner.plugin} (${owner.upluginPath}). `
        + "It ships with the engine, so a project build cannot produce it.",
      );
    }
    parts.push(
      "Verify the engine install in the Epic Games Launcher, or disable "
      + plugins.map((p) => `${p} for this project by adding {"Name": "${p}", "Enabled": false} to the Plugins array of ${uproject}`).join(", and ")
      + ". Verifying keeps the plugin and the editor tools it brings; disabling removes them for this project.",
    );
  }
  if (projectModules.length > 0 || engineOwned.length === 0) {
    const modules = projectModules.length > 0 ? projectModules.join(", ") : "a project module";
    parts.push(`Not built: ${modules}. Build the project with project(build) and fix what it reports.`);
  }
  parts.push(
    engineOwned.length > 0 && projectModules.length === 0
      ? "Then close that prompt in the editor window, or stop the editor, and start it again"
      : "Then answer or close that prompt in the editor window, or stop the editor",
  );
  return parts.join(" ");
}

/**
 * Decide the next progress update, or null when there is nothing new to send.
 *
 * Pure and exported so the monotonicity rule is testable without an editor.
 * The rule matters: the MCP spec requires `progress` to increase, and clients
 * that draw a bar (or drop out-of-order updates) rely on it. Elapsed seconds
 * against the timeout is the only value that holds for the whole wait; the
 * engine's own slow-task percentage swings up and down as tasks come and go,
 * so it belongs in the message where it is free to do that.
 */
export function nextProgressUpdate(input: {
  elapsedSeconds: number;
  maxWaitSeconds: number;
  lastReportedProgress: number;
  label: string;
  detail: string;
  slowTaskFraction?: number;
}): { progress: number; total: number; message: string } | null {
  const seconds = Math.min(Math.round(input.elapsedSeconds), input.maxWaitSeconds);
  if (seconds <= input.lastReportedProgress) return null;

  const percent =
    typeof input.slowTaskFraction === "number" ? ` ${Math.round(input.slowTaskFraction * 100)}%` : "";
  return {
    progress: seconds,
    total: input.maxWaitSeconds,
    message: `${input.label}${percent} (${input.detail})`,
  };
}

/** "config init 1.6s -> engine loop initialized 17.1s -> ready 20.7s" */
function describeTimeline(timeline: ReadyPhase[]): string {
  if (timeline.length === 0) return "no phases observed";
  return timeline.map((entry) => `${entry.phase} ${entry.atSeconds}s`).join(" -> ");
}

/** Startup-only editor settings travel in the environment, because the bridge
 *  reads them before it is listening. Kept in one place so a second setting
 *  cannot quietly drop the first by rebuilding the env inline. */
function buildEditorLaunchEnv(dialogPolicy?: string, paramEcho?: boolean): NodeJS.ProcessEnv {
  if (!dialogPolicy && !paramEcho) return process.env;
  const env: NodeJS.ProcessEnv = { ...process.env };
  if (dialogPolicy) env[ENV_VARS.dialogPolicy] = dialogPolicy;
  if (paramEcho) env[ENV_VARS.paramEcho] = "1";
  return env;
}

/**
 * What a launch returns.
 *
 * The verdict answers one question: did this call start an editor. An editor
 * that was already up means it did not, so `success` is false. That is the
 * honest report, and it stays the honest report even when a caller would
 * rather hear yes: a step that wanted an editor running got one, but the call
 * it made did nothing, and a handler that says otherwise is lying about what
 * happened to make somebody else's control flow easier.
 *
 * `alreadyRunning` is what makes the failure readable. A caller has to tell
 * "there was nothing to do" apart from "the launch broke", and the marker is
 * that distinction as a field rather than as prose to be parsed. A flow whose
 * step expects this failure absorbs it with `ignore_failure: true`, which
 * records the step as failed and walks on; see docs/flows.md.
 *
 * `bridgeReady` distinguishes the two ways an editor can already be up: its
 * bridge is answering (the port is carried in `port`), or its process is alive
 * but has not started listening yet. A caller that needs the bridge learns
 * which from the flag rather than from the sentence.
 */
export interface StartEditorResult {
  success: boolean;
  message: string;
  state?: EngineState;
  timeline?: ReadyPhase[];
  elapsedSeconds?: number;
  /** Set when an editor for this project was already running, so none was spawned. */
  alreadyRunning?: boolean;
  /** With `alreadyRunning`: whether that editor's bridge is answering yet. */
  bridgeReady?: boolean;
  /** The port the already-running editor published, when it is answering there. */
  port?: number;
  /** Set when a source bridge owed a build since an update and was built before the launch (#1593). */
  bridgeBuilt?: { version: string; message: string };
  /** Set when that build failed earlier, so this launch opened the previous build. */
  bridgeBuildFailed?: { version: string; message: string };
  /** The window mode the launched editor runs in, read from its final arguments
   *  (extraArgs can carry -RenderOffScreen too). Set once something was launched. */
  window?: EditorWindowMode;
  /** Whether the launched editor may open an IDE, read from its final
   *  arguments (launchArgs or extraArgs can carry the no-IDE override too).
   *  Set once something was launched. */
  ide?: EditorIdeMode;
}

export async function startEditor(
  project: ProjectContext,
  timeoutSeconds = 300,
  onProgress?: ProgressFn,
  opts: {
    /**
     * #968: `pattern=response;...`, handed to the editor as
     * UE_MCP_DIALOG_POLICY so the plugin can answer a prompt raised during
     * startup. The bridge is not listening yet at that point, so a policy set
     * over the socket afterwards is always too late for the modal that stalled
     * the launch in the first place.
     */
    dialogPolicy?: string;

    /**
     * Arm the bridge's parameter echo for this editor. The live tests' leak
     * assertions, which prove a routing key never reaches an editor, can only
     * run when the editor was LAUNCHED with it: it is read at startup, so
     * turning it on over the socket afterwards is too late, exactly like the
     * dialog policy above. Without it those cases skip and say why, which
     * leaves the sharpest part of the suite unexercised by default.
     */
    paramEcho?: boolean;

    /**
     * How the editor's window should behave. Resolved against the project's
     * `editor.window` in ue-mcp.yml, then `normal`. `offscreen` passes
     * -RenderOffScreen, so no editor window appears on screen, and keeps the
     * editor out of the background CPU throttle.
     */
    window?: EditorWindowMode;

    /**
     * Whether the editor may open an IDE. Resolved against the project's
     * `editor.ide` in ue-mcp.yml, then `none` for an offscreen editor and
     * `allow` otherwise. `none` passes the NullSourceCodeAccessor ini override.
     */
    ide?: EditorIdeMode;

    /** Extra command-line arguments for the editor, appended after the
     *  project's `editor.launchArgs` from ue-mcp.yml. */
    extraArgs?: string;

    /** Draws the startup in a terminal. Omitted, nothing is drawn. */
    openDisplay?: (title: string) => ProgressDisplay;
  } = {},
): Promise<StartEditorResult> {
  // Every check below is about ONE editor: the one holding this project. Know
  // which project that is before looking at anything, because without it the
  // only available question is "is any editor running on this machine", and
  // refusing to launch on the strength of somebody else's editor is exactly the
  // bug this guard used to have (#819).
  if (!project.projectPath) {
    return { success: false, message: "No project loaded. Use project(action='set_project') first." };
  }
  const projectDir = path.dirname(project.projectPath);

  // Fast signal first: a bridge answering on the port THIS project published is
  // proof its editor is up, costs a millisecond, and needs no process table at
  // all. The process probe (seconds, on Windows) only runs when that fails,
  // which is also the only case where its extra detail is worth anything.
  const target = resolveBridgeTarget(projectDir);
  if (target.ok && (await isBridgeAvailable(bridgeHost(projectDir), target.port))) {
    // No editor was launched, so the verdict is false. The marker says why,
    // and the port says where the one that is already up can be reached. See
    // StartEditorResult.
    return {
      success: false,
      alreadyRunning: true,
      bridgeReady: true,
      port: target.port,
      message: `Editor is already running for this project (its bridge is answering on port ${target.port}).`,
    };
  }

  let alreadyRunning = await findInteractiveEditors(project.projectPath);
  let state = alreadyRunning.length > 0 ? await readEngineState(project.projectPath, { probeWindows: true }) : null;
  // An editor whose log is already closed is quitting, not running (#1179):
  // wait for it to leave rather than refusing the launch it is making way for.
  if (state?.log.phase === "editor exited") {
    for (const p of alreadyRunning) await waitForEditorExit(project.projectPath, p.pid, 1000);
    alreadyRunning = await findInteractiveEditors(project.projectPath);
    state = alreadyRunning.length > 0 ? await readEngineState(project.projectPath, { probeWindows: true }) : null;
  }
  if (alreadyRunning.length > 0 && state) {
    // Nothing was launched here either, and the bridge is not answering yet:
    // `bridgeReady: false` is how a caller that needs it learns that without
    // reading the sentence.
    return {
      success: false,
      alreadyRunning: true,
      bridgeReady: false,
      message: `Editor is already running for this project (pid ${alreadyRunning.map((p) => p.pid).join(", ")}) but its bridge is not answering yet. ${state.summary}`,
      state,
    };
  }

  const editorExe = findEditorExecutable(project);
  if (!editorExe) {
    return {
      success: false,
      message: editorExecutableFailure(project),
    };
  }

  // Resolve the mode and build argv before anything is built or spawned, so a
  // bad launch setting or extraArgs string refuses the call rather than
  // launching half an editor.
  const configRefusal = launchConfigRefusal(ueMcpConfigRejections(projectDir));
  if (configRefusal) return { success: false, message: configRefusal };

  // On Windows the pieces keep their quotes and the line is handed over
  // verbatim, because Unreal reads the raw line and skips quoted text.
  const onWindows = process.platform === "win32";
  let launchArgs: string[];
  try {
    const windowMode = resolveWindowMode(opts.window, project.config.editor?.window);
    launchArgs = buildEditorLaunchArgs(project.projectPath, {
      window: windowMode,
      ide: resolveIdeMode(opts.ide, project.config.editor?.ide, windowMode),
      configLaunchArgs: project.config.editor?.launchArgs,
      extraArgs: opts.extraArgs,
      keepQuotes: onWindows,
    });
  } catch (error) {
    return {
      success: false,
      message: error instanceof Error ? error.message : String(error),
    };
  }
  // The modes the editor will actually run in: launchArgs and extraArgs can
  // carry either argument on a launch whose modes say otherwise.
  const window: EditorWindowMode = hasOffscreenSwitch(launchArgs) ? "offscreen" : "normal";
  const ide: EditorIdeMode = hasNoIdeArg(launchArgs) ? "none" : "allow";

  // No editor holds this project now, so a pending bridge update can finish, a binary bridge
  // that would not load is reinstalled before the editor can offer a rebuild it cannot do, and
  // a source bridge deployed while the editor ran is built, since Unreal would load the old DLL.
  const bridgeReady = await prepareBridgeForLaunch(project.projectPath);
  if (!bridgeReady.ok) {
    return { success: false, message: `Not launching: ${bridgeReady.message}` };
  }
  const built = bridgeReady.built
    ? { bridgeBuilt: bridgeReady.built }
    : bridgeReady.buildFailed ? { bridgeBuildFailed: bridgeReady.buildFailed } : {};
  let builtNote = bridgeReady.built
    ? `Built the bridge ${bridgeReady.built.version} first. `
    : bridgeReady.buildFailed
      ? `The bridge ${bridgeReady.buildFailed.version} did not build (${bridgeReady.buildFailed.message}), so the editor opened on the previous build, where actions added since answer Unknown method until it builds. `
      : "";

  // The project's own C++ and its plugins: Unreal opens an out-of-date build
  // rather than rebuilding it, and an unattended editor cannot offer to.
  if (bridgeReady.built) markProjectBuilt(project.projectPath);
  const projectBuild = bridgeReady.built ? { ok: true as const } : await buildProjectIfOwed(project.projectPath, (p) => buildProject(p));
  if (!projectBuild.ok) return { success: false, message: `Not launching: ${projectBuild.message}` };
  if (projectBuild.note) builtNote += projectBuild.note;

  try {
    // Recorded before the spawn so the wait can tell the lockfile this editor
    // publishes from one an earlier session left behind.
    const launchedAtMs = Date.now();
    // Outside this server's process tree, so a client that ends the tree on
    // reconnect does not take the editor with it (#1274).
    spawnOutsideTree(editorExe, onWindows ? [renderWindowsCommandLine(launchArgs)] : launchArgs, {
      env: buildEditorLaunchEnv(opts.dialogPolicy, opts.paramEcho),
      windowsVerbatimArguments: onWindows,
    });

    // Hold here until the editor is actually usable, drawing the startup as a
    // progress bar. Returning as soon as the socket answered is what left
    // callers polling get_engine_state in a loop while shaders compiled.
    const result = await waitForEditorReady(project.projectPath, projectDir, timeoutSeconds, {
      onProgress,
      launchedAtMs,
      openDisplay: opts.openDisplay,
    });

    if (!result.ready) {
      return {
        success: false,
        message: `Editor launched but did not become ready: ${result.reason}. Startup reached: ${describeTimeline(result.timeline)}.`,
        timeline: result.timeline,
        elapsedSeconds: Number(result.elapsedSeconds.toFixed(1)),
        window,
        ide,
        ...(result.state ? { state: result.state } : {}),
        ...built,
      };
    }

    return {
      success: true,
      message: `${builtNote}Editor ready in ${result.elapsedSeconds.toFixed(1)}s (waited through startup: ${describeTimeline(result.timeline)}). No further status polling is needed.`,
      timeline: result.timeline,
      elapsedSeconds: Number(result.elapsedSeconds.toFixed(1)),
      window,
      ide,
      ...built,
    };
  } catch (error) {
    return {
      success: false,
      message: `Failed to launch editor: ${error instanceof Error ? error.message : String(error)}`,
      window,
      ide,
    };
  }
}

// Fallback for plugin builds without the native request_editor_shutdown
// handler: ask the editor to quit ITSELF, on the game thread, via a deferred
// slate tick so the bridge can reply before the process exits. This is a clean
// in-process exit, not an OS kill.
const EDITOR_SELF_QUIT_PY = [
  "import unreal",
  "def _ue_mcp_quit(dt):",
  "    try:",
  "        unreal.SystemLibrary.quit_editor()",
  "    except Exception as e:",
  "        unreal.log_error('ue-mcp quit_editor failed: ' + str(e))",
  "unreal.register_slate_post_tick_callback(_ue_mcp_quit)",
].join("\n");

function sendOneBridgeCall(
  port: number,
  method: string,
  params: Record<string, unknown>,
  host: string = bridgeHost(),
): Promise<boolean> {
  return callBridgeOnce(host, port, method, params).then(bridgeReplyAccepted);
}

/**
 * Package names out of a handler payload, whatever shape it uses.
 *
 * `request_editor_shutdown` reports plain strings under dirtyContentPackages /
 * dirtyMapPackages; `list_dirty_packages` reports `{ package }` objects under
 * content / maps. Both are read here so the fallback path for an older plugin
 * build names the same packages as the native one.
 */
function collectPackageNames(result: Record<string, unknown> | null, keys: readonly string[]): string[] {
  const names = new Set<string>();
  for (const key of keys) {
    const value = result?.[key];
    if (!Array.isArray(value)) continue;
    for (const entry of value) {
      if (typeof entry === "string" && entry !== "") names.add(entry);
      else if (entry && typeof entry === "object") {
        const named = (entry as { package?: unknown }).package;
        if (typeof named === "string" && named !== "") names.add(named);
      }
    }
  }
  return [...names].sort();
}

const SHUTDOWN_DIRTY_KEYS = ["dirtyContentPackages", "dirtyMapPackages"] as const;
const LIST_DIRTY_KEYS = ["content", "maps"] as const;

/**
 * What is unsaved, asked of an editor whose plugin build has no
 * `request_editor_shutdown`. Null means the question could not be answered at
 * all, which is not the same as "nothing is dirty" and is never treated as it.
 */
async function readDirtyPackages(port: number, host: string): Promise<string[] | null> {
  const reply = await callBridgeOnce(host, port, "list_dirty_packages", {});
  if (!reply.answered || reply.methodError || reply.refused || !reply.result) return null;
  return collectPackageNames(reply.result, LIST_DIRTY_KEYS);
}

/** What stop_editor's discardTransient did before the quit went out. */
export interface DiscardTransientReport {
  /** Transient and engine-map packages whose dirty flag was cleared. */
  cleared: string[];
  /** Dirty packages left alone because they are real content; the editor's save prompt still asks about them. */
  kept: string[];
  /** Why nothing could be discarded, when that is the case. */
  note?: string;
}

/**
 * Clear the dirty flag on every dirty package that nobody can save (the
 * transient package, /Engine maps such as the /Engine/Maps/Entry startup map),
 * and leave real content dirty. The classification is the editor's own: a dry
 * run of editor(discard_dirty) over everything dirty says which packages it
 * would clear without allowContent, and only those are then named. Real content
 * keeps the guarantee that stop_editor never discards it.
 */
async function discardTransientPackages(port: number, host: string): Promise<DiscardTransientReport> {
  const dirty = await readDirtyPackages(port, host);
  if (dirty === null) {
    return { cleared: [], kept: [], note: "The editor did not say what is dirty, so nothing was discarded." };
  }
  if (dirty.length === 0) return { cleared: [], kept: [] };

  const dry = await callBridgeOnce(host, port, "discard_dirty", { packages: dirty, dryRun: true });
  if (!dry.answered || dry.methodError || !dry.result) {
    return {
      cleared: [],
      kept: dirty,
      note: "This editor's plugin build has no discard_dirty, so nothing was discarded.",
    };
  }
  const statusOf = (reply: BridgeReply, wanted: string): string[] => {
    const items = reply.result?.packages;
    if (!Array.isArray(items)) return [];
    return items
      .filter((i): i is { package: string; status: string } =>
        !!i && typeof i === "object" && typeof (i as { package?: unknown }).package === "string"
        && (i as { status?: unknown }).status === wanted)
      .map((i) => i.package);
  };
  const disposable = statusOf(dry, "wouldClear");
  const kept = dirty.filter((p) => !disposable.includes(p));
  if (disposable.length === 0) return { cleared: [], kept };

  const applied = await callBridgeOnce(host, port, "discard_dirty", { packages: disposable });
  const cleared = statusOf(applied, "cleared");
  return {
    cleared,
    kept,
    ...(bridgeReplyAccepted(applied)
      ? {}
      : { note: `discard_dirty did not clear every disposable package: ${String(applied.result?.error ?? "no reply")}` }),
  };
}

/**
 * Ask the editor to quit itself via the bridge, through the native
 * `request_editor_shutdown` handler, which is also the action a caller can
 * reach directly. It ends PIE first, closes only once play has actually
 * stopped, and with `requireClean` it refuses on a dirty package and names
 * every one WITHOUT scheduling anything. That refusal is what stop_editor's
 * default is built on: the same check, in the same handler, so the two actions
 * cannot disagree about whether closing is safe.
 *
 * Returns the reply rather than a verdict, because the dirty-package list in
 * the payload is the whole point of asking.
 */
function requestNativeShutdown(port: number, host: string, requireClean: boolean): Promise<BridgeReply> {
  return callBridgeOnce(host, port, "request_editor_shutdown", { requireClean, endPIE: true });
}

/**
 * The quit for an editor whose plugin build predates the native handler. Never
 * touches the OS process table.
 */
function requestPythonSelfQuit(port: number, host: string): Promise<boolean> {
  return sendOneBridgeCall(port, "execute_python", { code: EDITOR_SELF_QUIT_PY }, host);
}

/**
 * What is holding the editor open, in the words of the thing holding it.
 *
 * A stop that times out used to say only "close it manually", which left the
 * caller to make two more calls (get_engine_state, then list_dialogs) to learn
 * something the bridge already knew. If a modal is up, the whole question goes
 * in the report: title, the message in full, and the exact call for every
 * button. Nothing is truncated and no button is recommended.
 */
function blockedStopDetail(state: EngineState): string {
  const modal = state.snapshot?.modal;
  if (!modal) return ` ${state.summary}`;
  // Named, not handled. The gate reports it in full on the next call. A prompt
  // that holds nothing is still named here: it did not stop the stop, but it is
  // an unanswered question and the caller is entitled to see it (#1118).
  const shown = modal.message ? `: ${oneLine(modal.message)}` : "";
  const kind = modalBlocksGameThread(modal) ? "modal dialog" : "non-blocking prompt";
  return ` The editor is showing a ${kind} "${modal.title}"${shown}.`
    + " Read it with editor(action='list_dialogs')."
}

/**
 * Which editor belongs to the loaded project, decided once so that every
 * lifecycle action agrees about it.
 *
 * #967/#970: stop_editor and request_editor_shutdown act on the same editor
 * through different code paths, and only one of them checked ownership. The
 * check it used compared a lockfile pid against a process, then printed the
 * process's whole command line as evidence of a project mismatch - which, when
 * the command line parse was broken, was the loaded project's own .uproject.
 * Both actions now ask this one function, so they can no longer disagree.
 */
export type EditorOwnership =
  | {
      owned: true;
      port: number;
      pid: number | null;
      /** Where the address came from, for a caller that wants to say so. */
      source: string;
      /** Set when the shared lockfile was stale and a live editor was found instead. */
      healed?: string;
    }
  | {
      owned: false;
      message: string;
      state?: EngineState;
      /**
       * Set when the reason there is no owned editor is that no editor for
       * this project is running at all. It is a label on the refusal, never a
       * softening of it: a stop that reaches this branch closed nothing, and
       * both `stopEditor` and `request_editor_shutdown` still report failure,
       * which is what their shared description promises they can never
       * disagree about. What the marker buys a caller is the difference
       * between "there was nothing to close" and "closing broke", which is the
       * half that decides what it does next - and, in a flow, whether the step
       * carries `ignore_failure: true`. Every other refusal here - no project
       * loaded, an editor that is up but published no port - leaves this unset.
       */
      alreadyStopped?: boolean;
    };

/** The editor the live bridge session is talking to, as its handshake reported it. */
export interface ConnectedEditor {
  pid: number;
  port: number;
  /** The .uproject the session was aimed at, when known. */
  projectPath: string | null;
}

/** What `connectedEditorOf` reads from a bridge. Every field optional so test doubles fit. */
export interface ConnectedEditorSource {
  readonly isConnected?: boolean;
  readonly capabilities?: { pid?: number; port?: number } | null;
  getTarget?: () => { projectPath: string | null; port: number };
}

/**
 * The connected editor's pid and port, or null when there is no live session
 * or the plugin did not report a pid.
 */
export function connectedEditorOf(bridge?: ConnectedEditorSource | null): ConnectedEditor | null {
  if (!bridge?.isConnected) return null;
  const pid = bridge.capabilities?.pid;
  if (typeof pid !== "number" || !Number.isInteger(pid) || pid <= 0) return null;
  const target = bridge.getTarget?.();
  const reported = bridge.capabilities?.port;
  const port = typeof reported === "number" && reported > 0 ? reported : target?.port;
  if (typeof port !== "number" || port <= 0) return null;
  return { pid, port, projectPath: target?.projectPath ?? null };
}

/**
 * The editor holding `projectPath` open, resolved from what this project
 * published and cross-checked against the process table.
 *
 * A live bridge session outranks the lockfile: its pid is the editor that is
 * answering right now, and port.json can name a crashed one (#1150).
 *
 * A lockfile that no longer describes a live editor of this project is a stale
 * lockfile, and it is said in those words. It is never reported as a project
 * mismatch, and the file is never blamed while a healthy editor is still
 * listening: the recovery is to resolve the process that actually holds the
 * .uproject, which is what this does before it refuses anything.
 */
export async function resolveOwnedEditor(
  projectDir?: string | null,
  projectPath?: string | null,
  connected?: ConnectedEditor | null,
): Promise<EditorOwnership> {
  if (!projectDir || !projectPath) {
    return {
      owned: false,
      message:
        "No project is loaded, so there is no editor to aim at. Use project(action='set_project') first. " +
        "A lifecycle action never falls back to whichever editor it can find.",
    };
  }

  // A session aimed at another project, or a pid whose process has another
  // project open, is not evidence about this one. An unreadable command line
  // or a failed probe is not evidence against it: the socket is open now.
  if (connected && (connected.projectPath === null || sameProjectFile(connected.projectPath, projectPath))) {
    const proc = await findEditorByPid(connected.pid);
    const ours = proc ? proc.projectPath === null || editorOwnsProject(proc, projectPath) : isPidAlive(connected.pid);
    if (ours) {
      return { owned: true, port: connected.port, pid: connected.pid, source: "connected-session" };
    }
  }

  // A port.json whose pid is gone is no address, but stop still reports on it:
  // the process table below says whether that pid now holds another project,
  // or whether this project's editor is up under another pid.
  const resolved = resolveBridgeTarget(projectDir);
  const target = !resolved.ok && resolved.deadLockfile && resolved.lockfilePath
    ? {
        ok: true as const,
        port: resolved.deadLockfile.port,
        pid: resolved.deadLockfile.pid,
        lockfilePath: resolved.lockfilePath,
        source: "port.json" as const,
      }
    : resolved;
  if (!target.ok) {
    const running = await findProjectEditors(projectPath);
    if (running.length === 0) {
      return {
        owned: false,
        alreadyStopped: true,
        message: `Editor is not running for this project. ${target.reason}`,
      };
    }
    const state = await readEngineState(projectPath, { probeWindows: true });
    return {
      owned: false,
      message:
        `Editor is running (pid ${running.map((p) => p.pid).join(", ")}) but no bridge port is published for it, ` +
        `so it cannot be asked to quit cleanly. ${target.reason} ${state.summary} ` +
        `Close it in the editor window. ${NEVER_KILLS}`,
      state,
    };
  }

  // Plugin builds before the lockfile carried a pid leave nothing to identify
  // the listener with, so the process table has to answer instead.
  if (target.pid === null) {
    if ((await findProjectEditors(projectPath)).length === 0) {
      return {
        owned: false,
        alreadyStopped: true,
        message:
          `The bridge lockfile at ${target.lockfilePath} records no pid (older plugin build) and no editor for this ` +
          `project is running, so port ${target.port} cannot be shown to belong to it. Nothing was asked to quit.`,
      };
    }
    return { owned: true, port: target.port, pid: null, source: target.source };
  }

  // The lockfile was written by an editor that had THIS project open, but it
  // outlives a crash, and the port it names can be taken by something else
  // afterwards (#819). A process whose command line could not be read is not
  // evidence against it: "might be ours" is the only honest answer there, and
  // the lockfile already says whose it is.
  const owner = await findEditorByPid(target.pid);
  if (owner && (owner.projectPath === null || editorOwnsProject(owner, projectPath))) {
    return { owned: true, port: target.port, pid: target.pid, source: target.source };
  }

  // The lockfile does not describe an editor of this project any more. Before
  // refusing, look for the editor that does: it publishes its own address to
  // instances/<pid>.json, which no other instance can take away (#934). Telling
  // the user to delete a file while a healthy editor is listening would throw
  // away the bridge's only handle on it, which is exactly what used to happen.
  const live = await findProjectEditors(projectPath);
  const record = live.length > 0 ? findLiveInstanceRecord(projectDir, (pid) => live.some((p) => p.pid === pid)) : null;
  if (record) {
    return {
      owned: true,
      port: record.port,
      pid: record.pid,
      source: "instance-record",
      healed:
        `${target.lockfilePath} names pid ${target.pid}, which is no longer the editor for this project. ` +
        `The editor that is (pid ${record.pid}) was resolved from ${record.recordPath} instead.`,
    };
  }

  const staleDetail = owner
    ? `names pid ${target.pid}, which is no longer the editor for this project - that process now has ` +
      `${owner.projectPath} open`
    : `names pid ${target.pid}, which is no longer running`;
  // A clean exit takes port.json with it: FMCPBridgeServer::DeletePortLockfileIfOwned
  // removes the record this instance wrote on its way out. So a lockfile that
  // outlives the pid it names is what a CRASH leaves behind, and the state to
  // report is the one that is actually true afterwards - no editor of this
  // project is running - not a stop that broke. `live.length` is what
  // separates the two cases, and the sentence has to follow it: an editor that
  // is running while its instance record could not be resolved is a different
  // situation, and claiming nothing is running would be untrue there.
  const nothingRunning = live.length === 0;
  const runningDetail = nothingRunning
    ? `No editor holding ${projectPath} open is running either, so nothing was asked to quit`
    : `An editor holding ${projectPath} open is running (pid ${live.map((p) => p.pid).join(", ")}) but published ` +
      "no instance record to resolve its address from, so nothing was asked to quit";
  return {
    owned: false,
    ...(nothingRunning ? { alreadyStopped: true } : {}),
    message:
      `Stale lockfile: ${target.lockfilePath} ${staleDetail}. ${runningDetail} and port ${target.port} was not ` +
      "dialled - it may since have been taken by an unrelated process. The file is safe to delete; the next editor " +
      "for this project republishes it.",
  };
}

export interface StopEditorResult {
  success: boolean;
  message: string;
  state?: EngineState;
  /**
   * Set when no editor for this project was running, so nothing was asked to
   * quit. The verdict stays false, because this call closed no editor. The
   * marker is how a caller tells that apart from a stop that reached a
   * running editor and failed, which is the distinction that decides what it
   * does next. In a flow, a step that expects this outcome says so itself
   * with `ignore_failure: true`.
   */
  alreadyStopped?: boolean;
  /** Why the stop refused, for a caller that would rather branch than parse. */
  refusedReason?: "unsaved-work" | "unknown-dirty-state";
  /** Every package that was dirty when the stop was asked for. */
  dirtyPackages?: string[];
  /** Other editors of THIS project still running after the stop (#1072).
   *  Present only when there is something to report. */
  remainingInstances?: Array<{ pid: number; port: number }>;
  /** Crash reporters of this project a crashed editor left holding its
   *  binaries, and what was done about them. Present only when there is
   *  something to report. */
  crashReporters?: CrashReporterCleanup;
  /** The editor this call asked to quit: its project and pid, so a stop that hit the wrong target shows it (#1278). */
  stopped?: { project: string | null; pid: number | null };
  /** What discardTransient cleared before the quit, when it was asked for. */
  discarded?: DiscardTransientReport;
}

/**
 * End any crash reporter a crashed editor of this project left behind, and fold
 * what happened into the stop's result. Runs only once no editor of this
 * project is left to serve: after a stop, or when there was nothing to stop.
 */
async function withCrashReporterCleanup(
  result: StopEditorResult,
  projectDir: string | undefined,
  deps: Partial<CrashReporterDeps> | undefined,
): Promise<StopEditorResult> {
  const cleanup = await endProjectCrashReporters(projectDir, deps);
  if (crashReporterCleanupIsEmpty(cleanup)) return result;
  return { ...result, message: `${result.message} ${describeCrashReporterCleanup(cleanup)}`, crashReporters: cleanup };
}

/**
 * What a restart returns: the start half's result, unchanged.
 *
 * It used to also carry the stop half's account of any dialog met on the way -
 * the mode, its source, who pressed what. Neither half meets a dialog any more.
 * The gate refuses both while a modal is up, and reports it there.
 */
export interface RestartEditorResult {
  success: boolean;
  message: string;
  /** The editor the stop half quit, when it quit one (#1278). */
  stopped?: { project: string | null; pid: number | null };
  state?: EngineState;
  timeline?: ReadyPhase[];
  elapsedSeconds?: number;
  /** The window mode the start half used. */
  window?: EditorWindowMode;
  /** Whether the editor the start half launched may open an IDE. */
  ide?: EditorIdeMode;
}


/**
 * What this tool will and will not do to a process that is not closing.
 *
 * This used to read "ue-mcp never force-kills processes", offered as
 * reassurance. It is true about signals and misleading about consequences.
 * Nothing here sends a terminating signal, but a Save Content prompt is
 * answerable: under `auto` the agent picks a button, and picking "Do not
 * Save" destroys exactly what a kill would have destroyed. Telling a user
 * their work is safe because no signal was sent is a distinction that does
 * not survive contact with the outcome.
 *
 * So it says what is actually true: the process is only ever asked, and if
 * something answers a prompt on the way out, unsaved work goes with it.
 */
const NEVER_KILLS =
  "ue-mcp only ever ASKS an editor to quit and sends no terminating signal, "
  + "but a shutdown prompt answered to discard changes loses unsaved work just "
  + "as surely, so check the dialog mode before assuming nothing can be lost.";

/**
 * How the refusal reads. It names every dirty package and the ways forward,
 * and it offers no flag that would discard them, because there is not one:
 * losing unsaved work is not something this tool can be asked to do.
 */
function unsavedWorkRefusal(dirty: string[]): string {
  // The quit was sent and the engine refused it for these, so nothing closed and
  // nothing was saved.
  return (
    `Refusing to stop the editor: ${dirty.length} unsaved package${dirty.length === 1 ? " is" : "s are"} ` +
    `still dirty and stopping would lose ${dirty.length === 1 ? "it" : "them"}. Unsaved: ${dirty.join(", ")}. ` +
    "The editor was asked to quit and refused for these, so nothing was closed and nothing was saved. " +
    "Save them with editor(action='save_dirty') and re-call this, save the ones you want with level(save) or " +
    "asset(save) first, or close the editor yourself and answer its save prompt by hand."
  );
}

/**
 * Stop the editor by asking it to quit ITSELF through the bridge. ue-mcp NEVER
 * lint-prose-allow: no-kill  this comment states what the code refuses to do
 * issues an OS kill: `taskkill /IM UnrealEditor.exe` matches by image name and
 * would also close the user's other editors (e.g. their real project).
 * Success is confirmed by the project's own bridge port going quiet, so it is
 * specific to this editor even when others are open.
 *
 * IT NEVER PRESSES A BUTTON AND IT NEVER DISCARDS. Two questions are asked
 * before anything is sent: is a modal dialog blocking the editor, and is any
 * package unsaved. Either one refuses, in under a second, with the whole
 * question in the report - the dialog's full text and every button paired with
 * the exact call that presses it, or every dirty package by name. The quit is
 * not sent in that case, so no save prompt is raised, nothing hangs, and
 * nothing is lost.
 *
 * There is deliberately no flag that discards real content. discardTransient
 * clears only packages nobody can save (the transient package and /Engine maps,
 * as editor(discard_dirty) judges them); anything else still reaches the
 * editor's own save prompt.
 *
 * What happens to a blocking dialog is the caller's choice, through the dialog
 * handling mode (resolveDialogMode in dialog-mode.ts):
 *
 *   interactive - the dialog is put to the person over MCP elicitation, with
 *                 its own buttons as the choices, and only the button THEY pick
 *                 is pressed. The default when the client advertised
 *                 elicitation.
 *   auto        - the dialog is handed back whole, every button paired with the
 *                 exact call that presses it, and the agent decides. The server
 *                 presses nothing.
 *   defer       - nothing is pressed and nothing is elicited. The dialog is
 *                 quoted and the user is told to answer it in the editor. The
 *                 default when the client did not advertise elicitation.
 *
 * The port comes from what this project published and nowhere else, and the
 * process behind it is checked before the quit goes out (#819).
 */
/**
 * Editors of this project still running after one was stopped (#1072).
 *
 * A record and a live process must agree: a record outlives a crash, and a
 * running editor may have published none. `stoppedPid` is excluded because its
 * record may not be deleted yet.
 *
 * `listEditors` is injected so the filtering is testable without real pids.
 */
export async function findRemainingInstances(
  projectDir: string | undefined,
  projectPath: string | null | undefined,
  stoppedPid: number | null,
  listEditors: (p?: string | null) => Promise<Array<{ pid: number }>> = findProjectEditors,
): Promise<Array<{ pid: number; port: number }>> {
  if (!projectDir) return [];
  let live: Array<{ pid: number }>;
  try {
    live = await listEditors(projectPath);
  } catch {
    // Best effort: this must never turn a successful stop into an error.
    return [];
  }
  const livePids = new Set(live.map((p) => p.pid));
  return readBridgeInstanceRecords(projectDir)
    .filter((r) => r.state !== "bind-failed")
    .filter((r) => r.pid !== stoppedPid)
    .filter((r) => livePids.has(r.pid))
    .map((r) => ({ pid: r.pid, port: r.port }));
}

/** Polls allowed for a quitting editor's process to exit after its bridge closes. */
const EXIT_POLLS = 60;

/**
 * Wait for an editor's process to leave the process table (#1179).
 *
 * The bridge port closes early in shutdown, and the process then unloads
 * modules for seconds more while still holding the project, so a launch in
 * that window finds an editor on its way out. False if it outlived the polls.
 */
async function waitForEditorExit(
  projectPath: string | null | undefined,
  pid: number,
  pollMs: number,
  polls = EXIT_POLLS,
): Promise<boolean> {
  for (let i = 0; i < polls; i++) {
    const live = await findProjectEditors(projectPath).catch(() => null);
    if (live && !live.some((p) => p.pid === pid)) return true;
    await new Promise((resolve) => setTimeout(resolve, pollMs));
  }
  return false;
}

export interface StopEditorOptions {
  /** The live bridge session, which outranks the lockfile when it names this project's editor. */
  connected?: ConnectedEditor | null;

  /**
   * Before the quit, clear the dirty flag on packages nobody can save (the
   * transient package, /Engine maps such as the /Engine/Maps/Entry startup
   * map) through editor(discard_dirty). Real content stays dirty and the
   * editor's save prompt still asks about it.
   */
  discardTransient?: boolean;

  /**
   * How long each poll of the confirm wait sleeps, in milliseconds.
   *
   * Internal, defaulted to a second, and not reachable from the tool schema:
   * it exists so the waiting paths (the 20 polls for the port to close, and
   * the 10 after a dialog was answered) can be exercised by a test in
   * milliseconds instead of half a minute. Production passes nothing.
   */
  confirmPollMs?: number;

  /** Seams for the crash reporter cleanup, for tests. Production passes nothing. */
  crashReporters?: Partial<CrashReporterDeps>;
}

/** The stop's result with what discardTransient cleared folded in. */
function withDiscardReport(result: StopEditorResult, report: DiscardTransientReport): StopEditorResult {
  const cleared = report.cleared.length === 0
    ? " discardTransient found no transient or engine-map package to clear."
    : ` Before the quit, discardTransient cleared the dirty flag on ${report.cleared.length} package${
        report.cleared.length === 1 ? "" : "s"} nobody can save: ${report.cleared.join(", ")}.`;
  return {
    ...result,
    message: `${result.message}${cleared}${report.note ? ` ${report.note}` : ""}`,
    discarded: report,
  };
}

export async function stopEditor(projectDir?: string, opts: StopEditorOptions = {}): Promise<StopEditorResult> {
  const discard: { report?: DiscardTransientReport } = {};
  const result = await stopOwnedEditor(projectDir, opts, discard);
  return discard.report ? withDiscardReport(result, discard.report) : result;
}

async function stopOwnedEditor(
  projectDir: string | undefined,
  opts: StopEditorOptions,
  discard: { report?: DiscardTransientReport },
): Promise<StopEditorResult> {
  const projectPath = projectDir ? findUProject(projectDir) : null;
  const confirmPollMs = opts.confirmPollMs ?? 1000;
  // Resolved once, up front, so every dialog this stop can run into is handled
  // by the same mode and reports the same reason for it.
  // Whether the user can be shown a form is a property of the CONNECTED
  // client, not of whether a gate function was handed over. See
  // clientAdvertisesElicitation.
  const ownership = await resolveOwnedEditor(projectDir, projectPath, opts.connected);
  if (!ownership.owned) {
    // No editor was closed, so the verdict is false on every branch here. What
    // varies is the reason, and `alreadyStopped` is the one reason a caller
    // routinely wants to treat differently: there was nothing to close, as
    // opposed to no project loaded, a running editor that published no port,
    // or an unreachable bridge. Carried as a field so the distinction survives
    // without anybody parsing the sentence, and so a flow step that expects it
    // can absorb it with `ignore_failure: true` instead of this call pretending
    // it quit something.
    const refusal: StopEditorResult = {
      success: false,
      ...(ownership.alreadyStopped ? { alreadyStopped: true } : {}),
      message: ownership.message,
      ...(ownership.state ? { state: ownership.state } : {}),
    };
    // Nothing of this project is running, which is exactly when a crash
    // reporter left over from a crash is still holding its binaries.
    return ownership.alreadyStopped
      ? withCrashReporterCleanup(refusal, projectDir, opts.crashReporters)
      : refusal;
  }

  const port = ownership.port;
  const host = bridgeHost(projectDir);
  const bridgeUp = await isBridgeAvailable(host, port);
  if (!bridgeUp && (await findProjectEditors(projectPath)).length === 0) {
    // Same reason, one branch later: a published port with no listener and no
    // editor process holding the project means the editor this call would have
    // stopped is already gone, so nothing was quit and the marker says why.
    return withCrashReporterCleanup(
      { success: false, alreadyStopped: true, message: "Editor is not running" },
      projectDir,
      opts.crashReporters,
    );
  }
  if (!bridgeUp && readLogState(projectPath).exiting) {
    // Already on its way out (a quit asked earlier, a Save Content prompt just
    // answered): its bridge is gone, but the process is shutting down by itself.
    // Waiting for it is the stop; calling it unreachable sent the caller to
    // close a window that was already closing (#1384).
    for (let i = 0; i < 30; i++) {
      if ((await findProjectEditors(projectPath)).length === 0) {
        return withCrashReporterCleanup(
          { success: true, message: "The editor was already exiting, and has exited." },
          projectDir,
          opts.crashReporters,
        );
      }
      await new Promise((resolve) => setTimeout(resolve, confirmPollMs));
    }
  }
  if (!bridgeUp) {
    // "Unreachable" is where the user is left guessing, so say what the engine
    // is actually doing: a modal dialog waiting on an answer, a slow task at
    // 60%, or a game thread that stopped ticking are all visible from outside.
    //
    // The mode does not decide anything here: respond_to_dialog travels over
    // the bridge, and the bridge is what is unreachable, so a dialog seen from
    // outside is reported and pressed by nobody under every mode.
    const state = await readEngineState(projectPath, { probeWindows: true });
    return {
      success: false,
      message: `Editor is running but its bridge is unreachable, so it cannot be asked to quit cleanly.${blockedStopDetail(state)} Close it in the editor window. ${NEVER_KILLS}`,
      state,
    };
  }

  // No dialog handling and no dialog state. The gate refuses this action while a
  // modal is up, and reports a prompt the quit raises on the next call.
  // The quit goes out, and the EDITOR decides what to do about unsaved work.
  //
  // This used to pass requireClean, which makes the handler refuse and name
  // every dirty package WITHOUT scheduling a close. Nothing was ever asked to
  // quit, so Unreal never raised its own save prompt, and the server invented a
  // refusal in its place - one whose remedy line told the caller to run
  // editor(save_dirty), which writes the user's unsaved work with nobody asked.
  // A question the person could have answered was replaced by an agent saving
  // on their behalf.
  //
  // The editor's own Save Content prompt IS that question, carrying the three
  // real answers, and this repo already puts a modal to the person and presses
  // only the button they pick. So the quit goes out, Unreal raises its prompt,
  // the guard catches it, and the person answers Save Selected, Don't Save or
  // Cancel. Nothing here saves anything and nothing here presses a button
  // nobody chose.
  // The process the quit is aimed at, so the stop can wait for it to exit. An
  // older plugin's lockfile carries no pid; then only a lone editor is certain.
  let exitPid = ownership.pid;
  if (exitPid === null) {
    const candidates = await findProjectEditors(projectPath).catch(() => []);
    if (candidates.length === 1) exitPid = candidates[0].pid;
  }

  // Only packages nobody can save, and only when asked: real content still
  // reaches the editor's own save prompt below.
  if (opts.discardTransient) discard.report = await discardTransientPackages(port, host);

  const shutdown = await requestNativeShutdown(port, host, false);
  const dirty = collectPackageNames(shutdown.result, SHUTDOWN_DIRTY_KEYS);

  if (shutdown.refused) {
    if (dirty.length > 0) {
      return {
        success: false,
        refusedReason: "unsaved-work",
        dirtyPackages: dirty,
        message: unsavedWorkRefusal(dirty),
      };
    }
    const why = typeof shutdown.result?.error === "string" ? shutdown.result.error : "it gave no reason";
    return {
      success: false,
      message:
        `The editor refused to schedule its own shutdown: ${why}. Nothing was asked to quit. ` +
        NEVER_KILLS,
    };
  }

  if (!bridgeReplyAccepted(shutdown)) {
    // No native handler (an older plugin build), or no answer at all. Ask the
    // dirty question separately before falling back to the Python quit. A
    // question that cannot be answered is not an answer of "clean": it refuses
    // too, and says so.
    const fallbackDirty = await readDirtyPackages(port, host);
    if (fallbackDirty === null) {
      const cause = shutdown.answered
        ? "This editor's plugin build answers neither request_editor_shutdown nor list_dirty_packages"
        : "The editor's bridge stopped answering while it was being asked what is unsaved";
      return {
        success: false,
        refusedReason: "unknown-dirty-state",
        message:
          `${cause}, so whether anything is unsaved cannot be established and stopping would risk losing it. ` +
          "Nothing was asked to quit. Save with editor(action='save_dirty'), or close the editor yourself and " +
          "answer whatever it asks.",
      };
    }
    if (fallbackDirty.length > 0) {
      return {
        success: false,
        refusedReason: "unsaved-work",
        dirtyPackages: fallbackDirty,
        message: unsavedWorkRefusal(fallbackDirty),
      };
    }

    if (!(await requestPythonSelfQuit(port, host))) {
      return {
        success: false,
        message: `Could not deliver a quit request to the editor bridge. Close it in the editor window. ${NEVER_KILLS}`,
      };
    }
  }

  // Confirm via the project's own bridge port closing - specific to this editor.
  //
  // Polls the socket and nothing else.
  for (let i = 0; i < 20; i++) {
    await new Promise((resolve) => setTimeout(resolve, confirmPollMs));
    if (!(await isBridgeAvailable(host, port))) {
      if (exitPid !== null && !(await waitForEditorExit(projectPath, exitPid, confirmPollMs))) {
        const exitState = await readEngineState(projectPath, { probeWindows: false });
        return {
          success: false,
          message:
            `The editor closed its bridge but its process (pid ${exitPid}) is still running after ${EXIT_POLLS} ` +
            `more polls, so it is not safe to build or relaunch yet. ${exitState.summary} ${NEVER_KILLS}`,
          state: exitState,
        };
      }
      // The stop aims at one editor; say so when it was not the only one.
      const remaining = await findRemainingInstances(projectDir, projectPath, ownership.pid ?? null);
      const remainingNote = remaining.length === 0
        ? ""
        : ` ${remaining.length} other editor${remaining.length === 1 ? "" : "s"} of this project ${
            remaining.length === 1 ? "is" : "are"} still running (${
            remaining.map((r) => `pid ${r.pid} on port ${r.port}`).join(", ")
          }). This call closed one editor, the one ${
            ownership.source === "connected-session" ? "the bridge session was connected to" : "this project's lockfile named"
          }. Stop ${
            remaining.length === 1 ? "it" : "them"} by targeting ${
            remaining.length === 1 ? "its" : "their"} own editor session.`;
      return withCrashReporterCleanup({
        success: true,
        message:
          `Editor quit itself via the bridge (project ${projectPath ?? "unknown"}, pid ${exitPid ?? "unknown"}).` +
          (ownership.healed ? ` ${ownership.healed}` : "") +
          remainingNote,
        stopped: { project: projectPath, pid: exitPid },
        ...(remaining.length > 0 ? { remainingInstances: remaining } : {}),
        // Reported whenever a dialog was in the way, including when answering
        // it is what let the stop through, so the caller can always see which
        // mode applied and why.
      }, projectDir, opts.crashReporters);
    }
  }

  // Still up after the full wait. readEngineState reads the published status
  // file to say why, which is not a bridge call and not a dialog probe.
  const blockedState = await readEngineState(projectPath, { probeWindows: false });
  return {
    success: false,
    message:
      "Asked the editor to quit but its bridge is still up after 20s."
      + blockedStopDetail(blockedState)
      + " " + NEVER_KILLS,
    state: blockedState,
  };
}

export async function restartEditor(
  project: ProjectContext,
  bridge?: { connect: (timeoutMs?: number) => Promise<void> } & ConnectedEditorSource,
  openDisplay?: (title: string) => ProgressDisplay,
  opts: { window?: EditorWindowMode; ide?: EditorIdeMode; extraArgs?: string } = {},
): Promise<RestartEditorResult> {
  // Same rule as start and stop: without a loaded project there is no editor
  // this is about, and the machine-wide answer is somebody else's editor (#819).
  if (!project.projectPath) {
    return { success: false, message: "No project loaded. Use project(action='set_project') first." };
  }

  // A stop and then a start. No dialog behaviour of its own; the gate refuses
  // both halves while a modal is up.
  const stopResult = await stopEditor(project.projectDir ?? undefined, { connected: connectedEditorOf(bridge) });
  // Whether the stop mattered is a question about THIS project's editor: a
  // failed stop with nothing of ours left running just means it was already
  // down, and another project's editor being up says nothing either way.
  if (!stopResult.success && (await findInteractiveEditors(project.projectPath)).length > 0) {
    return { success: false, message: `Failed to stop editor: ${stopResult.message}` };
  }

  const startResult = await startEditor(project, undefined, undefined, {
    openDisplay,
    window: opts.window,
    ide: opts.ide,
    extraArgs: opts.extraArgs,
  });
  const stopped = stopResult.stopped ? { stopped: stopResult.stopped } : {};
  if (!startResult.success) {
    return { ...startResult, ...stopped };
  }

  // Reconnect the bridge if provided
  if (bridge) {
    try {
      await bridge.connect(5000);
    } catch {
      // Bridge reconnect timer will handle it
    }
  }

  return { ...startResult, ...stopped };
}
