// set_custom_primitive_data (#2275). The Blueprint SetCustomPrimitiveData*
// calls write the runtime copy, which a level save drops, so a value set on a
// placed component read 0 in PIE. This writes the serialized default (the
// component's Custom Primitive Data in the details panel), which saves with the
// level and is what PIE and a cooked game start from.

#include "LevelHandlers.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "HandlerWorld.h"
#include "HandlerActorResolve.h"

#include "Components/PrimitiveComponent.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "GameFramework/Actor.h"
#include "ScopedTransaction.h"

TSharedPtr<FJsonValue> FLevelHandlers::SetCustomPrimitiveData(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("actorLabel"), TEXT("actorPath"), TEXT("componentName"), TEXT("index"), TEXT("values") });
	const FString ComponentName = OptionalString(Params, TEXT("componentName"));
	double IndexNumber = 0;
	if (!TryGetNumberParam(Params, TEXT("index"), IndexNumber) || IndexNumber < 0 || IndexNumber > 255 || FMath::RoundToDouble(IndexNumber) != IndexNumber)
	{
		return MCPError(TEXT("index must be a whole number from 0 to 255"));
	}
	const int32 Index = (int32)IndexNumber;
	TArray<float> Values;
	const TArray<TSharedPtr<FJsonValue>>* ValuesArray = nullptr;
	if (TryGetArrayParam(Params, TEXT("values"), ValuesArray) && ValuesArray)
	{
		for (int32 I = 0; I < ValuesArray->Num(); ++I)
		{
			double V = 0;
			if (!(*ValuesArray)[I]->TryGetNumber(V) || !FMath::IsFinite(V)) return MCPError(FString::Printf(TEXT("values[%d] must be a finite number"), I));
			Values.Add((float)V);
		}
	}
	if (Values.Num() == 0) return MCPError(TEXT("Pass values, the floats written from index on (one element writes one slot)"));
	if (Index + Values.Num() > 256) return MCPError(TEXT("index plus the number of values must stay within 256 slots"));

	REQUIRE_EDITOR_WORLD(World);
	TSharedPtr<FJsonValue> Error;
	AActor* Actor = MCPResolveActor(World, Params, Error);
	if (!Actor) return Error;
	TArray<UPrimitiveComponent*> Matches;
	for (UActorComponent* C : Actor->GetComponents())
	{
		UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(C);
		if (Prim && (ComponentName.IsEmpty() || Prim->GetName().Equals(ComponentName, ESearchCase::IgnoreCase))) Matches.Add(Prim);
	}
	if (Matches.Num() > 1 && ComponentName.IsEmpty())
	{
		// One primitive is the root; prefer it when the actor has several.
		UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Actor->GetRootComponent());
		if (Root) Matches = { Root };
	}
	if (Matches.Num() != 1)
	{
		TArray<FString> Names;
		for (UActorComponent* C : Actor->GetComponents()) if (Cast<UPrimitiveComponent>(C)) Names.Add(C->GetName());
		return MCPError(FString::Printf(TEXT("Pass componentName: actor '%s' has primitive components [%s]."), *Actor->GetActorLabel(), *FString::Join(Names, TEXT(", "))));
	}
	UPrimitiveComponent* Prim = Matches[0];

	const TArray<float> Before = Prim->GetDefaultCustomPrimitiveData().Data;
	FScopedTransaction Transaction(NSLOCTEXT("UEMCP", "SetCustomPrimitiveData", "Set Custom Primitive Data"));
	Actor->Modify();
	Prim->Modify();
	Prim->SetDefaultCustomPrimitiveDataFloatArray(Index, Values);
	Actor->MarkPackageDirty();

	auto ToJson = [](const TArray<float>& Data)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		for (float F : Data) Out.Add(MakeShared<FJsonValueNumber>(F));
		return Out;
	};
	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("actorLabel"), Actor->GetActorLabel());
	Result->SetStringField(TEXT("componentName"), Prim->GetName());
	Result->SetNumberField(TEXT("index"), Index);
	Result->SetArrayField(TEXT("defaults"), ToJson(Prim->GetDefaultCustomPrimitiveData().Data));
	Result->SetArrayField(TEXT("runtime"), ToJson(Prim->GetCustomPrimitiveData().Data));
	Result->SetStringField(TEXT("persistence"), TEXT("Written to the component's saved Custom Primitive Data; save the level to keep it."));

	// The previous values of the same slots, zero where the array was shorter.
	TArray<TSharedPtr<FJsonValue>> Previous;
	for (int32 I = 0; I < Values.Num(); ++I) Previous.Add(MakeShared<FJsonValueNumber>(Before.IsValidIndex(Index + I) ? Before[Index + I] : 0.f));
	auto Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("actorPath"), Actor->GetPathName());
	Payload->SetStringField(TEXT("componentName"), Prim->GetName());
	Payload->SetNumberField(TEXT("index"), Index);
	Payload->SetArrayField(TEXT("values"), Previous);
	MCPSetRollback(Result, TEXT("set_custom_primitive_data"), Payload);
	if (Index + Values.Num() > Before.Num()) Result->SetBoolField(TEXT("rollbackLeavesSlotsZero"), true);
	return MCPResult(Result);
}
