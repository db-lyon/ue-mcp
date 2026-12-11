---
description: "Installing and using Studio, the agent client that works inside Unreal Editor through ue-mcp: models, chat, approvals, checkpoints, playtests and settings."
---

# UE-MCP Studio

UE-MCP Studio is an agent that works inside Unreal Editor through ue-mcp's actions. You chat with it in a window beside the editor or docked in an editor tab, and it reads and changes your project with the same actions an MCP client gets. Studio is free and open source under the MIT license.

Studio comes in three parts:

- **The UE_MCP_Studio editor plugin**, from GitHub releases. It adds the **Studio** toolbar button, **Tools > UE-MCP Studio**, the **UE-MCP Studio** tab with the setup page and a status view, and the **UE-MCP Docs** tab. It starts the project's ue-mcp daemon.
- **ue-mcp and its bridge plugin.** The daemon runs the MCP server for the project, and the bridge plugin connects it to the editor.
- **The Studio extension**: the agent, its UI and `studio-window.exe`, Studio's own window. The ue-mcp daemon loads the extension and serves the UI.

Studio runs in a separate process from the editor, so the chat keeps working while the editor is busy. A long generation or a blocking call shows as "Editor busy" with a timer and a Stop button instead of freezing the chat.

Studio's window has four tabs: **Chat**, **Changes**, **Plugins** and **Settings**. **Feedback** and **Docs** are at the top right.

## Requirements

- Windows 10 or 11.
- Unreal Engine 5.7, 5.8 or 5.9. On macOS, Linux or an older engine, use ue-mcp from your own MCP client instead: see [Getting Started](getting-started.md).
- [Node.js](https://nodejs.org/) 22.19 or newer. The UE-MCP Launcher's setup offers to install the LTS release with winget. Otherwise install it from the Node.js website with its Windows installer, using the default options. When it is missing, Studio's setup page opens the Node.js download page. On an older Node.js, Studio runs every model on its own loop instead of the durable runtime, and the daemon log says why.
- ue-mcp 1.4.11 or later. Studio installs it.
- The Microsoft Edge WebView2 Runtime, which Windows 11 includes. On Windows 10, if it is not already installed, get the Evergreen Runtime from [Microsoft's WebView2 page](https://developer.microsoft.com/en-us/microsoft-edge/webview2/). Without it, Studio opens in your web browser instead of its own window.
- An internet connection, and an account or API key for at least one model provider (see [Models and accounts](#models-and-accounts)).

Studio's own setup does not compile anything: the Studio plugin release is already built, and Studio installs the bridge as prebuilt binaries for your engine. Visual Studio with the **Desktop development with C++** workload is needed only to build the bridge from source, for example when your project already has a source install of the bridge, which the editor builds when it starts. Get it from the [Visual Studio download page](https://visualstudio.microsoft.com/downloads/) and pick that workload in the Visual Studio Installer.

## Install

The recommended install is the UE-MCP Launcher:

1. Download `UE-MCP-Setup.exe` from [ue-mcp.com/downloads](https://ue-mcp.com/downloads) and run it. It installs for your Windows user without admin rights and checks for Node.js.
2. Close the project in Unreal.
3. In the Launcher, pick the project from the list of your Unreal projects and choose **Add Studio**.

The Launcher also launches the editor, opens each project's Studio, shows what has an update, and lists the daemons running with their logs. See [UE-MCP Launcher](#ue-mcp-launcher).

**Add Studio** runs `npx ue-mcp install studio`, which you can also run yourself in the project folder, the one holding the `.uproject`, with the project closed. Name the `.uproject` after `studio` to run it from anywhere else.

Either way, the project gets the Studio editor plugin for its engine in `Plugins/UE_MCP_Studio`, Studio itself in `%USERPROFILE%\.ue-mcp\extensions`, and, if the project is not set up for ue-mcp yet, the bridge plugin as prebuilt binaries and `ue-mcp.yml` with the same defaults as `npx ue-mcp init --yes`. Every download is checked against its SHA-256.

Then open the project, and open Studio with the **Studio** toolbar button or **Tools > UE-MCP Studio**. The console command `Studio.Open` does the same.

To install by hand instead, download `UE_MCP_Studio-<version>-UE<engine>-Win64.zip` for your engine from the [latest release](https://github.com/db-lyon/ue-mcp-studio-plugin/releases/latest) of the Studio plugin, unzip it into your project's `Plugins/` folder so that `Plugins/UE_MCP_Studio/UE_MCP_Studio.uplugin` exists, and open the project. Studio sets up the rest on first start.

## First start

### Consent

The first time you open Studio, the **UE-MCP Studio** tab asks **Allow Studio to install its parts?** Nothing is downloaded or installed until you choose **Allow**. **Not now** closes the tab and records nothing, so Studio asks again the next time you open it.

The prompt lists each part and the folder it goes to:

| Part | Where it goes | Downloaded from |
|---|---|---|
| The UE-MCP bridge plugin | `<YourProject>/Plugins/UE_MCP_Bridge` | GitHub releases of ue-mcp |
| The ue-mcp server, run with `npx` | npm's cache, `%LOCALAPPDATA%\npm-cache\_npx` | registry.npmjs.org |
| The Studio extension | `%USERPROFILE%\.ue-mcp\extensions`, one `studio@<version>` folder per version | GitHub releases of ue-mcp-studio |
| Studio's window app | `%USERPROFILE%\.ue-mcp\studio\window` | Part of the Studio extension |

Your answer is kept per user in `%USERPROFILE%\.ue-mcp\studio\consent.json`, so you are asked once on each machine.

### Setup page

After **Allow**, the tab shows the setup page with three steps.

1. **Dependencies.** Without Node.js, the page offers **Download**, which opens the Node.js download page in your browser, and **Check again** for when the installer has finished.
2. **Bridge.** A page for each group of choices, the same choices `npx ue-mcp init` makes, then **Review and install**. Every choice can be changed later.
    - **Project**: the project, its engine, the bridge port and the installed bridge version. Studio installs prebuilt binaries.
    - **Tools**: the tool categories to turn on. `project`, `editor`, `reflection` and `feedback` are always on.
    - **Native tools**, on Unreal Engine 5.8 and later: whether to offer the engine's own MCP tools as actions in the matching categories, and in which categories.
    - **Context**: how much of the tool surface an agent sees at the start of a session: `micro` (recommended), `lean` or `full`.
    - **MCP clients**: other MCP clients found on this machine to connect as well. A client whose config applies to every project is never chosen for you.
    - **Agent**: **Report ue-mcp gaps**, with its [feedback mode](#feedback), and an optional GitHub sign-in so issues are filed as your account. Without the sign-in, issues are filed anonymously on your behalf.
    - **Review**: every choice, each with **Change**.

    **Install** runs `ue-mcp init` with those choices. It installs the bridge plugin, enables the plugins it needs in your `.uproject` (`UE_MCP_Bridge`, `PythonScriptPlugin` and the engine plugins its tool categories use), creates `ue-mcp.yml` in the project folder, and adds `ue-mcp.local.yml` to `.gitignore`. The bridge loads without a restart when every engine plugin it needs is already loaded; otherwise the page asks you to restart the editor once. If the project is already set up, each page starts from its current choices.
3. **MCP server.** The plugin downloads the Studio extension and starts the project's ue-mcp daemon. This can take a few minutes the first time.

Progress is written to `<YourProject>/Saved/Logs/UE_MCP_Studio.log`, and the page shows that path.

Once the daemon is up, the tab shows the status view: the daemon's ue-mcp version and port, whether the editor is connected to Studio, whether the window is open or docked, and whether updates are ready. From then on the plugin starts the daemon with the editor. The daemon keeps running after the editor closes.

## Models and accounts

Pick a model in the chat box, or under **Settings > Agents**. **Settings > Models & accounts** connects the vendors. Each vendor connects through its own sign-in where one is offered, and through your API key where it is not.

| Vendor | Sign-in | API key |
|---|---|---|
| Anthropic | Your Claude Code login | Yes |
| OpenAI | **ChatGPT** | Yes |
| Google | None | Yes |

<img src="images/studio-settings-models.webp" alt="Studio Settings on Models and accounts: the Claude sign-in marked signed in from Claude Code, the ChatGPT sign-in button, the Anthropic, OpenAI and Google API key rows, an empty Custom endpoints card, and the route order with the route each model runs on" style="max-width:100%">

- **Claude.** Studio has no Claude sign-in of its own. Sign in with Claude Code by running `claude /login` in a terminal, and Studio picks up that login on its own. Claude models then run on your Claude plan. Studio reads the login through Anthropic's Claude runtime, which it downloads unmodified from npm the first time it needs it and checks against the registry's hash. Studio never reads or stores your Claude credentials. If Claude Code is not installed, Studio shows a command that runs the same login from its copy of the runtime.
- **ChatGPT.** **Sign in to ChatGPT** opens the sign-in in your browser. OpenAI models then run on your ChatGPT plan.
- **API keys.** **Add key** saves a key for Anthropic, OpenAI or Google. Keys are kept on this machine, in `%USERPROFILE%\.ue-mcp\studio\keys`, and every project uses them.
- **Custom endpoints.** **Add endpoint** adds any OpenAI Chat Completions server, on your machine or hosted: a name, a base URL, an optional key, and the models it lists at `/models`. You can type in models it does not list.
- **Route order.** When a sign-in and a key can both run a model, **Sign-ins first** (the default) or **Keys first** decides which is used, and the other is the fallback. The **Models** table shows each model's routes and the one it runs on.

Sign-ins and keys are kept in `%USERPROFILE%\.ue-mcp\studio` and shared by every project.

### Plan usage and spend

The context meter's details show, for a Claude or ChatGPT sign-in, how much of each plan limit is used and when it resets. The figures come from what the service sends with its replies. Studio never asks a service for usage, so a reading is as recent as the last reply. Above the chat box, a warning names the fullest limit from 80% used and turns red from 95% or once a limit has stopped a request. A limit-reached error says when the limit resets where the service said so. ChatGPT's usage headers are not confirmed against a live reply yet, so until a reply carries them the panel says the reading is unconfirmed.

An API key or custom endpoint has no plan limit. Its details show spend per day for the last month, from the token counts the provider reports. A cost the provider sent is shown as reported. Without one, the figure is an estimate at list price and is labelled as one.

## Chat

The agent works in the editor through ue-mcp, and on your machine through Studio's own tools: `shell` (Git Bash when Git is installed, otherwise PowerShell), `read_file`, `write_file`, `edit_file`, `glob`, `grep` and `web_fetch`, plus the model provider's own web search where the route has one. Commands run in the project folder, and relative paths start there.

The chat box has the model and effort pickers, **Checkpoints** and **Attach**. Enter sends, and Shift+Enter starts a new line. While a turn runs, Enter sends the next message at once, on every route. The reply in progress stops with what it has written so far kept, a tool call in progress finishes first, and the model reads your message before it continues. `/` commands wait for the end of the turn. **Stop** ends the turn.

### Agent, Plan and Ask

The mode switch in the chat box sets how a session acts. Each session keeps its own mode, and a new session starts in **Agent**.

- **Agent** changes the project, the editor and files, asking first where your [approvals](#approvals) say to.
- **Ask** only reads. A call that would change the project, the editor or a file is refused, and the agent answers from what it can read and says what it would change. ue-mcp refuses editor changes again on its side, so no route around the refusal exists. A refused call shows **Switch to Agent** beside it.
- **Plan** reads as Ask does while the agent looks around, then proposes a numbered plan of up to 30 steps. Edit the steps, ask for changes in the chat, or approve it. Approving switches the session to Agent, and the agent carries out the plan, ticking each step as it goes. Every client shows the same checklist.

When the agent has several open decisions, it asks them on one question card: up to eight questions, each with its options and the agent's recommendation where it has one, and some that take several choices or your own words. Answer some now and leave the rest on the card. Your later answers reach the agent as a message, and cards left open survive a restart of the daemon.

### Mentions

Type `@` and a name to mention an asset, a level actor or a project file. The menu shows each match with its type and path. `@asset:`, `@actor:` and `@file:` narrow it to one kind. A picked match goes into the message with its full path, so the agent can act on it without searching. Actors need the editor running; without it, assets are found from the files on disk.

<img src="images/studio-mention-menu.webp" alt="The mention menu open over the chat box for @Door, listing two C++ files, three assets and a level actor, each with its type and path" style="max-width:100%">

### Commands

Type `/` at the start of a message for the command menu.

- `/action` runs one ue-mcp action directly, named as `category.method`, for example `/action level.get_outliner`. The menu completes the name, and a form asks for its parameters. Your approval settings still apply, so an action that deletes or overwrites can stop at an approval card.
- `/flow` runs one of the project's [flows](flows.md), with a form for its inputs.
- `/compact` summarizes the conversation to free context; the transcript stays as it is.

### Export a chat

**Export**, in a session's menu in the session list, saves the chat as a file:

- **Markdown**, to read or paste into a bug report: the model, times and tokens, then each message and tool call with its input, output and duration. Each subagent's thread is its own section, linked from the call that started it.
- **JSON**, with everything the session keeps: messages, tool calls with their inputs and outputs, timings, the model, tokens and every subagent's thread.

API keys and tokens are replaced with `[REDACTED]` in both. **Leave out file contents** replaces what the agent read and wrote to files with their length. On a phone, the file is saved to a folder you pick or shared to another app.

### Subagents and the Worker

The agent can hand parts of a task to subagents. Each one shows in the chat with its state, and **Open thread** shows its messages and calls. Under the chat box, the thread list shows the main agent and each subagent with the tokens it has spent this session.

The Worker is Studio's built-in subagent. **Settings > Agents > Worker** sets its model and effort, each **Same as main agent** by default, and when it starts: **When you ask** or **When work splits into independent parts**.

The Worker's model can be from any vendor you have connected, not only the main agent's. A Worker on another vendor's model runs on that vendor's own sign-in or key, so a Claude main agent can hand bounded jobs to a ChatGPT Worker and the usage of both plans counts. A subagent defined by a project file that names its own model keeps that model.

- **Models the agent may choose** is a list you add models to from any vendor. With it, the agent picks a model for each subagent it starts. A model that is not on the list, or that no sign-in or key can run, is refused with the reason.
- **Scope** is **Editor and files** or **Files only**. A files-only subagent has no ue-mcp or editor tools, and an editor call it still makes is refused. When the setting is **Files only**, every subagent is files only. With **Editor and files**, the agent chooses the scope for each subagent.

## Approvals

Reads, searches and fetches run without asking. **Settings > Approvals & review > Ask first** sets, for each kind, whether an agent asks first:

| Kind | Choices |
|---|---|
| Shell commands | **Ask**, **Allow in project** or **Allow anywhere** |
| File changes | **Ask**, **Allow in project** or **Allow anywhere** |
| Restart or rebuild the editor | **Ask** or **Allow** |
| ue-mcp actions that delete or overwrite | **Ask** or **Allow** |

**Allow in project** writes and edits files inside the project folder without asking. For shell commands it reads the command line: a command runs without asking when it changes nothing outside the project folder. It asks when the command writes to or names a path outside the folder, redirects output outside it, or runs a script, Python, Node or another shell, since their code can open files anywhere. Commands that only read, such as `grep` or `ls`, may name paths outside the project. A path a command stores in a variable is read where the variable is used. The approval card says why it asked. The rule does not sandbox the programs a command starts; confining them takes a separate Windows user with access only to the project.

**Count the engine folder as the project**, under the rule, lets commands and file changes in the project's `Engine` folder run without asking too. Studio finds the folder the way the editor does, and the setting shows it. When Studio cannot find one, the switch is off.

**Allow anywhere** never asks. A new install asks for all four kinds. The choices are kept per project and apply to every agent. All other ue-mcp actions run without asking.

<img src="images/studio-settings-approvals.webp" alt="Studio Settings on Approvals and review: the Ask first rows for shell commands, file changes, restarting the editor and ue-mcp actions that delete or overwrite; Feedback reports; Editor dialogs; and the Review each turn switch" style="max-width:100%">

A call that asks waits in the chat, showing the command, the diff or the action, until you choose:

- **Allow** runs this one call.
- **Allow for this session** runs it and stops asking for that kind of call for the rest of the session.
- **Deny** does not run it, and the agent is told you declined.

Stopping the turn while a call waits answers it as stopped, and it does not run.

[Security](security.md) covers what runs on your computer and what leaves it.

### Editor dialogs

An editor call waits while a dialog it opened is unanswered. **Settings > Approvals & review > Editor dialogs** sets who answers it:

- **Show in Studio**: a card in the chat with the dialog's buttons. **If unanswered** sets what happens when you do not answer: **Keep waiting**, **Hand to agent** or **Press Cancel or Keep**, after the minutes you set. The window flashes when Studio is not focused.
- **Agent answers**: the agent picks the answer. An answer that discards work waits 10 seconds for you to override it.
- **Leave in editor**: the turn waits until you answer in the editor.

## Turn review and checkpoints

With **Settings > Approvals & review > Review each turn** on, which is the default, Studio takes a checkpoint before and after each turn. Edits apply to the project as the agent makes them. After a turn that changed files, a card in the chat lists each change by type, with **Keep** or **Revert** for each, and **Keep all** or **Revert all** for every file still pending. **Undo revert** puts a reverted change back. A file you edited after the agent shows as a conflict, and reverting it asks you first.

- **Assets** show Unreal's own diff of the two versions: what was added, removed or changed, with the values before and after, and a picture of each version where the editor can render one.
- **Blueprints** also show a Blueprint diff of their graphs, components, variables and defaults.
- **Open in Unreal diff** opens the engine's own diff of the asset in the editor.
- **Text files** show a line diff.

<img src="images/studio-review-blueprint.webp" alt="A turn review card with a Blueprint opened: pictures before and after, then the Blueprint diff listing an added Branch node, an added Print String node with its values, a changed component property, an added variable and changed defaults, with Open in Unreal diff, Keep and Revert" style="max-width:100%">

**Checkpoints**, in the chat box, opens the session's checkpoint timeline. **Restore to here** puts the project's changed files back as they were at that checkpoint, and **Undo** reverses the restore. **Review this session's turns** there turns review on or off for one session, overriding the setting.

The checkpoints are ue-mcp's. See [Checkpoints](checkpoints.md) for where they are kept.

## Changes

The **Changes** tab lists every file and asset the project's sessions have changed, grouped by session, with each change's diff. A file more than one session changed says which others did, under **Also changed by**.

**Revert this session's changes** first shows what it would put back and what it would leave alone, such as a file another session or you changed afterwards. Confirm to revert, and the rest of the project stays as it is.

## Playtests

Studio draws the [Playtest Hub](hub.md) on its **Playtests** tab, which shows once **Settings > Experiments > Playtest Hub** is on. The hub's clips, arrangements and suites are files in the project, and Studio reads and writes them through the daemon, so an agent working with the hub actions and you in Studio change the same files.

- **Arrangements** lists every arrangement with its level, tracks, checks, regions and how its test did last. An arrangement opens as a timeline: the named regions above the tracks, one track per player (the editor's player or a remote client) with its clips, and the Checks track below them. Drag clips from the **Clips** drawer onto a track, and drag a clip, check or region to move it.
- The Checks track holds checks in four modes: **By the end**, **Throughout**, **Hold until true** and **Manual verdict**. Select one to edit what it reads or, for a manual check, what to look at.
- **Run** plays the arrangement, and a region plays on its own from its inspector. While it runs, each check shows its result and a manual check waits with **Pass** and **Fail**.
- A clip opens as a piano roll of its Input Action lanes. A clip has no checks: they belong on an arrangement's Checks track.
- **Suites** groups tests, an arrangement or one of its regions, and nests suites. Each shows its health, pass rate and pass-rate history, with **Run suite**. A test can be marked flaky, or quarantined so it runs without counting toward the suite's health.
- **Runs** shows what plays now, the queue behind it, and the recent runs.

While the hub holds the editor, a bar on every tab says so, with **Release the editor**. Studio for Android does not show the Playtests tab.

## Docked or window

Studio opens in its own window. The window stays above the editor while either is in front, minimizes and restores with it, and remembers its place for each project.

**Dock in editor**, in Studio's header or in the **UE-MCP Studio** tab, shows Studio in that tab instead, beside Details by default. Docked, it is still its own process, held over the tab: it moves, resizes, floats and hides with the tab like any other panel. **Open as window** brings it back out. The choice is kept per project. When the tab is part of your saved editor layout, Studio appears in it on editor start.

### Ask Studio from the editor

- **Ctrl+Alt+Space**, or **Ctrl+Alt+right-click** over the level viewport or a graph, opens a one-line prompt at the cursor that starts a new Studio session. It carries what is under the cursor as context. The shortcut can be changed in **Editor Preferences > Keyboard Shortcuts** under **Ask Studio**.
- **Chat about this**, in the context menu of selected actors or assets, opens the same prompt with them as context.

<img src="images/studio-ask-prompt.webp" alt="The Ask Studio prompt over a selected actor in the level viewport, with a reply explaining why its material looks washed out, and the Continue this thread and Close buttons" style="max-width:100%">

<img src="images/studio-ask-graph.webp" alt="The Ask Studio prompt over a Transform Points node in a PCG graph, with a reply about the rotation range of the points it outputs, and the Continue this thread and Close buttons" style="max-width:100%">

The prompt shows the reply, with **Continue this thread**, which opens the session in Studio.

## Settings

| Section | What it holds |
|---|---|
| **General** | Your ue-mcp **Account**, the theme (**ue-mcp**, **Editor orange** or **Editor**) and the **Updates** card. |
| **Notifications** | Which events notify you, what a notification shows, quiet hours and muted sessions, for this device. |
| **Remote control** | The switch, pairing codes, paired devices and the PIN lock. See [Remote control](remote-control.md). |
| **Agents** | The main agent's model and effort, the screenshot size shown to agents, the **Worker**, and **Project agent files**: whether agents read the instructions, subagents and skills in the project and your home folder, with a read-only list of them. |
| **Models & accounts** | Sign-ins, API keys, custom endpoints and the route order. |
| **Approvals & review** | **Ask first**, **Feedback reports**, **Editor dialogs** and **Review each turn**. |
| **Project** | Whether the project's ue-mcp setup is ready, with what needs attention; the context strategy other MCP clients load; the MCP clients configured; the setup pages; the bridge plugin's version and install; **Sessions**, with where they are kept, export and import, and automatic backups; and `ue-mcp.yml` under **Advanced**. |
| **Diagnostics** | The editor and daemon status, and recent daemon events. |

The **Account** card in **General** signs in to your UE-MCP account. You create the account with an email address, which gets a one-time code by email and has no password, or with GitHub. Either can be linked to the account later from **Settings > General > Account**. The [Remote plan](remote-control.md) belongs to the account.

**Settings > Project > Sessions** shows the folder that holds the project's sessions. **Export all sessions** writes them all into one file, and **Import sessions** reads such a file back, on this computer or another. An import never overwrites: a session already here is skipped, and one whose id another session holds comes in under a new id. **Automatic backups** write that file into a folder you choose, such as a synced drive, as often as you set, keeping the newest few. The file holds the sessions as they are, so keep it private; to share a chat, use [Export](#export-a-chat).

The **Plugins** tab lists the project's ue-mcp [plugins](plugins.md), with update and remove, and the registry's catalog to install from. Changes load when the daemon restarts.

## Remote control

Remote control lets you use Studio from a phone or another computer, paired with this computer by QR code. It needs the Remote plan. Type `/remote` in a chat to start. See [Remote control](remote-control.md).

## Updates

- **Studio, the editor plugin, the bridge plugin and ue-mcp** update in the app. The **Updates** card in **Settings > General** says whether an update is available, and **Update** installs everything that is ready. **Details** lists Studio, the editor plugin, the bridge plugin and ue-mcp with the installed and latest versions. The editor plugin also checks for a newer Studio each time the editor starts and hands it to the same updater.
- An update that restarts ue-mcp or the editor waits until no turn is running. **Restart now** installs it at once and stops the turn.
- **Channel** picks **Stable** or **Beta**. Beta also takes prereleases, for testing. The channel is kept per user.

### Studio versions per project

Each project keeps its own Studio version, so updating Studio in one project does not change another. When another project has installed a newer Studio, a notice says so, with **Update this project**, which moves this project to that version and restarts its daemon, and **Keep**, which keeps the current version and hides the notice until a newer version arrives.

<img src="images/studio-version-notice.webp" alt="The notice above the chat: Studio 0.1.25 was installed by another project, this project uses 0.1.23, with Update this project and Keep 0.1.23" style="max-width:100%">

## UE-MCP Launcher

The UE-MCP Launcher lists the Unreal projects on this computer and runs what belongs to the computer rather than one project.

- **Projects** lists the projects Unreal has opened. **Add project** adds another by its `.uproject`, and dropping a `.uproject` on the window does the same. **Add Studio** sets a project up.
- **Updates**, at the top of the list, is one table of the projects that are behind on the bridge plugin, Studio or the editor plugin. **Update all** updates them one at a time: a project with Studio updates in its own Studio, which waits for running turns, and one without runs `ue-mcp update`, skipped with the reason while Unreal has it open.
- A project's page shows its versions, its bridge install, its daemon with the log, and **Health**: each editor instance with its bridge port and state, the newest crash Unreal wrote with its message, and **Diagnostics bundle**, which zips the logs, the newest crash and ue-mcp's reports for a bug report, with the daemon's token removed.
- **Settings > Notification area** keeps the Launcher in the notification area when its window closes, and starts it with Windows. The icon counts the daemons running, and its menu opens any project's Studio.
- **Settings > Remote control** shows, for the whole computer, each project's remote control, the paired phones and browsers with **Revoke**, and **Pair a phone or browser**. A pairing reaches every project here whose remote control is on.

## Feedback

**Feedback**, at the top right of Studio, files **Report a problem** or **Suggest an idea** as a GitHub issue on Studio's tracker. You need no GitHub account. The report can include the installed versions, engine, OS and model. If the feedback service cannot take it, the report opens on GitHub filled in, to send from there.

Agents can also report gaps they find in ue-mcp as GitHub issues on ue-mcp. Your project name, its folder paths and your username are removed from every issue first. **Settings > Approvals & review > Feedback reports** turns this on or off, and **Filing** sets how reports are filed:

- **Ask**: edit, approve or discard each report in the chat.
- **File automatically**: reports go straight to GitHub. The setup page recommends this mode.
- **Hold**: reports wait for you to review them with `npx ue-mcp feedback review`.

Turning reports on or off restarts ue-mcp. See [Feedback](feedback.md).

## Uninstall

1. Close Studio, then stop the project's daemon, which keeps running after the editor closes. From the project folder:

    ```bash
    npx ue-mcp daemon stop
    ```

2. Disable **UE-MCP Studio** in **Edit > Plugins** for each project that uses it, then close the editor.
3. Delete `<YourProject>/Plugins/UE_MCP_Studio`, `<YourProject>/Plugins/UE_MCP_Bridge` and `<YourProject>/Saved/UE_MCP_Studio`, and remove the `UE_MCP_Bridge` and `UE_MCP_Studio` entries from the `Plugins` list in your `.uproject`. Delete `ue-mcp.yml` from the project folder if you do not use ue-mcp otherwise.
4. Delete Studio's per-user folders:
    - The `studio` and `studio@<version>` folders in `%USERPROFILE%\.ue-mcp\extensions`: the Studio extension.
    - `%USERPROFILE%\.ue-mcp\studio`: the window app, the Claude runtime, the ChatGPT sign-in, API keys, custom endpoints, the update channel and the consent record.
    - `%USERPROFILE%\.ue-mcp\data`: per-project data, including Studio's settings and sessions.
    - `%USERPROFILE%\.ue-mcp\daemons`: the daemons' discovery files.

    If you do not use ue-mcp for anything else, delete all of `%USERPROFILE%\.ue-mcp`.
5. Optionally, delete npm's `npx` cache at `%LOCALAPPDATA%\npm-cache\_npx`. It holds the ue-mcp package and anything else you ran with `npx`.

## Source

- Editor plugin: [db-lyon/ue-mcp-studio-plugin](https://github.com/db-lyon/ue-mcp-studio-plugin)
- Studio extension: [db-lyon/ue-mcp-studio](https://github.com/db-lyon/ue-mcp-studio)
- ue-mcp and the bridge plugin: [db-lyon/ue-mcp](https://github.com/db-lyon/ue-mcp)
