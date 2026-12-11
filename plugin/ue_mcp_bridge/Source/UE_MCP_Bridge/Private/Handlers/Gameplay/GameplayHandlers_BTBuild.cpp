// gameplay(build_behavior_tree) (#1899): a blackboard and a whole behavior tree
// from one declarative spec, instead of create_blackboard, a call per key,
// create_behavior_tree and a call per node. It drives the same handlers those
// calls reach (add_blackboard_key, add_bt_node, ...), so every node gets the
// same validation, PostEditChangeProperty and blackboard key resolution, and it
// runs them inside one transaction. Registration stays in GameplayHandlers.cpp.

#include "GameplayHandlers.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "ScopedTransaction.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BlackboardData.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

namespace
{
	/** A sub-handler's answer as an object, or why it failed. */
	bool MCPBTBuildOk(const TSharedPtr<FJsonValue>& Answer, TSharedPtr<FJsonObject>& Out, FString& OutError)
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		if (!Answer.IsValid() || !Answer->TryGetObject(Obj) || !Obj || !Obj->IsValid())
		{
			OutError = TEXT("no answer");
			return false;
		}
		Out = *Obj;
		bool bSuccess = true;
		if (Out->TryGetBoolField(TEXT("success"), bSuccess) && !bSuccess)
		{
			if (!Out->TryGetStringField(TEXT("error"), OutError)) OutError = TEXT("failed");
			return false;
		}
		return true;
	}

	void MCPBTBuildSplitPath(const FString& AssetPath, FString& OutFolder, FString& OutName)
	{
		FString Path = AssetPath;
		int32 Dot = INDEX_NONE;
		if (Path.FindLastChar(TEXT('.'), Dot)) Path = Path.Left(Dot);
		int32 Slash = INDEX_NONE;
		Path.FindLastChar(TEXT('/'), Slash);
		OutFolder = Slash > 0 ? Path.Left(Slash) : TEXT("/Game/AI");
		OutName = Slash >= 0 ? Path.Mid(Slash + 1) : Path;
	}

	struct FMCPBTBuildState
	{
		FString AssetPath;
		TArray<TSharedPtr<FJsonValue>> Created;
		FString Error;
		/** gameplay(add_bt_node), handed in because it is a private member of FGameplayHandlers. */
		TSharedPtr<FJsonValue> (*AddNode)(const TSharedPtr<FJsonObject>&) = nullptr;
	};

	/** Adds one node (and its decorators, services and children) under ParentGuid. False with State.Error on the first failure. */
	bool MCPBTBuildNode(FMCPBTBuildState& State, const TSharedPtr<FJsonObject>& Spec, const FString& ParentGuid,
		const FString& Category, const FString& Where)
	{
		FString NodeClass;
		if (!Spec.IsValid() || !Spec->TryGetStringField(TEXT("class"), NodeClass) || NodeClass.IsEmpty())
		{
			State.Error = FString::Printf(TEXT("%s: class is required (e.g. BTComposite_Selector, BTTask_MoveTo)"), *Where);
			return false;
		}
		TSharedPtr<FJsonObject> Call = MakeShared<FJsonObject>();
		Call->SetStringField(TEXT("assetPath"), State.AssetPath);
		Call->SetStringField(TEXT("nodeClass"), NodeClass);
		Call->SetStringField(TEXT("parent"), ParentGuid);
		if (!Category.IsEmpty()) Call->SetStringField(TEXT("nodeCategory"), Category);
		FString Name;
		if (Spec->TryGetStringField(TEXT("name"), Name) && !Name.IsEmpty()) Call->SetStringField(TEXT("nodeName"), Name);
		const TSharedPtr<FJsonObject>* Props = nullptr;
		if (Spec->TryGetObjectField(TEXT("properties"), Props) && Props) Call->SetObjectField(TEXT("properties"), *Props);
		const TSharedPtr<FJsonObject>* Keys = nullptr;
		if (Spec->TryGetObjectField(TEXT("keys"), Keys) && Keys) Call->SetObjectField(TEXT("blackboardKeys"), *Keys);

		TSharedPtr<FJsonObject> Answer;
		FString Err;
		if (!MCPBTBuildOk(State.AddNode(Call), Answer, Err))
		{
			State.Error = FString::Printf(TEXT("%s (%s): %s"), *Where, *NodeClass, *Err);
			return false;
		}
		const FString Guid = Answer->GetStringField(TEXT("guid"));
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("at"), Where);
		Row->SetStringField(TEXT("class"), Answer->GetStringField(TEXT("class")));
		Row->SetStringField(TEXT("category"), Answer->GetStringField(TEXT("category")));
		Row->SetStringField(TEXT("guid"), Guid);
		if (!Name.IsEmpty()) Row->SetStringField(TEXT("name"), Name);
		State.Created.Add(MakeShared<FJsonValueObject>(Row));

		const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
		if (Spec->TryGetArrayField(TEXT("decorators"), List) && List)
		{
			for (int32 i = 0; i < List->Num(); ++i)
			{
				if (!MCPBTBuildNode(State, (*List)[i]->AsObject(), Guid, TEXT("decorator"), FString::Printf(TEXT("%s.decorators[%d]"), *Where, i))) return false;
			}
		}
		if (Spec->TryGetArrayField(TEXT("services"), List) && List)
		{
			for (int32 i = 0; i < List->Num(); ++i)
			{
				if (!MCPBTBuildNode(State, (*List)[i]->AsObject(), Guid, TEXT("service"), FString::Printf(TEXT("%s.services[%d]"), *Where, i))) return false;
			}
		}
		if (Spec->TryGetArrayField(TEXT("children"), List) && List)
		{
			for (int32 i = 0; i < List->Num(); ++i)
			{
				if (!MCPBTBuildNode(State, (*List)[i]->AsObject(), Guid, FString(), FString::Printf(TEXT("%s.children[%d]"), *Where, i))) return false;
			}
		}
		return true;
	}
}

TSharedPtr<FJsonValue> FGameplayHandlers::BuildBehaviorTree(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("blackboard"), TEXT("tree"), TEXT("onConflict") });
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	const TSharedPtr<FJsonObject>* TreeSpec = nullptr;
	if (!TryGetObjectParam(Params, TEXT("tree"), TreeSpec) || !TreeSpec || !TreeSpec->IsValid())
	{
		return MCPError(TEXT("tree is the root composite: {class, name?, decorators?, services?, properties?, keys?, children?}"));
	}
	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("replace")).ToLower();
	if (OnConflict != TEXT("replace") && OnConflict != TEXT("fail"))
	{
		return MCPError(TEXT("onConflict is replace (rebuild the tree under its root) or fail (refuse a tree that already has nodes)"));
	}
	const TSharedPtr<FJsonObject>* BBSpec = nullptr;
	const bool bHasBlackboard = TryGetObjectParam(Params, TEXT("blackboard"), BBSpec) && BBSpec && BBSpec->IsValid();

	FScopedTransaction Transaction(NSLOCTEXT("UEMCP", "BuildBehaviorTree", "Build Behavior Tree"));
	TSharedPtr<FJsonObject> Answer;
	FString Err;

	// The blackboard: created when missing, each key added when the blackboard lacks it.
	FString BlackboardPath;
	TArray<TSharedPtr<FJsonValue>> KeysAdded;
	TArray<TSharedPtr<FJsonValue>> KeysKept;
	if (bHasBlackboard)
	{
		if (!(*BBSpec)->TryGetStringField(TEXT("path"), BlackboardPath) || BlackboardPath.IsEmpty())
		{
			return MCPError(TEXT("blackboard.path is the BlackboardData asset to create or extend"));
		}
		FString Folder, Name;
		MCPBTBuildSplitPath(BlackboardPath, Folder, Name);
		UBlackboardData* BB = LoadObject<UBlackboardData>(nullptr, *(Folder / Name + TEXT(".") + Name));
		if (!BB)
		{
			TSharedPtr<FJsonObject> Create = MakeShared<FJsonObject>();
			Create->SetStringField(TEXT("name"), Name);
			Create->SetStringField(TEXT("packagePath"), Folder);
			if (!MCPBTBuildOk(CreateBlackboard(Create), Answer, Err)) return MCPError(FString::Printf(TEXT("blackboard: %s"), *Err));
			BB = LoadObject<UBlackboardData>(nullptr, *(Folder / Name + TEXT(".") + Name));
		}
		BlackboardPath = BB ? BB->GetPathName() : Folder / Name;
		const TArray<TSharedPtr<FJsonValue>>* Keys = nullptr;
		if ((*BBSpec)->TryGetArrayField(TEXT("keys"), Keys) && Keys)
		{
			for (int32 i = 0; i < Keys->Num(); ++i)
			{
				const TSharedPtr<FJsonObject> Key = (*Keys)[i]->AsObject();
				FString KeyName;
				if (!Key.IsValid() || !Key->TryGetStringField(TEXT("name"), KeyName) || KeyName.IsEmpty())
				{
					return MCPError(FString::Printf(TEXT("blackboard.keys[%d]: name is required"), i));
				}
				bool bExists = false;
				if (BB)
				{
					for (const FBlackboardEntry& Entry : BB->Keys) bExists |= Entry.EntryName == FName(*KeyName);
				}
				if (bExists)
				{
					KeysKept.Add(MakeShared<FJsonValueString>(KeyName));
					continue;
				}
				TSharedPtr<FJsonObject> Add = MakeShared<FJsonObject>();
				Add->SetStringField(TEXT("blackboardPath"), BlackboardPath);
				Add->SetStringField(TEXT("keyName"), KeyName);
				FString Text;
				if (Key->TryGetStringField(TEXT("type"), Text)) Add->SetStringField(TEXT("keyType"), Text);
				if (Key->TryGetStringField(TEXT("baseClass"), Text)) Add->SetStringField(TEXT("baseClass"), Text);
				if (Key->TryGetStringField(TEXT("enumType"), Text)) Add->SetStringField(TEXT("enumType"), Text);
				if (!MCPBTBuildOk(AddBlackboardKey(Add), Answer, Err)) return MCPError(FString::Printf(TEXT("blackboard.keys[%d] (%s): %s"), i, *KeyName, *Err));
				KeysAdded.Add(MakeShared<FJsonValueString>(KeyName));
			}
		}
	}

	// The tree: created with the blackboard when missing, else bound to it.
	FString Folder, Name;
	MCPBTBuildSplitPath(AssetPath, Folder, Name);
	const FString ObjectPath = Folder / Name + TEXT(".") + Name;
	bool bTreeCreated = false;
	if (!LoadObject<UBehaviorTree>(nullptr, *ObjectPath))
	{
		TSharedPtr<FJsonObject> Create = MakeShared<FJsonObject>();
		Create->SetStringField(TEXT("name"), Name);
		Create->SetStringField(TEXT("packagePath"), Folder);
		if (!BlackboardPath.IsEmpty()) Create->SetStringField(TEXT("blackboardPath"), BlackboardPath);
		if (!MCPBTBuildOk(CreateBehaviorTree(Create), Answer, Err)) return MCPError(FString::Printf(TEXT("tree asset: %s"), *Err));
		bTreeCreated = true;
	}
	else if (!BlackboardPath.IsEmpty())
	{
		TSharedPtr<FJsonObject> Bind = MakeShared<FJsonObject>();
		Bind->SetStringField(TEXT("behaviorTreePath"), ObjectPath);
		Bind->SetStringField(TEXT("blackboardPath"), BlackboardPath);
		if (!MCPBTBuildOk(SetBehaviorTreeBlackboard(Bind), Answer, Err)) return MCPError(FString::Printf(TEXT("binding the blackboard: %s"), *Err));
	}

	// What is under the root now goes, unless the caller asked to refuse an authored tree.
	TSharedPtr<FJsonObject> ListCall = MakeShared<FJsonObject>();
	ListCall->SetStringField(TEXT("assetPath"), ObjectPath);
	FString RootGuid = TEXT("root");
	int32 Removed = 0;
	if (MCPBTBuildOk(ListBTGraphNodes(ListCall), Answer, Err))
	{
		FString Found;
		if (Answer->TryGetStringField(TEXT("rootGuid"), Found) && !Found.IsEmpty()) RootGuid = Found;
		TArray<FString> UnderRoot;
		const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
		if (Answer->TryGetArrayField(TEXT("nodes"), Nodes) && Nodes)
		{
			for (const TSharedPtr<FJsonValue>& V : *Nodes)
			{
				const TSharedPtr<FJsonObject> N = V->AsObject();
				if (N.IsValid() && N->GetStringField(TEXT("parentGuid")) == RootGuid && N->GetStringField(TEXT("guid")) != RootGuid)
				{
					UnderRoot.Add(N->GetStringField(TEXT("guid")));
				}
			}
		}
		if (UnderRoot.Num() > 0 && OnConflict == TEXT("fail"))
		{
			return MCPError(FString::Printf(TEXT("%s already has %d node(s) under its root; onConflict=replace rebuilds it"), *ObjectPath, UnderRoot.Num()));
		}
		for (const FString& Guid : UnderRoot)
		{
			TSharedPtr<FJsonObject> Remove = MakeShared<FJsonObject>();
			Remove->SetStringField(TEXT("assetPath"), ObjectPath);
			Remove->SetStringField(TEXT("node"), Guid);
			if (!MCPBTBuildOk(RemoveBTNode(Remove), Answer, Err)) return MCPError(FString::Printf(TEXT("clearing the old tree: %s"), *Err));
			++Removed;
		}
	}

	FMCPBTBuildState State;
	State.AssetPath = ObjectPath;
	State.AddNode = &FGameplayHandlers::AddBTNode;
	if (!MCPBTBuildNode(State, *TreeSpec, RootGuid, FString(), TEXT("tree")))
	{
		return MCPError(FString::Printf(TEXT("%s. Nothing after it was added; the tree is left as built so far, and editor(undo) reverts the whole call."), *State.Error));
	}

	TSharedPtr<FJsonObject> ReadCall = MakeShared<FJsonObject>();
	ReadCall->SetStringField(TEXT("assetPath"), ObjectPath);
	ReadCall->SetBoolField(TEXT("includeProperties"), true);
	TSharedPtr<FJsonObject> Graph;
	MCPBTBuildOk(ReadBehaviorTreeGraph(ReadCall), Graph, Err);

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("assetPath"), ObjectPath);
	Result->SetBoolField(TEXT("treeCreated"), bTreeCreated);
	if (!BlackboardPath.IsEmpty())
	{
		Result->SetStringField(TEXT("blackboardPath"), BlackboardPath);
		Result->SetArrayField(TEXT("keysAdded"), KeysAdded);
		Result->SetArrayField(TEXT("keysKept"), KeysKept);
	}
	Result->SetNumberField(TEXT("removedFromRoot"), Removed);
	Result->SetNumberField(TEXT("nodeCount"), State.Created.Num());
	Result->SetArrayField(TEXT("nodes"), State.Created);
	if (Graph.IsValid()) Result->SetObjectField(TEXT("graph"), Graph);
	if (bTreeCreated && BlackboardPath.IsEmpty())
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), ObjectPath);
		MCPSetRollback(Result, TEXT("delete_asset"), Payload);
	}
	else
	{
		MCPSetNoRollback(Result, TEXT("The call edited an existing tree or blackboard; the nodes it replaced are not kept, so editor(undo) is the way back"));
	}
	return MCPResult(Result);
}
