// SoundCue node-graph authoring for the audio category.
//
// USoundCue is a tree of USoundNode objects rooted at FirstNode. Nodes are made
// with ConstructSoundNode<T> (which also creates the paired editor graph node, so
// the AudioEditor module must be loaded), wired via each node's ChildNodes array,
// then synced to the editor graph with LinkGraphNodesFromSoundNodes. Nodes are
// addressed by their object name, which is unique within the cue.

#include "AudioHandlers.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "HandlerAssetCreate.h"
#include "HandlerJsonProperty.h"
#include "AudioHandlers_Internal.h"
#include "EditorScriptingUtilities/Public/EditorAssetLibrary.h"
#include "Factories/SoundCueFactoryNew.h"

#include "Sound/SoundCue.h"
#include "Sound/SoundNode.h"
#include "Sound/SoundNodeWavePlayer.h"
#include "Sound/SoundNodeMixer.h"
#include "Sound/SoundNodeRandom.h"
#include "Sound/SoundNodeModulator.h"
#include "Sound/SoundNodeAttenuation.h"
#include "Sound/SoundNodeLooping.h"
#include "Sound/SoundNodeConcatenator.h"
#include "Sound/SoundNodeDelay.h"
#include "Sound/SoundNodeSwitch.h"
#include "Sound/SoundWave.h"

namespace
{
	USoundNode* FindSoundCueNodeByName(USoundCue* Cue, const FString& NodeName)
	{
		for (USoundNode* N : Cue->AllNodes)
		{
			if (N && N->GetName() == NodeName) return N;
		}
		return nullptr;
	}

	FString NodeTypeLabel(USoundNode* N)
	{
		return N ? N->GetClass()->GetName() : FString();
	}

	/** Construct a cue node by friendly type name. Returns null for unknown types. */
	USoundNode* ConstructCueNodeOfType(USoundCue* Cue, const FString& TypeLower)
	{
		if (TypeLower == TEXT("wave_player"))  return Cue->ConstructSoundNode<USoundNodeWavePlayer>();
		if (TypeLower == TEXT("mixer"))        return Cue->ConstructSoundNode<USoundNodeMixer>();
		if (TypeLower == TEXT("random"))       return Cue->ConstructSoundNode<USoundNodeRandom>();
		if (TypeLower == TEXT("modulator"))    return Cue->ConstructSoundNode<USoundNodeModulator>();
		if (TypeLower == TEXT("attenuation"))  return Cue->ConstructSoundNode<USoundNodeAttenuation>();
		if (TypeLower == TEXT("looping"))      return Cue->ConstructSoundNode<USoundNodeLooping>();
		if (TypeLower == TEXT("concatenator")) return Cue->ConstructSoundNode<USoundNodeConcatenator>();
		if (TypeLower == TEXT("delay"))        return Cue->ConstructSoundNode<USoundNodeDelay>();
		if (TypeLower == TEXT("switch"))       return Cue->ConstructSoundNode<USoundNodeSwitch>();
		return nullptr;
	}

	/** As above, with a single-input node given its one slot, as the editor does. */
	USoundNode* ConstructCueNode(USoundCue* Cue, const FString& TypeLower)
	{
		USoundNode* Node = ConstructCueNodeOfType(Cue, MCPAudio::NormalizeCueNodeType(TypeLower));
		MCPAudio::EnsureSingleSlot(Node);
		return Node;
	}

	void ApplyNodeProps(USoundNode* Node, const TSharedPtr<FJsonObject>& O)
	{
		const TSharedPtr<FJsonObject>* PropsObj = nullptr;
		if (O.IsValid() && TryGetObjectParam(O, TEXT("properties"), PropsObj) && PropsObj)
		{
			for (const auto& Pair : (*PropsObj)->Values)
			{
				FString E;
				MCPJsonProperty::SetDottedPropertyFromJson(Node, FString(*Pair.Key), Pair.Value, E);
			}
		}
	}
}

TSharedPtr<FJsonValue> FAudioHandlers::SoundCueAddNode(const TSharedPtr<FJsonObject>& Params)
{
	FString CuePath, NodeType;
	if (auto Err = RequireString(Params, TEXT("cuePath"), CuePath)) return Err;
	if (auto Err = RequireString(Params, TEXT("nodeType"), NodeType)) return Err;
	// Read before the asset load can fail (#1057).
	const FString WavePath = OptionalString(Params, TEXT("soundWavePath"));
	const bool bHasProperties = HasParam(Params, TEXT("properties"));

	USoundCue* Cue = LoadAssetByPath<USoundCue>(CuePath);
	if (!Cue) return MCPAssetLoadError(CuePath, TEXT("SoundCue"));

	const FString T = NodeType.ToLower();
	USoundNode* Node = ConstructCueNode(Cue, T);
	if (!Node) return MCPError(TEXT("Unknown nodeType, or AudioEditor module not loaded. Types: wave_player, mixer, random, modulator, attenuation, looping, concatenator, delay, switch."));

	if (USoundNodeWavePlayer* WP = Cast<USoundNodeWavePlayer>(Node))
	{
		if (!WavePath.IsEmpty())
		{
			if (USoundWave* Wave = LoadAssetByPath<USoundWave>(WavePath))
			{
				WP->SetSoundWave(Wave);
			}
		}
	}

	if (bHasProperties)
	{
		ApplyNodeProps(Node, Params);
	}
	auto Res = MCPSuccess();
	MCPSetCreated(Res);
	MCPAudio::SaveAndNote(Res, { Cue });
	Res->SetStringField(TEXT("cuePath"), CuePath);
	Res->SetStringField(TEXT("nodeId"), Node->GetName());
	Res->SetStringField(TEXT("nodeType"), NodeType);
	Res->SetNumberField(TEXT("maxChildren"), Node->GetMaxChildNodes());

	// The node this call constructed has no parent and no children yet - cue
	// wiring is a separate soundcue_connect call - so soundcue_remove_node takes
	// out exactly what was put in, with no edges to lose.
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("cuePath"), CuePath);
	Payload->SetStringField(TEXT("nodeId"), Node->GetName());
	MCPSetRollback(Res, TEXT("soundcue_remove_node"), Payload);
	Res->SetBoolField(TEXT("rollbackLossy"), false);
	return MCPResult(Res);
}

TSharedPtr<FJsonValue> FAudioHandlers::SoundCueConnect(const TSharedPtr<FJsonObject>& Params)
{
	FString CuePath, ChildNodeId;
	if (auto Err = RequireString(Params, TEXT("cuePath"), CuePath)) return Err;
	if (auto Err = RequireString(Params, TEXT("childNodeId"), ChildNodeId)) return Err;
	// Read before the asset load can fail (#1057).
	const FString ParentNodeId = OptionalString(Params, TEXT("parentNodeId"));
	const bool bHasChildIndex = HasParam(Params, TEXT("childIndex"));
	const int32 RequestedChildIndex = OptionalInt(Params, TEXT("childIndex"), 0);

	USoundCue* Cue = LoadAssetByPath<USoundCue>(CuePath);
	if (!Cue) return MCPAssetLoadError(CuePath, TEXT("SoundCue"));

	USoundNode* Child = FindSoundCueNodeByName(Cue, ChildNodeId);
	if (!Child) return MCPError(FString::Printf(TEXT("Child node '%s' not found in cue."), *ChildNodeId));

	// What the rollback has to put back, captured before anything moves.
	FString PreviousRootId;
	int32 PriorLinksToParent = 0;

	if (ParentNodeId.IsEmpty())
	{
		// No parent -> this node becomes the cue root.
		if (Cue->FirstNode) PreviousRootId = Cue->FirstNode->GetName();
		Cue->FirstNode = Child;
	}
	else
	{
		USoundNode* Parent = FindSoundCueNodeByName(Cue, ParentNodeId);
		if (!Parent) return MCPError(FString::Printf(TEXT("Parent node '%s' not found in cue."), *ParentNodeId));

		// soundcue_disconnect detaches a child from EVERY slot it occupies under
		// the named parent, so a child that was already there loses those links
		// too when the rollback runs. Count them so the result can say so.
		for (USoundNode* Existing : Parent->ChildNodes)
		{
			if (Existing == Child) ++PriorLinksToParent;
		}

		FString PlaceError;
		if (!MCPAudio::PlaceCueChild(Parent, Child, bHasChildIndex, RequestedChildIndex, PlaceError))
		{
			return MCPError(PlaceError);
		}
		MCPAudio::SyncPerInputArrays(Parent);
	}

	Cue->LinkGraphNodesFromSoundNodes();
	Cue->PostEditChange();
	auto Res = MCPSuccess();
	MCPSetUpdated(Res);
	MCPAudio::SaveAndNote(Res, { Cue });
	Res->SetStringField(TEXT("cuePath"), CuePath);
	Res->SetStringField(TEXT("parentNodeId"), ParentNodeId);
	Res->SetStringField(TEXT("childNodeId"), ChildNodeId);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("cuePath"), CuePath);
	if (ParentNodeId.IsEmpty())
	{
		Res->SetStringField(TEXT("previousRoot"), PreviousRootId);
		if (!PreviousRootId.IsEmpty())
		{
			// Rooting is a single pointer, so rooting the previous node again is
			// the exact inverse of rooting this one.
			Payload->SetStringField(TEXT("childNodeId"), PreviousRootId);
			MCPSetRollback(Res, TEXT("soundcue_connect"), Payload);
		}
		else
		{
			// The cue had no root before, and clearRoot is how soundcue_disconnect
			// puts it back to none.
			Payload->SetBoolField(TEXT("clearRoot"), true);
			MCPSetRollback(Res, TEXT("soundcue_disconnect"), Payload);
		}
		Res->SetBoolField(TEXT("rollbackLossy"), false);
	}
	else
	{
		Payload->SetStringField(TEXT("childNodeId"), ChildNodeId);
		Payload->SetStringField(TEXT("parentNodeId"), ParentNodeId);
		MCPSetRollback(Res, TEXT("soundcue_disconnect"), Payload);
		Res->SetBoolField(TEXT("rollbackLossy"), PriorLinksToParent > 0);
		if (PriorLinksToParent > 0)
		{
			Res->SetStringField(TEXT("rollbackNote"), FString::Printf(
				TEXT("'%s' was already a child of '%s' in %d other slot(s) before this call, and audio(cue_disconnect) detaches it from ")
				TEXT("every slot under that parent, so the rollback removes those links as well as the one added here. ")
				TEXT("Re-add them with audio(cue_connect) using the childIndex each one held."),
				*ChildNodeId, *ParentNodeId, PriorLinksToParent));
		}
	}
	return MCPResult(Res);
}

TSharedPtr<FJsonValue> FAudioHandlers::SoundCueGetGraph(const TSharedPtr<FJsonObject>& Params)
{
	FString CuePath;
	if (auto Err = RequireString(Params, TEXT("cuePath"), CuePath)) return Err;

	USoundCue* Cue = LoadAssetByPath<USoundCue>(CuePath);
	if (!Cue) return MCPAssetLoadError(CuePath, TEXT("SoundCue"));

	TArray<TSharedPtr<FJsonValue>> Nodes;
	for (USoundNode* N : Cue->AllNodes)
	{
		if (!N) continue;
		TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("nodeId"), N->GetName());
		O->SetStringField(TEXT("type"), NodeTypeLabel(N));
		TArray<TSharedPtr<FJsonValue>> Children;
		for (USoundNode* C : N->ChildNodes)
		{
			Children.Add(MakeShared<FJsonValueString>(C ? C->GetName() : TEXT("(empty)")));
		}
		O->SetArrayField(TEXT("children"), Children);
		Nodes.Add(MakeShared<FJsonValueObject>(O));
	}

	auto Res = MCPSuccess();
	Res->SetStringField(TEXT("cuePath"), CuePath);
	Res->SetStringField(TEXT("root"), Cue->FirstNode ? Cue->FirstNode->GetName() : TEXT(""));
	Res->SetArrayField(TEXT("nodes"), Nodes);
	Res->SetNumberField(TEXT("count"), Nodes.Num());
	return MCPResult(Res);
}

// One-shot declarative authoring: create a SoundCue and stamp its whole node tree
// from a single JSON spec.
//
//   name, packagePath?, onConflict?
//   nodes:       [ { id, type, soundWavePath?, properties?: {field: value} } ]
//   connections: [ { parent, child, index? } ]   (parent omitted/empty => child is root)
//   root:        <nodeId>   (optional explicit root; else inferred from a parentless connection)
//
// Every element reports its own success. The cue is linked and saved at the end.
TSharedPtr<FJsonValue> FAudioHandlers::SoundCueAuthor(const TSharedPtr<FJsonObject>& Params)
{
	FString Name;
	if (auto Err = RequireString(Params, TEXT("name"), Name)) return Err;
	const FString PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game/Audio/SoundCues"));
	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));

	USoundCueFactoryNew* Factory = NewObject<USoundCueFactoryNew>();
	auto Created = MCPCreateAssetIdempotent<USoundCue>(Name, PackagePath, OnConflict, TEXT("SoundCue"), Factory);
	if (Created.EarlyReturn) return Created.EarlyReturn;
	USoundCue* Cue = Created.Asset;

	int32 Errors = 0;
	TArray<TSharedPtr<FJsonValue>> Diag;
	auto Note = [&Diag](const FString& Kind, const FString& Ref, bool bOkFlag, const FString& Msg)
	{
		TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("kind"), Kind);
		O->SetStringField(TEXT("ref"), Ref);
		O->SetBoolField(TEXT("ok"), bOkFlag);
		if (!Msg.IsEmpty()) O->SetStringField(TEXT("error"), Msg);
		Diag.Add(MakeShared<FJsonValueObject>(O));
	};

	// 1. Nodes (localId -> USoundNode*).
	TMap<FString, USoundNode*> NodeMap;
	TArray<TPair<USoundNode*, TSharedPtr<FJsonObject>>> PendingProps;
	const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
	if (TryGetArrayParam(Params, TEXT("nodes"), Nodes) && Nodes)
	{
		for (const TSharedPtr<FJsonValue>& E : *Nodes)
		{
			const TSharedPtr<FJsonObject> O = E->AsObject();
			if (!O.IsValid()) continue;
			const FString Id = O->GetStringField(TEXT("id"));
			const FString Type = O->GetStringField(TEXT("type")).ToLower();
			USoundNode* Node = ConstructCueNode(Cue, Type);
			if (!Node) { Errors++; Note(TEXT("node"), Id, false, FString::Printf(TEXT("unknown type '%s'"), *Type)); continue; }

			if (USoundNodeWavePlayer* WP = Cast<USoundNodeWavePlayer>(Node))
			{
				FString WavePath;
				if (O->TryGetStringField(TEXT("soundWavePath"), WavePath) && !WavePath.IsEmpty())
				{
					if (USoundWave* Wave = LoadAssetByPath<USoundWave>(WavePath))
					{
						WP->SetSoundWave(Wave);
					}
				}
			}
			// Properties wait until the node is wired (#2272): a Mixer grows
			// InputVolume on every input inserted, so volumes set first doubled.
			PendingProps.Emplace(Node, O);
			NodeMap.Add(Id, Node);
			Note(TEXT("node"), Id, true, TEXT(""));
		}
	}

	// 2. Connections.
	const TArray<TSharedPtr<FJsonValue>>* Conns = nullptr;
	if (TryGetArrayParam(Params, TEXT("connections"), Conns) && Conns)
	{
		for (const TSharedPtr<FJsonValue>& E : *Conns)
		{
			const TSharedPtr<FJsonObject> O = E->AsObject();
			if (!O.IsValid()) continue;
			const FString ChildId = O->GetStringField(TEXT("child"));
			FString ParentId; O->TryGetStringField(TEXT("parent"), ParentId);
			const FString Ref = (ParentId.IsEmpty() ? TEXT("root") : *ParentId) + FString(TEXT(" -> ")) + ChildId;

			USoundNode** Child = NodeMap.Find(ChildId);
			if (!Child) { Errors++; Note(TEXT("connection"), Ref, false, TEXT("no such child")); continue; }

			if (ParentId.IsEmpty() || ParentId == TEXT("root"))
			{
				Cue->FirstNode = *Child;
				Note(TEXT("connection"), Ref, true, TEXT(""));
				continue;
			}
			USoundNode** Parent = NodeMap.Find(ParentId);
			if (!Parent) { Errors++; Note(TEXT("connection"), Ref, false, TEXT("no such parent")); continue; }

			const bool bHasIndex = O->HasField(TEXT("index"));
			FString PlaceError;
			if (!MCPAudio::PlaceCueChild(*Parent, *Child, bHasIndex, bHasIndex ? (int32)O->GetNumberField(TEXT("index")) : 0, PlaceError))
			{
				Errors++; Note(TEXT("connection"), Ref, false, PlaceError);
				continue;
			}
			Note(TEXT("connection"), Ref, true, TEXT(""));
		}
	}

	// Per-input arrays match the inputs wired, then each node's own fields land.
	for (const TPair<FString, USoundNode*>& Pair : NodeMap) MCPAudio::SyncPerInputArrays(Pair.Value);
	for (const TPair<USoundNode*, TSharedPtr<FJsonObject>>& Pending : PendingProps)
	{
		ApplyNodeProps(Pending.Key, Pending.Value);
		MCPAudio::SyncPerInputArrays(Pending.Key);
	}

	// 3. Explicit root override.
	FString RootId;
	if (TryGetStringParam(Params, TEXT("root"), RootId) && !RootId.IsEmpty())
	{
		if (USoundNode** Root = NodeMap.Find(RootId))
		{
			Cue->FirstNode = *Root;
		}
	}

	Cue->LinkGraphNodesFromSoundNodes();
	Cue->PostEditChange();
	auto Res = MCPSuccess();
	MCPSetCreated(Res);
	MCPAudio::SaveAndNote(Res, { Cue });
	Res->SetStringField(TEXT("path"), Cue->GetPathName());
	Res->SetStringField(TEXT("root"), Cue->FirstNode ? Cue->FirstNode->GetName() : TEXT(""));
	Res->SetNumberField(TEXT("nodes"), NodeMap.Num());
	Res->SetNumberField(TEXT("errors"), Errors);
	Res->SetArrayField(TEXT("elements"), Diag);
	MCPSetDeleteAssetRollback(Res, Cue->GetPathName());
	return MCPResult(Res);
}

// soundcue_set_node_properties (#2272): set fields on a node already in the
// cue, by name, and read each back. Every key is checked before anything is
// written, and the rollback puts each top-level field back as export text.
TSharedPtr<FJsonValue> FAudioHandlers::SoundCueSetNodeProperties(const TSharedPtr<FJsonObject>& Params)
{
	FString CuePath, NodeId;
	if (auto Err = RequireString(Params, TEXT("cuePath"), CuePath)) return Err;
	if (auto Err = RequireString(Params, TEXT("nodeId"), NodeId)) return Err;
	const TSharedPtr<FJsonObject>* PropsObj = nullptr;
	if (!TryGetObjectParam(Params, TEXT("properties"), PropsObj) || !PropsObj || (*PropsObj)->Values.Num() == 0)
	{
		return MCPError(TEXT("properties must be a non-empty object of {field: value}"));
	}

	USoundCue* Cue = LoadAssetByPath<USoundCue>(CuePath);
	if (!Cue) return MCPAssetLoadError(CuePath, TEXT("SoundCue"));
	USoundNode* Node = FindSoundCueNodeByName(Cue, NodeId);
	if (!Node)
	{
		TArray<FString> Names;
		for (USoundNode* N : Cue->AllNodes) if (N) Names.Add(N->GetName());
		return MCPError(FString::Printf(TEXT("Node '%s' not found in cue. Nodes: [%s]"), *NodeId, *FString::Join(Names, TEXT(", "))));
	}

	TMap<FString, FString> Previous;
	for (const auto& Pair : (*PropsObj)->Values)
	{
		FString Top(*Pair.Key);
		Top.Split(TEXT("."), &Top, nullptr);
		FString Bracket;
		Top.Split(TEXT("["), &Top, &Bracket);
		FProperty* Prop = Node->GetClass()->FindPropertyByName(FName(*Top));
		if (!Prop)
		{
			TArray<FString> Fields;
			for (TFieldIterator<FProperty> It(Node->GetClass()); It; ++It)
			{
				if (It->HasAnyPropertyFlags(CPF_Edit) && It->GetOwnerClass() != UObject::StaticClass()) Fields.Add(It->GetName());
			}
			return MCPError(FString::Printf(TEXT("%s has no field '%s'. Editable fields: [%s]"), *Node->GetClass()->GetName(), *Top, *FString::Join(Fields, TEXT(", "))));
		}
		if (!Previous.Contains(Top))
		{
			FString Text;
			Prop->ExportTextItem_Direct(Text, Prop->ContainerPtrToValuePtr<void>(Node), nullptr, Node, PPF_None);
			Previous.Add(Top, Text);
		}
	}

	Cue->Modify();
	Node->Modify();
	TArray<FString> Failed;
	for (const auto& Pair : (*PropsObj)->Values)
	{
		FString E;
		if (!MCPJsonProperty::SetDottedPropertyFromJson(Node, FString(*Pair.Key), Pair.Value, E)) Failed.Add(FString::Printf(TEXT("%s: %s"), *Pair.Key, *E));
	}
	FPropertyChangedEvent Changed(nullptr);
	Node->PostEditChangeProperty(Changed);
	const int32 Resized = MCPAudio::SyncPerInputArrays(Node);
	Cue->PostEditChange();
	Cue->MarkPackageDirty();

	auto Res = MCPSuccess();
	auto Values = MakeShared<FJsonObject>();
	for (const auto& Pair : Previous)
	{
		FProperty* Prop = Node->GetClass()->FindPropertyByName(FName(*Pair.Key));
		FString Text;
		Prop->ExportTextItem_Direct(Text, Prop->ContainerPtrToValuePtr<void>(Node), nullptr, Node, PPF_None);
		Values->SetStringField(Pair.Key, Text);
	}
	Res->SetStringField(TEXT("cuePath"), CuePath);
	Res->SetStringField(TEXT("nodeId"), NodeId);
	Res->SetStringField(TEXT("nodeClass"), Node->GetClass()->GetName());
	Res->SetObjectField(TEXT("values"), Values);
	Res->SetNumberField(TEXT("inputs"), Node->ChildNodes.Num());
	if (Resized) Res->SetBoolField(TEXT("perInputArraysResized"), true);
	if (Failed.Num())
	{
		Res->SetBoolField(TEXT("success"), false);
		Res->SetStringField(TEXT("error"), FString::Printf(TEXT("Some fields were not set: %s"), *FString::Join(Failed, TEXT("; "))));
	}
	else
	{
		MCPSetUpdated(Res);
	}
	MCPAudio::SaveAndNote(Res, { Cue });

	auto PrevObj = MakeShared<FJsonObject>();
	for (const auto& Pair : Previous) PrevObj->SetStringField(Pair.Key, Pair.Value);
	auto Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("cuePath"), CuePath);
	Payload->SetStringField(TEXT("nodeId"), NodeId);
	Payload->SetObjectField(TEXT("properties"), PrevObj);
	MCPSetRollback(Res, TEXT("soundcue_set_node_properties"), Payload);
	return MCPResult(Res);
}
