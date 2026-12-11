// The Playtest Hub's arrangement player as plain data (#2146): placing player clips on tracks, the Checks track's four
// modes, a region, the playhead and a loop, and a punch-in take.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Handlers/PIE/PIEArrangement.h"
#include "Handlers/PIE/PIEClip.h"
#include "Handlers/PIE/PIEClipDrivers.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace MCPPIEArrangementTests
{
	using namespace MCPPIE;

	TSharedPtr<FJsonObject> Json(const FString& Text)
	{
		TSharedPtr<FJsonObject> Out;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		FJsonSerializer::Deserialize(Reader, Out);
		return Out;
	}

	// Player clips: jump held from frame 0 for 30 frames and a stick pushed from 0 to 60 at 60 fps; a 30 fps strafe.
	const TCHAR* const Clips = TEXT(R"({
		"jump": {"performer": "player", "rate": 60, "length": 60, "input": [
			{"action": "/Game/Input/IA_Jump", "type": "bool", "notes": [{"id": "n1", "start": 0, "length": 30}], "keys": []},
			{"action": "/Game/Input/IA_Move", "type": "axis2d", "notes": [], "keys": [{"id": "k1", "t": 0, "v": [0, 1]}, {"id": "k2", "t": 60, "v": [0, 0]}]}]},
		"strafe": {"performer": "player", "rate": 30, "length": 30, "input": [
			{"action": "/Game/Input/IA_Move", "type": "axis2d", "notes": [{"id": "n1", "start": 0, "length": 15, "value": [1, 0]}], "keys": []}]}
	})");

	FString Arrangement(const FString& Checks, const FString& Regions = TEXT("[]"), const FString& ExtraTracks = FString())
	{
		return FString::Printf(TEXT(R"({"id": "door", "level": null, "rate": 60, "tracks": [
			{"id": "p", "performer": {"kind": "player", "client": 0}, "mute": false, "solo": false, "instances": [{"id": "i1", "clip": "jump", "at": 30}]},
			{"id": "c1", "performer": {"kind": "player", "client": 1}, "mute": false, "solo": false, "instances": [{"id": "i1", "clip": "strafe", "at": 0}, {"id": "i2", "clip": "strafe", "at": 120}]}%s],
			"checks": %s, "regions": %s})"), *ExtraTracks, *Checks, *Regions);
	}

	FArrangementTimeline Timeline(FAutomationTestBase& Test, const FString& Checks, const FString& Region = FString(), const FString& Regions = TEXT("[]"))
	{
		FArrangementTimeline T;
		FString Err;
		Test.TestTrue(TEXT("the arrangement compiles: ") + Err, CompileArrangement(Json(Arrangement(Checks, Regions)), Json(Clips), Region, T.Plan, Err));
		return T;
	}

	const FHubCheckRun& CheckOf(const FArrangementTimeline& T, const FString& Id)
	{
		return *T.Plan.Checks.FindByPredicate([&Id](const FHubCheckRun& C) { return C.Def.Id == Id; });
	}

	// Plays frame by frame, one frame of game time per step, reading Value(frame) for every check.
	void Play(FArrangementTimeline& T, int32 Frames, TFunctionRef<double(double)> Value)
	{
		for (int32 i = 0; i < Frames && !T.Done(); ++i)
		{
			T.Judge([&](const FHubCheckRun&, double& V) { V = Value(T.Position); return true; });
			if (T.AwaitingVerdict()) return;
			T.Wrap();
			T.Advance(1.0);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPIEArrangementCompileTest, "UE.MCP.PIE.Arrangement.Compile", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPIEArrangementCompileTest::RunTest(const FString& /*Parameters*/)
{
	using namespace MCPPIEArrangementTests;
	FArrangementPlan Plan;
	FString Err;
	if (!TestTrue(TEXT("compiles"), CompileArrangement(Json(Arrangement(TEXT("[]"))), Json(Clips), FString(), Plan, Err))) return false;
	TestEqual(TEXT("two performers, the editor's player and client 1"), Plan.Performers.Num(), 2);

	// The editor's player track: input lanes at the instance's frame, driven as client 0.
	if (!TestEqual(TEXT("two input lanes from jump, one from each strafe"), Plan.Input.Num(), 4)) return false;
	const FPlacedInput& Jump = Plan.Input[0];
	TestEqual(TEXT("the action path is normalized"), Jump.Track.Action, FString(TEXT("/Game/Input/IA_Jump.IA_Jump")));
	TestEqual(TEXT("the note starts at the instance"), Jump.Track.Notes[0].Start, 30.0);
	TestEqual(TEXT("the instance spans its clip"), Jump.To, 90.0);
	TestEqual(TEXT("driven as the editor's own player"), Jump.Track.Client, 0);
	bool bActive = false;
	EvaluateClipTrack(Jump.Track, 45.0, bActive);
	TestTrue(TEXT("jump is held inside the note"), bActive);
	EvaluateClipTrack(Jump.Track, 70.0, bActive);
	TestFalse(TEXT("and released after it"), bActive);

	// Client 1's track: a 30 fps clip placed twice on a 60 fps arrangement.
	const FPlacedInput* Second = Plan.Input.FindByPredicate([](const FPlacedInput& P) { return P.Track.Client == 1 && P.From == 120.0; });
	if (!TestNotNull(TEXT("the second strafe"), Second)) return false;
	TestEqual(TEXT("scaled to the arrangement's rate and moved to its instance"), Second->Track.Notes[0].Start, 120.0);
	TestEqual(TEXT("its length scaled too"), Second->Track.Notes[0].Length, 30.0);
	TestEqual(TEXT("the play ends with the last instance"), Plan.End, 180.0);

	// What a clip may not hold, a missing clip, and mute and solo.
	FClip Clip;
	TestFalse(TEXT("a clip with lanes is refused"), ClipFromJson(Json(TEXT(R"({"rate": 60, "input": [], "lanes": [{"id": "l1", "kind": "move", "points": []}]})")), Clip, Err));
	TestTrue(TEXT("saying a clip holds Input Action lanes only"), Err.Contains(TEXT("Input Action lanes")));
	FClipPerformer Performer;
	TestFalse(TEXT("an actor performer is refused"), ClipPerformerFromJson(MakeShared<FJsonValueObject>(Json(TEXT(R"({"kind": "actor", "actor": "Door"})"))), Performer, Err));
	const FString Missing = TEXT(R"(, {"id": "m", "performer": {"kind": "player", "client": 2}, "mute": false, "solo": false, "instances": [{"id": "i1", "clip": "nope", "at": 0}]})");
	TestFalse(TEXT("a clip clips does not hold is refused"), CompileArrangement(Json(Arrangement(TEXT("[]"), TEXT("[]"), Missing)), Json(Clips), FString(), Plan, Err));
	const FString Soloed = TEXT(R"(, {"id": "s", "performer": {"kind": "player", "client": 2}, "mute": false, "solo": true, "instances": []})");
	TestTrue(TEXT("compiles with a soloed track"), CompileArrangement(Json(Arrangement(TEXT("[]"), TEXT("[]"), Soloed)), Json(Clips), FString(), Plan, Err));
	TestTrue(TEXT("only the soloed track plays"), Plan.Input.Num() == 0 && Plan.Performers.Num() == 1);

	// One driver per performer kind.
	FClipDriverContext Ctx;
	TestTrue(TEXT("a player has a driver"), MakeClipPerformerDriver(FClipPerformer::Player(0), Ctx).IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPIEArrangementChecksTest, "UE.MCP.PIE.Arrangement.Checks", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPIEArrangementChecksTest::RunTest(const FString& /*Parameters*/)
{
	using namespace MCPPIEArrangementTests;
	const FString Checks = TEXT(R"([
		{"id": "by", "at": 10, "length": 20, "mode": "by_end", "expect": {"value": "pos_x", "op": "gt", "target": 25}},
		{"id": "late", "at": 10, "length": 5, "mode": "by_end", "expect": {"value": "pos_x", "op": "gt", "target": 25}},
		{"id": "thru", "at": 0, "length": 40, "mode": "throughout", "expect": {"value": "pos_x", "op": "lt", "target": 1000}},
		{"id": "broke", "at": 0, "length": 100, "mode": "throughout", "expect": {"value": "pos_x", "op": "lt", "target": 50}},
		{"id": "inc", "at": 0, "length": 30, "mode": "by_end", "expect": {"value": "pos_x", "op": "increasing", "target": 10, "subject": "Door"}}])");
	FArrangementTimeline T = Timeline(*this, Checks);
	Play(T, 1000, [](double F) { return F; });
	TestEqual(TEXT("by_end passes once true before its end"), CheckOf(T, TEXT("by")).Status, EHubCheckStatus::Passed);
	TestEqual(TEXT("on the frame it came true"), CheckOf(T, TEXT("by")).Frame, 26.0);
	TestEqual(TEXT("by_end fails at its end when never true"), CheckOf(T, TEXT("late")).Status, EHubCheckStatus::Failed);
	TestTrue(TEXT("saying what it read last"), CheckOf(T, TEXT("late")).Message.Contains(TEXT("last value")));
	TestEqual(TEXT("throughout passes when it holds to its end"), CheckOf(T, TEXT("thru")).Status, EHubCheckStatus::Passed);
	TestEqual(TEXT("throughout fails on the first frame it does not hold"), CheckOf(T, TEXT("broke")).Frame, 50.0);
	TestEqual(TEXT("a subject names the actor read"), CheckOf(T, TEXT("inc")).Def.Expect.Path(), FString(TEXT("Door.pos_x")));
	TestEqual(TEXT("increasing compares with the value at its start"), CheckOf(T, TEXT("inc")).Status, EHubCheckStatus::Passed);
	TestTrue(TEXT("the play reached its end"), T.Done());

	// hold: the position stands at its start until the value comes true, then plays on.
	FArrangementTimeline H = Timeline(*this, TEXT(R"([{"id": "door", "at": 20, "length": 0, "timeout": 50, "mode": "hold", "expect": {"value": "Door.Open", "op": "eq", "target": true}}])"));
	int32 Steps = 0;
	for (; Steps < 40; ++Steps)
	{
		H.Judge([&](const FHubCheckRun&, double& V) { V = Steps >= 30 ? 1.0 : 0.0; return true; });
		H.Advance(1.0);
	}
	TestEqual(TEXT("hold passes once true"), CheckOf(H, TEXT("door")).Status, EHubCheckStatus::Passed);
	TestEqual(TEXT("having held the position at its start"), CheckOf(H, TEXT("door")).Frame, 20.0);
	TestEqual(TEXT("and then played on"), H.Position, 30.0);

	// hold times out after its timeout of game time held.
	FArrangementTimeline Out = Timeline(*this, TEXT(R"([{"id": "door", "at": 5, "length": 0, "timeout": 30, "mode": "hold", "expect": {"value": "Door.Open", "op": "eq", "target": true}}])"));
	Play(Out, 400, [](double) { return 0.0; });
	TestEqual(TEXT("a hold that never comes true fails"), CheckOf(Out, TEXT("door")).Status, EHubCheckStatus::Failed);
	TestTrue(TEXT("after its timeout"), CheckOf(Out, TEXT("door")).HeldFrames >= 30.0 && CheckOf(Out, TEXT("door")).Message.Contains(TEXT("within 30 frames")));
	TestTrue(TEXT("and the play goes on to its end"), Out.Done());

	// manual: playback stands and waits for the verdict.
	FArrangementTimeline M = Timeline(*this, TEXT(R"([{"id": "look", "at": 12, "length": 0, "mode": "manual", "instruction": "Does the door swing smoothly?"}])"));
	Play(M, 100, [](double) { return 0.0; });
	TestTrue(TEXT("a manual check waits for its verdict"), M.AwaitingVerdict() && CheckOf(M, TEXT("look")).Status == EHubCheckStatus::AwaitingVerdict);
	TestEqual(TEXT("at its frame"), M.Position, 12.0);
	M.Advance(10.0);
	TestEqual(TEXT("the position does not move while it waits"), M.Position, 12.0);
	FString Err;
	TestFalse(TEXT("a verdict is pass or fail"), M.Verdict(TEXT("look"), TEXT("skip"), FString(), Err));
	TestFalse(TEXT("an unknown check is named"), M.Verdict(TEXT("nope"), TEXT("pass"), FString(), Err) || !Err.Contains(TEXT("look")));
	TestTrue(TEXT("a verdict settles it"), M.Verdict(TEXT("look"), TEXT("fail"), TEXT("it stutters"), Err));
	TestEqual(TEXT("as given"), CheckOf(M, TEXT("look")).Status, EHubCheckStatus::Failed);
	TestTrue(TEXT("with the note in its message"), HubCheckRunToJson(CheckOf(M, TEXT("look")))->GetStringField(TEXT("message")).Contains(TEXT("it stutters")));
	M.Advance(5.0);
	TestEqual(TEXT("and playback moves on"), M.Position, 17.0);

	// What does not read is refused before anything plays.
	FArrangementPlan Plan;
	TestFalse(TEXT("a check with no expect is refused"), CompileArrangement(Json(Arrangement(TEXT(R"([{"id": "x", "at": 0, "length": 1, "mode": "by_end"}])"))), Json(Clips), FString(), Plan, Err));
	TestFalse(TEXT("an unknown mode is refused"), CompileArrangement(Json(Arrangement(TEXT(R"([{"id": "x", "at": 0, "length": 1, "mode": "sometimes", "expect": {"value": "a", "op": "gt", "target": 1}}])"))), Json(Clips), FString(), Plan, Err));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPIEArrangementRegionTest, "UE.MCP.PIE.Arrangement.Region", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPIEArrangementRegionTest::RunTest(const FString& /*Parameters*/)
{
	using namespace MCPPIEArrangementTests;
	const FString Regions = TEXT(R"([{"id": "walk", "name": "Walk", "start": 0, "end": 60}, {"id": "fight", "name": "Fight", "start": 60, "end": 120}])");
	const FString Checks = TEXT(R"([
		{"id": "a", "at": 10, "length": 10, "mode": "by_end", "expect": {"value": "pos_x", "op": "gt", "target": 5}},
		{"id": "b", "at": 70, "length": 10, "mode": "by_end", "expect": {"value": "pos_x", "op": "gt", "target": 1000}},
		{"id": "c", "at": 100, "length": 0, "mode": "manual", "instruction": "Look"}])");
	FArrangementTimeline T = Timeline(*this, Checks, TEXT("walk"), Regions);
	TestEqual(TEXT("a region plays to its end"), T.Plan.End, 60.0);
	TestEqual(TEXT("checks outside it are skipped"), CheckOf(T, TEXT("b")).Status, EHubCheckStatus::Skipped);
	TestEqual(TEXT("manual ones too"), CheckOf(T, TEXT("c")).Status, EHubCheckStatus::Skipped);
	Play(T, 1000, [](double F) { return F; });
	TestEqual(TEXT("the check inside it is judged"), CheckOf(T, TEXT("a")).Status, EHubCheckStatus::Passed);
	TestTrue(TEXT("and the skipped manual check did not stop the play"), T.Done() && FMath::IsNearlyEqual(T.Position, 60.0));

	FArrangementTimeline F = Timeline(*this, Checks, TEXT("fight"), Regions);
	TestEqual(TEXT("a later region plays from frame 0 to its end"), F.Plan.End, 120.0);
	TestEqual(TEXT("and skips the checks before it"), CheckOf(F, TEXT("a")).Status, EHubCheckStatus::Skipped);
	FArrangementPlan Plan;
	FString Err;
	TestFalse(TEXT("an unknown region is refused"), CompileArrangement(Json(Arrangement(Checks, Regions)), Json(Clips), TEXT("boss"), Plan, Err));
	TestTrue(TEXT("naming the ones there are"), Err.Contains(TEXT("walk, fight")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPIEArrangementPlayheadTest, "UE.MCP.PIE.Arrangement.Playhead", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPIEArrangementPlayheadTest::RunTest(const FString& /*Parameters*/)
{
	using namespace MCPPIEArrangementTests;
	const FString Checks = TEXT(R"([
		{"id": "early", "at": 10, "length": 10, "mode": "by_end", "expect": {"value": "pos_x", "op": "gt", "target": 5}},
		{"id": "late", "at": 100, "length": 20, "mode": "by_end", "expect": {"value": "pos_x", "op": "gt", "target": 105}}])");
	FString Err;

	// From the playhead: playback starts there, and a check that starts before it is skipped.
	FArrangementTimeline P = Timeline(*this, Checks);
	if (!TestTrue(TEXT("the playhead is set"), SetPlayhead(P.Plan, 90.0, false, Err))) return false;
	TestEqual(TEXT("an earlier check is skipped"), CheckOf(P, TEXT("early")).Status, EHubCheckStatus::Skipped);
	TestTrue(TEXT("saying it starts before the playhead"), CheckOf(P, TEXT("early")).Message.Contains(TEXT("playhead")));
	P.Position = P.Plan.Start;
	Play(P, 1000, [](double F) { return F; });
	TestEqual(TEXT("a later check is judged"), CheckOf(P, TEXT("late")).Status, EHubCheckStatus::Passed);
	TestTrue(TEXT("and the play ends"), P.Done());
	FArrangementTimeline Bad = Timeline(*this, Checks);
	TestFalse(TEXT("a playhead past the end is refused"), SetPlayhead(Bad.Plan, 500.0, false, Err));

	// A loop: at the end playback goes back to the loop start and judges the checks there again.
	FArrangementTimeline L = Timeline(*this, Checks);
	if (!TestTrue(TEXT("a loop from frame 90"), SetPlayhead(L.Plan, 90.0, true, Err))) return false;
	L.Position = L.Plan.Start;
	int32 Seen = 0;
	for (int32 i = 0; i < 400; ++i)
	{
		L.Judge([&](const FHubCheckRun&, double& V) { V = L.Position; return true; });
		const int32 Before = L.Pass;
		L.Wrap();
		if (L.Pass != Before)
		{
			++Seen;
			TestEqual(TEXT("back at the loop start"), L.Position, 90.0);
			TestEqual(TEXT("its checks pending again"), CheckOf(L, TEXT("late")).Status, EHubCheckStatus::Pending);
			TestEqual(TEXT("the skipped check stays skipped"), CheckOf(L, TEXT("early")).Status, EHubCheckStatus::Skipped);
		}
		L.Advance(1.0);
	}
	TestTrue(TEXT("it looped more than once"), Seen >= 2 && L.Pass == Seen + 1);
	TestFalse(TEXT("a loop is never done"), L.Done());

	// A region loop goes back to the region's start, and checks outside it stay skipped.
	const FString Regions = TEXT(R"([{"id": "walk", "name": "Walk", "start": 0, "end": 60}, {"id": "fight", "name": "Fight", "start": 60, "end": 140}])");
	FArrangementTimeline R = Timeline(*this, Checks, TEXT("fight"), Regions);
	if (!TestTrue(TEXT("a region loop"), SetPlayhead(R.Plan, 0.0, true, Err))) return false;
	TestEqual(TEXT("loops from the region's start"), R.Plan.LoopStart, 60.0);
	Play(R, 200, [](double F) { return F; });
	TestTrue(TEXT("it looped"), R.Pass > 1);
	TestEqual(TEXT("a check before the region stays skipped"), CheckOf(R, TEXT("early")).Status, EHubCheckStatus::Skipped);

	// An end frame (#2133): the play, and a loop range, stop there; a check starting at or after it is skipped.
	FArrangementTimeline E = Timeline(*this, Checks);
	if (!TestTrue(TEXT("a range from 0 to 50"), SetPlayhead(E.Plan, 0.0, false, Err, 50.0))) return false;
	TestEqual(TEXT("the play ends at the range's end"), E.Plan.End, 50.0);
	TestEqual(TEXT("a check after the range is skipped"), CheckOf(E, TEXT("late")).Status, EHubCheckStatus::Skipped);
	Play(E, 1000, [](double F) { return F; });
	TestTrue(TEXT("and the play stops there"), E.Done() && E.Position <= 50.0 + 1.0);
	TestEqual(TEXT("the check inside it is judged"), CheckOf(E, TEXT("early")).Status, EHubCheckStatus::Passed);
	FArrangementTimeline EL = Timeline(*this, Checks);
	if (!TestTrue(TEXT("a loop range 5..40"), SetPlayhead(EL.Plan, 5.0, true, Err, 40.0))) return false;
	Play(EL, 200, [](double F) { return F; });
	TestTrue(TEXT("it loops inside the range"), EL.Pass > 1 && EL.Position <= 40.0 + 1.0);
	FArrangementTimeline EB = Timeline(*this, Checks);
	TestFalse(TEXT("an end before the start is refused"), SetPlayhead(EB.Plan, 30.0, false, Err, 20.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPIEArrangementRecordTest, "UE.MCP.PIE.Arrangement.Record", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPIEArrangementRecordTest::RunTest(const FString& /*Parameters*/)
{
	using namespace MCPPIEArrangementTests;
	// A punch-in over frames 20..40 of a clip with jump held over 10..50 and a stick curve.
	FClip Clip;
	FString Err;
	if (!TestTrue(TEXT("the clip reads"), ClipFromJson(Json(TEXT(R"({"rate": 60, "length": 60, "input": [
		{"action": "/Game/Input/IA_Jump.IA_Jump", "type": "bool", "notes": [{"id": "n1", "start": 10, "length": 40}], "keys": []},
		{"action": "/Game/Input/IA_Move.IA_Move", "type": "axis1d", "notes": [], "keys": [{"id": "k1", "t": 0, "v": 0.5}, {"id": "k2", "t": 30, "v": 0.5}, {"id": "k3", "t": 59, "v": 0.5}]}]})")), Clip, Err))) return false;
	TArray<FClipTakeSample> Samples;
	for (int32 F = 20; F < 40; ++F)
	{
		FClipTakeSample S;
		S.Frame = F;
		// Jump pressed on 25..30 only; the stick pulled back to -1.
		S.Values.Add(TEXT("/Game/Input/IA_Jump.IA_Jump"), FVector(F >= 25 && F < 30 ? 1.0 : 0.0, 0, 0));
		S.Values.Add(TEXT("/Game/Input/IA_Move.IA_Move"), FVector(-1.0, 0, 0));
		Samples.Add(S);
	}
	TMap<FString, EClipValueType> Types;
	Types.Add(TEXT("/Game/Input/IA_Jump.IA_Jump"), EClipValueType::Bool);
	Types.Add(TEXT("/Game/Input/IA_Move.IA_Move"), EClipValueType::Axis1D);
	PunchClipInput(Clip, { TEXT("/Game/Input/IA_Jump.IA_Jump"), TEXT("/Game/Input/IA_Move.IA_Move") }, Types, 20.0, 40.0, Samples);
	const FClipTrack* Jump = Clip.FindInput(TEXT("/Game/Input/IA_Jump"));
	if (!TestNotNull(TEXT("the jump lane"), Jump)) return false;
	bool bActive = false;
	EvaluateClipTrack(*Jump, 15.0, bActive);
	TestTrue(TEXT("before the punch-in the old note holds"), bActive);
	EvaluateClipTrack(*Jump, 22.0, bActive);
	TestFalse(TEXT("inside it the take's silence replaced it"), bActive);
	EvaluateClipTrack(*Jump, 27.0, bActive);
	TestTrue(TEXT("and the take's press is there"), bActive);
	EvaluateClipTrack(*Jump, 45.0, bActive);
	TestTrue(TEXT("after the punch-out the old note holds again"), bActive);
	const FClipTrack* Move = Clip.FindInput(TEXT("/Game/Input/IA_Move"));
	TestTrue(TEXT("the stick reads the take inside the range"), Move && FMath::IsNearlyEqual(EvaluateClipTrack(*Move, 30.0, bActive).X, -1.0, 1e-3));
	TestTrue(TEXT("and its old curve outside it"), Move && FMath::IsNearlyEqual(EvaluateClipTrack(*Move, 10.0, bActive).X, 0.5, 1e-3));

	// The answer clip_record_stop gives: the hub's shape, which reads back as it was.
	const TSharedRef<FJsonObject> Out = ClipToJson(Clip);
	TestTrue(TEXT("rate, length and input"), Out->HasField(TEXT("rate")) && Out->HasField(TEXT("length")) && Out->HasField(TEXT("input")));
	TestFalse(TEXT("and no lanes or checks"), Out->HasField(TEXT("lanes")) || Out->HasField(TEXT("checks")));
	FClip Back;
	TestTrue(TEXT("reads back"), ClipFromJson(Out, Back, Err) && Back.Input.Num() == 2);
	TestTrue(TEXT("with every note given an id"), Back.Input[0].Notes.Num() > 0 && !Back.Input[0].Notes.ContainsByPredicate([](const FClipNote& N) { return N.Id.IsEmpty(); }));
	return true;
}

#endif
