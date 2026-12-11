#include "Handlers/PIE/PIEHandlers.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "Handlers/PIE/PIELog.h"
#include "Handlers/PIE/PIEInputRecorder.h"
#include "Handlers/PIE/PIEInputReplayer.h"
#include "Handlers/PIE/PIEObserver.h"
#include "Handlers/PIE/PIEPawnDrive.h"
#include "Handlers/PIE/PIERemotePlayers.h"
#include "Handlers/PIE/PIEArrangementPlayer.h"
#include "Handlers/PIE/PIESessionLog.h"
#include "Handlers/PIE/PIEUatRunner.h"
#include "Handlers/PIE/PIEWorldResolver.h"
#include "Handlers/PIE/SMCPPIEStudioPanel.h"
#include "MCPPIEInputInjector.h"
#include "Containers/Ticker.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Engine/LocalPlayer.h"
#include "Interfaces/IPluginManager.h"
#include "UObject/CoreRedirects.h"

DEFINE_LOG_CATEGORY(LogMCPPIE);

namespace
{
	// The pie-studio plugin this category replaces. While it is still enabled its own panel and toolbar stay,
	// so the editor never shows two Record buttons.
	const TCHAR* const SupersededPluginName = TEXT("PIE_Studio");

	bool GSystemsStarted = false;
	bool GPanelRegistered = false;
	FTSTicker::FDelegateHandle GThrottleTicker;

	bool IsSupersededPluginEnabled()
	{
		return IPluginManager::Get().FindEnabledPlugin(SupersededPluginName).IsValid();
	}

	// Observation profiles saved by pie-studio load as the core class once the plugin is gone.
	void AddProfileRedirects()
	{
		TArray<FCoreRedirect> Redirects;
		Redirects.Emplace(ECoreRedirectFlags::Type_Class,
			TEXT("/Script/PIE_Studio.MCPObservationProfile"), TEXT("/Script/UE_MCP_Bridge.MCPPIEObservationProfile"));
		Redirects.Emplace(ECoreRedirectFlags::Type_Struct,
			TEXT("/Script/PIE_Studio.MCPTrackedValueEntry"), TEXT("/Script/UE_MCP_Bridge.MCPPIETrackedValueEntry"));
		Redirects.Emplace(ECoreRedirectFlags::Type_Struct,
			TEXT("/Script/PIE_Studio.MCPTrackedActorEntry"), TEXT("/Script/UE_MCP_Bridge.MCPPIETrackedActorEntry"));
		FCoreRedirects::AddRedirectList(Redirects, TEXT("UE_MCP_Bridge"));
	}
}

void FPIEHandlers::StartupSystems()
{
	if (GSystemsStarted) return;
	GSystemsStarted = true;

	// The injector lives in UE_MCP_BridgeRuntime (separate-process clients run it too); in the editor it resolves
	// (pie_instance, client_id) through the PIE world resolver.
	MCPPIE::FPIEInputInjector::SetPlayerResolver([](int32 PIEInstance, int32 ClientIndex, FString& OutError) -> ULocalPlayer*
	{
		MCPPIE::PIEWorldResolver::FPlayerTarget Target;
		return MCPPIE::PIEWorldResolver::ResolvePlayer(PIEInstance, ClientIndex, Target, OutError) ? Target.LocalPlayer : nullptr;
	});
	MCPPIE::PIERemotePlayers::Init();
	MCPPIE::FPIEInputRecorder::Get().Init();
	MCPPIE::FPIEInputReplayer::Get().Init();
	MCPPIE::FPIEObserver::Get().Init();
	MCPPIE::FPIESessionLog::Get().Init();
	MCPPIE::FPIEArrangementPlayer::Get().Init();
	MCPPIE::FPIEUatRunner::Get().Init();

	if (IsSupersededPluginEnabled())
	{
		UE_LOG(LogMCPPIE, Warning,
			TEXT("[UE-MCP] The PIE_Studio plugin is enabled, but PIE Studio is built into the UE MCP Bridge now. Its panel and Record button are left to the plugin until it is removed: run `npx ue-mcp plugin remove pie-studio`."));
	}
	else
	{
		AddProfileRedirects();
		SMCPPIEStudioPanel::RegisterTab();
		SMCPPIEStudioPanel::RegisterToolbarButton();
		GPanelRegistered = true;
	}

	FEditorDelegates::EndPIE.AddLambda([](bool)
	{
		MCPPIE::FPIEInputInjector::OnPIEEnded();
	});

	// The editor throttles an unfocused window to a few frames a second, which starves a recording, replay,
	// observation or script run of frames. Bound once the editor has a world.
	GThrottleTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float) -> bool
	{
		if (!GEditor) return true;
		bool bHasWorld = false;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.World()) { bHasWorld = true; break; }
		}
		if (!bHasWorld) return true;

		UEditorEngine::FShouldDisableCPUThrottling Suppress;
		Suppress.BindLambda([]() -> bool
		{
			return MCPPIE::FPIEInputRecorder::Get().IsActive()
				|| MCPPIE::FPIEInputReplayer::Get().IsActive()
				|| MCPPIE::FPIEObserver::Get().IsActive()
				|| MCPPIE::FPIEUatRunner::Get().IsRunning()
				|| MCPPIE::FPIEArrangementPlayer::Get().IsActive()
				|| MCPPIE::PIEPawnDrive::IsActive();
		});
		GEditor->ShouldDisableCPUThrottlingDelegates.Add(Suppress);
		GThrottleTicker.Reset();
		return false;
	}));
}

void FPIEHandlers::ShutdownSystems()
{
	if (!GSystemsStarted) return;
	GSystemsStarted = false;

	if (GThrottleTicker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(GThrottleTicker);
		GThrottleTicker.Reset();
	}
	if (GPanelRegistered)
	{
		SMCPPIEStudioPanel::UnregisterToolbarButton();
		SMCPPIEStudioPanel::UnregisterTab();
		GPanelRegistered = false;
	}
	MCPPIE::PIEPawnDrive::Shutdown();
	MCPPIE::FPIEArrangementPlayer::Get().Shutdown();
	MCPPIE::FPIESessionLog::Get().Shutdown();
	MCPPIE::FPIEObserver::Get().Shutdown();
	MCPPIE::FPIEInputReplayer::Get().Shutdown();
	MCPPIE::FPIEInputRecorder::Get().Shutdown();
	// The injector belongs to UE_MCP_BridgeRuntime and shuts down with it; only the editor's resolver is withdrawn.
	MCPPIE::FPIEInputInjector::SetPlayerResolver(nullptr);
	MCPPIE::PIERemotePlayers::Shutdown();
	MCPPIE::FPIEUatRunner::Get().Shutdown();
}

void FPIEHandlers::RegisterHandlers(FMCPHandlerRegistry& Registry)
{
	FMCPHandlerRegistry::FCategoryScope CategoryScope(Registry, TEXT("pie"));
	using EType = EMCPParamType;

	const TCHAR* const PieInstanceDoc = TEXT("FWorldContext::PIEInstance, a non-negative integer. Omitted picks the active PlayWorld, then the first PIE world with the player; an explicit value never falls back");
	const TCHAR* const ClientIdDoc = TEXT("Local-player index inside the selected PIE world (default 0)");
	const TCHAR* const RemoteClientDoc = TEXT("1..N relays to that remote player (join order) over the game connection, including separate-process clients; 0 or absent uses the local player");
	const TCHAR* const RecordingDirDoc = TEXT("Recordings root, or with no id the recording folder itself (default Saved/MCPRecordings)");
	const TCHAR* const RecordingIdDoc = TEXT("Recording id under the recordings root");
	const TCHAR* const ValueXDoc = TEXT("Axis or bool value X (default 1)");
	const TCHAR* const ValueYDoc = TEXT("Axis value Y (default 0)");
	const TCHAR* const ValueZDoc = TEXT("Axis value Z (default 0)");

	Registry.RegisterHandler(TEXT("pie_view_trace"), &ViewTrace, {
		MCPParam::Optional(TEXT("playerIndex"), EType::Integer, TEXT("Local player index in the selected PIE world (default 0)")),
		MCPSharedParam::PieInstance().Describe(TEXT("PIE instance id; omitted selects the active PIE world")),
		MCPParam::Optional(TEXT("distance"), EType::Number, TEXT("Positive trace distance in cm (default 1000)")),
		MCPParam::Optional(TEXT("channel"), EType::String, TEXT("Collision channel, including project-renamed channels (default Visibility)")),
		MCPParam::Optional(TEXT("sweepRadius"), EType::Number, TEXT("Also sweep a sphere of this radius in cm when positive")),
		MCPParam::Optional(TEXT("traceComplex"), EType::Boolean, TEXT("Trace per-triangle collision (default false)")),
		MCPParam::Optional(TEXT("ignoreActors"), EType::Array, TEXT("Actor labels or paths to skip")).Items(EType::String),
		MCPParam::Optional(TEXT("ignorePawn"), EType::Boolean, TEXT("Ignore the viewing player's pawn (default true)")),
	});

	// Live streaming over Pixel Streaming 2
	Registry.RegisterHandler(TEXT("pie_stream_start"), &PieStreamStart, {
		MCPParam::Required(TEXT("signallingUrl"), EType::String, TEXT("ws:// or wss:// URL of the signalling server the editor's streamer connects to")),
		MCPParam::Optional(TEXT("streamerId"), EType::String, TEXT("Id the streamer identifies itself with at the signalling server (default ue-mcp)")),
		MCPParam::Optional(TEXT("source"), EType::String, TEXT("pie (default): the PIE viewport, armed until PIE starts; level_viewport: the active level viewport; editor: the whole editor")).Enum({ TEXT("pie"), TEXT("level_viewport"), TEXT("editor") }),
		MCPParam::Optional(TEXT("resolution"), EType::String, TEXT("WIDTHxHEIGHT such as 1280x720. Resizes the offscreen editor's window, or fixes the level viewport's size")),
		MCPParam::Optional(TEXT("fps"), EType::Integer, TEXT("Encoded frame rate (default 30)")).Min(1),
		MCPParam::Optional(TEXT("maxBitrateKbps"), EType::Integer, TEXT("Ceiling on the WebRTC bitrate in kbps (default 4000)")).Min(100),
		MCPParam::Optional(TEXT("codec"), EType::String, TEXT("Video codec (default H264)")).Enum({ TEXT("H264"), TEXT("VP8"), TEXT("VP9"), TEXT("AV1") }),
	});
	Registry.RegisterHandler(TEXT("pie_stream_stop"), &PieStreamStop, {},
		MCPSpec::ContractExempt(TEXT("Takes no parameters and stops and disarms the stream")));
	Registry.RegisterHandler(TEXT("pie_stream_status"), &PieStreamStatus, {});

	// Input injection
	Registry.RegisterHandler(TEXT("pie_inject_input"),&InjectInput, {
		MCPParam::Required(TEXT("action_path"), EType::String, TEXT("InputAction asset path")),
		MCPParam::Optional(TEXT("value_x"), EType::Number, ValueXDoc),
		MCPParam::Optional(TEXT("value_y"), EType::Number, ValueYDoc),
		MCPParam::Optional(TEXT("value_z"), EType::Number, ValueZDoc),
		MCPParam::Optional(TEXT("client_id"), EType::Integer, ClientIdDoc).Min(0),
		MCPParam::Optional(TEXT("pie_instance"), EType::Integer, PieInstanceDoc).Min(0),
		MCPParam::Optional(TEXT("client"), EType::Integer, RemoteClientDoc).Min(0),
	}, MCPSpec::ContractExempt(TEXT("Drives input into the running PIE session")));
	Registry.RegisterHandler(TEXT("pie_inject_input_start"), &InjectInputStart, {
		MCPParam::Required(TEXT("action_path"), EType::String, TEXT("InputAction asset path")),
		MCPParam::Optional(TEXT("value_x"), EType::Number, ValueXDoc),
		MCPParam::Optional(TEXT("value_y"), EType::Number, ValueYDoc),
		MCPParam::Optional(TEXT("value_z"), EType::Number, ValueZDoc),
		MCPParam::Optional(TEXT("injection_id"), EType::String, TEXT("Caller-chosen hold id (minted when absent)")),
		MCPParam::Optional(TEXT("duration_seconds"), EType::Number, TEXT("Game seconds after which the hold releases itself (default 0: held until inject_input_stop or PIE ends). Local player only")).Min(0),
		MCPParam::Optional(TEXT("control_rotation"), EType::Rotator, TEXT("Player controller control rotation, re-applied every frame while the hold runs. Local player only")),
		MCPParam::Optional(TEXT("client_id"), EType::Integer, ClientIdDoc).Min(0),
		MCPParam::Optional(TEXT("pie_instance"), EType::Integer, PieInstanceDoc).Min(0),
		MCPParam::Optional(TEXT("client"), EType::Integer, RemoteClientDoc).Min(0),
	}, MCPSpec::ContractExempt(TEXT("Starts holding an input action in the running PIE session")));
	Registry.RegisterHandler(TEXT("pie_inject_input_update"), &InjectInputUpdate, {
		MCPParam::Required(TEXT("injection_id"), EType::String, TEXT("Hold id from inject_input_start")),
		MCPParam::Optional(TEXT("value_x"), EType::Number, ValueXDoc),
		MCPParam::Optional(TEXT("value_y"), EType::Number, ValueYDoc),
		MCPParam::Optional(TEXT("value_z"), EType::Number, ValueZDoc),
		MCPParam::Optional(TEXT("control_rotation"), EType::Rotator, TEXT("New control rotation the hold re-applies every frame; sent alone it keeps the hold's value")),
	}, MCPSpec::ContractExempt(TEXT("Changes the value of a running input hold")));
	Registry.RegisterHandler(TEXT("pie_inject_input_stop"), &InjectInputStop, {
		MCPParam::Required(TEXT("injection_id"), EType::String, TEXT("Hold or tape id to stop")),
	}, MCPSpec::ContractExempt(TEXT("Stops a running input hold or tape")));
	Registry.RegisterHandler(TEXT("pie_inject_input_tape"), &InjectInputTape, {
		MCPParam::Required(TEXT("action_path"), EType::String, TEXT("InputAction asset path")),
		MCPParam::Required(TEXT("values"), EType::Array, TEXT("Per-frame values: numbers or [x,y,z] arrays")),
		MCPParam::Optional(TEXT("hz"), EType::Number, TEXT("Playback rate (default 60)")),
		MCPParam::Optional(TEXT("injection_id"), EType::String, TEXT("Caller-chosen tape id (minted when absent)")),
		MCPParam::Optional(TEXT("client_id"), EType::Integer, ClientIdDoc).Min(0),
		MCPParam::Optional(TEXT("pie_instance"), EType::Integer, PieInstanceDoc).Min(0),
		MCPParam::Optional(TEXT("client"), EType::Integer, RemoteClientDoc).Min(0),
	}, MCPSpec::ContractExempt(TEXT("Plays a value tape into the running PIE session")));

	// Pawn driving (#1565)
	const TCHAR* const DriveIdDoc = TEXT("Drive id from drive_pawn (default: the most recent drive)");
	Registry.RegisterHandler(TEXT("pie_drive_pawn"), &PieDrivePawn, {
		MCPParam::Optional(TEXT("direction"), EType::Vec3, TEXT("World direction to push movement input in every frame")),
		MCPParam::Optional(TEXT("targetLocation"), EType::Vec3, TEXT("World point to steer toward; the drive ends as arrived within acceptanceRadius")),
		MCPParam::Optional(TEXT("mode"), EType::String, TEXT("input (default): movement input on the pawn; navigate: a navmesh move from the player controller, needs targetLocation")).Enum({ TEXT("input"), TEXT("navigate") }),
		MCPParam::Optional(TEXT("durationSeconds"), EType::Number, TEXT("Real seconds to drive before ending as completed or timeout (default 5, at most 600)")).Range(0, 600),
		MCPParam::Optional(TEXT("scale"), EType::Number, TEXT("Movement input scale (default 1)")).Range(-1, 1),
		MCPParam::Optional(TEXT("sampleEvery"), EType::Number, TEXT("Seconds between track samples; 0 samples every frame (default 0.1)")).Min(0),
		MCPParam::Optional(TEXT("acceptanceRadius"), EType::Number, TEXT("Distance in cm from targetLocation that counts as arrived (default 50)")).Min(0),
		MCPParam::Optional(TEXT("planar"), EType::Boolean, TEXT("Steer and measure arrival on the XY plane (default true); false for flying or swimming pawns")),
		MCPParam::Optional(TEXT("stopOnMapChange"), EType::Boolean, TEXT("End the drive as map_changed when the player arrives in another level (default false: keep driving there)")),
		MCPParam::Optional(TEXT("playerIndex"), EType::Integer, TEXT("Local player index in the PIE world (default 0)")),
		MCPSharedParam::PieInstance().Describe(PieInstanceDoc),
		MCPParam::Optional(TEXT("driveId"), EType::String, TEXT("Caller-chosen drive id (minted when absent)")),
		MCPParam::Optional(TEXT("wait"), EType::Boolean, TEXT("Return only when the drive ends, with its whole track (default true)")),
		MCPParam::Optional(TEXT("timeoutSeconds"), EType::Number, TEXT("Longest wait=true waits (default durationSeconds + 30)")).Min(0),
	}, MCPSpec::ExactlyOne({ { TEXT("direction") }, { TEXT("targetLocation") } })
		.ContractExempt(TEXT("Drives the PIE player's pawn over later frames; pie(drive_stop) ends it")));
	Registry.RegisterHandler(TEXT("pie_drive_status"), &PieDriveStatus, {
		MCPParam::Optional(TEXT("driveId"), EType::String, DriveIdDoc),
		MCPParam::Optional(TEXT("includeSamples"), EType::Boolean, TEXT("Include the sampled track (default true)")),
	});
	Registry.RegisterHandler(TEXT("pie_drive_stop"), &PieDriveStop, {
		MCPParam::Optional(TEXT("driveId"), EType::String, DriveIdDoc),
	}, MCPSpec::ContractExempt(TEXT("Ends a running pawn drive")));

	// Multiplayer players
	Registry.RegisterHandler(TEXT("pie_clients"), &PieClients, {});
	Registry.RegisterHandler(TEXT("pie_console"), &PieConsole, {
		MCPParam::Required(TEXT("command"), EType::String, TEXT("Console command")),
		MCPParam::Required(TEXT("client"), EType::Integer, TEXT("Remote player 1..N (join order)")).Min(1),
	}, MCPSpec::ContractExempt(TEXT("Runs a console command in a remote player's process")));
	// Slate key events for one PIE player's UI (#2018, #1928).
	Registry.RegisterHandler(TEXT("pie_send_key"), &PieSendKey, {
		MCPParam::Optional(TEXT("key"), EType::String, TEXT("FKey name: Right, Left, Up, Down, Tab, Enter, SpaceBar, Escape, Gamepad_DPad_Down, Gamepad_FaceButton_Bottom...")),
		MCPParam::Optional(TEXT("text"), EType::String, TEXT("Characters to type into the focused widget, one character event each, instead of a key")),
		MCPParam::Optional(TEXT("event"), EType::String, TEXT("press (default: down then up) | down | up")).Enum({ TEXT("press"), TEXT("down"), TEXT("up") }),
		MCPParam::Optional(TEXT("pie_instance"), EType::Integer, TEXT("FWorldContext::PIEInstance of the client whose UI gets the key. Omitted picks the editor's own player: the listen-server host, else the lowest client PIE instance")).Min(0),
		MCPParam::Optional(TEXT("client_id"), EType::Integer, ClientIdDoc).Min(0),
	}, MCPSpec::ExactlyOne({ { TEXT("key") }, { TEXT("text") } }).ContractExempt(TEXT("Sends key events into the running PIE session")));
	Registry.RegisterHandler(TEXT("pie_remote_result"), &PieRemoteResult, {
		MCPParam::Required(TEXT("request_id"), EType::String, TEXT("injection_id or request_id a relayed call returned")).Alias(TEXT("injection_id")),
	});

	// Multiplayer acceptance runs
	Registry.RegisterHandler(TEXT("pie_uat_run"), &PieUatRun, {
		MCPParam::Optional(TEXT("scenario"), EType::Object, TEXT("Scenario object: {name, map, pie:{players, net_mode, one_process, windowless, client_fps}, join_timeout_s, settle_ms, steps:[{name, do[], expect[{log host|client:N, pattern (regex), min, max, since step|run}], forbid[], window_ms}]}. A rule reads only lines logged after its step began unless since is run; see docs/pie.md")),
		MCPParam::Optional(TEXT("path"), EType::String, TEXT("Scenario JSON file, relative to the project directory")),
	}, MCPSpec::ExactlyOne({ { TEXT("scenario") }, { TEXT("path") } })
		.ContractExempt(TEXT("Opens the scenario map and starts a multiplayer PIE session")));
	Registry.RegisterHandler(TEXT("pie_uat_status"), &PieUatStatus, {});
	Registry.RegisterHandler(TEXT("pie_uat_abort"), &PieUatAbort, {
		MCPParam::Optional(TEXT("reason"), EType::String, TEXT("Why the run is ended, recorded in the report")),
	}, MCPSpec::ContractExempt(TEXT("Ends the acceptance run and stops PIE")));

	// Recording
	Registry.RegisterHandler(TEXT("pie_record_arm"), &PieRecordArm, {
		MCPParam::Optional(TEXT("actions"), EType::Array, TEXT("InputAction paths to record (default: every action bound on the pawn)")).Items(EType::String),
		MCPParam::Optional(TEXT("track_values"), EType::Array, TEXT("Dotted value paths sampled each frame; sub:<Class>.<path> reads a subsystem, bone:/bonecs:<Bone>.<channel> a bone, bb:<Actor>.<Key> a blackboard key on that actor's AI controller (.x/.y/.z for a vector)")).Items(EType::String),
		MCPParam::Optional(TEXT("track_actors"), EType::Array, TEXT("Actor ids sampled for position, rotation and velocity")).Items(EType::String),
		MCPParam::Optional(TEXT("axis_threshold"), EType::Number, TEXT("Axis change deadzone (default 0.15)")),
		MCPParam::Optional(TEXT("sample_hz"), EType::Integer, TEXT("Sample rate (default 60)")).Min(1),
		MCPParam::Optional(TEXT("pin_fps"), EType::Integer, TEXT("Pin PIE fps for reproducibility (default sample_hz)")),
		MCPParam::Optional(TEXT("capture_pawn_state"), EType::Boolean, TEXT("Sample the pawn transform and movement (default true)")),
		MCPParam::Optional(TEXT("capture_montage"), EType::Boolean, TEXT("Sample the active montage (default true)")),
		MCPParam::Optional(TEXT("take_record"), EType::Boolean, TEXT("Also drive Take Recorder (default false)")),
		MCPParam::Optional(TEXT("client_id"), EType::Integer, ClientIdDoc).Min(0),
		MCPParam::Optional(TEXT("pie_instance"), EType::Integer, PieInstanceDoc).Min(0),
		MCPParam::Optional(TEXT("rng_seed"), EType::Number, TEXT("Seed the stream RNG for reproducible runs")),
		MCPParam::Optional(TEXT("run_gap_frames"), EType::Integer, TEXT("Idle frames that split input runs (default 6)")),
		MCPParam::Optional(TEXT("capture_ui_pointer"), EType::Boolean, TEXT("Also record the mouse through Slate (cursor, UMG hover, click, drag, wheel) while the cursor is shown, as ui_input steps (default false)")),
		MCPParam::Optional(TEXT("recording_dir"), EType::String, TEXT("Recordings root (default Saved/MCPRecordings)")),
		MCPParam::Optional(TEXT("id"), EType::String, TEXT("Recording id (default: a timestamp)")),
	}, MCPSpec::ContractExempt(TEXT("Arms the recorder, which starts on the next PIE session")));
	Registry.RegisterHandler(TEXT("pie_record_disarm"), &PieRecordDisarm, {},
		MCPSpec::ContractExempt(TEXT("Takes no parameters and cancels an armed recording")));
	Registry.RegisterHandler(TEXT("pie_record_stop"), &PieRecordStop, {},
		MCPSpec::ContractExempt(TEXT("Takes no parameters and finalizes the recording in flight")));
	Registry.RegisterHandler(TEXT("pie_record_status"), &PieRecordStatus, {});
	Registry.RegisterHandler(TEXT("pie_record_list"), &PieRecordList, {
		MCPParam::Optional(TEXT("recording_dir"), EType::String, TEXT("Recordings root (default Saved/MCPRecordings)")),
		MCPParam::Optional(TEXT("limit"), EType::Integer, TEXT("Most rows (default 200)")).Min(1),
		MCPParam::Optional(TEXT("offset"), EType::Integer, TEXT("Rows to skip")).Min(0),
	});
	Registry.RegisterHandler(TEXT("pie_record_read"), &PieRecordRead, {
		MCPParam::Required(TEXT("id"), EType::String, TEXT("Recording id")),
		MCPParam::Optional(TEXT("file"), EType::String, TEXT("Artifact to read (default manifest)")).Enum({ TEXT("manifest"), TEXT("sequence"), TEXT("csv"), TEXT("drift"), TEXT("tracked") }),
		MCPParam::Optional(TEXT("recording_dir"), EType::String, TEXT("Recordings root (default Saved/MCPRecordings)")),
		MCPParam::Optional(TEXT("limit"), EType::Integer, TEXT("csv: most rows (default 1000)")).Min(1),
		MCPParam::Optional(TEXT("offset"), EType::Integer, TEXT("csv: first row")).Min(0),
	});
	Registry.RegisterHandler(TEXT("pie_record_delete"), &PieRecordDelete, {
		MCPParam::Required(TEXT("id"), EType::String, TEXT("Recording id")),
		MCPParam::Optional(TEXT("confirm"), EType::Boolean, TEXT("Must be true to delete")),
		MCPParam::Optional(TEXT("recording_dir"), EType::String, TEXT("Recordings root (default Saved/MCPRecordings)")),
	}, MCPSpec::ContractExempt(TEXT("Deletes a recording folder from disk")));
	Registry.RegisterHandler(TEXT("pie_mark"), &PieMark, {
		MCPParam::Required(TEXT("label"), EType::String, TEXT("Marker label")),
	}, MCPSpec::ContractExempt(TEXT("Writes a marker into the recording in flight")));

	// Replay. replay_arm and replay_run share one parser, so their params stay identical.
	const TCHAR* const StartWhenDoc = TEXT("Hold the steps until the player can act, then resume at the matching point of the recording: {pawn_at_rest (default true: speed <= max_speed_cms, default 5, and on the ground), hold_ms (default 500), log_contains, timeout_ms (default 60000)}. Replaces settle_ms");
	const TArray<FMCPParamSpec> ReplayParams = {
		MCPParam::Optional(TEXT("recording_id"), EType::String, RecordingIdDoc),
		MCPParam::Optional(TEXT("sequence_path"), EType::String, TEXT("Explicit sequence.json path")),
		MCPParam::Optional(TEXT("recording_dir"), EType::String, RecordingDirDoc),
		MCPParam::Optional(TEXT("steps"), EType::Array, TEXT("Inline step array, instead of a recording")).Items(EType::Object),
		MCPParam::Optional(TEXT("settle_ms"), EType::Integer, TEXT("Settle delay before playback (default 500)")).Min(0),
		MCPParam::Optional(TEXT("sample_hz"), EType::Integer, TEXT("Inline steps: sample rate (default 60)")).Min(1),
		MCPParam::Optional(TEXT("rng_seed"), EType::Number, TEXT("Inline steps: RNG seed")),
		MCPParam::Optional(TEXT("pin_fps"), EType::Integer, TEXT("Pin PIE fps during replay")),
		MCPParam::Optional(TEXT("apply_rng_seed"), EType::Boolean, TEXT("Re-apply the recorded seed (default true)")),
		MCPParam::Optional(TEXT("record_drift"), EType::Boolean, TEXT("Record drift against the source (default true)")),
		MCPParam::Optional(TEXT("auto_stop_pie"), EType::Boolean, TEXT("End PIE when the replay completes (replay_arm default false, replay_run default true)")),
		MCPParam::Optional(TEXT("eject"), EType::Boolean, TEXT("Eject to a spectator camera during replay")),
		MCPParam::Optional(TEXT("lock_input"), EType::Boolean, TEXT("Block the user's keyboard, mouse and gamepad from the PIE game while the replay runs, so only the recording drives the player; Esc, Shift+F1 and F8 still work, and monitor mode ignores it (default false)")),
		MCPParam::Optional(TEXT("time_scale"), EType::Number, TEXT("Playback speed multiplier (default 1)")),
		MCPParam::Optional(TEXT("mode"), EType::String, TEXT("replay drives input; monitor only samples (default replay)")).Enum({ TEXT("replay"), TEXT("monitor") }),
		MCPParam::Optional(TEXT("capture_frame_every"), EType::Integer, TEXT("Capture a viewport JPEG every N steps and build a contact sheet")).Min(0),
		MCPParam::Optional(TEXT("encode_gif"), EType::Boolean, TEXT("Also encode an animated GIF (default false)")),
		MCPParam::Optional(TEXT("fixed_timestep"), EType::Boolean, TEXT("Fixed 1/pin_fps delta during replay (default false)")),
		MCPParam::Optional(TEXT("client_id"), EType::Integer, ClientIdDoc).Min(0),
		MCPParam::Optional(TEXT("pie_instance"), EType::Integer, PieInstanceDoc).Min(0),
		MCPParam::Optional(TEXT("drift_thresholds"), EType::Object, TEXT("{position_cm, rotation_deg, velocity_cms, tracked_default, tracked:{path: threshold}}")),
		MCPParam::Optional(TEXT("start_when"), EType::Object, StartWhenDoc),
	};
	Registry.RegisterHandler(TEXT("pie_replay_arm"), &PieReplayArm, ReplayParams,
		MCPSpec::ContractExempt(TEXT("Arms the replayer, which drives the next PIE session")));
	Registry.RegisterHandler(TEXT("pie_replay_run"), &PieReplayRun, ReplayParams,
		MCPSpec::ContractExempt(TEXT("Arms the replayer and starts PIE")));
	Registry.RegisterHandler(TEXT("pie_replay_disarm"), &PieReplayDisarm, {},
		MCPSpec::ContractExempt(TEXT("Takes no parameters and cancels an armed replay")));
	Registry.RegisterHandler(TEXT("pie_replay_stop"), &PieReplayStop, {},
		MCPSpec::ContractExempt(TEXT("Takes no parameters and stops the replay in flight")));
	Registry.RegisterHandler(TEXT("pie_replay_status"), &PieReplayStatus, {});
	Registry.RegisterHandler(TEXT("pie_replay_analyze"), &PieReplayAnalyze, {
		MCPParam::Optional(TEXT("recording_id"), EType::String, RecordingIdDoc),
		MCPParam::Optional(TEXT("recording_dir"), EType::String, RecordingDirDoc),
		MCPParam::Optional(TEXT("limit"), EType::Integer, TEXT("Most frames_over_threshold entries returned (default 50)")).Min(0),
		MCPParam::Optional(TEXT("offset"), EType::Integer, TEXT("First frames_over_threshold entry returned")).Min(0),
	});
	Registry.RegisterHandler(TEXT("pie_replay_state"), &PieReplayState, {
		MCPParam::Optional(TEXT("recording_id"), EType::String, RecordingIdDoc),
		MCPParam::Optional(TEXT("recording_dir"), EType::String, RecordingDirDoc),
		MCPParam::Optional(TEXT("at_time"), EType::Number, TEXT("Seconds to sample, interpolated (default: the last frame)")),
		MCPParam::Optional(TEXT("at_frame"), EType::Integer, TEXT("Frame index to sample, instead of at_time")).Min(0),
		MCPParam::Optional(TEXT("apply"), EType::Boolean, TEXT("Teleport the live PIE pawn to the recorded pose (default false). On a net client the server's pawn for that player moves too, so the server does not correct it back")),
		MCPParam::Optional(TEXT("pie_instance"), EType::Integer, TEXT("With apply: FWorldContext PIEInstance whose player to move (default the active PIE world)")).Min(0),
		MCPParam::Optional(TEXT("client_id"), EType::Integer, TEXT("With apply: local-player index inside that PIE world (default 0)")).Min(0),
	}, MCPSpec::ContractExempt(TEXT("With apply it moves the live PIE pawn")));

	// Reproduction tests and assertions
	Registry.RegisterHandler(TEXT("pie_test_scaffold"), &PieTestScaffold, {
		MCPParam::Optional(TEXT("recording_id"), EType::String, RecordingIdDoc),
		MCPParam::Optional(TEXT("recording_dir"), EType::String, RecordingDirDoc),
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("Test name (default repro)")),
		MCPParam::Optional(TEXT("max_position_drift_cm"), EType::Number, TEXT("Most position drift allowed (default 10)")),
		MCPParam::Optional(TEXT("max_velocity_drift_cms"), EType::Number, TEXT("Most velocity drift allowed (default 50)")),
		MCPParam::Optional(TEXT("max_rotation_drift_deg"), EType::Number, TEXT("Most rotation drift allowed (default 5)")),
		MCPParam::Optional(TEXT("max_errors"), EType::Integer, TEXT("Most errors logged during the run (default 0)")).Min(0),
		MCPParam::Optional(TEXT("start_when"), EType::Object, TEXT("Replay gate test_run uses, as replay_run's start_when")),
	}, MCPSpec::ContractExempt(TEXT("Writes test.json beside the recording")));
	Registry.RegisterHandler(TEXT("pie_test_run"), &PieTestRun, {
		MCPParam::Optional(TEXT("test_path"), EType::String, TEXT("Explicit test.json path")),
		MCPParam::Optional(TEXT("recording_id"), EType::String, RecordingIdDoc),
		MCPParam::Optional(TEXT("recording_dir"), EType::String, RecordingDirDoc),
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("Test name (default repro)")),
		MCPParam::Optional(TEXT("auto_run"), EType::Boolean, TEXT("Drive the replay when no drift.json exists yet (default true)")),
	}, MCPSpec::ContractExempt(TEXT("Replays the recording in PIE")));
	Registry.RegisterHandler(TEXT("pie_test_list"), &PieTestList, {
		MCPParam::Optional(TEXT("recording_id"), EType::String, RecordingIdDoc),
		MCPParam::Optional(TEXT("recording_dir"), EType::String, RecordingDirDoc),
	});
	Registry.RegisterHandler(TEXT("pie_assert_eval"), &PieAssertEval, {
		MCPParam::Optional(TEXT("run_id"), EType::String, TEXT("Observation run id (resolves observation.csv under output_dir)")),
		MCPParam::Optional(TEXT("output_dir"), EType::String, TEXT("Observation root (default Saved/MCPObservations)")),
		MCPParam::Optional(TEXT("recording_dir"), EType::String, TEXT("Recording or replay folder (resolves recording.csv)")),
		MCPParam::Optional(TEXT("recording_id"), EType::String, RecordingIdDoc),
		MCPParam::Optional(TEXT("csv_path"), EType::String, TEXT("Explicit per-frame series CSV")),
		MCPParam::Optional(TEXT("assertions"), EType::Array, TEXT("Predicates {name, channel|event, op, value|min+max|tol, hold, from_s, to_s, within_s, after_event, severity}; omitted reads test_path's predicates")).Items(EType::Object),
		MCPParam::Optional(TEXT("test_path"), EType::String, TEXT("Scenario json whose predicates block is evaluated when assertions is omitted")),
	}, MCPSpec::ContractExempt(TEXT("Writes verdict.json beside the series it evaluates")));
	Registry.RegisterHandler(TEXT("pie_record_diff"), &PieRecordDiff, {
		MCPParam::Required(TEXT("a_id"), EType::String, TEXT("First recording id")),
		MCPParam::Required(TEXT("b_id"), EType::String, TEXT("Second recording id")),
		MCPParam::Optional(TEXT("recording_dir"), EType::String, TEXT("Recordings root (default Saved/MCPRecordings)")),
		MCPParam::Optional(TEXT("position_cm"), EType::Number, TEXT("Position drift threshold (default 5)")),
		MCPParam::Optional(TEXT("rotation_deg"), EType::Number, TEXT("Rotation drift threshold (default 2)")),
		MCPParam::Optional(TEXT("velocity_cms"), EType::Number, TEXT("Velocity drift threshold (default 25)")),
		MCPParam::Optional(TEXT("tracked_default"), EType::Number, TEXT("Default tracked-value threshold")),
		MCPParam::Optional(TEXT("tracked_thresholds"), EType::Object, TEXT("Per-path tracked-value thresholds {path: threshold}")),
		MCPParam::Optional(TEXT("align"), EType::String, TEXT("auto (default) pairs a's rows with b's shifted by the row offset that best matches the two trajectories, so input landing a few frames later is not read as drift; index pairs rows by index. The result's alignment reports the offset")).Enum({
			TEXT("auto"), TEXT("index") }),
		MCPParam::Optional(TEXT("max_offset_rows"), EType::Integer, TEXT("align=auto: largest shift tried, in rows either way (default 30)")).Min(0),
	});

	// Declarative scenarios
	Registry.RegisterHandler(TEXT("pie_scenario_scaffold"), &PieScenarioScaffold, {
		MCPParam::Optional(TEXT("recording_id"), EType::String, RecordingIdDoc),
		MCPParam::Optional(TEXT("recording_dir"), EType::String, RecordingDirDoc),
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("Scenario name (default scenario)")),
		MCPParam::Optional(TEXT("max_errors"), EType::Integer, TEXT("no-errors predicate threshold (default 0)")).Min(0),
	}, MCPSpec::ContractExempt(TEXT("Writes scenario.json beside the recording")));
	Registry.RegisterHandler(TEXT("pie_scenario_validate"), &PieScenarioValidate, {
		MCPParam::Optional(TEXT("scenario_path"), EType::String, TEXT("Path to a scenario.json")),
		MCPParam::Optional(TEXT("scenario"), EType::Object, TEXT("Inline scenario object")),
	}, MCPSpec::ExactlyOne({ { TEXT("scenario_path") }, { TEXT("scenario") } }));

	// Observation profiles
	const TCHAR* const TrackedValuesDoc = TEXT("Value paths, or {path, drift_threshold} objects");
	Registry.RegisterHandler(TEXT("pie_profile_create"), &PieProfileCreate, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("Asset name")),
		MCPParam::Optional(TEXT("package_path"), EType::String, TEXT("Content folder (default /Game/Observation)")),
		MCPSharedParam::OnConflict().Describe(TEXT("What to do when the asset exists (default skip)")).Enum({ TEXT("skip"), TEXT("replace") }),
		MCPParam::Optional(TEXT("tracked_values"), EType::Array, TrackedValuesDoc),
		MCPParam::Optional(TEXT("tracked_actors"), EType::Array, TEXT("Actor ids to track")).Items(EType::String),
		MCPParam::Optional(TEXT("tracked_widgets"), EType::Array, TEXT("Widget class names or paths, or widget names, sampled as visible true or false")).Items(EType::String),
		MCPParam::Optional(TEXT("capture_pawn_state"), EType::Boolean, TEXT("Sample the pawn transform and movement")),
		MCPParam::Optional(TEXT("capture_montage"), EType::Boolean, TEXT("Sample the active montage")),
		MCPParam::Optional(TEXT("position_threshold_cm"), EType::Number, TEXT("Position drift threshold")),
		MCPParam::Optional(TEXT("rotation_threshold_deg"), EType::Number, TEXT("Rotation drift threshold")),
		MCPParam::Optional(TEXT("velocity_threshold_cms"), EType::Number, TEXT("Velocity drift threshold")),
		MCPParam::Optional(TEXT("tracked_value_default_threshold"), EType::Number, TEXT("Default tracked-value threshold")),
	}, MCPSpec::ContractExempt(TEXT("Creates an observation profile asset")));
	Registry.RegisterHandler(TEXT("pie_profile_read"), &PieProfileRead, {
		MCPParam::Required(TEXT("path"), EType::String, TEXT("Profile asset path")),
	});
	Registry.RegisterHandler(TEXT("pie_profile_update"), &PieProfileUpdate, {
		MCPParam::Required(TEXT("path"), EType::String, TEXT("Profile asset path")),
		MCPParam::Optional(TEXT("tracked_values"), EType::Array, TEXT("Replaces the tracked values")),
		MCPParam::Optional(TEXT("tracked_actors"), EType::Array, TEXT("Replaces the tracked actors")).Items(EType::String),
		MCPParam::Optional(TEXT("tracked_widgets"), EType::Array, TEXT("Replaces the tracked widgets")).Items(EType::String),
		MCPParam::Optional(TEXT("capture_pawn_state"), EType::Boolean, TEXT("Sample the pawn transform and movement")),
		MCPParam::Optional(TEXT("capture_montage"), EType::Boolean, TEXT("Sample the active montage")),
		MCPParam::Optional(TEXT("position_threshold_cm"), EType::Number, TEXT("Position drift threshold")),
		MCPParam::Optional(TEXT("rotation_threshold_deg"), EType::Number, TEXT("Rotation drift threshold")),
		MCPParam::Optional(TEXT("velocity_threshold_cms"), EType::Number, TEXT("Velocity drift threshold")),
		MCPParam::Optional(TEXT("tracked_value_default_threshold"), EType::Number, TEXT("Default tracked-value threshold")),
	}, MCPSpec::ContractExempt(TEXT("Writes and saves the profile asset")));
	Registry.RegisterHandler(TEXT("pie_profile_delete"), &PieProfileDelete, {
		MCPParam::Required(TEXT("path"), EType::String, TEXT("Profile asset path")),
		MCPParam::Optional(TEXT("confirm"), EType::Boolean, TEXT("Must be true to delete")),
	}, MCPSpec::ContractExempt(TEXT("Deletes the profile asset")));
	Registry.RegisterHandler(TEXT("pie_profile_list"), &PieProfileList, {
		MCPParam::Optional(TEXT("directory"), EType::String, TEXT("Content path prefix (default /Game)")),
	});

	// Observation runs
	Registry.RegisterHandler(TEXT("pie_observe_arm"), &PieObserveArm, {
		MCPParam::Required(TEXT("profile"), EType::String, TEXT("Observation profile asset path")),
		MCPParam::Optional(TEXT("output_dir"), EType::String, TEXT("Observation root (default Saved/MCPObservations)")),
		MCPParam::Optional(TEXT("sample_hz"), EType::Integer, TEXT("Sample rate (default 60)")).Min(1),
		MCPParam::Optional(TEXT("client_id"), EType::Integer, ClientIdDoc).Min(0),
		MCPParam::Optional(TEXT("pie_instance"), EType::Integer, PieInstanceDoc).Min(0),
		MCPParam::Optional(TEXT("pin_fps"), EType::Integer, TEXT("Pin PIE fps while observing")),
	}, MCPSpec::ContractExempt(TEXT("Arms the observer, which starts on the next PIE session")));
	Registry.RegisterHandler(TEXT("pie_observe_disarm"), &PieObserveDisarm, {},
		MCPSpec::ContractExempt(TEXT("Takes no parameters and cancels armed observations")));
	Registry.RegisterHandler(TEXT("pie_observe_stop"), &PieObserveStop, {},
		MCPSpec::ContractExempt(TEXT("Takes no parameters and finalizes the observation in flight")));
	Registry.RegisterHandler(TEXT("pie_observe_status"), &PieObserveStatus, {});
	Registry.RegisterHandler(TEXT("pie_observe_list"), &PieObserveList, {
		MCPParam::Optional(TEXT("output_dir"), EType::String, TEXT("Observation root (default Saved/MCPObservations)")),
		MCPParam::Optional(TEXT("limit"), EType::Integer, TEXT("Most rows (default 200)")).Min(1),
	});
	Registry.RegisterHandler(TEXT("pie_observe_read"), &PieObserveRead, {
		MCPParam::Required(TEXT("run_id"), EType::String, TEXT("Observation run id")),
		MCPParam::Optional(TEXT("output_dir"), EType::String, TEXT("Observation root (default Saved/MCPObservations)")),
		MCPParam::Optional(TEXT("file"), EType::String, TEXT("Artifact to read; series returns per-channel time series (default manifest)")).Enum({ TEXT("manifest"), TEXT("csv"), TEXT("tracked"), TEXT("series"), TEXT("widgets") }),
		MCPParam::Optional(TEXT("limit"), EType::Integer, TEXT("csv/tracked: most rows (default 1000)")).Min(1),
		MCPParam::Optional(TEXT("offset"), EType::Integer, TEXT("csv/tracked: first row")).Min(0),
		MCPParam::Optional(TEXT("channels"), EType::String, TEXT("series: comma-separated columns (default: every t:* plus speed2d, gpu_ms, game_ms)")),
		MCPParam::Optional(TEXT("threshold"), EType::Number, TEXT("series: report the first frame where |value| exceeds this")),
		MCPParam::Optional(TEXT("include_values"), EType::Boolean, TEXT("series: include the downsampled values (default false)")),
		MCPParam::Optional(TEXT("max_points"), EType::Integer, TEXT("series: most values per channel (default 500)")).Min(1),
	});

	// Live PIE introspection
	Registry.RegisterHandler(TEXT("pie_anim_state"), &GetPieAnimState, {
		MCPParam::Required(TEXT("actorLabel"), EType::String, TEXT("Actor label or name in PIE")),
	});
	Registry.RegisterHandler(TEXT("pie_anim_properties"), &GetPieAnimProperties, {
		MCPParam::Required(TEXT("actorLabel"), EType::String, TEXT("Actor label or name in PIE")),
		MCPParam::Optional(TEXT("propertyNames"), EType::Array, TEXT("Property names to read (default: all)")).Items(EType::String),
	});
	Registry.RegisterHandler(TEXT("pie_active_sounds"), &PieActiveSounds, {
		MCPParam::Optional(TEXT("pieInstance"), EType::Integer, TEXT("PIE world to read; default the active one")),
		MCPParam::Optional(TEXT("includeDevice"), EType::Boolean, TEXT("Also read the PIE audio device's active sounds, with playback time and resolved volume (default true)")),
	});
	Registry.RegisterHandler(TEXT("pie_montage"), &PieMontage, {
		MCPParam::Required(TEXT("actorLabel"), EType::String, TEXT("Actor label or name in PIE")),
		MCPParam::Optional(TEXT("componentName"), EType::String, TEXT("SkeletalMeshComponent to drive; default the first one with an anim instance")),
		MCPParam::Optional(TEXT("op"), EType::String, TEXT("play | seek | pause | resume | stop | status (default status)")).Enum({ TEXT("play"), TEXT("seek"), TEXT("pause"), TEXT("resume"), TEXT("stop"), TEXT("status") }),
		MCPParam::Optional(TEXT("montagePath"), EType::String, TEXT("AnimMontage asset; required for play, default the active montage otherwise")),
		MCPParam::Optional(TEXT("position"), EType::Number, TEXT("play or seek: position in seconds to jump to")),
		MCPParam::Optional(TEXT("section"), EType::String, TEXT("play or seek: section to jump to")),
		MCPParam::Optional(TEXT("rate"), EType::Number, TEXT("play: play rate (default 1); resume or seek: a new play rate")),
		MCPParam::Optional(TEXT("pause"), EType::Boolean, TEXT("play or seek: pause at the position in the same call, so the pose is held exactly (default false)")),
		MCPParam::Optional(TEXT("blendOutTime"), EType::Number, TEXT("stop: blend-out seconds (default the montage's own)")),
	});

	// Session log
	const TCHAR* const SessionDoc = TEXT("Session id under Saved/MCPSessions (default: the live or most recent session)");
	const TCHAR* const SessionDirDoc = TEXT("Absolute session folder, overriding session");
	Registry.RegisterHandler(TEXT("pie_session_errors"), &PieSessionErrors, {
		MCPParam::Optional(TEXT("session"), EType::String, SessionDoc),
		MCPParam::Optional(TEXT("session_dir"), EType::String, SessionDirDoc),
		MCPParam::Optional(TEXT("min_verbosity"), EType::String, TEXT("Lowest severity kept (default warning)")).Enum({ TEXT("error"), TEXT("warning") }),
	});
	Registry.RegisterHandler(TEXT("pie_session_log"), &PieSessionLog, {
		MCPParam::Optional(TEXT("session"), EType::String, SessionDoc),
		MCPParam::Optional(TEXT("session_dir"), EType::String, SessionDirDoc),
		MCPParam::Optional(TEXT("min_verbosity"), EType::String, TEXT("Lowest severity kept (default log)")).Enum({ TEXT("error"), TEXT("warning"), TEXT("display"), TEXT("log"), TEXT("verbose") }),
		MCPParam::Optional(TEXT("category"), EType::String, TEXT("Exact log category, such as LogTemp")),
		MCPParam::Optional(TEXT("contains"), EType::String, TEXT("Substring the message must contain")),
		MCPParam::Optional(TEXT("limit"), EType::Integer, TEXT("Most rows (default 200)")).Min(1),
		MCPParam::Optional(TEXT("offset"), EType::Integer, TEXT("First row")).Min(0),
		MCPParam::Optional(TEXT("max_message_chars"), EType::Integer, TEXT("Longest message returned; longer ones are cut and marked truncated (default 500, 0 for no limit)")).Min(0),
	});

	// Profiling
	Registry.RegisterHandler(TEXT("pie_perf_summary"), &PiePerfSummary, {
		MCPParam::Optional(TEXT("recording_id"), EType::String, TEXT("Recording id under the recordings root (default: the newest recording)")),
		MCPParam::Optional(TEXT("recording_dir"), EType::String, RecordingDirDoc),
	});

	RegisterArrangementHandlers(Registry);
}
