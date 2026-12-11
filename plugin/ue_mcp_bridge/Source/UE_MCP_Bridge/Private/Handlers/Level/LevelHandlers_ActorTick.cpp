// set_actor_tick (#2274). PrimaryActorTick is edit-on-defaults only, so the
// property path refuses it on a placed actor. Written straight onto the
// instance, the value differs from the class default and is saved with the
// level, so one placed actor can start with tick off or tick more slowly
// without touching its class.

#include "LevelHandlers.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "HandlerWorld.h"
#include "HandlerActorResolve.h"

#include "Components/ActorComponent.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "GameFramework/Actor.h"
#include "ScopedTransaction.h"

namespace MCPActorTick
{
	TSharedPtr<FJsonObject> Describe(const FTickFunction& Tick)
	{
		auto O = MakeShared<FJsonObject>();
		O->SetBoolField(TEXT("canEverTick"), Tick.bCanEverTick);
		O->SetBoolField(TEXT("startWithTickEnabled"), Tick.bStartWithTickEnabled);
		O->SetNumberField(TEXT("tickInterval"), Tick.TickInterval);
		return O;
	}
}

TSharedPtr<FJsonValue> FLevelHandlers::SetActorTick(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("actorLabel"), TEXT("actorPath"), TEXT("startWithTickEnabled"), TEXT("tickInterval"), TEXT("includeComponents") });
	bool bEnabled = false;
	const bool bHasEnabled = TryGetBoolParam(Params, TEXT("startWithTickEnabled"), bEnabled);
	double Interval = 0;
	const bool bHasInterval = TryGetNumberParam(Params, TEXT("tickInterval"), Interval);
	if (bHasInterval && (!FMath::IsFinite(Interval) || Interval < 0)) return MCPError(TEXT("tickInterval must be a number of seconds, 0 or more (0 ticks every frame)"));
	if (!bHasEnabled && !bHasInterval) return MCPError(TEXT("Pass startWithTickEnabled, tickInterval or both"));
	const bool bComponents = OptionalBool(Params, TEXT("includeComponents"), false);

	REQUIRE_EDITOR_WORLD(World);
	TSharedPtr<FJsonValue> Error;
	AActor* Actor = MCPResolveActor(World, Params, Error);
	if (!Actor) return Error;

	const bool bPrevEnabled = Actor->PrimaryActorTick.bStartWithTickEnabled;
	const float PrevInterval = Actor->PrimaryActorTick.TickInterval;
	auto Result = MCPSuccess();
	if ((!bHasEnabled || bPrevEnabled == bEnabled) && (!bHasInterval || FMath::IsNearlyEqual(PrevInterval, (float)Interval)) && !bComponents)
	{
		MCPSetExisted(Result);
		Result->SetStringField(TEXT("actorLabel"), Actor->GetActorLabel());
		Result->SetObjectField(TEXT("tick"), MCPActorTick::Describe(Actor->PrimaryActorTick));
		return MCPResult(Result);
	}

	FScopedTransaction Transaction(NSLOCTEXT("UEMCP", "SetActorTick", "Set Actor Tick"));
	Actor->Modify();
	if (bHasEnabled) Actor->PrimaryActorTick.bStartWithTickEnabled = bEnabled;
	if (bHasInterval) Actor->PrimaryActorTick.TickInterval = (float)Interval;
	TArray<TSharedPtr<FJsonValue>> ComponentRows;
	if (bComponents)
	{
		for (UActorComponent* C : Actor->GetComponents())
		{
			if (!C || !C->PrimaryComponentTick.bCanEverTick) continue;
			C->Modify();
			if (bHasEnabled) C->PrimaryComponentTick.bStartWithTickEnabled = bEnabled;
			if (bHasInterval) C->PrimaryComponentTick.TickInterval = (float)Interval;
			auto Row = MCPActorTick::Describe(C->PrimaryComponentTick);
			Row->SetStringField(TEXT("component"), C->GetName());
			ComponentRows.Add(MakeShared<FJsonValueObject>(Row));
		}
	}
	Actor->MarkPackageDirty();

	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("actorLabel"), Actor->GetActorLabel());
	Result->SetObjectField(TEXT("tick"), MCPActorTick::Describe(Actor->PrimaryActorTick));
	if (bComponents) Result->SetArrayField(TEXT("components"), ComponentRows);
	if (!Actor->PrimaryActorTick.bCanEverTick)
	{
		Result->SetStringField(TEXT("note"), TEXT("This actor's class never ticks (bCanEverTick is off), so the setting has no effect until the class allows ticking."));
	}
	Result->SetStringField(TEXT("persistence"), TEXT("Saved with the level as an instance override; applies when play starts."));

	auto Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("actorPath"), Actor->GetPathName());
	Payload->SetBoolField(TEXT("startWithTickEnabled"), bPrevEnabled);
	Payload->SetNumberField(TEXT("tickInterval"), PrevInterval);
	if (bComponents)
	{
		MCPSetNoRollback(Result, TEXT("component tick settings were changed too and are not restored by one call"));
	}
	else
	{
		MCPSetRollback(Result, TEXT("set_actor_tick"), Payload);
	}
	return MCPResult(Result);
}
