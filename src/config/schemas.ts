// @session independent: Shared schema declarations.
import { z } from "zod";

// Shapes of the project and tooling files the user can hand-edit, validated
// where they are parsed.

export const UProjectSchema = z
  .object({
    EngineAssociation: z.string().optional(),
    Plugins: z
      .array(
        z
          .object({
            Name: z.string().optional(),
            Enabled: z.boolean().optional(),
          })
          .passthrough(),
      )
      .optional(),
  })
  .passthrough();


export const UeMcpConfigSchema = z
  .object({
    contentRoots: z.array(z.string()).optional(),
    disable: z.array(z.string()).optional(),
    // Native (UE 5.8+ ToolsetRegistry) tool surfacing. Enabled by default.
    // `exclude` is deprecated for one release: it is read as `disable:
    // [<category>:epic]` with a warning (see category-state.ts).
    nativeTools: z
      .object({
        enabled: z.boolean().optional(),
        exclude: z.array(z.string()).optional(),
      })
      .optional(),
    // Editor bridge WebSocket. `port` pins the port instead of deriving it
    // from the project root path (see port.ts). Pin it only when you need a
    // fixed, well-known port; leaving it unset gives each worktree a stable,
    // collision-resistant derived port.
    bridge: z
      .object({
        port: z.number().int().min(1).max(65535).optional(),
        // Per-project equivalent of UE_MCP_HOST (#817). The env var is a global
        // default that applies to every session at once; this is how one
        // project reaches an editor on another host without moving the rest.
        host: z.string().optional(),
      })
      .optional(),
    // Per-project equivalents of UE_EDITOR_PATH and UE_BUILD_TOOL_PATH (#817).
    // Both env vars are global, so with more than one project they force every
    // editor through one binary even when the projects are on different engine
    // versions. Unset means the engine the project's EngineAssociation names.
    editor: z
      .object({
        path: z.string().optional(),
        buildToolPath: z.string().optional(),
        launchArgs: z.array(z.string()).optional(),
        // `normal` (default) or `offscreen` (-RenderOffScreen, no editor window
        // on screen). A per-call `window` parameter overrides it.
        window: z.enum(["normal", "offscreen"]).optional(),
        // `allow` or `none` (the NullSourceCodeAccessor ini override, so the
        // editor opens no IDE). Unset follows the window mode: offscreen means
        // none. A per-call `ide` parameter overrides it.
        ide: z.enum(["allow", "none"]).optional(),
      })
      .optional(),
    // Per-project equivalent of UE_MCP_ENV (#817): which `ue-mcp.<env>.yml`
    // overlay this project merges. The env var still wins and still applies to
    // every project at once.
    env: z.string().optional(),
    // Per-asset exclusive locking for concurrent agents. Opt-in: `enabled`
    // wraps mutating dispatch in acquire/release around the shared bridge
    // registry. `ttlSeconds` is the lease length a crashed agent's locks
    // survive before auto-release (default 300). See locking.ts.
    locking: z
      .object({
        enabled: z.boolean().optional(),
        ttlSeconds: z.number().int().min(1).optional(),
      })
      .optional(),
    // Asset leases for agents sharing one editor through the daemon. `auto`
    // (default) honours project(acquire_lease) and, while more than one MCP
    // session is connected, has each change take a lease on the paths it
    // names; `on` does that for one session too; `off` checks nothing.
    // `ttlSeconds` is how long a lease lasts (default 600). See dispatch/leases.ts.
    leases: z
      .object({
        mode: z.enum(["auto", "on", "off"]).optional(),
        ttlSeconds: z.number().int().min(1).optional(),
      })
      .optional(),
    // Consent before a session stops, restarts, rebuilds or patches the editor
    // others are using. `auto` (default) asks every other active session; `off`
    // asks nobody. `idleSeconds` (default 180) is how long without a call makes
    // a session answer go by itself; `requestTtlSeconds` (default 900) is how
    // long a request stays open. See dispatch/disruption.ts.
    disruption: z
      .object({
        mode: z.enum(["auto", "off"]).optional(),
        idleSeconds: z.number().int().min(1).optional(),
        requestTtlSeconds: z.number().int().min(1).optional(),
      })
      .optional(),
    http: z
      .object({
        enabled: z.boolean().optional(),
        port: z.number().int().min(1).max(65535).optional(),
        host: z.string().optional(),
      })
      .optional(),
    // Context-seeding strategy. `micro` (default) fronts everything with one
    // gateway tool. `lean` advertises the category tools with a one-line
    // summary and moves the signatures behind on-demand discovery (the
    // `catalog` tool + per-category `describe` action). `full` lists one
    // signature per action inline. See lean-context.ts and micro-context.ts.
    context: z
      .object({
        strategy: z.enum(["full", "lean", "micro"]).optional(),
      })
      .optional(),
    // How `ue-mcp <uproject>` serves: `daemon` (default) relays to the
    // project's daemon, `in-process` runs the server in the launched process.
    // UE_MCP_SERVER_MODE wins. See src/daemon/server-mode.ts.
    server: z
      .object({
        mode: z.enum(["daemon", "in-process"]).optional(),
        // Daemon only: how long a call waits for an editor that went away. 0 fails at once.
        waitForEditorSeconds: z.number().min(0).optional(),
        // Daemon only: open the client UI in the system browser when the editor crashes.
        openBrowserOnCrash: z.boolean().optional(),
      })
      .optional(),
    // Checkpoints (#1482): a shadow git history of every path written through
    // ue-mcp, with per-file restore. Off unless set. `checkpoints: on` is the
    // short form; the object form also sets the size above which a file is
    // kept as a plain copy instead of a git blob (default 1 GB).
    checkpoints: z
      .union([
        z.boolean(),
        z.enum(["on", "off"]),
        z.object({
          enabled: z.union([z.boolean(), z.enum(["on", "off"])]).optional(),
          largeFileBytes: z.number().int().min(1).optional(),
        }),
      ])
      .optional(),
    // Where ue-mcp and its plugins install skills, relative to the project
    // (default .claude/skills). `.agents/skills` is the Agent Skills folder
    // other agents read (#2056). See skill-file.ts projectSkillsDir.
    skills: z
      .object({
        dir: z.string().min(1).optional(),
      })
      .optional(),
    // Play In Editor. `allowIgnoreBlueprintErrors` pre-authorizes
    // editor(play_in_editor_ignore_blueprint_errors), the one action that
    // suppresses the editor's unresolved-Blueprint-error prompt. Off by
    // default: without it every call blocks on an MCP approval prompt.
    // Belongs in an untracked layer (ue-mcp.local.yml) unless the whole team
    // really wants PIE to start over known Blueprint errors.
    pie: z
      .object({
        allowIgnoreBlueprintErrors: z.boolean().optional(),
      })
      .optional(),
    // Per-plugin runtime config, keyed by plugin slug (`recipes`, i.e. the
    // package name minus `ue-mcp-`). `groups` toggles whole flow groups on/off
    // (opt-out: a group is enabled unless set to false). Lives here so it rides
    // the same global < project < env < local merge as the rest of this block,
    // letting personal toggles live in an untracked layer without dirtying the
    // tracked ue-mcp.yml. See plugin-groups.ts.
    pluginConfig: z
      .record(
        z.string(),
        z
          .object({
            groups: z.record(z.string(), z.boolean()).optional(),
          })
          .passthrough(),
      )
      .optional(),
  })
  .passthrough();

export const UPluginSchema = z
  .object({
    VersionName: z.string().optional(),
  })
  .passthrough();
