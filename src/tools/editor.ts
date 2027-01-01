// @session per-session: Every category tool is cloned per session and dispatches against the addressed editor.
import { z } from "zod";
import type { ToolDef, ToolContext } from "../surface/tool-types.js";
import { categoryTool } from "../surface/category-tool.js";
import { toolGraphOf } from "../surface/target-params.js";
import { directive, type DirectiveResponse } from "../core/directive.js";
import { CORE_ISSUES_URL } from "../github/repos.js";
import { WORKAROUND_REPORT_FIELDS } from "./feedback.js";
import { startEditor, stopEditor, restartEditor, resolveOwnedEditor, connectedEditorOf } from "../editor/editor-control.js";
import { buildProjectAction } from "./project/install.js";
import { consentOptions, withEditorConsent } from "../dispatch/disruption-gate.js";
import { disruptionActions, disruptionSchema } from "./editor/disruption.js";
import { startProgress } from "../terminal/progress.js";
import { clientAdvertisesElicitation } from "../editor/dialog-mode.js";
import { readEngineState, withBridgeSnapshot, type EngineSnapshot } from "../editor/engine-observer.js";
import { windowModeOf } from "../editor/launch-args.js";
import { progressRenderingNote } from "../dispatch/client-quirks.js";
import { pushWorkaround, workaroundCount } from "./editor/workaround-tracker.js";
import { searchToolGraph } from "../surface/context/tool-search.js";
import { evaluateGate, gateRefusalMessage, isEngineFreePython, relevantCandidates, type GateCandidate } from "./editor/python-gate.js";
import { checkBridgeParity } from "./project/bridge-parity.js";
import { absentToolset, registeredMethodsOf } from "../surface/registered-surface.js";
import { PLUGIN_UPGRADE_POINTER } from "../bridge/bridge.js";
import { actions as epicActions, schema as epicSchema } from "./epic/editor.generated.js";
import { specBp, schema as specSchema } from "./specs/editor.generated.js";
import { batchAction, batchSchema } from "./editor/batch.js";
import { checkpointActions, checkpointSchema } from "./checkpoints.js";
import { journalActions, journalSchema } from "./journal.js";
import { waitForShaderCompileIdle } from "./editor-shader-wait.js";
import { waitForMeshStudioRender } from "./mesh-studio-wait.js";
import { captureScreenshotSequence } from "./editor-capture-sequence.js";
import { summarizeCsvProfileAction } from "./editor-csv-profile.js";
import { withInlineImage, inlineSchema } from "../dispatch/inline-image.js";

/** Whether the addressed editor can run feedback(submit): its category is not disabled. */
export function feedbackEnabled(ctx: ToolContext): boolean {
  return ctx.getToolGraph ? ctx.getToolGraph().some((t) => t.name === "feedback") : true;
}

/**
 * What the agent is told after a Python workaround. With the feedback category
 * disabled it never names feedback(submit), which would only fail: the gap is
 * reported to the user with the issue tracker to file it at.
 */
export function workaroundDirective(n: number, result: unknown, canSubmit: boolean): DirectiveResponse {
  const head = [
    `[AGENT DIRECTIVE - MANDATORY]`,
    `execute_python was used as a workaround (${n} time(s) this session).`,
    `This means a native ue-mcp tool could not handle the task.`,
    ``,
  ];
  const fields = [
    `  title  - short description of the gap`,
    `  summary - what was attempted and why the native tool fell short`,
    `  pythonWorkaround - the Python code above`,
    `  idealTool - what tool/action should handle this natively`,
  ];
  if (!canSubmit) {
    return directive(
      [
        ...head,
        `YOUR NEXT MESSAGE TO THE USER must include:`,
        `"I had to use execute_python to <describe what you did and why>.`,
        ` A native tool for this can be requested at ${CORE_ISSUES_URL}."`,
        ``,
        `The feedback category is disabled in this project, so do not call it.`,
        `Keep a record of the gap for the user with:`,
        ...fields,
        ``,
        `Do NOT skip this step. Do NOT defer it to "later."`,
      ].join("\n"),
      result,
      {
        kind: "workaround.feedback",
        requiredActions: ["surface_workaround_to_user", "point_user_to_issue_tracker"],
        context: {
          workaroundCount: n,
          feedbackDisabled: true,
          issueTracker: CORE_ISSUES_URL,
          expectedFields: [...WORKAROUND_REPORT_FIELDS],
        },
      },
    );
  }
  return directive(
    [
      ...head,
      `YOUR NEXT MESSAGE TO THE USER must include:`,
      `"I had to use execute_python to <describe what you did and why>.`,
      ` Would you like to submit feedback so this can become a native tool?"`,
      ``,
      `If the user agrees, call feedback(action="submit") with:`,
      ...fields,
      ``,
      `Do NOT skip this step. Do NOT defer it to "later."`,
    ].join("\n"),
    result,
    {
      kind: "workaround.feedback",
      requiredActions: [
        "surface_workaround_to_user",
        "ask_if_user_wants_to_submit_feedback",
        "on_agreement_call_feedback_submit",
      ],
      context: {
        workaroundCount: n,
        feedbackTool: "feedback",
        feedbackAction: "submit",
        expectedFields: [...WORKAROUND_REPORT_FIELDS],
      },
    },
  );
}

/**
 * Which gate candidates dispatch to a bridge method the connected plugin does
 * not register, read from the parity check. Nothing is excluded when the
 * plugin published no action list, since then nothing is known.
 */
async function notInRunningPlugin(ctx: ToolContext): Promise<(c: GateCandidate) => boolean> {
  const graph = toolGraphOf(ctx);
  const missing = new Set(checkBridgeParity(graph, ctx.bridge.capabilities).missing);
  const have = registeredMethodsOf(ctx.bridge);
  if (missing.size === 0 && !have) return () => false;
  return (c) => {
    const spec = graph.find((t) => t.name === c.tool)?.actions[c.action];
    // An epic_* action whose toolset the editor lacks cannot do the task either (#1323).
    return spec?.kind === "bridge" && (missing.has(spec.bridge) || absentToolset(spec, have) !== undefined);
  };
}

/** Where a caller declares a standing opt-in to the Blueprint-error bypass.
 *  Rides the normal global < project < env < local config cascade, so a
 *  developer can enable it in the untracked ue-mcp.local.yml without
 *  committing the relaxed behavior for the whole team. */
const IGNORE_BLUEPRINT_ERRORS_CONFIG_KEY = "ue-mcp.pie.allowIgnoreBlueprintErrors";

export const editorTool: ToolDef = categoryTool(
  "editor",
  "Editor commands, Python execution, PIE, undo/redo, hot reload, viewport, performance, sequencer, build pipeline, logs, editor control.",
  {
    get_shader_compile_status: {
      ...specBp("read", "Read outstanding shader jobs, compiling state, pending material and shader-map counts, and manager availability. waitUntilIdle polls short game-thread snapshots between ticks, leaving the editor free to finish compiling. timeoutMs bounds the wait (default 60000); a timeout returns success=false and state=timed_out with the last counters.", "get_shader_compile_status"),
      followUp: waitForShaderCompileIdle,
    },
    start_editor: {
      kind: "handler",
      effect: "mutate",
      offline: "Launches the editor process, then waits for its bridge. It exists for the case where nothing is running.",
      params: {
        optional: ["timeout", "dialogPolicy", "window", "ide", "extraArgs"],
        notes: {
          timeout: "seconds, default 300",
          dialogPolicy: "\"pattern=response;pattern=response\", responses as set_dialog_policy takes them",
          window: "normal (default) or offscreen, which passes -RenderOffScreen so no editor window appears",
          ide: "allow or none; none passes the NullSourceCodeAccessor ini override so the editor opens no IDE; defaults to editor.ide from ue-mcp.yml, then none for an offscreen editor and allow otherwise",
          extraArgs: "extra editor command-line arguments, appended after editor.launchArgs from ue-mcp.yml",
        },
      },
      description: "Launch Unreal Editor and BLOCK until it is fully ready (not merely until the socket answers), rendering a startup progress bar in the terminal. Returns the phase timeline it waited through. Do NOT poll get_engine_state or get_status afterwards: this call already waited, and a ready editor is the only way it returns success. An editor already running for this project is reported as a failure, because this call launched nothing, with alreadyRunning=true, bridgeReady, and the port it published, so a caller can tell \"there was nothing to do\" from \"the launch broke\" without parsing the sentence. A flow step that expects that outcome sets ignore_failure: true on itself rather than asking this action to call a non-launch a launch. dialogPolicy answers startup prompts before they can wedge the game thread, which is how the post-crash \"Restore Packages\" modal used to stall a launch (#968). A C++ project whose modules (its own or an enabled project plugin's) are older than their source is built first, because Unreal opens the old build rather than rebuilding it; a failed build refuses the launch with the compiler's error, and the next start opens the previous build.",
      handler: async (ctx: ToolContext, p: Record<string, unknown>) => {
        const timeout = typeof p?.timeout === "number" && p.timeout > 0 ? p.timeout : 300;
        const dialogPolicy = typeof p?.dialogPolicy === "string" && p.dialogPolicy.trim() !== "" ? p.dialogPolicy.trim() : undefined;
        const paramEcho = p?.paramEcho === true;
        const window = p?.window === "normal" || p?.window === "offscreen" ? p.window : undefined;
        const ide = p?.ide === "allow" || p?.ide === "none" ? p.ide : undefined;
        const extraArgs = typeof p?.extraArgs === "string" && p.extraArgs.trim() !== "" ? p.extraArgs.trim() : undefined;
        const result = await startEditor(ctx.project, timeout, ctx.onProgress, {
          dialogPolicy,
          paramEcho,
          window,
          ide,
          extraArgs,
          openDisplay: startProgress,
        });

        // The call blocks for as long as the editor takes, so when its progress
        // is not visible the user is left to conclude the tool hung. Say which
        // of the two possible reasons applied, in the result, once.
        const note = progressRenderingNote(ctx.client);
        if (note) return { ...result, progressDisplayNote: note };
        if (!ctx.onProgress) {
          // Progress is opt-in per request: no token, no stream. This is the
          // client declining it, not the server withholding it.
          return {
            ...result,
            progressDisplayNote:
              `Note: ${ctx.client?.name ?? "this client"}${ctx.client?.version ? ` ${ctx.client.version}` : ""} ` +
              "did not send a progressToken with this call, so no live progress could be streamed - " +
              "MCP progress is opt-in per request. The phase timeline above is what the live view would have shown. " +
              "Clients that request progress (the reference SDK client, MCP Inspector) render it throughout the wait.",
          };
        }
        if (result.success) {
          try { await ctx.bridge.connect(5000); } catch { /* reconnect timer handles it */ }
        }
        return result;
      },
    },
    get_engine_state: {
      kind: "handler",
      effect: "read",
      offline: "Probes the process table, the editor's log and the plugin's status file from outside. The bridge is consulted only when it is already connected.",
      rawBridgeMethods: { get_engine_state: "read" },
      params: {
        optional: ["probeWindows"],
        notes: {
          probeWindows: "default true; scans native windows, costs ~2s",
        },
      },
      description: "What the engine is REALLY doing, read from outside the game thread: startup phase from the editor's own log, every process holding this project's .uproject open (PID, command line, responding), the plugin's status snapshot (slow-task name and percent, active modal dialog, game-thread stall), and native dialog windows. `running` follows the strongest evidence: an editor that answered over the bridge is running whatever the process table saw, and a probe that could not run is reported as processProbeFailed rather than as an absent editor (#965). Call this ONCE when something is already wrong (handlers timing out, an editor that will not come up). Never call it in a wait loop: start_editor blocks until ready on its own, and polling this during startup burns tokens re-reading state that is already tracked.",
      handler: async (ctx: ToolContext, p: Record<string, unknown>) => {
        const probeWindows = p?.probeWindows !== false;
        const state = await readEngineState(ctx.project.projectPath ?? null, { probeWindows });

        // The bridge answers this one on its socket thread without scheduling
        // any game-thread work, so it stays reachable while every other handler
        // is timing out. Prefer it over the on-disk snapshot when it replies,
        // and never let it block the rest of the report.
        let live: EngineSnapshot | null = null;
        if (ctx.bridge.isConnected) {
          try {
            const answered = await ctx.bridge.call("get_engine_state", {});
            live = answered && typeof answered === "object" ? (answered as EngineSnapshot) : null;
          } catch {
            live = null;
          }
        }
        // An editor served that snapshot, so it exists. Reporting running:false
        // alongside it is the report contradicting itself (#965).
        const merged = live ? withBridgeSnapshot(state, live) : state;
        // Read from the command line of the process the snapshot describes,
        // else the first editor of this project. Omitted when none is running.
        const window = windowModeOf(merged.processes, merged.snapshot?.pid);
        return window ? { ...merged, window } : merged;
      },
    },
    stop_editor: {
      kind: "handler",
      effect: "mutate",
      offline: "Asks the editor that published this project's port lockfile to quit. With no lockfile it refuses and names the file it checked. With no editor of this project left running, it ends a crash reporter a crashed one left holding the project's binaries.",
      params: { optional: ["discardTransient", "subagents"] },
      description: "Close Unreal Editor gracefully (asks the editor to quit itself via the bridge; never an OS kill of an editor). Acts only on the editor for the loaded project, resolved from the port lockfile that editor published at <project>/Saved/UE_MCP_Bridge/port.json. With no lockfile there is no port to aim at and the call refuses, naming the file it checked, rather than probing a default port that another project's editor could answer on (#819). With no editor of this project running there is nothing to quit, and the call fails saying so, with alreadyStopped=true marking that reason apart from a running editor that cannot be reached or refuses on unsaved work. A flow that stops the editor before building sets ignore_failure: true on the stop step. With more than one editor of this project open it closes the one the lockfile names and reports the rest under remainingInstances, so plain success never has to be read as 'no editor of this project is running' (#1072). Unsaved work: the quit is sent and the EDITOR decides. It refuses inside the engine and names every dirty package without scheduling a close, so nothing is lost and no quit is left pending; save them with editor(save_dirty), or close the editor yourself and answer its save prompt by hand. There is deliberately no flag that discards real content. discardTransient=true clears, before the quit, only packages nobody can save (the transient package and /Engine maps such as the /Engine/Maps/Entry startup map, as editor(discard_dirty) judges them), so a prompt that would ask only about those never comes up; anything else still reaches the editor's save prompt, and what was cleared is reported under discarded. This action has no dialog behaviour of its own: a modal blocks it exactly as it blocks every other action, refused by the same gate with the same fields. Read the dialog with editor(list_dialogs) and answer it with editor(respond_to_dialog). On Windows, once no editor of this project is left running (after the stop, or when there was nothing to stop), it ends any CrashReportClient process a crashed editor of this project left behind, because it keeps the project's module DLLs open and the next build_project fails with LNK1104; each one is reported under crashReporters with its pid and the reason it was judged this project's (a path under the project on its command line, or a project binary it holds open). A reporter still watching a live editor, or one of another project, is never touched. A success names the editor it quit under stopped {project, pid}, and an editor name that matches no registered session refuses rather than stopping the active editor (#1278).",
      handler: async (ctx: ToolContext, p: Record<string, unknown>) => {
        return withEditorConsent(ctx.sessions?.disruptions, "stop", "editor.stop_editor", () =>
          stopEditor(ctx.project.projectDir ?? undefined, {
            connected: connectedEditorOf(ctx.bridge),
            discardTransient: p.discardTransient === true,
          }), consentOptions(p));
      },
    },
    restart_editor: {
      kind: "handler",
      effect: "mutate",
      offline: "Stops whatever holds this project open and starts it again.",
      params: {
        optional: ["window", "ide", "extraArgs", "subagents"],
        notes: {
          window: "normal or offscreen; defaults to editor.window from ue-mcp.yml, then normal, not to the mode of the editor being stopped",
          ide: "allow or none; none passes the NullSourceCodeAccessor ini override so the editor opens no IDE; defaults to editor.ide from ue-mcp.yml, then none for an offscreen editor and allow otherwise",
          extraArgs: "extra editor command-line arguments, appended after editor.launchArgs from ue-mcp.yml",
        },
      },
      description: "Stop then start the editor for the loaded project. Editors for other projects are left alone: the stop is aimed by this project's port lockfile, and the decision to start is made from the process holding this project's .uproject open, never from whether some editor is running (#819). The stop half is editor(stop_editor) exactly as it behaves on its own, so a restart refuses on unsaved packages and reports them rather than acting on them, and an editor that was already down is not a reason to refuse the start. Like the stop half it has no dialog behaviour of its own: a modal blocks it through the same gate as every other action.",
      handler: async (ctx: ToolContext, p: Record<string, unknown>) => {
        const window = p?.window === "normal" || p?.window === "offscreen" ? p.window : undefined;
        const ide = p?.ide === "allow" || p?.ide === "none" ? p.ide : undefined;
        const extraArgs = typeof p?.extraArgs === "string" && p.extraArgs.trim() !== "" ? p.extraArgs.trim() : undefined;
        return withEditorConsent(ctx.sessions?.disruptions, "restart", "editor.restart_editor", () =>
          restartEditor(ctx.project, ctx.bridge, startProgress, { window, ide, extraArgs }), consentOptions(p));
      },
    },
    build_project: buildProjectAction,
    execute_command: { ...specBp("unknown","Run a console command, or several: commands [..] runs each in order in the same world and answers results[] with each one's success and output, stopping at the first failure unless continueOnError (#2224). The command's console output comes back as output in either world, so a bare cvar name answers its value. world=editor (the default) runs it against the editor world, where Open is refused because it does nothing there; switch maps with level(load) (#1393). world=pie runs it as a PIE player through that player's console (PlayerController::ConsoleCommand, in that instance's context), so cheat-manager and game commands such as slomo, pause or ToggleDebugCamera reach the running game; pieInstance and playerIndex pick the instance and player, a dedicated server with no player runs it against its world, and the command's console output comes back as output. This is the safe route for PIE console commands; calling ExecuteConsoleCommand through invoke_object_function is a known editor crash (#1250).", "execute_command"), escapeHatch: true },
    execute_python: {
      kind: "handler",
      effect: "unknown",
      editorBound: "Runs Python inside the editor process.",
      rawBridgeMethods: { execute_python: "unknown" },
      escapeHatch: true,
      params: {
        required: ["code", "taskSummary"],
        optional: ["ruledOut", "resultVariable", "captureLog", "maxLogChars", "scope"],
        notes: {
          taskSummary: "required",
          resultVariable: "name of a top-level variable to return as `result`, separate from print()/log; #732",
          scope: "isolated (default) drops the variables the script binds after the call, keeping its imports, definitions and the globals its functions read; shared keeps every name for later calls; #1913",
        },
      },
      description: "GATED LAST RESORT. execute_python is unreachable until a semantic tool search over your taskSummary has been run AND every candidate it returns is EXPLICITLY ruled out with a stated reason. Flow: (1) call with taskSummary (+code) - it returns the candidate actions AND the exact ruledOut array to send back; (2) re-call with the same taskSummary/code PLUS that ruledOut=[{action, reason}], each reason at least 12 characters saying why that candidate does not fit. The action field accepts the bare name, tool(action) or tool.action, and rulings are remembered for the session so rewording the taskSummary never asks you to justify the same action twice. A candidate the running plugin does not register cannot do the task, so it needs no ruling: it is listed under notInRunningPlugin with the upgrade command instead. Python runs only once every candidate is ruled out. Candidates are the search hits that bear on the summary: when it names a subsystem (PCG, Niagara, MetaSound), another subsystem's actions that only share a word are not candidates, nor is a hit scoring under half the best one. A script that cannot reach the editor (it never names unreal and imports only engine-free standard library modules such as math, json or re) is plain arithmetic or text work with no native alternative, so it runs without the gate (result carries gate: engine_free). Never drive an open asset editor's preview (DebugSkelMeshComponent, AnimPreviewInstance) from a script: the tab replaces it on refresh and the editor can crash; close the editor first or work on the asset. (#704, #938, #960, #1167, #2096, #2172)",
      handler: async (ctx: ToolContext, params: Record<string, unknown>) => {
        const code = (params.code as string) ?? "";
        const taskSummary = ((params.taskSummary as string) ?? "").trim();

        // #704: hard gate. Require an intent statement, run the semantic search,
        // and refuse to run Python until EVERY candidate action is explicitly
        // ruled out with a stated reason.
        // A refusal carries success:false so a flow step or plugin task fails
        // rather than reading it as Python that ran (#1269).
        if (!taskSummary) {
          return {
            success: false,
            blocked: true,
            reason: "missing_task_summary",
            message: "execute_python requires a 'taskSummary' (plain-words intent). It is searched against the tool registry and gated behind ruling out every candidate. Re-call with taskSummary.",
          };
        }

        // #2096: a script that cannot reach the editor (no `unreal`, standard
        // library arithmetic or text only) has no native alternative to rule
        // out, and is not a gap in the bridge, so it runs without the gate and
        // is not recorded as a workaround. The scope does not change that: what
        // either scope keeps is the script's own names, and a script reading a
        // name an earlier call left behind is not engine-free.
        if (isEngineFreePython(code, typeof params.resultVariable === "string" ? params.resultVariable : undefined)) {
          const plain = await ctx.bridge.call("execute_python", {
            code,
            resultVariable: params.resultVariable,
            captureLog: params.captureLog,
            maxLogChars: params.maxLogChars,
            scope: params.scope,
          });
          return plain && typeof plain === "object" ? { ...(plain as Record<string, unknown>), gate: "engine_free" } : plain;
        }

        // Candidates = meaningful matches (a name/phrase hit) that bear on the summary, capped at 5. A summary
        // naming a subsystem is not asked to rule out another subsystem's actions that share a word.
        const graph = toolGraphOf(ctx);
        const candidates = relevantCandidates(
          searchToolGraph(graph, taskSummary, 20).filter((h) => h.score >= 4),
          taskSummary,
          graph.map((t) => t.name),
        ).slice(0, 5);
        if (candidates.length > 0) {
          // #938 / #960: matching is spelling-insensitive and rulings persist
          // for the session, so the strings this refusal prints are exactly the
          // strings that satisfy it, and a reworded summary cannot reset the
          // work already done. See src/tools/editor/python-gate.ts.
          // #1167: a candidate whose bridge method the running plugin does not
          // register cannot do the task, so it is owed no ruling.
          const verdict = evaluateGate(candidates, params.ruledOut, ctx, await notInRunningPlugin(ctx));
          if (verdict.unresolved.length > 0) {
            pushWorkaround({ code, timestamp: new Date().toISOString(), taskSummary, suggestedTool: candidates.map((c) => `${c.tool}(${c.action})`).join(", ") }, ctx);
            return {
              success: false,
              blocked: true,
              reason: "candidates_not_ruled_out",
              taskSummary,
              candidates,
              needReasonFor: verdict.unresolved.map((c) => `${c.tool}(${c.action})`),
              // The array to send back, ready to fill in. #960 asked for this:
              // describing the shape was not enough to make the gate passable.
              sendThisBack: { ruledOut: verdict.ruledOutTemplate },
              alreadyRuledOut: verdict.satisfied,
              ...(verdict.notInPlugin.length > 0
                ? {
                    notInRunningPlugin: verdict.notInPlugin.map((c) => `${c.tool}(${c.action})`),
                    upgrade: PLUGIN_UPGRADE_POINTER,
                  }
                : {}),
              ignoredEntries: verdict.rejected,
              message: gateRefusalMessage(taskSummary, candidates, verdict),
            };
          }
        }

        // Gate passed (no candidates, or every candidate ruled out) - run Python.
        // #732: forward an optional resultVariable so scripts can return a value
        // through a first-class `result` channel instead of print()/log.
        const result = await ctx.bridge.call("execute_python", {
          code,
          resultVariable: params.resultVariable,
          captureLog: params.captureLog,
          maxLogChars: params.maxLogChars,
          scope: params.scope,
        });

        // Track this workaround in memory, and side-channel to a tmp log so
        // the record survives even if the agent ignores the directive.
        const snippet = typeof result === "object" && result !== null
          ? JSON.stringify(result).slice(0, 200)
          : String(result).slice(0, 200);
        const entry = { code, timestamp: new Date().toISOString(), resultSnippet: snippet, taskSummary };
        pushWorkaround(entry, ctx);
        try {
          const os = await import("node:os");
          const fs = await import("node:fs");
          const path = await import("node:path");
          fs.appendFileSync(
            path.join(os.tmpdir(), "ue-mcp-workarounds.log"),
            JSON.stringify(entry) + "\n",
          );
        } catch {
          // side-channel is best-effort; primary tracking is the in-memory stack
        }

        const n = workaroundCount(ctx);
        return workaroundDirective(n, result, feedbackEnabled(ctx));
      },
    },
    run_python_file: { ...specBp("mutate","Run a Python file from disk with __file__/__name__ populated (#142). Pass entryPoint to load the file WITHOUT firing its `if __name__ == \"__main__\"` guard and then call one named function in it, which is how a Tools/ script holding several stages behind a main() is driven a stage at a time; `args` are then that call's positional arguments rather than sys.argv, `kwargs` its keyword arguments, and its return value comes back as `result` with no resultVariable needed. Pass asMain=true (or runName=\"__main__\") to run the file through runpy as __main__ with sys.argv set to the file plus args, so a main guard that starts a tick callback does fire; runName also sets the module name an entryPoint load uses. captureLog=false drops everything the script logged except its errors, and maxLogChars keeps only the tail: a script that prints a few hundred lines otherwise returns tens of KB to a caller that wanted one value. A script that needs a line trace against the PIE world calls unreal.MCPTraceLibrary.line_trace(start, end, 'pie', pie_instance, 'WorldStatic', trace_complex), which returns hit, impact_point, impact_normal, distance, actor_path, component_name and physical_material without a round trip; the engine's SystemLibrary traces take a TraceTypeQuery, not a CollisionChannel (#1283). (#142/#732/#995)", "run_python_file"), escapeHatch: true },
    purge_python_modules: { ...specBp("mutate", "Purge cached embedded-Python modules whose name starts with a prefix, so the editor drops stale code after you edit a Python tool on disk. Returns the purged module names + count (#719).", "purge_python_modules"), destructive: false },
    close_sequence: specBp("mutate", "Close the currently open Level Sequence editor (Sequencer). Do this before bulk-deleting actors a sequence may possess - open sequences re-resolve possessables by name during destruction and can mis-bind. Returns wasOpen + closedSequence (#718).", "close_sequence"),
    time_function_calls: specBp("unknown", "Call one UFUNCTION on many actors with wall-clock timing per call (#1945), to find which step of a gameplay action hitches: actorLabels, or actorClass and labelContains (up to maxActors), args as invoke_function takes them, repeat (default 1) calls each. Returns per actor calls, min/mean/max ms, the last returnValues and readProperties read back as export text afterwards, plus total, mean, p50, p95 and max ms over every call. world=pie with pieInstance targets a PIE world.", "time_function_calls"),
    dump_tool_menus: specBp("read", "List the editor's registered tool menus (#2107): namePattern filters the names, includeEntries adds sections and entries for each; menuPath reads one menu (ContentBrowser.ToolBar, LevelEditor.MainMenu.Window...) with every section and entry, each with name, type, label, tooltip and subMenu.", "dump_tool_menus"),
    remove_menu_entries: specBp("mutate", "Remove tool-menu entries for a UI simplification pass (#2107): menuPath with entryNames (optionally inside one section), a whole section, or wholeMenu. Widgets refresh at once. In memory only: the menus come back when the editor restarts. restore: true puts back the entries earlier calls removed from menuPath in this session, which is the rollback of an entry removal; a removed section or whole menu is not kept. Returns removed and notFound (restored on restore).", "remove_menu_entries"),
    list_content_browser_data_sources: specBp("read", "Read the Content Browser data subsystem (#2107): availableDataSources, activeDataSources and the subsystem's callable functions.", "list_content_browser_data_sources"),
    open_tab: specBp("mutate", "Open a registered editor tab by ID so its UI can be screenshotted as evidence (e.g. 'ProjectSettings', 'OutputLog', 'ContentBrowserTab1') (#727).", "open_tab"),
    open_settings: specBp("mutate", "Open (and navigate) a settings viewer for visual settings evidence. section takes a bare name with category, or a combined 'Engine.Physics' (#727).", "open_settings"),
    show_notification: specBp("mutate", "Show a toast in the editor's notification area (bottom right), the way the editor reports a finished build or a failed save. severity picks the icon and colour (info default, success, warning, error); durationS is how long it stays before fading (default 8). hyperlinkText with hyperlinkUrl adds a link that opens the URL in the default browser; only http and https URLs are accepted. Returns onScreen, read back from the notification windows, so a toast Slate accepted but never drew is visible as onScreen=false.", "show_notification"),
    set_property: specBp("mutate", "Set UObject property. Saves the package to disk by default; pass save=false to leave it dirty in-memory (batch many writes, then editor(save_dirty)/asset(save)) (#674). TMap values take either { \"Key\": value } or, for struct keys, [{ key: {...}, value: ... }] - exactly what get_property/describe_object return under `value`. A write that cannot store every entry it was given fails and leaves the old value in place; containers report elementCount on success (#820). SkeletalMeshAsset/SkinnedAsset on a skinned mesh component go through SetSkinnedAssetAndUpdate, since a raw write crashes the next pose evaluation; for a placed actor use level(set_component_skeletal_mesh) (#1099). An Instanced or EditInlineNew object property takes {instanceClass, properties}: a new subobject of that class is created with the owning object as its outer and its fields set from properties, e.g. RootMotionModifier = {instanceClass: \"RootMotionModifier_Scale\", properties: {Scale: {x:0,y:0,z:0}}} (#1292). propertyName accepts dotted paths, array indices and field-value selectors (`Items[Id=Foo].Field`); resolvedPropertyName and the rollback carry the numeric index matched, with indexedPath also returned for keyed paths. A config property on a settings class default (objectPath=/Script/EngineSettings.GameMapsSettings and other Project Settings classes) is written to its ini instead of a package, and the result carries configFile, configSection, configKey and storedValue read back from that file (#1566).", "set_property"),
    get_property: specBp("read", "Read UObject property. propertyName takes the dotted, indexed (`Rules[1]`) and keyed (`Rules[Id=Axe]`) paths asset(set_property) does. `value` is structured JSON and is always safe to write straight back with set_property; `valueText` is UE export text and for a struct-keyed TMap does not read back, so valueTextRoundTrips reports whether it can be reused (#820). resolvedPropertyName reports the numeric path matched; indexedPath is also returned for keyed paths.", "get_property"),
    describe_object: specBp("read", "Describe a UObject and optionally list/read properties. Per property, `value` is the round-trippable structured form and valueTextRoundTrips flags export text that is not (#820).", "describe_object"),
    play_in_editor: specBp("mutate", "PIE control. A start with a session already active fails with alreadyRunning, and a stop with none active fails with alreadyStopped: neither call changed anything, and the marker names the reason. A flow step that expects either outcome carries ignore_failure: true. pieAction defaults to status. A start waits for the AssetRegistry initial scan by default, since PIE silently no-ops during it on a cold editor (#406).", "pie_control"),
    play_in_editor_ignore_blueprint_errors: {
      kind: "handler",
      effect: "mutate",
      editorBound: "Starts Play In Editor through the pie_start_ignoring_blueprint_errors bridge method.",
      rawBridgeMethods: { pie_start_ignoring_blueprint_errors: "mutate" },
      description: `Start PIE for one launch with the editor's unresolved-Blueprint-error prompt suppressed. PIE then runs whatever bytecode those Blueprints last compiled to, so the launch is authorized per call: set ${IGNORE_BLUEPRINT_ERRORS_CONFIG_KEY} to true in your ue-mcp config to pre-authorize it, otherwise the user answers an MCP approval prompt. The bridge refuses the launch when a Blueprint would have to be recompiled first (dirty non-data Blueprints, errored Level Blueprints) and lists every errored Blueprint it suppressed in loadedErroredBlueprints.`,
      params: {
        optional: ["waitForAssetRegistry", "assetRegistryTimeoutSeconds"],
        notes: { waitForAssetRegistry: "default true", assetRegistryTimeoutSeconds: "default 180" },
      },
      handler: async (ctx: ToolContext, p: Record<string, unknown>) => {
        const preauthorized = ctx.project.config.pie?.allowIgnoreBlueprintErrors === true;
        let authorizationSource = "config";

        if (!preauthorized) {
          authorizationSource = "user_approval";
          // Asked as a capability, not as "is there a function". The server
          // builds the gate at startup, before any client has connected, so
          // ctx.elicit is defined for every client and testing it for undefined
          // made this branch unreachable: a client that advertised nothing fell
          // through to the call below, which throws, and the refusal it got was
          // approval_prompt_failed with the raw error rather than the
          // approval_required one that names the config key to set instead.
          if (!ctx.elicit || !clientAdvertisesElicitation(ctx.elicit)) {
            return {
              success: false,
              blocked: true,
              code: "approval_required",
              message: `This action needs a user approval prompt, and the connected MCP client did not advertise the elicitation capability. Set ${IGNORE_BLUEPRINT_ERRORS_CONFIG_KEY} to true in ue-mcp.local.yml to pre-authorize it instead.`,
            };
          }

          let approval;
          try {
            approval = await ctx.elicit({
              message: [
                "Start Play In Editor while bypassing unresolved Blueprint compiler-error dialogs?",
                "",
                "PIE may run stale or invalid Blueprint bytecode. Runtime behavior and validation results may be unreliable until those Blueprint errors are fixed.",
                "",
                "Approve only for this PIE launch.",
              ].join("\n"),
              requestedSchema: {
                type: "object",
                properties: {},
              },
            });
          } catch (error) {
            return {
              success: false,
              blocked: true,
              code: "approval_prompt_failed",
              message: error instanceof Error ? error.message : String(error),
            };
          }

          if (approval.action !== "accept") {
            return {
              success: false,
              blocked: true,
              code: approval.action === "decline" ? "user_declined" : "user_cancelled",
              message: "PIE was not started because bypass approval was not granted.",
            };
          }
        }

        // A method of its own: play_in_editor's pie_control never reads an
        // authorization, so the bypass is reachable only through this gate.
        return ctx.bridge.call("pie_start_ignoring_blueprint_errors", {
          authorizationSource,
          waitForAssetRegistry: p.waitForAssetRegistry,
          assetRegistryTimeoutSeconds: p.assetRegistryTimeoutSeconds,
        });
      },
    },
    get_runtime_value: specBp("read", "Read PIE actor property. Pass actorLabel or actorPath. propertyName supports dotted paths (component.field or component.struct.field) for nested reads on component subobjects (#344/#381).", "get_runtime_value"),
    get_pie_pawn: specBp("read", "Resolve the controlled pawn in a PIE world: pieInstance, else the primary world, or the first client world when the primary is a dedicated server. Returns actorLabel/class/path/location/rotation, the controller's controlRotation, velocity, pieInstance, netMode and the map it is in now, so a read after a level change names the new level (#228/#229/#1565).", "get_pie_pawn"),
    list_pie_instances: specBp("read", "List the running PIE worlds with their instance id, net mode (standalone|listenServer|dedicatedServer|client), player count and whether they own a game viewport. In a multiplayer PIE session every other runtime action resolves the primary world (the server) unless you pass pieInstance, so this is how you discover that a client exists and what id addresses it (#778).", "list_pie_instances"),
    invoke_object_function: specBp("unknown", "Call a UFUNCTION on any UObject, not just a placed actor. Target it with objectPath, or target=gameinstance|gamemode|gamestate|playercontroller|playerpawn|subsystem (subsystem also needs subsystemClass, and resolves world, game instance, LocalPlayer, engine and editor subsystems; a LocalPlayer subsystem such as EnhancedInputLocalPlayerSubsystem is taken from the local player at playerIndex in the selected PIE instance; playercontroller/playerpawn accept playerIndex). The GameInstance, GameMode and subsystems have no actor label, so invoke_function could never reach them. Returns output and return params under returnValues, with a TArray/TSet/TMap return as real JSON and everything else as export text (#885); an unknown function name lists the available ones, and an args name that is not an input of the function is refused with the inputs listed, rather than being dropped and the call run with that parameter at its default (#1548). propertyPath follows a dotted chain of object-reference properties from the selected root to the object actually called, e.g. target=gameinstance with propertyPath='GameSettings.Game Settings' (Details-panel spellings, array indexes and actor component names are accepted) (#1215). Enum arguments take the enumerator or display name. modify={argument, getter, patch} reads a struct from a zero-argument getter on the same object, applies patch (field names or dotted paths to structured JSON, including TMap fields) and passes it as that struct argument, so read-modify-write of a component's settings struct is one call; the result echoes modifiedArgument and modifiedValue (#1203). A target in a running PIE instance is called in that instance's context (callContext=playInstance, callPieInstance), so a client object's UFUNCTION(Server) is sent through that client's net driver instead of running locally (#1217); netCallspace reports the routing. An editor-world target runs under the editor script-execution guard, which forces every actor callspace to Local; the result warns when that happened, and deferToNextTick=true queues the call for the next engine tick where it routes normally, at the cost of returning before it runs (#973). To click a UMG button in PIE, use widget(invoke_runtime_function) (#1140). (#739)", "invoke_object_function"),
    invoke_object_functions: specBp("unknown", "Call 1-64 UFUNCTIONs in order without yielding to the editor tick loop. Each call independently targets a UObject using the same fields as invoke_object_function, so one sequence can span an actor and its components. Calls stop at the first failure; earlier calls are not rolled back. Returns results[] in call order plus completedCalls/requestedCalls, and failedIndex when it stops early, so a retry can resume instead of replaying mutations.", "invoke_object_functions"),
    snapshot_actor_hierarchy: specBp("read", "Read an actor's bones, its child actors and the collision of every primitive on it and on them, all in one game-thread call, so every value is from the same frame (#2002); for a ragdoll that keeps moving or an actor about to be destroyed. bones (default every bone, up to 300) as world location and rotation from the first SkeletalMeshComponent or componentName. childActors[] gives each ChildActorComponent's attachSocket, attachParent, child actor label and location, the socket's location and distanceToSocket. collision[] gives each primitive's actor, collisionEnabled, profile, objectType, simulatingPhysics and the response to every named channel. includeChildActors and includeCollision (both default true) leave either out. world=pie with pieInstance reads a PIE world; also worldTimeSeconds and frame.", "snapshot_actor_hierarchy"),
    read_bone_transforms: specBp("read", "Read live skeletal bone and socket transforms off an actor, once. This is a point-in-time read, NOT a time series - for per-frame capture over a window use a plugin listed in the plugin registry that provides PIE observation. Pass actorLabel or actorPath. Pass bones (bone OR socket names) or omit for every bone up to limit. space=world (default) or component; component space is independent of where the actor is standing. Pass relativeTo (bone OR socket name) to express every sample in that live reference frame; relativeTo supersedes space and is calculated in component space. world defaults to auto. Also reports the AnimInstance class/path (#756/#757/#761/#764).", "read_bone_transforms"),
    get_object_properties: specBp("read", "Read reflected properties off any UObject, with the same targeting as invoke_object_function: objectPath, or target (plus subsystemClass or playerIndex), then propertyPath to follow object references from there (#1215). Blueprint-declared variables are reflected properties, so they read the same way as native ones. Pass propertyNames to filter; entries may use the Details-panel spelling ('World Context Object' finds WorldContextObject, 'Is Active' finds bIsActive), and an entry with a dot or index is a path read into a struct, subobject or, on an actor, a component ('StashWorld.KickRadiusCm', 'CharacterMovement.GroundFriction'), reported under properties and values by the path as written, with pathErrors naming why a path did not resolve (#1212). Names that do not exist come back under missingProperties instead of silently returning nothing. Properties holding a TMap are also reported under `values` in the structured form set_property accepts, because export text cannot carry a struct-keyed map back (#820). world defaults to auto (#739/#802).", "get_object_properties"),
    set_movement_mode: specBp("mutate", "Set a live PIE character's movement mode and/or velocity on its CharacterMovementComponent. Pass actorLabel or actorPath. Modes are named (none|walking|navwalking|falling|swimming|flying|custom) rather than raw enum numbers, because a wrong number reads as success and then behaves as None. Reports previousMode/previousVelocity and reads the mode back afterwards, since SetMovementMode can refuse a mode the character cannot enter (flying with bCanFly off, swimming outside a volume). world defaults to pie (#757).", "set_movement_mode"),
    set_object_property: specBp("mutate", "Write a reflected property on a live UObject instance, with the same targeting as invoke_object_function: objectPath, or target (plus subsystemClass or playerIndex), then propertyPath to follow object references from there (#1215). Use this for a PIE actor, a spawned widget or any runtime instance: editor(set_property) is the asset path and marks the package dirty and saves it, which a live instance has no business doing. propertyName accepts dotted/indexed/keyed paths and the Details-panel spelling. Reports previousValue plus the value read back after the write, so a coerced or clamped write is visible. Export text naming a struct member the target does not have fails the call and leaves the value as it was. Nothing is saved; pass postEditChange=true to fire PostEditChangeProperty. An object inside a saved package (a Widget Blueprint's WidgetTree template, a Blueprint, an editor level actor) is part of that asset: the write marks it dirty, owner reports asset or level, and package, blueprint, compileRequired and saveRequired say what keeps it (#1544). world defaults to auto (#802).", "set_object_property"),
    find_object: specBp("read", "Resolve or search for a live UObject instance and report the objectPath that addresses it, which is what invoke_object_function / get_object_properties / set_object_property need. Pass objectPath to check one path (returns found/isValid rather than failing when it is gone), or className and/or nameContains to search every loaded object. className takes a short name (StaticMeshActor), a /Script path, a generated class name (WBP_Hud_C) or a Blueprint asset path. This is how you get the path of something spawned at runtime, an editor utility widget or a UMG widget, which no naming convention predicts. The search is paged: pass back nextCursor as cursor to read the next page (#802).", "find_object"),
    teleport_runtime_actor: specBp("mutate", "Move a live PIE actor and have it STAY moved. A plain SetActorLocation on a Character is undone by CharacterMovement on the next tick, so this stops the movement component, teleports, and stops it again. Pass actorLabel or actorPath. Reports actualLocation read back from the actor rather than what was requested. sweep=true moves along the way and stops at the first blocking hit, reported as blocked and hit. world defaults to pie (#770/#777).", "teleport_runtime_actor"),
    set_runtime_visibility: specBp("mutate", "Hide or show live PIE actors and their scene components, capturing an exact rollback snapshot. PIE-only: world must be 'pie' (the default) and pieInstance picks the world when several are running (see list_pie_instances). Provide exactly ONE actor selector - actorLabels[], actorPaths[] (the unambiguous one) or actorClass; a label matching several actors is refused rather than resolved at random. hidden=true hides, hidden=false shows. componentNames[]/componentClasses[] narrow to matching SceneComponents and imply affectComponents; with no component filter the actor itself is the target. affectActor/affectComponents override that split, propagateToChildren (default true) also takes each matched component's descendants, matchSubclasses (default true) widens class matching, and maxTargets bounds how far the expansion may go. dryRun defaults to TRUE: the call reports what it would change and mutates nothing until dryRun=false. Returns hidden, dryRun, mutationPerformed, matchedActors, targetCount, changed, alreadyDesired, worldPath, pieInstance, netMode, targets[], and on a real mutation a rollbackToken to hand to restore_runtime_visibility.", "set_runtime_visibility"),
    restore_runtime_visibility: { ...specBp("mutate", "Put back the exact visibility state set_runtime_visibility captured, addressed by the rollbackToken from its response. Run set_runtime_visibility with dryRun=false first; a dry run issues no token. The token belongs to one PIE session and expires with it, so restore before play ends. world, if passed, must be 'pie', and pieInstance must match the token's session. Returns restored, rollbackToken, targetCount, changed, alreadyRestored, worldPath, pieInstance, netMode.", "restore_runtime_visibility"), destructive: false },
    invoke_static_function: specBp("unknown", "Call a project static BlueprintCallable editor UFUNCTION by className, functionName and args, returning its result in returnValues. Works on any reflected class, including actor component classes and UBlueprintFunctionLibrary subclasses (no actor instance). invoke_function needs an actor/component target; this targets the library class CDO instead, so it reaches static *_BlueprintOnly libraries (Voxel sculpt/query/stamp), GeometryScript, Kismet math, any function library. world/pieInstance pick WHICH world fills the context param, so a static that looks a GameInstance subsystem up off its context can be exercised against a live PIE session (#971); the result names the world it ran against and the parameter that carried it. Returns return/out params under returnValues, with a TArray/TSet/TMap return as real JSON and everything else as export text (#885). A project library works the same way: className takes the short name with or without its U (or /Script/Module.Class), args are keyed by parameter name, and every non-const reference out-param comes back under its own name in returnValues, an FString unquoted and whole. Example: void UMyLibrary::PlanZone(const FString& ZoneId, bool bDryRun, FString& OutManifestJson, FString& OutError) is className='MyLibrary', functionName='PlanZone', args={ZoneId:'A1', bDryRun:true}, read returnValues.OutManifestJson and returnValues.OutError. Discover libraries + functions with list_function_libraries.", "invoke_static_function"),
    invoke_function: specBp("unknown", "Call a BlueprintCallable / Exec UFUNCTION on a target actor or one of its components. world=editor (the default) runs the function on the actor placed in the level, no PIE session needed, and reports which instance ran it as resolvedActorLabel/resolvedActorPath. actorLabel is matched against placed actors by editor label first, then internal object name, then full object path; a miss is an error naming what was searched (#806). Returns out/return params under returnValues; a TArray/TSet/TMap return comes back as real JSON and everything else as export text (#885). A PIE target is called in its own instance's context with normal RPC routing (callContext=playInstance, #1217). An editor-world target runs under the editor script-execution guard, which forces every actor callspace to Local, so a UFUNCTION(Server) executes locally instead of being sent; the result warns when that happened, and deferToNextTick=true queues the call for the next engine tick where it routes normally, at the cost of returning before it runs (#973). A component redirects the call to that subobject (#382), and actorArgs fills UObject* parameters from actor labels (#383). An args name that is not an input of the function is refused with the inputs listed (#1548). See #228/#229.", "invoke_function"),
    list_function_libraries: specBp("read", "Enumerate UBlueprintFunctionLibrary subclasses on this build. Filter by name with pattern (case-insensitive substring, e.g. 'GeometryScript' / 'Kismet' / 'Animation'). Returns name, pythonName (the unreal.* class from ScriptName, e.g. unreal.GeometryScript_List for GeometryScriptLibrary_ListUtilityFunctions), module, and (by default) every static BlueprintCallable function on the library with its pythonName, pythonMethod when it is also a ScriptMethod, and tooltip. pattern also matches the Python name. Use to discover what's available for editor.invoke_function (#455).", "list_function_libraries"),
    set_pie_time_scale: specBp("mutate", "Fast-forward PIE game time. Raises WorldSettings caps and calls SetGlobalTimeDilation.", "set_pie_time_scale"),
    set_pie_paused: specBp("mutate", "Pause or resume a running PIE instance. mode=game (default) is the game's own pause (UGameplayStatics::SetGamePaused, run in that instance's context), so it resumes a game a startup menu paused, which execute_command 'pause' cannot reach because it runs against the editor world. mode=debug is the editor's Pause/Resume play buttons and applies to every PIE world. A refused unpause names the cause; force=true clears the world's pauser. Reports gamePaused/debugPaused read back after the call plus their previous values, and a rollback to the previous state (#1215).", "set_pie_paused"),
    hot_reload: specBp("mutate", "Hot reload C++.", "hot_reload"),
    undo: specBp("mutate", "Undo last transaction.", "undo"),
    redo: specBp("mutate", "Redo last transaction.", "redo"),
    get_perf_stats: specBp("read", "Editor performance stats.", "get_editor_performance_stats"),
    run_stat: specBp("mutate", "Run a stat overlay. name is a bare stat name (e.g. 'unit','fps','game','gpu') prefixed with 'stat '; command is a full console command and wins over name (#722).", "run_stat_command"),
    set_scalability: specBp("mutate", "Set rendering quality via the Scalability system (actually applies + persists, not just sg.* cvars). Returns appliedLevels (#591).", "set_scalability"),
    get_cvars: specBp("read", "Read console variables from the running editor by name, names, or pattern (substring match over every registered variable). Each row carries value, defaultValue, isDefault, type, whether it is a cheat, and `setBy`: the priority the current value was written at, which is what separates a variable sitting at its default from one a scalability group or device profile drove there. A variable set at a higher priority ignores later writes from lower ones. Names that do not resolve come back under notFound rather than as an error (#1006).", "get_cvars"),
    set_cvars: specBp("mutate", "Bulk-set console variables, from a {name: value} object or a [{name, value}] array. Returns per-cvar old/new values and any notFound names. Use get_cvars to read one back, including which priority its value was set at (#591).", "set_cvars"),
    capture_screenshot: withInlineImage(specBp("mutate", "Screenshot. target=pie synchronously captures the selected PIE client game viewport with UMG/Slate UI; target=editor captures the level viewport; target=window synchronously captures a whole Slate window via FSlateApplication::TakeScreenshot - pixel-true for ALL Slate/UMG UI, returns after the PNG is written, and works while the window is unfocused. target=pie and target=window refuse a window Slate is not drawing (hidden, minimized, off screen) with the reason, so no readback is left queued (#1450). Multi-instance PIE automatically prefers a world with a game viewport; pass pieInstance or worldPath to select explicitly, which for target=window is what picks the PIE client window instead of the active editor window. Every mode captures at the source viewport/window size - use capture_scene_png for a chosen output size. outputPath is accepted for filename, so the two capture actions take the same name (#966). Returns the resolved PIE instance/world and image dimensions (#226/#724). target=editor reports cameraLock and a warning when the viewport is piloting an actor or locked to a Sequencer camera, since the image then comes from that actor rather than from a pose set_viewport wrote (#1361). inline=true, or a longest-edge size in pixels, also returns the written image as image content, scaled down when larger.", "capture_screenshot"), ["filename"]),
    capture_screenshot_sequence: withInlineImage({
      kind: "handler",
      effect: "mutate",
      editorBound: "Calls the capture_screenshot bridge method once per frame on a fixed interval.",
      params: {
        required: ["filename"],
        optional: ["frameCount", "intervalMs", "target", "pieInstance", "worldPath"],
        notes: {
          frameCount: "default 10, at most 600",
          intervalMs: "default 500",
          target: "pie|editor|window|auto, default pie",
        },
      },
      description: "Capture a numbered frame sequence on a fixed interval, through capture_screenshot (default target=pie, the running game viewport). Frame k is scheduled at k * intervalMs from the first; one that starts after its slot is reported with lateMs rather than shifting the rest, so the sequence keeps its cadence. Frames are written as <filename>_0000.png, <filename>_0001.png and so on. filename follows capture_screenshot: absolute, or relative to the project folder, and a bare name with no folder lands in Saved/Screenshots. Stops at the first failed frame and returns the frames already written. Returns frames [{index, filename, scheduledAtMs, capturedAtMs, durationMs, lateMs, width, height}] and maxLateMs (#1645). inline=true, or a longest-edge size in pixels, also returns the first 8 written images as image content, scaled down when larger.",
      handler: async (ctx: ToolContext, p: Record<string, unknown>) => captureScreenshotSequence(ctx, p),
    }, ["frames.filename"]),
    capture_scene_png: withInlineImage(specBp("mutate", "Headless PNG via a transient SceneCapture2D (RGBA8 LDR). Returns captureMetadata with the actual camera transform/basis, FOV, resolution, world/PIE identity and resolved focus actor/bounds. Pair this data with this image; get_viewport_state and hit_test_viewport_pixel refer to a different, live editor camera. Without warmupFrames the capture is synchronous and its actor is destroyed before return; old stray capture actors are swept and reported. warmupFrames=1-240 starts one bounded asynchronous capture using normal streaming from the capture camera, then returns captureId and status=warming. Query this same action with captureId only until complete=true, or add cancel=true. Only the latest warm job is retained; another start while it is active is refused. warmupTimeoutSeconds defaults to 60 (1-120), checked between frames and before export. A completed job reports fileWritten, actual warmupFramesRendered, camera metadata, streaming enablement and textureResidencyVerified=false: warmup does not guarantee highest mip residency. Warm captures require fullyLoadTextures omitted or false, retain temporal rendering state, and leave viewport/config/streaming settings alone. Cancel, timeout, world cleanup and module shutdown release the transient rig. focusActorLabel or focusActorPath auto-frames the camera on that actor's bounds (#599/#662). Pending render updates are flushed before the capture so components created at runtime (BeginPlay attachments, retargeted meshes) are drawn, and for immediate PIE captures captureMetadata.runtimeComponents counts the visible runtime primitives and names any the capture still cannot draw (no render state, or bOnlyOwnerSee, which a capture owned by its own actor never shows) (#1203). A synchronous capture keeps a view state and renders settling passes before the exported frame, so Lumen lighting and auto exposure are converged; exposure is metered from the capture camera itself, not copied from the live view, and captureMetadata.exposure reports it (#1549). A Real Time Capture sky light is refreshed only by a main view, so when no editor window is drawing (the editor is minimized) such sky lights are baked statically for the capture and set back afterwards, reported in skyLightsBaked; bakeSkyLight=true or false forces it (#2276). inline=true, or a longest-edge size in pixels, also returns the written image as image content, scaled down when larger.", "capture_scene_png"), ["path"]),
    get_viewport_state: specBp("read", "Full readout of a level viewport: viewMode, viewportType, fov, nearClip, farClipOverride, exposure (fixed or auto, with the EV100), cameraSpeed, gameView, realtime, location and rotation, plus the view modes this engine build supports. get_viewport reports location, rotation and fov only. Call this before a capture to record the conditions it was taken under, so two captures can be compared honestly.", "get_viewport_state"),
    set_view_mode: specBp("mutate", "Pin the viewport's shading mode (Lit, Unlit, Wireframe, LightingOnly, DetailLighting, ShaderComplexity and the rest this build supports). The single biggest determinism lever for screenshot comparison: Unlit takes lighting out of the picture, Wireframe takes shading out. An unknown name is refused with the full list this engine supports rather than silently ignored. Idempotent: setting the mode it already has reports unchanged, and the previous mode comes back as a rollback.", "set_view_mode"),
    set_buffer_visualization: specBp("mutate", "Show one scene buffer full screen: Velocity (motion vectors), SceneDepth, BaseColor, WorldNormal, Roughness and the rest this engine's BufferVisualizationMaterials define. target=editor (default) sets a level viewport's buffer; target=pie sets r.BufferVisualizationTarget, which every PIE game viewport reads each frame, and puts the game viewport (or the pieInstance one) in VisualizeBuffer, so capture_screenshot(target=pie) records the buffer. buffer=Overview shows the grid of all buffers; buffer=off returns to viewMode (default Lit). An unknown name is refused with availableBuffers. Reports previousBuffer and previousViewMode with a rollback to them (#1645).", "set_buffer_visualization"),
    render_mesh_studio: withInlineImage({
      ...specBp("mutate", "Render a list of static or skeletal meshes and assemblies under isolated studio lighting. Uses a disposable preview world, three broad rectangular lights, a cubemap skylight, fixed exposure and no bloom. Fits the camera to union bounds and optional inventory aspect. Waits across real editor frames for registration, shaders and requested texture mips, compiling any shaders a material has not compiled yet (an instance overriding a static switch, #1992); a blocked item names what it waited on. both combines beauty with an inverse-opacity matte into RGBA. Writes <id>.png and a job-specific outcome manifest. Returns per-item rendered/blocked/error with file, bounds and camera, cleanupComplete and verified dirtyPackagesUnchanged. Refuses PIE and concurrent runs. Cancels on map changes or PIE start. A changed dirty-package set fails the job without clearing dirty flags or saving. Overwrites matching PNG names in outputDir. The call waits for completion; get_mesh_studio_render reads a known job and cancel_mesh_studio_render stops it. inline=true, or a longest-edge size in pixels, also returns the first 8 written images as image content, scaled down when larger.", "render_mesh_studio"),
      followUp: waitForMeshStudioRender,
    }, ["outcomes.file"]),
    get_mesh_studio_render: specBp("read", "Read a studio render's progress or final manifest by jobId. Retains the last 16 jobs; no preview objects remain after a job finishes.", "get_mesh_studio_render"),
    cancel_mesh_studio_render: specBp("mutate", "Cancel a studio render, destroy its preview scene and write outcomes for unfinished items. Returns completed jobs unchanged.", "cancel_mesh_studio_render"),
    set_viewport_exposure: specBp("mutate", "Pin the editor viewport to a fixed EV100 instead of auto eye-adaptation. Targets the viewport CLIENT, so it is transient, editor-only and does not dirty the level. This does not pin capture_scene_png's separate SceneCapture2D exposure. Post-process volumes remain asset(set_property) territory. Pass ev100 for a fixed value, or mode='auto' to return to eye adaptation.", "set_viewport_exposure"),
    set_viewport_view: specBp("mutate", "Set fov, nearClip, farClip, viewportType and cameraSpeed in one call. set_viewport writes only location and rotation and does not write the fov it reads back, which is the gap this fills. Reports a per-field changed flag and the previous values, and rolls back to them. nearClip's rollback is marked lossy because the engine reports the effective plane rather than the override.", "set_viewport_view"),
    set_game_view: specBp("mutate", "Toggle game view, which hides editor-only overlays (grid, gizmos, actor icons, volume wireframes) so a viewport capture shows what the game shows rather than what the editor shows. Idempotent: setting the state it already has reports unchanged.", "set_game_view"),
    redraw_viewport: specBp("read", "Force the viewport to repaint. A bridge write marks the viewport dirty but does not repaint it, so a capture taken immediately afterwards can show the state from before the write. Use set_realtime instead when a ticking simulation also has to advance.", "redraw_viewport"),
    begin_transaction: specBp("mutate", "Open an undo transaction so a run of writes collapses into ONE undo step. General-purpose, unlike material(begin_transaction) which is material-scoped. Nesting is reported rather than refused. Pair with end_transaction to commit or cancel_transaction to discard.", "begin_editor_transaction"),
    end_transaction: specBp("mutate", "Commit the open undo transaction and return its index in the undo buffer. Ending with nothing open reports that rather than erroring, so a flow that already closed one is safe to replay.", "end_editor_transaction"),
    cancel_transaction: specBp("mutate", "Discard the open transaction and restore every object it touched. This is what makes 'do several writes, detect a failure partway, abort, leave the editor unchanged' possible at all; material's begin/end pair had no cancel, so an aborted flow could only ever commit. Cancelling with nothing open reports that rather than erroring.", "cancel_editor_transaction"),
    get_undo_state: specBp("read", "Report canUndo and canRedo plus the DESCRIPTION strings of what an undo or redo would actually apply, the queue length, the undo count and the current index. Look before you undo, instead of undoing and reading back a bare boolean.", "get_undo_state"),
    undo_redo_steps: specBp("mutate", "Undo or redo several steps at once, returning appliedDescriptions: the titles of the transactions actually reversed or reapplied, which is how you confirm you undid what you meant. Stops early with a stated reason rather than silently doing fewer steps, and refuses while a transaction is open.", "undo_redo_steps"),
    get_transaction_history: specBp("read", "Read the undo buffer itself, newest first: per entry the index, title, id, record count, byte size and primary object, and whether it is applied or undone. currentIndex splits the applied entries from the undone ones. Use it to find the transaction a later cancel or undo should target.", "get_transaction_history"),
    // V4 Insights profiling. The trace half drives FTraceAuxiliary, which is a
    // static C++ API with no UObject in front of it, so none of this is
    // reachable through set_property. Reading a .utrace back is NOT offered:
    // every action that produces one reports its absolute path, its size and
    // the UnrealInsights command line that opens it.
    start_trace: specBp("mutate", "Start an Unreal Insights trace. Writes a .utrace and REPORTS WHERE IT LANDED (traceFile, plus the exact UnrealInsights command that opens it); editor(analyze_trace) reads it back once the trace is stopped. Defaults to a timestamped file under <Project>/Saved/Profiling so the path is deterministic rather than invented by the engine. Idempotent in the way that matters here: a trace that is ALREADY running is reported as alreadyTracing rather than quietly starting a second one, because only one connection exists per process. A channels list where nothing resolves is refused with the closest channel names. Rollback: stop_trace.", "start_insights_trace"),
    stop_trace: specBp("mutate", "Stop the running trace and report the finished file: absolute path, byte size, and the UnrealInsights command line that opens it. The destination is only readable while connected, so it is captured before the stop rather than lost by it. Stopping when nothing is running reports wasTracing=false rather than erroring, so a replayed flow is safe. Warns when profiling regions were still open, since those have no end event in the file. The rollback is LOSSY and says so: restarting writes a NEW .utrace and cannot reopen this one.", "stop_insights_trace"),
    pause_trace: specBp("mutate", "Pause or resume the running trace by muting every active channel, without closing the file. Idempotent: pausing an already-paused trace reports changed=false. Rollback restores the previous state.", "pause_insights_trace"),
    get_trace_status: specBp("read", "Read the whole trace system: tracing, paused, systemStatus, connectionType, destination, activeChannels, byte and memory statistics, the channel presets start_trace accepts, whether UnrealInsights is on disk, every profiling region still open, and whether a bridge-launched standalone run is alive.", "get_insights_trace_status"),
    list_trace_channels: specBp("read", "Every trace channel this build registers, with its enabled state and, on UE 5.7+, its description, id and read-only flag. This is what makes start_trace's channels parameter discoverable instead of guesswork.", "list_trace_channels"),
    set_trace_channels: specBp("mutate", "Turn named trace channels on and off, including mid-trace. Validates the WHOLE request before applying any of it, so a typo cannot leave a half-configured trace recording something other than what was asked for, and an unknown name comes back with the closest real ones. Each channel reports wasEnabled, enabled and changed read back from the trace system rather than assumed, so a read-only channel refusing at runtime is visible instead of silent. Rollback restores exactly the channels that moved.", "set_trace_channels"),
    begin_profile_region: specBp("mutate", "Open a named bracket around an operation so it can be measured. Times wall clock unconditionally and, on UE 5.7+ with a trace running, also emits an Insights timing region; when it cannot emit one it says so in tracedReason rather than pretending. The name is the key: opening the same name twice reports the existing region rather than nesting two begins under one end. Rollback: end_profile_region.", "begin_profile_region"),
    end_profile_region: specBp("mutate", "Close a named bracket and return what it measured: durationMs and the number of rendered frames it spanned. A region spanning zero frames says so, because a CPU-versus-GPU verdict cannot describe work that ran inside one tick. Ending a region that is not open reports wasOpen=false and lists the ones that are, rather than erroring. No inverse exists and the response says why.", "end_profile_region"),
    add_trace_bookmark: specBp("mutate", "Drop a named marker on the Insights timeline. Reports recorded=false with the reason when no trace is running or the Bookmark channel is off, instead of returning a success for an event that was dropped. Deliberately NOT idempotent: a bookmark is a point event, so two calls write two markers and the response says so.", "add_trace_bookmark"),
    get_frame_timing: specBp("read", "Frame timings WITH A VERDICT: gameThreadMs, renderThreadMs, rhiThreadMs, swapBufferMs, per-thread wait time, frameMs and fps, and GPU min/avg/max drained from the RHI's own history, then bound = gpu | cpu-game | cpu-render | cpu-rhi | balanced | unknown with the arithmetic that produced it spelled out in verdict. Says unknown when the RHI published no GPU timing rather than guessing. warnings[] names the conditions that make the numbers meaningless and the exact call that fixes each, including the unfocused-editor CPU throttle, which is a plain UPROPERTY and is therefore REPORTED here with its objectPath for editor(set_property) instead of getting a typed setter that would duplicate a working path. sampleWindow states what was actually measured: a handler runs inside one tick and cannot advance frames to build a window.", "get_frame_timing"),
    profile_gpu: specBp("read", "Profile one rendered frame on the GPU, as profilegpu does, and return it as data instead of log text (#2224): queues (Graphics, Async Compute) each a tree of passes with name, path, inclusiveMs, exclusiveMs and children, topPasses ranked by exclusive time across every queue, and gpuFrameMs. minInclusiveMs (default 0.05) drops small passes and maxDepth trims the tree. Waits two or three frames for the capture, redrawing the viewports meanwhile. Needs UE 5.9 and an editor that renders (not -nullrhi); on earlier engines it refuses and names the log-based route.", "profile_gpu"),
    trigger_hitch: specBp("mutate", "Stall the game thread for a known number of milliseconds, so hitch-detection logic can be tested against a hitch whose size is known in advance. Brackets the stall with a trace region and a bookmark so it is findable in the capture. Capped at 5000ms because this blocks the same thread the bridge answers on. Sleeping consumes no CPU, so it reads as a long frame rather than as game-thread work. No inverse: time does not come back.", "trigger_hitch"),
    analyze_trace: specBp("read", "Read a recorded .utrace back and summarise it, through the engine's TraceServices analysis (the module Unreal Insights is built on). Returns frames {count, avgMs, p50Ms, p95Ms, p99Ms, minMs, maxMs, avgFps, framesInTrace}, hitches over hitchThresholdMs (default 50) in time order, worstFrames each with its top CPU timers by exclusive time, topTimers over the window by inclusive (default) or exclusive time with per-frame figures, gpu busy time per frame when the trace carries GPU timing (present=false with the reason otherwise, e.g. a -nullrhi editor), and bookmarks with their time and frame. file defaults to the newest .utrace under Saved/Profiling; startSeconds/endSeconds narrow the window; threads=game (default) aggregates the game thread only, all every CPU thread. Lists are bounded and say when they were cut; dumpToFile writes the whole analysis to JSON and returns the headline numbers with outputPath. A trace still being written is refused: stop it first. Long traces analyse on worker threads and report progress while the call waits. Needs UE 5.7+.", "analyze_insights_trace"),
    start_csv_profile: specBp("mutate", "Start a named CSV profiler capture (the per-frame stat recorder behind csvprofile start) and wait for it to begin, then return csvPath, the file it is writing. captureName names the file (default <Project>_<timestamp>), folder defaults to Saved/Profiling/CSV, maxFrames ends it by itself after that many frames. A capture already running is reported as alreadyCapturing with its file instead of being queued behind it. Rollback: stop_csv_profile.", "start_csv_profile"),
    stop_csv_profile: specBp("mutate", "End the running CSV capture and wait for the profiler to finish writing it, then return csvPath, csvBytes and capturedFrames. Stopping when nothing runs reports wasCapturing=false (and the last capture's file) rather than erroring. Read the file with editor(summarize_csv_profile). The rollback starts a NEW capture; a finished CSV cannot be reopened.", "stop_csv_profile"),
    summarize_csv_profile: {
      kind: "handler",
      effect: "read",
      offline: "Reads a CSV profiler capture from disk; the editor is never called.",
      params: { optional: ["csvPath", "stats", "sortBy", "maxStats", "maxEvents", "hitchThresholdMs"] },
      description: "Summarise a CSV profiler capture on the server, without the editor: frameCount, per-stat avg/min/max/p50/p95/p99 and the frame each peak happened on, frameTime with hitches over hitchThresholdMs (default 50) and avgFps, the events the capture recorded with their frames, and the metadata block. csvPath defaults to the newest capture in <Project>/Saved/Profiling/CSV (a relative path is tried there first); .csv.gz is read too. stats filters columns by case-insensitive substring; sortBy is avg (default), max, p95 or name; maxStats (default 50) and maxEvents (default 50) bound the lists, with totals reported. complete=false (with a warning) means the file had no closing metadata row: the capture was still running.",
      handler: async (ctx: ToolContext, p: Record<string, unknown>) => summarizeCsvProfileAction(ctx, p),
    },
    launch_standalone: specBp("mutate", "Launch the project as a separate -game process, optionally tracing, so frame times come from a real game process rather than from the editor. Passing channels (or traceFile) adds -trace and -tracefile, and the response carries the .utrace path plus the UnrealInsights command that opens it. Idempotent: a bridge-launched run that is still alive is reported as alreadyRunning rather than joined by a second. When the editor runs offscreen, the game is launched offscreen too. The process is detached and its output is not read; poll get_standalone_status. Rollback: stop_standalone.", "launch_standalone_game"),
    get_standalone_status: specBp("read", "Is the bridge-launched standalone run still alive: running, processId, commandLine, uptimeSeconds, the exit code once it has ended, and its .utrace path with the command that opens it. Only reports runs this bridge started; one launched another way is not tracked.", "get_standalone_status"),
    stop_standalone: specBp("mutate", "Terminate the standalone run this bridge launched, killing its process tree so nothing is left holding the .utrace open. Stopping when nothing is running reports wasRunning=false rather than erroring. Termination is not a graceful quit and the response says what that costs. No inverse: relaunching is a new run.", "stop_standalone_game"),
    set_realtime: specBp("mutate", "Toggle realtime update on the level editor viewports so the editor-world sim (Niagara, anims) ticks - otherwise capture_scene_png renders an unticked, empty sim (#537).", "set_realtime"),
    get_viewport: specBp("read", "Get viewport camera.", "get_viewport_info"),
    hit_test_viewport_pixel: specBp("read", "Ray-cast from a screen pixel through the active editor viewport and return the first hit. Builds the ray from the live viewport's projection matrix (no FOV/aspect guessing). width and height override the viewport size when picking from a different-resolution screenshot. Returns hit + actorLabel/actorClass/componentName/componentClass/materialPath/location/impactPoint/normal/distance/faceIndex/boneName/physicalMaterial (#418).", "hit_test_viewport_pixel"),
    get_runtime_values: specBp("read", "Bulk runtime read across the active world. For each actor/component matching classFilter, resolves every path against the (actor|component) root and returns rows of {actorLabel, actorClass, componentName?, componentClass?, values, errors?}. Paths support property hops, sub-object hops, and BlueprintCallable getter calls at any segment (e.g. 'PowerConnector.GetRequired' reaches a UFUNCTION on a UObject sub-object). A getter that takes arguments is written with them inline, 'GetMirroredTallyWeight(overclock)' or 'GetBalance(gold, 2)', which is what makes a keyed accessor readable across every matched instance in one call; the literals are coerced by the same rules invoke_object_function's args use, so FName/FString/int/float/bool/enum all read (#969). classFilter matches actor class OR component class - omit to match everything. An actor whose own class does not match answers with one row per matching component, so two InstancedStaticMeshComponents on one actor are two rows; matched counts rows and matchedActors the actors. componentName roots every path at the component with that instance name (case-insensitive) and skips actors without one, so two components of the same class are addressable apart (#1113). The first segment of a path may also name a component by instance name (case-insensitive) or by class when only one component has it ('CharacterMovementComponent.GroundFriction'); a segment that resolves to nothing lists the actor's components with their classes and the properties it could have been (#1204). To enumerate a live actor's components, use level(query_components, world='pie', actorLabelContains=...). A path whose result is a TArray/TSet/TMap comes back as real JSON rather than one string (#885). World defaults to PIE if running, else editor (#414).", "get_runtime_values"),
    set_viewport: specBp("mutate", "Set the viewport camera, its projection and its orthographic zoom, game view (gameView, as G does) and show flags (showFlags {Fog: false, Bloom: false}, the names the ShowFlag.<Name> cvars use) (#2224); an unknown flag refuses the whole call, and the rollback restores flags and game view too. The projection is switched BEFORE the requested pose is applied, because the viewport keeps a separate transform cache per projection and writing the pose first would hand back the camera from the mode you just left. Every value is validated before anything is written, and the rollback restores the projection and zoom as well as the location and rotation. Acts on the active level viewport (#1029). When the viewport is piloting an actor or locked to a Sequencer camera the pose snaps back on the next tick, so the result carries cameraLock {kind: pilot|cinematic, actorLabel, actorPath} and a warning (#1361).", "set_viewport_camera"),
    focus_on_actor: specBp("mutate", "Focus on actor. Pass actorLabel or actorPath (#983).", "focus_viewport_on_actor"),
    create_sequence: specBp("mutate", "Create Level Sequence. displayRate sets its display rate up front (#1641).", "create_level_sequence"),
    dump_sequence_keys: specBp("read", "Write every key of every channel on every binding and unbound track of many Level Sequences to one JSON file (#1867): paths (1-2000), outputPath. Each channel carries its name (as get_sequence_info names it, Control Rig parameters included), type, default and keys as [tick, value]; each sequence its tickResolution, displayRate and playback range in ticks. Returns the path, sequence, channel and key counts, bytes written, and failed[].", "dump_sequence_keys"),
    get_sequence_info: specBp("read", "Read sequence: bindings (possessable/spawnable) with their Sequencer tags (#556), each possessable's parentGuid, each spawnable's template class and transform, and each binding's and root tracks with class, name and displayName (the label Sequencer shows, such as the rig on a Control Rig track) and every section's class, range, isActive and rowIndex (#1644), plus a SkeletalAnimation section's animation: clip, offsets and play rate (#1641). includeSectionDetails adds blendType, attach sockets and each channel's key times and default value, which is what a constant transform with zero keys evaluates to. UNITS: playbackRange is reported in TICKS (tick resolution, commonly 24000/s), while MovieSceneScripting*Channel.add_key defaults its time_unit to DISPLAY_RATE. Keys authored with a tick number under the default unit land roughly 800x past the range and the track evaluates to its first key, which presents as transforms that do not work on a structurally perfect sequence (#881).", "get_sequence_info"),
    add_sequence_track: specBp("mutate", "Add an empty track. actorLabel or actorPath binds it to an actor; omit both for a master track (#983). trackType MaterialParameterCollection (MPC) needs materialParameterCollection, the collection asset the track animates (#1407).", "add_sequence_track"),
    add_sequence_section: specBp("mutate", "Add a section to a track (creating the track if needed), set its start/end in seconds, and for a CameraCut track bind it to a camera. actorLabel or actorPath scopes the track to an actor binding. Returns the section index, its range, the channel names to key, and trackCreated. A track that is created with a section of its own gets that section rather than a second overlapping one (reusedDefaultSection) (#548/#983/#1232). On a SkeletalAnimation track, animation sets the clip, startFrameOffset/endFrameOffset trim it in ticks, and playRate scales it; without endSeconds the section spans the clip after those, and the result's animation object reads them back (#1641).", "add_sequence_section"),
    set_sequence_keyframes: specBp("mutate", "Add keyframes to a section channel. Transform channels: Location.X/Y/Z, Rotation.X/Y/Z (or friendly x/y/z, yaw/pitch/roll); Fade/Float: the float channel (#548). interpolation is cubic, linear or constant, and a keyframe's own interpolation field wins (#1232). Each keyframe takes its time as seconds, frame (display rate) or tick; one with no time refuses the whole call before anything is written (#2066). For any other channel use set_sequence_channel_keys.", "set_sequence_keyframes"),
    get_sequence_channel_keys: specBp("read", "Read a section's channels through its channel proxy: every key (tick, displayFrame, seconds, value, interpolation) and the channel default, for one channel or all of them. Works on any section, including the MovieSceneParameterSection of an MPC track, whose channels are named Intensity, Tint.R/G/B/A and so on. The track is chosen by trackType and/or trackName (trackIndex when several match) among the root tracks, or within a binding via bindingGuid, bindingName or actorLabel/actorPath; nothing is created. sampleStartFrame/sampleEndFrame/sampleStep also evaluate the curve at display frames, which replaces baking the channel through Python (#1407).", "get_sequence_channel_keys"),
    set_sequence_channel_keys: specBp("mutate", "Write keys and the default value of one named channel on any section, through its channel proxy. keyframes take seconds, frame (display) or tick, a number or boolean value, and an optional per-key interpolation (cubic, linear, constant). clearExisting replaces the whole key set; defaultValue/clearDefault set or remove the default. On an MPC track a name the section does not animate yet is added first, its type read from the collection (parameterType overrides it, and names it on other MovieSceneParameterSection tracks). Validates every key before writing, reads the channel back, and reports keysVerified plus any mismatches. Rollback rewrites the channel with its previous keys and default (#1407).", "set_sequence_channel_keys"),
    remove_sequence_section: specBp("mutate", "Remove one section from a track by sectionIndex, using the same track selector as get_sequence_channel_keys. Reports the removed section's class and range and the section count before and after. The rollback is the editor undo of the removal's transaction, valid while it is still the latest on the undo stack (#1232).", "remove_sequence_section"),
    resolve_sequence_bindings: specBp("read", "What every binding of a Level Sequence resolves to in the editor world right now: bound objects with world transforms, possessedClass, parentGuid, and stale=true for a possessable that resolves to nothing. Filter with bindingGuid or bindingName. Use it to find bindings whose actors were re-created (#1356).", "resolve_sequence_bindings"),
    rebind_possessable: specBp("mutate", "Retarget an existing possessable binding to a current level actor without destroying it: the binding guid is kept, so its tracks and every reference to it (camera cuts, attach sections) stay valid. Child component possessables follow the matching components on the new actor (by binding name, then componentMap, then a unique component of the possessed class). Verifies by resolving the binding again and fails when it does not resolve to exactly that actor; children report verified per child. renameBinding renames it to the actor label. The sequence is marked dirty, not saved. Rollback rebinds the previous actor when there was one (#1356).", "rebind_possessable"),
    get_sequence_runtime_bindings: specBp("read", "Every LevelSequenceActor in a world (auto: PIE when running, else editor) with its sequence, playback state (isPlaying, isPaused, currentTime), overrideInstanceData and instance-data transform origin, and for each binding of its player the bound objects with world transforms. This maps a PIE actor to the player and binding that own it, which tells it apart from the duplicates an open Sequencer editor spawns (#1232).", "get_sequence_runtime_bindings"),
    get_sequence_binding_components: specBp("read", "The components of every Level Sequence binding with their property values, without opening or evaluating the sequence. A spawnable is read off its object template (legacy spawnable or custom binding), a possessable off the actor or component it resolves to in the editor world; a Blueprint class contributes the construction script templates the template holds no instance of. Each component reports name, class, path, source (instance, blueprintClassTemplate, bound) and properties. propertyNames takes C++ or Python spelling and dotted paths, [\"*\"] reads every editable property, and the default is the primitive rendering flags (CastShadow, bAffectDynamicIndirectLighting, bAffectDistanceFieldLighting, bVisibleInRayTracing, bHoldout, LightingChannels, custom depth and stencil, visibility). Names a component lacks go to missingProperties when asked for. Filter with bindingGuid, bindingName and componentClass (#1640).", "get_sequence_binding_components"),
    set_sequence_playback_range: specBp("mutate", "Set a Level Sequence's playback range in seconds (#548).", "set_sequence_playback_range"),
    set_sequence_display_rate: specBp("mutate", "Set a Level Sequence's display rate, the frame grid Sequencer shows, frame-based scrubbing reads and bakes sample at. displayRate is frames per second (23.976, 29.97 and 59.94 map to the NTSC rates) or {numerator, denominator}. Keys and ranges are stored in ticks and keep their times. Returns the new and previous rate; rollback restores the previous one (#1641).", "set_sequence_display_rate"),
    play_sequence: specBp("mutate", "Play/stop/pause a Level Sequence in Sequencer. Pass sequencePath (or assetPath) to target a specific sequence - it is opened first, because the underlying Sequencer commands act on whatever is currently open. Omit it and the call applies to the open sequence and says so. sequenceAction defaults to play.", "play_sequence"),
    scrub_sequence: specBp("mutate", "Park the Sequencer playhead on an exact time and evaluate there, then return. This is what makes scrub-then-capture_scene_png deterministic: play_sequence only offers play/pause/stop and realtime playback races the capture. Pauses first, scrubs, and forces the evaluation before answering, because the playhead move alone does not write possessed-actor transforms. Pass exactly one of seconds or frame. frame is read in timeUnit: display (default, the frame numbers Sequencer shows) or tick (the units get_sequence_info's playbackRange reports). Returns the evaluated time in all three units plus displayRate/tickResolution/playbackRange, and warns when the time is outside the playback range (#881).", "scrub_sequence"),
    render_sequence_frames: withInlineImage(specBp("mutate", "Render a Level Sequence to a PNG image sequence in ONE call: for each frame it scrubs, forces the evaluation, and captures through a transient SceneCapture2D (RGBA8 LDR, real PNG), instead of scrub_sequence + capture_scene_png per frame. Camera: the sequence's camera cuts by default (frames with no active cut are skipped and reported), or cameraActorLabel/cameraActorPath for one camera actor, or location/rotation/fov for a fixed camera. The camera's own FOV and post process are used. Range is in display frames: startFrame and endFrame (inclusive), or startSeconds and endSeconds (end exclusive); default is the playback range. frameStep skips frames. More frames than maxFrames is refused. Files are written to outputDir (absolute or project-relative, default Saved/SequenceFrames/<sequence>) as <sequence>.<frame>.png. Refused while PIE runs. The playhead is restored afterwards and playback is left paused. A run that nears the 600s timeout stops, returns truncated=true and nextStartFrame. Returns files[], frames[] with per-frame evaluateMs/captureMs/exportMs/totalMs, and timing totals (#1098). inline=true, or a longest-edge size in pixels, also returns the first 8 written images as image content, scaled down when larger.", "render_sequence_frames"), ["files"]),
    mrq_create_job: specBp("mutate", "Add a job to the editor's Movie Render Queue (needs the Movie Render Pipeline plugin): sequence to render, map to render in (default the open level, which must be saved), and either a preset (a MoviePipelinePrimaryConfig copied into the job) or a graph (a MovieGraphConfig, Movie Render Graph). For a preset job, outputDirectory, fileNameFormat, width+height, format (png | jpg | exr | bmp, replacing the job's other image outputs) and startFrame+endFrame (display frames, end exclusive) are applied to the job's own configuration copy, never the preset asset; a deferred render pass is added when it has none and existing output is overwritten on rerun. A graph job takes those from its graph, so they are refused with a graph. A job name already in the queue reports existed=true and changes nothing. Rolls back through mrq_delete_job.", "mrq_create_job"),
    mrq_list_jobs: specBp("read", "List the Movie Render Queue's jobs: name, sequence, map, enabled, consumed, status and progress, configMode (preset or graph) with the graph or preset origin, and for preset jobs the output folder, file name format, resolution, custom range, output formats, render passes and every setting class. isRendering says whether the queue is rendering now.", "mrq_list_jobs"),
    mrq_delete_job: specBp("mutate", "Delete a Movie Render Queue job by jobName or jobIndex. Refused while the queue renders. A name no job has reports alreadyRemoved=true. Rolls back through mrq_create_job with the job's sequence, map, name, preset or graph and output folder, marked lossy since other edits to its configuration copy are not in the record.", "mrq_delete_job"),
    mrq_render: specBp("mutate", "Render Movie Render Queue jobs in the editor through the PIE executor: jobNames, or every enabled job. The chosen jobs render even when consumed by an earlier render, and the queue's enabled flags are put back afterwards. wait=true (default) answers when the render ends, reporting progress while it runs, with render.outputs (the image and video files written since it started), the Movie Render Pipeline's warnings and errors, rendered and cancelled; cancelling the call cancels the render. wait=false answers once it starts; follow it with mrq_get_render_status and mrq_list_outputs. Refused while PIE runs or another render is in progress. No inverse: delete the files listed to undo it.", "mrq_render"),
    mrq_get_render_status: specBp("read", "Status of the Movie Render Queue render in flight (render) or of the last one (lastRender): jobs with their progress and status message, overall progress, elapsedSeconds, the pipeline's warnings and errors, and once finished its outputs, rendered and cancelled. isRendering reads the queue subsystem directly.", "mrq_get_render_status"),
    mrq_cancel_render: specBp("mutate", "Cancel the Movie Render Queue render in progress; every job in it stops after the frame in flight and frames already written stay on disk. alreadyStopped=true when nothing was rendering. No inverse: mrq_render starts it again.", "mrq_cancel_render"),
    mrq_list_outputs: specBp("read", "List the image and video files under a Movie Render Queue output folder, newest first: a job's output folder (jobName), any folder (outputDirectory), or by default the folders of the last render, else of every queued job. Tokens other than {project_dir} and {engine_dir} cut the scan at the folder before them. Each file has path, sizeBytes and modifiedUtc.", "mrq_list_outputs"),
    build_all: specBp("mutate", "Build all (geometry, lighting, paths, HLOD).", "build_all"),
    build_geometry: specBp("mutate", "Rebuild BSP geometry.", "build_geometry"),
    build_hlod: specBp("mutate", "Build HLODs.", "build_hlod"),
    validate_assets: specBp("read", "Run data validation over a directory (default /Game/) or over exact assets named by assetPath or assetPaths, one selector per call.", "validate_assets"),
    get_build_status: specBp("read", "Get build/map status.", "get_build_status"),
    cook_content: specBp("mutate", "Cook content.", "cook_content"),
    get_log: specBp("read", "Read output log. maxLines selects how far back into the ring buffer to read (default 100, or the whole buffer when filter or category is given); limit pages the lines that match filter/category within that window, and each line carries the sequence number that anchors a cursor.", "get_output_log"),
    search_log: specBp("read", "Search the captured log. Every match in the 4096-line ring buffer is collected and paged, so a busy log reports how many matched instead of stopping at the first hundred. maxResults caps the search itself and reports cappedAtMaxResults when it was what ended the collection.", "search_log"),
    run_map_check: specBp("read", "Run Map Check on the open level, the same pass as Build > Map Check without its results window, and return the messages it wrote: severity, text, the objects each names and the actorLabel of the first actor, with errors, warnings and total counts. Each run starts a fresh MapCheck page, so the messages are this run's (#1828).", "run_map_check"),
    log_map_check_message: specBp("mutate", "Add an error, warning or info message to the MapCheck listing, optionally linked to an actor (UMapCheckSubsystem::LogMapCheckError, LogMapCheckWarning and LogMapCheckInfo on UE 5.9, the same FMessageLog write before it). Read it back with get_message_log logName=MapCheck; the next run_map_check starts a fresh page (#1828).", "log_map_check_message"),
    add_python_path: specBp("mutate", "UE 5.9: put an existing absolute folder on the editor Python's sys.path, optionally under an owner name and with a mountPointRoot that gives generated types stable names (UPythonScriptLibrary::AddAdditionalPath). A path already registered is reported as existed; the rollback removes it. Refused when the path is already on sys.path from another source (#1828).", "add_python_path"),
    remove_python_path: specBp("mutate", "UE 5.9: take a registered additional path off sys.path (UPythonScriptLibrary::RemoveAdditionalPath), or with only owner every path that owner registered (RemoveAdditionalPaths). Modules already imported stay loaded. Reports removedPaths, or alreadyRemoved when nothing was registered (#1828).", "remove_python_path"),
    list_python_paths: specBp("read", "UE 5.9: the additional Python paths registered to every owner (UPythonScriptLibrary::GetAllAdditionalPaths), or to one owner (GetAdditionalPaths, with ownerRegistered) (#1828).", "list_python_paths"),
    get_message_log: specBp("read", "Read a Message Log listing (MapCheck, AssetCheck, PIE, LoadErrors, LightingResults...). Call with NO logName to list the registered listings with their error/warning counts, then read one. Counts come from the listing itself; message bodies come from the current page and honour the Message Log tab's severity checkboxes, so when fewer are readable than exist the response says so instead of reading clean. An unknown logName is an error, not an empty log. Blueprint COMPILE results are not here - the compiler makes a listing per Blueprint; use blueprint(compile).", "get_message_log"),
    list_crashes: specBp("read", "List crash reports, sorted by folder name, which is chronological.", "list_crashes"),
    get_crash_info: specBp("read", "Get crash details.", "get_crash_info"),
    check_for_crashes: specBp("read", "Check for recent crashes.", "check_for_crashes"),
    set_dialog_policy: specBp("mutate", "Arm an answer, in advance, for dialogs whose title or message contains a pattern. READ THIS BEFORE USING IT: an armed policy presses the button for you, so from then on a matching prompt is answered and dismissed and the user never sees the question. On a save prompt that means unsaved work can be discarded without anyone reading the warning. Nothing arms a policy on your behalf - the plugin ships none and no other action arms one - so every policy in effect is one somebody typed here deliberately, and this is the only way the bridge ever answers a dialog by itself. Covers the Slate modal windows the editor raises itself (the shutdown \"Save Content\" prompt among them, whose buttons are Save Selected / Don't Save / Cancel). A response keyword (yes/no/ok/cancel/retry/continue/yesall/noall) resolves to whichever of the dialog's buttons carries that meaning, so response='no' presses \"Don't Save\"; pass buttonLabel to name a button literally instead. On a plain message dialog buttonLabel answers with the button it names (buttonLabel=\"Yes\" answers Yes); where that dialog has no such button, a label or response answers with the nearest one it offers (yes is OK on an OK/Cancel dialog, no is Cancel), and one with no equivalent there leaves the dialog for a person (#1334). A policy set here answers a matching dialog whoever raised it, and answers one that is already on screen. To read a dialog instead of pre-answering it, use editor(list_dialogs) and then editor(respond_to_dialog).", "set_dialog_policy"),
    clear_dialog_policy: { ...specBp("mutate", "Clear dialog policies.", "clear_dialog_policy"), destructive: false },
    get_dialog_policy: specBp("read", "Get the dialog policies currently armed, each with its response and literal buttonLabel. Every one was armed by a caller through set_dialog_policy: the plugin arms none of its own, so an empty list means nothing will answer any dialog on its own.", "get_dialog_policy"),
    list_dialogs: specBp("read", "Read the modal dialog blocking the editor, in full: its exact title, its COMPLETE message text (never truncated - messageTruncated is always false), every button label in the order the dialog lays them out (only its answers: a column heading, a list row's widgets, a link or a picker's menu button is never a button), and a `choices` array pairing each button with the exact editor(respond_to_dialog) call that presses it. When the dialog asks a question per row (the \"Save Content\" prompt is a checkbox per unsaved package), an `items` array reports each tickable row: its index, its label, its cells (asset name, package path, class path) and whether it is currently ticked. `blocks` is the same body in reading order without the title or button labels: paragraphs, and each list as a table {columns, rows, checked, items} (#1891). `combos` reports each drop-down picker (an SComboBox, STextComboBox or SComboButton over a list, such as the DataTable Options dialog's Import As and row type pickers) with its index, the label beside or above it, its current value and its `options`; a picker that builds its menu only on opening has optionsReadable false. `textFields` reports each editable text box with its index, label, value and readOnly. A checkbox labelled from beside it (a details panel's bool property) carries that label as `fieldLabel`. `form` is the dialog's input as one form: `tables` (each list's `columns` and `rows` of {id, cells, checked, enabled}), `checkboxes` ({id, label, checked, enabled}), `textFields` and `combos`; respond_to_dialog's `set` takes its ids. Each choice carries `enabled`: a disabled button, such as Apply before a row type is chosen, is one respond_to_dialog will not press. No button is marked recommended and none is reordered; choosing is yours. Also reports which armed policy matches and which button that policy would press, if any. `blocksGameThread` says whether the editor is actually held: true only for a window on Slate's modal stack, which is what parks the game thread and refuses every other action. A prompt the editor raised without AddModalWindow comes back with `blocksGameThread` false and `detectedBy` parentedWindow - it is reported, because an unanswered question must not be quit out from under, and nothing is refused for it (#1118). `notTreatedAsDialogs` names any window the walk considered and rejected, with the reason: a standalone Message Log or an undocked Output Log is a regular parented window like a dialog is, and used to block every action for the life of the session with no button that could answer it (#1078). A window in that list is NOT blocking anything. Also reports `windows`: every open modal and floating window with the windowId editor(list_windows), press_window_button and close_window take. Runs even while a dialog is blocking the editor, when every other handler times out, so this is the way to see what the editor is asking. A native Windows dialog of the editor process (a GPU device loss, an assert or ensure box, a startup prompt), which the plugin cannot see and which stops the bridge from answering, is read from outside the editor and listed alone, with detectedBy nativeWindow and `native` {hwnd, pid, kind, summary, details}: details carries the GPU state lines from the editor log after a device loss.", "list_dialogs"),
    respond_to_dialog: { ...specBp("mutate","Press one named button on the active modal dialog, releasing the game thread. This is the deliberate way to answer a dialog: read it with editor(list_dialogs) first, then name the button you chose. Runs even while the dialog is blocking the editor. ONLY IN auto MODE. The dialog handling mode decides who answers, and it is enforced here: under interactive the question is put to the person in an elicitation form (raised on the call AFTER the one that hands the dialog back, so its text is read somewhere nothing truncates it) and only their button is pressed, under defer they answer it in the Unreal Editor window, and in both this call is refused with the dialog named. editor(list_dialogs) stays available in every mode, so the dialog can always be READ. Pass dialogAction='close' (or 'escape') to destroy the dialog window when no button label fits, which ends the modal without answering the question. It is NOT called 'action': that name is this tool's own dispatch field, so a call writing action='close' selects a nonexistent editor action and never reaches the dialog (#1078). Pass items to tick or untick the dialog's own rows before the button is pressed, which is what makes \"Save Selected\" mean something: read them from editor(list_dialogs) and send [{index, checked}] for the ones you want changed. The ticks and the press happen in this one call, so a modal is never left holding a selection nobody pressed anything on. Pass combos [{index, option | optionIndex}] to choose a picker's option and textFields [{index, text}] to type into a text box, with the indices list_dialogs reports: pickers are set first (choosing one can change which other fields the dialog shows), then text fields, then items, then the button. Each goes through the widget's own selection and commit handlers, so the dialog's state really changes; a picker that does not end up showing the option is an error and nothing is pressed. combos or textFields may be sent without a button, to set them and read the dialog again before pressing. Or pass set, naming controls as list_dialogs reports them under form: [{row: id, checked}, {checkbox: id, checked}, {textField: index, text}, {combo: index, option}]. Each row and checkbox is read back under setApplied, one that did not take stops the call before the press, and a row id the dialog no longer has refuses the call with its current form. A disabled button is refused rather than pressed. On a native Windows dialog of the editor process (list_dialogs reports `native`), the named button of that window is pressed by its handle from outside the editor, under the same mode rule; such a dialog is answered with one of its buttons, never closed.", "respond_to_dialog"), refreshesDialog: "press" },
    list_windows: specBp("read", "Every open modal and floating editor window except the main window, each with a windowId, its title, isModal, isActiveModal, receivesInput, hasParentWindow, hostsDockTabs, isVisible, gatesBridge (true for the window the dialog gate is refusing calls for), its visible texts, and its buttons with index, label, toolTip and enabled state. Reaches what list_dialogs does not: a second prompt behind the first, a floating Message Log or asset editor, a window behind a notification. Served while a dialog is blocking the editor. Pass windowId to describe one window (#1231).", "list_windows"),
    press_window_button: { ...specBp("mutate", "Press one button of an open window, by buttonLabel or buttonIndex from editor(list_windows). Refuses a disabled button, a label matching more than one button, and a window that does not receive input while another window is modal. Served while a dialog is blocking the editor. ONLY IN auto MODE, like respond_to_dialog (#1231).", "press_window_button"), refreshesDialog: "window" },
    close_window: { ...specBp("mutate", "Close an open window the way its own close box does: a floating dock area asks its tabs first, and a modal ends unanswered. Served while a dialog is blocking the editor. ONLY IN auto MODE, like respond_to_dialog (#1231).", "close_window"), refreshesDialog: "window" },
    open_asset: specBp("mutate", "Open asset in its editor. A map opens as the editor world through level(load), so it refuses while the open map has unsaved changes unless saveFirst or discardUnsaved is passed (#1259), and while a play session is up unless endPIE is passed (#1912).", "open_asset"),
    get_open_asset_editors: specBp("read", "What the user currently has open in the editor, and which of it holds focus. Returns every open asset editor with its asset path/class, its window and major tab label, and its own tabs - so an open PCG Graph, the Blueprint graph documents someone has open, and the Details panel they are looking at all come back by name. Unreal publishes no single answer to this: the asset editor subsystem knows what is open, the global tab manager knows the active tab, and each tab knows when it was last activated, and nothing joins them. focusedAssetEditor is the editor holding Slate's active tab, activeTab.context says whether that tab is in an asset editor, the Level Editor or elsewhere, and mostRecentlyActiveAssetEditor is where the user last was. Read editorApplicationFocused before trusting the word focused: an agent driven from a terminal has taken OS focus away from Unreal, so Slate's active tab is a record of where the user was rather than where their cursor is, and focusNote says which of the two this answer is. Reads only - it never focuses or opens anything, which editor(open_asset) is for (#1112).", "get_open_asset_editors"),
    reload_bridge: specBp("mutate", "Hot-reload Python bridge handlers from disk.", "reload_handlers"),
    save_dirty: specBp("mutate", "Flush every dirty package and return a per-package saved/failed map. Use after multi-step CDO/component edits when set_class_default leaves the asset dirty without persisting (#378). The emptied external package of a deleted World Partition or one-file-per-actor actor is deleted from disk rather than failed, and listed under deleted (#1301). The bridge keeps that package loaded from the delete until a save commits it, so a garbage collection in between no longer loses the delete (#1545). With commitDeletes=true it uses the editor's own dirty-package save instead, which deletes the external package of a deleted World Partition actor rather than failing with 'SavePackage returned false', and reports written, deleted and stillDirty per package (#1156).", "save_dirty"),
    configure_pie: specBp("mutate", "Set ULevelEditorPlaySettings - multi-client PIE, net mode, single-process flag, Play-in-New-Window resolution (#384/#671), and multiplayer client window placement: clientWindowWidth/clientWindowHeight size each additional client window, newWindowPosition {x,y} places new PIE windows and turns centerNewWindow off unless it is passed too (#1235). playMode viewport | new_window | standalone sets where the Play button and every bridge PIE launch play; the default is the active level viewport (#1526). Reports every setting read back after the write with its previous value, and a rollback to the previous values. get_pie_config reports the same fields.", "configure_pie"),
    get_pie_config: specBp("read", "Read current ULevelEditorPlaySettings (numClients, netMode, single-process, separate-server) (#384).", "get_pie_config"),
    pose_debug_camera: specBp("mutate", "Eject and aim the PIE debug camera (ToggleDebugCamera free camera) for verification shots. Moving the DebugCameraController actor is overridden by its free camera, so this poses what the camera follows: the spectator pawn (moved with its velocity stopped) and the control rotation. location and rotation set the pose, lookAtActorLabel/lookAtActorPath aim at an actor's bounds center, enabled=false returns control to the player. Reports the camera location and rotation read back from the camera manager and a rollback to the previous state (#1250).", "pose_debug_camera"),
    set_pie_view_target: specBp("mutate", "Make an actor the running PIE player's view target (PlayerController SetViewTargetWithBlend, run in that instance's context), so a spawned CameraActor frames capture_screenshot(target=pie) even in a map with no possessed pawn, which pie_set_player_view cannot do. Select the actor with actorLabel or actorPath in the PIE world; playerIndex picks the player, blendTime blends instead of cutting. Reports the view target read back, pendingViewTarget while blending, the previous target, and a rollback to it (#1203).", "set_pie_view_target"),
    pie_set_player_view: specBp("mutate", "Point the running PIE player's view (control rotation) at a pitch/yaw/roll so a capture frames the intended direction. Requires PIE (#671).", "pie_set_player_view"),
    stage_game_input: specBp("mutate", "Stage input for the running game: set input mode (gameOnly|gameAndUI|uiOnly) and mouse cursor so injected/simulated input reaches the pawn. This only sets the mode; pie(inject_input) injects the input. uiOnly is the mode a menu needs; pie(send_key) then drives it through Slate. pieInstance picks the client's player controller; omitted, the editor's own player. Requires PIE (#671).", "stage_game_input"),
    run_automation_tests: specBp("mutate", "Run registered Automation tests matching a filter and return per-test pass/fail plus error lines. Runs them synchronously through the test framework rather than the console queue, and suspends the editor's unfocused-CPU throttle for the duration - otherwise an unfocused editor drops to a few FPS and the framework's interactive-frame-rate gate never opens, leaving tests queued forever (#765). A test whose latent commands are still queued when latentTimeoutSeconds runs out is reported as abandoned, with the reason: latent work needs engine frames, and this runs on the game thread, so a test that starts PIE (CQTest multi-client network tests, for instance) belongs in the editor's Automation window or -ExecCmds=\"Automation RunTests <name>\" at launch. Such a test used to terminate the editor outright (#993). Afterwards it clears the dirty flag on /Temp world packages the run dirtied that no world context still uses, so a test that left its world behind does not block level(load) or prompt on shutdown, and lists them in tempWorldsCleared; nothing is saved or deleted (#1488) (#693).", "run_automation_tests"),
    list_dirty_packages: specBp("read", "Enumerate currently-dirty content + map packages, read from the editor's own dirty-package lists (the same ones Save All uses). Includes a never-saved /Temp world, because an unsaved new map is exactly the unsaved work a caller needs to see before closing or reloading (#340).", "list_dirty_packages"),
    discard_dirty: specBp("mutate", "Clear the dirty flag on the packages named, so closing the editor does not stop on unsaved state nobody wants. Only packages in packages are touched, all or nothing: one refusal clears none. Transient packages and /Engine maps (their built data and external actors too), such as the /Engine/Maps/Entry startup map that cannot be saved, are always allowed. Project and plugin content, never-saved /Temp maps and engine content outside a map are refused unless allowContent=true, because their unsaved edits are lost when the editor closes; code and PIE packages are always refused. Each package is reported as cleared, notDirty, refused (with a reason) or, under dryRun, wouldClear, with its kind, and remainingDirty lists what the editor's close prompt would still ask about. The edits stay in memory until the editor closes. editor(stop_editor, discardTransient=true) runs this for every disposable package before the quit.", "discard_dirty"),
    get_world_state: specBp("read", "One atomic read of which world is open and what is unsaved. Returns editorWorldName, editorWorldPackage, persistentLevelPackage, worldPackageDirty, a sorted dirtyPackages list with counts, and the editor/play/simulate mode. playSessionActive is true for any play session, a Play session ejected with F8 and a start queued for the next tick included, where playInEditor reads false; it is the test level(load), level(create) and demo(go_home) refuse on without endPIE (#1912). level(get_current) plus editor(list_dirty_packages) is two calls, so the editor can change between them and neither result proves which world the other described; this answers both in one game-thread dispatch. Read-only, and fails closed rather than reporting an empty world as a clean one (#920/#921).", "get_world_state"),
    request_editor_shutdown: {
      kind: "handler",
      effect: "mutate",
      editorBound: "Asks the running editor to shut itself down over the bridge.",
      rawBridgeMethods: { request_editor_shutdown: "mutate" },
      params: {
        optional: ["requireClean", "dirtyPackages", "packages", "allowContent", "endPIE", "subagents"],
        notes: {
          requireClean: "default true",
          dirtyPackages: "default refuse",
          allowContent: "default false",
          endPIE: "default true",
        },
      },
      description: "Ask the editor to close itself from inside the engine, after it has checked that closing is safe. Refuses by default when any content or map package is dirty (including an unsaved /Temp world) and reports which ones, so nothing is lost to a silent discard. Ends an active PIE/SIE session first and closes only once play has actually stopped. The response is returned before the process exits. Aimed at the same editor stop_editor aims at, through the same ownership check, so the two can never disagree about which editor belongs to the loaded project (#967), including what happens when none is running: both fail with alreadyStopped=true rather than one succeeding and the other refusing. This IS what stop_editor sends: stop_editor calls it with requireClean=false, so the editor schedules its own close and raises its own save prompt for anything dirty rather than the server refusing in its place. Called directly it defaults to requireClean=true, which refuses and names the dirty packages without scheduling anything. To close without the save prompt, say up front what happens to the dirty packages: dirtyPackages=save writes each one (every package is checked for writability first; any failure refuses the close and names it in failedPackages), dirtyPackages=discard clears transient or engine map dirty flags; project or plugin content additionally requires allowContent=true, and code or PIE packages are refused. DISCARD IS IRREVERSIBLE: the changes were never written and nothing keeps a copy. Both act in this call on the dirty list read in this call and report savedPackages or discardedPackages, with skippedPackages for missing or already-clean packages and deletedPackages for committed empty external packages; pass packages to name exactly which ones you expect, and any other dirty package refuses the call (unexpectedDirtyPackages) with nothing saved or discarded. Both refuse while PIE is running. If something is dirty again when the close runs, the close is called off rather than prompting. Use editor(stop_editor) for the full stop-and-confirm flow; this action is the in-engine half of it.",
      handler: async (ctx: ToolContext, p: Record<string, unknown>) => {
        // #967/#970: stop_editor refused on an ownership check this action did
        // not perform at all, so the two actions gave opposite answers about
        // one editor. They now ask the same question. A refusal here means the
        // same thing it means there, in the same words.
        const ownership = await resolveOwnedEditor(
          ctx.project.projectDir ?? null,
          ctx.project.projectPath ?? null,
          connectedEditorOf(ctx.bridge),
        );
        if (!ownership.owned) {
          // The description promises this action and stop_editor can never
          // disagree about one editor, and that covers the verdict as well as
          // the target: an editor that is already gone is a failure on both,
          // carrying the same marker for the same reason, rather than a
          // success on one and a refusal on the other.
          return {
            success: false,
            ...(ownership.alreadyStopped ? { alreadyStopped: true } : {}),
            error: ownership.message,
          };
        }
        const result = await withEditorConsent(ctx.sessions?.disruptions, "stop", "editor.request_editor_shutdown", () =>
          ctx.bridge.call("request_editor_shutdown", {
            requireClean: p.requireClean,
            dirtyPackages: p.dirtyPackages,
            allowContent: p.allowContent,
            packages: p.packages,
            endPIE: p.endPIE,
          }), consentOptions(p));
        return ownership.healed && result && typeof result === "object"
          ? { ...(result as Record<string, unknown>), lockfileNote: ownership.healed }
          : result;
      },
    },
    batch: batchAction,
    ...disruptionActions,
    ...checkpointActions,
    ...journalActions,
    ...epicActions,
  },
  {
    ...epicSchema,
    // #1057: every key a spec'd handler declares, generated from its C++
    // registration. A key listed again below is shared with hand-written
    // actions, and holds the same type as the generated one.
    ...specSchema,
    ...batchSchema,
    ...disruptionSchema,
    code: z.string().optional(),
    captureLog: z.boolean().optional().describe("execute_python/run_python_file: false drops everything the script logged except its error entries, which are always kept. logChars and logEntryCount still report what was there (#995)"),
    maxLogChars: z.number().optional().describe("execute_python/run_python_file: keep only the last N characters of logged output, dropping whole entries from the front. Reported as logTruncated (#995)"),
    resultVariable: z.string().optional().describe("execute_python/run_python_file: name of a top-level Python variable to return as `result`, separate from print()/log output (#732)"),
    scope: z.enum(["isolated", "shared"]).optional().describe("execute_python: isolated (the default) drops the variables the script binds once the call returns, so an object it loaded can be deleted and collected; the modules, functions and classes it imports or defines stay, with the variables those functions read as globals, for a callback it registered. shared keeps every name in the interpreter's __main__ for a later call (#1913)"),
    taskSummary: z.string().optional().describe("execute_python: plain-words intent, searched against the tool registry to gate the call (#704)"),
    ruledOut: z.array(z.object({ action: z.string(), reason: z.string() })).optional().describe("execute_python: reason each searched candidate action does not fit; every candidate must be ruled out before Python runs. 'action' accepts the bare action name, tool(action) or tool.action; 'reason' must be at least 12 characters. Send back the array the previous refusal printed under 'sendThisBack' (#704, #938, #960)"),
    timeout: z.number().optional().describe("start_editor: seconds to wait for the bridge (default 120) (#758)"),
    // build_project is project(build); `platform` is already declared by the specs above.
    configuration: z.string().optional().describe("build_project: build configuration, Development (default), DebugGame, Shipping or Test"),
    clean: z.boolean().optional().describe("build_project: rebuild from scratch (UnrealBuildTool -Clean)"),
    probeWindows: z.boolean().optional().describe("get_engine_state: also enumerate native windows to catch pre-Slate dialogs (default true, costs ~2s)"),
    dialogPolicy: z.string().optional().describe("start_editor: semicolon-separated pattern=response pairs armed before the bridge is listening, so a prompt raised during startup is answered from the first frame (e.g. \"Restore=no\"). Same effect as set_dialog_policy and the same warning: an armed pattern presses the button, so the user never sees that prompt. Responses are the ones set_dialog_policy takes (#968)"),
    paramEcho: z.boolean().optional().describe("start_editor: arm the bridge parameter echo for the launched editor. It is read at startup, so it cannot be turned on over the socket afterwards. The live tests' leak assertions skip without it"),
    window: z.enum(["normal", "offscreen"]).optional().describe("start_editor/restart_editor: normal (default) shows the editor; offscreen launches it with -RenderOffScreen, so no editor window appears on screen. Overrides editor.window in ue-mcp.yml"),
    ide: z.enum(["allow", "none"]).optional().describe("start_editor/restart_editor: allow lets the editor open an IDE; none passes the NullSourceCodeAccessor ini override, so the editor opens no IDE. Overrides editor.ide in ue-mcp.yml; unset, an offscreen editor gets none and a normal one allow"),
    requireClean: z.boolean().optional().describe("request_editor_shutdown: refuse to close while any content or map package is dirty (default true). Governs dirtyPackages=refuse only"),
    allowContent: z.boolean().optional().describe("request_editor_shutdown: explicitly permit discarding unsaved project or plugin content (default false); code and PIE packages remain refused"),
    dirtyPackages: z.enum(["refuse", "save", "discard"]).optional().describe("request_editor_shutdown: what happens to dirty packages so the close raises no save prompt. refuse (default) keeps requireClean's behaviour; save writes each one and refuses the close if any fails; discard clears eligible dirty flags, IRREVERSIBLY; project or plugin content requires allowContent=true"),
    packages: z.array(z.string()).optional().describe("request_editor_shutdown: with dirtyPackages=save or discard, the exact package names to act on; any other dirty package refuses the call"),
    discardTransient: z.boolean().optional().describe("stop_editor: before the quit, clear the dirty flag on packages nobody can save (the transient package and /Engine maps such as /Engine/Maps/Entry) through discard_dirty; real content still reaches the editor's save prompt (default false)"),
    endPIE: z.boolean().optional().describe("request_editor_shutdown: end an active PIE/SIE session before closing (default true); false refuses to close while play is running"),
    waitForAssetRegistry: z.boolean().optional().describe("play_in_editor / play_in_editor_ignore_blueprint_errors start: block until AssetRegistry finishes the initial scan (default true)"),
    assetRegistryTimeoutSeconds: z.number().optional().describe("play_in_editor / play_in_editor_ignore_blueprint_errors start: wait budget for the AssetRegistry scan (default 180s)"),
    frameCount: z.number().int().positive().optional().describe("capture_screenshot_sequence: frames to capture (default 10, at most 600)"),
    intervalMs: z.number().nonnegative().optional().describe("capture_screenshot_sequence: milliseconds between scheduled frames (default 500)"),
    csvPath: z.string().optional().describe("summarize_csv_profile: CSV capture to read, absolute or relative to Saved/Profiling/CSV (default the newest there)"),
    stats: z.union([z.array(z.string()), z.string()]).optional().describe("summarize_csv_profile: keep only stats whose name contains one of these case-insensitive substrings (array or comma-separated)"),
    sortBy: z.enum(["avg", "max", "p95", "name"]).optional().describe("summarize_csv_profile: order of the stat rows (default avg)"),
    maxStats: z.number().int().nonnegative().optional().describe("summarize_csv_profile: stat rows returned (default 50)"),
    maxEvents: z.number().int().nonnegative().optional().describe("summarize_csv_profile: event rows and hitch frames returned (default 50)"),
    className: z.string().optional().describe("invoke_static_function: reflected class declaring a static UFUNCTION - short name or /Script/Module.Class path. find_object: class to search for, including Blueprint generated classes (#802)"),
    ...checkpointSchema,
    ...journalSchema,
    ...inlineSchema,
  }, { label: { alwaysOn: true } },
);
