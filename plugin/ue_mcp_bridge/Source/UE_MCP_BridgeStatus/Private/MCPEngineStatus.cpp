#include "MCPEngineStatus.h"
#include "MCPBridgeStateDir.h"

#include "CoreGlobals.h"
#include "Containers/Ticker.h"
#include "HAL/PlatformTime.h"
#include "HAL/PlatformProcess.h"
#include "HAL/RunnableThread.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DateTime.h"
#include "Misc/FeedbackContext.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/SlowTask.h"
#include "Misc/SlowTaskStack.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Runtime/Launch/Resources/Version.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

// The same gate as UE_MCP_Bridge/Public/HandlerEngineVersion.h, repeated
// because this module loads at PostConfigInit and must not depend on the bridge
// module, and the bridge lists this one as a private dependency, so its public
// headers cannot reach in the other direction either. This is the one place
// outside that header allowed to read the engine version macros;
// tests/unit/engine-gates.test.ts holds the two definitions identical.
#ifndef UE_MCP_HAS_5_8_API
#define UE_MCP_HAS_5_8_API ((ENGINE_MAJOR_VERSION > 5) || (ENGINE_MAJOR_VERSION == 5 && ENGINE_MINOR_VERSION >= 8))
#endif

DEFINE_LOG_CATEGORY(LogMCPBridgeStatus);

namespace
{
	constexpr float StatusFlushIntervalSeconds = 0.25f;

	/** A slow task's most specific label: this frame's message, else the scope's. */
	FString SlowTaskLabel(const FSlowTask& Task)
	{
		const FString FrameMessage = Task.FrameMessage.ToString();
		return FrameMessage.IsEmpty() ? Task.DefaultMessage.ToString() : FrameMessage;
	}
}

FMCPEngineStatus& FMCPEngineStatus::Get()
{
	static FMCPEngineStatus Instance;
	return Instance;
}

void FMCPEngineStatus::Install()
{
	if (bInstalled)
	{
		return;
	}
	bInstalled = true;
	InstallSeconds = FPlatformTime::Seconds();
	LastCaptureSeconds = InstallSeconds;

	// Two Core-only capture hooks, which is all that exists this early:
	//
	//  - the core ticker covers ordinary frames;
	//  - on UE 5.8+ the application heartbeat is broadcast by
	//    FFeedbackContext::ProgressReported on every slow-task progress frame,
	//    so an operation that advances its progress bar without ever returning
	//    to the tick loop still refreshes the percentage. Startup is almost
	//    entirely made of those.
	//
	// The bridge module adds Slate's pre-tick and the modal loop tick when it
	// loads at PostEngineInit.
	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda([this](float) -> bool
		{
			// The core ticker only runs once the engine loop is up, which is
			// exactly the point where a stall figure starts meaning something.
			{
				FScopeLock Lock(&Mutex);
				bGameThreadTicking = true;
			}
			CaptureNow();
			return true;
		}), 0.0f);

#if UE_MCP_HAS_5_8_API
	HeartbeatHandle = FCoreDelegates::ApplicationHeartbeat.AddLambda([this]()
	{
		CaptureNow();
	});
#else
	// Before 5.8 there is no application heartbeat at all:
	// FFeedbackContext::ProgressReported is an empty virtual and Core carries
	// no other per-progress broadcast. Slow-task progress is still captured,
	// one link further down the same chain: the editor's progress path ticks
	// Slate on every report (FFeedbackContextEditor::ProgressReported calls
	// TickSlate, which calls FSlateApplication::Tick), and the bridge module
	// hooks FSlateApplication::OnPreTick when it loads at PostEngineInit.
	//
	// What is genuinely lost on those versions is progress refresh during the
	// splash-only phase, before Slate can display windows: there the editor
	// updates the splash text and returns without ticking Slate. Slow-task
	// scopes opening and closing, and modules finishing loading, still refresh
	// the snapshot throughout, so the phase and stall figures stay honest.
	// Say this out loud once, because a missing hook and a working hook that
	// never fires look identical in the log otherwise.
	UE_LOG(LogMCPBridgeStatus, Log,
		TEXT("[UE-MCP] UE %d.%d has no FCoreDelegates::ApplicationHeartbeat (5.8+ only). Slow-task progress is captured from the Slate pre-tick once the bridge module loads; it does not refresh during the splash phase."),
		ENGINE_MAJOR_VERSION, ENGINE_MINOR_VERSION);
#endif

	// Neither of the above fires during PreInit: there is no tick loop yet, and
	// the heartbeat rides on slow-task progress reporting that startup does not
	// always route through. These two do fire, and they are what makes the
	// window between PostConfigInit and the first frame legible:
	//
	//  - every module that finishes loading (hundreds of them, and the bulk of
	//    a cold start), which also proves the process is still moving;
	//  - every slow task scope opening or closing, which is where the names
	//    come from ("Loading Map", "Compiling Shaders").
	ModulesChangedHandle = FModuleManager::Get().OnModulesChanged().AddLambda(
		[this](FName, EModuleChangeReason Reason)
		{
			if (Reason == EModuleChangeReason::ModuleLoaded)
			{
				++ModulesLoaded;
			}
			CaptureNow();
		});

	RebindFeedbackContextIfNeeded();

	// #990: nothing polls a commandlet's engine state, and 32 of them writing
	// one document four times a second was a build-breaking error storm. Do not
	// even start the thread there.
	if (!ShouldPublishStatus())
	{
		UE_LOG(LogMCPBridgeStatus, Log,
			TEXT("[UE-MCP] Engine status snapshot installed without a writer thread: this process is a commandlet, and nothing polls a commandlet's engine state."));
		return;
	}

	// Per-process status files from editors that crashed. Swept once, here, by
	// the next process that can prove them stale, so a machine that crashes
	// repeatedly does not accumulate a directory of them.
	RemoveStaleInstanceStatusFiles();

	bStopWriter = false;
	WriterThread = FRunnableThread::Create(this, TEXT("MCPEngineStatusWriter"), 0, TPri_BelowNormal);

	UE_LOG(LogMCPBridgeStatus, Log, TEXT("[UE-MCP] Engine status snapshot installed -> %s"), *InstanceStatusFilePath());
}

void FMCPEngineStatus::Shutdown()
{
	if (!bInstalled)
	{
		return;
	}
	bInstalled = false;

	bStopWriter = true;
	if (WriterThread)
	{
		WriterThread->Kill(true);
		delete WriterThread;
		WriterThread = nullptr;
	}

	if (TickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
		TickerHandle.Reset();
	}

#if UE_MCP_HAS_5_8_API
	if (HeartbeatHandle.IsValid())
	{
		FCoreDelegates::ApplicationHeartbeat.Remove(HeartbeatHandle);
		HeartbeatHandle.Reset();
	}
#endif

	if (ModulesChangedHandle.IsValid())
	{
		FModuleManager::Get().OnModulesChanged().Remove(ModulesChangedHandle);
		ModulesChangedHandle.Reset();
	}

	// Only the current GWarn is known to be alive. A binding on any other
	// context is dropped without touching it; its handlers check bInstalled.
	for (const FContextBinding& Binding : Bindings)
	{
		if (Binding.Context && Binding.Context == GWarn)
		{
			Binding.Context->OnStartSlowTask().Remove(Binding.SlowTaskStartHandle);
			Binding.Context->OnFinalizeSlowTask().Remove(Binding.SlowTaskFinalizeHandle);
		}
	}
	Bindings.Empty();

	ModalProvider = nullptr;
	CompileProvider = nullptr;

	// Leave no stale file behind: a status from a dead editor claiming a 40%
	// slow task is worse than no file at all. This process's own file always
	// goes; the shared one only if this process is the last thing that wrote
	// it, so an editor shutting down does not blind a client watching another
	// editor of the same project (#990).
	IFileManager::Get().Delete(*InstanceStatusFilePath(), false, false, true);
	if (SharedStatusBelongsToThisProcess())
	{
		IFileManager::Get().Delete(*StatusFilePath(), false, false, true);
	}
}

bool FMCPEngineStatus::SharedStatusBelongsToThisProcess()
{
	FString Raw;
	if (!FFileHelper::LoadFileToString(Raw, *StatusFilePath()))
	{
		return false;
	}
	TSharedPtr<FJsonObject> Parsed;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
	if (!FJsonSerializer::Deserialize(Reader, Parsed) || !Parsed.IsValid())
	{
		// Unreadable, so nothing can be shown to own it. Leaving it costs one
		// stale file; removing it could take a live editor's snapshot away.
		return false;
	}
	double Pid = 0.0;
	return Parsed->TryGetNumberField(TEXT("pid"), Pid)
		&& (uint32)Pid == FPlatformProcess::GetCurrentProcessId();
}

void FMCPEngineStatus::RebindFeedbackContextIfNeeded()
{
	// GWarn is swapped during startup and, briefly, by code that installs its
	// own context. Each context is bound once and never touched again unless it
	// is GWarn at that moment, so a temporary one going away is harmless (#1268).
	if (!GWarn)
	{
		return;
	}
	for (const FContextBinding& Binding : Bindings)
	{
		if (Binding.Context == GWarn)
		{
			return;
		}
	}

	// Bounded: a dropped entry's handlers stay on its context and are harmless.
	constexpr int32 MaxBindings = 16;
	if (Bindings.Num() >= MaxBindings)
	{
		Bindings.RemoveAt(0);
	}

	FContextBinding Binding;
	Binding.Context = GWarn;
	Binding.SlowTaskStartHandle = GWarn->OnStartSlowTask().AddLambda([this](const FText&)
	{
		CaptureNow();
	});
	Binding.SlowTaskFinalizeHandle = GWarn->OnFinalizeSlowTask().AddLambda([this](const FText&, double)
	{
		CaptureNow();
	});
	Bindings.Add(Binding);
}

void FMCPEngineStatus::SetPhase(const FString& InPhase)
{
	FScopeLock Lock(&Mutex);
	Phase = InPhase;
}

void FMCPEngineStatus::SetModalProvider(FModalProvider Provider)
{
	ModalProvider = MoveTemp(Provider);
}

void FMCPEngineStatus::SetModalFormProvider(FModalFormProvider Provider)
{
	ModalFormProvider = MoveTemp(Provider);
}

void FMCPEngineStatus::SetCompileProvider(FCompileProvider Provider)
{
	CompileProvider = MoveTemp(Provider);
}

void FMCPEngineStatus::NoteHandlerBegin(const FString& Method)
{
	FScopeLock Lock(&Mutex);
	HandlerMethod = Method;
	HandlerStartSeconds = FPlatformTime::Seconds();
}

void FMCPEngineStatus::NoteHandlerEnd(const FString& Method)
{
	FScopeLock Lock(&Mutex);
	// Requests are dispatched one at a time per connection, but a second
	// connection can overlap; only clear the entry that is actually ours.
	if (HandlerMethod == Method)
	{
		HandlerMethod.Empty();
		HandlerStartSeconds = 0.0;
	}
}

void FMCPEngineStatus::NoteBatchProgress(int32 CompletedCalls, int32 RequestedCalls, const FString& CurrentMethod)
{
	FScopeLock Lock(&Mutex);
	if (BatchRequestedCalls == 0)
	{
		BatchStartSeconds = FPlatformTime::Seconds();
	}
	BatchCompletedCalls = CompletedCalls;
	BatchRequestedCalls = RequestedCalls;
	BatchCurrentMethod = CurrentMethod;
}

void FMCPEngineStatus::ClearBatchProgress()
{
	FScopeLock Lock(&Mutex);
	BatchCompletedCalls = 0;
	BatchRequestedCalls = 0;
	BatchCurrentMethod.Empty();
	BatchStartSeconds = 0.0;
}

void FMCPEngineStatus::CaptureNow()
{
	if (!IsInGameThread() || !bInstalled)
	{
		return;
	}

	// A commandlet publishes nothing (ShouldPublishStatus), and it is where
	// code swaps GWarn for a stack-local context, so nothing is captured or
	// bound there (#1268).
	if (IsRunningCommandlet())
	{
		return;
	}

	RebindFeedbackContextIfNeeded();

	// Read everything first, then take the lock once. The modal provider walks
	// the Slate widget tree, which must not happen under a lock the socket
	// thread is waiting on.
	FString LocalSlowName;
	float LocalSlowFraction = 0.0f;
	TArray<FSlowTaskEntry> LocalStack;
	bool bLocalSlowActive = false;

	if (GWarn)
	{
		// The scope stack is what the editor's own progress dialog renders, so
		// this is literally the percentage the user is looking at.
		const FSlowTaskStack& Stack = GWarn->GetScopeStack();
		for (int32 Index = 0; Index < Stack.Num(); ++Index)
		{
			const FSlowTask* Task = Stack[Index];
			if (!Task)
			{
				continue;
			}
			FSlowTaskEntry Entry;
			Entry.Name = SlowTaskLabel(*Task);
			Entry.Fraction = Stack.GetProgressFraction(Index);
			LocalStack.Add(MoveTemp(Entry));
		}
		if (LocalStack.Num() > 0)
		{
			bLocalSlowActive = true;
			LocalSlowFraction = LocalStack[0].Fraction;
			// Report the innermost scope that actually has a label: outer
			// scopes are often unnamed wrappers.
			for (int32 Index = LocalStack.Num() - 1; Index >= 0; --Index)
			{
				if (!LocalStack[Index].Name.IsEmpty())
				{
					LocalSlowName = LocalStack[Index].Name;
					break;
				}
			}
		}
	}

	FString LocalModalTitle;
	FString LocalModalMessage;
	TArray<FString> LocalModalButtons;
	bool bLocalModalBlocks = false;
	const bool bDescribedModal = ModalProvider
		? ModalProvider(LocalModalTitle, LocalModalMessage, LocalModalButtons, bLocalModalBlocks)
		: false;

	// The editor's own slow-task progress window is an active modal window: it
	// carries the progress text ("Compiling Shaders (9)") but no title and no
	// buttons. Reporting it as a dialog would tell callers a human answer is
	// needed when none is, so require a title or a button - the two things
	// every prompt has and no progress window does. The progress text is
	// already reported, accurately, as a slow task.
	const bool bLocalModal = bDescribedModal
		&& (!LocalModalTitle.IsEmpty() || LocalModalButtons.Num() > 0);

	// The dialog's input (its rows and their ticks, its checkboxes and fields),
	// so a reader of the snapshot can draw the whole question, not only its
	// buttons. Asked only while a dialog is up, and at most four times a
	// second: this runs every Slate frame, and the snapshot is written no more
	// often than that.
	TSharedPtr<FJsonObject> LocalModalForm;
	if (bLocalModal && ModalFormProvider)
	{
		const double FormNow = FPlatformTime::Seconds();
		if (!CachedModalForm.IsValid() || FormNow - CachedModalFormSeconds >= 0.25)
		{
			CachedModalForm = ModalFormProvider();
			CachedModalFormSeconds = FormNow;
		}
		LocalModalForm = CachedModalForm;
	}
	else
	{
		CachedModalForm.Reset();
	}

	// A details-view dialog yields kilobytes of widget text. The snapshot is
	// rewritten to disk four times a second, so keep it to the part that
	// identifies the prompt; list_dialogs still returns the whole thing.
	constexpr int32 MaxModalMessageChars = 1500;
	if (LocalModalMessage.Len() > MaxModalMessageChars)
	{
		LocalModalMessage = LocalModalMessage.Left(MaxModalMessageChars) + TEXT("... (truncated; call list_dialogs for the full text)");
	}

	int32 LocalShaderJobs = 0;
	int32 LocalAssetCompiles = 0;
	if (CompileProvider)
	{
		CompileProvider(LocalShaderJobs, LocalAssetCompiles);
	}

	const double Now = FPlatformTime::Seconds();

	{
		FScopeLock Lock(&Mutex);
		LastCaptureSeconds = Now;
		bSlowTaskActive = bLocalSlowActive;
		SlowTaskName = MoveTemp(LocalSlowName);
		SlowTaskFraction = LocalSlowFraction;
		SlowTaskStack = MoveTemp(LocalStack);
		bModalActive = bLocalModal;
		bModalBlocksGameThread = bLocalModal && bLocalModalBlocks;
		ModalTitle = MoveTemp(LocalModalTitle);
		ModalMessage = MoveTemp(LocalModalMessage);
		ModalButtons = MoveTemp(LocalModalButtons);
		ModalForm = MoveTemp(LocalModalForm);
		RemainingShaderJobs = LocalShaderJobs;
		RemainingAssetCompiles = LocalAssetCompiles;
	}
}

bool FMCPEngineStatus::GetActiveModal(FString& OutTitle, FString& OutMessage, TArray<FString>& OutButtons, bool* OutBlocksGameThread) const
{
	FScopeLock Lock(&Mutex);
	if (OutBlocksGameThread)
	{
		*OutBlocksGameThread = false;
	}
	if (!bModalActive)
	{
		return false;
	}
	OutTitle = ModalTitle;
	OutMessage = ModalMessage;
	OutButtons = ModalButtons;
	if (OutBlocksGameThread)
	{
		*OutBlocksGameThread = bModalBlocksGameThread;
	}
	return true;
}

TSharedPtr<FJsonObject> FMCPEngineStatus::Snapshot() const
{
	TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
	const double Now = FPlatformTime::Seconds();

	FScopeLock Lock(&Mutex);

	Out->SetStringField(TEXT("phase"), Phase);
	// #990: which process this describes. One project directory can hold the
	// status of several, and a document that does not name its subject cannot
	// be told apart from one that does.
	Out->SetNumberField(TEXT("pid"), (double)FPlatformProcess::GetCurrentProcessId());
	Out->SetNumberField(TEXT("uptimeSeconds"), Now - InstallSeconds);
	Out->SetNumberField(TEXT("modulesLoaded"), ModulesLoaded);

	// The single most useful number here: how long the game thread has gone
	// without reaching any of the capture hooks. Everything below is as old as
	// this value says it is.
	//
	// It is meaningless before the engine loop exists, though, and reporting
	// "stalled for 40 seconds" during a normal cold start is a false alarm, so
	// say plainly that the game thread is not ticking yet instead.
	Out->SetBoolField(TEXT("gameThreadTicking"), bGameThreadTicking);
	if (bGameThreadTicking)
	{
		Out->SetNumberField(TEXT("gameThreadStalledSeconds"), Now - LastCaptureSeconds);
	}
	else
	{
		Out->SetField(TEXT("gameThreadStalledSeconds"), MakeShared<FJsonValueNull>());
	}

	if (bSlowTaskActive)
	{
		TSharedPtr<FJsonObject> SlowTask = MakeShared<FJsonObject>();
		SlowTask->SetStringField(TEXT("name"), SlowTaskName);
		SlowTask->SetNumberField(TEXT("fraction"), SlowTaskFraction);

		TArray<TSharedPtr<FJsonValue>> StackJson;
		for (const FSlowTaskEntry& Entry : SlowTaskStack)
		{
			TSharedPtr<FJsonObject> EntryJson = MakeShared<FJsonObject>();
			EntryJson->SetStringField(TEXT("name"), Entry.Name);
			EntryJson->SetNumberField(TEXT("fraction"), Entry.Fraction);
			StackJson.Add(MakeShared<FJsonValueObject>(EntryJson));
		}
		SlowTask->SetArrayField(TEXT("stack"), StackJson);
		Out->SetObjectField(TEXT("slowTask"), SlowTask);
	}
	else
	{
		Out->SetField(TEXT("slowTask"), MakeShared<FJsonValueNull>());
	}

	if (bModalActive)
	{
		TSharedPtr<FJsonObject> Modal = MakeShared<FJsonObject>();
		Modal->SetStringField(TEXT("title"), ModalTitle);
		Modal->SetStringField(TEXT("message"), ModalMessage);
		TArray<TSharedPtr<FJsonValue>> ButtonsJson;
		for (const FString& Button : ModalButtons)
		{
			ButtonsJson.Add(MakeShared<FJsonValueString>(Button));
		}
		Modal->SetArrayField(TEXT("buttons"), ButtonsJson);
		if (ModalForm.IsValid())
		{
			Modal->SetObjectField(TEXT("form"), ModalForm);
		}
		// Whether the engine is parked behind this window, or merely showing
		// it. A reader that treats the second as the first refuses work that
		// would have succeeded, which is what #1118 reported.
		Modal->SetBoolField(TEXT("blocksGameThread"), bModalBlocksGameThread);
		Out->SetObjectField(TEXT("modal"), Modal);
	}
	else
	{
		Out->SetField(TEXT("modal"), MakeShared<FJsonValueNull>());
	}

	TSharedPtr<FJsonObject> Compiling = MakeShared<FJsonObject>();
	Compiling->SetNumberField(TEXT("shaders"), RemainingShaderJobs);
	Compiling->SetNumberField(TEXT("assets"), RemainingAssetCompiles);
	Out->SetObjectField(TEXT("compiling"), Compiling);

	if (!HandlerMethod.IsEmpty())
	{
		TSharedPtr<FJsonObject> Handler = MakeShared<FJsonObject>();
		Handler->SetStringField(TEXT("method"), HandlerMethod);
		Handler->SetNumberField(TEXT("elapsedSeconds"), Now - HandlerStartSeconds);
		Out->SetObjectField(TEXT("handler"), Handler);
	}
	else
	{
		Out->SetField(TEXT("handler"), MakeShared<FJsonValueNull>());
	}

	// Present only while execute_batch is running, which is when a caller that
	// stopped waiting needs it. completedCalls is also the index of the call
	// under way, so currentIndex spells that out rather than leaving it implied.
	if (BatchRequestedCalls > 0)
	{
		TSharedPtr<FJsonObject> Batch = MakeShared<FJsonObject>();
		Batch->SetNumberField(TEXT("completedCalls"), BatchCompletedCalls);
		Batch->SetNumberField(TEXT("requestedCalls"), BatchRequestedCalls);
		Batch->SetNumberField(TEXT("currentIndex"), BatchCompletedCalls);
		Batch->SetStringField(TEXT("currentMethod"), BatchCurrentMethod);
		Batch->SetNumberField(TEXT("elapsedSeconds"), Now - BatchStartSeconds);
		Out->SetObjectField(TEXT("batch"), Batch);
	}

	return Out;
}

FString FMCPEngineStatus::StatusDir()
{
	return UEMCP::BridgeStateDir();
}

FString FMCPEngineStatus::StatusFilePath()
{
	return FPaths::Combine(StatusDir(), TEXT("status.json"));
}

FString FMCPEngineStatus::InstanceStatusFilePath()
{
	return FPaths::Combine(StatusDir(),
		FString::Printf(TEXT("status.%u.json"), FPlatformProcess::GetCurrentProcessId()));
}

bool FMCPEngineStatus::ShouldPublishStatus()
{
	// #990: a commandlet publishes nothing. A distributed HLOD build runs 32
	// WorldPartitionBuilderCommandlet slots, each its own UnrealEditor-Cmd.exe
	// with this plugin loaded, and all 32 wrote the same status.json from their
	// own writer threads four times a second. One run produced 3,743
	// Error-severity log lines, up to 147 in a single slot, and every slot then
	// finished with "Failure - 112 error(s)" even where the HLOD work had
	// succeeded, which breaks exit-status and error-count success detection for
	// CI. One commandlet died in a retry storm. Nothing polls a commandlet's
	// engine state in the first place: this exists so an agent can see what an
	// INTERACTIVE editor is doing while its game thread is blocked.
	//
	// Asked per flush rather than once at Install, because the commandlet flag
	// is set during engine startup and Install runs at PostConfigInit.
	return !IsRunningCommandlet();
}

bool FMCPEngineStatus::PublishAtomically(const FString& FinalPath, const FString& Contents)
{
	// Each publication owns its sibling temporary file, including concurrent calls in one process (#990).
	// Windows contention retries are bounded to about 50 ms. A longer non-sharing read skips
	// this snapshot, preserving the previous one until the next publication.
	const FString TempPath = FString::Printf(TEXT("%s.%u.%s.tmp"), *FinalPath,
		FPlatformProcess::GetCurrentProcessId(), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	if (!FFileHelper::SaveStringToFile(Contents, *TempPath))
	{
		IFileManager::Get().Delete(*TempPath, false, false, true);
		return false;
	}
	// Avoid IFileManager::Move: it logs failed renames at Error while readers poll the file.
#if PLATFORM_WINDOWS
	// Generic Move deletes the destination first, then MoveFileW fails if another writer recreates it.
	// Replace in one operation instead; a sharing violation leaves the previous snapshot intact.
	const auto NativePath = [](const FString& Path)
	{
		FString Full = FPaths::ConvertRelativePathToFull(Path);
		const bool bUNC = Full.StartsWith(TEXT("//"));
		FPaths::RemoveDuplicateSlashes(Full);
		if (bUNC) Full.InsertAt(0, TEXT('/'));
		Full.ReplaceInline(TEXT("/"), TEXT("\\"));
		if (Full.StartsWith(TEXT("\\\\?\\"))) return Full;
		return Full.StartsWith(TEXT("\\\\")) ? TEXT("\\\\?\\UNC\\") + Full.Mid(2) : TEXT("\\\\?\\") + Full;
	};
	const FString NativeTempPath = NativePath(TempPath);
	const FString NativeFinalPath = NativePath(FinalPath);
	bool bPublished = false;
	for (int32 Attempt = 0; Attempt < 10; ++Attempt)
	{
		bPublished = !!::MoveFileExW(*NativeTempPath, *NativeFinalPath, MOVEFILE_REPLACE_EXISTING);
		if (bPublished) break;
		const DWORD Error = ::GetLastError();
		// Readers and simultaneous replacements can briefly hold the destination. Retry only that contention.
		if ((Error != ERROR_SHARING_VIOLATION && Error != ERROR_ACCESS_DENIED) || Attempt == 9) break;
		FPlatformProcess::Sleep(0.005f);
	}
#else
	// Unix/Apple's physical move uses rename(), which already replaces an existing destination.
	const bool bPublished = IPlatformFile::GetPlatformPhysical().MoveFile(*FinalPath, *TempPath);
#endif
	if (!bPublished)
	{
		IFileManager::Get().Delete(*TempPath, /*RequireExists*/ false, /*EvenReadOnly*/ false, /*Quiet*/ true);
		return false;
	}
	return true;
}

void FMCPEngineStatus::RemoveStaleInstanceStatusFiles()
{
	const FString Dir = StatusDir();
	TArray<FString> FileNames;
	IFileManager::Get().FindFiles(FileNames, *FPaths::Combine(Dir, TEXT("status.*.json")), /*Files*/ true, /*Directories*/ false);

	const uint32 OwnPid = FPlatformProcess::GetCurrentProcessId();
	for (const FString& FileName : FileNames)
	{
		// "status.<pid>.json" - the middle token is the pid, and anything that
		// is not a number is not a file this writes.
		FString Middle = FileName;
		Middle.RemoveFromStart(TEXT("status."));
		Middle.RemoveFromEnd(TEXT(".json"));
		if (Middle.IsEmpty() || !Middle.IsNumeric())
		{
			continue;
		}

		const uint32 Pid = (uint32)FCString::Strtoui64(*Middle, nullptr, 10);
		if (Pid == 0 || Pid == OwnPid || FPlatformProcess::IsApplicationRunning(Pid))
		{
			continue;
		}

		const FString FilePath = FPaths::Combine(Dir, FileName);
		if (IFileManager::Get().Delete(*FilePath, /*RequireExists*/ false, /*EvenReadOnly*/ false, /*Quiet*/ true))
		{
			UE_LOG(LogMCPBridgeStatus, Log,
				TEXT("[UE-MCP] Removed the stale engine status file for pid %u: that process is gone."), Pid);
		}
	}
}

void FMCPEngineStatus::FlushToDisk()
{
	if (!ShouldPublishStatus())
	{
		return;
	}

	TSharedPtr<FJsonObject> Json = Snapshot();
	Json->SetStringField(TEXT("writtenAt"), FDateTime::UtcNow().ToIso8601());

	FString Serialised;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Serialised);
	FJsonSerializer::Serialize(Json.ToSharedRef(), Writer);

	// The per-process file first: it is the one nobody else can overwrite, and
	// it is what a reader that understands several editors of one project uses.
	PublishAtomically(InstanceStatusFilePath(), Serialised);

	// And the shared path, so a client older than this change still finds a
	// snapshot where it has always looked. Two editors of one project take
	// turns here; the per-process files above are where each one's own truth
	// stays intact.
	PublishAtomically(StatusFilePath(), Serialised);
}

uint32 FMCPEngineStatus::Run()
{
	// Deliberately its own thread: the whole point is to keep publishing while
	// the game thread is inside a dialog, a slow task, or a hang.
	while (!bStopWriter)
	{
		FlushToDisk();
		FPlatformProcess::Sleep(StatusFlushIntervalSeconds);
	}
	return 0;
}

void FMCPEngineStatus::Stop()
{
	bStopWriter = true;
}
