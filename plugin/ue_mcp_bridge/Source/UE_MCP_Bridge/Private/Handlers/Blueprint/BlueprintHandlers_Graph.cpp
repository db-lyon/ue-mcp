// Split from BlueprintHandlers.cpp to keep that file under 3k lines.
// All functions below are still members of FBlueprintHandlers - this file
// is a translation-unit partition, not a new class. The original registers
// these handlers in BlueprintHandlers.cpp::RegisterHandlers.

#include "BlueprintHandlers.h"
#include "BlueprintHandlers_Internal.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "HandlerJsonProperty.h"
#include "HandlerDslPreflight.h"
#include "HandlerDiffPackage.h"
#include "Handlers/Animation/HandlerAnimStateGraph.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/CompilerResultsLog.h"
#include "BlueprintEditorLibrary.h"
#include "Engine/Blueprint.h"
#include "Engine/LevelScriptBlueprint.h"
#include "Misc/ScopeExit.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "EdGraphUtilities.h"
#include "K2Node.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CallArrayFunction.h"
#include "K2Node_CallParentFunction.h"
#include "K2Node_Event.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionTerminator.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_Tunnel.h"
#include "K2Node_EditablePinBase.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_Composite.h"
#include "K2Node_AddComponent.h"
#include "K2Node_Timeline.h"
#include "BlueprintHandlers_TimelineSnapshot.h"
// K2Node_AddComponent.h only forward-declares UActorComponent, and the delete
// path below names one to report which template it left registered.
#include "Components/ActorComponent.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_ComponentBoundEvent.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_CallDelegate.h"
#include "K2Node_BaseMCDelegate.h"
#include "K2Node_ConstructObjectFromClass.h"
#include "K2Node_StructOperation.h"
#include "AnimGraphNode_LinkedAnimGraph.h"
#include "AnimGraphNode_LinkedAnimLayer.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimLayerInterface.h"
#include "UObject/UnrealType.h"
#include "UObject/Package.h"
#include "UObject/TopLevelAssetPath.h"
#include "Editor.h"
#include "EditorAssetLibrary.h"
#include "Containers/Queue.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

// Kismet libraries used by K2 node construction (AddNode etc.)
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetStringLibrary.h"
#include "Kismet/KismetArrayLibrary.h"

// SCS component access (ResolveComponentTemplate)
#include "Engine/SimpleConstructionScript.h"
#include "Engine/SCS_Node.h"
#include "Engine/InheritableComponentHandler.h"

namespace
{
	constexpr int32 DefaultSafeReadGraphLimit = 128;

	/** #1914: the nodeParams keys add_node applies to this node's class. Keep in step
	 *  with the special cases in AddNode; a key outside this list is reported as not
	 *  read instead of being dropped without a word. */
	TArray<FString> AddNodeParamsNotRead(const UEdGraphNode* Node, const TSharedPtr<FJsonObject>& NodeParams)
	{
		TArray<FString> NotRead;
		if (!Node || !NodeParams.IsValid()) return NotRead;
		TArray<const TCHAR*> Known;
		const FString ClassName = Node->GetClass()->GetName();
		if (Node->IsA<UK2Node_CallFunction>())
			Known.Append({ TEXT("functionName"), TEXT("memberName"), TEXT("targetClass"), TEXT("memberParent"), TEXT("className"), TEXT("FunctionReference") });
		if (Node->IsA<UK2Node_Event>())
			Known.Append({ TEXT("eventName"), TEXT("memberName"), TEXT("eventClass"), TEXT("memberParent"), TEXT("EventReference") });
		if (Node->IsA<UK2Node_VariableGet>())
			Known.Append({ TEXT("variableName"), TEXT("VariableReference"), TEXT("ownerClass") });
		if (Node->IsA<UK2Node_VariableSet>())
			Known.Append({ TEXT("variableName"), TEXT("VariableReference") });
		if (Node->IsA<UK2Node_DynamicCast>())
			Known.Append({ TEXT("targetClass"), TEXT("TargetType") });
		if (Node->IsA<UK2Node_BaseMCDelegate>())
			Known.Append({ TEXT("delegateName"), TEXT("functionName"), TEXT("memberName"), TEXT("ownerClass"), TEXT("targetClass"), TEXT("memberParent"), TEXT("DelegateReference") });
		if (ClassName == TEXT("K2Node_EnhancedInputAction"))
			Known.Append({ TEXT("inputAction"), TEXT("InputAction") });
		if (Node->IsA<UK2Node_Timeline>())
			Known.Add(TEXT("timelineName"));
		if (Node->IsA<UK2Node_ComponentBoundEvent>())
			Known.Append({ TEXT("componentName"), TEXT("delegateName"), TEXT("eventName") });
		if (ClassName == TEXT("K2Node_GetSubsystem") || ClassName == TEXT("K2Node_GetSubsystemFromPC"))
			Known.Append({ TEXT("customClass"), TEXT("CustomClass"), TEXT("subsystemClass") });
		if (Node->IsA<UK2Node_StructOperation>())
			Known.Append({ TEXT("structType"), TEXT("struct") });
		if (Node->IsA<UAnimGraphNode_LinkedAnimLayer>())
			Known.Append({ TEXT("interface"), TEXT("layer"), TEXT("layerName"), TEXT("instanceClass") });
		else if (Node->IsA<UAnimGraphNode_LinkedAnimGraph>())
			Known.Append({ TEXT("instanceClass"), TEXT("animBlueprint") });

		for (const auto& Pair : NodeParams->Values)
		{
			const FString Key(*Pair.Key);
			const bool bKnown = Known.ContainsByPredicate([&Key](const TCHAR* K) { return Key.Equals(K, ESearchCase::IgnoreCase); });
			if (!bKnown) NotRead.Add(Key);
		}
		NotRead.Sort();
		return NotRead;
	}
}


TSharedPtr<FJsonValue> FBlueprintHandlers::AddNode(const TSharedPtr<FJsonObject>& Params)
{
	// Read before anything can refuse (#1057). Skips the per-call compile (#1346).
	const bool bDeferCompile = OptionalBool(Params, TEXT("deferCompile"), false);
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString GraphName = OptionalString(Params, TEXT("graphName"), TEXT("EventGraph"));

	FString NodeClass;
	if (auto Err = RequireString(Params, TEXT("nodeClass"), NodeClass)) return Err;

	// Get optional node params. Read before the load can fail (#1057).
	const TSharedPtr<FJsonObject>* NodeParams = nullptr;
	TryGetObjectParam(Params, TEXT("nodeParams"), NodeParams);

	UBlueprint* Blueprint = LoadBlueprint(AssetPath);
	if (!Blueprint)
	{
		return BlueprintNotFoundError(AssetPath);
	}

	// Find the target graph
	UEdGraph* TargetGraph = FindGraph(Blueprint, GraphName);

	if (!TargetGraph)
	{
		return MCPError(FString::Printf(TEXT("Graph not found: %s"), *GraphName));
	}

	// Resolve short aliases to full class names
	FString ResolvedClass = NodeClass;
	if (NodeClass == TEXT("CallFunction"))  ResolvedClass = TEXT("K2Node_CallFunction");
	// #688: "Parent: <Function>" call. Binds to the parent implementation of an
	// overridden function so an override graph can chain to the base. Uses the
	// existing K2Node_CallFunction resolution path below (SetFromFunction is
	// virtual on the parent-call subclass); with no explicit targetClass the
	// function resolves against Blueprint->ParentClass.
	else if (NodeClass == TEXT("CallParent") || NodeClass == TEXT("ParentFunction") || NodeClass == TEXT("CallParentFunction")) ResolvedClass = TEXT("K2Node_CallParentFunction");
	else if (NodeClass == TEXT("Event"))    ResolvedClass = TEXT("K2Node_Event");
	else if (NodeClass == TEXT("GetVar"))   ResolvedClass = TEXT("K2Node_VariableGet");
	else if (NodeClass == TEXT("SetVar"))   ResolvedClass = TEXT("K2Node_VariableSet");
	else if (NodeClass == TEXT("Branch"))   ResolvedClass = TEXT("K2Node_IfThenElse");
	else if (NodeClass == TEXT("CustomEvent")) ResolvedClass = TEXT("K2Node_CustomEvent");
	// #427: extra well-known node aliases. The literal K2Node_* names still
	// work, but these short forms match what the agent reaches for first.
	else if (NodeClass == TEXT("Cast") || NodeClass == TEXT("DynamicCast")) ResolvedClass = TEXT("K2Node_DynamicCast");
	else if (NodeClass == TEXT("Sequence"))     ResolvedClass = TEXT("K2Node_ExecutionSequence");
	else if (NodeClass == TEXT("ForEachLoop") || NodeClass == TEXT("ForEach")) ResolvedClass = TEXT("K2Node_CallFunction"); // resolved later via Array_ForEach
	else if (NodeClass == TEXT("Select"))       ResolvedClass = TEXT("K2Node_Select");
	else if (NodeClass == TEXT("Switch") || NodeClass == TEXT("SwitchInt")) ResolvedClass = TEXT("K2Node_SwitchInteger");
	else if (NodeClass == TEXT("SwitchEnum"))   ResolvedClass = TEXT("K2Node_SwitchEnum");
	else if (NodeClass == TEXT("SwitchString")) ResolvedClass = TEXT("K2Node_SwitchString");
	else if (NodeClass == TEXT("MakeStruct"))   ResolvedClass = TEXT("K2Node_MakeStruct");
	// #981: UMG "Create Widget". The literal K2Node_CreateWidget already
	// resolved through the UEdGraphNode lookup below; this is the short form
	// callers reach for first, matching every other alias here.
	else if (NodeClass == TEXT("CreateWidget")) ResolvedClass = TEXT("K2Node_CreateWidget");
	else if (NodeClass == TEXT("BreakStruct"))  ResolvedClass = TEXT("K2Node_BreakStruct");
	else if (NodeClass == TEXT("MakeArray"))    ResolvedClass = TEXT("K2Node_MakeArray");
	else if (NodeClass == TEXT("Return") || NodeClass == TEXT("FunctionResult")) ResolvedClass = TEXT("K2Node_FunctionResult");
	else if (NodeClass == TEXT("ComponentBoundEvent")) ResolvedClass = TEXT("K2Node_ComponentBoundEvent");
	else if (NodeClass == TEXT("InputAction") || NodeClass == TEXT("EnhancedInputAction")) ResolvedClass = TEXT("K2Node_EnhancedInputAction");
	else if (NodeClass == TEXT("Timeline")) ResolvedClass = TEXT("K2Node_Timeline");

	// Find the UEdGraphNode subclass by name (works for K2, AnimGraph, and any
	// other graph node types). #823: shared resolution, restricted to graph
	// nodes so "UK2Node_CallFunction" resolves while an unrelated class that
	// happens to share a leaf name cannot win.
	UClass* NodeUClass = MCPResolveClassOfType(ResolvedClass, UEdGraphNode::StaticClass());
	if (!NodeUClass)
	{
		return MCPError(FString::Printf(TEXT("Node class not found: %s (must be a UEdGraphNode subclass)"), *NodeClass));
	}

	// Create node instance
	UEdGraphNode* NewNode = NewObject<UEdGraphNode>(TargetGraph, NodeUClass, NAME_None, RF_Transactional);
	if (!NewNode)
	{
		return MCPError(TEXT("Failed to create node"));
	}

	// Special-case initialization for known types (must happen BEFORE AllocateDefaultPins)
	if (UK2Node_CallFunction* CallNode = Cast<UK2Node_CallFunction>(NewNode))
	{
		if (NodeParams)
		{
			FString FunctionName;
			FString TargetClassName;

			// Accept flat params: functionName, targetClass. className is also
			// accepted (#546) - agents commonly pass the owning class as
			// `className` for a custom C++ UFUNCTION, which previously bound to
			// nothing and produced an unbound stub.
			if (!(*NodeParams)->TryGetStringField(TEXT("functionName"), FunctionName))
				(*NodeParams)->TryGetStringField(TEXT("memberName"), FunctionName);
			if (!(*NodeParams)->TryGetStringField(TEXT("targetClass"), TargetClassName))
				if (!(*NodeParams)->TryGetStringField(TEXT("memberParent"), TargetClassName))
					(*NodeParams)->TryGetStringField(TEXT("className"), TargetClassName);

			// Also accept nested: {"FunctionReference":{"MemberName":"X","MemberParent":"Y"}}
			if (FunctionName.IsEmpty())
			{
				const TSharedPtr<FJsonObject>* FuncRef = nullptr;
				if ((*NodeParams)->TryGetObjectField(TEXT("FunctionReference"), FuncRef))
				{
					(*FuncRef)->TryGetStringField(TEXT("MemberName"), FunctionName);
					if (TargetClassName.IsEmpty())
						(*FuncRef)->TryGetStringField(TEXT("MemberParent"), TargetClassName);
				}
			}

			// Handle full path format: "/Script/Engine.GameplayStatics:GetGameMode"
			if (!FunctionName.IsEmpty() && FunctionName.Contains(TEXT(":")))
			{
				FString ClassPath, FuncPart;
				FunctionName.Split(TEXT(":"), &ClassPath, &FuncPart);
				FunctionName = FuncPart;
				if (TargetClassName.IsEmpty())
				{
					TargetClassName = ClassPath;
				}
			}

			if (!FunctionName.IsEmpty())
			{
				UFunction* FoundFunc = nullptr;

				// 1. Try explicit target class
				if (!TargetClassName.IsEmpty())
				{
					UClass* TargetClass = LoadObject<UClass>(nullptr, *TargetClassName);
					if (!TargetClass)
					{
						TargetClass = MCPResolveClass(TargetClassName);
					}
					if (TargetClass)
					{
						FoundFunc = TargetClass->FindFunctionByName(FName(*FunctionName));
					}
				}

				// 2. #996: the Blueprint OWN functions. A function declared on the
				// Blueprint by create_function lives on its generated class, and on
				// the SKELETON class from the moment it is declared - before a full
				// compile has produced the generated one. Neither was searched, so
				// "declare a function, then add a call to it" produced an unbound
				// stub with no title and no pins.
				//
				// ExcludeSuper on purpose: this step is only for what the Blueprint
				// itself declares, so an inherited name keeps resolving through the
				// parent-class step below exactly as it did before.
				if (!FoundFunc && Blueprint->SkeletonGeneratedClass)
				{
					FoundFunc = Blueprint->SkeletonGeneratedClass->FindFunctionByName(
						FName(*FunctionName), EIncludeSuperFlag::ExcludeSuper);
				}
				if (!FoundFunc && Blueprint->GeneratedClass)
				{
					FoundFunc = Blueprint->GeneratedClass->FindFunctionByName(
						FName(*FunctionName), EIncludeSuperFlag::ExcludeSuper);
				}

				// 3. Try blueprint parent class
				if (!FoundFunc && Blueprint->ParentClass)
				{
					FoundFunc = Blueprint->ParentClass->FindFunctionByName(FName(*FunctionName));
				}

				// 4. Search common library classes
				if (!FoundFunc)
				{
					static UClass* LibraryClasses[] = {
						UGameplayStatics::StaticClass(),
						UKismetSystemLibrary::StaticClass(),
						UKismetMathLibrary::StaticClass(),
						UKismetStringLibrary::StaticClass(),
						UKismetArrayLibrary::StaticClass(),
					};
					for (UClass* Lib : LibraryClasses)
					{
						FoundFunc = Lib->FindFunctionByName(FName(*FunctionName));
						if (FoundFunc) break;
					}
				}

				// 5. #546: search the Blueprint's own component classes - a very
				// common case is calling a BlueprintCallable UFUNCTION on a custom
				// C++ component the BP owns, without naming the class explicitly.
				if (!FoundFunc && Blueprint->SimpleConstructionScript)
				{
					for (USCS_Node* SCSNode : Blueprint->SimpleConstructionScript->GetAllNodes())
					{
						if (SCSNode && SCSNode->ComponentClass)
						{
							FoundFunc = SCSNode->ComponentClass->FindFunctionByName(FName(*FunctionName));
							if (FoundFunc) break;
						}
					}
				}

				// 6. #546: last resort - scan loaded classes for a single
				// BlueprintCallable function with this exact name. Resolves
				// freshly-compiled custom C++ UFUNCTIONs that the palette index
				// has not picked up. Only binds on an unambiguous match.
				if (!FoundFunc)
				{
					UFunction* UniqueMatch = nullptr;
					int32 MatchCount = 0;
					for (TObjectIterator<UClass> ClassIt; ClassIt; ++ClassIt)
					{
						UFunction* Candidate = ClassIt->FindFunctionByName(FName(*FunctionName), EIncludeSuperFlag::ExcludeSuper);
						if (Candidate && Candidate->HasAnyFunctionFlags(FUNC_BlueprintCallable | FUNC_BlueprintPure))
						{
							if (Candidate != UniqueMatch)
							{
								UniqueMatch = Candidate;
								if (++MatchCount > 1) break;
							}
						}
					}
					if (MatchCount == 1) FoundFunc = UniqueMatch;
				}

				// #2004: a function taking a wildcard array (Array_Add, Array_Length,
				// Array_Clear and the rest of KismetArrayLibrary) needs the node class
				// the editor's palette spawns for it, UK2Node_CallArrayFunction. Only
				// that class infers the element type from what is wired in. On a plain
				// call node the array pins stay wildcards, and the compile then fails
				// with "the type of Target Array is undetermined". An explicitly
				// requested subclass is left alone.
				if (FoundFunc && NodeUClass == UK2Node_CallFunction::StaticClass()
					&& FoundFunc->HasMetaData(FBlueprintMetadata::MD_ArrayParam))
				{
					UEdGraphNode* Plain = NewNode;
					NewNode = NewObject<UK2Node_CallArrayFunction>(TargetGraph, NAME_None, RF_Transactional);
					Plain->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
					Plain->MarkAsGarbage();
					CallNode = CastChecked<UK2Node_CallFunction>(NewNode);
				}
				if (FoundFunc)
				{
					CallNode->SetFromFunction(FoundFunc);
				}
			}
		}
	}
	else if (UK2Node_Event* EventNode = Cast<UK2Node_Event>(NewNode))
	{
		if (NodeParams)
		{
			FString EventName;
			FString EventClassName;

			if (!(*NodeParams)->TryGetStringField(TEXT("eventName"), EventName))
				(*NodeParams)->TryGetStringField(TEXT("memberName"), EventName);
			if (!(*NodeParams)->TryGetStringField(TEXT("eventClass"), EventClassName))
				(*NodeParams)->TryGetStringField(TEXT("memberParent"), EventClassName);

			// Also accept nested: {"EventReference":{"MemberName":"X","MemberParent":"Y"}}
			if (EventName.IsEmpty())
			{
				const TSharedPtr<FJsonObject>* EvtRef = nullptr;
				if ((*NodeParams)->TryGetObjectField(TEXT("EventReference"), EvtRef))
				{
					(*EvtRef)->TryGetStringField(TEXT("MemberName"), EventName);
					if (EventClassName.IsEmpty())
						(*EvtRef)->TryGetStringField(TEXT("MemberParent"), EventClassName);
				}
			}

			if (!EventName.IsEmpty())
			{

				if (!EventClassName.IsEmpty())
				{
					// Engine event override -- bind via EventReference
					UClass* EventClass = MCPResolveClass(EventClassName);
					if (!EventClass) EventClass = Blueprint->ParentClass;

					if (EventClass)
					{
						UFunction* EventFunc = EventClass->FindFunctionByName(FName(*EventName));
						if (EventFunc)
						{
							bool bIsSelf = Blueprint->ParentClass && Blueprint->ParentClass->IsChildOf(EventClass);
							EventNode->EventReference.SetFromField<UFunction>(EventFunc, bIsSelf);
						}
					}
				}
				else
				{
					// Custom event -- just set the name
					EventNode->CustomFunctionName = FName(*EventName);
				}
			}
		}
	}
	else if (UK2Node_VariableGet* GetNode = Cast<UK2Node_VariableGet>(NewNode))
	{
		if (NodeParams)
		{
			FString VarName;
			FString OwnerClass;
			if (!(*NodeParams)->TryGetStringField(TEXT("variableName"), VarName))
			{
				// Also accept {"VariableReference":{"MemberName":"X"}} format
				const TSharedPtr<FJsonObject>* VarRef = nullptr;
				if ((*NodeParams)->TryGetObjectField(TEXT("VariableReference"), VarRef))
					(*VarRef)->TryGetStringField(TEXT("MemberName"), VarName);
			}
			(*NodeParams)->TryGetStringField(TEXT("ownerClass"), OwnerClass);

			if (!VarName.IsEmpty())
			{
				if (!OwnerClass.IsEmpty())
				{
					// #118: external class member get - typed Target input pin
					UClass* Owner = LoadClass<UObject>(nullptr, *OwnerClass);
					if (!Owner) Owner = LoadObject<UClass>(nullptr, *OwnerClass);
					if (!Owner && !OwnerClass.EndsWith(TEXT("_C")))
					{
						Owner = LoadClass<UObject>(nullptr, *(OwnerClass + TEXT("_C")));
					}
					if (!Owner) Owner = MCPResolveClass(OwnerClass);
					if (Owner)
					{
						GetNode->VariableReference.SetExternalMember(FName(*VarName), Owner);
					}
					else
					{
						GetNode->VariableReference.SetSelfMember(FName(*VarName));
					}
				}
				else
				{
					GetNode->VariableReference.SetSelfMember(FName(*VarName));
				}
			}
		}
	}
	else if (UK2Node_VariableSet* SetNode = Cast<UK2Node_VariableSet>(NewNode))
	{
		if (NodeParams)
		{
			FString VarName;
			if (!(*NodeParams)->TryGetStringField(TEXT("variableName"), VarName))
			{
				const TSharedPtr<FJsonObject>* VarRef = nullptr;
				if ((*NodeParams)->TryGetObjectField(TEXT("VariableReference"), VarRef))
					(*VarRef)->TryGetStringField(TEXT("MemberName"), VarName);
			}
			if (!VarName.IsEmpty())
			{
				SetNode->VariableReference.SetSelfMember(FName(*VarName));
			}
		}
	}
	else if (UK2Node_DynamicCast* CastNode = Cast<UK2Node_DynamicCast>(NewNode))
	{
		// #101/#118: resolve BP-generated class paths as well as native classes
		if (NodeParams)
		{
			FString TargetType;
			if (!(*NodeParams)->TryGetStringField(TEXT("targetClass"), TargetType))
				(*NodeParams)->TryGetStringField(TEXT("TargetType"), TargetType);
			if (!TargetType.IsEmpty())
			{
				UClass* CastTargetClass = nullptr;
				// Try LoadClass (handles Blueprint_C paths like /Game/.../BP_Foo.BP_Foo_C)
				CastTargetClass = LoadClass<UObject>(nullptr, *TargetType);
				if (!CastTargetClass)
				{
					// Try LoadObject as UClass
					CastTargetClass = LoadObject<UClass>(nullptr, *TargetType);
				}
				if (!CastTargetClass && !TargetType.EndsWith(TEXT("_C")))
				{
					// Try appending _C for Blueprint generated classes
					FString WithSuffix = TargetType + TEXT("_C");
					CastTargetClass = LoadClass<UObject>(nullptr, *WithSuffix);
					if (!CastTargetClass) CastTargetClass = LoadObject<UClass>(nullptr, *WithSuffix);
				}
				if (!CastTargetClass)
				{
					CastTargetClass = MCPResolveClass(TargetType);
				}
				if (CastTargetClass)
				{
					CastNode->TargetType = CastTargetClass;
				}
			}
		}
	}

	// #189: K2Node_CallDelegate - bind the DelegateReference so the node resolves
	// its signature and generates correct pins for multicast delegate invocation.
	else if (UK2Node_CallDelegate* DelegateNode = Cast<UK2Node_CallDelegate>(NewNode))
	{
		if (NodeParams)
		{
			FString DelegateName;
			FString OwnerClass;

			// Accept flat params: delegateName / functionName, ownerClass / targetClass
			if (!(*NodeParams)->TryGetStringField(TEXT("delegateName"), DelegateName))
			{
				if (!(*NodeParams)->TryGetStringField(TEXT("functionName"), DelegateName))
					(*NodeParams)->TryGetStringField(TEXT("memberName"), DelegateName);
			}
			if (!(*NodeParams)->TryGetStringField(TEXT("ownerClass"), OwnerClass))
			{
				if (!(*NodeParams)->TryGetStringField(TEXT("targetClass"), OwnerClass))
					(*NodeParams)->TryGetStringField(TEXT("memberParent"), OwnerClass);
			}

			// Also accept nested: {"DelegateReference":{"MemberName":"X","MemberParent":"Y"}}
			if (DelegateName.IsEmpty())
			{
				const TSharedPtr<FJsonObject>* DelRef = nullptr;
				if ((*NodeParams)->TryGetObjectField(TEXT("DelegateReference"), DelRef))
				{
					(*DelRef)->TryGetStringField(TEXT("MemberName"), DelegateName);
					if (OwnerClass.IsEmpty())
						(*DelRef)->TryGetStringField(TEXT("MemberParent"), OwnerClass);
				}
			}

			if (!DelegateName.IsEmpty())
			{
				if (!OwnerClass.IsEmpty())
				{
					UClass* Owner = LoadObject<UClass>(nullptr, *OwnerClass);
					if (!Owner) Owner = MCPResolveClass(OwnerClass);
					if (Owner)
					{
						// Check if the property is a multicast delegate on the owner class
						FProperty* Prop = Owner->FindPropertyByName(FName(*DelegateName));
						if (Prop)
						{
							bool bIsSelf = Blueprint->ParentClass && Blueprint->ParentClass->IsChildOf(Owner);
							DelegateNode->SetFromProperty(Prop, bIsSelf, Owner);
						}
						else
						{
							// Fall back to setting the member reference directly
							bool bIsSelf = Blueprint->ParentClass && Blueprint->ParentClass->IsChildOf(Owner);
							if (bIsSelf)
								DelegateNode->DelegateReference.SetSelfMember(FName(*DelegateName));
							else
								DelegateNode->DelegateReference.SetExternalMember(FName(*DelegateName), Owner);
						}
					}
				}
				else
				{
					// Self member - delegate belongs to the Blueprint's own class
					DelegateNode->DelegateReference.SetSelfMember(FName(*DelegateName));
				}
			}
		}
	}

	// #627: bind-style multicast-delegate nodes (K2Node_AddDelegate and its child
	// K2Node_AssignDelegate, plus Remove/ClearDelegate). CallDelegate is matched by the
	// earlier else-if, so this branch only catches the bind family. Setting the
	// DelegateReference BEFORE AllocateDefaultPins makes the "Delegate" pin resolve to
	// the dispatcher's signature; combined with the corrected
	// AllocateDefaultPins-before-PostPlacedNewNode order, AssignDelegate's
	// PostPlacedNewNode then auto-creates and wires the paired Custom Event - a fully
	// bound "Bind Event to <Dispatcher>" in one add_node call. Without these params the
	// node still places (unbound) and does not crash.
	if (UK2Node_BaseMCDelegate* MCDelegateNode = Cast<UK2Node_BaseMCDelegate>(NewNode))
	{
		if (NodeParams && !MCDelegateNode->IsA<UK2Node_CallDelegate>())
		{
			FString DelegateName;
			FString OwnerClass;

			if (!(*NodeParams)->TryGetStringField(TEXT("delegateName"), DelegateName))
			{
				if (!(*NodeParams)->TryGetStringField(TEXT("functionName"), DelegateName))
					(*NodeParams)->TryGetStringField(TEXT("memberName"), DelegateName);
			}
			if (!(*NodeParams)->TryGetStringField(TEXT("ownerClass"), OwnerClass))
			{
				if (!(*NodeParams)->TryGetStringField(TEXT("targetClass"), OwnerClass))
					(*NodeParams)->TryGetStringField(TEXT("memberParent"), OwnerClass);
			}

			if (DelegateName.IsEmpty())
			{
				const TSharedPtr<FJsonObject>* DelRef = nullptr;
				if ((*NodeParams)->TryGetObjectField(TEXT("DelegateReference"), DelRef))
				{
					(*DelRef)->TryGetStringField(TEXT("MemberName"), DelegateName);
					if (OwnerClass.IsEmpty())
						(*DelRef)->TryGetStringField(TEXT("MemberParent"), OwnerClass);
				}
			}

			if (!DelegateName.IsEmpty())
			{
				if (!OwnerClass.IsEmpty())
				{
					UClass* Owner = LoadObject<UClass>(nullptr, *OwnerClass);
					if (!Owner && !OwnerClass.EndsWith(TEXT("_C")))
						Owner = LoadObject<UClass>(nullptr, *(OwnerClass + TEXT("_C")));
					if (!Owner) Owner = MCPResolveClass(OwnerClass);
					if (Owner)
					{
						FProperty* Prop = Owner->FindPropertyByName(FName(*DelegateName));
						bool bIsSelf = Blueprint->ParentClass && Blueprint->ParentClass->IsChildOf(Owner);
						if (Prop)
							MCDelegateNode->SetFromProperty(Prop, bIsSelf, Owner);
						else if (bIsSelf)
							MCDelegateNode->DelegateReference.SetSelfMember(FName(*DelegateName));
						else
							MCDelegateNode->DelegateReference.SetExternalMember(FName(*DelegateName), Owner);
					}
				}
				else
				{
					// Self member - dispatcher belongs to the Blueprint's own class
					MCDelegateNode->DelegateReference.SetSelfMember(FName(*DelegateName));
				}
			}
		}
	}

	// #443: K2Node_EnhancedInputAction.InputAction must be set before AllocateDefaultPins,
	// otherwise pins like ActionValue come out as bool instead of Vector2D and the
	// node title stays "EnhancedInputAction None". Accept inputAction (path) or
	// InputAction (nodeParams nested key).
	if (NodeParams && NewNode->GetClass()->GetName() == TEXT("K2Node_EnhancedInputAction"))
	{
		FString InputActionPath;
		if (!(*NodeParams)->TryGetStringField(TEXT("inputAction"), InputActionPath))
			(*NodeParams)->TryGetStringField(TEXT("InputAction"), InputActionPath);
		if (!InputActionPath.IsEmpty())
		{
			if (UObject* IA = StaticLoadObject(UObject::StaticClass(), nullptr, *InputActionPath))
			{
				if (FObjectProperty* Prop = CastField<FObjectProperty>(NewNode->GetClass()->FindPropertyByName(TEXT("InputAction"))))
				{
					Prop->SetObjectPropertyValue_InContainer(NewNode, IA);
				}
			}
		}
	}

	// A Timeline node needs a UTimelineTemplate of its name in the Blueprint,
	// which the editor's node spawner creates (UK2Node_Timeline::GetMenuActions)
	// and PostPlacedNewNode does not. Without it the node compiles to an error
	// and a delete has no template to capture (#1911). nodeParams.timelineName
	// binds to a template add_timeline_track made that no node holds yet, or
	// names the new one; otherwise the name is the editor's next free one.
	FString TimelineNodeName;
	if (UK2Node_Timeline* TimelineNode = Cast<UK2Node_Timeline>(NewNode))
	{
		FString Requested;
		if (NodeParams) (*NodeParams)->TryGetStringField(TEXT("timelineName"), Requested);
		const FName Name = Requested.IsEmpty() ? FBlueprintEditorUtils::FindUniqueTimelineName(Blueprint) : FName(*Requested);
		if (Blueprint->FindTimelineTemplateByVariableName(Name))
		{
			TArray<UK2Node_Timeline*> Existing;
			FBlueprintEditorUtils::GetAllNodesOfClass(Blueprint, Existing);
			for (const UK2Node_Timeline* Other : Existing)
			{
				if (Other && Other != TimelineNode && Other->TimelineName == Name)
				{
					return MCPError(FString::Printf(TEXT(
						"Timeline '%s' already has a node (%s), and a timeline drives one node. Pass another "
						"timelineName, or omit it for the next free name."), *Name.ToString(), *Other->NodeGuid.ToString()));
				}
			}
		}
		else if (!FBlueprintEditorUtils::AddNewTimeline(Blueprint, Name))
		{
			return MCPError(FString::Printf(TEXT(
				"Could not add timeline '%s': the name is taken by another member, or this Blueprint's class does "
				"not support timelines (only Actor-based Blueprints do)."), *Name.ToString()));
		}
		TimelineNode->TimelineName = Name;
		TimelineNodeName = Name.ToString();
	}

	// #427: K2Node_ComponentBoundEvent identity = (componentName,
	// delegateName). Without these the node title shows "BoundEvent None"
	// and pin types don't match the delegate signature. Resolve the
	// component from the BP's SCS by name, find the multicast delegate by
	// name on the component class, and call InitializeComponentBoundEventParams.
	if (NodeParams && NewNode->GetClass()->GetName() == TEXT("K2Node_ComponentBoundEvent"))
	{
		FString ComponentName;
		FString DelegateName;
		(*NodeParams)->TryGetStringField(TEXT("componentName"), ComponentName);
		if (!(*NodeParams)->TryGetStringField(TEXT("delegateName"), DelegateName))
			(*NodeParams)->TryGetStringField(TEXT("eventName"), DelegateName);

		if (!ComponentName.IsEmpty() && !DelegateName.IsEmpty())
		{
			// Find the FObjectProperty on the BP's generated class for the component.
			FObjectProperty* CompProp = nullptr;
			if (Blueprint->SkeletonGeneratedClass)
			{
				for (TFieldIterator<FObjectProperty> It(Blueprint->SkeletonGeneratedClass); It; ++It)
				{
					if (It->GetName() == ComponentName) { CompProp = *It; break; }
				}
			}
			if (CompProp)
			{
				FMulticastDelegateProperty* DelegateProp = nullptr;
				if (UClass* CompClass = CompProp->PropertyClass)
				{
					for (TFieldIterator<FMulticastDelegateProperty> It(CompClass); It; ++It)
					{
						if (It->GetName() == DelegateName) { DelegateProp = *It; break; }
					}
				}
				if (DelegateProp)
				{
					if (auto* BoundEvent = Cast<UK2Node_ComponentBoundEvent>(NewNode))
					{
						BoundEvent->InitializeComponentBoundEventParams(CompProp, DelegateProp);
					}
				}
			}
		}
	}

	// #443: K2Node_GetSubsystem (and PC variant) need CustomClass set so pin types
	// resolve to the concrete subsystem rather than UInvalidSubsystem. Accept
	// customClass / CustomClass / subsystemClass (string class path).
	if (NodeParams && (NewNode->GetClass()->GetName() == TEXT("K2Node_GetSubsystem")
		|| NewNode->GetClass()->GetName() == TEXT("K2Node_GetSubsystemFromPC")))
	{
		FString SubsystemClass;
		if (!(*NodeParams)->TryGetStringField(TEXT("customClass"), SubsystemClass))
			if (!(*NodeParams)->TryGetStringField(TEXT("CustomClass"), SubsystemClass))
				(*NodeParams)->TryGetStringField(TEXT("subsystemClass"), SubsystemClass);
		if (!SubsystemClass.IsEmpty())
		{
			UClass* Resolved = LoadClass<UObject>(nullptr, *SubsystemClass);
			if (!Resolved) Resolved = LoadObject<UClass>(nullptr, *SubsystemClass);
			if (!Resolved) Resolved = MCPResolveClass(SubsystemClass);
			if (Resolved)
			{
				if (FClassProperty* Prop = CastField<FClassProperty>(NewNode->GetClass()->FindPropertyByName(TEXT("CustomClass"))))
				{
					Prop->SetObjectPropertyValue_InContainer(NewNode, Resolved);
				}
			}
		}
	}

	// #1914: a struct node (Make Struct, Break Struct, Set Members in Struct) takes its
	// pins from StructType, which has to be set before AllocateDefaultPins. Without it
	// the node was created with no pins and the call answered success.
	if (UK2Node_StructOperation* StructNode = Cast<UK2Node_StructOperation>(NewNode))
	{
		FString StructSpec;
		if (NodeParams && !(*NodeParams)->TryGetStringField(TEXT("structType"), StructSpec))
			(*NodeParams)->TryGetStringField(TEXT("struct"), StructSpec);
		{
			if (StructSpec.IsEmpty())
			{
				NewNode->MarkAsGarbage();
				return MCPError(FString::Printf(TEXT(
					"%s needs nodeParams.structType, the struct whose members become its pins (a path such as "
					"/Script/CoreUObject.Vector or /Game/S_MyStruct.S_MyStruct, or a short name such as Vector)."),
					*NewNode->GetClass()->GetName()));
			}
			FString StructError;
			UScriptStruct* Struct = MCPResolveScriptStruct(StructSpec, &StructError, /*bTryAddedF*/ true);
			if (!Struct)
			{
				NewNode->MarkAsGarbage();
				return MCPError(FString::Printf(TEXT("nodeParams.structType: struct '%s' not found.%s%s"),
					*StructSpec, StructError.IsEmpty() ? TEXT("") : TEXT(" "), *StructError));
			}
			StructNode->StructType = Struct;
		}
	}

	// #1914: a Linked Anim Graph's input pose pins come from the target class's AnimGraph,
	// and a Linked Anim Layer's from its interface's layer, so both are set before the pins
	// are allocated, as the editor's own spawner does. Setting InstanceClass afterwards
	// grows no pins. FunctionReference is protected, so it is reached by reflection.
	if (NodeParams && NewNode->IsA<UAnimGraphNode_LinkedAnimGraphBase>())
	{
		auto ResolveAnimClass = [](const FString& Spec, UClass* Base) -> UClass*
		{
			if (Spec.IsEmpty()) return nullptr;
			UClass* Found = nullptr;
			if (UBlueprint* BP = Cast<UBlueprint>(MCPLoadAssetObject(Spec)))
			{
				Found = BP->GeneratedClass;
			}
			if (!Found) Found = MCPResolveClass(Spec);
			return (Found && Found->IsChildOf(Base)) ? Found : nullptr;
		};
		FMemberReference* FunctionRef = nullptr;
		if (FStructProperty* RefProp = CastField<FStructProperty>(NewNode->GetClass()->FindPropertyByName(TEXT("FunctionReference"))))
		{
			FunctionRef = RefProp->ContainerPtrToValuePtr<FMemberReference>(NewNode);
		}
		auto FunctionGuid = [](UClass* Class, FName Name)
		{
			FGuid Guid;
			FBlueprintEditorUtils::GetFunctionGuidFromClassByFieldName(FBlueprintEditorUtils::GetMostUpToDateClass(Class), Name, Guid);
			return Guid;
		};

		if (UAnimGraphNode_LinkedAnimLayer* LayerNode = Cast<UAnimGraphNode_LinkedAnimLayer>(NewNode))
		{
			FString InterfaceSpec, LayerName, InstanceSpec;
			(*NodeParams)->TryGetStringField(TEXT("interface"), InterfaceSpec);
			if (!(*NodeParams)->TryGetStringField(TEXT("layer"), LayerName))
				(*NodeParams)->TryGetStringField(TEXT("layerName"), LayerName);
			(*NodeParams)->TryGetStringField(TEXT("instanceClass"), InstanceSpec);
			UClass* Interface = nullptr;
			if (!InterfaceSpec.IsEmpty())
			{
				Interface = ResolveAnimClass(InterfaceSpec, UAnimLayerInterface::StaticClass());
				if (!Interface)
				{
					NewNode->MarkAsGarbage();
					return MCPError(FString::Printf(TEXT("nodeParams.interface: '%s' is not an animation layer interface (pass the interface Blueprint's path)."), *InterfaceSpec));
				}
				LayerNode->Node.Interface = Interface;
			}
			if (!InstanceSpec.IsEmpty())
			{
				UClass* Instance = ResolveAnimClass(InstanceSpec, UAnimInstance::StaticClass());
				if (!Instance)
				{
					NewNode->MarkAsGarbage();
					return MCPError(FString::Printf(TEXT("nodeParams.instanceClass: '%s' is not an Animation Blueprint or anim instance class."), *InstanceSpec));
				}
				LayerNode->Node.InstanceClass = Instance;
			}
			if (!LayerName.IsEmpty())
			{
				LayerNode->Node.Layer = FName(*LayerName);
				if (FunctionRef)
				{
					if (Interface) FunctionRef->SetExternalMember(FName(*LayerName), Interface, FunctionGuid(Interface, FName(*LayerName)));
					else FunctionRef->SetSelfMember(FName(*LayerName));
				}
			}
		}
		else if (UAnimGraphNode_LinkedAnimGraph* GraphNode = Cast<UAnimGraphNode_LinkedAnimGraph>(NewNode))
		{
			FString InstanceSpec;
			if (!(*NodeParams)->TryGetStringField(TEXT("instanceClass"), InstanceSpec))
				(*NodeParams)->TryGetStringField(TEXT("animBlueprint"), InstanceSpec);
			if (!InstanceSpec.IsEmpty())
			{
				UClass* Instance = ResolveAnimClass(InstanceSpec, UAnimInstance::StaticClass());
				if (!Instance)
				{
					NewNode->MarkAsGarbage();
					return MCPError(FString::Printf(TEXT("nodeParams.instanceClass: '%s' is not an Animation Blueprint or anim instance class."), *InstanceSpec));
				}
				GraphNode->Node.InstanceClass = Instance;
				if (FunctionRef)
				{
					FunctionRef->SetExternalMember(UEdGraphSchema_K2::GN_AnimGraph, Instance, FunctionGuid(Instance, UEdGraphSchema_K2::GN_AnimGraph));
				}
			}
		}
	}

	// #201/#231: K2Node_ConstructObjectFromClass-derived nodes (SpawnActorFromClass,
	// ConstructObject, AddComponent, etc.) assert in PostPlacedNewNode if the
	// owning graph has not been Modify()'d first - the assert lives in
	// EdGraphNode.h around the schema lookup that PostPlacedNewNode triggers.
	// FEdGraphSchemaAction_K2NewNode::PerformAction does this Modify; mirror it
	// here so any K2 node derived from ConstructObjectFromClass is placeable.
	TargetGraph->Modify();
	TargetGraph->AddNode(NewNode, false, false);
	NewNode->CreateNewGuid();

	// #627: AllocateDefaultPins MUST run BEFORE PostPlacedNewNode. The engine's own
	// spawner (UBlueprintNodeSpawner::SpawnEdGraphNode) allocates pins first and only
	// then calls PostPlacedNewNode. Several node types dereference their own pins inside
	// PostPlacedNewNode, so if the pins have not been allocated yet the lookup crashes
	// the editor:
	//   - K2Node_ConstructObjectFromClass (incl. K2Node_SpawnActorFromClass) reaches
	//     GetResultPin() -> FindPinChecked(PN_ReturnValue), which asserts at
	//     EdGraphNode.h:586 (check(Result) in FindPinChecked) when the result pin is absent.
	//   - K2Node_AssignDelegate dereferences GetDelegatePin()->LinkedTo, a null-deref when
	//     the "Delegate" pin has not been created yet.
	// Allocating first matches the engine order and fixes both node families. (The
	// AddDelegate base unconditionally creates the "Delegate" pin in AllocateDefaultPins,
	// so AssignDelegate is safe even when its delegate reference is unbound.)
	NewNode->AllocateDefaultPins();
	NewNode->PostPlacedNewNode();

	// #101/#118: after AllocateDefaultPins, force ReconstructNode so typed output pin
	// ("As ClassName") appears for DynamicCast and typed pins appear for VariableGet.
	// Skip ReconstructNode for ConstructObjectFromClass: at this point the Class
	// pin is unset and ReconstructNode for SpawnActor walks pin defaults that
	// expect a non-null class, asserting before AutowireNewNode would fix it.
	if (UK2Node* K2 = Cast<UK2Node>(NewNode))
	{
		if (!K2->IsA<UK2Node_ConstructObjectFromClass>())
		{
			K2->ReconstructNode();
		}
	}

	// #152: function graphs need the structural-modification signal for the
	// skeleton class to pick up new nodes. MarkBlueprintAsStructurallyModified
	// triggers that plus invalidates cached CDO info; CompileBlueprint alone
	// was leaving nodes in newly-created function graphs in a half-initialized
	// state where pins appeared but the underlying function binding didn't.
	TargetGraph->NotifyGraphChanged();
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);

	// Compile and save; deferCompile leaves the compile to blueprint(compile).
	if (!bDeferCompile)
	{
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
	}
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Blueprint, SaveError);

	auto Result = MCPSuccess();
	MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
	MCPNoteCompileDeferred(Result, bDeferCompile);
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("path"), AssetPath);
	Result->SetStringField(TEXT("graphName"), GraphName);
	Result->SetStringField(TEXT("nodeClass"), NewNode->GetClass()->GetName());
	const FString NodeIdStr = NewNode->NodeGuid.ToString();
	Result->SetStringField(TEXT("nodeId"), NodeIdStr);
	if (!TimelineNodeName.IsEmpty()) Result->SetStringField(TEXT("timelineName"), TimelineNodeName);
	Result->SetStringField(TEXT("title"), NewNode->GetNodeTitle(ENodeTitleType::FullTitle).ToString());

	// Return pin info so the caller knows what to connect
	TArray<TSharedPtr<FJsonValue>> PinsArray;
	for (UEdGraphPin* Pin : NewNode->Pins)
	{
		if (!Pin) continue;
		TSharedPtr<FJsonObject> PinObj = MakeShared<FJsonObject>();
		PinObj->SetStringField(TEXT("name"), Pin->PinName.ToString());
		PinObj->SetStringField(TEXT("type"), Pin->PinType.PinCategory.ToString());
		bool bTypeRoundTrips = true;
		PinObj->SetStringField(TEXT("typeSpec"), PinTypeSpec(Pin->PinType, bTypeRoundTrips));
		PinObj->SetStringField(TEXT("direction"), Pin->Direction == EGPD_Input ? TEXT("Input") : TEXT("Output"));
		PinsArray.Add(MakeShared<FJsonValueObject>(PinObj));
	}
	Result->SetArrayField(TEXT("pins"), PinsArray);

	// #1914: name the nodeParams keys this node class does not take. They were
	// not applied, and set_node_property is the way to set any other property.
	if (NodeParams)
	{
		const TArray<FString> NotRead = AddNodeParamsNotRead(NewNode, *NodeParams);
		if (NotRead.Num() > 0)
		{
			TArray<TSharedPtr<FJsonValue>> NotReadJson;
			for (const FString& Key : NotRead) NotReadJson.Add(MakeShared<FJsonValueString>(Key));
			Result->SetArrayField(TEXT("nodeParamsNotRead"), NotReadJson);
			Result->SetStringField(TEXT("nodeParamsNote"), FString::Printf(TEXT(
				"%s does not take nodeParams %s, so they were not applied. Set another node property with "
				"blueprint(set_node_property) after add_node."),
				*NewNode->GetClass()->GetName(), *FString::Join(NotRead, TEXT(", "))));
		}
	}

	// Rollback: delete the node we just created by guid.
	// Note: add_node has no natural key, so we cannot short-circuit on replay.
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), AssetPath);
	Payload->SetStringField(TEXT("graphName"), GraphName);
	Payload->SetStringField(TEXT("nodeId"), NodeIdStr);
	MCPSetRollback(Result, TEXT("delete_node"), Payload);

	return MCPResult(Result);
}


TSharedPtr<FJsonValue> FBlueprintHandlers::ReadBlueprintGraph(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString GraphName = OptionalString(Params, TEXT("graphName"), TEXT("EventGraph"));
	const bool bIncludePins = OptionalBool(Params, TEXT("includePins"), true);
	const bool bIncludeDefaults = OptionalBool(Params, TEXT("includeDefaults"), true);
	const bool bIncludeComments = OptionalBool(Params, TEXT("includeComments"), true);
	const bool bDumpToFile = OptionalBool(Params, TEXT("dumpToFile"), false);
	const FString OutputPath = OptionalString(Params, TEXT("outputPath"), TEXT(""));
	// #560 optional node filters (case-insensitive substring match)
	const FString TitleFilter = OptionalString(Params, TEXT("titleFilter"), TEXT(""));
	const FString ClassFilter = OptionalString(Params, TEXT("classFilter"), TEXT(""));
	const bool bHasOffset = HasParam(Params, TEXT("offset"));
	const bool bHasLimit = HasParam(Params, TEXT("limit"));
	const int32 RequestedOffset = FMath::Max(0, OptionalInt(Params, TEXT("offset"), 0));
	const FString TransitionGuidText = OptionalString(Params, TEXT("transitionGuid"));
	const FString FromState = OptionalString(Params, TEXT("fromState"));
	const FString ToState = OptionalString(Params, TEXT("toState"));
	const FString MachineName = OptionalString(Params, TEXT("stateMachineName"));
	const bool bIncludeLinks = OptionalBool(Params, TEXT("includeLinks"), false);
	if (FromState.IsEmpty() != ToState.IsEmpty())
	{
		return MCPError(TEXT("Pass fromState and toState together"));
	}

	UBlueprint* Blueprint = LoadBlueprint(AssetPath);
	if (!Blueprint)
	{
		return BlueprintNotFoundError(AssetPath);
	}

	// A transition's rule graph is always named "Transition", so a guid or a state
	// pair is what addresses one reliably (#1321).
	UEdGraph* TargetGraph = nullptr;
	UAnimStateTransitionNode* Transition = nullptr;
	if (!TransitionGuidText.IsEmpty() || !FromState.IsEmpty())
	{
		FGuid Wanted;
		if (!TransitionGuidText.IsEmpty() && !FGuid::Parse(TransitionGuidText, Wanted))
		{
			return MCPError(FString::Printf(TEXT("transitionGuid '%s' is not a GUID"), *TransitionGuidText));
		}
		TArray<UAnimStateTransitionNode*> Matches;
		for (UAnimStateTransitionNode* T : MCPAnimStateGraph::AllTransitions(Blueprint))
		{
			if (!TransitionGuidText.IsEmpty())
			{
				if (T->NodeGuid == Wanted) Matches.Add(T);
				continue;
			}
			const FString Prev = T->GetPreviousState() ? T->GetPreviousState()->GetStateName() : FString();
			const FString Next = T->GetNextState() ? T->GetNextState()->GetStateName() : FString();
			if (Prev.Equals(FromState, ESearchCase::IgnoreCase) && Next.Equals(ToState, ESearchCase::IgnoreCase)
				&& (MachineName.IsEmpty() || MCPAnimStateGraph::TransitionMachineName(T).Equals(MachineName, ESearchCase::IgnoreCase)))
			{
				Matches.Add(T);
			}
		}
		if (Matches.Num() == 0)
		{
			return MCPError(TransitionGuidText.IsEmpty()
				? FString::Printf(TEXT("No transition from '%s' to '%s'%s. animation(read_state_machine) lists the transitions."), *FromState, *ToState,
					MachineName.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" in '%s'"), *MachineName))
				: FString::Printf(TEXT("No transition with guid %s. animation(read_state_machine) lists each transitionGuid."), *TransitionGuidText));
		}
		if (Matches.Num() > 1)
		{
			TArray<FString> Guids;
			for (UAnimStateTransitionNode* T : Matches)
			{
				Guids.Add(FString::Printf(TEXT("%s (%s)"), *T->NodeGuid.ToString(), *MCPAnimStateGraph::TransitionMachineName(T)));
			}
			return MCPError(FString::Printf(TEXT("%d transitions go from '%s' to '%s': %s. Pass transitionGuid or stateMachineName."),
				Matches.Num(), *FromState, *ToState, *FString::Join(Guids, TEXT(", "))));
		}
		Transition = Matches[0];
		TargetGraph = Transition->BoundGraph;
		if (!TargetGraph)
		{
			return MCPError(FString::Printf(TEXT("Transition %s has no rule graph"), *Transition->NodeGuid.ToString()));
		}
		GraphName = TargetGraph->GetName();
	}
	else
	{
		TargetGraph = FindGraph(Blueprint, GraphName);
		if (!TargetGraph)
		{
			return MCPError(FString::Printf(TEXT("Graph not found: %s"), *GraphName));
		}
		Transition = Cast<UAnimStateTransitionNode>(TargetGraph->GetOuter());
	}

	// #560 build the working node list, applying title/class filters when present.
	// Pagination below operates over FilteredNodes so offset/limit stay consistent.
	const bool bFiltering = !TitleFilter.IsEmpty() || !ClassFilter.IsEmpty();
	TArray<UEdGraphNode*> FilteredNodes;
	FilteredNodes.Reserve(TargetGraph->Nodes.Num());
	for (UEdGraphNode* Node : TargetGraph->Nodes)
	{
		if (!Node) continue;
		if (!TitleFilter.IsEmpty())
		{
			const FString NodeTitle = Node->GetNodeTitle(ENodeTitleType::FullTitle).ToString();
			if (!NodeTitle.Contains(TitleFilter, ESearchCase::IgnoreCase)) continue;
		}
		if (!ClassFilter.IsEmpty())
		{
			if (!Node->GetClass()->GetName().Contains(ClassFilter, ESearchCase::IgnoreCase)) continue;
		}
		FilteredNodes.Add(Node);
	}

	const int32 TotalNodeCount = FilteredNodes.Num();
	int32 EffectiveLimit = OptionalInt(Params, TEXT("limit"), -1);
	if (EffectiveLimit <= 0)
	{
		EffectiveLimit = bDumpToFile
			? TotalNodeCount
			: (bHasLimit ? TotalNodeCount : FMath::Min(TotalNodeCount, DefaultSafeReadGraphLimit));
	}
	EffectiveLimit = FMath::Max(0, EffectiveLimit);

	const int32 StartIndex = FMath::Min(RequestedOffset, TotalNodeCount);
	const int32 EndIndex = FMath::Min(TotalNodeCount, StartIndex + EffectiveLimit);
	const bool bAutoPaginated = !bDumpToFile && !bHasLimit && EndIndex < TotalNodeCount;

	auto BuildGraphResult = [&](int32 SliceStart, int32 SliceEnd) -> TSharedPtr<FJsonObject>
	{
		TArray<TSharedPtr<FJsonValue>> Nodes;
		for (int32 Index = SliceStart; Index < SliceEnd; ++Index)
		{
			UEdGraphNode* Node = FilteredNodes[Index];
			if (!Node) continue;

			FMCPGraphNodeJsonOptions NodeOptions;
			NodeOptions.bPins = bIncludePins;
			NodeOptions.bDefaults = bIncludeDefaults;
			NodeOptions.bComments = bIncludeComments;
			NodeOptions.bLinks = bIncludeLinks;
			TSharedPtr<FJsonObject> NodeObj = MCPDescribeGraphNode(Node, NodeOptions);
			// A Property Access node keeps its path in a reflected Path array.
			if (const FArrayProperty* PathProp = FindFProperty<FArrayProperty>(Node->GetClass(), TEXT("Path")))
			{
				if (CastField<FStrProperty>(PathProp->Inner) && Node->GetClass()->GetName().Contains(TEXT("PropertyAccess")))
				{
					FScriptArrayHelper Helper(PathProp, PathProp->ContainerPtrToValuePtr<void>(Node));
					TArray<FString> Segments;
					for (int32 Segment = 0; Segment < Helper.Num(); ++Segment)
					{
						Segments.Add(*reinterpret_cast<const FString*>(Helper.GetRawPtr(Segment)));
					}
					NodeObj->SetStringField(TEXT("propertyAccessPath"), FString::Join(Segments, TEXT(".")));
				}
			}
			Nodes.Add(MakeShared<FJsonValueObject>(NodeObj));
		}

		auto Result = MCPSuccess();
		Result->SetStringField(TEXT("path"), AssetPath);
		AnnotateResolvedBlueprint(Result, Blueprint);
		Result->SetStringField(TEXT("graphName"), GraphName);
		if (Transition)
		{
			TSharedPtr<FJsonObject> TransitionObj = MCPAnimStateGraph::DescribeTransition(Transition);
			TransitionObj->SetStringField(TEXT("stateMachine"), MCPAnimStateGraph::TransitionMachineName(Transition));
			Result->SetObjectField(TEXT("transition"), TransitionObj);
		}
		Result->SetArrayField(TEXT("nodes"), Nodes);
		Result->SetNumberField(TEXT("nodeCount"), Nodes.Num());
		Result->SetNumberField(TEXT("totalNodeCount"), TotalNodeCount);
		if (bFiltering)
		{
			Result->SetBoolField(TEXT("filtered"), true);
			Result->SetNumberField(TEXT("unfilteredNodeCount"), TargetGraph->Nodes.Num());
			if (!TitleFilter.IsEmpty()) Result->SetStringField(TEXT("titleFilter"), TitleFilter);
			if (!ClassFilter.IsEmpty()) Result->SetStringField(TEXT("classFilter"), ClassFilter);
		}
		Result->SetNumberField(TEXT("offset"), SliceStart);
		Result->SetNumberField(TEXT("limit"), SliceEnd - SliceStart);
		Result->SetBoolField(TEXT("hasMore"), SliceEnd < TotalNodeCount);
		Result->SetNumberField(TEXT("nextOffset"), SliceEnd < TotalNodeCount ? SliceEnd : -1);
		if (bAutoPaginated)
		{
			Result->SetBoolField(TEXT("autoPaginated"), true);
		}
		if (!bIncludePins)
		{
			Result->SetBoolField(TEXT("includePins"), false);
		}
		if (!bIncludeDefaults)
		{
			Result->SetBoolField(TEXT("includeDefaults"), false);
		}
		if (!bIncludeComments)
		{
			Result->SetBoolField(TEXT("includeComments"), false);
		}
		return Result;
	};

	if (bDumpToFile)
	{
		const int32 DumpStartIndex = bHasOffset ? StartIndex : 0;
		const int32 DumpEndIndex = (bHasOffset || bHasLimit) ? EndIndex : TotalNodeCount;
		const TSharedPtr<FJsonObject> DumpResult = BuildGraphResult(DumpStartIndex, DumpEndIndex);
		FString ResolvedDumpPath;
		FString DumpError;
		if (!WriteJsonObjectToFile(DumpResult, OutputPath, AssetPath, GraphName, ResolvedDumpPath, DumpError))
		{
			return MCPError(DumpError);
		}

		auto Result = MCPSuccess();
		Result->SetStringField(TEXT("path"), AssetPath);
		AnnotateResolvedBlueprint(Result, Blueprint);
		Result->SetStringField(TEXT("graphName"), GraphName);
		Result->SetBoolField(TEXT("dumpedToFile"), true);
		Result->SetStringField(TEXT("outputPath"), ResolvedDumpPath);
		Result->SetNumberField(TEXT("nodeCount"), DumpResult->GetNumberField(TEXT("nodeCount")));
		Result->SetNumberField(TEXT("totalNodeCount"), TotalNodeCount);
		Result->SetNumberField(TEXT("offset"), DumpStartIndex);
		Result->SetNumberField(TEXT("limit"), DumpEndIndex - DumpStartIndex);
		Result->SetBoolField(TEXT("hasMore"), DumpEndIndex < TotalNodeCount);
		Result->SetNumberField(TEXT("nextOffset"), DumpEndIndex < TotalNodeCount ? DumpEndIndex : -1);
		if (bAutoPaginated)
		{
			Result->SetBoolField(TEXT("autoPaginated"), true);
		}
		return MCPResult(Result);
	}

	return MCPResult(BuildGraphResult(StartIndex, EndIndex));
}


TSharedPtr<FJsonValue> FBlueprintHandlers::ConnectPins(const TSharedPtr<FJsonObject>& Params)
{
	// Read before anything can refuse (#1057). Skips the per-call compile (#1346).
	const bool bDeferCompile = OptionalBool(Params, TEXT("deferCompile"), false);
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString GraphName = ReadGraphNameOrSelector(Params, TEXT("EventGraph"));

	FString SourceNodeId;
	if (auto Err = RequireString(Params, TEXT("sourceNodeId"), SourceNodeId)) return Err;

	FString SourcePinName;
	if (auto Err = RequireString(Params, TEXT("sourcePin"), SourcePinName)) return Err;

	FString TargetNodeId;
	if (auto Err = RequireString(Params, TEXT("targetNodeId"), TargetNodeId)) return Err;

	FString TargetPinName;
	if (auto Err = RequireString(Params, TEXT("targetPin"), TargetPinName)) return Err;

	bool bBreakExistingSource = false;
	bool bBreakExistingTarget = false;
	TryGetBoolParam(Params, TEXT("breakExistingSource"), bBreakExistingSource);
	TryGetBoolParam(Params, TEXT("breakExistingTarget"), bBreakExistingTarget);

	UBlueprint* Blueprint = LoadBlueprint(AssetPath);
	if (!Blueprint)
	{
		return BlueprintNotFoundError(AssetPath);
	}

	UEdGraph* TargetGraph = FindGraph(Blueprint, GraphName);
	if (!TargetGraph)
	{
		return MCPError(FString::Printf(TEXT("Graph not found: %s"), *GraphName));
	}

	// Find source node
	UEdGraphNode* SourceNode = FindNodeByGuidOrName(TargetGraph, SourceNodeId);
	if (!SourceNode)
	{
		return MCPError(FString::Printf(TEXT("Source node not found: %s"), *SourceNodeId));
	}

	// Find target node
	UEdGraphNode* TargetNode = FindNodeByGuidOrName(TargetGraph, TargetNodeId);
	if (!TargetNode)
	{
		return MCPError(FString::Printf(TEXT("Target node not found: %s"), *TargetNodeId));
	}

	// Find source pin
	UEdGraphPin* SourcePin = nullptr;
	for (UEdGraphPin* Pin : SourceNode->Pins)
	{
		if (Pin && Pin->PinName.ToString() == SourcePinName)
		{
			SourcePin = Pin;
			break;
		}
	}
	if (!SourcePin)
	{
		return MCPError(FString::Printf(TEXT("Source pin not found: '%s' on node '%s'"), *SourcePinName, *SourceNodeId));
	}

	// Find target pin
	UEdGraphPin* TargetPin = nullptr;
	for (UEdGraphPin* Pin : TargetNode->Pins)
	{
		if (Pin && Pin->PinName.ToString() == TargetPinName)
		{
			TargetPin = Pin;
			break;
		}
	}
	if (!TargetPin)
	{
		return MCPError(FString::Printf(TEXT("Target pin not found: '%s' on node '%s'"), *TargetPinName, *TargetNodeId));
	}

	// Compiling a Blueprint can reinstate pins while leaving links that identify the
	// same logical pin through a different pointer. Compare stable pin/node identity
	// as well as pointer identity so an idempotent replay does not break/recreate it.
	auto IsSameLogicalPin = [](const UEdGraphPin* A, const UEdGraphPin* B)
	{
		if (!A || !B) return false;
		if (A == B || (A->PinId.IsValid() && B->PinId.IsValid() && A->PinId == B->PinId)) return true;
		const UEdGraphNode* NodeA = A->GetOwningNode();
		const UEdGraphNode* NodeB = B->GetOwningNode();
		return NodeA && NodeB && NodeA->NodeGuid == NodeB->NodeGuid
			&& A->PinName == B->PinName && A->Direction == B->Direction;
	};
	auto IsLogicallyLinkedTo = [&IsSameLogicalPin](const UEdGraphPin* FromPin, const UEdGraphPin* ToPin)
	{
		if (!FromPin || !ToPin) return false;
		for (const UEdGraphPin* LinkedPin : FromPin->LinkedTo)
		{
			if (IsSameLogicalPin(LinkedPin, ToPin)) return true;
		}
		return false;
	};

	const bool bAlreadyLinked = IsLogicallyLinkedTo(SourcePin, TargetPin) || IsLogicallyLinkedTo(TargetPin, SourcePin);

	// The links a break flag would sever, not counting the requested wire itself.
	TArray<UEdGraphPin*> PreviousSourceLinks;
	TArray<UEdGraphPin*> PreviousTargetLinks;
	if (bBreakExistingSource)
	{
		for (UEdGraphPin* Linked : SourcePin->LinkedTo)
		{
			if (Linked && !IsSameLogicalPin(Linked, TargetPin)) PreviousSourceLinks.Add(Linked);
		}
	}
	if (bBreakExistingTarget)
	{
		for (UEdGraphPin* Linked : TargetPin->LinkedTo)
		{
			if (Linked && !IsSameLogicalPin(Linked, SourcePin)) PreviousTargetLinks.Add(Linked);
		}
	}

	// Idempotency: the wire exists and no break flag has anything else to sever.
	// A requested break is still applied when the wire already exists.
	if (bAlreadyLinked && PreviousSourceLinks.Num() == 0 && PreviousTargetLinks.Num() == 0)
	{
		auto Existed = MCPSuccess();
		MCPSetExisted(Existed);
		Existed->SetStringField(TEXT("path"), AssetPath);
		Existed->SetStringField(TEXT("graphName"), GraphName);
		Existed->SetStringField(TEXT("sourceNodeId"), SourceNodeId);
		Existed->SetStringField(TEXT("sourcePinName"), SourcePinName);
		Existed->SetStringField(TEXT("targetNodeId"), TargetNodeId);
		Existed->SetStringField(TEXT("targetPinName"), TargetPinName);
		Existed->SetNumberField(TEXT("brokenSourceLinks"), 0);
		Existed->SetNumberField(TEXT("brokenTargetLinks"), 0);
		return MCPResult(Existed);
	}

	// Use the graph's own schema (K2 for EventGraphs, AnimationGraph schema for AnimGraphs, etc.)
	const UEdGraphSchema* Schema = TargetGraph->GetSchema();
	if (!Schema)
	{
		return MCPError(TEXT("Graph has no schema"));
	}

	// Everything the failure path must restore, the requested wire included.
	const TArray<UEdGraphPin*> RestoreSourceLinks = bBreakExistingSource ? SourcePin->LinkedTo : TArray<UEdGraphPin*>();
	const TArray<UEdGraphPin*> RestoreTargetLinks = bBreakExistingTarget ? TargetPin->LinkedTo : TArray<UEdGraphPin*>();

	// Every other link on both pins, recorded while they are still linked. The
	// break flags are not the only thing that removes one: a pin that takes a
	// single link makes the schema answer BREAK_OTHERS_A or _B, and
	// TryCreateConnection drops the old link itself. What was severed is read
	// by comparing these against the pins afterwards, so the count and the
	// detail say what happened whichever flags were passed (#1905).
	const FMCPPinLinkRecord SourceSelf = MCPRecordPin(SourcePin);
	const FMCPPinLinkRecord TargetSelf = MCPRecordPin(TargetPin);
	const TArray<FMCPPinLinkRecord> SourceLinksBefore = MCPRecordPinLinks(SourcePin, TargetPin);
	const TArray<FMCPPinLinkRecord> TargetLinksBefore = MCPRecordPinLinks(TargetPin, SourcePin);
	UPackage* Package = Blueprint->GetOutermost();
	const bool bWasPackageDirty = Package && Package->IsDirty();

	if (bBreakExistingSource)
	{
		SourcePin->BreakAllPinLinks();
	}
	if (bBreakExistingTarget)
	{
		TargetPin->BreakAllPinLinks();
	}

	bool bConnected = Schema->TryCreateConnection(SourcePin, TargetPin);

	if (bConnected)
	{
		const TArray<TSharedPtr<FJsonValue>> BrokenSourceDetail = MCPPinLinksSevered(SourceNode, SourceSelf, SourceLinksBefore);
		const TArray<TSharedPtr<FJsonValue>> BrokenTargetDetail = MCPPinLinksSevered(TargetNode, TargetSelf, TargetLinksBefore);
		const int32 BrokenSourceLinks = BrokenSourceDetail.Num();
		const int32 BrokenTargetLinks = BrokenTargetDetail.Num();
		// The links the schema removed on its own, beyond what a flag asked for.
		const int32 ReplacedLinks = FMath::Max(0, BrokenSourceLinks - PreviousSourceLinks.Num())
			+ FMath::Max(0, BrokenTargetLinks - PreviousTargetLinks.Num());

		for (UEdGraphPin* PreviousPin : PreviousSourceLinks)
		{
			if (PreviousPin && PreviousPin != TargetPin && PreviousPin->GetOwningNode())
			{
				PreviousPin->GetOwningNode()->PinConnectionListChanged(PreviousPin);
			}
		}
		for (UEdGraphPin* PreviousPin : PreviousTargetLinks)
		{
			if (PreviousPin && PreviousPin != SourcePin && PreviousPin->GetOwningNode())
			{
				PreviousPin->GetOwningNode()->PinConnectionListChanged(PreviousPin);
			}
		}

		// Compile and save; deferCompile leaves the compile to blueprint(compile).
		if (bDeferCompile)
		{
			FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
		}
		else
		{
			FKismetEditorUtilities::CompileBlueprint(Blueprint);
		}
		FString SaveError;
		const bool bSaved = SaveAssetPackageChecked(Blueprint, SaveError);

		auto Result = MCPSuccess();
		MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
	MCPNoteCompileDeferred(Result, bDeferCompile);
		if (bAlreadyLinked)
		{
			MCPSetUpdated(Result);
		}
		else
		{
			MCPSetCreated(Result);
		}
		Result->SetStringField(TEXT("path"), AssetPath);
		Result->SetStringField(TEXT("graphName"), GraphName);
		Result->SetStringField(TEXT("sourceNodeId"), SourceNodeId);
		Result->SetStringField(TEXT("sourcePinName"), SourcePinName);
		Result->SetStringField(TEXT("targetNodeId"), TargetNodeId);
		Result->SetStringField(TEXT("targetPinName"), TargetPinName);
		Result->SetBoolField(TEXT("alreadyConnected"), bAlreadyLinked);
		Result->SetNumberField(TEXT("brokenSourceLinks"), BrokenSourceLinks);
		Result->SetNumberField(TEXT("brokenTargetLinks"), BrokenTargetLinks);
		Result->SetArrayField(TEXT("brokenSourceLinkDetail"), BrokenSourceDetail);
		Result->SetArrayField(TEXT("brokenTargetLinkDetail"), BrokenTargetDetail);
		if (ReplacedLinks > 0)
		{
			// Said outright, because nothing in the call asked for it.
			Result->SetNumberField(TEXT("replacedLinks"), ReplacedLinks);
			Result->SetStringField(TEXT("replacedLinksNote"), FString::Printf(TEXT(
				"%d existing link(s) were removed without a break flag: the pin takes a single link, so the graph "
				"schema replaced the old wire with this one. They are included in brokenSourceLinkDetail and "
				"brokenTargetLinkDetail."), ReplacedLinks));
		}

		const int32 BrokenTotal = BrokenSourceLinks + BrokenTargetLinks;
		if (bAlreadyLinked)
		{
			// Only the breaks changed anything, and re-making those is one
			// connect_pins call per link, so no single inverse exists.
			Result->SetBoolField(TEXT("rollbackPossible"), false);
			Result->SetStringField(TEXT("rollbackNote"), FString::Printf(TEXT(
				"The wire already existed; this call only severed %d other link(s). They are named in "
				"brokenSourceLinkDetail and brokenTargetLinkDetail; feed each back through connect_pins to re-make it."),
				BrokenTotal));
		}
		else
		{
			// disconnect_pins breaks exactly the wire this call made.
			TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
			Payload->SetStringField(TEXT("path"), AssetPath);
			Payload->SetStringField(TEXT("graphName"), GraphName);
			Payload->SetStringField(TEXT("nodeId"), SourceNode->NodeGuid.ToString());
			Payload->SetStringField(TEXT("pinName"), SourcePinName);
			Payload->SetStringField(TEXT("linkedNodeId"), TargetNode->NodeGuid.ToString());
			Payload->SetStringField(TEXT("linkedPinName"), TargetPinName);
			MCPSetRollback(Result, TEXT("disconnect_pins"), Payload);
			if (BrokenTotal > 0)
			{
				Result->SetBoolField(TEXT("rollbackLossy"), true);
				Result->SetStringField(TEXT("rollbackNote"), FString::Printf(TEXT(
					"disconnect_pins removes the wire this call made. The %d link(s) this connection severed, by a "
					"break flag or because a single-link pin was rewired, are named in brokenSourceLinkDetail and "
					"brokenTargetLinkDetail; feed each back through connect_pins to re-make it."),
					BrokenTotal));
			}
		}
		return MCPResult(Result);
	}
	else
	{
		// Capture the failure before restoring the exact previous graph state.
		FString ErrorMsg = TEXT("TryCreateConnection failed. Pins may be incompatible.");
		FPinConnectionResponse Response = Schema->CanCreateConnection(SourcePin, TargetPin);
		if (!Response.Message.IsEmpty())
		{
			ErrorMsg = FString::Printf(TEXT("Connection failed: %s"), *Response.Message.ToString());
		}

		for (UEdGraphPin* PreviousPin : RestoreSourceLinks)
		{
			if (PreviousPin && !SourcePin->LinkedTo.Contains(PreviousPin))
			{
				SourcePin->MakeLinkTo(PreviousPin);
			}
		}
		for (UEdGraphPin* PreviousPin : RestoreTargetLinks)
		{
			if (PreviousPin && !TargetPin->LinkedTo.Contains(PreviousPin))
			{
				TargetPin->MakeLinkTo(PreviousPin);
			}
		}
		if (Package && !bWasPackageDirty)
		{
			Package->SetDirtyFlag(false);
		}
		return MCPError(ErrorMsg);
	}
}


TSharedPtr<FJsonValue> FBlueprintHandlers::DeleteNode(const TSharedPtr<FJsonObject>& Params)
{
	// Read before anything can refuse (#1057). Skips the per-call compile (#1346).
	const bool bDeferCompile = OptionalBool(Params, TEXT("deferCompile"), false);
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString GraphName = ReadGraphNameOrSelector(Params, TEXT("EventGraph"));

	FString NodeId;
	if (auto Err = RequireString(Params, TEXT("nodeId"), NodeId)) return Err;

	UBlueprint* Blueprint = LoadBlueprint(AssetPath);
	if (!Blueprint)
	{
		return BlueprintNotFoundError(AssetPath);
	}

	UEdGraph* TargetGraph = FindGraph(Blueprint, GraphName);
	if (!TargetGraph)
	{
		return MCPError(FString::Printf(TEXT("Graph not found: %s"), *GraphName));
	}

	UEdGraphNode* NodeToDelete = FindNodeByGuidOrName(TargetGraph, NodeId);
	if (!NodeToDelete)
	{
		auto Noop = MCPSuccess();
		Noop->SetStringField(TEXT("path"), AssetPath);
		Noop->SetStringField(TEXT("graphName"), GraphName);
		Noop->SetStringField(TEXT("nodeId"), NodeId);
		Noop->SetBoolField(TEXT("alreadyDeleted"), true);
		return MCPResult(Noop);
	}

	const FString NodeClassName = NodeToDelete->GetClass()->GetName();

	// Refuse what the engine itself refuses. CanUserDeleteNode is the per-node
	// authority the editor's own delete consults, and it is context sensitive in
	// a way no class list here could be: a function entry always returns false,
	// a function result returns false only while its signature is not editable,
	// a tunnel returns false inside a tunnel graph but true for a stray one at
	// top level, and macro instances and composites return true. The AnimGraph
	// singletons answer it too - AnimGraphNode_Root, AnimGraphNode_StateResult,
	// AnimGraphNode_TransitionResult and AnimStateEntryNode all return false -
	// and delete_node reaches those graphs, because FindGraph searches every
	// graph the Blueprint owns. Destroying an output pose node or a state
	// machine entry and answering success:true with a note about there being no
	// way to undo it was the wrong question answered politely: the call should
	// not have run.
	if (!NodeToDelete->CanUserDeleteNode())
	{
		return MCPError(FString::Printf(TEXT(
			"Node '%s' (%s) in graph '%s' cannot be deleted: the engine marks it CanUserDeleteNode=false, which is "
			"what a function entry, a locked function return, a tunnel inside its own tunnel graph, an AnimGraph "
			"output pose or a state machine entry node reports. The editor refuses this delete too, and there is no "
			"way to put the node back afterwards, so it is refused here rather than performed and then reported as "
			"unrecoverable. Delete the owning function, macro or state instead if that is what you meant."),
			*NodeId, *NodeClassName, *GraphName));
	}

	// Everything below runs only on a node the engine agreed may be deleted.
	// PrepareForCopying is the editor's own pre-Copy step and the editor always
	// pairs it with PostCopyNode. Here the node is destroyed a few lines later
	// instead, which reaches the same end state, but ONLY because the node is
	// destroyed. So it is called after the CanUserDeleteNode guard, never
	// before: a refused node survives the call and would be left carrying
	// whatever PrepareForCopying did to it with no PostCopyNode to undo it. The
	// base implementation is empty, but it is a real override on several
	// classes (UK2Node_Timeline, UK2Node_AddComponent and
	// UAnimStateTransitionNode among them), and CanUserDeleteNode is a per-node
	// answer any instance can give, so the ordering is what makes the pairing
	// safe rather than any class list.
	//
	// Nothing after the delete can read the node back, so the text the inverse
	// would paste is captured while the node still exists.
	//
	// The EXPORT gate is CanDuplicateNode(), and only that. It says nothing
	// about whether the delete is allowed - CanUserDeleteNode above is the sole
	// authority on that - it decides whether there is any point capturing
	// rollback text, and it is the same question the paste side asks:
	// FGraphObjectTextFactory::CanCreateClass reads CanDuplicateNode off the
	// class default object and skips the whole block when it answers false
	// (EdGraphUtilities.cpp:125-150). Text no importer would accept is text
	// worth not capturing.
	//
	// There is no additional exclusion by node class, because the round trip
	// was traced rather than assumed. FEdGraphUtilities::ExportNodesToText
	// builds an FExportObjectInnerContext and hands it to
	// UExporter::ExportToOutputDevice (EdGraphUtilities.cpp:458-481); the
	// context maps every object to its inners (UnrealExporter.cpp:515-522) and
	// UObjectExporterT3D::ExportText calls ExportObjectInner
	// (EditorExporters.cpp:331-338), which emits each inner as its own nested
	// Begin Object block (UnrealExporter.cpp:571-623). Coming back,
	// FCustomizableTextObjectFactory::ProcessBuffer captures those nested
	// blocks as the node's property text and ImportObjectProperties recreates
	// them as subobjects of the new node (EditorFactories.cpp:5347-5383,
	// EditorObject.cpp:449 and 720-800). So a subgraph a node OWNS travels with
	// it, and one it only references is left alone by the delete and still
	// resolves on paste. What the paste does not restore is named in the
	// rollback note instead of being used to withhold the rollback.
	FString DeletedT3D;
	int32 DeletedLinkCount = 0;
	const bool bIsComposite = NodeToDelete->IsA<UK2Node_Composite>();
	const bool bIsMacroInstance = NodeToDelete->IsA<UK2Node_MacroInstance>();
	const bool bIsEventNode = NodeToDelete->IsA<UK2Node_Event>();
	const bool bIsAddComponent = NodeToDelete->IsA<UK2Node_AddComponent>();
	const bool bIsTimeline = NodeToDelete->IsA<UK2Node_Timeline>();

	// Read off the node while it still exists, because the rollback note built
	// after the removal names both and nothing down there can reach the node
	// again. Each has a stand-in for the case where there is nothing to name,
	// so neither ever prints an empty pair of quotes.
	FString BoundGraphName;
	if (const UK2Node_Composite* AsComposite = Cast<UK2Node_Composite>(NodeToDelete))
	{
		if (AsComposite->BoundGraph) BoundGraphName = AsComposite->BoundGraph->GetName();
	}
	FString AddComponentTemplateName(TEXT("(none)"));
	if (const UK2Node_AddComponent* AsAddComponent = Cast<UK2Node_AddComponent>(NodeToDelete))
	{
		if (const UActorComponent* Template = AsAddComponent->GetTemplateFromNode())
		{
			AddComponentTemplateName = Template->GetName();
		}
	}
	for (const UEdGraphPin* Pin : NodeToDelete->Pins)
	{
		if (Pin) DeletedLinkCount += Pin->LinkedTo.Num();
	}
	// The timeline template the node is bound to, captured whole before the
	// removal below drops it (#1911). UK2Node_Timeline::PrepareForCopying
	// check()s that this template exists, so a node whose template is already
	// gone is exported without that step rather than taking the editor down.
	TSharedPtr<FJsonObject> TimelineSnapshot;
	FString TimelineName;
	if (const UK2Node_Timeline* AsTimeline = Cast<UK2Node_Timeline>(NodeToDelete))
	{
		TimelineName = AsTimeline->TimelineName.ToString();
		TimelineSnapshot = MCPTimelineSnapshot::Capture(Blueprint->FindTimelineTemplateByVariableName(AsTimeline->TimelineName));
	}
	if (NodeToDelete->CanDuplicateNode())
	{
		if (!bIsTimeline || TimelineSnapshot.IsValid()) NodeToDelete->PrepareForCopying();
		TSet<UObject*> NodeSet;
		NodeSet.Add(NodeToDelete);
		FEdGraphUtilities::ExportNodesToText(NodeSet, DeletedT3D);
	}

	// Two removal paths, and the question that picks between them is what the
	// node's DestroyNode override does that the T3D just captured cannot carry
	// back. Engine bodies below were read in a 5.7.4 source tree; every
	// declaration they rest on is present unchanged in the 5.8 headers this
	// plugin builds against.
	//
	// FBlueprintEditorUtils::RemoveNode is the editor's own node deletion
	// (BlueprintEditorUtils.cpp:2751-2790). It clears breakpoints and pin
	// watches, breaks the links through the schema, and then calls
	// DestroyNode. UEdGraph::RemoveNode (EdGraph.cpp:260-279) drops the node
	// out of the Nodes array and breaks its links and stops. The two are not
	// far apart, because UEdGraphNode::DestroyNode's base implementation IS
	// ParentGraph->RemoveNode(this) (EdGraphNode.cpp:554-561): the whole
	// difference is the derived override.
	//
	// Most overrides only release what the node OWNS or unpick references to
	// it, and the delete is wrong without them. UK2Node_Composite::DestroyNode
	// hands BoundGraph to FBlueprintEditorUtils::RemoveGraph
	// (K2Node_Composite.cpp:73-84); skip it and the collapsed graph outlives
	// the node that owned it and stays in the parent graph's SubGraphs with
	// nothing pointing at it. The AnimGraph state, conduit, transition,
	// state-machine and blend-space nodes do the same for their bound graphs,
	// UK2Node_ActorBoundEvent unbinds the level delegate it registered, and
	// UK2Node_Tunnel clears its twin's back-pointer. None of that costs the
	// rollback the subgraph: every one of those graphs is created with the
	// NODE as its outer - CreateNewGraph(this, ...) in AnimStateNode.cpp:134,
	// AnimStateConduitNode.cpp:73, AnimStateTransitionNode.cpp:675 and 698,
	// AnimGraphNode_StateMachineBase.cpp:147 and
	// AnimGraphNode_BlendSpaceGraphBase.cpp:223, 265 and 437 - so it is an
	// inner, the export already carried it, and the paste rebuilds it.
	//
	// Exactly two overrides do something else. They unregister a Blueprint
	// LEVEL archetype that is outered to the generated class rather than to
	// the node, so it is not an inner and the T3D above never carried it.
	// The timeline one now goes through the editor's removal anyway, because
	// its template is captured into the rollback payload instead (see below):
	//
	//   UK2Node_AddComponent::DestroyNode does
	//   BlueprintObj->ComponentTemplates.Remove(Template)
	//   (K2Node_AddComponent.cpp:304-322). PrepareForCopying writes only
	//   TemplateBlueprint (:324-327), so the export carries the template's
	//   NAME and nothing else. On the way back MakeNewComponentTemplate
	//   (:560-611) resolves that name through Blueprint->FindTemplateByName,
	//   which reads the very array the removal emptied, and its
	//   TemplateBlueprint fallback resolves to the same Blueprint and fails
	//   the same way. Worse, the compile below only preserves what is in that
	//   array: FKismetCompilerContext::SaveSubObjectsFromCleanAndSanitizeClass
	//   seeds its keep-list from Blueprint->ComponentTemplates and
	//   Blueprint->Timelines (KismetCompiler.cpp:755-758), so an unregistered
	//   template is sanitized away before any rollback can run. Deleting a
	//   configured Add Component node down this path and replaying the
	//   rollback yields a node with a blank default template.
	//
	//   UK2Node_Timeline::DestroyNode calls RemoveTimeline and then renames
	//   the template into the transient package (K2Node_Timeline.cpp:204-218).
	//   RemoveTimeline drops it from Blueprint->Timelines and calls
	//   MarkAsGarbage on it (BlueprintEditorUtils.cpp:7977-7990). PostPasteNode
	//   recovers the curve tracks only by finding a live UTimelineTemplate with
	//   a matching TimelineGuid through TObjectIterator (:220-238), and a
	//   garbage-marked object survives that search only until the next
	//   collection.
	//
	// The timeline used to keep the plain graph removal too, and the template
	// it left behind kept compiling into a TimelineComponent variable with no
	// node to remove it through (#1911). Now the template's settings, tracks
	// and curve keys are captured into the rollback payload above, the node is
	// destroyed as the editor destroys it, and import_nodes_t3d rebuilds the
	// template from that payload for PostPasteNode to find.
	//
	// So only the Add Component node keeps the plain graph removal, which is
	// what this handler did for every class before the composite fix and which
	// leaves the archetype registered for the rollback to find. Two costs, both
	// stated rather than hidden: the template stays in the Blueprint after the
	// delete, which the rollback note below says outright, and a breakpoint or
	// pin watch on the node is not cleared, because that cleanup lives in
	// FBlueprintEditorUtils::RemoveNode alongside the DestroyNode call this
	// branch is avoiding. A stale breakpoint keeps the removed node alive and
	// displays nowhere; losing a configured component template is worse.
	// Neither class owns a subgraph -
	// UK2Node_Composite is the only override of UEdGraphNode::GetSubGraphs in
	// BlueprintGraph (K2Node_Composite.h:50) - so the orphaned-subgraph bug
	// cannot reach them.
	//
	// bDontRecompile is true because the compile immediately below is this
	// handler's own. It is not a promise that nothing recompiles: a composite
	// reaches RemoveGraph with EGraphRemoveFlags::Recompile, and that calls
	// MarkBlueprintAsStructurallyModified on its own way out
	// (BlueprintEditorUtils.cpp:2575-2578).
	const bool bDestroyUnregistersArchetype = bIsAddComponent;
	// A state machine node (state, conduit, alias, transition) goes through the
	// same teardown as animation(remove_state): every transition touching it and
	// every bound graph, or the next compile fails.
	UAnimStateNodeBase* AnimStateNode = Cast<UAnimStateNodeBase>(NodeToDelete);
	MCPAnimStateGraph::FStateTeardown AnimTeardown;
	if (AnimStateNode)
	{
		UEdGraph* OwningGraph = NodeToDelete->GetGraph() ? NodeToDelete->GetGraph() : TargetGraph;
		AnimTeardown = MCPAnimStateGraph::RemoveStateWithTransitions(Blueprint, OwningGraph, AnimStateNode);
	}
	else if (bDestroyUnregistersArchetype)
	{
		NodeToDelete->BreakAllNodeLinks();
		TargetGraph->RemoveNode(NodeToDelete);
	}
	else
	{
		FBlueprintEditorUtils::RemoveNode(Blueprint, NodeToDelete, /*bDontRecompile*/ true);
	}

	// deferCompile leaves the compile to blueprint(compile).
	if (bDeferCompile)
	{
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
	}
	else
	{
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
	}
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Blueprint, SaveError);

	auto Result = MCPSuccess();
	MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
	MCPNoteCompileDeferred(Result, bDeferCompile);
	Result->SetStringField(TEXT("path"), AssetPath);
	Result->SetStringField(TEXT("graphName"), GraphName);
	Result->SetStringField(TEXT("nodeId"), NodeId);
	Result->SetBoolField(TEXT("deleted"), true);
	if (bIsTimeline)
	{
		Result->SetStringField(TEXT("timelineName"), TimelineName);
		Result->SetBoolField(TEXT("timelineTemplateRemoved"),
			Blueprint->FindTimelineTemplateByVariableName(FName(*TimelineName)) == nullptr);
	}
	if (AnimStateNode)
	{
		Result->SetArrayField(TEXT("removedTransitions"), AnimTeardown.RemovedTransitions);
		Result->SetNumberField(TEXT("removedTransitionCount"), AnimTeardown.RemovedTransitions.Num());
		Result->SetNumberField(TEXT("sharedRuleGraphsKept"), AnimTeardown.SharedRuleGraphsKept);
		Result->SetBoolField(TEXT("wasEntryState"), AnimTeardown.bWasEntryState);
		if (AnimTeardown.bWasEntryState)
		{
			Result->SetStringField(TEXT("warning"),
				TEXT("This was the state machine's entry state, so the machine now has no initial state. ")
				TEXT("Point it at another state with animation(set_state_machine_entry)."));
		}
	}

	// The inverse is import_nodes_t3d fed the node's own exported text. It puts
	// an equivalent node back in the same graph, but either removal path above
	// severed every wire and the paste mints a fresh GUID, so this is lossy in
	// at least two named ways rather than a clean undo.
	if (!DeletedT3D.IsEmpty())
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), AssetPath);
		Payload->SetStringField(TEXT("graphName"), GraphName);
		Payload->SetStringField(TEXT("t3d"), DeletedT3D);
		if (TimelineSnapshot.IsValid())
		{
			Payload->SetArrayField(TEXT("timelineTemplates"), { MakeShared<FJsonValueObject>(TimelineSnapshot) });
		}
		MCPSetRollback(Result, TEXT("import_nodes_t3d"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), true);

		// Everything appended here is a property of the class that was deleted,
		// and each clause is a behaviour that was read out of the engine rather
		// than inferred from the node's name.
		FString Note = FString::Printf(TEXT(
			"import_nodes_t3d pastes the node back carrying the properties the export captured, but the %d pin "
			"link(s) this delete broke do NOT come back and have to be re-made with connect_pins, and the pasted "
			"node gets a new nodeId, so '%s' will not address it afterwards."),
			DeletedLinkCount, *NodeId);
		if (bIsComposite)
		{
			Note += TEXT(
				" The collapsed graph comes back with the node, under a DIFFERENT NAME. A composite's BoundGraph is "
				"created with the node itself as its outer (UK2Node_Composite::PostPlacedNewNode), so the export "
				"carries the subgraph and its contents inline rather than a reference to them, and "
				"UK2Node_Composite::PostPasteNode rewires the entry and exit tunnels of the graph the paste rebuilt. "
				"That same PostPasteNode ends by calling RenameBoundGraphCloseToName, which starts its counter at 2 "
				"and always formats '<name>_<n>' without ever trying the bare name.");
			Note += BoundGraphName.IsEmpty()
				? FString(TEXT(
					" So the restored subgraph is addressed by a suffixed name, not the one it had. Read it back with "
					"list_graphs before addressing it by graphName."))
				: FString::Printf(TEXT(
					" So the subgraph named '%s' comes back as '%s_2', or the next free index if that is taken. "
					"Address it by that name afterwards, not by the old one."),
					*BoundGraphName, *BoundGraphName);
		}
		if (bIsAddComponent)
		{
			Note += FString::Printf(TEXT(
				" This node's component template survives the delete on purpose. The template is outered to the "
				"generated class rather than to the node, so it is not carried by the exported text, and "
				"UK2Node_AddComponent::PostPasteNode resolves it by NAME through Blueprint->FindTemplateByName. The "
				"delete therefore leaves '%s' registered in the Blueprint's ComponentTemplates so the paste can copy "
				"its properties onto the new template it mints. The cost is an orphan either way: until you roll "
				"back, the Blueprint holds a component template no node references, and after a rollback that "
				"original stays alongside the copy the paste created."),
				*AddComponentTemplateName);
		}
		if (bIsTimeline && TimelineSnapshot.IsValid())
		{
			Note += FString::Printf(TEXT(
				" The timeline template '%s' was removed with the node, as the editor's delete removes it, so the "
				"Blueprint no longer compiles a TimelineComponent for it. Its length, flags, tick group, tracks and "
				"curve keys travel in timelineTemplates, which import_nodes_t3d rebuilds before pasting so the node "
				"comes back with the same timeline under the same name, unless that name has been taken since."),
				*TimelineName);
		}
		else if (bIsTimeline)
		{
			Note += FString::Printf(TEXT(
				" The node named timeline '%s', but the Blueprint held no template of that name, so nothing was "
				"captured: the paste gets a new empty timeline."), *TimelineName);
		}
		if (bIsMacroInstance)
		{
			Note += TEXT(
				" The macro definition itself was never touched: a macro instance holds only an "
				"FGraphReference to a graph that lives in the macro library or in this Blueprint's own macro "
				"graphs, so deleting the instance leaves the definition in place and the exported reference still "
				"resolves when the node is pasted back.");
		}
		if (bIsEventNode)
		{
			Note += TEXT(
				" One case is not a clean restore: if an event of the same name exists again by the time the paste "
				"runs, UK2Node_Event::CanPasteHere refuses and the paste substitutes a Custom Event in its place "
				"(UEdGraphSchema_K2::CreateSubstituteNode), which overrides nothing. Paste back into the state the "
				"delete left, not after re-adding the event.");
		}
		if (AnimStateNode && AnimTeardown.RemovedTransitions.Num() > 0)
		{
			Note += FString::Printf(TEXT(
				" The %d transition(s) removed with this state are not restored. They are listed in removedTransitions "
				"so they can be replayed with animation(add_transition)."),
				AnimTeardown.RemovedTransitions.Num());
		}
		Result->SetStringField(TEXT("rollbackNote"), Note);
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(TEXT(
			"Node '%s' (%s) reported itself non-duplicatable through CanDuplicateNode, or exported to empty "
			"text, so there is nothing for import_nodes_t3d to paste back and no inverse is offered. The paste side "
			"reads the same CanDuplicateNode and would refuse the block, so exporting it would have produced a "
			"rollback that does nothing. Rebuild the node with add_node."),
			*NodeId, *NodeClassName));
	}
	return MCPResult(Result);
}


// ---------------------------------------------------------------------------
// refresh_node: the editor's Refresh Node. Rebuilds the pins from the node's
// current definition; breakOrphanedPins also clears pins that only survive
// because they are still linked (a removed enum value, a deleted parameter).
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FBlueprintHandlers::RefreshNode(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString GraphName = ReadGraphNameOrSelector(Params, TEXT("EventGraph"));

	FString NodeId;
	if (auto Err = RequireString(Params, TEXT("nodeId"), NodeId)) return Err;

	const bool bBreakOrphanedPins = OptionalBool(Params, TEXT("breakOrphanedPins"), false);

	UBlueprint* Blueprint = LoadBlueprint(AssetPath);
	if (!Blueprint) return BlueprintNotFoundError(AssetPath);

	UEdGraph* TargetGraph = FindGraph(Blueprint, GraphName);
	if (!TargetGraph) return MCPError(FString::Printf(TEXT("Graph not found: %s"), *GraphName));

	UEdGraphNode* Node = FindNodeByGuidOrName(TargetGraph, NodeId);
	if (!Node) return MCPError(FString::Printf(TEXT("Node not found: %s"), *NodeId));

	const UEdGraphSchema* Schema = Node->GetSchema();
	if (!Schema) return MCPError(TEXT("Node has no schema"));

	auto DescribeLink = [](const UEdGraphPin* LinkedPin)
	{
		const UEdGraphNode* Owner = LinkedPin->GetOwningNode();
		TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("nodeId"), Owner ? Owner->NodeGuid.ToString() : FString());
		O->SetStringField(TEXT("pinName"), LinkedPin->PinName.ToString());
		O->SetStringField(TEXT("direction"), LinkedPin->Direction == EGPD_Input ? TEXT("input") : TEXT("output"));
		return O;
	};
	// Pin name, category and link count per pin: enough to tell whether the
	// rebuild changed anything.
	auto PinSignature = [](const UEdGraphNode* N)
	{
		TArray<FString> Parts;
		for (const UEdGraphPin* Pin : N->Pins)
		{
			if (!Pin) continue;
			Parts.Add(FString::Printf(TEXT("%s:%s:%s:%d:%d"), *Pin->PinName.ToString(),
				*Pin->PinType.PinCategory.ToString(), *Pin->PinType.PinSubCategory.ToString(),
				Pin->LinkedTo.Num(), Pin->bOrphanedPin ? 1 : 0));
		}
		return FString::Join(Parts, TEXT("|"));
	};
	auto OrphanedPins = [&DescribeLink](const UEdGraphNode* N)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		for (const UEdGraphPin* Pin : N->Pins)
		{
			if (!Pin || !Pin->bOrphanedPin) continue;
			TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
			O->SetStringField(TEXT("pinName"), Pin->PinName.ToString());
			O->SetStringField(TEXT("direction"), Pin->Direction == EGPD_Input ? TEXT("input") : TEXT("output"));
			TArray<TSharedPtr<FJsonValue>> Links;
			for (const UEdGraphPin* Linked : Pin->LinkedTo)
			{
				if (Linked) Links.Add(MakeShared<FJsonValueObject>(DescribeLink(Linked)));
			}
			O->SetArrayField(TEXT("links"), Links);
			Out.Add(MakeShared<FJsonValueObject>(O));
		}
		return Out;
	};

	const FString Before = PinSignature(Node);
	const int32 PinsBefore = Node->Pins.Num();

	Schema->ReconstructNode(*Node);

	// An orphaned pin survives a rebuild only while it is linked, so breaking
	// its links and rebuilding again removes it.
	TArray<TSharedPtr<FJsonValue>> BrokenOrphanLinks;
	if (bBreakOrphanedPins)
	{
		TArray<UEdGraphPin*> Orphans;
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && Pin->bOrphanedPin && Pin->LinkedTo.Num() > 0) Orphans.Add(Pin);
		}
		for (UEdGraphPin* Pin : Orphans)
		{
			for (const UEdGraphPin* Linked : Pin->LinkedTo)
			{
				if (!Linked) continue;
				TSharedPtr<FJsonObject> O = DescribeLink(Linked);
				O->SetStringField(TEXT("orphanedPin"), Pin->PinName.ToString());
				BrokenOrphanLinks.Add(MakeShared<FJsonValueObject>(O));
			}
			Schema->BreakPinLinks(*Pin, true);
		}
		if (Orphans.Num() > 0)
		{
			Schema->ReconstructNode(*Node);
		}
	}

	const FString After = PinSignature(Node);
	const bool bChanged = Before != After || BrokenOrphanLinks.Num() > 0;
	const TArray<TSharedPtr<FJsonValue>> RemainingOrphans = OrphanedPins(Node);

	bool bSaveRan = false, bSaved = false;
	FString SaveError;
	if (bChanged)
	{
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
		bSaved = SaveAssetPackageChecked(Blueprint, SaveError);
		bSaveRan = true;
	}

	auto Result = MCPSuccess();
	if (bSaveRan) MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
	if (bChanged)
	{
		MCPSetUpdated(Result);
	}
	else
	{
		MCPSetExisted(Result);
	}
	Result->SetBoolField(TEXT("unchanged"), !bChanged);
	Result->SetStringField(TEXT("path"), AssetPath);
	Result->SetStringField(TEXT("graphName"), GraphName);
	Result->SetStringField(TEXT("nodeId"), Node->NodeGuid.ToString());
	Result->SetNumberField(TEXT("pinsBefore"), PinsBefore);
	Result->SetNumberField(TEXT("pinsAfter"), Node->Pins.Num());
	Result->SetArrayField(TEXT("brokenOrphanLinks"), BrokenOrphanLinks);
	Result->SetArrayField(TEXT("orphanedPins"), RemainingOrphans);
	if (RemainingOrphans.Num() > 0)
	{
		Result->SetStringField(TEXT("note"), TEXT(
			"Some pins are orphaned: they no longer exist on the node's definition but are still linked, which fails "
			"the compile. Pass breakOrphanedPins=true, or break those links with disconnect_pins."));
	}
	MCPSetNoRollback(Result, BrokenOrphanLinks.Num() > 0
		? FString(TEXT("A rebuild restores nothing it removed. The links broken on orphaned pins are listed in "
			"brokenOrphanLinks, and those pins no longer exist, so they cannot be re-made."))
		: FString(TEXT("A rebuild derives the pins from the node's current definition; there is no earlier pin set "
			"to return to.")));
	return MCPResult(Result);
}


// ---------------------------------------------------------------------------
// disconnect_pins: break one link (linkedNodeId, optionally linkedPinName) or
// every link on a pin. The inverse of connect_pins.
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FBlueprintHandlers::DisconnectPins(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString GraphName = ReadGraphNameOrSelector(Params, TEXT("EventGraph"));

	FString NodeId;
	if (auto Err = RequireString(Params, TEXT("nodeId"), NodeId)) return Err;

	FString PinName;
	if (auto Err = RequireString(Params, TEXT("pinName"), PinName)) return Err;

	const FString LinkedNodeId = OptionalString(Params, TEXT("linkedNodeId"));
	const FString LinkedPinName = OptionalString(Params, TEXT("linkedPinName"));

	UBlueprint* Blueprint = LoadBlueprint(AssetPath);
	if (!Blueprint) return BlueprintNotFoundError(AssetPath);

	UEdGraph* TargetGraph = FindGraph(Blueprint, GraphName);
	if (!TargetGraph) return MCPError(FString::Printf(TEXT("Graph not found: %s"), *GraphName));

	UEdGraphNode* Node = FindNodeByGuidOrName(TargetGraph, NodeId);
	if (!Node) return MCPError(FString::Printf(TEXT("Node not found: %s"), *NodeId));

	UEdGraphPin* Pin = nullptr;
	TArray<FString> PinNames;
	for (UEdGraphPin* Candidate : Node->Pins)
	{
		if (!Candidate) continue;
		PinNames.Add(Candidate->PinName.ToString());
		if (!Pin && Candidate->PinName.ToString() == PinName) Pin = Candidate;
	}
	if (!Pin)
	{
		return MCPError(FString::Printf(TEXT("Pin not found: '%s' on node '%s'. Pins: %s"),
			*PinName, *NodeId, *FString::Join(PinNames, TEXT(", "))));
	}

	UEdGraphNode* LinkedNode = nullptr;
	if (!LinkedNodeId.IsEmpty())
	{
		LinkedNode = FindNodeByGuidOrName(TargetGraph, LinkedNodeId);
		if (!LinkedNode) return MCPError(FString::Printf(TEXT("Linked node not found: %s"), *LinkedNodeId));
	}

	TArray<UEdGraphPin*> ToBreak;
	for (UEdGraphPin* Linked : Pin->LinkedTo)
	{
		if (!Linked) continue;
		if (LinkedNode && Linked->GetOwningNode() != LinkedNode) continue;
		if (!LinkedPinName.IsEmpty() && Linked->PinName.ToString() != LinkedPinName) continue;
		ToBreak.Add(Linked);
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), AssetPath);
	Result->SetStringField(TEXT("graphName"), GraphName);
	Result->SetStringField(TEXT("nodeId"), Node->NodeGuid.ToString());
	Result->SetStringField(TEXT("pinName"), PinName);

	if (ToBreak.Num() == 0)
	{
		MCPSetExisted(Result);
		Result->SetBoolField(TEXT("alreadyDisconnected"), true);
		Result->SetNumberField(TEXT("brokenLinkCount"), 0);
		Result->SetArrayField(TEXT("brokenLinks"), TArray<TSharedPtr<FJsonValue>>());
		return MCPResult(Result);
	}

	const UEdGraphSchema* Schema = TargetGraph->GetSchema();
	if (!Schema) return MCPError(TEXT("Graph has no schema"));

	TArray<TSharedPtr<FJsonValue>> BrokenLinks;
	for (UEdGraphPin* Linked : ToBreak)
	{
		const UEdGraphNode* Owner = Linked->GetOwningNode();
		TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("nodeId"), Owner ? Owner->NodeGuid.ToString() : FString());
		O->SetStringField(TEXT("pinName"), Linked->PinName.ToString());
		O->SetStringField(TEXT("direction"), Linked->Direction == EGPD_Input ? TEXT("input") : TEXT("output"));
		BrokenLinks.Add(MakeShared<FJsonValueObject>(O));
	}

	// One link: the inverse is a single connect_pins, output side as source.
	TSharedPtr<FJsonObject> Payload;
	if (ToBreak.Num() == 1)
	{
		UEdGraphPin* Other = ToBreak[0];
		const bool bPinIsSource = Pin->Direction == EGPD_Output;
		UEdGraphPin* SourcePin = bPinIsSource ? Pin : Other;
		UEdGraphPin* TargetPinForRollback = bPinIsSource ? Other : Pin;
		if (SourcePin->GetOwningNode() && TargetPinForRollback->GetOwningNode())
		{
			Payload = MakeShared<FJsonObject>();
			Payload->SetStringField(TEXT("path"), AssetPath);
			Payload->SetStringField(TEXT("graphName"), GraphName);
			Payload->SetStringField(TEXT("sourceNodeId"), SourcePin->GetOwningNode()->NodeGuid.ToString());
			Payload->SetStringField(TEXT("sourcePin"), SourcePin->PinName.ToString());
			Payload->SetStringField(TEXT("targetNodeId"), TargetPinForRollback->GetOwningNode()->NodeGuid.ToString());
			Payload->SetStringField(TEXT("targetPin"), TargetPinForRollback->PinName.ToString());
		}
	}

	for (UEdGraphPin* Linked : ToBreak)
	{
		Schema->BreakSinglePinLink(Pin, Linked);
	}

	FKismetEditorUtilities::CompileBlueprint(Blueprint);
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Blueprint, SaveError);

	MCPSetUpdated(Result);
	MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
	Result->SetBoolField(TEXT("alreadyDisconnected"), false);
	Result->SetNumberField(TEXT("brokenLinkCount"), BrokenLinks.Num());
	Result->SetArrayField(TEXT("brokenLinks"), BrokenLinks);
	if (Payload.IsValid())
	{
		MCPSetRollback(Result, TEXT("connect_pins"), Payload);
	}
	else
	{
		MCPSetNoRollback(Result, FString::Printf(TEXT(
			"%d links were broken and one call re-makes one link. Each is listed in brokenLinks with its nodeId, "
			"pinName and direction; feed each back through connect_pins against '%s' on this node."),
			BrokenLinks.Num(), *PinName));
	}
	return MCPResult(Result);
}


TSharedPtr<FJsonValue> FBlueprintHandlers::SetNodeProperty(const TSharedPtr<FJsonObject>& Params)
{
	// Read before anything can refuse (#1057). Skips the per-call compile (#1346).
	const bool bDeferCompile = OptionalBool(Params, TEXT("deferCompile"), false);
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString GraphName = OptionalString(Params, TEXT("graphName"), TEXT("EventGraph"));

	FString NodeId;
	if (auto Err = RequireString(Params, TEXT("nodeId"), NodeId)) return Err;

	FString PinName;
	if (auto Err = RequireString(Params, TEXT("propertyName"), PinName)) return Err;

	FString DefaultValue;
	if (auto Err = RequireString(Params, TEXT("value"), DefaultValue)) return Err;

	UBlueprint* Blueprint = LoadBlueprint(AssetPath);
	if (!Blueprint)
	{
		return BlueprintNotFoundError(AssetPath);
	}

	UEdGraph* TargetGraph = FindGraph(Blueprint, GraphName);
	if (!TargetGraph)
	{
		return MCPError(FString::Printf(TEXT("Graph not found: %s"), *GraphName));
	}

	// Find the node
	UEdGraphNode* TargetNode = FindNodeByGuidOrName(TargetGraph, NodeId);
	if (!TargetNode)
	{
		return MCPError(FString::Printf(TEXT("Node not found: %s"), *NodeId));
	}

	// First try to find a pin with this name
	UEdGraphPin* TargetPin = nullptr;
	for (UEdGraphPin* Pin : TargetNode->Pins)
	{
		if (Pin && Pin->PinName.ToString() == PinName)
		{
			TargetPin = Pin;
			break;
		}
	}

	bool bSetViaPin = false;
	bool bSetViaProperty = false;
	FString PrevValue;
	bool bHasPrevValue = false;

	// #743: FText pins keep their literal in DefaultTextValue. Reading and
	// writing DefaultValue for them compared an always-empty string, so the
	// no-op check never fired and rollback captured the wrong previous value.
	const bool bIsTextPin = TargetPin
		&& TargetPin->PinType.PinCategory == UEdGraphSchema_K2::PC_Text;

	if (TargetPin)
	{
		// Capture previous pin default for rollback
		PrevValue = bIsTextPin ? TargetPin->DefaultTextValue.ToString() : TargetPin->DefaultValue;
		bHasPrevValue = true;
		// No-op short-circuit: pin default already matches
		if (PrevValue == DefaultValue)
		{
			auto Noop = MCPSuccess();
			MCPSetExisted(Noop);
			Noop->SetStringField(TEXT("path"), AssetPath);
			Noop->SetStringField(TEXT("graphName"), GraphName);
			Noop->SetStringField(TEXT("nodeId"), NodeId);
			Noop->SetStringField(TEXT("propertyName"), PinName);
			Noop->SetStringField(TEXT("value"), DefaultValue);
			return MCPResult(Noop);
		}
		// Set pin default value using the graph's own schema
		const UEdGraphSchema* Schema = TargetGraph->GetSchema();
		if (Schema)
		{
			if (bIsTextPin)
			{
				Schema->TrySetDefaultText(*TargetPin, FText::FromString(DefaultValue));
			}
			else
			{
				Schema->TrySetDefaultValue(*TargetPin, DefaultValue);
			}
			TargetNode->PinDefaultValueChanged(TargetPin);
			bSetViaPin = true;
		}
	}

	if (!bSetViaPin)
	{
		// No pin found -- try setting as a node property via reflection.
		// Supports dotted paths like "Node.IKBone.BoneName" for AnimGraph inner structs.
		TArray<FString> PathParts;
		PinName.ParseIntoArray(PathParts, TEXT("."));

		UStruct* CurrentStruct = TargetNode->GetClass();
		void* CurrentContainer = TargetNode;
		FProperty* FinalProp = nullptr;

		for (int32 i = 0; i < PathParts.Num(); i++)
		{
			FProperty* Prop = CurrentStruct->FindPropertyByName(FName(*PathParts[i]));
			if (!Prop) break;

			if (i < PathParts.Num() - 1)
			{
				// Intermediate path segment -- drill into struct
				FStructProperty* StructProp = CastField<FStructProperty>(Prop);
				if (!StructProp) break;
				CurrentContainer = StructProp->ContainerPtrToValuePtr<void>(CurrentContainer);
				CurrentStruct = StructProp->Struct;
			}
			else
			{
				FinalProp = Prop;
			}
		}

		if (FinalProp)
		{
			void* ValuePtr = FinalProp->ContainerPtrToValuePtr<void>(CurrentContainer);
			// ImportText_Direct returns nullptr on parse failure. Previously we
			// ignored that - a malformed DefaultValue silently corrupted the
			// node's default. Now we surface the failure as an error so callers
			// see the bad input immediately rather than at compile time.
			const TCHAR* Parsed = FinalProp->ImportText_Direct(*DefaultValue, ValuePtr, nullptr, PPF_None);
			if (Parsed == nullptr)
			{
				return MCPError(FString::Printf(
					TEXT("DefaultValue '%s' is not valid for property '%s' (type %s). Use UE's text format (e.g. `(X=1,Y=2,Z=3)` for FVector)."),
					*DefaultValue, *FinalProp->GetName(), *FinalProp->GetCPPType()));
			}
			TargetNode->PostEditChange();
			// #325: writing pin-defining properties on a K2Node (e.g. VariableReference
			// on K2Node_VariableGet, FunctionReference on K2Node_CallFunction) leaves
			// the node's pins frozen at the old class until ReconstructNode is called.
			// PostEditChange alone does not rebuild pins. Run reconstruct so any
			// subsequent connect_pins call sees the up-to-date pin types.
			if (UK2Node* AsK2 = Cast<UK2Node>(TargetNode))
			{
				AsK2->ReconstructNode();
			}
			bSetViaProperty = true;
		}
	}

	if (!bSetViaPin && !bSetViaProperty)
	{
		// Neither pin nor property found -- build a helpful error
		TArray<FString> PinNames;
		for (UEdGraphPin* Pin : TargetNode->Pins)
		{
			if (Pin) PinNames.Add(Pin->PinName.ToString());
		}

		TArray<FString> PropNames;
		for (TFieldIterator<FProperty> It(TargetNode->GetClass()); It; ++It)
		{
			PropNames.Add(It->GetName());
		}

		return MCPError(FString::Printf(
			TEXT("'%s' not found as pin or property. Pins: [%s]. Properties: [%s]"),
			*PinName, *FString::Join(PinNames, TEXT(", ")), *FString::Join(PropNames, TEXT(", "))));
	}

	// Compile and save; deferCompile leaves the compile to blueprint(compile).
	if (bDeferCompile)
	{
		FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
	}
	else
	{
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
	}
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Blueprint, SaveError);

	auto Result = MCPSuccess();
	MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
	MCPNoteCompileDeferred(Result, bDeferCompile);
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("path"), AssetPath);
	Result->SetStringField(TEXT("graphName"), GraphName);
	Result->SetStringField(TEXT("nodeId"), NodeId);
	Result->SetStringField(TEXT("propertyName"), PinName);
	Result->SetStringField(TEXT("value"), DefaultValue);
	Result->SetStringField(TEXT("setVia"), bSetViaPin ? TEXT("pin") : TEXT("property"));

	// Rollback: self-inverse with previous pin default value (pin path only; property path has no reliable previous capture)
	if (bSetViaPin && bHasPrevValue)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), AssetPath);
		Payload->SetStringField(TEXT("graphName"), GraphName);
		Payload->SetStringField(TEXT("nodeId"), NodeId);
		Payload->SetStringField(TEXT("pinName"), PinName);
		Payload->SetStringField(TEXT("defaultValue"), PrevValue);
		MCPSetRollback(Result, TEXT("set_node_property"), Payload);
	}
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// Resolve a component template on a Blueprint by name.
//
// Child Blueprints do NOT own inherited components in their own SCS - the
// component templates live on the parent Blueprint's SCS. Writing through
// the parent's template corrupts the parent for every descendant. For
// inherited components we must route writes through the child's
// UInheritableComponentHandler, which stores per-child override templates
// (equivalent of SubobjectDataBlueprintFunctionLibrary.get_object_for_blueprint
// in Python, as opposed to the read-only shared get_object).
//
// bForWrite=true: always returns a write-safe template. For inherited
//   components this means the child's ICH override (creating one if none
//   exists yet). Never returns the shared parent template for a write.
//
// bForWrite=false: returns the child's ICH override if one exists
//   (so reads reflect what writes would mutate), otherwise falls back to
//   the parent template (which holds the effective default).
//
// OutAvailable is populated with candidate component names (own SCS +
// inherited + CDO) for error messages when the lookup fails.
UActorComponent* ResolveComponentTemplate(
	UBlueprint* Blueprint,
	const FString& ComponentName,
	bool bForWrite,
	bool& bOutIsInherited,
	TArray<FString>& OutAvailable)
{
	bOutIsInherited = false;
	OutAvailable.Reset();
	if (!Blueprint) return nullptr;

	// 1) Own SCS - child's own components, write directly.
	if (USimpleConstructionScript* SCS = Blueprint->SimpleConstructionScript)
	{
		for (USCS_Node* Node : SCS->GetAllNodes())
		{
			if (!Node || !Node->ComponentTemplate) continue;
			OutAvailable.AddUnique(Node->GetVariableName().ToString());
			if (Node->GetVariableName().ToString() == ComponentName ||
				Node->ComponentTemplate->GetName() == ComponentName)
			{
				return Node->ComponentTemplate;
			}
		}
	}

	// 2) Walk parent BP chain for inherited SCS components.
	USCS_Node* InheritedNode = nullptr;
	UClass* ParentClass = Blueprint->ParentClass;
	while (ParentClass && !InheritedNode)
	{
		if (UBlueprint* ParentBP = Cast<UBlueprint>(ParentClass->ClassGeneratedBy))
		{
			if (USimpleConstructionScript* ParentSCS = ParentBP->SimpleConstructionScript)
			{
				for (USCS_Node* Node : ParentSCS->GetAllNodes())
				{
					if (!Node || !Node->ComponentTemplate) continue;
					OutAvailable.AddUnique(Node->GetVariableName().ToString());
					if (Node->GetVariableName().ToString() == ComponentName ||
						Node->ComponentTemplate->GetName() == ComponentName)
					{
						InheritedNode = Node;
						break;
					}
				}
			}
			ParentClass = ParentBP->ParentClass;
		}
		else
		{
			break;
		}
	}

	if (InheritedNode)
	{
		bOutIsInherited = true;
		FComponentKey Key(InheritedNode);

		// Look up any existing override on this specific child BP.
		UInheritableComponentHandler* ICH =
			Blueprint->GetInheritableComponentHandler(/*bCreateIfNecessary=*/bForWrite);
		UActorComponent* Override = ICH ? ICH->GetOverridenComponentTemplate(Key) : nullptr;

		if (bForWrite)
		{
			// Must never write through the shared parent template - that
			// would mutate the parent and every other descendant.
			if (!Override && ICH)
			{
				Override = ICH->CreateOverridenComponentTemplate(Key);
			}
			return Override; // null only if ICH creation failed
		}
		else
		{
			return Override ? Override : ToRawPtr(InheritedNode->ComponentTemplate);
		}
	}

	// 3) CDO fallback - catches native C++ components and anything the
	// SCS walk missed. The CDO component pointer is the right write target
	// for default-value overrides on inherited native components: mutating
	// it lands on the Blueprint's GeneratedClass CDO, which is what spawns
	// new instances at runtime. Names match by component instance name,
	// instance prefix, or FObjectProperty variable name (#211: declarations
	// like UPROPERTY() UCharacterMovementComponent* CharacterMovement; expose
	// the property name "CharacterMovement", which is what callers reach
	// for, not the construct-time instance name "CharMoveComp").
	if (Blueprint->GeneratedClass)
	{
		if (AActor* ActorCDO = Cast<AActor>(Blueprint->GeneratedClass->GetDefaultObject(false)))
		{
			TInlineComponentArray<UActorComponent*> Components;
			ActorCDO->GetComponents(Components);
			for (UActorComponent* C : Components)
			{
				if (!C) continue;
				OutAvailable.AddUnique(C->GetName());
				if (C->GetName() == ComponentName ||
					C->GetName().StartsWith(ComponentName + TEXT("_")) ||
					C->GetFName().ToString() == ComponentName)
				{
					return C;
				}
			}
			// FObjectProperty lookup: walk class properties for an
			// FObjectProperty named ComponentName whose value points at a
			// component on the CDO.
			if (FObjectProperty* OP = CastField<FObjectProperty>(ActorCDO->GetClass()->FindPropertyByName(FName(*ComponentName))))
			{
				if (OP->PropertyClass && OP->PropertyClass->IsChildOf(UActorComponent::StaticClass()))
				{
					if (UObject* Obj = OP->GetObjectPropertyValue_InContainer(ActorCDO))
					{
						if (UActorComponent* AC = Cast<UActorComponent>(Obj))
						{
							OutAvailable.AddUnique(ComponentName);
							return AC;
						}
					}
				}
			}
		}
	}

	// Class selectors are a fallback after instance and property names. Resolve
	// the unique candidate by its name again so inherited SCS writes still use
	// the child's ICH, never the shared parent template.
	if (UClass* ComponentClass = MCPResolveClassOfType(ComponentName, UActorComponent::StaticClass()))
	{
		TArray<FString> Matches;
		for (UClass* Class = Blueprint->GeneratedClass; Class; Class = Class->GetSuperClass())
		{
			UBlueprint* OwnerBP = Cast<UBlueprint>(Class->ClassGeneratedBy);
			if (!OwnerBP || !OwnerBP->SimpleConstructionScript) continue;
			for (USCS_Node* Node : OwnerBP->SimpleConstructionScript->GetAllNodes())
			{
				if (Node && Node->ComponentTemplate && Node->ComponentTemplate->IsA(ComponentClass))
					Matches.AddUnique(Node->GetVariableName().ToString());
			}
		}
		if (Blueprint->GeneratedClass)
		{
			if (AActor* CDO = Cast<AActor>(Blueprint->GeneratedClass->GetDefaultObject(false)))
			{
				TInlineComponentArray<UActorComponent*> Components;
				CDO->GetComponents(Components);
				for (UActorComponent* Component : Components)
				{
					if (Component && Component->IsA(ComponentClass)) Matches.AddUnique(Component->GetName());
				}
			}
		}
		if (Matches.Num() == 1)
			return ResolveComponentTemplate(Blueprint, Matches[0], bForWrite, bOutIsInherited, OutAvailable);
	}
	return nullptr;
}

// set_component_property -- Set a property on an SCS component template
// Params: assetPath, componentName, propertyName, value
// ---------------------------------------------------------------------------


// ─── #102 read_node_property ────────────────────────────────────────
TSharedPtr<FJsonValue> FBlueprintHandlers::ReadNodeProperty(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString GraphName = OptionalString(Params, TEXT("graphName"), TEXT("EventGraph"));
	FString NodeId;
	if (auto Err = RequireString(Params, TEXT("nodeId"), NodeId)) return Err;
	FString PinOrProp;
	if (auto Err = RequireString(Params, TEXT("propertyName"), PinOrProp)) return Err;

	UBlueprint* Blueprint = LoadBlueprint(AssetPath);
	if (!Blueprint) return MCPError(TEXT("Blueprint not found"));
	UEdGraph* Graph = FindGraph(Blueprint, GraphName);
	if (!Graph) return MCPError(FString::Printf(TEXT("Graph not found: %s"), *GraphName));
	UEdGraphNode* Node = FindNodeByGuidOrName(Graph, NodeId);
	if (!Node) return MCPError(FString::Printf(TEXT("Node not found: %s"), *NodeId));

	auto Result = MCPSuccess();
	for (UEdGraphPin* Pin : Node->Pins)
	{
		if (Pin && Pin->PinName.ToString() == PinOrProp)
		{
			Result->SetStringField(TEXT("pinName"), PinOrProp);
			MCPWritePinDefaults(Result, Pin);
			return MCPResult(Result);
		}
	}

	TArray<FString> Parts; PinOrProp.ParseIntoArray(Parts, TEXT("."));
	UStruct* Cur = Node->GetClass();
	void* Container = Node;
	FProperty* Final = nullptr;
	for (int32 i = 0; i < Parts.Num(); ++i)
	{
		FProperty* P = Cur->FindPropertyByName(FName(*Parts[i]));
		if (!P) return MCPError(FString::Printf(TEXT("Property '%s' not found"), *Parts[i]));
		if (i < Parts.Num() - 1)
		{
			FStructProperty* SP = CastField<FStructProperty>(P);
			if (!SP) return MCPError(FString::Printf(TEXT("Not a struct: %s"), *Parts[i]));
			Container = SP->ContainerPtrToValuePtr<void>(Container);
			Cur = SP->Struct;
		}
		else Final = P;
	}
	if (!Final) return MCPError(TEXT("Property path unresolved"));

	FString ValStr;
	const void* ValPtr = Final->ContainerPtrToValuePtr<void>(Container);
	Final->ExportText_Direct(ValStr, ValPtr, ValPtr, Node, PPF_None);
	Result->SetStringField(TEXT("propertyName"), PinOrProp);
	Result->SetStringField(TEXT("type"), Final->GetCPPType());
	Result->SetStringField(TEXT("value"), ValStr);
	return MCPResult(Result);
}

// ─── #115 reparent_component ────────────────────────────────────────


// ---------------------------------------------------------------------------
// v0.7.17 issue #130: bulk graph node import via T3D copy/paste.
// Mirrors the editor's Ctrl+C / Ctrl+V flow (FBlueprintEditor::CopySelectedNodes
// / PasteNodesHere) so callers can author whole subgraphs offline and import
// them atomically rather than building one node at a time.
// ---------------------------------------------------------------------------

TSharedPtr<FJsonValue> FBlueprintHandlers::ExportNodesT3D(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString GraphName = OptionalString(Params, TEXT("graphName"), TEXT("EventGraph"));
	// Read before the load can fail (#1057).
	const TArray<TSharedPtr<FJsonValue>>* IdsArrayPtr = nullptr;
	TryGetArrayParam(Params, TEXT("nodeIds"), IdsArrayPtr);

	FString Against;
	TryGetStringParam(Params, TEXT("against"), Against);
	Against.TrimStartAndEndInline();

	UBlueprint* Blueprint = LoadBlueprint(AssetPath);
	if (!Blueprint)
	{
		return BlueprintNotFoundError(AssetPath);
	}
	if (Against.IsEmpty())
	{
		return ExportBlueprintNodesT3D(Blueprint, AssetPath, GraphName, IdsArrayPtr, nullptr);
	}

	// A map's package holds a World, and its level script is not what a diff load of it returns.
	if (Blueprint->IsA<ULevelScriptBlueprint>())
	{
		return MCPError(FString::Printf(
			TEXT("against is not supported for a level script Blueprint: %s lives in a map package, which is not loaded for diff."),
			*Blueprint->GetPathName()));
	}

	// The revision is loaded the way blueprint(diff) loads it, into a /Temp
	// package that is unloaded before this returns, so nothing is left loaded.
	MCPDiffPackage::FAgainstRevision Revision = MCPDiffPackage::LoadAgainstRevision(Blueprint, Against);
	ON_SCOPE_EXIT { MCPDiffPackage::Release(Revision.Loaded); };
	if (!Revision.Error.IsEmpty()) return MCPDiffPackage::AgainstError(Revision);
	UBlueprint* EarlierBlueprint = Cast<UBlueprint>(Revision.Loaded.Asset);
	if (!EarlierBlueprint)
	{
		return MCPError(FString::Printf(TEXT("Revision %s of %s did not load as a Blueprint."), *Revision.Loaded.Revision, *AssetPath));
	}

	FMCPEarlierBlueprint Earlier;
	Earlier.Label = FString::Printf(TEXT("revision %s"), *Revision.Loaded.Revision);
	Earlier.OriginalPackage = Blueprint->GetPackage()->GetName();
	TSharedPtr<FJsonValue> Exported = ExportBlueprintNodesT3D(EarlierBlueprint, AssetPath, GraphName, IdsArrayPtr, &Earlier);
	if (Exported.IsValid() && Exported->Type == EJson::Object && Exported->AsObject()->HasField(TEXT("t3d")))
	{
		Exported->AsObject()->SetObjectField(TEXT("against"), MCPDiffPackage::AgainstJson(Revision));
	}
	return Exported;
}

TSharedPtr<FJsonValue> FBlueprintHandlers::ExportBlueprintNodesT3D(
	UBlueprint* Blueprint, const FString& AssetPath, const FString& GraphName,
	const TArray<TSharedPtr<FJsonValue>>* IdsArrayPtr, const FMCPEarlierBlueprint* Earlier)
{
	if (!Blueprint)
	{
		return BlueprintNotFoundError(AssetPath);
	}

	UEdGraph* TargetGraph = FindGraph(Blueprint, GraphName);
	if (!TargetGraph)
	{
		if (Earlier)
		{
			TArray<UEdGraph*> AllGraphs;
			Blueprint->GetAllGraphs(AllGraphs);
			TArray<FString> Names;
			for (const UEdGraph* Graph : AllGraphs)
			{
				if (Graph) Names.Add(Graph->GetName());
			}
			return MCPError(FString::Printf(
				TEXT("Graph '%s' did not exist in %s at %s. Its graphs then: %s"),
				*GraphName, *AssetPath, *Earlier->Label, Names.Num() > 0 ? *FString::Join(Names, TEXT(", ")) : TEXT("none")));
		}
		return MCPError(FString::Printf(TEXT("Graph not found: %s"), *GraphName));
	}

	// Collect nodes to export. If nodeIds is omitted/empty, export all nodes
	// in the graph (whole-subgraph round-trip).
	TArray<UEdGraphNode*> SelectedNodes;
	if (IdsArrayPtr && IdsArrayPtr->Num() > 0)
	{
		for (const TSharedPtr<FJsonValue>& Val : *IdsArrayPtr)
		{
			if (!Val.IsValid()) continue;
			const FString NodeId = Val->AsString();
			if (NodeId.IsEmpty()) continue;
			UEdGraphNode* Node = FindNodeByGuidOrName(TargetGraph, NodeId);
			if (!Node)
			{
				if (Earlier)
				{
					return MCPError(FString::Printf(
						TEXT("Node '%s' did not exist in graph '%s' of %s at %s."),
						*NodeId, *GraphName, *AssetPath, *Earlier->Label));
				}
				return MCPError(FString::Printf(TEXT("Node not found: %s"), *NodeId));
			}
			SelectedNodes.AddUnique(Node);
		}
	}
	else
	{
		for (UEdGraphNode* Node : TargetGraph->Nodes)
		{
			if (Node) SelectedNodes.Add(Node);
		}
	}

	if (SelectedNodes.Num() == 0)
	{
		if (Earlier)
		{
			return MCPError(FString::Printf(
				TEXT("Graph '%s' of %s held no nodes at %s, so there is nothing to export."),
				*GraphName, *AssetPath, *Earlier->Label));
		}
		return MCPError(TEXT("No nodes to export"));
	}

	// FEdGraphUtilities::ExportNodesToText only writes nodes flagged
	// CanDuplicateNode == true, so they are pre-filtered here for the count to
	// match reality.
	//
	// That flag does NOT filter entry and return nodes, which an older comment
	// here claimed. UEdGraphNode's base implementation returns true and
	// UK2Node_Tunnel is the only override in BlueprintGraph - and it returns
	// true as well (K2Node_Tunnel.cpp:151-154), so it filters nothing either.
	// UK2Node_FunctionEntry and UK2Node_FunctionResult descend from
	// UK2Node_FunctionTerminator and UK2Node_Event from
	// UK2Node_EditablePinBase, so all of them export happily.
	// That is fine for an export, which is a read. It is the import that has to
	// be careful, and the reason differs by class rather than being one rule:
	// a second UK2Node_FunctionEntry in one function graph is a compile error
	// the compiler raises by name ("Expected only one function entry node in
	// graph", KismetCompiler.cpp:2224-2232), and a second event node for the
	// same event produces a second function context with the same name, which
	// is the DuplicateFunctionName error at KismetCompiler.cpp:2265-2275. A
	// second UK2Node_FunctionResult is NOT an error - the engine supports
	// several result nodes in one graph, which is why
	// UK2Node_FunctionResult::CanUserDeleteNode lets a locked one go when
	// another is present - but a pasted one re-syncs its pins to the entry node
	// and to the primary result node (PostPasteNode, K2Node_FunctionResult.cpp:
	// 269-279), so it does not necessarily arrive with the pins it left with.
	// Each one carries its own `reason` in `singularNodes`, because "strip them
	// first" is right for an entry node and wrong for a result node.
	//
	// The tunnel test is on the EXACT class, not IsA. UK2Node_Composite and
	// UK2Node_MacroInstance both derive from UK2Node_Tunnel
	// (K2Node_Composite.h:26, K2Node_MacroInstance.h:36), so an IsA test listed
	// every collapsed graph and every macro instance as singular and warned that
	// pasting one back stops the Blueprint compiling. Neither is true: a
	// composite carries its bound graph inline as an inner and round-trips, and
	// a macro instance holds a reference to a definition the export never
	// touched. What IS singular is the entry or exit tunnel of a tunnel graph,
	// which is a bare UK2Node_Tunnel, and the engine draws that distinction the
	// same way - UK2Node_Composite::PostPasteNode tests
	// Node->GetClass() == UK2Node_Tunnel::StaticClass() with the comment
	// "Intentional that we check for exact class here!"
	// (K2Node_Composite.cpp:116-121).
	TArray<TSharedPtr<FJsonValue>> SingularNodes;
	for (UEdGraphNode* Node : SelectedNodes)
	{
		const bool bIsBareTunnel = Node && Node->GetClass() == UK2Node_Tunnel::StaticClass();
		const TCHAR* SingularReason = nullptr;
		if (Node && Node->CanDuplicateNode())
		{
			if (Node->IsA<UK2Node_FunctionEntry>())
			{
				SingularReason = TEXT(
					"A function graph holds one entry node. A second one is the compile error the compiler raises by "
					"name, 'Expected only one function entry node in graph' (KismetCompiler.cpp:2224-2232). Strip this "
					"before importing into a graph that already has an entry node.");
			}
			else if (Node->IsA<UK2Node_Event>())
			{
				SingularReason = TEXT(
					"An event produces a function context named after the event, and a second one for the same event "
					"is the DuplicateFunctionName compile error (KismetCompiler.cpp:2265-2275). The paste side does "
					"try to save you: UK2Node_Event::CanPasteHere refuses and the schema substitutes a Custom Event, "
					"which overrides nothing. Strip this if the target graph already has the event.");
			}
			else if (Node->IsA<UK2Node_FunctionResult>())
			{
				SingularReason = TEXT(
					"NOT a compile error. A function graph supports several result nodes, which is why "
					"UK2Node_FunctionResult::CanUserDeleteNode releases a locked one while another is present. What "
					"it does not survive intact is the paste: PostPasteNode re-syncs its pins to the entry node and "
					"to the primary result node (K2Node_FunctionResult.cpp:269-279), so it can arrive with different "
					"pins than it left with. Import it, then check its pins.");
			}
			else if (bIsBareTunnel)
			{
				SingularReason = TEXT(
					"A bare UK2Node_Tunnel is the entry or exit gateway of a tunnel graph, and a graph has one of "
					"each. Pasting a second leaves two nodes claiming the same gateway. Strip this unless you are "
					"importing into an empty tunnel graph.");
			}
		}
		if (SingularReason)
		{
			TSharedPtr<FJsonObject> Singular = MakeShared<FJsonObject>();
			Singular->SetStringField(TEXT("nodeId"), Node->NodeGuid.ToString());
			Singular->SetStringField(TEXT("class"), Node->GetClass()->GetName());
			Singular->SetStringField(TEXT("reason"), SingularReason);
			SingularNodes.Add(MakeShared<FJsonValueObject>(Singular));
		}
	}

	FString ExportedText;
	int32 SkippedCount = 0;
	const int32 ExportedCount = MCPExportNodesToT3D(SelectedNodes, ExportedText, SkippedCount);
	if (ExportedCount == 0)
	{
		// Not "entry/return nodes cannot be exported", which this said before and
		// which the comment above disproves: those report CanDuplicateNode true
		// and export happily. The classes that answer false are elsewhere, mostly
		// in AnimGraph.
		return MCPError(TEXT(
			"No selected node reports CanDuplicateNode true, so FEdGraphUtilities::ExportNodesToText would write "
			"nothing. Check the class of the nodes you selected: the AnimGraph singletons (output pose, state "
			"result, transition result, state machine entry) answer false."));
	}

	// An earlier state is loaded into a /Temp package, and every reference to
	// the Blueprint's own package (each node's ExportPath, a pin typed as the
	// Blueprint's class) is exported under that name. The engine mapped the
	// asset's package to the /Temp one for the load; this is that mapping
	// undone, so the text reads as an export of the asset in place would and
	// differs from one only where the Blueprint does.
	const FString LoadedPackage = Blueprint->GetPackage()->GetName();
	int32 PackageReferencesRewritten = 0;
	if (Earlier)
	{
		PackageReferencesRewritten = MCPDiffPackage::RewritePackageName(ExportedText, LoadedPackage, Earlier->OriginalPackage);
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), AssetPath);
	Result->SetStringField(TEXT("graphName"), GraphName);
	Result->SetStringField(TEXT("t3d"), ExportedText);
	Result->SetNumberField(TEXT("count"), ExportedCount);
	Result->SetNumberField(TEXT("skipped"), SkippedCount);
	Result->SetArrayField(TEXT("singularNodes"), SingularNodes);
	if (Earlier)
	{
		// What the text was exported under, should a caller need to tell a rewritten path from an authored one.
		Result->SetStringField(TEXT("loadedPackage"), LoadedPackage);
		Result->SetNumberField(TEXT("packageReferencesRewritten"), PackageReferencesRewritten);
	}
	if (SingularNodes.Num() > 0)
	{
		Result->SetStringField(TEXT("warning"), FString::Printf(TEXT(
			"%d exported node(s) do not simply paste back into a graph that already has their counterpart, and the "
			"reason differs by node rather than being one rule. Each is listed in singularNodes with its own reason: "
			"a second function ENTRY node and a second EVENT node for the same event are compile errors the Kismet "
			"compiler raises by name, while a second function RESULT node is legal - a function graph supports "
			"several - but arrives with its pins re-synced to the entry and primary result nodes rather than the "
			"pins it left with. A bare tunnel is the gateway of a tunnel graph and a graph has one of each. Read the "
			"per-node reason before deciding what to strip; collapsed graphs and macro instances are NOT in this "
			"list and round-trip as they are."),
			SingularNodes.Num()));
	}
	return MCPResult(Result);
}


TSharedPtr<FJsonValue> FBlueprintHandlers::ImportNodesT3D(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString GraphName = OptionalString(Params, TEXT("graphName"), TEXT("EventGraph"));

	FString T3D;
	if (auto Err = RequireString(Params, TEXT("t3d"), T3D)) return Err;
	if (T3D.IsEmpty())
	{
		return MCPError(TEXT("t3d text is empty"));
	}
	// Re-center anchor, read before the load can fail (#1057).
	double AnchorX = 0.0, AnchorY = 0.0;
	const bool bHasAnchorX = TryGetNumberParam(Params, TEXT("posX"), AnchorX);
	const bool bHasAnchorY = TryGetNumberParam(Params, TEXT("posY"), AnchorY);
	// Timeline templates delete_node captured for its rollback (#1911).
	const TArray<TSharedPtr<FJsonValue>>* TimelineTemplatesParam = nullptr;
	TryGetArrayParam(Params, TEXT("timelineTemplates"), TimelineTemplatesParam);

	UBlueprint* Blueprint = LoadBlueprint(AssetPath);
	if (!Blueprint)
	{
		return BlueprintNotFoundError(AssetPath);
	}

	UEdGraph* TargetGraph = FindGraph(Blueprint, GraphName);
	if (!TargetGraph)
	{
		return MCPError(FString::Printf(TEXT("Graph not found: %s"), *GraphName));
	}

	if (!FEdGraphUtilities::CanImportNodesFromText(TargetGraph, T3D))
	{
		return MCPError(TEXT("T3D text is not importable into this graph (schema mismatch or malformed)"));
	}

	// Each captured template is rebuilt outside the Blueprint under its old
	// TimelineGuid, which is what UK2Node_Timeline::PostPasteNode searches for
	// when the pasted node arrives; it then duplicates it into the Blueprint.
	struct FRestoringTimeline
	{
		UTimelineTemplate* Template = nullptr;
		FGuid Guid;
		FName OriginalName;
	};
	TArray<FRestoringTimeline> RestoringTimelines;
	if (TimelineTemplatesParam)
	{
		for (const TSharedPtr<FJsonValue>& Value : *TimelineTemplatesParam)
		{
			const TSharedPtr<FJsonObject> Snap = Value.IsValid() ? Value->AsObject() : nullptr;
			FRestoringTimeline Entry;
			Entry.Template = MCPTimelineSnapshot::Restore(Snap);
			if (!Entry.Template) continue;
			Entry.Guid = Entry.Template->TimelineGuid;
			Entry.OriginalName = FName(*Snap->GetStringField(TEXT("timelineName")));
			RestoringTimelines.Add(Entry);
		}
	}

	TSet<UEdGraphNode*> PastedNodes;
	FEdGraphUtilities::ImportNodesFromText(TargetGraph, T3D, /*out*/ PastedNodes);

	// The pasted node took the timeline under a fresh unique name; give it back
	// the one it had when that name is still free.
	TArray<TSharedPtr<FJsonValue>> RestoredTimelines;
	for (const FRestoringTimeline& Entry : RestoringTimelines)
	{
		for (UEdGraphNode* Node : PastedNodes)
		{
			UK2Node_Timeline* AsTimeline = Cast<UK2Node_Timeline>(Node);
			if (!AsTimeline || AsTimeline->TimelineGuid != Entry.Guid) continue;
			const FName Pasted = AsTimeline->TimelineName;
			bool bRenamed = Pasted == Entry.OriginalName;
			if (!bRenamed && !Entry.OriginalName.IsNone()
				&& !Blueprint->FindTimelineTemplateByVariableName(Entry.OriginalName))
			{
				bRenamed = FBlueprintEditorUtils::RenameTimeline(Blueprint, Pasted, Entry.OriginalName);
			}
			const UTimelineTemplate* Now = Blueprint->FindTimelineTemplateByVariableName(AsTimeline->TimelineName);
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("timelineName"), AsTimeline->TimelineName.ToString());
			Row->SetStringField(TEXT("originalName"), Entry.OriginalName.ToString());
			Row->SetBoolField(TEXT("nameRestored"), bRenamed);
			Row->SetNumberField(TEXT("trackCount"), Now
				? Now->FloatTracks.Num() + Now->EventTracks.Num() + Now->VectorTracks.Num() + Now->LinearColorTracks.Num()
				: 0);
			RestoredTimelines.Add(MakeShared<FJsonValueObject>(Row));
			break;
		}
		MCPTimelineSnapshot::Discard(Entry.Template);
	}

	if (PastedNodes.Num() == 0)
	{
		return MCPError(TEXT("ImportNodesFromText produced no nodes"));
	}

	// Re-center pasted nodes around an explicit (posX, posY) anchor when given,
	// otherwise keep their exported positions. Mirrors PasteNodesHere.
	const bool bRecenter = bHasAnchorX && bHasAnchorY;
	if (bRecenter)
	{
		double AvgX = 0.0, AvgY = 0.0;
		for (UEdGraphNode* Node : PastedNodes)
		{
			AvgX += Node->NodePosX;
			AvgY += Node->NodePosY;
		}
		AvgX /= PastedNodes.Num();
		AvgY /= PastedNodes.Num();

		for (UEdGraphNode* Node : PastedNodes)
		{
			Node->NodePosX = (Node->NodePosX - AvgX) + AnchorX;
			Node->NodePosY = (Node->NodePosY - AvgY) + AnchorY;
		}
	}

	// Fresh GUIDs so the pasted nodes don't collide with the originals when
	// pasting back into the same graph (e.g. round-trip duplicate). That is the
	// ONLY per-node step left here, and it is the only one the editor's own
	// paste does either (FBlueprintEditor::PasteNodesHere, BlueprintEditor.cpp:
	// 7733-7734).
	//
	// This loop used to call PostPasteNode() and ReconstructNode() as well.
	// FEdGraphUtilities::ImportNodesFromText has already called
	// PostProcessPastedNodes, which fixes the pin cross-links and then calls
	// Node->PostPasteNode(), Node->ReconstructNode() and SetFlags(RF_Transactional)
	// on every spawned node (EdGraphUtilities.cpp:232-248, called from :491). So
	// the pass here added nothing - the engine's ReconstructNode is on every
	// UEdGraphNode where this one was only on UK2Node - and PostPasteNode is not
	// idempotent, which made the second call actively destructive:
	//
	//   UK2Node_Composite::PostPasteNode ends with
	//   RenameBoundGraphCloseToName(BoundGraph->GetName()), and that function
	//   starts its counter at 2 and always formats '<name>_<n>' without ever
	//   trying the bare name (K2Node_Composite.cpp:155 and 258-281). Run twice,
	//   a collapsed graph named MyGraph arrived as MyGraph_2_2 and every later
	//   call addressing it by graphName missed.
	//
	//   UK2Node_AddComponent::PostPasteNode calls MakeNewComponentTemplate,
	//   which mints a template and registers it (K2Node_AddComponent.cpp:329-335
	//   and 560-611); the second call minted a second one and left the first
	//   registered and unreferenced. UK2Node_Timeline::PostPasteNode does the
	//   same for a timeline template (K2Node_Timeline.cpp:220-265).
	//
	// Engine bodies read in a 5.7.4 source tree; the declarations they rest on
	// are present unchanged in the 5.8 headers this plugin builds against.
	TArray<TSharedPtr<FJsonValue>> NodeIds;
	for (UEdGraphNode* Node : PastedNodes)
	{
		Node->CreateNewGuid();
		NodeIds.Add(MakeShared<FJsonValueString>(Node->NodeGuid.ToString()));
	}

	TargetGraph->NotifyGraphChanged();
	FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);

	// Compile and save
	FKismetEditorUtilities::CompileBlueprint(Blueprint);
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Blueprint, SaveError);

	auto Result = MCPSuccess();
	MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("path"), AssetPath);
	Result->SetStringField(TEXT("graphName"), GraphName);
	Result->SetArrayField(TEXT("nodeIds"), NodeIds);
	Result->SetNumberField(TEXT("count"), NodeIds.Num());
	if (RestoringTimelines.Num() > 0) Result->SetArrayField(TEXT("restoredTimelines"), RestoredTimelines);

	// A rollback record is one call, and delete_node takes one nodeId. A paste
	// of exactly one node therefore has an exact inverse; a bulk paste does not,
	// and the ids are reported above so a caller can undo it deliberately.
	if (NodeIds.Num() == 1)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), AssetPath);
		Payload->SetStringField(TEXT("graphName"), GraphName);
		Payload->SetStringField(TEXT("nodeId"), NodeIds[0]->AsString());
		MCPSetRollback(Result, TEXT("delete_node"), Payload);
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(TEXT(
			"This paste created %d nodes and delete_node removes one nodeId per call, so no single inverse call "
			"undoes it. Every new nodeId is listed in nodeIds; delete them individually to reverse this import."),
			NodeIds.Num()));
	}
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// v1.0.0-rc.15 - agent-friendly BP authoring (#284 #285 #267 #277)
// ---------------------------------------------------------------------------

// #284 - compile_blueprints: batch compile + save with per-path status.
TSharedPtr<FJsonValue> FBlueprintHandlers::CompileBlueprints(const TSharedPtr<FJsonObject>& Params)
{
	const TArray<TSharedPtr<FJsonValue>>* PathsArray = nullptr;
	if (!TryGetArrayParam(Params, TEXT("assetPaths"), PathsArray) || !PathsArray)
	{
		return MCPError(TEXT("Missing 'assetPaths' (array of blueprint asset paths)"));
	}

	bool bSave = OptionalBool(Params, TEXT("save"), true);

	TArray<TSharedPtr<FJsonValue>> Results;
	int32 Compiled = 0, Failed = 0, NotFound = 0, AlreadyUpToDate = 0, SaveFailed = 0;
	// Blueprints whose compiled status actually moved: one that came in stale,
	// or one that came out in error. A batch where every entry was already up
	// to date and compiled clean ends where it started.
	int32 StatusChanged = 0;
	for (const TSharedPtr<FJsonValue>& Entry : *PathsArray)
	{
		FString AssetPath = Entry->AsString();
		TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
		Item->SetStringField(TEXT("path"), AssetPath);

		UBlueprint* Blueprint = LoadBlueprint(AssetPath);
		if (!Blueprint)
		{
			Item->SetStringField(TEXT("status"), TEXT("not_found"));
			NotFound++;
			Results.Add(MakeShared<FJsonValueObject>(Item));
			continue;
		}

		// Asked before the compile: afterwards every Blueprint reads as up to
		// date. BS_UpToDateWithWarnings is a DISTINCT status from BS_UpToDate
		// and has to be counted here too, or a Blueprint that compiles clean
		// with warnings reports itself stale forever.
		const bool bWasUpToDate =
			Blueprint->Status == EBlueprintStatus::BS_UpToDate
			|| Blueprint->Status == EBlueprintStatus::BS_UpToDateWithWarnings;
		Item->SetBoolField(TEXT("wasUpToDate"), bWasUpToDate);
		if (bWasUpToDate) AlreadyUpToDate++;

		FCompilerResultsLog CompileLog;
		FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::None, &CompileLog);

		// #2004: wired nodes the compiler pruned before its wildcard check.
		TArray<TSharedPtr<FJsonValue>> UndeterminedPins;
		TArray<FString> UndeterminedMessages;
		int32 UndeterminedWarnings = 0;
		const int32 UndeterminedErrors = MCPCollectUndeterminedPins(Blueprint, UndeterminedPins, UndeterminedMessages, UndeterminedWarnings);
		if (UndeterminedPins.Num() > 0)
		{
			Item->SetArrayField(TEXT("undeterminedPins"), UndeterminedPins);
		}
		const int32 ItemErrors = CompileLog.NumErrors + UndeterminedErrors;
		const int32 ItemWarnings = CompileLog.NumWarnings + UndeterminedWarnings;

		const bool bItemChanged = !bWasUpToDate || ItemErrors > 0;
		Item->SetBoolField(TEXT("changed"), bItemChanged);
		if (bItemChanged) StatusChanged++;

		if (ItemErrors > 0)
		{
			Item->SetStringField(TEXT("status"), TEXT("failed"));
			Item->SetNumberField(TEXT("errors"), ItemErrors);
			Item->SetNumberField(TEXT("warnings"), ItemWarnings);
			Failed++;
		}
		else
		{
			if (bSave)
			{
				FString SaveError;
				const bool bItemSaved = SaveAssetPackageChecked(Blueprint, SaveError);
				Item->SetBoolField(TEXT("saved"), bItemSaved);
				if (!bItemSaved)
				{
					Item->SetStringField(TEXT("saveError"), SaveError);
					SaveFailed++;
				}
			}
			Item->SetStringField(TEXT("status"), TEXT("compiled"));
			Item->SetNumberField(TEXT("warnings"), ItemWarnings);
			Compiled++;
		}
		Results.Add(MakeShared<FJsonValueObject>(Item));
	}

	auto Result = MCPSuccess();
	Result->SetNumberField(TEXT("total"), PathsArray->Num());
	Result->SetNumberField(TEXT("compiled"), Compiled);
	Result->SetNumberField(TEXT("failed"), Failed);
	Result->SetNumberField(TEXT("notFound"), NotFound);
	Result->SetNumberField(TEXT("alreadyUpToDate"), AlreadyUpToDate);
	Result->SetNumberField(TEXT("statusChanged"), StatusChanged);
	Result->SetArrayField(TEXT("results"), Results);
	if (SaveFailed > 0)
	{
		// A compile that stays in memory is lost on restart, so the batch fails (#931).
		Result->SetBoolField(TEXT("success"), false);
		Result->SetNumberField(TEXT("saveFailed"), SaveFailed);
		Result->SetStringField(TEXT("error"), FString::Printf(
			TEXT("%d Blueprint(s) compiled but were not written to disk; each such entry carries saveError."), SaveFailed));
	}

	// The work and the outcome are separate answers. CompileBlueprint rebuilds
	// and reinstances on every call regardless of status, so a batch where
	// every Blueprint was already up to date still did the full work, which is
	// what idempotent=false says. `changed` is the outcome: false when no
	// Blueprint's compiled status moved, which is what a retried batch needs.
	Result->SetBoolField(TEXT("idempotent"), false);
	Result->SetBoolField(TEXT("changed"), StatusChanged > 0);
	Result->SetStringField(TEXT("idempotencyNote"),
		TEXT("A compile always rebuilds each generated class and reinstances its objects, so calling twice does "
		     "real work twice. alreadyUpToDate counts the Blueprints whose status said up to date BEFORE this ran, "
		     "and statusChanged counts the ones whose status actually moved; neither claims the call was free."));

	// Same as the single-Blueprint compile: a compile rebuilds the generated
	// class from graphs that were already saved, and nothing un-compiles one.
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"), TEXT(
		"Compiling rebuilds each generated class from graphs that were already saved. There is no inverse action, "
		"and the pre-compile generated classes are not retained to restore from."));
	return MCPResult(Result);
}

// #285 - cleanup_graph: remove orphan nodes (no pins, missing class, blank
// title). Iterates one graph if graphName given, else every graph on the BP.
TSharedPtr<FJsonValue> FBlueprintHandlers::CleanupGraph(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	// Read before the load can fail (#1057).
	const FString GraphName = OptionalString(Params, TEXT("graphName"));

	UBlueprint* Blueprint = LoadBlueprint(AssetPath);
	if (!Blueprint) return BlueprintNotFoundError(AssetPath);

	TArray<UEdGraph*> Graphs;
	if (!GraphName.IsEmpty())
	{
		if (UEdGraph* G = FindGraph(Blueprint, GraphName)) Graphs.Add(G);
		else return MCPError(FString::Printf(TEXT("Graph not found: %s"), *GraphName));
	}
	else
	{
		Blueprint->GetAllGraphs(Graphs);
	}

	int32 Removed = 0;
	int32 Restorable = 0;
	TArray<TSharedPtr<FJsonValue>> RemovedIds;
	for (UEdGraph* Graph : Graphs)
	{
		if (!Graph) continue;
		// Iterate a copy because RemoveNode mutates Graph->Nodes.
		TArray<UEdGraphNode*> Snapshot = Graph->Nodes;
		for (UEdGraphNode* Node : Snapshot)
		{
			if (!Node) continue;
			bool bOrphan = false;
			// Missing class (often the symptom of a node that lost its parent UClass)
			if (!Node->GetClass()) bOrphan = true;
			// Empty title + no pins is the canonical "corrupted node" signature.
			else if (Node->Pins.Num() == 0 && Node->GetNodeTitle(ENodeTitleType::ListView).IsEmpty()) bOrphan = true;
			// Function-call nodes whose target UFunction has been deleted.
			else if (UK2Node_CallFunction* CallNode = Cast<UK2Node_CallFunction>(Node))
			{
				if (!CallNode->GetTargetFunction()) bOrphan = true;
			}

			if (bOrphan)
			{
				TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
				Entry->SetStringField(TEXT("graph"), Graph->GetName());
				Entry->SetStringField(TEXT("nodeGuid"), Node->NodeGuid.ToString());
				Entry->SetStringField(TEXT("class"), Node->GetClass() ? Node->GetClass()->GetName() : TEXT("<null>"));

				// Not every orphan is unrecoverable. The first two tests catch
				// genuinely corrupt nodes with nothing to export, but the third
				// catches an ordinary UK2Node_CallFunction whose target UFunction
				// is merely absent right now: a renamed function, or a plugin
				// that is not loaded in this session. That node exports fine, so
				// its text is captured per node and reported rather than thrown
				// away on the claim that it could not be exported.
				FString OrphanT3D;
				if (Node->GetClass() && Node->CanDuplicateNode()
					&& !Node->IsA<UK2Node_FunctionTerminator>()
					&& !Node->IsA<UK2Node_Tunnel>()
					&& !Node->IsA<UK2Node_Event>())
				{
					Node->PrepareForCopying();
					TSet<UObject*> OrphanSet;
					OrphanSet.Add(Node);
					FEdGraphUtilities::ExportNodesToText(OrphanSet, OrphanT3D);
				}
				Entry->SetStringField(TEXT("t3d"), OrphanT3D);
				Entry->SetBoolField(TEXT("restorable"), !OrphanT3D.IsEmpty());
				if (!OrphanT3D.IsEmpty()) Restorable++;

				RemovedIds.Add(MakeShared<FJsonValueObject>(Entry));
				Graph->RemoveNode(Node);
				Removed++;
			}
		}
	}

	bool bSaveRan = false, bSaved = false;
	FString SaveError;
	if (Removed > 0)
	{
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
		bSaved = SaveAssetPackageChecked(Blueprint, SaveError);
		bSaveRan = true;
	}

	auto Result = MCPSuccess();
	if (bSaveRan) MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
	Result->SetStringField(TEXT("path"), AssetPath);
	Result->SetNumberField(TEXT("removed"), Removed);
	Result->SetArrayField(TEXT("removedNodes"), RemovedIds);
	Result->SetBoolField(TEXT("unchanged"), Removed == 0);

	// This sweeps whole graphs and removes as many nodes as match, so there is
	// no single inverse call: import_nodes_t3d pastes into ONE named graph and a
	// rollback record carries one call. That is the honest reason. It is NOT
	// that the nodes are unrecoverable: the third orphan test catches an
	// ordinary call node whose target UFunction is merely missing right now (a
	// renamed function, an unloaded plugin), and those export cleanly. Each
	// removed node therefore carries its own t3d and a `restorable` flag.
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"), FString::Printf(TEXT(
		"No single inverse call exists: this sweeps every graph on the Blueprint and import_nodes_t3d pastes into "
		"one named graph per call. %d of the %d removed node(s) are restorable and carry their exported text in "
		"removedNodes[].t3d, with the owning graph in removedNodes[].graph; replay them one graph at a time. The "
		"rest had no UClass or no pins and could not be exported. Pin links are not restored either way. Note that "
		"a call node whose target function is merely renamed or in an unloaded plugin looks like an orphan here, "
		"which is the case worth checking before treating this cleanup as final."),
		Restorable, Removed));
	return MCPResult(Result);
}

// #267 - connect_pins_batch: apply many wirings in one call, single compile.
TSharedPtr<FJsonValue> FBlueprintHandlers::ConnectPinsBatch(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	const FString GraphName = OptionalString(Params, TEXT("graphName"), TEXT("EventGraph"));

	const TArray<TSharedPtr<FJsonValue>>* ConnectionsArray = nullptr;
	if (!TryGetArrayParam(Params, TEXT("connections"), ConnectionsArray) || !ConnectionsArray)
	{
		return MCPError(TEXT("Missing 'connections' array - each entry: {sourceNode, sourcePin, targetNode, targetPin}"));
	}

	UBlueprint* Blueprint = LoadBlueprint(AssetPath);
	if (!Blueprint) return BlueprintNotFoundError(AssetPath);

	UEdGraph* TargetGraph = FindGraph(Blueprint, GraphName);
	if (!TargetGraph) return MCPError(FString::Printf(TEXT("Graph not found: %s"), *GraphName));
	const UEdGraphSchema* Schema = TargetGraph->GetSchema();
	if (!Schema) return MCPError(TEXT("Graph has no schema"));

	auto FindPin = [](UEdGraphNode* N, const FString& Name) -> UEdGraphPin*
	{
		for (UEdGraphPin* P : N->Pins)
		{
			if (P && P->PinName.ToString() == Name) return P;
		}
		return nullptr;
	};

	int32 Connected = 0, Existed = 0, Failed = 0, BrokenLinks = 0;
	TArray<TSharedPtr<FJsonValue>> Detail;
	TArray<TSharedPtr<FJsonObject>> Inverses;
	for (const TSharedPtr<FJsonValue>& Entry : *ConnectionsArray)
	{
		const TSharedPtr<FJsonObject> Obj = Entry->AsObject();
		if (!Obj.IsValid()) { Failed++; continue; }

		FString SrcId, SrcPin, TgtId, TgtPin;
		Obj->TryGetStringField(TEXT("sourceNode"), SrcId);
		Obj->TryGetStringField(TEXT("sourcePin"), SrcPin);
		Obj->TryGetStringField(TEXT("targetNode"), TgtId);
		Obj->TryGetStringField(TEXT("targetPin"), TgtPin);

		TSharedPtr<FJsonObject> EntryResult = MakeShared<FJsonObject>();
		EntryResult->SetStringField(TEXT("sourceNode"), SrcId);
		EntryResult->SetStringField(TEXT("sourcePin"), SrcPin);
		EntryResult->SetStringField(TEXT("targetNode"), TgtId);
		EntryResult->SetStringField(TEXT("targetPin"), TgtPin);

		UEdGraphNode* Src = FindNodeByGuidOrName(TargetGraph, SrcId);
		UEdGraphNode* Tgt = FindNodeByGuidOrName(TargetGraph, TgtId);
		if (!Src || !Tgt)
		{
			EntryResult->SetStringField(TEXT("status"), TEXT("node_not_found"));
			Detail.Add(MakeShared<FJsonValueObject>(EntryResult));
			Failed++;
			continue;
		}
		UEdGraphPin* SP = FindPin(Src, SrcPin);
		UEdGraphPin* TP = FindPin(Tgt, TgtPin);
		if (!SP || !TP)
		{
			EntryResult->SetStringField(TEXT("status"), TEXT("pin_not_found"));
			Detail.Add(MakeShared<FJsonValueObject>(EntryResult));
			Failed++;
			continue;
		}
		if (SP->LinkedTo.Contains(TP))
		{
			EntryResult->SetStringField(TEXT("status"), TEXT("existed"));
			Detail.Add(MakeShared<FJsonValueObject>(EntryResult));
			Existed++;
			continue;
		}
		// A single-link pin makes the schema drop its old wire (#1905).
		const FMCPPinLinkRecord SrcSelf = MCPRecordPin(SP);
		const FMCPPinLinkRecord TgtSelf = MCPRecordPin(TP);
		const TArray<FMCPPinLinkRecord> SrcBefore = MCPRecordPinLinks(SP, TP);
		const TArray<FMCPPinLinkRecord> TgtBefore = MCPRecordPinLinks(TP, SP);
		if (Schema->TryCreateConnection(SP, TP))
		{
			EntryResult->SetStringField(TEXT("status"), TEXT("connected"));
			Connected++;
			// #2067: disconnect_pins breaks exactly this wire, as connect_pins returns.
			TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
			Payload->SetStringField(TEXT("path"), AssetPath);
			Payload->SetStringField(TEXT("graphName"), GraphName);
			Payload->SetStringField(TEXT("nodeId"), Src->NodeGuid.ToString());
			Payload->SetStringField(TEXT("pinName"), SrcPin);
			Payload->SetStringField(TEXT("linkedNodeId"), Tgt->NodeGuid.ToString());
			Payload->SetStringField(TEXT("linkedPinName"), TgtPin);
			MCPSetRollback(EntryResult, TEXT("disconnect_pins"), Payload);
			Inverses.Add(Payload);
			TArray<TSharedPtr<FJsonValue>> Severed = MCPPinLinksSevered(Src, SrcSelf, SrcBefore);
			Severed.Append(MCPPinLinksSevered(Tgt, TgtSelf, TgtBefore));
			if (Severed.Num() > 0)
			{
				EntryResult->SetArrayField(TEXT("brokenLinks"), Severed);
				BrokenLinks += Severed.Num();
			}
		}
		else
		{
			FPinConnectionResponse Resp = Schema->CanCreateConnection(SP, TP);
			EntryResult->SetStringField(TEXT("status"), TEXT("failed"));
			EntryResult->SetStringField(TEXT("reason"), Resp.Message.ToString());
			Failed++;
		}
		Detail.Add(MakeShared<FJsonValueObject>(EntryResult));
	}

	bool bSaveRan = false, bSaved = false;
	FString SaveError;
	if (Connected > 0)
	{
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
		bSaved = SaveAssetPackageChecked(Blueprint, SaveError);
		bSaveRan = true;
	}

	auto Result = MCPSuccess();
	if (bSaveRan) MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
	Result->SetStringField(TEXT("path"), AssetPath);
	Result->SetStringField(TEXT("graphName"), GraphName);
	Result->SetNumberField(TEXT("total"), ConnectionsArray->Num());
	Result->SetNumberField(TEXT("connected"), Connected);
	Result->SetNumberField(TEXT("existed"), Existed);
	Result->SetNumberField(TEXT("failed"), Failed);
	Result->SetNumberField(TEXT("brokenLinks"), BrokenLinks);
	Result->SetArrayField(TEXT("results"), Detail);
	Result->SetBoolField(TEXT("unchanged"), Connected == 0);

	// #2067: blueprint(disconnect_pins) breaks one wire, so each new connection
	// carries its own inverse in results[], and a batch that made one wire
	// returns that inverse as its rollback.
	const FString SeveredNote = BrokenLinks > 0
		? FString::Printf(TEXT(" The %d link(s) these connections severed are named in each result's brokenLinks; feed each back through connect_pins to re-make it."), BrokenLinks)
		: FString();
	if (Inverses.Num() == 1)
	{
		MCPSetRollback(Result, TEXT("disconnect_pins"), Inverses[0]);
		if (BrokenLinks > 0)
		{
			Result->SetBoolField(TEXT("rollbackLossy"), true);
			Result->SetStringField(TEXT("rollbackNote"), TEXT("disconnect_pins removes the wire this call made.") + SeveredNote);
		}
	}
	else if (Inverses.Num() == 0)
	{
		MCPSetNoRollback(Result, TEXT("No connection was made, so there is nothing to break."));
	}
	else
	{
		MCPSetNoRollback(Result, FString::Printf(TEXT(
			"%d connections were made, and blueprint(disconnect_pins) breaks one wire per call. Each results[] entry with "
			"status connected carries its own disconnect_pins rollback; call those to undo the batch.%s"),
			Inverses.Num(), *SeveredNote));
	}
	return MCPResult(Result);
}

// #277 - set_node_position: write NodePosX/NodePosY on a target node.
TSharedPtr<FJsonValue> FBlueprintHandlers::SetNodePosition(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	const FString GraphName = OptionalString(Params, TEXT("graphName"), TEXT("EventGraph"));
	FString NodeId;
	if (auto Err = RequireString(Params, TEXT("nodeId"), NodeId)) return Err;

	int32 PosX = OptionalInt(Params, TEXT("posX"), 0);
	int32 PosY = OptionalInt(Params, TEXT("posY"), 0);

	UBlueprint* Blueprint = LoadBlueprint(AssetPath);
	if (!Blueprint) return BlueprintNotFoundError(AssetPath);
	UEdGraph* Graph = FindGraph(Blueprint, GraphName);
	if (!Graph) return MCPError(FString::Printf(TEXT("Graph not found: %s"), *GraphName));
	UEdGraphNode* Node = FindNodeByGuidOrName(Graph, NodeId);
	if (!Node) return MCPError(FString::Printf(TEXT("Node not found: %s"), *NodeId));

	// Where it was, which is both the idempotency answer and the exact inverse.
	const int32 PrevPosX = Node->NodePosX;
	const int32 PrevPosY = Node->NodePosY;
	const bool bUnchanged = (PrevPosX == PosX && PrevPosY == PosY);

	// A node already at these coordinates is not dirtied, not marked modified
	// and does not notify the graph: writing the same numbers back and then
	// reporting unchanged:true beside MCPSetUpdated was two contradictory
	// claims in one result.
	if (!bUnchanged)
	{
		Node->NodePosX = PosX;
		Node->NodePosY = PosY;
		Node->Modify();
		Graph->NotifyGraphChanged();
	}

	auto Result = MCPSuccess();
	if (bUnchanged) MCPSetExisted(Result); else MCPSetUpdated(Result);
	Result->SetStringField(TEXT("path"), AssetPath);
	Result->SetStringField(TEXT("graphName"), GraphName);
	Result->SetStringField(TEXT("nodeId"), NodeId);
	Result->SetNumberField(TEXT("posX"), PosX);
	Result->SetNumberField(TEXT("posY"), PosY);
	Result->SetNumberField(TEXT("previousPosX"), PrevPosX);
	Result->SetNumberField(TEXT("previousPosY"), PrevPosY);
	Result->SetBoolField(TEXT("unchanged"), bUnchanged);

	if (bUnchanged)
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("The node was already at these coordinates, so nothing was moved and there is nothing to undo."));
	}
	else
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), AssetPath);
		Payload->SetStringField(TEXT("graphName"), GraphName);
		Payload->SetStringField(TEXT("nodeId"), NodeId);
		Payload->SetNumberField(TEXT("posX"), PrevPosX);
		Payload->SetNumberField(TEXT("posY"), PrevPosY);
		MCPSetRollback(Result, TEXT("set_node_position"), Payload);
	}
	return MCPResult(Result);
}

// #277 - auto_layout_graph: simple topological layered layout. Each node is
// placed in a column derived from longest predecessor path; rows are stacked
// with a fixed gap. Not Sugiyama-perfect but eliminates the (0,0) stack that
// programmatic add_node leaves behind.
TSharedPtr<FJsonValue> FBlueprintHandlers::AutoLayoutGraph(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	const FString GraphName = OptionalString(Params, TEXT("graphName"), TEXT("EventGraph"));
	int32 ColumnGap = OptionalInt(Params, TEXT("columnGap"), 360);
	int32 RowGap = OptionalInt(Params, TEXT("rowGap"), 200);
	// Read before the load can fail (#1057); used by the capture step below.
	const int32 PositionsLimit = FMath::Max(0, OptionalInt(Params, TEXT("previousPositionsLimit"), 200));
	const bool bForcePositions = OptionalBool(Params, TEXT("capturePreviousPositions"), false);

	UBlueprint* Blueprint = LoadBlueprint(AssetPath);
	if (!Blueprint) return BlueprintNotFoundError(AssetPath);
	UEdGraph* Graph = FindGraph(Blueprint, GraphName);
	if (!Graph) return MCPError(FString::Printf(TEXT("Graph not found: %s"), *GraphName));

	// Compute a column index per node: longest predecessor chain through exec
	// pins (or any input pin if exec is absent).
	TMap<UEdGraphNode*, int32> Column;
	TArray<UEdGraphNode*> Order = Graph->Nodes;

	auto GetIncoming = [](UEdGraphNode* Node) -> TArray<UEdGraphNode*>
	{
		TArray<UEdGraphNode*> Result;
		for (UEdGraphPin* P : Node->Pins)
		{
			if (!P || P->Direction != EGPD_Input) continue;
			for (UEdGraphPin* Linked : P->LinkedTo)
			{
				if (Linked && Linked->GetOwningNode()) Result.AddUnique(Linked->GetOwningNode());
			}
		}
		return Result;
	};

	// Iterate to fixed point - simple but adequate for the typical 5-50 node
	// graphs the bridge produces.
	for (int32 Iter = 0; Iter < Order.Num() + 1; Iter++)
	{
		bool bChanged = false;
		for (UEdGraphNode* Node : Order)
		{
			int32 Col = 0;
			for (UEdGraphNode* Inc : GetIncoming(Node))
			{
				if (int32* InCol = Column.Find(Inc)) Col = FMath::Max(Col, *InCol + 1);
			}
			int32* Existing = Column.Find(Node);
			if (!Existing || *Existing != Col)
			{
				Column.Add(Node, Col);
				bChanged = true;
			}
		}
		if (!bChanged) break;
	}

	// Bucket nodes per column, then assign rows in stable order.
	TMap<int32, TArray<UEdGraphNode*>> Buckets;
	for (UEdGraphNode* Node : Order)
	{
		int32 Col = Column.FindRef(Node);
		Buckets.FindOrAdd(Col).Add(Node);
	}

	// Where every node sat before the layout ran. There is no bulk position
	// writer to hand this back to, so it is reported instead of thrown away:
	// it is what a caller needs to walk set_node_position back node by node.
	//
	// It is capped, and off by default above the cap. An EventGraph can hold
	// hundreds of nodes and this is a rollback aid, not a graph dump: emitting
	// one object per node unconditionally would put an unbounded array in every
	// response. `capturePreviousPositions` forces it on, `previousPositionsLimit`
	// raises the cap, and the result always says which of the two happened.
	const int32 NodeCount = Order.Num();
	const bool bCapturePositions = bForcePositions || NodeCount <= PositionsLimit;

	int32 Repositioned = 0;
	int32 Moved = 0;
	TArray<TSharedPtr<FJsonValue>> PreviousPositions;
	for (auto& Pair : Buckets)
	{
		int32 Col = Pair.Key;
		int32 Row = 0;
		for (UEdGraphNode* Node : Pair.Value)
		{
			const int32 PrevPosX = Node->NodePosX;
			const int32 PrevPosY = Node->NodePosY;
			const int32 NewPosX = Col * ColumnGap;
			const int32 NewPosY = Row * RowGap;

			if (bCapturePositions)
			{
				TSharedPtr<FJsonObject> Was = MakeShared<FJsonObject>();
				Was->SetStringField(TEXT("nodeId"), Node->NodeGuid.ToString());
				Was->SetNumberField(TEXT("posX"), PrevPosX);
				Was->SetNumberField(TEXT("posY"), PrevPosY);
				PreviousPositions.Add(MakeShared<FJsonValueObject>(Was));
			}

			// Only a node that actually moves is marked modified. Calling
			// Modify() on every node dirtied the package for a layout that
			// produced the coordinates it found, and the result then reported
			// unchanged:true beside N nodes marked dirty: the same
			// claim-and-contradiction the marker fix two lines below removed.
			if (PrevPosX != NewPosX || PrevPosY != NewPosY)
			{
				Node->NodePosX = NewPosX;
				Node->NodePosY = NewPosY;
				Node->Modify();
				Moved++;
			}
			Repositioned++;
			Row++;
		}
	}
	// Nothing moved means nothing to notify. The graph is only told it changed
	// when it did.
	if (Moved > 0)
	{
		Graph->NotifyGraphChanged();
	}

	auto Result = MCPSuccess();
	// `repositioned` counts nodes this walked; `moved` counts the ones whose
	// coordinates actually differ. A layout that produced the same positions it
	// found is not an update, and saying MCPSetUpdated for it contradicted the
	// unchanged flag sitting next to it.
	if (Moved == 0) MCPSetExisted(Result); else MCPSetUpdated(Result);
	Result->SetStringField(TEXT("path"), AssetPath);
	Result->SetStringField(TEXT("graphName"), GraphName);
	Result->SetNumberField(TEXT("repositioned"), Repositioned);
	Result->SetNumberField(TEXT("moved"), Moved);
	Result->SetBoolField(TEXT("unchanged"), Moved == 0);
	Result->SetNumberField(TEXT("columns"), Buckets.Num());
	Result->SetArrayField(TEXT("previousPositions"), PreviousPositions);
	Result->SetBoolField(TEXT("previousPositionsCaptured"), bCapturePositions);

	// A layout rewrites the position of every node in the graph, and
	// set_node_position moves one node per call, so no single inverse call
	// restores it. The previous coordinates are reported above rather than a
	// rollback being invented for them.
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"), bCapturePositions
		? FString(TEXT(
			"A layout rewrites every node's position and set_node_position moves one node per call, so there is no "
			"single inverse call. previousPositions carries each node's coordinates from before this ran; replay "
			"them through set_node_position to restore the old layout."))
		: FString::Printf(TEXT(
			"A layout rewrites every node's position and set_node_position moves one node per call, so there is no "
			"single inverse call. This graph has %d nodes, over the %d-node cap, so previousPositions was NOT "
			"captured and the old layout is gone. Pass capturePreviousPositions=true (or raise "
			"previousPositionsLimit) BEFORE running this if you need to be able to put it back."),
			NodeCount, PositionsLimit));
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FBlueprintHandlers::PreflightDslWrite(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (TSharedPtr<FJsonValue> Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	// The same input shape the DSL tools take, so the analysis reads it the way
	// the epic(call_tool) guard does.
	TSharedPtr<FJsonObject> Input = MakeShared<FJsonObject>();
	const TArray<TSharedPtr<FJsonValue>>* Edits = nullptr;
	const bool bIsEdit = TryGetArrayParam(Params, TEXT("edits"), Edits) && Edits;
	const FString Dsl = OptionalString(Params, TEXT("dsl"), TEXT(""));
	if (bIsEdit) Input->SetArrayField(TEXT("edits"), *Edits);
	else Input->SetStringField(TEXT("dsl"), Dsl);
	const FString Scope = OptionalString(Params, TEXT("scope"), TEXT(""));

	UBlueprint* Blueprint = LoadBlueprint(AssetPath);
	if (!Blueprint) return BlueprintNotFoundError(AssetPath);

	TSharedPtr<FJsonObject> Result = MCPDslPreflight::Analyze(Blueprint, MCPDslPreflight::InputText(Input, bIsEdit), Scope, bIsEdit);
	Result->SetBoolField(TEXT("success"), true);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	if (Result->GetBoolField(TEXT("constructionScriptTombstone")))
	{
		Result->SetStringField(TEXT("refusal"), MCPDslPreflight::ConstructionScriptWayForward());
	}
	else if (Result->GetBoolField(TEXT("destructive")))
	{
		Result->SetStringField(TEXT("wayForward"), MCPDslPreflight::WayForward());
	}
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// #1916: split_pin / recombine_pin, the editor's Split Struct Pin and Recombine
// Struct Pin through UEdGraphSchema_K2, so a ported node keeps its pin shape.
// ---------------------------------------------------------------------------
namespace MCPSplitPin
{
	struct FTarget
	{
		UBlueprint* Blueprint = nullptr;
		UEdGraph* Graph = nullptr;
		UEdGraphNode* Node = nullptr;
		UEdGraphPin* Pin = nullptr;
		const UEdGraphSchema_K2* Schema = nullptr;
	};

	/** Out arrives with Blueprint, Graph and Node looked up (possibly null). */
	TSharedPtr<FJsonValue> Resolve(const FString& AssetPath, const FString& GraphName, const FString& NodeId, const FString& PinName, FTarget& Out)
	{
		if (!Out.Blueprint) return BlueprintNotFoundError(AssetPath);
		if (!Out.Graph) return MCPError(FString::Printf(TEXT("Graph not found: %s"), *GraphName));
		Out.Schema = Cast<UEdGraphSchema_K2>(Out.Graph->GetSchema());
		if (!Out.Schema) return MCPError(FString::Printf(TEXT("Graph '%s' is not a Blueprint script graph, so its pins cannot be split."), *GraphName));
		if (!Out.Node) return MCPError(FString::Printf(TEXT("Node not found: %s"), *NodeId));
		TArray<FString> PinNames;
		for (UEdGraphPin* Candidate : Out.Node->Pins)
		{
			if (!Candidate) continue;
			PinNames.Add(Candidate->PinName.ToString());
			if (!Out.Pin && Candidate->PinName.ToString().Equals(PinName, ESearchCase::IgnoreCase)) Out.Pin = Candidate;
		}
		if (!Out.Pin)
		{
			return MCPError(FString::Printf(TEXT("Pin not found: '%s' on node '%s'. Pins: %s"),
				*PinName, *NodeId, *FString::Join(PinNames, TEXT(", "))));
		}
		return nullptr;
	}

	UEdGraphPin* FindPin(UEdGraphNode* Node, const FString& Name, EEdGraphPinDirection Direction)
	{
		for (UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin && Pin->Direction == Direction && Pin->PinName.ToString() == Name) return Pin;
		}
		return nullptr;
	}

	TArray<TSharedPtr<FJsonValue>> DescribeSubPins(const UEdGraphPin* Parent)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		if (!Parent) return Out;
		for (const UEdGraphPin* Sub : Parent->SubPins)
		{
			if (!Sub) continue;
			TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
			O->SetStringField(TEXT("name"), Sub->PinName.ToString());
			O->SetStringField(TEXT("displayName"), Sub->GetDisplayName().ToString());
			O->SetStringField(TEXT("category"), Sub->PinType.PinCategory.ToString());
			if (Sub->PinType.PinSubCategoryObject.IsValid())
			{
				O->SetStringField(TEXT("subCategoryObject"), Sub->PinType.PinSubCategoryObject->GetName());
			}
			Out.Add(MakeShared<FJsonValueObject>(O));
		}
		return Out;
	}

	void Finish(const TSharedPtr<FJsonObject>& Result, UBlueprint* Blueprint, const FString& AssetPath, bool bDeferCompile)
	{
		FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
		if (!bDeferCompile) FKismetEditorUtilities::CompileBlueprint(Blueprint);
		FString SaveError;
		const bool bSaved = SaveAssetPackageChecked(Blueprint, SaveError);
		MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
	}
}

TSharedPtr<FJsonValue> FBlueprintHandlers::SplitPin(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	const FString GraphName = ReadGraphNameOrSelector(Params, TEXT("EventGraph"));
	FString NodeId;
	if (auto Err = RequireString(Params, TEXT("nodeId"), NodeId)) return Err;
	FString PinName;
	if (auto Err = RequireString(Params, TEXT("pinName"), PinName)) return Err;
	const bool bDeferCompile = OptionalBool(Params, TEXT("deferCompile"), false);

	MCPSplitPin::FTarget T;
	T.Blueprint = LoadBlueprint(AssetPath);
	T.Graph = T.Blueprint ? FindGraph(T.Blueprint, GraphName) : nullptr;
	T.Node = T.Graph ? FindNodeByGuidOrName(T.Graph, NodeId) : nullptr;
	if (auto Err = MCPSplitPin::Resolve(AssetPath, GraphName, NodeId, PinName, T)) return Err;

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), AssetPath);
	Result->SetStringField(TEXT("graphName"), GraphName);
	Result->SetStringField(TEXT("nodeId"), T.Node->NodeGuid.ToString());
	Result->SetStringField(TEXT("pinName"), T.Pin->PinName.ToString());
	Result->SetStringField(TEXT("direction"), T.Pin->Direction == EGPD_Input ? TEXT("input") : TEXT("output"));

	if (T.Pin->SubPins.Num() > 0)
	{
		MCPSetExisted(Result);
		Result->SetBoolField(TEXT("alreadySplit"), true);
		Result->SetArrayField(TEXT("subPins"), MCPSplitPin::DescribeSubPins(T.Pin));
		return MCPResult(Result);
	}
	if (T.Pin->ParentPin)
	{
		return MCPError(FString::Printf(TEXT("'%s' is already a sub-pin of '%s'. Split a nested struct pin by its own name once it is visible, or recombine '%s' first."),
			*T.Pin->PinName.ToString(), *T.Pin->ParentPin->PinName.ToString(), *T.Pin->ParentPin->PinName.ToString()));
	}
	if (!T.Schema->CanSplitStructPin(*T.Pin))
	{
		const UScriptStruct* Struct = Cast<UScriptStruct>(T.Pin->PinType.PinSubCategoryObject.Get());
		return MCPError(FString::Printf(TEXT("Pin '%s' (%s%s) cannot be split. Only a single struct pin whose struct allows it (not an array, set or map, and not marked DisableSplitPin) splits; the node may also refuse it."),
			*T.Pin->PinName.ToString(), *T.Pin->PinType.PinCategory.ToString(), Struct ? *FString::Printf(TEXT(" %s"), *Struct->GetName()) : TEXT("")));
	}

	const FString ParentName = T.Pin->PinName.ToString();
	const EEdGraphPinDirection Direction = T.Pin->Direction;
	const int32 LinksBroken = T.Pin->LinkedTo.Num();
	T.Graph->Modify();
	T.Node->Modify();
	T.Schema->SplitPin(T.Pin, true);

	UEdGraphPin* Parent = MCPSplitPin::FindPin(T.Node, ParentName, Direction);
	if (!Parent || Parent->SubPins.Num() == 0)
	{
		return MCPError(FString::Printf(TEXT("The schema did not split '%s'; the node kept the pin whole."), *ParentName));
	}

	MCPSplitPin::Finish(Result, T.Blueprint, AssetPath, bDeferCompile);
	MCPSetUpdated(Result);
	Result->SetBoolField(TEXT("alreadySplit"), false);
	Result->SetNumberField(TEXT("linksBroken"), LinksBroken);
	Result->SetArrayField(TEXT("subPins"), MCPSplitPin::DescribeSubPins(Parent));
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), AssetPath);
	Payload->SetStringField(TEXT("graphName"), GraphName);
	Payload->SetStringField(TEXT("nodeId"), T.Node->NodeGuid.ToString());
	Payload->SetStringField(TEXT("pinName"), ParentName);
	MCPSetRollback(Result, TEXT("recombine_pin"), Payload);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FBlueprintHandlers::RecombinePin(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	const FString GraphName = ReadGraphNameOrSelector(Params, TEXT("EventGraph"));
	FString NodeId;
	if (auto Err = RequireString(Params, TEXT("nodeId"), NodeId)) return Err;
	FString PinName;
	if (auto Err = RequireString(Params, TEXT("pinName"), PinName)) return Err;
	const bool bDeferCompile = OptionalBool(Params, TEXT("deferCompile"), false);

	MCPSplitPin::FTarget T;
	T.Blueprint = LoadBlueprint(AssetPath);
	T.Graph = T.Blueprint ? FindGraph(T.Blueprint, GraphName) : nullptr;
	T.Node = T.Graph ? FindNodeByGuidOrName(T.Graph, NodeId) : nullptr;
	if (auto Err = MCPSplitPin::Resolve(AssetPath, GraphName, NodeId, PinName, T)) return Err;

	// The schema recombines through one of the sub-pins; either the split
	// parent's name or any of its sub-pins' names is accepted.
	UEdGraphPin* Parent = T.Pin->SubPins.Num() > 0 ? T.Pin : T.Pin->ParentPin;

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), AssetPath);
	Result->SetStringField(TEXT("graphName"), GraphName);
	Result->SetStringField(TEXT("nodeId"), T.Node->NodeGuid.ToString());

	if (!Parent)
	{
		MCPSetExisted(Result);
		Result->SetStringField(TEXT("pinName"), T.Pin->PinName.ToString());
		Result->SetBoolField(TEXT("alreadyCombined"), true);
		return MCPResult(Result);
	}
	UEdGraphPin* SubPin = Parent->SubPins.Num() > 0 ? Parent->SubPins[0] : nullptr;
	// CanRecombineStructPin refuses a sub-pin that still carries a wire, so ask
	// the node the question it delegates to, then break the sub-pins' wires
	// ourselves (what the editor's Recombine does) before recombining.
	if (!SubPin || !T.Node->CanSplitPin(Parent))
	{
		return MCPError(FString::Printf(TEXT("Pin '%s' cannot be recombined here; the node refuses it."), *Parent->PinName.ToString()));
	}

	const FString ParentName = Parent->PinName.ToString();
	const EEdGraphPinDirection Direction = Parent->Direction;
	int32 LinksBroken = 0;
	for (const UEdGraphPin* Sub : Parent->SubPins) if (Sub) LinksBroken += Sub->LinkedTo.Num();
	T.Graph->Modify();
	T.Node->Modify();
	for (UEdGraphPin* Sub : Parent->SubPins) if (Sub && Sub->LinkedTo.Num() > 0) T.Schema->BreakPinLinks(*Sub, /*bSendsNodeNotification*/ true);
	T.Schema->RecombinePin(SubPin);

	UEdGraphPin* After = MCPSplitPin::FindPin(T.Node, ParentName, Direction);
	if (!After || After->SubPins.Num() > 0 || After->bHidden)
	{
		return MCPError(FString::Printf(TEXT("The schema did not recombine '%s'."), *ParentName));
	}

	MCPSplitPin::Finish(Result, T.Blueprint, AssetPath, bDeferCompile);
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("pinName"), ParentName);
	Result->SetBoolField(TEXT("alreadyCombined"), false);
	Result->SetNumberField(TEXT("linksBroken"), LinksBroken);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), AssetPath);
	Payload->SetStringField(TEXT("graphName"), GraphName);
	Payload->SetStringField(TEXT("nodeId"), T.Node->NodeGuid.ToString());
	Payload->SetStringField(TEXT("pinName"), ParentName);
	MCPSetRollback(Result, TEXT("split_pin"), Payload);
	return MCPResult(Result);
}
