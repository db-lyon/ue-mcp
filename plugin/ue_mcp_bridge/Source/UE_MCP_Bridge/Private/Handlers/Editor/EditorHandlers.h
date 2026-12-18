#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonValue.h"
#include "Dom/JsonObject.h"
#include "Misc/OutputDevice.h"
#include "HAL/CriticalSection.h"

// Ring-buffer output device that captures log lines for get_output_log / search_log (#82)
class FMCPLogCapture : public FOutputDevice
{
public:
	static FMCPLogCapture& Get()
	{
		static FMCPLogCapture Instance;
		return Instance;
	}

	void Install()
	{
		if (!bInstalled)
		{
			GLog->AddOutputDevice(this);
			bInstalled = true;
		}
	}

	void Uninstall()
	{
		if (bInstalled)
		{
			GLog->RemoveOutputDevice(this);
			bInstalled = false;
		}
	}

	virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const class FName& Category) override
	{
		FScopeLock Lock(&CritSection);
		FMCPLogLine Entry;
		// The absolute write index is the line's identity in the log stream:
		// unique, monotonic, and unchanged by later lines arriving. Cursor
		// paging over the buffer anchors on it, and a line that has scrolled
		// out of the ring is then reported as gone rather than guessed at.
		Entry.Sequence = (int32)WriteIndex;
		Entry.Message = V;
		Entry.Category = Category.ToString();
		switch (Verbosity)
		{
		case ELogVerbosity::Fatal:   Entry.Verbosity = TEXT("Fatal"); break;
		case ELogVerbosity::Error:   Entry.Verbosity = TEXT("Error"); break;
		case ELogVerbosity::Warning: Entry.Verbosity = TEXT("Warning"); break;
		case ELogVerbosity::Display: Entry.Verbosity = TEXT("Display"); break;
		default:                     Entry.Verbosity = TEXT("Log"); break;
		}
		Lines[WriteIndex % MaxLines] = MoveTemp(Entry);
		WriteIndex++;
	}

	struct FMCPLogLine
	{
		FString Message;
		FString Category;
		FString Verbosity;
		/** Absolute position in the log stream, counted from editor start. */
		int32 Sequence = 0;
	};

	TArray<FMCPLogLine> GetRecentLines(int32 Count) const
	{
		FScopeLock Lock(&CritSection);
		TArray<FMCPLogLine> Result;
		int32 Available = FMath::Min((int32)WriteIndex, MaxLines);
		int32 Num = FMath::Min(Count, Available);
		int32 StartIdx = (int32)WriteIndex - Num;
		if (StartIdx < 0) StartIdx = 0;
		for (int32 i = StartIdx; i < (int32)WriteIndex; i++)
		{
			Result.Add(Lines[i % MaxLines]);
		}
		return Result;
	}

	TArray<FMCPLogLine> Search(const FString& Query, int32 MaxResults) const
	{
		FScopeLock Lock(&CritSection);
		TArray<FMCPLogLine> Result;
		int32 Available = FMath::Min((int32)WriteIndex, MaxLines);
		int32 StartIdx = (int32)WriteIndex - Available;
		for (int32 i = StartIdx; i < (int32)WriteIndex && Result.Num() < MaxResults; i++)
		{
			const FMCPLogLine& Line = Lines[i % MaxLines];
			if (Line.Message.Contains(Query, ESearchCase::IgnoreCase) ||
				Line.Category.Contains(Query, ESearchCase::IgnoreCase))
			{
				Result.Add(Line);
			}
		}
		return Result;
	}

private:
	FMCPLogCapture() : WriteIndex(0), bInstalled(false) { Lines.SetNum(MaxLines); }
	~FMCPLogCapture() { Uninstall(); }

	static constexpr int32 MaxLines = 4096;
	TArray<FMCPLogLine> Lines;
	TAtomic<int32> WriteIndex;
	mutable FCriticalSection CritSection;
	bool bInstalled;
};

class FEditorHandlers
{
public:
	// Register all editor handlers
	static void RegisterHandlers(class FMCPHandlerRegistry& Registry);
	// Release preview worlds and tick callbacks before the module unloads.
	static void ShutdownMeshStudioRenders();
	// Write one config property of a config class default object to its ini and
	// read it back from the file (#1566). False when Object is not a config class
	// default or the property is not a config property; Result is untouched then.
	static bool PersistConfigProperty(UObject* Object, const FString& PropertyPath, const TSharedPtr<FJsonObject>& Result);

private:
	// Handler implementations
	static TSharedPtr<FJsonValue> ExecuteCommand(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ExecutePython(const TSharedPtr<FJsonObject>& Params);
	// #142: run a Python file with __file__/__name__ context populated
	static TSharedPtr<FJsonValue> RunPythonFile(const TSharedPtr<FJsonObject>& Params);
	// #719: purge cached embedded-Python modules by prefix (tool-dev iteration)
	static TSharedPtr<FJsonValue> PurgePythonModules(const TSharedPtr<FJsonObject>& Params);
	// #718: close the currently open Level Sequence editor
	static TSharedPtr<FJsonValue> CloseSequence(const TSharedPtr<FJsonObject>& Params);
	// #727: open a registered editor tab / the Project Settings viewer
	static TSharedPtr<FJsonValue> OpenTab(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> OpenSettings(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ShowNotification(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetProperty(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetProperty(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> DescribeObject(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetConfig(const TSharedPtr<FJsonObject>& Params);
	// Maps & Modes project settings, typed, in EditorHandlers_ProjectSettings.cpp (#1566).
	static TSharedPtr<FJsonValue> GetMapsSettings(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetMapsSettings(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetViewportInfo(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> HitTestViewportPixel(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetRuntimeValues(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetEditorPerformanceStats(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetOutputLog(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SearchLog(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetMessageLog(const TSharedPtr<FJsonObject>& Params);
	// #1828: Map Check runs and messages. EditorHandlers_MapCheck.cpp.
	static void RegisterMapCheckHandlers(class FMCPHandlerRegistry& Registry);
	static TSharedPtr<FJsonValue> RunMapCheck(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> LogMapCheckMessage(const TSharedPtr<FJsonObject>& Params);
	// #1828: Python additional search paths. EditorHandlers_PythonPaths.cpp.
	static void RegisterPythonPathHandlers(class FMCPHandlerRegistry& Registry);
	static TSharedPtr<FJsonValue> AddPythonPath(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RemovePythonPath(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ListPythonPaths(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetBuildStatus(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieControl(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieStartIgnoringBlueprintErrors(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> CaptureScreenshot(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetViewportCamera(const TSharedPtr<FJsonObject>& Params);
	// The actor a level viewport is piloting or cinematically locked to, or
	// nullptr. A locked view snaps back to that actor on the next tick (#1361).
	static TSharedPtr<FJsonObject> DescribeViewportCameraLock(class FLevelEditorViewportClient* ViewportClient);
	static TSharedPtr<FJsonValue> Undo(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> Redo(const TSharedPtr<FJsonObject>& Params);

	// Viewport control, in EditorHandlers_ViewportControl.cpp. FEditorViewportClient
	// fields are not UPROPERTYs, so set_property cannot reach them. This is what
	// makes a screenshot comparable between runs.
	static TSharedPtr<FJsonValue> GetViewportState(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetViewMode(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetBufferVisualization(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetViewportExposure(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetViewportView(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetGameView(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RedrawViewport(const TSharedPtr<FJsonObject>& Params);

	// General-purpose transaction and undo-stack control. The existing undo/redo
	// are bare calls returning a bool; material's begin/end pair has no cancel,
	// so an aborted flow could only ever commit.
	static TSharedPtr<FJsonValue> BeginEditorTransaction(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> EndEditorTransaction(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> CancelEditorTransaction(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetUndoState(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> UndoRedoSteps(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetTransactionHistory(const TSharedPtr<FJsonObject>& Params);

	// Insights trace control, frame timing and standalone profiling runs, in
	// EditorHandlers_Profiling.cpp. None of this is a property write:
	// FTraceAuxiliary and UE::Trace are static C++ APIs with no UObject in
	// front of them, the frame timers are engine globals, and a child process
	// is not reflected state at all. The one thing that IS a property write -
	// the unfocused-editor CPU throttle - is deliberately left to
	// editor(set_property) and only REPORTED here, by get_frame_timing.
	static TSharedPtr<FJsonValue> StartInsightsTrace(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> StopInsightsTrace(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PauseInsightsTrace(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetInsightsTraceStatus(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ListTraceChannels(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetTraceChannels(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> BeginProfileRegion(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> EndProfileRegion(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> AddTraceBookmark(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetFrameTiming(const TSharedPtr<FJsonObject>& Params);
	// One frame's GPU passes as a tree, in EditorHandlers_GpuProfile.cpp (#2224).
	static TSharedPtr<FJsonValue> ProfileGpu(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetShaderCompileStatus(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> TriggerHitch(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> LaunchStandaloneGame(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetStandaloneStatus(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> StopStandaloneGame(const TSharedPtr<FJsonObject>& Params);
	// Reading a recorded .utrace back through TraceServices, in
	// EditorHandlers_TraceAnalysis.cpp.
	static TSharedPtr<FJsonValue> AnalyzeInsightsTrace(const TSharedPtr<FJsonObject>& Params);
	// The CSV profiler with a named capture, in EditorHandlers_CsvProfile.cpp.
	static TSharedPtr<FJsonValue> StartCsvProfile(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> StopCsvProfile(const TSharedPtr<FJsonObject>& Params);

	static TSharedPtr<FJsonValue> ReloadHandlers(const TSharedPtr<FJsonObject>& Params);
	// #378: flush dirty packages and report per-package success/failure
	static TSharedPtr<FJsonValue> SaveDirty(const TSharedPtr<FJsonObject>& Params);
	// #340: enumerate currently-dirty content/map packages
	static TSharedPtr<FJsonValue> ListDirtyPackages(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetWorldState(const TSharedPtr<FJsonObject>& Params);
	// Gracefully close the editor after dirty-package and PIE safety checks.
	static TSharedPtr<FJsonValue> RequestEditorShutdown(const TSharedPtr<FJsonObject>& Params);
	// Clear the dirty flag on named packages nobody can save, so a close does
	// not stop on them; real content only with allowContent.
	static TSharedPtr<FJsonValue> DiscardDirty(const TSharedPtr<FJsonObject>& Params);
	// PIE runtime inspection/control (#739/#756/#757/#761/#764/#770/#777/#778).
	static TSharedPtr<FJsonValue> ListPIEInstances(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> InvokeObjectFunction(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> InvokeObjectFunctions(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetObjectProperties(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ReadBoneTransforms(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SnapshotActorHierarchy(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> DumpToolMenus(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> TimeFunctionCalls(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RemoveMenuEntries(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ListContentBrowserDataSources(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> TeleportRuntimeActor(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetMovementMode(const TSharedPtr<FJsonObject>& Params);
	// Bounded, reversible visibility changes on live PIE actors/components.
	static TSharedPtr<FJsonValue> SetRuntimeVisibility(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RestoreRuntimeVisibility(const TSharedPtr<FJsonObject>& Params);
	// #802: locate live UObject instances, and write to one.
	static TSharedPtr<FJsonValue> FindLiveObjects(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetObjectProperty(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PieGetRuntimeValue(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> BuildLighting(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> BuildAll(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ValidateAssets(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> CookContent(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> FocusViewportOnActor(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> HotReload(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> CreateNewLevel(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> OpenAsset(const TSharedPtr<FJsonObject>& Params);
	// #1112: which asset editors are open, and which one holds focus.
	static TSharedPtr<FJsonValue> GetOpenAssetEditors(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RunStatCommand(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetScalability(const TSharedPtr<FJsonObject>& Params);
	// #591 bulk console-variable setter
	static TSharedPtr<FJsonValue> SetCVars(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetCVars(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> BuildGeometry(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> BuildHlod(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ListCrashes(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetCrashInfo(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> CheckForCrashes(const TSharedPtr<FJsonObject>& Params);
	// #693: headlessly run registered Automation tests and report pass/fail.
	static TSharedPtr<FJsonValue> RunAutomationTests(const TSharedPtr<FJsonObject>& Params);
	// #49: Generate project files
	static TSharedPtr<FJsonValue> GenerateProjectFiles(const TSharedPtr<FJsonObject>& Params);
	// #126: Fast-forward PIE game time
	static TSharedPtr<FJsonValue> SetPieTimeScale(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetPiePaused(const TSharedPtr<FJsonObject>& Params);
	// #148: Headless SceneCapture2D → PNG (works when editor is unfocused)
	static TSharedPtr<FJsonValue> CaptureScenePng(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RenderMeshStudio(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetMeshStudioRender(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> CancelMeshStudioRender(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetRealtime(const TSharedPtr<FJsonObject>& Params);
	// #228/#229: PIE pawn lookup + UFUNCTION invocation for PIE actors
	static TSharedPtr<FJsonValue> GetPiePawn(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> InvokeFunction(const TSharedPtr<FJsonObject>& Params);
	// Call a static UFUNCTION on a UBlueprintFunctionLibrary (no actor instance).
	static TSharedPtr<FJsonValue> InvokeStaticFunction(const TSharedPtr<FJsonObject>& Params);
	// #384: configure ULevelEditorPlaySettings (multi-client PIE, net mode, etc.)
	static TSharedPtr<FJsonValue> ConfigurePie(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetPieConfig(const TSharedPtr<FJsonObject>& Params);
	// #671: PIE player view + input staging.
	static TSharedPtr<FJsonValue> PieSetPlayerView(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetPieViewTarget(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PoseDebugCamera(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> StageGameInput(const TSharedPtr<FJsonObject>& Params);
	// #583: repeatedly invoke a parameterless UFUNCTION on an actor at an interval.
	// #455: discover BlueprintFunctionLibrary classes (GeometryScript,
	// Kismet*, AnimationLibrary, user-defined) so invoke_function callers
	// can find the libraries that expose the ops they want.
	static TSharedPtr<FJsonValue> ListFunctionLibraries(const TSharedPtr<FJsonObject>& Params);
};
