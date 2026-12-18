// editor(profile_gpu) (#2224): the tree built from the GPU profiler's payload.
//
// The fixture is written in the format UE 5.9's GPU profiler hands a capture
// callback, as GPUProfiler.h and PerfToolset's GpuProfilerToolset.h describe
// FProfile::AppendJsonEntries: one {EventName, FullPath, GPUDurationMs, Depth,
// Queue} object per node, a pre-order walk of each queue, queues one after
// another. Needs no GPU, so it runs on a -nullrhi editor.

#if WITH_DEV_AUTOMATION_TESTS

#include "Handlers/Editor/HandlerGpuProfileTree.h"

#include "Misc/AutomationTest.h"

namespace
{
	const TCHAR* const MCPGpuProfileFixture = TEXT(R"json([
		{ "EventName": "Graphics", "FullPath": "Graphics", "GPUDurationMs": 6.0, "Depth": 0, "Queue": "Graphics" },
		{ "EventName": "Scene", "FullPath": "Graphics/Scene", "GPUDurationMs": 5.0, "Depth": 1, "Queue": "Graphics" },
		{ "EventName": "PrePass", "FullPath": "Graphics/Scene/PrePass", "GPUDurationMs": 0.5, "Depth": 2, "Queue": "Graphics" },
		{ "EventName": "BasePass", "FullPath": "Graphics/Scene/BasePass", "GPUDurationMs": 3.0, "Depth": 2, "Queue": "Graphics" },
		{ "EventName": "Nanite", "FullPath": "Graphics/Scene/BasePass/Nanite", "GPUDurationMs": 1.0, "Depth": 3, "Queue": "Graphics" },
		{ "EventName": "Tiny", "FullPath": "Graphics/Scene/BasePass/Tiny", "GPUDurationMs": 0.01, "Depth": 3, "Queue": "Graphics" },
		{ "EventName": "Lights", "FullPath": "Graphics/Scene/Lights", "GPUDurationMs": 1.2, "Depth": 2, "Queue": "Graphics" },
		{ "EventName": "Slate", "FullPath": "Graphics/Slate", "GPUDurationMs": 0.6, "Depth": 1, "Queue": "Graphics" },
		{ "EventName": "Async Compute", "FullPath": "Async Compute", "GPUDurationMs": 1.5, "Depth": 0, "Queue": "Async Compute" },
		{ "EventName": "AO", "FullPath": "Async Compute/AO", "GPUDurationMs": 1.4, "Depth": 1, "Queue": "Async Compute" }
	])json");

	TSharedPtr<FJsonObject> MCPGpuChild(const TSharedPtr<FJsonObject>& Node, const FString& Name)
	{
		const TArray<TSharedPtr<FJsonValue>>* Children = nullptr;
		if (!Node.IsValid() || !Node->TryGetArrayField(TEXT("children"), Children)) return nullptr;
		for (const TSharedPtr<FJsonValue>& Child : *Children)
		{
			const TSharedPtr<FJsonObject> Obj = Child->AsObject();
			if (Obj.IsValid() && Obj->GetStringField(TEXT("name")) == Name) return Obj;
		}
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEditorGpuProfileTreeTest,
	"UE.MCP.Editor.ProfileGpu.TreeFromProfilerPayload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEditorGpuProfileTreeTest::RunTest(const FString& Parameters)
{
	MCPGpuProfile::FOptions Options;
	FString Error;
	const TSharedPtr<FJsonObject> Out = MCPGpuProfile::Build(MCPGpuProfileFixture, Options, Error);
	if (!TestTrue(FString::Printf(TEXT("fixture parses (%s)"), *Error), Out.IsValid())) return false;

	const TArray<TSharedPtr<FJsonValue>>& Queues = Out->GetArrayField(TEXT("queues"));
	if (!TestEqual(TEXT("two queues"), Queues.Num(), 2)) return false;
	const TSharedPtr<FJsonObject> Graphics = Queues[0]->AsObject();
	TestEqual(TEXT("first queue"), Graphics->GetStringField(TEXT("queue")), FString(TEXT("Graphics")));
	TestEqual(TEXT("second queue"), Queues[1]->AsObject()->GetStringField(TEXT("queue")), FString(TEXT("Async Compute")));
	TestEqual(TEXT("frame time is the longest queue"), Out->GetNumberField(TEXT("gpuFrameMs")), 6.0);
	TestEqual(TEXT("every entry counted"), static_cast<int32>(Out->GetNumberField(TEXT("passCount"))), 10);

	const TSharedPtr<FJsonObject> Scene = MCPGpuChild(Graphics, TEXT("Scene"));
	const TSharedPtr<FJsonObject> BasePass = MCPGpuChild(Scene, TEXT("BasePass"));
	if (!TestTrue(TEXT("BasePass nests under Scene"), BasePass.IsValid())) return false;
	TestTrue(TEXT("Lights is a sibling of BasePass after a deeper pass"), MCPGpuChild(Scene, TEXT("Lights")).IsValid());
	TestTrue(TEXT("Slate returns to depth 1 under Graphics"), MCPGpuChild(Graphics, TEXT("Slate")).IsValid());
	TestEqual(TEXT("Scene exclusive = 5 - (0.5 + 3 + 1.2)"), Scene->GetNumberField(TEXT("exclusiveMs")), 0.3, 1.0e-6);
	TestEqual(TEXT("BasePass exclusive counts the culled child too"), BasePass->GetNumberField(TEXT("exclusiveMs")), 1.99, 1.0e-6);
	TestFalse(TEXT("a pass under minInclusiveMs is dropped"), MCPGpuChild(BasePass, TEXT("Tiny")).IsValid());
	TestEqual(TEXT("and counted as culled"), static_cast<int32>(BasePass->GetNumberField(TEXT("culledChildren"))), 1);

	const TArray<TSharedPtr<FJsonValue>>& Top = Out->GetArrayField(TEXT("topPasses"));
	if (!TestTrue(TEXT("top passes listed"), Top.Num() >= 3)) return false;
	TestEqual(TEXT("BasePass leads by exclusive time"), Top[0]->AsObject()->GetStringField(TEXT("name")), FString(TEXT("BasePass")));
	TestEqual(TEXT("AO next, from the other queue"), Top[1]->AsObject()->GetStringField(TEXT("name")), FString(TEXT("AO")));
	TestEqual(TEXT("its queue named"), Top[1]->AsObject()->GetStringField(TEXT("queue")), FString(TEXT("Async Compute")));

	MCPGpuProfile::FOptions Shallow;
	Shallow.MaxDepth = 1;
	const TSharedPtr<FJsonObject> Trimmed = MCPGpuProfile::Build(MCPGpuProfileFixture, Shallow, Error);
	const TSharedPtr<FJsonObject> TrimmedScene = MCPGpuChild(Trimmed->GetArrayField(TEXT("queues"))[0]->AsObject(), TEXT("Scene"));
	TestTrue(TEXT("maxDepth 1 keeps Scene"), TrimmedScene.IsValid());
	TestFalse(TEXT("and drops its children"), TrimmedScene.IsValid() && TrimmedScene->HasField(TEXT("children")));

	TestFalse(TEXT("a payload that is not an array is refused"), MCPGpuProfile::Build(TEXT("{\"EventName\":1}"), Options, Error).IsValid());
	return true;
}

#endif
