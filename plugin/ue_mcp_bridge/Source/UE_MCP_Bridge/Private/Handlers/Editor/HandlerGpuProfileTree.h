#pragma once

// editor(profile_gpu) (#2224): one rendered frame's GPU work as a tree of
// passes, from the payload UE 5.9's GPU profiler hands a capture callback.
//
// The payload is the JSON array FProfile::AppendJsonEntries writes
// (RHI/Private/GPUProfiler.cpp), as UE 5.9's GPUProfiler.h and its
// PerfToolset's GpuProfilerToolset.h describe it. One entry per node:
//
//   { "EventName": "...", "FullPath": "...", "GPUDurationMs": float,
//     "Depth": int, "Queue": "..." }
//
// Entries are a pre-order depth-first walk of each queue, queues one after
// another, and a queue's root is its Depth 0 entry. Kept apart from the
// handler so the automation test can feed it a fixture without a GPU.

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace MCPGpuProfile
{
	struct FNode
	{
		FString Name;
		FString Path;
		FString Queue;
		double InclusiveMs = 0.0;
		int32 Depth = 0;
		TArray<int32> Children;
	};

	struct FOptions
	{
		/** A pass below this (and everything under it) is dropped; queue roots stay. */
		double MinInclusiveMs = 0.05;
		/** Deepest level kept, counting the queue root as 0. Negative keeps every level. */
		int32 MaxDepth = -1;
		/** Rows in topPasses. */
		int32 TopPasses = 20;
	};

	inline double ExclusiveMs(const TArray<FNode>& Nodes, const FNode& Node)
	{
		double Sum = 0.0;
		for (const int32 Child : Node.Children) Sum += Nodes[Child].InclusiveMs;
		return FMath::Max(0.0, Node.InclusiveMs - Sum);
	}

	inline TSharedPtr<FJsonObject> NodeJson(const TArray<FNode>& Nodes, int32 Index, const FOptions& Options, int32& OutKept)
	{
		const FNode& Node = Nodes[Index];
		TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
		Out->SetStringField(TEXT("name"), Node.Name);
		if (!Node.Path.IsEmpty()) Out->SetStringField(TEXT("path"), Node.Path);
		Out->SetNumberField(TEXT("inclusiveMs"), Node.InclusiveMs);
		Out->SetNumberField(TEXT("exclusiveMs"), ExclusiveMs(Nodes, Node));
		++OutKept;
		TArray<TSharedPtr<FJsonValue>> Children;
		int32 Culled = 0;
		for (const int32 Child : Node.Children)
		{
			const FNode& C = Nodes[Child];
			if (C.InclusiveMs < Options.MinInclusiveMs || (Options.MaxDepth >= 0 && C.Depth > Options.MaxDepth))
			{
				++Culled;
				continue;
			}
			Children.Add(MakeShared<FJsonValueObject>(NodeJson(Nodes, Child, Options, OutKept)));
		}
		if (Children.Num() > 0) Out->SetArrayField(TEXT("children"), Children);
		if (Culled > 0) Out->SetNumberField(TEXT("culledChildren"), Culled);
		return Out;
	}

	/**
	 * Build the answer from the profiler's payload: queues (each a tree of
	 * {name, path, inclusiveMs, exclusiveMs, children}), topPasses by
	 * exclusive time across every queue, and counts. Null with OutError set
	 * when the payload is not the array this expects.
	 */
	inline TSharedPtr<FJsonObject> Build(const FString& Payload, const FOptions& Options, FString& OutError)
	{
		TArray<TSharedPtr<FJsonValue>> Entries;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Payload);
		if (!FJsonSerializer::Deserialize(Reader, Entries))
		{
			OutError = FString::Printf(TEXT("The GPU profiler's payload is not a JSON array (%d characters)"), Payload.Len());
			return nullptr;
		}

		TArray<FNode> Nodes;
		TArray<int32> Roots;
		TArray<int32> Stack;
		int32 Skipped = 0;
		for (const TSharedPtr<FJsonValue>& Value : Entries)
		{
			const TSharedPtr<FJsonObject> Entry = Value.IsValid() ? Value->AsObject() : nullptr;
			double Depth = 0.0;
			if (!Entry.IsValid() || !Entry->TryGetNumberField(TEXT("Depth"), Depth) || Depth < 0.0)
			{
				++Skipped;
				continue;
			}
			FNode Node;
			Entry->TryGetStringField(TEXT("EventName"), Node.Name);
			Entry->TryGetStringField(TEXT("FullPath"), Node.Path);
			Entry->TryGetStringField(TEXT("Queue"), Node.Queue);
			Entry->TryGetNumberField(TEXT("GPUDurationMs"), Node.InclusiveMs);
			Node.Depth = static_cast<int32>(Depth);
			const int32 Index = Nodes.Add(MoveTemp(Node));

			// Pre-order: the parent is the nearest open node one level up in the same queue.
			while (Stack.Num() > 0 && (Nodes[Stack.Last()].Depth >= Nodes[Index].Depth || Nodes[Stack.Last()].Queue != Nodes[Index].Queue))
			{
				Stack.Pop();
			}
			if (Stack.Num() == 0)
			{
				Roots.Add(Index);
			}
			else
			{
				Nodes[Stack.Last()].Children.Add(Index);
			}
			Stack.Add(Index);
		}

		TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> Queues;
		int32 Kept = 0;
		double FrameMs = 0.0;
		for (const int32 Root : Roots)
		{
			TSharedPtr<FJsonObject> Queue = NodeJson(Nodes, Root, Options, Kept);
			const FString QueueName = Nodes[Root].Queue.IsEmpty() ? Nodes[Root].Name : Nodes[Root].Queue;
			Queue->SetStringField(TEXT("queue"), QueueName);
			Queues.Add(MakeShared<FJsonValueObject>(Queue));
			FrameMs = FMath::Max(FrameMs, Nodes[Root].InclusiveMs);
		}
		Out->SetArrayField(TEXT("queues"), Queues);

		// Leaf-heavy passes are what gate a frame; exclusive time finds them under any parent.
		TArray<int32> Ranked;
		for (int32 Index = 0; Index < Nodes.Num(); ++Index)
		{
			if (Nodes[Index].Depth > 0) Ranked.Add(Index);
		}
		Ranked.Sort([&Nodes](int32 A, int32 B) { return ExclusiveMs(Nodes, Nodes[A]) > ExclusiveMs(Nodes, Nodes[B]); });
		TArray<TSharedPtr<FJsonValue>> Top;
		for (int32 Rank = 0; Rank < Ranked.Num() && Rank < FMath::Max(0, Options.TopPasses); ++Rank)
		{
			const FNode& Node = Nodes[Ranked[Rank]];
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("name"), Node.Name);
			if (!Node.Path.IsEmpty()) Row->SetStringField(TEXT("path"), Node.Path);
			Row->SetStringField(TEXT("queue"), Node.Queue);
			Row->SetNumberField(TEXT("exclusiveMs"), ExclusiveMs(Nodes, Node));
			Row->SetNumberField(TEXT("inclusiveMs"), Node.InclusiveMs);
			Row->SetNumberField(TEXT("depth"), Node.Depth);
			Top.Add(MakeShared<FJsonValueObject>(Row));
		}
		Out->SetArrayField(TEXT("topPasses"), Top);
		Out->SetNumberField(TEXT("gpuFrameMs"), FrameMs);
		Out->SetNumberField(TEXT("passCount"), Nodes.Num());
		Out->SetNumberField(TEXT("passesShown"), Kept);
		Out->SetNumberField(TEXT("minInclusiveMs"), Options.MinInclusiveMs);
		if (Skipped > 0) Out->SetNumberField(TEXT("skippedEntries"), Skipped);
		return Out;
	}
}
