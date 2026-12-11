#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonValue.h"
#include "Dom/JsonObject.h"

class FMCPHandlerRegistry;

/**
 * The pie category: record, replay, observe, diff, inject input, and run
 * test scripts during Play-In-Editor sessions. Bridge methods are named
 * pie_<action>; the TS tool exposes them unprefixed as pie(<action>).
 */
class FPIEHandlers
{
public:
	static void RegisterHandlers(FMCPHandlerRegistry& Registry);

	/** Recorder, replayer, observer, session log, script runner, panel and toolbar. Called once from the module. */
	static void StartupSystems();
	static void ShutdownSystems();

	static TSharedPtr<FJsonValue> ViewTrace(const TSharedPtr<FJsonObject>& Params);

	// Live streaming over Pixel Streaming 2 (PIEHandlers_Stream.cpp)
	static TSharedPtr<FJsonValue> PieStreamStart(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieStreamStop(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieStreamStatus(const TSharedPtr<FJsonObject>& Params);

	// PIE inspection
	static TSharedPtr<FJsonValue> GetPieAnimState(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetPieAnimProperties(const TSharedPtr<FJsonObject>& Params);
	// #1810: play, seek, pause, resume and stop a montage on a PIE actor.
	static TSharedPtr<FJsonValue> PieMontage(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieActiveSounds(const TSharedPtr<FJsonObject>& Params);

	// Session log / errors
	static TSharedPtr<FJsonValue> PieSessionErrors(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieSessionLog(const TSharedPtr<FJsonObject>& Params);

	// Profiling
	static TSharedPtr<FJsonValue> PiePerfSummary(const TSharedPtr<FJsonObject>& Params);

	// Reproduction tests
	static TSharedPtr<FJsonValue> PieTestScaffold(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieTestRun(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieTestList(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieAssertEval(const TSharedPtr<FJsonObject>& Params);

	// Declarative scenario
	static TSharedPtr<FJsonValue> PieScenarioScaffold(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieScenarioValidate(const TSharedPtr<FJsonObject>& Params);

	// Input injection
	static TSharedPtr<FJsonValue> InjectInput(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> InjectInputStart(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> InjectInputUpdate(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> InjectInputStop(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> InjectInputTape(const TSharedPtr<FJsonObject>& Params);

	// Pawn driving
	static TSharedPtr<FJsonValue> PieDrivePawn(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieDriveStatus(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieDriveStop(const TSharedPtr<FJsonObject>& Params);

	// Multiplayer players
	static TSharedPtr<FJsonValue> PieClients(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieConsole(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieRemoteResult(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieSendKey(const TSharedPtr<FJsonObject>& Params);

	// Multiplayer acceptance runs
	static TSharedPtr<FJsonValue> PieUatRun(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieUatStatus(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieUatAbort(const TSharedPtr<FJsonObject>& Params);

	// Shared selector parsing for handlers that target a PIE instance.
	static bool ParsePIEInstance(const TSharedPtr<FJsonObject>& Params,
		int32& OutPIEInstance, FString& OutError);

	// Recording
	static TSharedPtr<FJsonValue> PieRecordArm(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieRecordDisarm(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieRecordStop(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieRecordStatus(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieRecordList(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieRecordRead(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieRecordDelete(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieMark(const TSharedPtr<FJsonObject>& Params);

	// Replay
	static TSharedPtr<FJsonValue> PieReplayArm(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieReplayRun(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieReplayDisarm(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieReplayStop(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieReplayStatus(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieReplayAnalyze(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieReplayState(const TSharedPtr<FJsonObject>& Params);

	// Diff
	static TSharedPtr<FJsonValue> PieRecordDiff(const TSharedPtr<FJsonObject>& Params);

	// Observation profiles
	static TSharedPtr<FJsonValue> PieProfileCreate(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieProfileRead(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieProfileUpdate(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieProfileDelete(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieProfileList(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieObserveArm(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieObserveDisarm(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieObserveStop(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieObserveStatus(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieObserveList(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieObserveRead(const TSharedPtr<FJsonObject>& Params);

	// Playtest Hub: play an arrangement or a region, record into a clip (PIEHandlers_Arrangement.cpp)
	static void RegisterArrangementHandlers(FMCPHandlerRegistry& Registry);
	static TSharedPtr<FJsonValue> PieArrangementPlay(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieArrangementStatus(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieArrangementStop(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieArrangementVerdict(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieClipRecordStart(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieClipRecordStop(const TSharedPtr<FJsonObject>& Params);
};
