// editor(profile_gpu) (#2224): what the profilegpu console command measures,
// as structured data instead of log text.
//
// UE 5.9 lets a caller take the GPU profiler's frame directly: the RHI's
// UE::RHI::GPUProfiler::SetProfileCaptureCallback installs a one-shot callback
// that receives the frame's per-pass timings as a JSON array, and
// ProfileNextFrame asks for that frame at the next frame boundary. The
// callback fires on a worker thread two or three frames later, so the answer
// is deferred and a core ticker waits for it while the editor keeps drawing.
// The payload's format and the tree built from it are in
// HandlerGpuProfileTree.h. Earlier engines have neither function and only log
// the profile as text, so they refuse with a way forward.

#include "EditorHandlers.h"
#include "HandlerDeferred.h"
#include "HandlerUtils.h"
#include "Handlers/Editor/HandlerGpuProfileTree.h"

#include "Containers/Ticker.h"
#include "Editor.h"
#include "GPUProfiler.h"
#include "HAL/PlatformTime.h"
#include "RHI.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

TSharedPtr<FJsonValue> FEditorHandlers::ProfileGpu(const TSharedPtr<FJsonObject>& Params)
{
	MCP_CHECK_GAME_THREAD();
	// Every parameter is read before anything can fail (#1057).
	MCPReadParamsAhead(Params, { TEXT("minInclusiveMs"), TEXT("maxDepth"), TEXT("topPasses"), TEXT("timeoutSeconds") });

	MCPGpuProfile::FOptions Options;
	Options.MinInclusiveMs = FMath::Max(0.0, OptionalNumber(Params, TEXT("minInclusiveMs"), 0.05));
	Options.MaxDepth = OptionalInt(Params, TEXT("maxDepth"), -1);
	Options.TopPasses = FMath::Clamp(OptionalInt(Params, TEXT("topPasses"), 20), 0, 200);
	const double TimeoutSeconds = FMath::Clamp(OptionalNumber(Params, TEXT("timeoutSeconds"), 10.0), 1.0, 60.0);

#if UE_MCP_HAS_5_9_API && WITH_PROFILEGPU
	if (GUsingNullRHI)
	{
		return MCPError(TEXT("This editor runs on the null RHI (-nullrhi), which submits no GPU work, so there is no frame to profile. ")
			TEXT("Launch it with a renderer, for example -RenderOffScreen for an editor with no window, and call profile_gpu again."));
	}

	const FMCPDeferredCallPtr Deferred = MCPDeferRequest();
	if (!Deferred)
	{
		return MCPError(TEXT("profile_gpu waits for frames the editor has yet to draw, so it answers only a bridge request, not an in-process call."));
	}

	struct FCapture
	{
		FCriticalSection Lock;
		FString Payload;
		bool bArrived = false;
	};
	const TSharedRef<FCapture, ESPMode::ThreadSafe> Capture = MakeShared<FCapture, ESPMode::ThreadSafe>();
	UE::RHI::GPUProfiler::SetProfileCaptureCallback([Capture](FString&& Payload)
	{
		FScopeLock ScopeLock(&Capture->Lock);
		Capture->Payload = MoveTemp(Payload);
		Capture->bArrived = true;
	});
	UE::RHI::GPUProfiler::ProfileNextFrame();
	const uint64 RequestedFrame = GFrameCounter;

	Deferred->SetCancelNote(TEXT("The wait was stopped. The profiler may still capture the frame it was asked for; nothing reads it."));
	Deferred->OnCancel([](const FString&)
	{
		UE::RHI::GPUProfiler::SetProfileCaptureCallback(nullptr);
	});
	const double Deadline = FPlatformTime::Seconds() + TimeoutSeconds;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[Deferred, Capture, Options, Deadline, TimeoutSeconds, RequestedFrame](float) -> bool
		{
			if (Deferred->IsCancelled()) return false;
			FString Payload;
			bool bArrived = false;
			{
				FScopeLock ScopeLock(&Capture->Lock);
				bArrived = Capture->bArrived;
				if (bArrived) Payload = MoveTemp(Capture->Payload);
			}
			if (!bArrived)
			{
				if (FPlatformTime::Seconds() > Deadline)
				{
					UE::RHI::GPUProfiler::SetProfileCaptureCallback(nullptr);
					Deferred->Complete(MCPError(FString::Printf(
						TEXT("No GPU profile arrived within %.0f s (%llu frames drawn since the request). The profiler captures a frame only when the editor renders one: ")
						TEXT("turn on realtime with editor(set_realtime), or raise timeoutSeconds, and call profile_gpu again."),
						TimeoutSeconds, static_cast<unsigned long long>(GFrameCounter - RequestedFrame))));
					return false;
				}
				// A frame has to be drawn for there to be GPU work in it.
				if (GEditor) GEditor->RedrawAllViewports(false);
				return true;
			}

			FString Error;
			const TSharedPtr<FJsonObject> Built = MCPGpuProfile::Build(Payload, Options, Error);
			if (!Built.IsValid())
			{
				Deferred->Complete(MCPError(Error));
				return false;
			}
			TSharedPtr<FJsonObject> Result = MCPSuccess();
			for (const auto& Field : Built->Values) Result->SetField(Field.Key, Field.Value);
			Result->SetNumberField(TEXT("framesWaited"), static_cast<double>(GFrameCounter - RequestedFrame));
			Result->SetStringField(TEXT("rhi"), GDynamicRHI ? FString(GDynamicRHI->GetName()) : FString());
			Deferred->Complete(MCPResult(Result));
			return false;
		}));
	return MCPDeferredMarker();
#else
	(void)Options;
	(void)TimeoutSeconds;
	return MCPError(TEXT("profile_gpu needs UE 5.9, the first engine whose GPU profiler hands its frame to a caller; earlier engines only write it to the log as text. ")
		TEXT("On this engine run editor(execute_command, command=\"profilegpu\") and read the log, or use editor(get_frame_timing) for whole-frame GPU time."));
#endif
}
