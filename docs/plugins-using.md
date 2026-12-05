---
description: "Installing, updating, removing and inspecting plugins in a project, and how ordering and name collisions resolve."
---

# Using plugins

Installing, configuring and managing plugins in a project. To write one, see [Authoring a plugin](plugins-authoring.md).

## Commands

| Command | What it does |
|---------|--------------|
| `ue-mcp plugin install <name> [--version x.y.z]` | Install a plugin. |
| `ue-mcp plugin update [name] [--version x.y.z]` | Move one or every declared plugin to a version. |
| `ue-mcp plugin uninstall <name>` | Remove a plugin. Alias `remove`. |
| `ue-mcp plugin list` | List the plugins declared in `ue-mcp.yml`. |
| `ue-mcp plugin config <name> [...]` | Turn a plugin's flow groups on or off. |

Each takes `--editor <name-or-path>` to pick the project when the server drives several editors.

## Installing

```bash
ue-mcp plugin install <name>
```

`<name>` is a registry slug or an npm package name. A slug such as `meshy` is resolved to its package (`ue-mcp-meshy`) through the registry; any other name is passed to npm as is. The command:

1. Runs `npm install --save <package>` (and `npm init -y` first when the project has no `package.json`).
2. Validates the manifest: `actionPrefix`, every `inject:` target is a built-in category, no injected action or provided category collides with a built-in, `minServerVersion`, and `nativeModule.minBridgeApi` against the deployed bridge. Any failure stops the install.
3. Warns when the plugin's `uePluginDependency` is not enabled in the `.uproject`.
4. Adds `- name: <package>` to `plugins:` in `ue-mcp.yml`, with `version:` when `--version` was given.
5. Deploys the native module, if any, to `Plugins/<uePluginName>/` and prints `REBUILD REQUIRED`.
6. Copies the plugin's skills into `.claude/skills/`.

Restart your MCP client afterwards. Plugin actions appear on the next server start.

To install by hand, run `npm install --save <package>` and add the entry to `ue-mcp.yml` yourself. The plugin's skills then arrive on the next `ue-mcp plugin update`, `ue-mcp init` or `ue-mcp deploy`.

## Updating

`ue-mcp plugin update [name] [--version x.y.z]` moves each declared plugin (or just `name`) to the given version, or to the newest published one, including across a minor version a caret range would not cross. A plugin whose package, `ue-mcp.yml` pin or deployed native module is behind goes through the install path again: npm, the pin (kept only if the entry was pinned), the native module with files the new version dropped removed, and skills. It ends by saying whether the UE project needs a rebuild and whether the MCP client needs a restart, and fails if any step did not complete.

## Removing

`ue-mcp plugin uninstall <name>` refuses while an editor has the project open. Otherwise it runs `npm uninstall`, then removes the plugin's native module folder under `Plugins/` (source, Binaries and Intermediate), its entry in the `.uproject`, its skills and its `ue-mcp.yml` entry. The actions are gone on the next server start.

## The `plugins:` array

```yaml
plugins:
  - name: ue-mcp-perforce
  - name: some-other-plugin
    version: "^0.2.0"     # optional npm semver range
```

`plugins:` can appear in every config layer, and the server loads all of them. An entry in a stronger layer adds a plugin or replaces the `version` a weaker one asked for: `ue-mcp.local.yml` beats `ue-mcp.{env}.yml`, which beats `ue-mcp.yml`, which beats `~/.ue-mcp/config.yml`. So you can try a newer range on your machine without changing the team's file:

```yaml
# ue-mcp.local.yml
plugins:
  - name: ue-mcp-perforce
    version: "^0.4.0"
```

`ue-mcp plugin install` and `uninstall` edit `ue-mcp.yml` only.

Each entry resolves under the project's `node_modules/`. Without `version`, whatever is installed loads. With it, an installed version outside the range keeps the plugin from loading and says which range it asked for. A range is an exact version, `^`, `~`, `>=`, `>`, `<=`, `<`, `x` or `*`, comparators separated by spaces (all must hold) or by `||` (any one), with npm's rule that a prerelease matches only a range naming a prerelease of the same version. Order decides collisions; see [Ordering and collisions](#ordering-and-collisions).

## Inspecting

| Action | Returns |
|--------|---------|
| `plugins(action="list")` | `pluginCount`, `active`, and per plugin: name, version, prefix, `status`, `statusReason`, `degraded`, categories, injected and provided action counts, flow count, `uePluginDependency`, `uePluginPresent`. |
| `plugins(action="describe", name="<package>")` | The same for one plugin, plus `minServerVersion`, the injected and provided action names, knowledge files, flows, and the package and manifest paths. |

Both reflect what the running server loaded. See [Troubleshooting](plugins-troubleshooting.md).

## Flow groups

A plugin's flows are grouped by the name prefix before the first underscore (`niagara_fire` is in `niagara`), unless a flow sets `group:`. Groups are on unless turned off:

```bash
ue-mcp plugin config recipes --list-groups          # groups, on or off, and which layer set each
ue-mcp plugin config recipes --disable gas,material
ue-mcp plugin config recipes --enable niagara
ue-mcp plugin config recipes                        # interactive menu
```

`<name>` is the package name or its slug (the package name without `ue-mcp-`). The toggles are stored under the `ue-mcp:` block and merge across the config layers:

```yaml
ue-mcp:
  pluginConfig:
    recipes:
      groups:
        gas: false
        material: false
```

| Flag | File | Scope |
|------|------|-------|
| none | `~/.ue-mcp/config.yml` | you, every project |
| `--local` | `ue-mcp.local.yml` | you, this project |
| `--project` | `ue-mcp.yml` | the team, this project |

The user-global layer is the weakest, so a project can turn a group back on with `--local`. Plugin flows load at server start, so restart the MCP client after a change.

## Plugin config

A plugin that declares `config:` defaults in its manifest can be overridden per project. Put the overrides beside `groups`, under the plugin's slug:

```yaml
ue-mcp:
  pluginConfig:
    tripo:
      model: v3
      limits:
        maxFaces: 50000
```

The layers merge as for `groups`, with the user-global file weakest. A plugin task then sees the defaults with these values over them: objects merge, arrays and scalars replace, and `null` removes a key. Restart the MCP client after a change.

## Host UE plugin dependencies

A manifest can name one Unreal plugin it needs:

```yaml
uePluginDependency: SomePlugin
```

The value is the `.uplugin` name as it appears in `Plugins[].Name` in the `.uproject`. The server reports whether it is enabled as `uePluginPresent` on `plugins(action="list")`. The check does not stop the plugin loading; its actions fail at call time until the Unreal plugin is enabled and built.

To enable it:

1. Add `{ "Name": "SomePlugin", "Enabled": true }` to the `.uproject`'s `Plugins` array, or put the plugin's source under `Plugins/SomePlugin/`.
2. Build the project (`ue-mcp build`).
3. Restart the editor, then check `uePluginPresent: true`.

## Ordering and collisions

- A plugin action never replaces a built-in. A collision is skipped with a warning and the built-in stays.
- Between plugins, the entry listed first in `plugins:` wins, for injected actions, provided categories, task names and flow names. The order is `ue-mcp.yml`'s, then each plugin only another layer names. A task name a later plugin also uses is warned about at startup and stays the first plugin's; a plugin task never takes a built-in task's name.
- Each plugin also loads as a [source](config-file.md#sources) named after its package, so its tasks have a second name that never collides: `ue-mcp-meshy:meshy.generate`, or `studio-ue-mcp-foo:foo.bake` for `@studio/ue-mcp-foo`. That name always runs that plugin's class, so a flow step can use it to pick one plugin's task when two share a name. A plugin's own flows and guards use it on their own when the plain name belongs to another plugin. A flow whose name an earlier plugin took runs as `<source>:<flow>` too, and the plugin's own flows that call it follow it there.
- Two packages whose names fold to the same source name (`@a/b-c` and `a-b-c`) cannot both load: the later one is skipped with a reason. When `sources:` already has a source of that name, the plugin loads as `<name>-plugin` instead, with a warning.
- A plugin that fails a package-level rule is skipped entirely and the others keep loading. A failure confined to one action, handler, flow, task or knowledge entry drops only that unit; see [Validation rules](plugins-troubleshooting.md#validation-rules).

## Over the daemon

The project's daemon exposes the same operations over HTTP, running the CLI commands above one at a time:

| Route | |
|-------|---|
| `GET /v1/plugins` | Declared plugins: version, pin, status, categories, problems. |
| `GET /v1/plugins/catalog` | The registry's published plugins. |
| `POST /v1/plugins/install` | Body `{ name, version? }`. |
| `POST /v1/plugins/uninstall` | Body `{ name }`. |
| `POST /v1/plugins/update` | Body `{ name? }`. |
| `GET /v1/plugins/ui` | Each active plugin's views and row buttons, and the sandbox proxy page to render views in. |
| `GET /v1/plugins/ui/view` | Query `?uri=ui://<prefix>/<view>`. The view's HTML and `_meta.ui`, with an `ETag`. |
| `POST /v1/plugins/ui/call` | Body `{ uri, action, args? }`. One call from a view, to its own plugin's `app` actions only. |

A change takes effect when the server restarts, which the response says with `restartRequired`.
