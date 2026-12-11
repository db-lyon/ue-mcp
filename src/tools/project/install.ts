// @session per-session: Every category tool is cloned per session and dispatches against the addressed editor.
import { buildProject } from "../../editor/editor-build.js";
import { inspectInstall } from "../../editor/install-check.js";
import { sourceForMismatchedBinary } from "../../editor/bridge-update.js";
import { clearPendingBuild } from "../../editor/pending-build.js";
import { consentOptions, projectEditorRunning, withEditorConsent } from "../../dispatch/disruption-gate.js";
import { specBp } from "../specs/project.generated.js";
import type { ToolContext, ActionSpec, HandlerActionSpec } from "../../surface/tool-types.js";

/**
 * The out-of-process UnrealBuildTool build, registered as project(build) and
 * editor(build_project). One spec for both, so the two cannot drift apart.
 */
export const buildProjectAction: HandlerActionSpec = {
  kind: "handler",
  effect: "mutate",
  // #958
  offline: "Runs UnrealBuildTool out of process, which requires the editor to be STOPPED because it cannot link while an editor holds the module DLLs.",
  params: {
    optional: ["configuration", "platform", "clean", "subagents"],
    notes: {
      configuration: "default Development",
      platform: "default the host platform",
    },
  },
  description:
    "Build the project's C++ out of process with UnrealBuildTool. Works with the editor STOPPED, which a full rebuild requires (UBT cannot link while an editor holds the module DLLs). Blocks until the build finishes and returns the compiler output, with UnrealBuildTool's log for this build under logPath (Saved/Logs/UBT-<Target>.txt, so builds of different projects never share one). A link that fails because another process holds an output open names the file and the holder under lockedOutputs, with the remedy in the message. (#958) A prebuilt bridge built for another engine build, or a bridge folder mixing releases, is first replaced by source so the build compiles it for this engine, reported under bridgeSource; that needs a C++ toolchain. (#2072)",
  handler: async (ctx, p) => {
    ctx.project.ensureLoaded();
    const uproject = ctx.project.projectPath!;
    const lines: string[] = [];
    const build = async () => {
      // A binary bridge built for another engine build cannot be rebuilt as it is; source takes its place (#2072).
      const bridgeSource = sourceForMismatchedBinary(uproject);
      const result = await buildProject(uproject, {
        onOutput: (text) => lines.push(text),
        configuration: p.configuration as string | undefined,
        platform: p.platform as string | undefined,
        clean: p.clean as boolean | undefined,
      });
      if (bridgeSource.switched && result.success) clearPendingBuild(uproject);
      return { ...result, output: lines.join(""), ...(bridgeSource.reasons ? { bridgeSource } : {}) };
    };
    // Building under a running editor is a disruption the other sessions agree to (#2075).
    if (!projectEditorRunning(ctx.project.projectDir, ctx.bridge)) return build();
    return withEditorConsent(ctx.sessions?.disruptions, "build", "project.build", build, consentOptions(p));
  },
};

/** Install, build and plugins: check the install, build, live coding, enable and disable plugins. */
export const installActions: Record<string, ActionSpec> = {
  check_install: {
    kind: "handler",
    effect: "read",
    offline: "Inspects the project, the engine tree and the deployed plugin on disk.",
    description:
      "Answer whether this project can run the bridge at all, from disk, with no editor running and "
      + "nothing compiled. Reports the project kind (a project declaring no native modules of its own "
      + "is Blueprint-only, which is NOT a blocker: UnrealBuildTool writes temporary target and module "
      + "files under Intermediate/Source/ and compiles the plugin against them), the engine that will "
      + "be used and where it was resolved from, whether the plugin is deployed, enabled in the "
      + ".uproject, compiled and up to date with its source, and whether this machine has the C++ "
      + "toolchain Unreal needs. Every problem carries a stable code, what is wrong and the exact fix, "
      + "and nextSteps is those fixes in order. Read-only: it never deploys, enables or builds "
      + "anything.",
    params: {
      optional: ["projectPath", "skipToolchain"],
      notes: {
        projectPath: "default the loaded project",
        skipToolchain: "skip the toolchain probe, which shells out to vswhere or the compiler",
      },
    },
    handler: async (ctx: ToolContext, p: Record<string, unknown>) => {
      const requested = (p.projectPath as string | undefined)?.trim();
      if (!requested) ctx.project.ensureLoaded();
      const uproject = requested || ctx.project.projectPath!;
      return inspectInstall(uproject, { skipToolchain: p.skipToolchain === true });
    },
  },
  build: buildProjectAction,
  generate_project_files: specBp("mutate", "Generate IDE project files (Visual Studio, Xcode, etc.).", "generate_project_files"),

  list_available_plugins: specBp("read", 
    "List every plugin installed in this engine or project, sorted by name, with its category, version, type, whether it is enabled in THIS editor session, whether it is enabled by default, and the .uproject's current reference to it under projectReference {present, enabled}. Those two disagree after enable_plugin until the editor restarts, which is the point of reporting both.",
    "list_available_plugins",
  ),
  enable_plugin: specBp("mutate", 
    "Enable a plugin in the .uproject. Plugin enablement is neither a UPROPERTY nor an INI key, it is a JSON array in the .uproject read once at startup, so set_config cannot reach it and without this a plugin-gated capability stays permanently unreachable through the bridge. Idempotent: a plugin already enabled, or enabled by default with no entry, reports existed and writes nothing. The change is a file change, so modules, classes, content and settings appear only after editor(restart_editor), which the result says. Only the plugin's entry in the on-disk .uproject Plugins array is patched; every other field, including a Modules edit made while the editor runs, is left as the file has it (#1248).",
    "enable_plugin",
  ),
  disable_plugin: specBp("mutate", 
    "Disable a plugin in the .uproject. removeReference deletes the entry outright instead of writing an explicit disable, which is the difference between handing a default-on plugin back to its default and overriding it, and the two are not the same file. Idempotent against whichever of the two was asked for. Refuses to disable the bridge itself, since that would leave no way to undo it. Patches only that entry of the on-disk .uproject (#1248). Takes effect on the next editor start.",
    "disable_plugin",
  ),
  live_coding_compile: specBp("mutate", "Trigger a Live Coding compile (Windows only). Hot-patches method bodies of existing UCLASSes without editor restart - the fast inner loop for UFUNCTION implementations. Does NOT reliably register brand-new UCLASSes; use build_project + editor restart for those.", "live_coding_compile"),
  live_coding_status: specBp("read", 
    "Report Live Coding availability/state (available, started, enabledForSession, compiling). Helps choose between live_coding_compile and build_project.",
    "live_coding_status",
  ),
};
