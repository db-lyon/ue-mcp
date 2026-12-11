#pragma once

// The editor-side actor selector the level-wide actions share: the batch
// writes in LevelHandlers_BatchWrite.cpp and the describe_actors read in
// LevelHandlers_Describe.cpp. It lives in a header so the module's unity
// build never sees two definitions of it.

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "HandlerActorResolve.h"
#include "HandlerClassResolve.h"
#include "HandlerJsonConvert.h"
#include "HandlerUtils.h"

/**
 * Naming rule, and it is a rule rather than a style: a parameter that says
 * `label` matches the EDITOR LABEL, a parameter that says `name` matches
 * the internal object name, `Prefix` is a prefix and `Contains` is a
 * substring. Two level actions that took similar-sounding filters and
 * matched different things is exactly how #963 happened.
 */
struct FMCPBatchSelector
{
	TArray<FString> ActorLabels;
	FString LabelPrefix;
	FString LabelContains;
	FString Tag;
	UClass* ActorClass = nullptr;
	FString ActorClassFallback;
	bool bMatchSubclasses = true;
	FString FolderPath;
	FString FolderPathPrefix;
	bool bAny = false;
};

inline TSharedPtr<FJsonValue> MCPBatchReadSelector(
	const TSharedPtr<FJsonObject>& Params,
	FMCPBatchSelector& OutSelector)
{
	const TArray<TSharedPtr<FJsonValue>>* LabelValues = nullptr;
	if (TryGetArrayParam(Params, TEXT("actorLabels"), LabelValues) && LabelValues)
	{
		OutSelector.ActorLabels = JsonArrayToStringList(LabelValues);
	}
	OutSelector.LabelPrefix = OptionalString(Params, TEXT("labelPrefix"));
	OutSelector.LabelContains = OptionalString(Params, TEXT("labelContains"));
	OutSelector.Tag = OptionalString(Params, TEXT("tag"));
	OutSelector.FolderPath = OptionalString(Params, TEXT("folderPath"));
	OutSelector.FolderPathPrefix = OptionalString(Params, TEXT("folderPathPrefix"));
	OutSelector.bMatchSubclasses = OptionalBool(Params, TEXT("matchSubclasses"), true);

	const FString ClassSpec = OptionalString(Params, TEXT("classFilter"));
	if (!ClassSpec.IsEmpty())
	{
		OutSelector.ActorClass = MCPResolveClassOfType(ClassSpec, AActor::StaticClass(), true);
		if (!OutSelector.ActorClass)
		{
			// Substring on the class name is what the older level actions
			// accept, so a call that used to work keeps working.
			OutSelector.ActorClassFallback = ClassSpec;
		}
	}

	OutSelector.bAny =
		!OutSelector.ActorLabels.IsEmpty() ||
		!OutSelector.LabelPrefix.IsEmpty() ||
		!OutSelector.LabelContains.IsEmpty() ||
		!OutSelector.Tag.IsEmpty() ||
		OutSelector.ActorClass != nullptr ||
		!OutSelector.ActorClassFallback.IsEmpty() ||
		!OutSelector.FolderPath.IsEmpty() ||
		!OutSelector.FolderPathPrefix.IsEmpty();

	return nullptr;
}

inline bool MCPBatchActorMatches(const FMCPBatchSelector& Selector, AActor* Actor, const FString& Label)
{
	if (!Selector.ActorLabels.IsEmpty() && !Selector.ActorLabels.Contains(Label)) return false;
	if (!Selector.LabelPrefix.IsEmpty() && !Label.StartsWith(Selector.LabelPrefix, ESearchCase::CaseSensitive)) return false;
	if (!Selector.LabelContains.IsEmpty() && !Label.Contains(Selector.LabelContains, ESearchCase::IgnoreCase)) return false;
	if (!Selector.Tag.IsEmpty() && !Actor->ActorHasTag(FName(*Selector.Tag))) return false;
	if (Selector.ActorClass)
	{
		const bool bMatches = Selector.bMatchSubclasses
			? Actor->IsA(Selector.ActorClass)
			: (Actor->GetClass() == Selector.ActorClass);
		if (!bMatches) return false;
	}
	else if (!Selector.ActorClassFallback.IsEmpty() &&
		!Actor->GetClass()->GetName().Contains(Selector.ActorClassFallback, ESearchCase::IgnoreCase))
	{
		return false;
	}
	return MCPActorInFolder(Actor, Selector.FolderPath, Selector.FolderPathPrefix);
}

/** Every actor the selector picks, in a deterministic order. */
inline void MCPBatchCollectActors(UWorld* World, const FMCPBatchSelector& Selector, TArray<AActor*>& OutActors)
{
	OutActors.Reset();
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!Actor) continue;
		if (MCPBatchActorMatches(Selector, Actor, Actor->GetActorLabel()))
		{
			OutActors.Add(Actor);
		}
	}
	OutActors.Sort([](const AActor& A, const AActor& B)
	{
		return A.GetPathName() < B.GetPathName();
	});
}

/**
 * Labels the selector asked for by exact name and did not find.
 *
 * A destructive or sweeping call that matched nothing must say so with the
 * reason, not return success and a zero. That is #963's actual harm.
 */
inline TArray<FString> MCPBatchMissingLabels(const FMCPBatchSelector& Selector, const TArray<AActor*>& Matched)
{
	TArray<FString> Missing;
	if (Selector.ActorLabels.IsEmpty())
	{
		return Missing;
	}
	TSet<FString> Found;
	for (AActor* Actor : Matched)
	{
		Found.Add(Actor->GetActorLabel());
	}
	for (const FString& Label : Selector.ActorLabels)
	{
		if (!Found.Contains(Label))
		{
			Missing.Add(Label);
		}
	}
	return Missing;
}
