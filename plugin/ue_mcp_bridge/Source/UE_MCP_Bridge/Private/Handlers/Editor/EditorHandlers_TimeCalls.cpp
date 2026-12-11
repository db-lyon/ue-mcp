// editor(time_function_calls) (#1945): call one UFUNCTION on many actors,
// repeat times each, with wall-clock timing per call, and read named
// properties back afterwards, to find which step of a gameplay action causes a
// hitch. Each call goes through invoke_function, so arguments, PIE instances
// and actor resolution behave exactly as they do there.
//
// Translation-unit partition of FEditorHandlers; registration lives in
// EditorHandlers.cpp.

#include "EditorHandlers.h"
#include "HandlerUtils.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"
#include "UObject/UnrealType.h"

TSharedPtr<FJsonValue> FEditorHandlers::TimeFunctionCalls(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("functionName"), TEXT("actorLabels"), TEXT("actorClass"), TEXT("labelContains"), TEXT("repeat"), TEXT("readProperties"), TEXT("maxActors") });
	FString FunctionName;
	if (auto Err = RequireString(Params, TEXT("functionName"), FunctionName)) return Err;
	const int32 Repeat = FMath::Clamp(OptionalInt(Params, TEXT("repeat"), 1), 1, 1000);
	const int32 MaxActors = FMath::Clamp(OptionalInt(Params, TEXT("maxActors"), 100), 1, 5000);
	const FString ClassName = OptionalString(Params, TEXT("actorClass"));
	const FString LabelContains = OptionalString(Params, TEXT("labelContains"));
	TArray<FString> Labels;
	const TArray<TSharedPtr<FJsonValue>>* LabelValues = nullptr;
	if (TryGetArrayParam(Params, TEXT("actorLabels"), LabelValues) && LabelValues)
	{
		for (const TSharedPtr<FJsonValue>& V : *LabelValues) Labels.Add(V->AsString());
	}
	TArray<FString> ReadProps;
	const TArray<TSharedPtr<FJsonValue>>* PropValues = nullptr;
	if (TryGetArrayParam(Params, TEXT("readProperties"), PropValues) && PropValues)
	{
		for (const TSharedPtr<FJsonValue>& V : *PropValues) ReadProps.Add(V->AsString());
	}
	if (Labels.Num() == 0 && ClassName.IsEmpty() && LabelContains.IsEmpty())
	{
		return MCPError(TEXT("Name the actors: actorLabels, actorClass, or labelContains"));
	}
	const FString WorldScope = OptionalString(Params, TEXT("world"), TEXT("editor")).ToLower();
	UWorld* World = ResolveWorldFromParams(Params, *WorldScope);
	if (!World) return MCPError(WorldScope == TEXT("pie") ? TEXT("PIE is not running (or no such pieInstance)") : TEXT("No editor world available"));

	// Collect targets by object path so the per-call invoke resolves exactly them.
	TArray<AActor*> Targets;
	if (Labels.Num() > 0)
	{
		for (const FString& Label : Labels)
		{
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				if (It->GetActorLabel() == Label || It->GetName() == Label) { Targets.Add(*It); break; }
			}
		}
	}
	else
	{
		UClass* Class = ClassName.IsEmpty() ? AActor::StaticClass() : MCPResolveClass(ClassName);
		if (!Class) return MCPError(FString::Printf(TEXT("No class '%s'"), *ClassName));
		for (TActorIterator<AActor> It(World, Class); It && Targets.Num() < MaxActors; ++It)
		{
			if (!LabelContains.IsEmpty() && !It->GetActorLabel().Contains(LabelContains) && !It->GetName().Contains(LabelContains)) continue;
			Targets.Add(*It);
		}
	}
	if (Targets.Num() == 0) return MCPError(TEXT("No actor matched in that world"));

	TArray<TSharedPtr<FJsonValue>> Rows;
	TArray<double> All;
	int32 Failed = 0;
	for (AActor* Actor : Targets)
	{
		const FString Path = Actor->GetPathName();
		const FString Label = Actor->GetActorLabel();
		TSharedPtr<FJsonObject> Call = MakeShared<FJsonObject>();
		// Forward only what invoke_function reads, each by its literal key.
		if (const TSharedPtr<FJsonValue> V = TryGetParam(Params, TEXT("functionName"))) Call->SetField(TEXT("functionName"), V);
		if (const TSharedPtr<FJsonValue> V = TryGetParam(Params, TEXT("component"))) Call->SetField(TEXT("component"), V);
		if (const TSharedPtr<FJsonValue> V = TryGetParam(Params, TEXT("args"))) Call->SetField(TEXT("args"), V);
		if (const TSharedPtr<FJsonValue> V = TryGetParam(Params, TEXT("actorArgs"))) Call->SetField(TEXT("actorArgs"), V);
		if (const TSharedPtr<FJsonValue> V = TryGetParam(Params, TEXT("world"))) Call->SetField(TEXT("world"), V);
		if (const TSharedPtr<FJsonValue> V = TryGetParam(Params, TEXT("pieInstance"))) Call->SetField(TEXT("pieInstance"), V);
		Call->SetStringField(TEXT("actorPath"), Path);
		TArray<double> Ms;
		FString Error;
		TSharedPtr<FJsonValue> LastReturn;
		for (int32 r = 0; r < Repeat; ++r)
		{
			const double Start = FPlatformTime::Seconds();
			const TSharedPtr<FJsonValue> Out = InvokeFunction(Call);
			const double Elapsed = (FPlatformTime::Seconds() - Start) * 1000.0;
			const TSharedPtr<FJsonObject>* OutObj = nullptr;
			if (!Out.IsValid() || !Out->TryGetObject(OutObj) || !OutObj || ((*OutObj)->HasField(TEXT("success")) && !(*OutObj)->GetBoolField(TEXT("success"))))
			{
				if (OutObj && *OutObj) (*OutObj)->TryGetStringField(TEXT("error"), Error);
				if (Error.IsEmpty()) Error = TEXT("the call failed");
				break;
			}
			Ms.Add(Elapsed);
			All.Add(Elapsed);
			if ((*OutObj)->HasField(TEXT("returnValues"))) LastReturn = (*OutObj)->TryGetField(TEXT("returnValues"));
		}
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("actor"), Label.IsEmpty() ? Actor->GetName() : Label);
		Row->SetStringField(TEXT("actorPath"), Path);
		Row->SetNumberField(TEXT("calls"), Ms.Num());
		if (!Error.IsEmpty()) { Row->SetStringField(TEXT("error"), Error); ++Failed; }
		if (Ms.Num() > 0)
		{
			double Sum = 0.0, Max = 0.0, Min = TNumericLimits<double>::Max();
			for (double M : Ms) { Sum += M; Max = FMath::Max(Max, M); Min = FMath::Min(Min, M); }
			Row->SetNumberField(TEXT("minMs"), Min);
			Row->SetNumberField(TEXT("meanMs"), Sum / Ms.Num());
			Row->SetNumberField(TEXT("maxMs"), Max);
		}
		if (LastReturn.IsValid()) Row->SetField(TEXT("returnValues"), LastReturn);
		if (ReadProps.Num() > 0 && IsValid(Actor))
		{
			TSharedPtr<FJsonObject> Props = MakeShared<FJsonObject>();
			for (const FString& Name : ReadProps)
			{
				FProperty* Prop = Actor->GetClass()->FindPropertyByName(FName(*Name));
				if (!Prop) { Props->SetField(Name, MakeShared<FJsonValueNull>()); continue; }
				FString Text;
				Prop->ExportTextItem_Direct(Text, Prop->ContainerPtrToValuePtr<void>(Actor), nullptr, Actor, PPF_None);
				Props->SetStringField(Name, Text);
			}
			Row->SetObjectField(TEXT("properties"), Props);
		}
		Rows.Add(MakeShared<FJsonValueObject>(Row));
	}

	All.Sort();
	TSharedPtr<FJsonObject> Result = MCPSuccess();
	Result->SetStringField(TEXT("functionName"), FunctionName);
	Result->SetStringField(TEXT("world"), World->IsGameWorld() ? TEXT("pie") : TEXT("editor"));
	Result->SetNumberField(TEXT("actors"), Targets.Num());
	Result->SetNumberField(TEXT("failedActors"), Failed);
	Result->SetNumberField(TEXT("calls"), All.Num());
	if (All.Num() > 0)
	{
		double Sum = 0.0;
		for (double M : All) Sum += M;
		Result->SetNumberField(TEXT("totalMs"), Sum);
		Result->SetNumberField(TEXT("meanMs"), Sum / All.Num());
		Result->SetNumberField(TEXT("p50Ms"), All[All.Num() / 2]);
		Result->SetNumberField(TEXT("p95Ms"), All[FMath::Min(All.Num() - 1, FMath::FloorToInt(All.Num() * 0.95))]);
		Result->SetNumberField(TEXT("maxMs"), All.Last());
	}
	Result->SetStringField(TEXT("timingNote"), TEXT("wall-clock per call on the game thread, including argument marshalling (microseconds)"));
	Result->SetArrayField(TEXT("results"), Rows);
	MCPSetNoRollback(Result, TEXT("The timed functions are the caller's own UFUNCTIONs; whatever they change is theirs to undo"));
	MCPSetIdempotencyUnobservable(Result, TEXT("The calls run project code whose effects this action cannot read"));
	return MCPResult(Result);
}
