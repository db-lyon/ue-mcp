#include "Handlers/PIE/PIEInputRecorder.h"
#include "Handlers/PIE/PIETakeRecorderBridge.h"
#include "Handlers/PIE/PIELog.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DateTime.h"
#include "Misc/Paths.h"
#include "Math/UnrealMathUtility.h"
#include "Containers/StringConv.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Handlers/PIE/PIEWorldResolver.h"

namespace MCPPIE
{
	namespace
	{
		void SampleTrackedActors(UWorld* World,
		                         const TArray<FString>& Ids,
		                         TMap<FString, TWeakObjectPtr<AActor>>& Cache,
		                         FTrackedActorRow& OutRow)
		{
			for (const FString& Id : Ids)
			{
				FActorState S;
				AActor* A = nullptr;
				if (TWeakObjectPtr<AActor>* Cached = Cache.Find(Id))
				{
					A = Cached->Get();
				}
				if (!A)
				{
					A = FindActorById(World, Id);
					if (A) Cache.Add(Id, A);
				}
				if (A)
				{
					S.Location = A->GetActorLocation();
					S.Rotation = A->GetActorRotation();
					S.Velocity = A->GetVelocity();
					S.bResolved = true;
				}
				OutRow.Actors.Add(Id, S);
			}
		}

		constexpr double RecorderTargetResolveTimeoutSeconds = 10.0;
	}

	FPIEInputRecorder& FPIEInputRecorder::Get()
	{
		static FPIEInputRecorder Instance;
		return Instance;
	}

	void FPIEInputRecorder::Init()
	{
		if (BeginPIEHandle.IsValid()) return;
		BeginPIEHandle = FEditorDelegates::BeginPIE.AddLambda([this](bool bSim)
		{
			this->OnBeginPIE(bSim);
		});
		EndPIEHandle = FEditorDelegates::EndPIE.AddLambda([this](bool bSim)
		{
			this->OnEndPIE(bSim);
		});
	}

	void FPIEInputRecorder::Shutdown()
	{
		if (BeginPIEHandle.IsValid()) FEditorDelegates::BeginPIE.Remove(BeginPIEHandle);
		if (EndPIEHandle.IsValid())   FEditorDelegates::EndPIE.Remove(EndPIEHandle);
		BeginPIEHandle.Reset();
		EndPIEHandle.Reset();
		if (bEndFrameBound && OnEndFrameHandle.IsValid())
		{
			FCoreDelegates::OnEndFrame.Remove(OnEndFrameHandle);
		}
		OnEndFrameHandle.Reset();
		bEndFrameBound = false;
		FPSPin.Restore();
		StopUICapture();
		UICapture.Reset();
		State = ERecorderState::Idle;
		bArmed = false;
		TargetWorld.Reset();
		TargetPlayerController.Reset();
		ResolvedPIEInstance = INDEX_NONE;
		bTargetResolved = false;
		TargetResolveStartSeconds = 0.0;
		TargetResolveError.Reset();
		LastError.Reset();
		Rows.Reset();
		Markers.Reset();
	}

	bool FPIEInputRecorder::Arm(const FRecorderArmConfig& Cfg, FString& OutError, FString& OutMessage)
	{
		if (State == ERecorderState::Recording || State == ERecorderState::WaitingForPawn)
		{
			OutError = TEXT("Recording already in flight; call pie_record_stop or wait for EndPIE.");
			return false;
		}

		Pending = Cfg;
		TargetResolveStartSeconds = 0.0;
		TargetResolveError.Reset();
		LastError.Reset();
		if (!Pending.bUserSuppliedSeed || Pending.RngSeed == 0)
		{
			Pending.RngSeed = FDateTime::Now().GetTicks() & 0x7FFFFFFF;
		}
		CurrentId = MakeRecordingId(Pending.Id);
		CurrentDir = MakeRecordingDir(Pending.RecordingsRoot, CurrentId);

		bArmed = true;
		State = ERecorderState::Armed;
		OutMessage = FString::Printf(TEXT("Armed: id=%s dir=%s seed=%lld"),
			*CurrentId, *CurrentDir, static_cast<long long>(Pending.RngSeed));

		if (GEditor && GEditor->PlayWorld)
		{
			OnBeginPIE(false);
		}

		return true;
	}

	bool FPIEInputRecorder::Disarm(FString& OutError)
	{
		if (State == ERecorderState::Recording || State == ERecorderState::WaitingForPawn)
		{
			OutError = TEXT("Recording is in flight; pie_record_stop to finalize.");
			return false;
		}
		bArmed = false;
		State = ERecorderState::Idle;
		Pending = FRecorderArmConfig();
		CurrentId.Reset();
		CurrentDir.Reset();
		return true;
	}

	void FPIEInputRecorder::OnBeginPIE(bool /*bIsSimulating*/)
	{
		if (!bArmed) return;
		bArmed = false;
		TargetWorld.Reset();
		TargetPlayerController.Reset();
		StopUICapture();
		UICapture.Reset();
		FirstRowRealTime = -1.0;
		ResolvedPIEInstance = INDEX_NONE;
		bTargetResolved = false;
		TargetResolveStartSeconds = FPlatformTime::Seconds();
		TargetResolveError.Reset();

		FPIEFrameSampler::FConfig SC;
		SC.ActionPaths       = Pending.ActionPaths;
		SC.TrackedValuePaths = Pending.TrackedValuePaths;
		SC.AxisThreshold     = Pending.AxisThreshold;
		SC.bCapturePawnState = Pending.bCapturePawnState;
		SC.bCaptureMontage   = Pending.bCaptureMontage;
		SC.ClientIndex       = Pending.ClientId;
		// sequence.json replays the value that reached each action, so its modifiers and triggers run once (#2097).
		SC.bCaptureRawInput  = true;
		Sampler.Reset();
		Sampler.SetConfig(SC);

		Rows.Reset();
		ActorRows.Reset();
		Markers.Reset();
		StartTime = FPlatformTime::Seconds();
		StartedAt = ISOTimestampNow();

		State = ERecorderState::WaitingForPawn;

		if (Pending.bTakeRecord)
		{
			FString TakeMsg;
			const bool bStarted = TakeRecorderBridge::StartFromPanel(TakeMsg);
			UE_LOG(LogMCPPIE, Log, TEXT("[PIE-REC] take_record: %s (%s)"),
				bStarted ? TEXT("started") : TEXT("skipped"), *TakeMsg);
		}

		if (!bEndFrameBound)
		{
			OnEndFrameHandle = FCoreDelegates::OnEndFrame.AddLambda([this]()
			{
				this->OnEndFrame();
			});
			bEndFrameBound = true;
		}

		UE_LOG(LogMCPPIE, Log, TEXT("[PIE-REC] Armed → BeginPIE: id=%s, waiting for pawn"), *CurrentId);
	}

	void FPIEInputRecorder::ApplyFPSPin(UWorld* PIEWorld)
	{
		if (Pending.PinFPS <= 0 || !PIEWorld) return;
		if (FPSPin.Apply(Pending.PinFPS))
		{
			UE_LOG(LogMCPPIE, Log, TEXT("[PIE-REC] t.MaxFPS pinned to %d"), Pending.PinFPS);
		}
	}

	void FPIEInputRecorder::StopUICapture()
	{
		// Unregisters from Slate but keeps the samples, which the sequence
		// is built from after the recording stops.
		if (UICapture.IsValid())
		{
			FPIEUIPointerCapture::Stop(UICapture);
		}
	}

	void FPIEInputRecorder::OnEndFrame()
	{
		if (State == ERecorderState::Idle) return;

		UWorld* PIEWorld = TargetWorld.Get();
		if (!bTargetResolved)
		{
			PIEWorldResolver::FPlayerTarget Target;
			FString Error;
			if (!PIEWorldResolver::ResolvePlayer(Pending.PIEInstance, Pending.ClientId, Target, Error))
			{
				TargetResolveError = Error;
				if (TargetResolveStartSeconds > 0.0
					&& FPlatformTime::Seconds() - TargetResolveStartSeconds >= RecorderTargetResolveTimeoutSeconds)
				{
					FinaliseCurrent();
				}
				return;
			}
			TargetWorld = Target.World;
			TargetPlayerController = Target.PlayerController;
			ResolvedPIEInstance = Target.PIEInstance;
			bTargetResolved = true;
			TargetResolveError.Reset();
			PIEWorld = Target.World;
		}

		if (!PIEWorld) return;

		if (State == ERecorderState::WaitingForPawn)
		{
			if (Sampler.AttachToPIE(PIEWorld))
			{
				// Apply RNG seed and FPS pin once attached.
				FMath::RandInit(static_cast<int32>(Pending.RngSeed));
				ApplyFPSPin(PIEWorld);

				CSVHdr = FCSVHeader();
				CSVHdr.RecordingId = CurrentId;
				CSVHdr.SampleHz = Pending.SampleHz;
				CSVHdr.RngSeed = Pending.RngSeed;
				CSVHdr.Actions = Sampler.GetActions();
				CSVHdr.TrackedValues = Sampler.GetTrackedValues();
				CSVHeader = BuildCSVHeader(CSVHdr);
				CSVBody.Reset();

				if (Pending.bCaptureUIPointer)
				{
					UICapture = FPIEUIPointerCapture::Start(PIEWorld, TargetPlayerController.Get());
					UE_LOG(LogMCPPIE, Log, TEXT("[PIE-REC] ui pointer capture %s"),
						UICapture.IsValid() ? TEXT("on") : TEXT("unavailable (Slate not initialised)"));
				}

				State = ERecorderState::Recording;
			}
			return;
		}

		if (State == ERecorderState::Recording)
		{
			const double GameTime = PIEWorld->GetTimeSeconds();
			const double Dt = PIEWorld->GetDeltaSeconds();
			const uint64 FrameNum = static_cast<uint64>(Rows.Num());
			if (FrameNum == 0)
			{
				FirstRowRealTime = PIEWorld->GetRealTimeSeconds();
			}
			FCSVRow Row = Sampler.SampleFrame(PIEWorld, FrameNum, GameTime, Dt);

			// Lift mark:* edge events into the manifest markers list.
			for (const FString& E : Row.EdgeEvents)
			{
				if (E.StartsWith(TEXT("mark:")))
				{
					FMarker M;
					M.Frame = FrameNum;
					M.Time = GameTime;
					M.Label = E.RightChop(5);
					Markers.Add(M);
				}
			}

			if (Pending.TrackedActorIds.Num() > 0)
			{
				FTrackedActorRow AR;
				AR.Frame = FrameNum;
				AR.Time = GameTime;
				SampleTrackedActors(PIEWorld, Pending.TrackedActorIds, TrackedActorCache, AR);
				ActorRows.Add(MoveTemp(AR));
			}

			// Detect late-discovered actions and rebuild CSV header.
			const TArray<FActionSpec>& CurrentActions = Sampler.GetActions();
			if (CurrentActions.Num() != CSVHdr.Actions.Num())
			{
				CSVHdr.Actions = CurrentActions;
				CSVHdr.TrackedValues = Sampler.GetTrackedValues();
				CSVHeader = BuildCSVHeader(CSVHdr);
				CSVBody.Reset();
				for (const FCSVRow& Prev : Rows)
				{
					AppendCSVRow(CSVBody, Prev, CSVHdr);
				}
			}

			AppendCSVRow(CSVBody, Row, CSVHdr);
			Rows.Add(MoveTemp(Row));
		}
	}

	void FPIEInputRecorder::OnEndPIE(bool /*bIsSimulating*/)
	{
		if (State == ERecorderState::Idle) return;
		FinaliseCurrent();
	}

	void FPIEInputRecorder::BuildSequenceSteps(FSequence& Out) const
	{
		Out.Version = kFormatVersion;
		Out.SourceRecordingId = CurrentId;
		Out.SettleMs = 500;
		Out.SampleHz = Pending.SampleHz;
		Out.RngSeed = Pending.RngSeed;

		if (Rows.Num() == 0) return;
		const double BaseTime = Rows[0].Time;
		const int32 GapTol = FMath::Max(0, Pending.RunGapFrames);

		// The raw value (before the action's own modifiers and triggers) when the sampler read it, so a replay that
		// feeds it back runs them once. Older code paths without it fall back to the action's final value.
		auto ValueAt = [this](int32 RowIdx, const FString& ActionName) -> FVector
		{
			const FCSVRow& R = Rows[RowIdx];
			const FVector* V = R.RawActionValues.Num() > 0 ? R.RawActionValues.Find(ActionName) : R.ActionValues.Find(ActionName);
			return V ? *V : FVector::ZeroVector;
		};

		// A tape plays one entry per 1/SampleHz of world time, so the run is
		// resampled at that rate rather than taken one entry per frame (#1657).
		//
		// The replay feeds a frame the entry nearest its time from the step's start, rounding, and the run's last
		// row has to be one of those entries. Counting the entries by flooring the run's length dropped that row
		// whenever it fell past the middle of its grid step, which frames of irregular length make common: the
		// input ended a frame early on replay and a walking character was left one frame of travel short (#2132). The count is taken from the same delay and rounding the
		// replay uses.
		auto ResampleRun = [this, &ValueAt, BaseTime](const FString& ActionName, int32 First, int32 Last, int32 DelayMs, TArray<FVector>& OutValues)
		{
			const int32 Hz = FMath::Max(1, Pending.SampleHz);
			const double T0 = Rows[First].Time;
			const double LastMs = (Rows[Last].Time - BaseTime) * 1000.0 - DelayMs;
			const int32 Count = TapeEntryNearest(LastMs, Hz) + 1;
			int32 Cursor = First;
			for (int32 k = 0; k < Count; ++k)
			{
				const double T = T0 + static_cast<double>(k) / Hz;
				while (Cursor < Last && FMath::Abs(Rows[Cursor + 1].Time - T) <= FMath::Abs(Rows[Cursor].Time - T))
				{
					++Cursor;
				}
				OutValues.Add(ValueAt(Cursor, ActionName));
			}
		};

		// Group rows by action.
		for (const FActionSpec& A : Sampler.GetActions())
		{
			if (A.ValueType == EActionValueType::Boolean)
			{
				// Press / release pairs from the value's edges.
				auto Down = [&ValueAt, &A](int32 RowIdx) { return ValueAt(RowIdx, A.Name).X != 0.0; };
				for (int32 i = 0; i < Rows.Num(); ++i)
				{
					if (!Down(i) || (i > 0 && Down(i - 1))) continue;
					int32 ReleaseIdx = -1;
					for (int32 j = i + 1; j < Rows.Num(); ++j)
					{
						if (!Down(j)) { ReleaseIdx = j; break; }
					}
					double DurMs;
					if (ReleaseIdx >= 0)
					{
						DurMs = (Rows[ReleaseIdx].Time - Rows[i].Time) * 1000.0;
					}
					else
					{
						DurMs = 100.0;
					}
					const double FrameMs = 1000.0 / FMath::Max(1, Pending.SampleHz);
					if (DurMs < FrameMs) DurMs = FrameMs;

					FStep S;
					S.Type = EStepType::Hold;
					S.Action = A.Path;
					S.DelayMs = static_cast<int32>(FMath::RoundToInt((Rows[i].Time - BaseTime) * 1000.0));
					S.ValueX = 1.0;
					S.DurationMs = static_cast<int32>(FMath::RoundToInt(DurMs));
					Out.Steps.Add(S);
				}
			}
			else
			{
				// Axis: extract runs of activity with gap tolerance.
				TArray<int32> ActiveIdx;
				for (int32 i = 0; i < Rows.Num(); ++i)
				{
					if (ValueAt(i, A.Name).Size() > Pending.AxisThreshold) ActiveIdx.Add(i);
				}
				if (ActiveIdx.Num() == 0) continue;

				int32 RunStart = ActiveIdx[0];
				int32 RunEnd = RunStart;
				for (int32 k = 1; k < ActiveIdx.Num(); ++k)
				{
					const int32 Idx = ActiveIdx[k];
					if (Idx - RunEnd > GapTol)
					{
						FStep S;
						S.Type = EStepType::InputTape;
						S.Action = A.Path;
						S.DelayMs = static_cast<int32>(FMath::RoundToInt((Rows[RunStart].Time - BaseTime) * 1000.0));
						ResampleRun(A.Name, RunStart, RunEnd, S.DelayMs, S.TapeValues);
						Out.Steps.Add(S);
						RunStart = Idx;
					}
					RunEnd = Idx;
				}
				// Tail run.
				FStep S;
				S.Type = EStepType::InputTape;
				S.Action = A.Path;
				S.DelayMs = static_cast<int32>(FMath::RoundToInt((Rows[RunStart].Time - BaseTime) * 1000.0));
				ResampleRun(A.Name, RunStart, RunEnd, S.DelayMs, S.TapeValues);
				Out.Steps.Add(S);
			}
		}

		// Mark steps.
		for (const FMarker& M : Markers)
		{
			FStep S;
			S.Type = EStepType::Mark;
			S.DelayMs = static_cast<int32>(FMath::RoundToInt((M.Time - BaseTime) * 1000.0));
			S.Label = M.Label;
			Out.Steps.Add(S);
		}

		// Cursor / UMG pointer events, on the real-time clock from the first row.
		if (UICapture.IsValid() && FirstRowRealTime >= 0.0)
		{
			BuildUIPointerSteps(UICapture->GetSamples(), FirstRowRealTime, Out.Steps);
		}

		// Stable: a press and its release, or a move and the click after it,
		// can land on the same millisecond and must keep their order.
		Out.Steps.StableSort([](const FStep& A, const FStep& B) { return A.DelayMs < B.DelayMs; });
	}

	FRecorderFinishResult FPIEInputRecorder::FinaliseCurrent()
	{
		FRecorderFinishResult R;
		if (State == ERecorderState::Idle)
		{
			R.Error = TEXT("Not recording");
			return R;
		}
		const bool bHadData = Rows.Num() > 0 && Sampler.IsAttached();
		FPSPin.Restore();
		StopUICapture();
		R.Id = CurrentId;
		R.RecordingDir = CurrentDir;

		// Even if zero frames were recorded (PIE ended before pawn appeared),
		// we still tear down state cleanly and report what happened.
		if (!bHadData)
		{
			UE_LOG(LogMCPPIE, Log, TEXT("[PIE-REC] EndPIE without samples (id=%s)"), *CurrentId);
			const bool bTargetFailed = !bTargetResolved && !TargetResolveError.IsEmpty();
			R.bSuccess = !bTargetFailed;
			if (bTargetFailed)
			{
				R.Error = TargetResolveError;
				LastError = R.Error;
			}
			else
			{
				LastError.Reset();
			}
			R.TotalFrames = 0;
			R.DurationSeconds = 0.0;
			if (Pending.bTakeRecord)
			{
				FString TakeMsg;
				const bool bStopped = TakeRecorderBridge::StopFromPanel(TakeMsg);
				R.bTakeRecordAttempted = true;
				R.TakeRecorderStatus = bStopped
					? FString::Printf(TEXT("stopped: %s"), *TakeMsg)
					: FString::Printf(TEXT("skipped: %s"), *TakeMsg);
			}

			if (bEndFrameBound && OnEndFrameHandle.IsValid())
			{
				FCoreDelegates::OnEndFrame.Remove(OnEndFrameHandle);
				OnEndFrameHandle.Reset();
				bEndFrameBound = false;
			}
			State = ERecorderState::Idle;
			CurrentId.Reset();
			CurrentDir.Reset();
			Rows.Reset();
			ActorRows.Reset();
			TrackedActorCache.Reset();
			Markers.Reset();
			TargetWorld.Reset();
			TargetPlayerController.Reset();
			UICapture.Reset();
			FirstRowRealTime = -1.0;
			ResolvedPIEInstance = INDEX_NONE;
			bTargetResolved = false;
			TargetResolveStartSeconds = 0.0;
			TargetResolveError.Reset();
			return R;
		}

		IFileManager::Get().MakeDirectory(*CurrentDir, true);

		const FString CSVPath = CurrentDir / TEXT("recording.csv");
		const FString SeqPath = CurrentDir / TEXT("sequence.json");
		const FString ManPath = CurrentDir / TEXT("manifest.json");

		FString WriteErr;
		const FString FullCSV = CSVHeader + CSVBody;
		if (!SaveCSV(CSVPath, FullCSV, WriteErr))
		{
			R.Error = WriteErr;
			LastError = R.Error;
			State = ERecorderState::Idle;
			return R;
		}

		FSequence Seq;
		BuildSequenceSteps(Seq);
		for (const FStep& Step : Seq.Steps)
		{
			if (Step.Type == EStepType::UIInput) ++R.UIPointerSteps;
		}
		if (!SaveSequence(SeqPath, Seq, WriteErr))
		{
			R.Error = WriteErr;
			LastError = R.Error;
			State = ERecorderState::Idle;
			return R;
		}

		FManifest M;
		M.Id = CurrentId;
		M.StartedAt = StartedAt;
		M.EndedAt = ISOTimestampNow();
		M.DurationSeconds = Rows.Num() >= 2 ? (Rows.Last().Time - Rows[0].Time) : 0.0;
		M.TotalFrames = Rows.Num();
		M.SampleHz = Pending.SampleHz;
		M.PinMaxFPS = Pending.PinFPS;
		M.RngSeed = Pending.RngSeed;
		M.PIEWorld = Sampler.GetPIEWorldPath();
		M.PawnClass = Sampler.GetPawnClassPath();
		M.PIEInstance = ResolvedPIEInstance;
		M.ClientId = Pending.ClientId;
		M.AxisThreshold = Pending.AxisThreshold;
		M.InputValues = TEXT("raw");
		M.TrackedActorIds = Pending.TrackedActorIds;
		M.Actions = Sampler.GetActions();
		M.TrackedValues = Sampler.GetTrackedValues();
		M.Markers = Markers;
		M.Warnings = Sampler.GetWarnings();
		M.CSVFile = TEXT("recording.csv");
		M.SequenceFile = TEXT("sequence.json");

		if (ActorRows.Num() > 0)
		{
			const FString JsonlPath = CurrentDir / TEXT("tracked.jsonl");
			if (!SaveTrackedActorsJSONL(JsonlPath, ActorRows, WriteErr))
			{
				UE_LOG(LogMCPPIE, Warning, TEXT("[PIE-REC] tracked.jsonl write failed: %s"), *WriteErr);
			}
			else
			{
				M.TrackedActorsFile = TEXT("tracked.jsonl");
			}
		}

		if (!SaveManifest(ManPath, M, WriteErr))
		{
			R.Error = WriteErr;
			LastError = R.Error;
			State = ERecorderState::Idle;
			return R;
		}

		R.bSuccess = true;
		LastError.Reset();
		R.ManifestPath = ManPath;
		R.CSVPath = CSVPath;
		R.SequencePath = SeqPath;
		R.TotalFrames = M.TotalFrames;
		R.DurationSeconds = M.DurationSeconds;
		R.Warnings = M.Warnings;

		// Drive Take Recorder Stop in lockstep with the input recorder
		// finalise. Report the outcome so the user knows what happened.
		if (Pending.bTakeRecord)
		{
			FString TakeMsg;
			const bool bStopped = TakeRecorderBridge::StopFromPanel(TakeMsg);
			R.bTakeRecordAttempted = true;
			R.TakeRecorderStatus = bStopped
				? FString::Printf(TEXT("stopped: %s"), *TakeMsg)
				: FString::Printf(TEXT("skipped: %s"), *TakeMsg);
		}
		for (const FActionSpec& A : M.Actions)
		{
			R.DiscoveredActions.Add(FString::Printf(TEXT("%s (%s)"), *A.Name, *ActionValueTypeToString(A.ValueType)));
		}
		R.Markers = M.Markers;

		UE_LOG(LogMCPPIE, Log, TEXT("[PIE-REC] Recorded %d frames (%.2fs) → %s"),
			M.TotalFrames, M.DurationSeconds, *CurrentDir);

		if (bEndFrameBound && OnEndFrameHandle.IsValid())
		{
			FCoreDelegates::OnEndFrame.Remove(OnEndFrameHandle);
			OnEndFrameHandle.Reset();
			bEndFrameBound = false;
		}
		State = ERecorderState::Idle;
		CurrentId.Reset();
		CurrentDir.Reset();
		Rows.Reset();
		ActorRows.Reset();
		TrackedActorCache.Reset();
		Markers.Reset();
		TargetWorld.Reset();
		TargetPlayerController.Reset();
		UICapture.Reset();
		FirstRowRealTime = -1.0;
		ResolvedPIEInstance = INDEX_NONE;
		bTargetResolved = false;
		TargetResolveStartSeconds = 0.0;
		TargetResolveError.Reset();
		return R;
	}

	FRecorderFinishResult FPIEInputRecorder::ForceStop()
	{
		return FinaliseCurrent();
	}

	FRecorderStatus FPIEInputRecorder::GetStatus() const
	{
		FRecorderStatus S;
		S.State = State;
		S.Id = CurrentId;
		S.RecordingDir = CurrentDir;
		S.CurrentFrame = Rows.Num();
		S.ElapsedSeconds = (Rows.Num() >= 2) ? (Rows.Last().Time - Rows[0].Time) : 0.0;
		S.TrackedActionCount = Sampler.GetActions().Num();
		S.LastError = LastError;
		S.Warnings = Sampler.GetWarnings();
		S.PIEInstance = ResolvedPIEInstance;
		S.bCaptureUIPointer = State != ERecorderState::Idle && Pending.bCaptureUIPointer;
		S.UIPointerEvents = UICapture.IsValid() ? UICapture->GetSamples().Num() : 0;
		if (State == ERecorderState::WaitingForPawn)
		{
			S.WaitingFor = !bTargetResolved
				? (TargetResolveError.IsEmpty() ? FString(TEXT("a PIE world with the requested player")) : TargetResolveError)
				: (Sampler.GetAttachBlocker().IsEmpty() ? FString(TEXT("the player's pawn")) : Sampler.GetAttachBlocker());
		}
		if (GEngine)
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if ((Context.WorldType == EWorldType::PIE || Context.WorldType == EWorldType::Game) && Context.World())
				{
					S.bPIEActive = true;
					break;
				}
			}
		}
		return S;
	}

	bool FPIEInputRecorder::Mark(const FString& Label, FRecorderStatus& OutStatus)
	{
		OutStatus = GetStatus();
		if (State != ERecorderState::Recording) return false;
		Sampler.QueueMarker(Label);
		return true;
	}
}
