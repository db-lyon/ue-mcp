#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"

class UWorld;
class AActor;

/**
 * On-disk format for the PIE record / replay system.
 *
 * A recording lives in <ProjectSavedDir>/MCPRecordings/<id>/ and contains:
 *   - manifest.json   Top-level metadata, action list, markers, file pointers
 *   - sequence.json   Replay-ready step list (input_tape / hold / mark / capture / console / ui_input)
 *   - recording.csv   Per-frame samples for analysis (pandas/jq friendly)
 *   - drift.json      Per-frame deltas vs source recording (only after a replay)
 *
 * Schema is versioned at the top of every JSON file. The current version is 2.
 *
 * This header defines the in-memory structs and pure read/write helpers. There
 * are no UObject lifetimes here; safe to call from any thread that owns its
 * own copies of the structs.
 */
namespace MCPPIE
{
	// v2 (item 4a/1c/2b): added drift summary block, perf CSV columns, and series
	// reads. All additive; readers accept any version <= kFormatVersion.
	constexpr int32 kFormatVersion = 2;

	enum class EActionValueType : uint8
	{
		Boolean,
		Axis1D,
		Axis2D,
		Axis3D
	};

	FString ActionValueTypeToString(EActionValueType Type);
	bool ParseActionValueType(const FString& Str, EActionValueType& Out);

	struct FActionSpec
	{
		FString Name;
		FString Path;
		EActionValueType ValueType = EActionValueType::Boolean;
	};

	struct FTrackedValueSpec
	{
		FString Path;
		FString Type;
	};

	struct FMarker
	{
		uint64 Frame = 0;
		double Time = 0.0;
		FString Label;
		TSharedPtr<FJsonObject> Metadata;
	};

	struct FManifest
	{
		int32 Version = kFormatVersion;
		FString Id;
		FString StartedAt;
		FString EndedAt;
		double DurationSeconds = 0.0;
		int32 TotalFrames = 0;
		int32 SampleHz = 60;
		int32 PinMaxFPS = 60;
		int64 RngSeed = 0;
		FString PIEWorld;
		FString PawnClass;
		// Local-player index inside recorded PIEInstance-selected world.
		int32 ClientId = 0;
		int32 PIEInstance = INDEX_NONE;
		float AxisThreshold = 0.15f;
		// "raw": sequence.json holds the value that reached each action before its own modifiers and triggers
		// (#2097). Empty in older recordings, whose sequence holds the action's final value.
		FString InputValues;
		TArray<FActionSpec> Actions;
		TArray<FTrackedValueSpec> TrackedValues;
		TArray<FString> TrackedActorIds;
		TArray<FMarker> Markers;
		// Attach-time problems the recording carries (unmatched actions,
		// track_values that never resolved). Absent when empty.
		TArray<FString> Warnings;
		FString CSVFile = TEXT("recording.csv");
		FString SequenceFile = TEXT("sequence.json");
		FString DriftFile;
		FString TrackedActorsFile;
	};

	// Per-frame position / rotation / velocity for a single tracked actor.
	// Resolved=false means no actor matched the user's id this frame; deltas
	// against an unresolved frame are skipped rather than treated as zero.
	struct FActorState
	{
		FVector Location = FVector::ZeroVector;
		FRotator Rotation = FRotator::ZeroRotator;
		FVector Velocity = FVector::ZeroVector;
		bool bResolved = false;
	};

	struct FTrackedActorRow
	{
		uint64 Frame = 0;
		double Time = 0.0;
		TMap<FString, FActorState> Actors;
	};

	enum class EStepType : uint8
	{
		Input,
		Hold,
		Capture,
		Console,
		InputTape,
		Mark,
		// Cursor / Slate pointer event (#1822). Its delay_ms is on the world's
		// real-time clock, which keeps running while the game is paused; every
		// other step's delay is on world time.
		UIInput
	};

	FString StepTypeToString(EStepType Type);
	bool ParseStepType(const FString& Str, EStepType& Out);

	struct FStep
	{
		EStepType Type = EStepType::Input;
		FString Action;
		int32 DelayMs = 0;
		double ValueX = 0.0;
		double ValueY = 0.0;
		double ValueZ = 0.0;
		int32 DurationMs = 0;
		FString CaptureName;
		// capture: include the composited UMG/Slate layer (include_ui, #1934).
		bool bCaptureIncludeUI = false;
		FString Command;
		FString Label;
		TArray<FVector> TapeValues;
		// ui_input: event name (mouse_move, mouse_down, mouse_up,
		// mouse_double_click, mouse_wheel), viewport-relative position (0..1),
		// mouse button FKey name, wheel delta and UIModifier bits.
		FString UIEvent;
		double PointerX = 0.0;
		double PointerY = 0.0;
		FString UIKey;
		double WheelDelta = 0.0;
		uint8 UIModifiers = 0;
	};

	struct FSequence
	{
		int32 Version = kFormatVersion;
		FString SourceRecordingId;
		int32 SettleMs = 500;
		int32 SampleHz = 60;
		int64 RngSeed = 0;
		TArray<FStep> Steps;
	};

	struct FDriftFrameEntry
	{
		uint64 Frame = 0;          // replay frame since attach (matches frames/frame_NNNNN.jpg)
		uint64 SourceFrame = 0;    // source row it was compared with
		double Time = 0.0;         // seconds on the source timeline
		float PositionDeltaCm = 0.f;
		float VelocityDeltaCms = 0.f;
		float RotationDeltaDeg = 0.f;
		// Signed replay minus source, so the direction of a difference reads.
		FVector PositionDelta = FVector::ZeroVector;
		FVector VelocityDelta = FVector::ZeroVector;
	};

	// Aggregated per-tracked-actor drift across all sampled frames.
	struct FActorDrift
	{
		float MaxPositionCm = 0.f;
		float MaxRotationDeg = 0.f;
		float MaxVelocityCms = 0.f;
		int32 FramesUnresolvedInSource = 0;
		int32 FramesUnresolvedInReplay = 0;
	};

	// The single frame/channel where the replay first diverged past threshold.
	// The most actionable field in the whole report (item 1c).
	struct FDriftDivergence
	{
		bool bFound = false;
		uint64 Frame = 0;
		double Time = 0.0;        // seconds on the source timeline
		FString Channel;          // "position" | "velocity" | "rotation" | tracked path
		double Delta = 0.0;
		double Threshold = 0.0;
		double SourceValue = 0.0; // scalar where meaningful (velocity/rotation/tracked)
		double ReplayValue = 0.0;
	};

	// A synthesised lead the agent reads instead of the raw CSV (item 1c).
	struct FDriftSummary
	{
		bool bValid = false;
		FDriftDivergence First;
		// Channel -> max |delta| across the run, ranked descending.
		TArray<TPair<FString, float>> TopChannels;
		int32 ErrorsDuringRun = 0;
		int32 WarningsDuringRun = 0;
		FString TopError;         // most-relevant error message logged during the run
		uint64 TopErrorFrame = 0;
		FString SessionDir;       // where session_errors.json / session_log.jsonl live
	};

	struct FDriftReport
	{
		int32 Version = kFormatVersion;
		FString SourceRecordingId;
		FString ReplayStartedAt;
		int32 FramesCompared = 0;
		int32 FramesMissingInReplay = 0;
		float MaxPositionDriftCm = 0.f;
		uint64 MaxPositionDriftFrame = 0;
		float MaxVelocityDriftCms = 0.f;
		float MaxRotationDriftDeg = 0.f;
		int32 MontageSectionMismatches = 0;
		TMap<FString, float> TrackedValueMaxDeltas;
		TMap<FString, FActorDrift> ActorDrift;
		TArray<FDriftFrameEntry> FramesOverThreshold;
		FDriftSummary Summary;
		// "time": replay frames are compared with the source row at the same
		// time on the source timeline, after the settle delay is taken off.
		FString Alignment;
		double ReplayOffsetMs = 0.0;
		// When the first input step fired on each timeline; offset_ms is the
		// residual misalignment, reported apart from drift.
		bool bHasInputOnset = false;
		double SourceInputOnsetMs = 0.0;
		double ReplayInputOnsetMs = 0.0;
		// Replay trajectory, same columns and timeline as recording.csv.
		FString ReplayCSVFile;
		// replay start_when (#1657): whether the gate opened, the source time
		// the replay resumed at and how it was chosen, and when it opened
		// (ms since the pawn attached). Blocker names what held it shut.
		bool bHasStartGate = false;
		bool bStartGatePassed = false;
		FString StartGateAnchor;
		double StartGateSourceMs = 0.0;
		double StartGateReplayMs = 0.0;
		FString StartGateBlocker;
	};

	// CSV row used by both the recorder (writing) and the replayer / diff
	// (reading). Action values are keyed by action name; reflection-tracked
	// values are keyed by their dotted path.
	struct FCSVRow
	{
		uint64 Frame = 0;
		double Time = 0.0;
		double Dt = 0.0;
		FVector PawnLocation = FVector::ZeroVector;
		FRotator PawnRotation = FRotator::ZeroRotator;
		FVector PawnVelocity = FVector::ZeroVector;
		float Speed2D = 0.f;
		FString MontageSection;
		TMap<FString, FVector> ActionValues;
		// The value that reached each action before its own modifiers and triggers (#2097), when the sampler
		// captures it. Zero on a frame the engine did not evaluate the action. Not written to recording.csv.
		TMap<FString, FVector> RawActionValues;
		TMap<FString, double> TrackedValues;
		TArray<FString> EdgeEvents;
		// Per-frame performance (item 4a). Written to recording.csv as
		// game_ms/render_ms/gpu_ms/mem_mb; consumed by perf_summary.
		float GameMs = 0.f;
		float RenderMs = 0.f;
		float GpuMs = 0.f;
		float MemMB = 0.f;
	};

	// ── JSON serialization ───────────────────────────────────────────────

	TSharedRef<FJsonObject> ManifestToJson(const FManifest& M);
	bool ManifestFromJson(const TSharedRef<FJsonObject>& Obj, FManifest& Out, FString& OutError);

	TSharedRef<FJsonObject> SequenceToJson(const FSequence& S);
	bool SequenceFromJson(const TSharedRef<FJsonObject>& Obj, FSequence& Out, FString& OutError);

	TSharedRef<FJsonObject> DriftToJson(const FDriftReport& D);
	bool DriftFromJson(const TSharedRef<FJsonObject>& Obj, FDriftReport& Out, FString& OutError);

	// ── File IO (UTF-8, no BOM) ──────────────────────────────────────────

	bool SaveManifest(const FString& Path, const FManifest& M, FString& OutError);
	bool LoadManifest(const FString& Path, FManifest& Out, FString& OutError);

	bool SaveSequence(const FString& Path, const FSequence& S, FString& OutError);
	bool LoadSequence(const FString& Path, FSequence& Out, FString& OutError);

	bool SaveDrift(const FString& Path, const FDriftReport& D, FString& OutError);
	bool LoadDrift(const FString& Path, FDriftReport& Out, FString& OutError);

	// tracked.jsonl: one JSON object per line, ordered by frame.
	bool SaveTrackedActorsJSONL(const FString& Path, const TArray<FTrackedActorRow>& Rows, FString& OutError);
	bool LoadTrackedActorsJSONL(const FString& Path, TArray<FTrackedActorRow>& OutRows, FString& OutError);

	// ── CSV writing ──────────────────────────────────────────────────────

	struct FCSVHeader
	{
		FString RecordingId;
		int32 SampleHz = 60;
		int64 RngSeed = 0;
		TArray<FActionSpec> Actions;
		TArray<FTrackedValueSpec> TrackedValues;
	};

	// Build the two-line CSV header (a `#` comment line plus the column header).
	// The Body buffer is appended to per row; flush by calling SaveCSV.
	FString BuildCSVHeader(const FCSVHeader& H);
	void AppendCSVRow(FString& Body, const FCSVRow& Row, const FCSVHeader& H);
	bool SaveCSV(const FString& Path, const FString& HeaderAndBody, FString& OutError);
	// Quote-aware split of a single CSV line (handles "a,b" and "" escaping).
	TArray<FString> SplitCSVLine(const FString& Line);

	// ── Recording-directory helpers ──────────────────────────────────────

	// Default root: <ProjectSavedDir>/MCPRecordings/
	FString DefaultRecordingsRoot();
	FString MakeRecordingId(const FString& Override = FString());
	FString MakeRecordingDir(const FString& Root, const FString& Id);

	// Resolve an actor in a PIE world by exact name, class name, full path,
	// or path-suffix. First match in TActorIterator order wins. Shared by the
	// recorder (initial resolve), the replayer (re-resolve in the new world),
	// and pie_snapshot.
	AActor* FindActorById(UWorld* World, const FString& Id);

	// The entry of a recorded input tape a frame plays, from the frame's time
	// since the step started: the nearest entry, never one before the first.
	// The recorder counts a run's entries with the same rounding, so the run's
	// last row is always inside its tape (#2132).
	inline int32 TapeEntryNearest(double MsFromStepStart, int32 SampleHz)
	{
		return FMath::Max(0, FMath::RoundToInt(MsFromStepStart * FMath::Max(1, SampleHz) / 1000.0));
	}

	inline FString ISOTimestampNow()
	{
		return FDateTime::Now().ToString(TEXT("%Y-%m-%dT%H:%M:%S"));
	}

	// Read a JSON file into an object, or return an unset pointer if the file
	// is missing or does not parse. Shared rather than copied per handler: the
	// handler files are compiled as one unity translation unit, so two file
	// local definitions of the same signature collide at compile time under
	// some unity groupings and not others.
	inline TSharedPtr<FJsonObject> LoadJsonFile(const FString& Path)
	{
		FString Str;
		if (!FFileHelper::LoadFileToString(Str, *Path)) return nullptr;
		TSharedPtr<FJsonObject> Obj;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Str);
		if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid()) return nullptr;
		return Obj;
	}
}
