---
description: "Reference for ue-mcp.yml: its layout, how config layers combine, where each setting belongs, and every key in the ue-mcp block."
---

# The `ue-mcp.yml` config file

`ue-mcp.yml` sits next to your `.uproject` and declares the project's ue-mcp surface: which tool categories are on, the content roots to search, the bridge port, the context strategy, and your custom `tasks:` and `flows:`. `npx ue-mcp init` creates and maintains it. It is plain YAML, and hand-editing is expected.

This page is the key reference. For MCP client setup, the daemon, the bridge connection and CLI commands, see [Configuration](configuration.md).

## Anatomy

Only the `ue-mcp:` block is needed. `init` writes `version: 1`, `contentRoots: [/Game/]`, `tasks: {}` and `flows: {}`.

```yaml
ue-mcp:            # project and server config (reference below)
  version: 1
  contentRoots: [/Game/, /MyPlugin/]
  disable: [gas, networking, animation:epic]
  context: { strategy: micro }  # micro (default) | lean | full
  server: { mode: daemon }      # daemon (default) | in-process

tasks: {}          # custom flow-engine task definitions
flows: {}          # custom multi-step flows
plugins: []        # npm packages that inject new actions
```

| Top-level key | What it holds | Detailed in |
|---|---|---|
| `ue-mcp:` | Project and server config | [block reference](#ue-mcp-block-reference) below |
| `tasks:` | Custom flow-engine task definitions | [Flows](flows.md) |
| `flows:` | Custom multi-step flows | [Flows](flows.md) |
| `plugins:` | npm packages injecting actions into built-in categories (`name`, optional `version` range) | [Using plugins](plugins-using.md) |
| `sources:` | Other projects whose tasks and flows this one borrows, from git or a folder | [Sources](#sources) below |
| `guards:` | Project guards: deny or observe policies around actions | [Guards](guards.md) |
| `git_snapshot:` | Snapshot `Content/` and `Config/` before a flow and reset on failure | [Flows](flows.md#git-snapshot) |

## Config layering

`ue-mcp.yml`, its overlays and your user-global config are **deep-merged** into one effective config. Layers, lowest precedence first:

| Layer | File | Tracked? | For |
|-------|------|----------|-----|
| Built-in defaults | (shipped in the package) | - | The baseline every project starts from. |
| **User-global** | `~/.ue-mcp/config.yml` (or `UE_MCP_GLOBAL_CONFIG`) | No | Your defaults for every project on this machine, such as `context.strategy`. Same shape as the project file. |
| **Project** | `<project>/ue-mcp.yml` | **Yes** | The shared surface every collaborator gets. |
| Env overlay | `<project>/ue-mcp.{env}.yml` | Optional | Loaded when `UE_MCP_ENV` names it, or when a config layer sets `env:`. `UE_MCP_ENV=ci` loads `ue-mcp.ci.yml`. The variable wins and applies to every project the server drives. |
| **Local** | `<project>/ue-mcp.local.yml` | No (init git-ignores it) | Your overrides for this one project. |
| Env vars | `UE_MCP_CONTEXT_STRATEGY`, `UE_MCP_SERVER_MODE`, `UE_MCP_PORT` | - | Win over every file. |

**Merge rules.** Nested objects merge key by key, so a later layer setting `context.strategy` keeps its sibling keys. Arrays replace; put `__merge: append` on an override array to append to the base instead. A `null` in a later layer clears a value.

## Where each setting belongs

Every key is valid in every layer. The layer decides whether a value is shared with the team, personal, or tied to one machine.

| Setting | Usually lives in | Because |
|---|---|---|
| `version`, `contentRoots`, `http`, `tasks`, `flows`, `plugins` | **Project** `ue-mcp.yml` | The whole team needs the same value. |
| `context.strategy` | **User-global** or **local** | A token-budget preference that differs per person. |
| `disable`, `nativeTools` | Either | A project can ship a default (no GAS here), and anyone overrides it in their user or local layer. |
| `bridge.port` | **Project** for a team-wide known port; **local** for one machine | The client and the plugin read the same winning layer, so they agree either way. |
| `bridge.host`, `editor.*`, `pie.allowIgnoreBlueprintErrors` | **Local** | Paths, hosts and permission to skip a prompt are machine or personal facts. |

Machine **state** the tool writes for itself (installed-hook paths, feedback, dialog and playtest modes) is in no yml file. It lives in `~/.ue-mcp/state.json`; see [User-machine state](configuration.md#user-machine-state-ue-mcp).

## `ue-mcp:` block reference

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `version` | `1` | `1` | Schema version. A layer without it reads as 1. |
| `contentRoots` | `string[]` | init writes `["/Game/"]` | Content roots `asset(action="search")` searches when no `directory` is given, one root per page. Add plugin content roots here. |
| `disable` | `string[]` | `[]` | Categories turned off. A bare name is the whole category (not advertised; `feedback` here turns off the feedback tool). `<category>:epic` takes out only the actions wrapping Unreal's toolsets, `<category>:native` only ue-mcp's own. `project(set_category_enabled)` and `ue-mcp tools` write it. See [Turning categories and toolsets on and off](configuration.md#turning-categories-and-toolsets-on-and-off). |
| `nativeTools` | `object` | `{ enabled: true }` | Native (UE 5.8+ toolset registry) tools. `enabled: false` leaves only the `epic` gateway. `exclude` (`string[]`) is deprecated and read as `disable: [<category>:epic]` with a warning; the next `set_category_enabled` moves it. See [Native Epic tools](configuration.md#native-epic-tools). |
| `bridge` | `object` | port derived from the project path | `port` (integer `1-65535`) pins the editor bridge port; the client connects there and the plugin listens there. `host` (default `127.0.0.1`) is where the client reaches this project's bridge, the per-project form of `UE_MCP_HOST`. See [Pinning the port](configuration.md#pinning-the-port). |
| `editor` | `object` | the engine `EngineAssociation` names | Which engine this project uses. `path` is the editor binary and `buildToolPath` is `Build.bat` / `Build.sh`, the per-project forms of `UE_EDITOR_PATH` and `UE_BUILD_TOOL_PATH`. `launchArgs` is a list of extra arguments `start_editor` and `restart_editor` pass to the editor, `window` (`normal` or `offscreen`) and `ide` (`allow` or `none`) their default launch modes. See [Which Engine A Project Uses](configuration.md#which-engine-a-project-uses) and [How the editor is launched](configuration.md#how-the-editor-is-launched). |
| `env` | `string` | unset | Which `ue-mcp.{env}.yml` overlay this project merges. `UE_MCP_ENV` wins. |
| `http` | `object` | off | REST surface for the flow engine: `enabled` (bool), `port` (default `7723`), `host` (default `127.0.0.1`). Serves `GET /flows`, `GET /flows/<name>/plan`, `POST /flows/<name>/run` and the event stream `GET /flows/events` ([Live Observation](flows.md#http-and-live-events)). Every route needs the token, sent as `Authorization: Bearer <token>` or `X-UE-MCP-Token`; it is `UE_MCP_HTTP_TOKEN`, or a generated one written to `~/.ue-mcp/flow-http/<port>.token`. |
| `locking` | `object` | off | Per-asset locks for several agents on one editor. `enabled: true` wraps every mutating call in acquire and release, at the cost of two extra bridge calls; `ttlSeconds` (default 300) is how long a crashed agent's locks last. `asset(lock)`, `asset(unlock)` and `asset(list_locks)` work without it. |
| `disruption` | `object` | `{ mode: auto }` | Consent before a session stops, restarts, rebuilds or Live Coding patches an editor other sessions are using. `mode`: `auto` asks every other active session; `off` asks nobody. `idleSeconds` (default 180) is how long without a call makes a session answer go by itself; `requestTtlSeconds` (default 900) is how long a request stays open. See [Several Agents On One Editor](configuration.md#several-agents-on-one-editor). |
| `leases` | `object` | `{ mode: auto }` | Asset leases for several agents on one daemon. `mode`: `auto` honours `project(acquire_lease)` and, while more than one MCP session is connected, has each change take a lease on the paths it names; `on` does that for a single session too; `off` checks nothing. `ttlSeconds` (default 600) is how long a lease lasts. See [Several Agents On One Editor](configuration.md#several-agents-on-one-editor). |
| `pie` | `object` | `{ allowIgnoreBlueprintErrors: false }` | `allowIgnoreBlueprintErrors: true` pre-approves `editor(action="play_in_editor_ignore_blueprint_errors")`, which starts PIE with the unresolved-Blueprint-error prompt suppressed. Left off, each such launch waits for an MCP approval prompt. |
| `checkpoints` | `on`, `off`, bool or `object` | `off` | A shadow git history of every file written through ue-mcp, with per-file restore. The object form `{ enabled, largeFileBytes }` also sets the size (default 1 GB) above which a file is kept as a plain copy. See [Checkpoints](checkpoints.md). |
| `context` | `object` | `{ strategy: micro }` | `strategy: micro` puts everything behind one gateway tool (<!-- tax:micro -->~240<!-- /tax --> tokens); `lean` keeps the category tools and action names with signatures on demand (<!-- tax:lean -->~39k<!-- /tax -->); `full` lists one signature per action inline (<!-- tax:full -->~112k<!-- /tax -->). `UE_MCP_CONTEXT_STRATEGY` wins. See [Context strategy](configuration.md#context-strategy-full-lean-micro). |
| `server` | `object` | `{ mode: daemon }` | `mode: daemon` relays to the project's daemon; `in-process` runs the server in the process your MCP client launched. `UE_MCP_SERVER_MODE` wins. `waitForEditorSeconds` (default 60, `0` fails at once) is how long a daemon call waits for an editor that went away; `openBrowserOnCrash` (default false) opens the client UI when the editor crashes. See [The daemon](configuration.md#the-daemon). |
| `pluginConfig` | `object` | unset | Per-plugin settings keyed by plugin slug. `groups` turns a plugin's flow groups on or off. Written by `ue-mcp plugin config`. See [Configuring a plugin](plugins-using.md#flow-groups). |

A `.ue-mcp.json` from very old versions is migrated into `ue-mcp.yml` and `~/.ue-mcp/state.json` on first load and then removed.

## Sources

`sources:` borrows the tasks and flows of another project's `ue-mcp.yml`, from a git repository or a folder. Each entry names a source, and its flows and tasks are addressed as `<source>:<name>`:

```yaml
sources:
  studio:
    github: acme/studio-flows
    tag: v1.4.0
  shared:
    path: ../shared-flows

flows:
  nightly:
    steps:
      1: { flow: studio:bake }
      2: { task: shared:validate_assets }
```

| Key | Meaning |
|---|---|
| `path` | A folder, relative to the project folder. |
| `github` | `owner/repo` or a full URL. |
| `git` | Any URL `git fetch` accepts. |
| `ref`, `branch`, `tag`, `commit`, `release` | Pins a git source; at most one. `commit` is a full 40-character SHA. `release` (GitHub only) is `latest`, `latest_beta` or `previous`. Without a pin, the default branch. |
| `manifest` | The source's config file, relative to its folder. Default `ue-mcp.yml`. |

Exactly one of `path`, `github` and `git` is required. Source names match `[A-Za-z0-9_-]+`, and `host` is reserved.

**Adding a source means trusting its authors.** A source's tasks can run any command, so there is no switch that makes one safe to load. The control is pinning: commit the lockfile so every change to a source arrives as a diff to review, and run CI with `ue-mcp sources list --frozen`.

### What a source brings

A source's flows and tasks are read as they would be in its own project, then renamed: its flow `bake` is `studio:bake`, and a step in it naming `level.place_actor`, which the source does not define, runs the action of the project borrowing it. Flows keep `on_editor_loss`. The source's `ue-mcp:` and `project:` blocks are skipped. Its `plugins:` are skipped with a warning; install the plugins its flows need in this project. Its `guards:` and `git_snapshot:` are skipped with a warning too.

A task or flow in this project's config named `studio:bake` deep-merges over the source's, the way a later layer merges over an earlier one. A `${path.x}` written there still means this project's folder. Naming something the source does not define is an error that lists the closest names.

`${path.x}` in `ue-mcp.yml`, or any other layer including `~/.ue-mcp/config.yml`, resolves to `x` under the project folder, and inside a source to `x` under the source's folder. Neither can reach outside its folder. `${path.studio:x}` reaches a source's file from the project config, and `${path.host:x}` the project's file from a source.

### The lockfile and the cache

`ue-mcp-sources.lock` sits next to `ue-mcp.yml` and records the commit each git source resolved to. Commit it. A load resolves only entries that are missing, or stale because the source's URL, pin or `manifest` changed, and writes them; it touches no network when every entry is current. A new release under `release: latest`, or a branch that moved, is picked up only by `ue-mcp sources update`.

Fetched sources are kept in `.ue-mcp/sources/` under the project. The folder holds a `.gitignore` that ignores everything in it, and `init` and `ue-mcp sources update` also add it to the project's `.gitignore`. Authentication is whatever git is configured with, plus `GITHUB_TOKEN` (or `gh auth token`), which is sent only to github.com.

Sources load when the server starts. After editing `sources:` or running `ue-mcp sources update`, restart your MCP client. A source that cannot load is reported at startup and the server runs without sources; an entry such as `studio:bake` that overrides one of its flows is then ignored with a warning.

| Command | What it does |
|---|---|
| `ue-mcp sources list` | Each source, where it comes from, its pin and locked commit, and any warnings. It never writes the lockfile: a source missing from it, or stale, fails the command and points at `update`. |
| `ue-mcp sources update [name]` | Resolves every git source again, or only `name`, and writes the lockfile. |
| `ue-mcp sources list --frozen` | For CI: the same check, with no hint in the error. |

`ue-mcp doctor` reports a source that does not load against the committed lockfile.

### Local overrides

`sources:` in `ue-mcp.yml` and the env overlay are shared. In `ue-mcp.local.yml` and `~/.ue-mcp/config.yml` only `path` sources are allowed, and one with the name of a shared source replaces it on this machine, so you can run your own checkout of `studio`:

```yaml
# ue-mcp.local.yml
sources:
  studio:
    path: ../studio-flows
```

Every load warns that the local folder is in use instead of the locked commit, and the lockfile is left alone. A relative `path` in `~/.ue-mcp/config.yml` is relative to that file's folder. A later layer replaces a source of the same name whole rather than merging into it.

## See also

- [Configuration](configuration.md): MCP client setup, the daemon, the bridge, CLI commands
- [Flows](flows.md): the `tasks:` and `flows:` engine
- [Using plugins](plugins-using.md): installing the packages `plugins:` declares
