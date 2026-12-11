---
description: "Recording, replaying and observing Play-In-Editor sessions with the pie tool, driving input on any player, and running multiplayer acceptance scenarios."
---

# PIE testing

The `pie` tool records, replays and observes Play-In-Editor sessions, drives input on any player, runs multiplayer acceptance scenarios and turns a recording into a test that verifies a fix. It is built into ue-mcp. Starting PIE itself is `editor(play_in_editor)`.

## Where PIE plays

Every PIE launch the bridge makes (`editor(play_in_editor)`, `replay_run`, `test_run`, Playtest Hub runs, acceptance runs and the PIE Studio panel buttons) plays where the editor's Play button would: the play mode last chosen in the Play menu, which is the active level viewport by default. `editor(configure_pie, playMode=viewport|new_window|standalone)` changes it for the Play button and the bridge alike, and `editor(get_pie_config)` reads it. With no visible level viewport the engine opens a new window instead. Standalone runs the game as a separate process with no PIE world in the editor, so actions that drive the PIE world play in the viewport when it is set. Each launch reports `playMode`, `playModeRequested` and, when they differ, `playModeNote`.

For playtests built from recorded clips, with automatic and manual checks, see [Playtest Hub](hub.md).

Three systems run independently and can all run in the same PIE session:

1. **Record** captures inputs and pawn state and writes a replayable sequence.
2. **Replay** plays a recorded sequence back through the real Enhanced Input pipeline, optionally from a spectator camera at reduced speed.
3. **Observe** attaches a reusable observation profile to any PIE session (recording, replay or manual play) and samples tracked values and actors. Changing what you watch needs no new recording.

## Determinism

Stock Unreal is not deterministic. Chaos physics does not reproduce across runs, animation and much gameplay depend on frame rate, and unseeded randomness is common.

- Input replay (`replay_arm`, `replay_run`) re-injects the recorded input and measures how far the world drifted. It reproduces bugs that are a function of input and a seed. Heavy drift usually means the bug depends on state the recording did not capture.
- `replay_state` replays recorded transforms with nothing simulated, so it is exact.
- The durable reproduction unit is a reproduction test (`test_scaffold`, `test_run`), not a recording.
- `fixed_timestep=true` on replay steps each frame to the game time of the recording's next row, so every replayed frame lands where a recorded one did; without a recording to follow it uses a fixed `1/pin_fps` delta. Runs become more reproducible, not fully deterministic.

What replay holds constant: the same Enhanced Input values at the same times, the same `t.MaxFPS` pin (restored when the session ends), the same `FMath::RandInit(seed)`, and CPU throttling suppressed for the session. What it does not: particles, Niagara, behavior trees, physics, and anything with its own `FRandomStream` or wall-clock time. `drift.json` reports how far a run diverged as numbers.

## Editor UI

A **Record** button sits in the Play toolbar. Record arms the recorder. Its menu offers Record + Play, Arm Recorder, Disarm Recorder, Stop Recording and Open PIE Studio Panel, plus a **Capture Cursor / UI** toggle (off by default, kept for the editor session) that arms every Studio recording with `capture_ui_pointer`.

The **PIE Studio** tab, listed with the editor's tool tabs, is a dockable panel:

- **Recorder**: state, recording id, frame count and elapsed time, with Record + Play, Arm, Disarm and Stop, and a **Lock Input During Replay** checkbox (off by default, kept for the editor session) that runs every Studio replay with `lock_input`.
- **Time Scale**: a slider from 1% to 400% and presets (1%, 10%, 25%, 50%, 100%, 200%). The panel reapplies the scale when PIE restarts. From an agent, use `editor(set_pie_time_scale)`.
- **Recordings**: every saved recording with Replay and Delete. Replay arms the replayer with the active observation profiles and starts PIE. With **Capture GIF** on it also captures frames and encodes a GIF, listed with Open and Delete.
- **Observation Profiles**: a checkbox marking each profile active, Edit, Delete, Create and Refresh.
- **Live Debug**: replay progress, drift maxima and observed values while a replay or observation runs.

Active states show in green. Lists refresh every 5 seconds.

## Runtime module

The parts that run inside game processes (input injection, the remote player control component, viewport capture) ship as the bridge's `UE_MCP_BridgeRuntime` module. It is a `DeveloperTool` module: it loads in the editor and in separate-process PIE clients and is never part of a shipping build.

## Quick start

```text
# Record: arm, press Play, play, stop PIE
pie(action="record_arm", sample_hz=60)

# Replay at 10% speed from a spectator camera
pie(action="replay_arm", recording_id="air-walk-bug", eject=true, time_scale=0.1)

# Observe with a profile, alongside either of the above
pie(action="observe_arm", profile="/Game/Observation/CombatDebug")
```

### Unattended replay

`replay_run` arms the replayer and starts PIE in one call, then ends PIE and writes `drift.json` when the run completes. No one has to touch the editor.

```text
pie(action="replay_run", recording_dir="C:/Proj/Saved/MCPRecordings/some-recording")
pie(action="replay_status")      # poll until pie_active is false; last_result names drift_report_path
pie(action="record_read", id="some-recording", file="drift")
```

`replay_run` takes the same parameters as `replay_arm` and defaults `auto_stop_pie=true`; pass `false` to leave PIE up for inspection. `recording_dir` alone names the source folder. `replay_arm` only arms, so PIE still has to be started separately, for example with `editor(play_in_editor)`.

### Debugging loop

1. `replay_run(recording_dir=...)`, then poll `replay_status` until `pie_active=false`.
2. `replay_analyze(recording_dir=...)` returns the lead: first divergence (frame, channel, source and replay value), top channels, errors logged during the run, and the images bracketing the divergence. Read it instead of the CSV.
3. `session_errors()` returns the deduped errors and warnings of the session, Blueprint exceptions included, with callstacks.
4. Look at the contact sheet (`contact_sheet_path`) and the bracketing frames.
5. `test_scaffold`, then `test_run`, to lock the reproduction in and verify a fix.

## Actions

### Live view and collision

| Action | Purpose |
|--------|---------|
| `view_trace` | Read the selected player's live view, line trace from it and optionally sphere sweep; report hit collision settings |

```text
pie(action="view_trace", distance=3000, channel="Visibility", sweepRadius=20)
level(action="query_components", world="pie", actorLabelContains="Cable", componentClass="BoxComponent", includeCollision=true, collisionChannel="Visibility")
```

`view_trace` uses the player controller's `GetPlayerViewPoint`, so it follows the live camera. `playerIndex` defaults to 0 within the selected world; `pieInstance` selects an exact instance, and omitting it prefers the active PIE world with that local player. Missing PIE, instance or player returns an error. `distance` defaults to 1000 cm and must be positive. `channel` defaults to Visibility and accepts project-renamed collision channels. `traceComplex` defaults to false. `ignoreActors` accepts labels or full paths; a label skips every match in that world. `ignorePawn` defaults to true for the viewing player's pawn.

The response contains `viewLocation`, `viewRotation`, `viewDirection`, `playerIndex`, `pieInstance`, and `line`. A positive `sweepRadius` adds `sweep`, a sphere sweep on the same ray. Zero omits the sweep. Each trace uses the [level trace result](level-traces.md) fields. Hit components also report `collisionEnabled`, `objectType`, `responseOnChannel`, `collisionChannel`, `blocksVisibility`, `ownerActorLabel` and `ownerActorClass`. `blocksVisibility` describes the Visibility channel response; `collisionEnabled` separately tells you whether queries are enabled.


### Recording

| Action | Purpose |
|--------|---------|
| `record_arm` | Arm for the next PIE session, or the current one |
| `record_disarm` | Cancel the armed state |
| `record_stop` | Finalize immediately |
| `record_status` | State, id, frame count, elapsed time |
| `record_list` | List recordings, newest first |
| `record_read` | Read an artifact (`manifest`, `sequence`, `csv`, `drift`, `tracked`) |
| `record_delete` | Delete a recording (`confirm=true`) |
| `mark` | Insert a labelled marker into the active recording or replay |

Recording starts on BeginPIE and finalizes on EndPIE. It discovers Enhanced Input actions from event bindings and active mapping contexts, including actions added after the pawn attaches. Per frame it writes pawn location, rotation, velocity and `speed2d`, the active montage and section, every input action value with `_pressed` and `_released` edges, labelled markers, and per-frame performance (game, render and GPU ms, memory). Velocity comes from `UCharacterMovementComponent` when present, then `GetVelocity()`, physics velocity, and position delta as fallbacks, so any `APawn` works.

`recording.csv` holds each action's final value, after its modifiers and triggers. `sequence.json` holds the raw value that reached the action instead: the keys mapped to it combined, after each mapping's own modifiers (such as Negate on S for a move), before the action's modifiers and triggers. A replay feeds that value back, so the action's modifiers and triggers run once, as they did for the player. The manifest says so with `input_values: "raw"`; a recording without it holds final values in its sequence, and replaying it runs an action's modifiers and triggers a second time.

`record_arm` can also track reflection paths and subsystem values (`track_values`: a path on the pawn, `<Actor>.<path>` for a level actor named by label, name or class, `sub:<Class>.<path>` for a subsystem), actor positions (`track_actors`), and skeletal bone or socket channels: `bone:<BoneOrSocket>.<channel>` in world space or `bonecs:<BoneOrSocket>.<channel>` in component space, with channels `x|y|z`, `pitch|yaw|roll` and `scalex|scaley|scalez`. Component space does not move when the actor does, which is what an animation assertion usually wants. A bone that the mesh does not have is absent from the row rather than sampled as zero. `bb:<Actor>.<Key>` samples a blackboard key on the AI controller of a level actor (the pawn or the controller itself): bool, int, float and enum keys as their value, object and class keys as 1 when set, and vector or rotator keys by channel (`bb:Guard.Target.x`). With `track_actors` for positions, this gives an NPC's memory and motion over time in one CSV.

Every `track_values` path is checked when the pawn attaches. A path that does not end at a number (a struct such as `Velocity` or `RelativeRotation`, or a name that does not resolve) is still written as a column, but the manifest lists its type as `unresolved` and a warning names the failing segment: name a numeric field instead, such as `Velocity.X`. The same goes for an `actions` entry the player has no binding or mapping for. `record_status`, `record_stop` and the manifest carry these as `warnings`.

| Param | Default | Notes |
|-------|---------|-------|
| `actions` | `[]` (all) | Whitelist of `UInputAction` paths, package (`/Game/Input/IA_Move`) or object form; a path that is not an InputAction fails the arm |
| `axis_threshold` | `0.15` | Dead zone for edge detection |
| `sample_hz` | `60` | Sample rate, and the default `pin_fps` |
| `pin_fps` | `sample_hz` | `t.MaxFPS` pin, restored with its priority when the recording ends; `0` skips it |
| `capture_pawn_state` | `true` | Per-row location, rotation, velocity, `speed2d` |
| `capture_montage` | `true` | Per-row `Montage:Section` |
| `client_id` | `0` | Local player index in the selected world |
| `pie_instance` | auto | See [Multiplayer targeting](#multiplayer-targeting) |
| `take_record` | `false` | Drive Take Recorder in lockstep |
| `rng_seed` | auto | Applied with `FMath::RandInit` after the pawn attaches |
| `run_gap_frames` | `6` | Gap tolerance for axis run extraction |
| `capture_ui_pointer` | `false` | Also record the mouse through Slate as `ui_input` steps; see [Cursor and UI input](#cursor-and-ui-input) |
| `recording_dir` | `Saved/MCPRecordings/` | Recordings root |
| `id` | auto | Recording id |

`take_record=true` drives Take Recorder through reflection, so there is no link-time dependency on it. Without Take Recorder the recording continues on its own.

### Replay

| Action | Purpose |
|--------|---------|
| `replay_arm` | Arm for the next PIE session, or the current one |
| `replay_run` | Arm, start PIE, stop PIE when done |
| `replay_disarm` | Cancel the armed state |
| `replay_stop` | Stop and finalize the drift report |
| `replay_status` | State, step progress, elapsed time, drift maxima, `last_result` |

Replay drives the sequence through `UEnhancedInputLocalPlayerSubsystem::InjectInputForAction` and teleports the pawn to its frame 0 position first. Input steps are fed before the actors tick, with the value due at that frame's game time, so each value is processed on the frame the recording read it rather than one frame later. The replay's clock starts on the frame after the pawn attaches, the frame the recording's first row was taken on, so a long first frame when PIE starts does not shift the steps. When the replayed player is a net client, the teleport moves the server's pawn for that player as well, so both start from the recorded position; `replay_status.start_alignment` says where it landed (`authority`, `server and client (<pawn>)`, or `not moved` with the reason, when the server runs outside the editor process). Re-arming in the same session stops the running replay, teleports again and restarts. The source is one of `recording_id`, `sequence_path` or inline `steps`.

| Param | Default | Notes |
|-------|---------|-------|
| `eject` | `false` | Fly a spectator pawn while inputs drive the original; possession returns on stop |
| `lock_input` | `false` | Block the user's own keyboard, mouse and gamepad from the PIE game while the replay runs, so only the recording drives the player. Keyboard is blocked only while the PIE viewport has focus and the mouse only inside the viewport, so the rest of the editor stays usable; key and button releases, Esc, Shift+F1 and F8 always pass. The lock lifts when the steps finish, not when PIE ends. Ignored in `mode=monitor` |
| `time_scale` | `1.0` | Global time dilation; `0.01` is 1% speed |
| `settle_ms` | sequence (500) | Delay after pawn attach before the first step |
| `pin_fps` | sequence `sample_hz` | `t.MaxFPS` pin; `0` skips it |
| `fixed_timestep` | `false` | Fixed deltas: each frame steps to the recording's next row, or `1/pin_fps` with no recording to follow |
| `apply_rng_seed` | `true` | Reapply the sequence's seed |
| `record_drift` | `true` | Write `drift.json` when replaying a known recording |
| `auto_stop_pie` | `false` (`true` for `replay_run`) | Stop PIE when the sequence completes |
| `mode` | `"replay"` | `"monitor"` skips injection and keeps drift sampling, for playing by hand against a reference |
| `capture_frame_every` | `0` | Save a viewport frame every Nth frame |
| `encode_gif` | `false` | Also encode an animated GIF |
| `client_id`, `pie_instance` | `0`, auto | Which player to drive |
| `drift_thresholds` | `{ position_cm: 5, rotation_deg: 2, velocity_cms: 25 }` | Cutoffs for `frames_over_threshold`; also `tracked_default` and a per-path `tracked` map |
| `start_when` | none | Hold the steps until the player can act; see below. Replaces `settle_ms` |

Drift is compared by time. Steps fire `settle_ms` after the pawn attaches, so the replayer takes the settle delay off its clock and compares each frame with the source at the same offset from the start of the recording, its pawn state interpolated between the two rows either side. `drift.json` records `alignment`, `replay_offset_ms`, and `input_onset` (when the first input step fired on each timeline, and the `offset_ms` between them), so a timing offset is reported apart from drift. Each entry in `frames_over_threshold` has the replay `frame`, the `source_frame` it was compared with, its `time`, and signed `position_delta` and `velocity_delta` (replay minus source). The replay trajectory is written to `replay.csv` beside `drift.json`, on the source's timeline with the same columns as `recording.csv`; `replay_status.last_result.replay_csv_path` names it.

A spawn intro whose length varies between runs (the pawn falls, lands, and ignores input until a cinematic ends) shifts every step that is timed from attach. `start_when` waits for the player instead:

```json
{ "start_when": { "pawn_at_rest": true, "max_speed_cms": 5, "hold_ms": 500, "log_contains": "Intro finished", "timeout_ms": 60000 } }
```

The gate opens once the pawn has been at rest (speed at most `max_speed_cms` and, for a Character, on the ground) for `hold_ms`, and a session log line containing `log_contains` has appeared when one is given. Either condition may be dropped, not both. The steps then resume at the matching point of the recording: with `pawn_at_rest`, the moment the source pawn had been at rest for `hold_ms` in the rest that led into its first input, read from `recording.csv`; otherwise the first input itself. Frames before the gate are not compared. `drift.json` reports `alignment: "start_gate"` and `start_gate {passed, anchor (source_rest, first_input or start), source_ms, replay_ms, blocker}`. While the gate is shut, `replay_status.waiting_for` says what it waits on; a gate still shut after `timeout_ms` ends the replay with that reason as `last_error`. The pawn is read from the target player's controller as it is on each frame, so a net client whose controller was replaced after the replay attached still opens the gate; when there is no pawn, the reason names the PIE instance, local player, world and controller it searched.

With `capture_frame_every` set, replay saves JPEG frames under `<recording>/frames/` and composes a labelled contact sheet at `<recording>/captures/contact_<timestamp>.jpg`, a grid of keyframes with the frame index on each cell. `replay_status.last_result` returns `frame_dir`, `frame_count` and `contact_sheet_path`. GIF output is opt-in because a vision model cannot read GIF animation. For a frame of the live PIE viewport on demand, use `editor(capture_screenshot, target="pie")` or `editor(capture_scene_png, world="pie")`.

Steps in `sequence.json`:

```json
{ "type": "input",      "delay_ms": 0,    "action": "/Game/Input/IA_Jump",   "value_x": 1.0 }
{ "type": "hold",       "delay_ms": 200,  "action": "/Game/Input/IA_Attack", "value_x": 1.0, "duration_ms": 100 }
{ "type": "input_tape", "delay_ms": 0,    "action": "/Game/Input/IA_Move",   "values": [[0.5, 0.3], [0.6, 0.3]] }
{ "type": "mark",       "delay_ms": 1500, "label": "enemy spawned" }
{ "type": "console",    "delay_ms": 6000, "command": "stat fps" }
{ "type": "capture",    "delay_ms": 5000, "name": "boss_intro" }
{ "type": "capture",    "delay_ms": 5500, "name": "boss_hud", "include_ui": true }
{ "type": "ui_input",   "delay_ms": 7200, "event": "mouse_down", "x": 0.4213, "y": 0.6012, "button": "LeftMouseButton" }
```

`delay_ms` is cumulative from sequence start, scheduled against time since pawn attach plus `settle_ms`. Tape values are `0.5` (Axis1D), `[0.5, 0.3]` (Axis2D) or `[0.1, 0.2, 0.3]` (Axis3D). Tape entries are spaced `1/sample_hz` apart on the PIE world clock, so a frame rate below `sample_hz` skips entries instead of stretching the tape. The recorder resamples each tape at `sample_hz` from the frames it captured, so the tape keeps the recorded timing at any frame rate. A `capture` saves the 3D frame only unless it has `"include_ui": true`, which saves the composited game viewport with the HUD and every widget added to the viewport.

### Cursor and UI input

Enhanced Input never sees the cursor, so clicking or hovering a UMG button, navigating an inventory and dragging an item into a slot are invisible to the action sampler. `record_arm(capture_ui_pointer=true)` also records the mouse at the Slate layer: cursor moves, button presses and releases, double clicks and the wheel, as `ui_input` steps. Replay feeds them back through `FSlateApplication` and moves the cursor with them, so hover, press and drag-and-drop go through the same path a real mouse takes.

- **When it records.** Only while the recorded player shows its mouse cursor, and only inside the PIE viewport. With the cursor hidden the mouse is driving gameplay, which Enhanced Input already records. A button pressed inside the viewport keeps reporting moves and its release until it comes up, so a drag that leaves the viewport is still whole.
- **Positions** are `x` and `y` from 0 to 1 across the PIE viewport, so a recording stays valid at another window size.
- **Timing.** `ui_input` delays run on the world's real-time clock, which ignores time dilation and keeps running while the game is paused, since menus are often opened paused. `time_scale` still scales them on replay. Moves are kept at most once per frame.
- **Events** are `mouse_move`, `mouse_down`, `mouse_up`, `mouse_double_click` (each press and release event names a `button` FKey) and `mouse_wheel` (`wheel_delta`). `modifiers` lists any of `shift`, `control`, `alt`, `command` held at the time.
- **Overlap with Enhanced Input.** A press, double click or wheel that lands on the game viewport itself (no hit-testable UMG widget under the cursor) on a key the player's mapping contexts bind is left to Enhanced Input, which already records it as an action value, so it does not fire twice on replay. A click a UMG widget takes is always recorded, mapped or not, because Enhanced Input never sees it. Each decision is logged under `LogMCPPIE`. The filter cannot tell when a widget lets a click bubble through to the game; such a click is recorded as `ui_input` and also reaches Enhanced Input. Capture stays off by default.
- A replay that stops with a button still down releases it. While `ui_input` steps replay, the real mouse is ignored inside the PIE viewport so it cannot pull the cursor off the recorded path; outside the viewport it still works. `lock_input` extends this to the keyboard, gamepad and the rest of the mouse.
- `ui_input` steps can also be written by hand in `replay_arm(steps=[...])`. An unknown `event`, or a press or release with no `button`, is refused.

### Analysis and comparison

| Action | Purpose |
|--------|---------|
| `replay_analyze` | The lead from a finalized `drift.json`: first divergence, top channels, errors, bracketing images. `frames_over_threshold` is paged by `limit` (default 50) and `offset`, with `frames_over_threshold_total` and `frames_over_threshold_next_offset` |
| `replay_state` | The exact recorded pawn pose at `at_time` or `at_frame`, interpolated; `apply=true` teleports the live pawn of `pie_instance` and `client_id` to it. On a net client the server's pawn for that player moves too (`applied_on: "server_and_client"`), so the server does not pull it back to its own position |
| `record_diff` | Compare two recordings without running PIE: position, rotation and velocity deltas plus `tracked_value_max_deltas`. With `align: "auto"` (the default) b's rows are shifted by the offset, up to `max_offset_rows` (30) either way, that best matches the two trajectories, so a replay whose input landed a few frames late is not read as drift. `alignment` reports `offset_rows`, `offset_ms` (positive when b lags a) and the unshifted maximum; `align: "index"` pairs rows by index |
| `perf_summary` | Frametime avg, p50, p99 and max, game, render and GPU ms, peak memory, and the worst hitches with timestamps; the newest recording when none is named |

```text
pie(action="record_diff", a_id="run-1", b_id="run-2", position_cm=5, rotation_deg=2)
```

Unreal Insights traces are `editor(start_trace)` and `editor(stop_trace)`.

### Reproduction tests and scenarios

| Action | Purpose |
|--------|---------|
| `test_scaffold` | Write a `test.json` beside a recording: max drift and error assertions plus derived predicates |
| `test_run` | Replay the recording, then check drift, error count and predicates; returns `passed`, `failures` and the contact sheet |
| `test_list` | List scaffolded tests |
| `assert_eval` | Evaluate predicates over a finished run's series, errors and markers; writes `verdict.json` with a witness per assertion |
| `scenario_scaffold` | Generate an arrange, act, assert `scenario.json` from a recording |
| `scenario_validate` | Check a scenario's structure and predicates without running it |

`test_scaffold` takes `start_when`, the replay gate described under Replay, and stores it in `test.json`; `test_run` replays with it. `test_run` judges its predicates against the replay it ran: the replay trajectory (`replay.csv`) and the errors its PIE session logged, named in the result as `predicates_series` and `predicates_errors`. A replay that compared no frame, or whose `start_when` never opened, fails.

A predicate binds a channel or event to an operator under a temporal quantifier: `{name, channel|event, op, value|min+max|tol, hold, from_s, to_s, within_s, after_event, severity}`. Operators are `eq`, `ne`, `lt`, `lte`, `gt`, `gte`, `approx`, `between`, `changed`, `increased`, `decreased` and `crossed`. `hold` is `always`, `never`, `eventually`, `at_end` or `once_then_always`. Channels are series columns (`pos_z`, `speed2d`, `game_ms`), tracked values by path (`t:Boss.Health`) and the pseudo-channels `$errors`, `$warnings`, `$frame` and `$time`. Events are `montage`, `marker` and `error`.

A scenario file's `act` list (kinds `replay`, `inject_tape`, `drive`, `goto`, `face`, `follow` and `call`) is written by `scenario_scaffold` and checked by `scenario_validate`, but no action runs it.

### Observation profiles

| Action | Purpose |
|--------|---------|
| `profile_create` | Create a profile: tracked values, actors and widgets, pawn and montage sampling, drift thresholds |
| `profile_read` | Read a profile |
| `profile_update` | Update a profile |
| `profile_delete` | Delete a profile (`confirm=true`) |
| `profile_list` | List profiles |
| `observe_arm` | Attach a profile to the next PIE session |
| `observe_disarm` | Cancel the armed state |
| `observe_stop` | Stop and write output |
| `observe_status` | State, run id, frames sampled |
| `observe_list` | List observation runs |
| `observe_read` | Read an artifact (`manifest`, `csv`, `tracked`, `series`, `widgets`); `series` returns per-channel time series with min, max, first, last and `first_frame_over` |

A profile is an observation profile data asset holding tracked values (each with an optional drift threshold), tracked actors, pawn state and montage capture flags, and drift thresholds. Create one in the Content Browser (Miscellaneous > Data Asset), from the panel, or through the tool:

```text
pie(action="profile_create",
    name="CombatDebug",
    package_path="/Game/Observation",
    tracked_values=[{"path": "Hero.AbilitySystem.Health", "drift_threshold": 5.0}, "Hero.AbilitySystem.Stamina"],
    tracked_actors=["BP_Hero_C", "BP_Boss_C"])
```

A tracked value path is read from the player pawn first. When the pawn has no such path, the first segment names a level actor in the PIE world, matched by label, name or class the same way `tracked_actors` and `expect {op: exists}` match it, and the rest of the path is read from that actor. `Hero.AbilitySystem.Health` reads the `Health` field of the `AbilitySystem` component on the actor `Hero`.

Observation output goes to `Saved/MCPObservations/<run_id>/`: `manifest.json`, `observation.csv`, and `tracked.jsonl` when actors are tracked. One recording replayed with different profiles investigates different systems.

### Input injection

| Action | Purpose |
|--------|---------|
| `inject_input` | Inject one frame of an input action |
| `inject_input_start` | Begin a continuous hold; returns `injection_id` |
| `inject_input_update` | Change the value or `control_rotation` of a running hold |
| `inject_input_stop` | Release a hold or stop a tape |
| `inject_input_tape` | Play a per-frame value array at a given rate |
| `send_key` | Send a key or typed text through Slate to one player's UI (`pie_instance`, `client_id`), for menus in UI-only input mode |

A hold keeps the action triggered every frame. `duration_seconds` releases it after that many game seconds, and `control_rotation` pins the player controller's aim at the end of every frame while it runs. Start one hold per action to press several at once:

```
pie(action="inject_input_start", action_path="/Game/Input/Actions/IA_Move", value_x=0, value_y=1, duration_seconds=3, control_rotation={pitch:-15, yaw:0, roll:0})
pie(action="inject_input_start", action_path="/Game/Input/Actions/IA_Sprint", value_x=1, duration_seconds=3)
```

To sample the pawn every frame meanwhile, arm an observer while PIE runs: `profile_create` with `capture_pawn_state=true` (and any `tracked_values`), `observe_arm` starts sampling at once at `sample_hz` (default 60), `observe_stop` finalizes, and `observe_read` with `file=series` returns location, velocity and each tracked value per frame.

An `FInputActionValue` argument to `editor(invoke_function)` or `editor(invoke_object_function)` takes `true`/`false` (Boolean), a number (Axis1D), `[x,y]` or `{x,y}` (Axis2D), or `[x,y,z]` or `{x,y,z}` (Axis3D), so the Enhanced Input subsystem's own functions can be called directly:

```
editor(invoke_object_function, world="pie", target="subsystem", subsystemClass="EnhancedInputLocalPlayerSubsystem", functionName="StartContinuousInputInjectionForAction", args={Action: "/Game/Input/Actions/IA_Move.IA_Move", RawValue: {x: 0, y: 1}})
```

### Walking the player

`drive_pawn` moves the player's pawn without an Input Action: movement input every frame along `direction` or toward `targetLocation`, or with `mode=navigate` a navmesh move from the player controller. It samples the pawn every `sampleEvery` seconds (location, rotation, controller rotation, velocity, map) and, with `wait` (the default), answers once the drive ends with the whole track.

```
pie(action="drive_pawn", direction={x:0, y:1, z:0}, durationSeconds=20)
pie(action="drive_pawn", targetLocation={x:1200, y:300, z:90}, acceptanceRadius=50)
pie(action="drive_pawn", targetLocation={x:1200, y:300, z:90}, mode="navigate")
```

| Field | Meaning |
|-------|---------|
| `state` | `completed` (direction ran its duration), `arrived`, `timeout`, `no_path`, `nav_ended`, `map_changed`, `stopped`, `pie_ended` |
| `samples` | `{t, location, rotation, controlRotation, velocity, map}` per sample |
| `mapChanges` | `{t, from, to, location, controlRotation}` for each level change during the drive |
| `navPath` | `{valid, partial, length, points}` for a navigate drive |

The pawn is resolved again every frame, so a drive keeps going after `OpenLevel` and reports the level it arrived in; `stopOnMapChange=true` ends it there instead. `drive_status` reads a drive and `drive_stop` ends one. Related reads: `editor(get_pie_pawn)` for the pawn's location, `controlRotation` and current `map`, `editor(teleport_runtime_actor)` to place it, and `gameplay(find_nav_path, world="pie")` to query the running session's navmesh.

### Remote players and acceptance runs

| Action | Purpose |
|--------|---------|
| `clients` | List the session's players: net mode, the host player, and each remote player as `client` 1..N with `ready` and `log_file` |
| `console` | Run a console command in a remote player's process (`client` 1..N) |
| `remote_result` | Whether a relayed request was applied and, for tapes, finished |
| `uat_run` | Run a multiplayer acceptance scenario unattended |
| `uat_status` | State, current step, per-step results, verdict and `report_dir` |
| `uat_abort` | End the run early |

With Run Under One Process off, every client is a separate process the editor cannot reach directly. The tool attaches a replicated control component to each remote player's controller on the server and relays commands over the game connection. `inject_input`, `inject_input_start` and `inject_input_tape` take `client` 1..N; `inject_input_update` and `inject_input_stop` route by the returned id. `console` takes `client` 1..N only. The editor's own player console is `editor(execute_command, world="pie")`.

Each remote player keeps the results of its newest 256 relayed requests, so `remote_result` reports an older id as no longer held. Error text in a result is cut to 512 characters. A caller-chosen `injection_id` can be up to 128 characters and must not be in use by another remote player's request. Results are cleared when PIE ends.

`uat_run` opens the scenario's map, starts PIE with its players, waits for every remote player to join, and runs each step: drive input or console on any player, then judge the step from the host log and each client's own log file. A dedicated server needs `one_process: true`, its default. When the run ends it stops PIE, restores the play settings, saves them, and writes `report.md` and `report.json` to `report_dir`. The settings it overrides are first written to `Saved/UE_MCP/pie-uat-play-settings.json`, so a run the editor never finished (a crash or a forced quit) is undone on the next editor start.

```json
{
  "name": "coop-attack",
  "map": "/Game/Maps/Test/L_CombatTest",
  "pie": { "players": 2, "net_mode": "listen", "one_process": false },
  "steps": [
    {
      "name": "P2 attacks",
      "do": [ { "client": 1, "press": { "action": "/Game/Input/IA_Primary.IA_Primary" } } ],
      "expect": [
        { "log": "client:1", "pattern": "\\[Attack\\]" },
        { "log": "host", "pattern": "plays Light01" }
      ],
      "forbid": [ { "log": "host", "pattern": "Error" } ],
      "window_ms": 4000
    }
  ]
}
```

Step actions, each with `client`: `tape {action, values, hz}` (`hz` default 60, entries spaced `1/hz` apart on the world clock), `press {action, frames}`, `hold {action, value, ms}`, `inject {action, value}`, `console "cmd"`, `place {at, offset, face, facePitch}` or `place {location, yaw}`, and `capture` (a label, `true`, or `{name, include_ui}`); plus `key {key, event}` or `key {text}` (Slate input to the run's own player, so `client` must be 0) and `wait_ms`. `place` teleports the player's pawn on the server, to the nearest free spot within 360 units when the exact one is taken, and turns it on its own machine; the step fails if the client never confirms the turn. With `face` (the default), the pawn turns by yaw and the view also pitches to look from the pawn's eye at the centre of the target's colliding, visible components, so a trace from a first-person camera lands on a low or high target; `facePitch: false` keeps the view level. `capture` saves that player's view as a JPEG, embedded next to its step in `report.md`; with `include_ui: true` it saves the run's own player's composited viewport, HUD and UMG widgets included, so `client` must be 0.

`expect` rules take `min` and `max` match counts, and `since: "run"` judges every line since PIE started instead of only the step's own lines. By default a rule reads only lines logged after its step began, so a line printed before the step, or one printed every 10 s against a 4 s `window_ms`, is not seen; use `since: "run"` or a longer window. A pattern that is not a valid regex is refused when the scenario is loaded. A missed expectation's detail names how many lines it searched and, when the line was logged earlier in the run, how many times and an example. A step passes when every expectation is met and no `forbid` pattern matched in its window. It ends early once its expectations are met unless it forbids something, in which case it watches the whole window.

`pie.windowless: true` launches separate-process clients with `-RenderOffscreen`: they render every frame as in a window but open no window and never take focus. Their frame rate is pinned to `pie.client_fps` (default 60). Those launch parameters go in for the run only: a value an earlier run left behind is stripped before the next run adds its own, and on editor start.

### PIE inspection and session log

| Action | Purpose |
|--------|---------|
| `anim_state` | A PIE actor's anim instance state: montage and state machines |
| `anim_properties` | UPROPERTY values on a PIE actor's AnimInstance |
| `session_errors` | Deduped errors and warnings from the Output Log, Blueprint exceptions included |
| `session_log` | The paged raw log, filtered by verbosity, category or substring; messages past `max_message_chars` (default 500) are cut and marked `truncated` |

Both session actions default to the live or most recent session; pass `session` to read a finished one from `Saved/MCPSessions/`. Actor and subsystem properties are `editor(get_object_properties, world="pie")` (`target="subsystem"` with `subsystemClass`) and `editor(get_runtime_values)`.

### Live streaming

The editor streams PIE, the level viewport or the whole editor over Pixel Streaming 2, the WebRTC streaming plugin that ships with the engine. Video goes peer to peer to each viewer; the signalling server, which you supply, only carries the connection offers.

| Action | Purpose |
|--------|---------|
| `stream_start` | Connect a streamer to `signallingUrl` (ws:// or wss://) as `streamerId` (default `ue-mcp`), streaming `source`: `pie` (default), `level_viewport` or `editor`. `codec` (H264, VP8, VP9, AV1), `fps` (default 30), `maxBitrateKbps` (default 4000) and `resolution` (such as `1280x720`) shape the stream |
| `stream_status` | Whether streaming is available, and the running stream's settings, `signallingConnected` and `connectedPeers` |
| `stream_stop` | Stop the stream; calling it again does nothing |

With `source="pie"` the streamer is connected to signalling only while PIE runs. Called with no PIE running, `stream_start` returns `armed: true` and `streaming: false`; the streamer connects when PIE starts and disconnects when it ends, every session until `stream_stop`, so a viewer can tell a waiting stream from a live one. `signallingUrl` reaches the streamer exactly as given, so a secret in its path is kept.

Requirements:

- Pixel Streaming 2 enabled in the project. `stream_start` refuses until it is, naming `project(enable_plugin, pluginName="PixelStreaming2")` and the restart that follows.
- UE 5.7 or later.
- An editor that renders. An offscreen editor (`editor(start_editor, window="offscreen")`) streams with no window on screen and needs no extra launch arguments; a `-nullrhi` editor cannot stream. `resolution` resizes an offscreen editor's window, and fixes the level viewport's size when that is the source; a visible editor's window is left alone.

Pixel Streaming 2 also streams every PIE session to a local signalling server by default (`PixelStreaming2.Editor.AutoStreamPIE`). `stream_start` turns that off while its own stream runs. To turn it off for good, set `PixelStreaming2.Editor.AutoStreamPIE=0` under `[SystemSettings]` in the project's `DefaultEngine.ini`.

### Rendering validation in PIE

These are the native routes for a before/after or performance pass on a running game (#1645).

| Task | Call |
|------|------|
| Instance counts, cull distances and MinLOD of every instanced mesh component, including ones an actor holds only in a C++ array | `editor(get_runtime_values, world="pie", classFilter="InstancedStaticMeshComponent", paths=["GetInstanceCount", "InstanceStartCullDistance", "InstanceEndCullDistance", "MinLOD"])`. It walks each actor's owned components, so no UPROPERTY path to the component is needed, and returns one row per component. |
| Switch quality during PIE | `editor(set_scalability, level="Low")`, or a single setting with `editor(set_cvars)`. Both apply to the running game. |
| CSV profile and GPU profile around a timed window | `editor(execute_command, command="csvprofile start")`, then `csvprofile stop` when the window ends; the CSV lands in `Saved/Profiling/CSV`. `editor(execute_command, command="profilegpu")` captures one frame's GPU timings to the log, read back with `editor(get_log)`. For a trace Unreal Insights can open, use `editor(start_trace)` and `editor(stop_trace)`. |
| Fixed-interval frame sequence | `editor(capture_screenshot_sequence, filename="Validation/run", frameCount=20, intervalMs=250)` captures the PIE viewport on a fixed schedule and reports each frame's lateness. |
| Velocity, depth or any other buffer on the game viewport | `editor(set_buffer_visualization, target="pie", buffer="Velocity")`, then `capture_screenshot(target="pie")`. `buffer="off"` returns to Lit; an unknown name lists the buffers this engine defines. |
| Pose a pawn while paused | `editor(set_pie_paused, paused=true)`, then `editor(teleport_runtime_actor)` with `location` and `rotation`. |
| Override a material scalar at runtime | `editor(invoke_object_function, world="pie", target="playerpawn", propertyPath="Mesh", functionName="CreateDynamicMaterialInstance", args={ElementIndex: 0})` returns the dynamic instance's path under `returnValues`; call `SetScalarParameterValue` on that `objectPath` with `{ParameterName, Value}`. |

## Multiplayer targeting

Actions that inject, record, replay or observe accept `pie_instance`, the exact `FWorldContext::PIEInstance`. `client_id` is the local player index inside that world. An explicit `pie_instance` fails when the instance is missing, is dedicated-server only, or lacks the requested local player; it never falls back. Values must be non-negative integers within the int32 range.

Without `pie_instance`, the tool prefers an eligible `GEditor->PlayWorld`, then the first PIE or Game world that has the requested local player, which avoids picking a dedicated server first. The selected world and player stay fixed for each recording, replay, observation, hold and tape. Unresolved recorder, replay and observation targets are retried for 10 seconds from BeginPIE, then finalize as failures with `last_error` in their status.

While the recorder or replayer is `waiting_for_pawn`, its status carries `waiting_for` (no PIE world has the player, the controller possesses no pawn yet, or the pawn has no input component yet) and `pie_worlds`: each running world's `pie_instance`, `net_mode` and local players with their controller and pawn. With a dedicated server and two clients, that shows which client instance to pass as `pie_instance`, and that a pawn missing everywhere is the game still holding the player in its intro. `record_status` also reports `pie_active`.

## Data layout

```text
<Project>/Saved/MCPRecordings/<recording-id>/
  manifest.json        recording metadata
  sequence.json        input sequence
  recording.csv        per-frame state
  drift.json           replay drift report
  replay.csv           replay trajectory, same columns as recording.csv
  test.json            reproduction test, after test_scaffold
  frames/              per-frame viewport JPEGs
  captures/            contact sheets, and GIFs when encode_gif=true

<Project>/Saved/MCPSessions/<timestamp>/
  session_log.jsonl    captured Output Log
  session_errors.json  deduped errors and warnings

<Project>/Saved/MCPObservations/<run_id>/
  manifest.json
  observation.csv
  tracked.jsonl
  results.json         test script results, for a script run
```

## Flows

Every action is a flow task named `pie.<action>`. See [Flows](flows.md).

```yaml
flows:
  slow_replay:
    description: Replay at 1% speed from a spectator camera
    steps:
      1:
        task: pie.replay_run
        options:
          recording_id: air-walk-bug
          eject: true
          time_scale: 0.01
```

## Migrating from pie-studio

The `pie` tool replaces the pie-studio plugin. When `ue-mcp.yml` still lists `pie-studio`, the server does not load it and logs a warning; `ue-mcp plugin install pie-studio` is refused. Remove it once, then rebuild the project:

```bash
npx ue-mcp plugin remove pie-studio
```

This uninstalls the npm package, deletes `Plugins/PIE_Studio` and removes the entry from `ue-mcp.yml`. Saved observation profiles keep loading through a class redirect, and recordings under `Saved/MCPRecordings` keep working. Action names and parameters are unchanged except these, which moved to core actions:

| pie-studio action | Core action |
|---|---|
| `trace_start`, `trace_stop` | `editor(start_trace)`, `editor(stop_trace)` |
| `capture` | `editor(capture_screenshot, target="pie")`, `editor(capture_scene_png, world="pie")` |
| `actor_spawn`, `actor_destroy` | `level(spawn_transient_actor, world="pie")`, `level(destroy_transient_actor)` |
| `actor_set`, `actor_call` | `editor(set_object_property)`, `editor(invoke_object_function)` |
| `snapshot`, `subsystem_state` | `editor(get_object_properties)` (`target="subsystem"` with `subsystemClass`), `editor(get_runtime_values)` |
| `console` on client 0 | `editor(execute_command, world="pie")` |
