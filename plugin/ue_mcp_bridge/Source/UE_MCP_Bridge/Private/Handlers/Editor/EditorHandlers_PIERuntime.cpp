// Runtime (PIE) inspection and control that previously required Python.
//
// Covers the cluster of agent reports #739, #756, #757, #761, #764, #770,
// #777, #778: calling functions on non-actor UObjects, reading live skeletal
// bone and socket transforms, teleporting a possessed character in a way that
// CharacterMovement does not immediately undo, and reaching PIE worlds other
// than the primary one in a multiplayer session.
//
// Translation-unit partition of FEditorHandlers; registrations live in
// EditorHandlers.cpp::RegisterHandlers.

#include "EditorHandlers.h"

#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "HandlerPagination.h"
#include "HandlerFunctionCall.h"
#include "HandlerJsonProperty.h"
#include "HandlerPropertyText.h"
#include "HandlerSkinnedAsset.h"
#include "HandlerStaticMeshAsset.h"
#include "HandlerGeometryCollectionAsset.h"
#include "JsonSerializer.h"

#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SkinnedMeshComponent.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Misc/PackageName.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PawnMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "EditorSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "Subsystems/EngineSubsystem.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/UObjectHash.h"
#include "UObject/Script.h"
#include "UObject/UObjectIterator.h"
#include "UObject/GCObjectScopeGuard.h"

namespace
{
	/**
	 * #802: match a requested property name against a reflected one, accepting
	 * the spelling the Details panel shows. A Blueprint variable declared as
	 * WorldContextObject is displayed (and asked for) as "World Context Object",
	 * and a bool bIsActive is displayed as "Is Active", so an exact-name filter
	 * reports a property that plainly exists as missing.
	 */
	bool PropertyNameMatches(const FProperty* Prop, const FString& Requested)
	{
		if (!Prop) return false;
		const FString Actual = Prop->GetName();
		if (Actual.Equals(Requested, ESearchCase::IgnoreCase)) return true;

		const FString Squashed = Requested.Replace(TEXT(" "), TEXT(""));
		if (Squashed.IsEmpty()) return false;
		if (Actual.Equals(Squashed, ESearchCase::IgnoreCase)) return true;
		// The display name of a bool drops the Unreal "b" prefix.
		if (Prop->IsA<FBoolProperty>() && Actual.Equals(TEXT("b") + Squashed, ESearchCase::IgnoreCase)) return true;
		return false;
	}

	/** A reflected property on Struct by exact name, or by its Details-panel spelling. */
	FProperty* FindPropertyBySpelling(const UStruct* Struct, const FString& Requested)
	{
		if (!Struct) return nullptr;
		if (FProperty* Exact = Struct->FindPropertyByName(FName(*Requested))) return Exact;
		for (TFieldIterator<FProperty> It(Struct, EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			if (PropertyNameMatches(*It, Requested)) return *It;
		}
		return nullptr;
	}

	/**
	 * #802: rewrite the leading token of a dotted property path to the reflected
	 * name when the caller used the Details-panel spelling. Only the leading
	 * token needs it: that is the one an agent copies out of the editor UI, and
	 * the rest of the path is typed against what this handler reports back.
	 */
	FString CanonicalizeLeadingToken(UStruct* Owner, const FString& PropertyPath)
	{
		if (!Owner) return PropertyPath;

		FString Head = PropertyPath;
		FString Tail;
		int32 DotPos = INDEX_NONE;
		if (PropertyPath.FindChar(TEXT('.'), DotPos))
		{
			Head = PropertyPath.Left(DotPos);
			Tail = PropertyPath.RightChop(DotPos);
		}

		FString Bare = Head;
		FString IndexSuffix;
		int32 BracketPos = INDEX_NONE;
		if (Bare.FindChar(TEXT('['), BracketPos))
		{
			IndexSuffix = Bare.RightChop(BracketPos);
			Bare = Bare.Left(BracketPos);
		}

		if (Owner->FindPropertyByName(FName(*Bare))) return PropertyPath;
		for (TFieldIterator<FProperty> It(Owner, EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			if (PropertyNameMatches(*It, Bare))
			{
				return It->GetName() + IndexSuffix + Tail;
			}
		}
		return PropertyPath;
	}

	/**
	 * #1212: resolve a dotted or indexed property path on a live object. The
	 * leading token takes the Details-panel spelling, and on an actor it may
	 * name a component instance when no property of that name exists.
	 */
	bool ResolveRuntimePropertyPath(UObject* Target, const FString& Path,
		FProperty*& OutProp, void*& OutValueAddr, UObject*& OutOwner, FString& OutError)
	{
		const FString Canonical = CanonicalizeLeadingToken(Target->GetClass(), Path);
		if (MCPJsonProperty::ResolveDottedPath(Target, Canonical, OutProp, OutValueAddr, OutOwner, OutError)) return true;

		int32 DotPos = INDEX_NONE;
		AActor* AsActor = Cast<AActor>(Target);
		if (!AsActor || !Path.FindChar(TEXT('.'), DotPos)) return false;
		const FString Head = Path.Left(DotPos);
		for (UActorComponent* Comp : AsActor->GetComponents())
		{
			if (Comp && Comp->GetName().Equals(Head, ESearchCase::IgnoreCase))
			{
				const FString Rest = CanonicalizeLeadingToken(Comp->GetClass(), Path.RightChop(DotPos + 1));
				return MCPJsonProperty::ResolveDottedPath(Comp, Rest, OutProp, OutValueAddr, OutOwner, OutError);
			}
		}
		return false;
	}

	/**
	 * #1215: follow a dotted chain of object-reference properties from Root,
	 * e.g. "GameSettings.Game Settings". A segment may index an array of object
	 * references ("Items[2]") or, on an actor, name a component instance.
	 */
	UObject* FollowObjectPropertyPath(UObject* Root, const FString& Path, FString& OutError)
	{
		TArray<FString> Segments;
		Path.ParseIntoArray(Segments, TEXT("."), true);
		UObject* Current = Root;
		for (const FString& RawSegment : Segments)
		{
			FString Name = RawSegment.TrimStartAndEnd();
			int32 Index = INDEX_NONE;
			int32 Bracket = INDEX_NONE;
			if (Name.FindChar(TEXT('['), Bracket) && Name.EndsWith(TEXT("]")))
			{
				const FString IndexText = Name.Mid(Bracket + 1, Name.Len() - Bracket - 2);
				if (!IndexText.IsNumeric())
				{
					OutError = FString::Printf(TEXT("propertyPath segment '%s' has a non-numeric index"), *RawSegment);
					return nullptr;
				}
				Index = FCString::Atoi(*IndexText);
				Name = Name.Left(Bracket);
			}

			UObject* Next = nullptr;
			if (FProperty* Prop = FindPropertyBySpelling(Current->GetClass(), Name))
			{
				FProperty* ValueProp = Prop;
				void* ValueAddr = Prop->ContainerPtrToValuePtr<void>(Current);
				if (Index != INDEX_NONE)
				{
					FArrayProperty* ArrayProp = CastField<FArrayProperty>(Prop);
					if (!ArrayProp)
					{
						OutError = FString::Printf(TEXT("propertyPath segment '%s': %s is not an array"), *RawSegment, *Prop->GetName());
						return nullptr;
					}
					FScriptArrayHelper Helper(ArrayProp, ValueAddr);
					if (!Helper.IsValidIndex(Index))
					{
						OutError = FString::Printf(TEXT("propertyPath segment '%s': index %d out of range (num=%d)"), *RawSegment, Index, Helper.Num());
						return nullptr;
					}
					ValueProp = ArrayProp->Inner;
					ValueAddr = Helper.GetRawPtr(Index);
				}
				FObjectPropertyBase* ObjectProp = CastField<FObjectPropertyBase>(ValueProp);
				if (!ObjectProp)
				{
					OutError = FString::Printf(TEXT("propertyPath segment '%s' on %s is a %s, not an object reference"),
						*RawSegment, *Current->GetClass()->GetName(), *ValueProp->GetCPPType());
					return nullptr;
				}
				Next = ObjectProp->GetObjectPropertyValue(ValueAddr);
				if (!IsValid(Next))
				{
					OutError = FString::Printf(TEXT("propertyPath segment '%s' on %s is null"), *RawSegment, *Current->GetPathName());
					return nullptr;
				}
			}
			else if (AActor* AsActor = Cast<AActor>(Current))
			{
				for (UActorComponent* Comp : AsActor->GetComponents())
				{
					if (Comp && Comp->GetName().Equals(Name, ESearchCase::IgnoreCase)) { Next = Comp; break; }
				}
			}
			if (!Next)
			{
				TArray<FString> Candidates;
				for (TFieldIterator<FObjectPropertyBase> It(Current->GetClass(), EFieldIteratorFlags::IncludeSuper); It && Candidates.Num() < 40; ++It)
				{
					Candidates.Add(It->GetName());
				}
				OutError = FString::Printf(TEXT("propertyPath segment '%s' is not an object property%s of %s. Object properties: [%s]"),
					*RawSegment, Current->IsA<AActor>() ? TEXT(" or component") : TEXT(""),
					*Current->GetClass()->GetName(), *FString::Join(Candidates, TEXT(", ")));
				return nullptr;
			}
			Current = Next;
		}
		return Current;
	}

	/**
	 * #739: resolve any UObject a caller might want to call into, not just a
	 * placed actor. Accepts an explicit object path, or one of the well-known
	 * runtime singletons an agent actually reaches for, none of which have an
	 * actor label to target: the GameInstance, GameMode, GameState, a player
	 * controller/pawn, or a named subsystem.
	 */
	UObject* ResolveRuntimeRoot(
		const TSharedPtr<FJsonObject>& Params,
		UWorld* World,
		FString& OutDescription,
		FString& OutError)
	{
		// Every selector is read before any of them is used, the way
		// MCPResolveActor reads both of its keys (#1057).
		const FString ObjectPath = OptionalString(Params, TEXT("objectPath"));
		const FString Target = OptionalString(Params, TEXT("target")).ToLower();
		const int32 PlayerIndex = OptionalInt(Params, TEXT("playerIndex"), 0);
		FString SubsystemName;
		const bool bHasSubsystemName = TryGetStringParam(Params, TEXT("subsystemClass"), SubsystemName);

		if (!ObjectPath.IsEmpty())
		{
			// FindObject first: in PIE the live instance already exists and
			// loading would resolve the editor-world asset instead.
			UObject* Found = FindObject<UObject>(nullptr, *ObjectPath);
			if (!Found) Found = LoadObject<UObject>(nullptr, *ObjectPath);
			if (!IsValid(Found))
			{
				OutError = Found
					? FString::Printf(TEXT("Object is no longer valid: %s"), *ObjectPath)
					: FString::Printf(TEXT("Object not found: %s"), *ObjectPath);
				return nullptr;
			}
			OutDescription = Found->GetPathName();
			return Found;
		}

		if (Target.IsEmpty())
		{
			OutError = TEXT("Provide 'objectPath', or 'target' (gameinstance|gamemode|gamestate|playercontroller|playerpawn|subsystem)");
			return nullptr;
		}
		if (!World)
		{
			OutError = TEXT("No world available to resolve a runtime target against");
			return nullptr;
		}

		if (Target == TEXT("gameinstance"))
		{
			UGameInstance* GI = World->GetGameInstance();
			if (!GI) { OutError = TEXT("World has no GameInstance"); return nullptr; }
			OutDescription = GI->GetPathName();
			return GI;
		}
		if (Target == TEXT("gamemode"))
		{
			AGameModeBase* GM = World->GetAuthGameMode();
			if (!GM) { OutError = TEXT("World has no authoritative GameMode (clients do not have one)"); return nullptr; }
			OutDescription = GM->GetPathName();
			return GM;
		}
		if (Target == TEXT("gamestate"))
		{
			AGameStateBase* GS = World->GetGameState();
			if (!GS) { OutError = TEXT("World has no GameState"); return nullptr; }
			OutDescription = GS->GetPathName();
			return GS;
		}
		if (Target == TEXT("playercontroller"))
		{
			APlayerController* PC = UGameplayStatics::GetPlayerController(World, PlayerIndex);
			if (!PC) { OutError = FString::Printf(TEXT("No player controller at index %d"), PlayerIndex); return nullptr; }
			OutDescription = PC->GetPathName();
			return PC;
		}
		if (Target == TEXT("playerpawn"))
		{
			APawn* Pawn = UGameplayStatics::GetPlayerPawn(World, PlayerIndex);
			if (!Pawn) { OutError = FString::Printf(TEXT("No player pawn at index %d"), PlayerIndex); return nullptr; }
			OutDescription = Pawn->GetPathName();
			return Pawn;
		}
		if (Target == TEXT("subsystem"))
		{
			if (!bHasSubsystemName || SubsystemName.IsEmpty())
			{
				OutError = TEXT("target=subsystem requires 'subsystemClass'");
				return nullptr;
			}
			UClass* Cls = MCPResolveClassOfType(SubsystemName, USubsystem::StaticClass());
			if (!Cls)
			{
				OutError = FString::Printf(TEXT("Subsystem class not found: %s (a short name, /Script/Module.Class path, or Blueprint subsystem class)"), *SubsystemName);
				return nullptr;
			}
			// Each collection ensures the class derives from its own base, so a
			// class is only handed to the collection that owns its kind (#1249).
			UObject* Found = nullptr;
			FString Scope;
			if (Cls->IsChildOf(UWorldSubsystem::StaticClass()))
			{
				Scope = TEXT("world");
				Found = World->GetSubsystemBase(Cls);
			}
			else if (Cls->IsChildOf(UGameInstanceSubsystem::StaticClass()))
			{
				Scope = TEXT("game instance");
				if (UGameInstance* GI = World->GetGameInstance())
				{
					Found = GI->GetSubsystemBase(Cls);
				}
			}
			else if (Cls->IsChildOf(ULocalPlayerSubsystem::StaticClass()))
			{
				Scope = FString::Printf(TEXT("local player %d"), PlayerIndex);
				ULocalPlayer* LocalPlayer = nullptr;
				if (APlayerController* PC = UGameplayStatics::GetPlayerController(World, PlayerIndex))
				{
					LocalPlayer = PC->GetLocalPlayer();
				}
				if (!LocalPlayer)
				{
					if (UGameInstance* GI = World->GetGameInstance())
					{
						LocalPlayer = GI->GetLocalPlayerByIndex(PlayerIndex);
					}
				}
				if (!LocalPlayer)
				{
					OutError = FString::Printf(
						TEXT("'%s' is a LocalPlayer subsystem and world %s has no local player at playerIndex %d. A dedicated server has none; pick a client with pieInstance."),
						*SubsystemName, *World->GetName(), PlayerIndex);
					return nullptr;
				}
				Found = LocalPlayer->GetSubsystemBase(Cls);
			}
			else if (Cls->IsChildOf(UEngineSubsystem::StaticClass()))
			{
				Scope = TEXT("engine");
				if (GEngine) Found = GEngine->GetEngineSubsystemBase(Cls);
			}
			else if (Cls->IsChildOf(UEditorSubsystem::StaticClass()))
			{
				Scope = TEXT("editor");
				if (GEditor) Found = GEditor->GetEditorSubsystemBase(Cls);
			}
			else
			{
				OutError = FString::Printf(
					TEXT("'%s' (%s) is not a world, game instance, local player, engine or editor subsystem class"),
					*SubsystemName, *Cls->GetPathName());
				return nullptr;
			}
			if (!Found)
			{
				OutError = FString::Printf(TEXT("Subsystem '%s' is not active in the %s scope of world %s"),
					*SubsystemName, *Scope, *World->GetName());
				return nullptr;
			}
			OutDescription = Found->GetPathName();
			return Found;
		}

		OutError = FString::Printf(TEXT("Unknown target '%s'. Use gameinstance|gamemode|gamestate|playercontroller|playerpawn|subsystem, or pass objectPath."), *Target);
		return nullptr;
	}

	/**
	 * #1203: read a struct from a zero-argument getter on Target, apply Patch to
	 * its fields (dotted paths, structured JSON values) and return it in the
	 * structured form an `args` entry takes.
	 */
	TSharedPtr<FJsonValue> ReadPatchedStructFromGetter(UObject* Target, const FString& GetterName,
		const TSharedPtr<FJsonObject>& Patch, const UScriptStruct* ExpectedStruct, FString& OutError)
	{
		UFunction* Getter = Target->FindFunction(FName(*GetterName));
		if (!Getter)
		{
			OutError = FString::Printf(TEXT("modify.getter '%s' not found on %s"), *GetterName, *Target->GetClass()->GetName());
			return nullptr;
		}
		FStructProperty* ReturnProp = CastField<FStructProperty>(Getter->GetReturnProperty());
		if (!ReturnProp)
		{
			OutError = FString::Printf(TEXT("modify.getter '%s' does not return a struct"), *GetterName);
			return nullptr;
		}
		if (ExpectedStruct && ReturnProp->Struct != ExpectedStruct)
		{
			OutError = FString::Printf(TEXT("modify.getter '%s' returns %s but the argument takes %s"),
				*GetterName, *ReturnProp->Struct->GetName(), *ExpectedStruct->GetName());
			return nullptr;
		}
		for (TFieldIterator<FProperty> It(Getter); It && (It->PropertyFlags & CPF_Parm); ++It)
		{
			const bool bInput = !(It->PropertyFlags & CPF_ReturnParm)
				&& (!(It->PropertyFlags & CPF_OutParm) || (It->PropertyFlags & CPF_ReferenceParm));
			if (bInput)
			{
				OutError = FString::Printf(TEXT("modify.getter '%s' takes arguments; only a zero-argument getter can be read here"), *GetterName);
				return nullptr;
			}
		}

		TArray<uint8> Frame;
		Frame.SetNumZeroed(Getter->ParmsSize);
		for (TFieldIterator<FProperty> It(Getter); It && (It->PropertyFlags & CPF_Parm); ++It)
		{
			It->InitializeValue_InContainer(Frame.GetData());
		}
		bool bUsedEditorGuard = false;
		MCPFunctionCall::ProcessEventInOwnContext(Target, Getter, Frame.GetData(), bUsedEditorGuard);

		void* StructMemory = ReturnProp->ContainerPtrToValuePtr<void>(Frame.GetData());
		TSharedPtr<FJsonValue> Out;
		bool bPatched = true;
		if (Patch.IsValid())
		{
			for (const auto& Entry : Patch->Values)
			{
				const FString Key(Entry.Key);
				TArray<FString> Parts;
				Key.ParseIntoArray(Parts, TEXT("."), true);
				const UStruct* Owner = ReturnProp->Struct;
				void* Container = StructMemory;
				FProperty* Leaf = nullptr;
				for (int32 Index = 0; Index < Parts.Num(); ++Index)
				{
					FProperty* Field = FindPropertyBySpelling(Owner, Parts[Index]);
					if (!Field)
					{
						OutError = FString::Printf(TEXT("modify.patch '%s': no field '%s' on %s"), *Key, *Parts[Index], *Owner->GetName());
						break;
					}
					if (Index == Parts.Num() - 1) { Leaf = Field; break; }
					FStructProperty* Nested = CastField<FStructProperty>(Field);
					if (!Nested)
					{
						OutError = FString::Printf(TEXT("modify.patch '%s': '%s' is not a struct"), *Key, *Parts[Index]);
						break;
					}
					Container = Nested->ContainerPtrToValuePtr<void>(Container);
					Owner = Nested->Struct;
				}
				FString SetError;
				if (!Leaf || !MCPJsonProperty::SetJsonOnProperty(Leaf, Leaf->ContainerPtrToValuePtr<void>(Container), Entry.Value, SetError))
				{
					if (Leaf) OutError = FString::Printf(TEXT("modify.patch '%s': %s"), *Key, *SetError);
					bPatched = false;
					break;
				}
			}
		}
		if (bPatched) Out = FMCPJsonSerializer::SerializeValue(StructMemory, ReturnProp);
		MCPFunctionCall::DestroyFrame(Getter, Frame.GetData());
		return Out;
	}

	/** The root selected by objectPath or target, then propertyPath followed from it (#1215). */
	UObject* ResolveRuntimeObject(
		const TSharedPtr<FJsonObject>& Params,
		UWorld* World,
		FString& OutDescription,
		FString& OutError)
	{
		const FString PropertyPath = OptionalString(Params, TEXT("propertyPath"));
		UObject* Root = ResolveRuntimeRoot(Params, World, OutDescription, OutError);
		if (!Root || PropertyPath.IsEmpty()) return Root;
		UObject* Leaf = FollowObjectPropertyPath(Root, PropertyPath, OutError);
		if (!Leaf) return nullptr;
		OutDescription = Leaf->GetPathName();
		return Leaf;
	}

	/**
	 * Marshal JSON args into a UFunction frame, call it, and read outputs back.
	 * Args is the name -> value map MCPNormalizeFunctionArgs produced, or
	 * invalid for none; Params is the call's own bag, read for deferToNextTick.
	 */
	TSharedPtr<FJsonValue> CallFunctionWithJsonArgs(
		UObject* CallTarget,
		const FString& FunctionName,
		const TSharedPtr<FJsonObject>& Params,
		const TSharedPtr<FJsonObject>& Args,
		const TSharedPtr<FJsonObject>& Result)
	{
		UFunction* Func = CallTarget->FindFunction(FName(*FunctionName));
		if (!Func)
		{
			// List candidates: guessing a UFUNCTION name is the main failure mode.
			TArray<FString> Names;
			for (TFieldIterator<UFunction> It(CallTarget->GetClass()); It && Names.Num() < 40; ++It)
			{
				Names.Add(It->GetName());
			}
			return MCPError(FString::Printf(
				TEXT("Function '%s' not found on %s. Available: [%s]"),
				*FunctionName, *CallTarget->GetClass()->GetName(), *FString::Join(Names, TEXT(", "))));
		}

		// The per-entry convention answer, emitted here because this is where
		// the resolved UFunction is known. Whether the call CAN have written
		// anything is answerable off its own flags: a BlueprintPure or const
		// function is declared to be a query. Past that the effect is opaque,
		// and nothing here compares before to after, so changeDetected says the
		// answer is a declaration rather than a measurement.
		//
		// FLAGS ONLY, no prose. invoke_object_functions runs up to 64 calls and
		// puts one of these objects in its results array for each, so a note
		// written here would be shipped 64 times. The wording lives once, on
		// the handler that advertises the action.
		const bool bPureFunction = Func->HasAnyFunctionFlags(FUNC_BlueprintPure | FUNC_Const);
		Result->SetBoolField(TEXT("pure"), bPureFunction);
		Result->SetBoolField(TEXT("changed"), !bPureFunction);
		Result->SetBoolField(TEXT("changeDetected"), false);
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		if (auto Err = MCPRejectUnknownFunctionArgs(Func, Args)) return Err;

		TArray<uint8> ParamBuf;
		ParamBuf.SetNumZeroed(Func->ParmsSize);
		for (TFieldIterator<FProperty> It(Func); It && (It->PropertyFlags & CPF_Parm); ++It)
		{
			It->InitializeValue_InContainer(ParamBuf.GetData());
		}

		auto Cleanup = [&]()
		{
			for (TFieldIterator<FProperty> It(Func); It && (It->PropertyFlags & CPF_Parm); ++It)
			{
				It->DestroyValue_InContainer(ParamBuf.GetData());
			}
		};

		if (Args.IsValid())
		{
			for (TFieldIterator<FProperty> It(Func); It && (It->PropertyFlags & CPF_Parm); ++It)
			{
				FProperty* P = *It;
				if (P->PropertyFlags & CPF_ReturnParm) continue;
				if ((P->PropertyFlags & CPF_OutParm) && !(P->PropertyFlags & CPF_ReferenceParm)) continue;
				TSharedPtr<FJsonValue> Val = Args->TryGetField(P->GetName());
				if (!Val.IsValid()) continue;
				FString E;
				if (!MCPJsonProperty::SetJsonOnProperty(P, P->ContainerPtrToValuePtr<void>(ParamBuf.GetData()), Val, E))
				{
					Cleanup();
					return MCPError(FString::Printf(TEXT("Argument '%s': %s"), *P->GetName(), *E));
				}
			}
		}

		// ProcessEvent can run arbitrary game code, including code that tears
		// down the world and collects garbage, and CallTarget is read again
		// below to export out params.
		FGCObjectScopeGuard TargetGuard(CallTarget);

		// #1217: a target in a running PIE instance is called in that instance's
		// context without the editor script guard, so an RPC routes the way game
		// code on that instance would. The guard, which forces every actor
		// callspace to Local (#973), is only opened for editor-world targets.
		const bool bNeedsGuard = MCPFunctionCall::NeedsEditorScriptGuard(CallTarget);
		FString NaturalCallspace;
		const bool bCallspaceForcedLocal = bNeedsGuard
			&& MCPFunctionCall::WouldForceNetCallspaceLocal(CallTarget, Func, NaturalCallspace);
		if (!bNeedsGuard) NaturalCallspace = MCPFunctionCall::NetCallspaceOf(CallTarget, Func);

		// The opt-in escape from that override: queued for the next engine tick,
		// the send happens after the guard's scope has ended and the call routes
		// the way it would from game code. Nothing can be read back, because the
		// response is written before the call runs.
		if (OptionalBool(Params, TEXT("deferToNextTick"), false))
		{
			Result->SetStringField(TEXT("functionName"), FunctionName);
			Result->SetBoolField(TEXT("deferred"), true);
			if (!NaturalCallspace.IsEmpty())
			{
				Result->SetStringField(TEXT("netCallspace"), NaturalCallspace);
			}
			Result->SetStringField(TEXT("note"), TEXT(
				"Queued for the next engine tick, outside the editor script-execution guard, so a replicated function "
				"routes through GetFunctionCallspace normally instead of being forced to Local. Return and out "
				"parameters are not reported: the response is written before the call runs. Read the effect back "
				"afterwards with editor(get_object_properties) or editor(get_runtime_values)."));
			MCPFunctionCall::DeferProcessEventToNextTick(CallTarget, Func, MoveTemp(ParamBuf));
			return MCPResult(Result);
		}

		// #806: an actor whose world never initialised for play (every editor
		// world) silently skips ProcessEvent unless the function is marked
		// CallInEditor, so that case runs under the guard.
		bool bUsedEditorGuard = false;
		MCPFunctionCall::ProcessEventInOwnContext(CallTarget, Func, ParamBuf.GetData(), bUsedEditorGuard);
		Result->SetStringField(TEXT("callContext"), bUsedEditorGuard ? TEXT("editorScriptGuard") : TEXT("playInstance"));
		if (const UWorld* PlayWorld = MCPPlayWorldOf(CallTarget))
		{
			if (const FWorldContext* Ctx = GEngine ? GEngine->GetWorldContextFromWorld(PlayWorld) : nullptr)
			{
				Result->SetNumberField(TEXT("callPieInstance"), Ctx->PIEInstance);
			}
		}

		if (bCallspaceForcedLocal)
		{
			Result->SetStringField(TEXT("netCallspace"), NaturalCallspace);
			Result->SetBoolField(TEXT("callspaceForcedLocal"), true);
			Result->SetStringField(TEXT("warning"),
				MCPFunctionCall::DescribeForcedLocalCallspace(FunctionName, NaturalCallspace));
		}
		else if (!NaturalCallspace.IsEmpty())
		{
			Result->SetStringField(TEXT("netCallspace"), NaturalCallspace);
			Result->SetBoolField(TEXT("callspaceForcedLocal"), false);
		}
		// NOTE: UObject* out-params live in ParamBuf, which is raw bytes and
		// invisible to GC. Guarding them after the fact cannot help - by then a
		// collection has already happened - so out-param objects are validated
		// with IsValid() at export time instead.

		// #885: containers come back as real JSON, scalars and structs keep
		// their export-text spelling, and an object out-param the call
		// destroyed is reported as such rather than dereferenced. All three
		// live in MCPFunctionCall so the wire format cannot diverge between
		// the call actions.
		TSharedPtr<FJsonObject> OutVals = MakeShared<FJsonObject>();
		MCPFunctionCall::WriteOutputs(OutVals, Func, ParamBuf.GetData(), CallTarget);
		Cleanup();

		Result->SetStringField(TEXT("functionName"), FunctionName);
		Result->SetObjectField(TEXT("returnValues"), OutVals);
		return MCPResult(Result);
	}
}

// #778: enumerate the running PIE worlds so a caller can see that a client
// exists at all, and learn the instance id to address it with.
TSharedPtr<FJsonValue> FEditorHandlers::ListPIEInstances(const TSharedPtr<FJsonObject>& Params)
{
	if (!GEngine) return MCPError(TEXT("Engine not available"));

	TArray<TSharedPtr<FJsonValue>> Instances;
	for (const FWorldContext& Ctx : GEngine->GetWorldContexts())
	{
		if (Ctx.WorldType != EWorldType::PIE && Ctx.WorldType != EWorldType::Game) continue;
		UWorld* World = Ctx.World();
		if (!World) continue;

		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetNumberField(TEXT("pieInstance"), Ctx.PIEInstance);
		Entry->SetStringField(TEXT("worldPath"), World->GetPathName());
		Entry->SetStringField(TEXT("worldName"), World->GetName());
		Entry->SetStringField(TEXT("netMode"), DescribePIENetMode(World));
		Entry->SetBoolField(TEXT("isServer"), World->GetNetMode() != NM_Client);
		Entry->SetBoolField(TEXT("hasGameViewport"), World->GetGameViewport() != nullptr);
		Entry->SetNumberField(TEXT("playerCount"), World->GetNumPlayerControllers());
		if (AGameStateBase* GS = World->GetGameState())
		{
			Entry->SetStringField(TEXT("gameState"), GS->GetClass()->GetName());
		}
		Instances.Add(MakeShared<FJsonValueObject>(Entry));
	}

	auto Result = MCPSuccess();
	Result->SetArrayField(TEXT("instances"), Instances);
	Result->SetNumberField(TEXT("count"), Instances.Num());
	if (Instances.Num() == 0)
	{
		Result->SetStringField(TEXT("note"), TEXT("PIE is not running. Start it with editor(play_in_editor)."));
	}
	return MCPResult(Result);
}

// #739: invoke a UFUNCTION on any UObject, not just a placed actor. The
// GameInstance, GameMode, GameState and subsystems have no actor label, so
// invoke_function could never reach them and every save-game or subsystem test
// fell back to execute_python.
TSharedPtr<FJsonValue> FEditorHandlers::InvokeObjectFunction(const TSharedPtr<FJsonObject>& Params)
{
	FString FunctionName;
	if (auto Err = RequireString(Params, TEXT("functionName"), FunctionName)) return Err;
	// A map, an entry list or a JSON string of either, refused before the
	// target is resolved (#811).
	TSharedPtr<FJsonObject> ArgsMap;
	if (auto Err = MCPReadFunctionArgs(Params, TEXT("args"), ArgsMap)) return Err;
	const TSharedPtr<FJsonObject>* ModifyObj = nullptr;
	const bool bHasModify = TryGetObjectParam(Params, TEXT("modify"), ModifyObj) && ModifyObj && ModifyObj->IsValid();

	UWorld* World = ResolveWorldFromParams(Params, TEXT("auto"));

	FString Description, Error;
	UObject* Target = ResolveRuntimeObject(Params, World, Description, Error);
	if (!Target) return MCPError(Error);

	// #1203: read-modify-write of a struct argument in one call. The getter's
	// struct is patched and handed to the setter as that argument.
	FString ModifiedArgument;
	if (bHasModify)
	{
		FString ArgumentName, GetterName;
		(*ModifyObj)->TryGetStringField(TEXT("argument"), ArgumentName);
		(*ModifyObj)->TryGetStringField(TEXT("getter"), GetterName);
		const TSharedPtr<FJsonObject>* PatchObj = nullptr;
		(*ModifyObj)->TryGetObjectField(TEXT("patch"), PatchObj);
		if (ArgumentName.IsEmpty() || GetterName.IsEmpty())
		{
			return MCPError(TEXT("modify takes {argument, getter, patch}: the setter's struct argument, the zero-argument getter that returns it, and the fields to change"));
		}
		UFunction* Setter = Target->FindFunction(FName(*FunctionName));
		FStructProperty* ArgProp = Setter ? CastField<FStructProperty>(Setter->FindPropertyByName(FName(*ArgumentName))) : nullptr;
		if (!ArgProp)
		{
			return MCPError(FString::Printf(TEXT("modify.argument '%s' is not a struct parameter of '%s' on %s"),
				*ArgumentName, *FunctionName, *Target->GetClass()->GetName()));
		}
		FString ModifyError;
		TSharedPtr<FJsonValue> Patched = ReadPatchedStructFromGetter(
			Target, GetterName, PatchObj ? *PatchObj : nullptr, ArgProp->Struct, ModifyError);
		if (!Patched.IsValid()) return MCPError(ModifyError);
		if (!ArgsMap.IsValid()) ArgsMap = MakeShared<FJsonObject>();
		ArgsMap->SetField(ArgProp->GetName(), Patched);
		ModifiedArgument = ArgProp->GetName();
	}

	auto Result = MCPSuccess();
	if (!ModifiedArgument.IsEmpty())
	{
		Result->SetStringField(TEXT("modifiedArgument"), ModifiedArgument);
		Result->SetField(TEXT("modifiedValue"), ArgsMap->TryGetField(ModifiedArgument));
	}
	Result->SetStringField(TEXT("objectPath"), Description);
	Result->SetStringField(TEXT("objectClass"), Target->GetClass()->GetName());
	if (World)
	{
		Result->SetStringField(TEXT("world"), World->GetPathName());
		Result->SetStringField(TEXT("netMode"), DescribePIENetMode(World));
	}
	// The convention markers, on the handler that advertises the action rather
	// than only inside the helper: a per-handler source scan has to be able to
	// see them here. Same lookup the helper performs, so the two agree by
	// construction; a name that resolves to nothing leaves the helper to return
	// the error and this Result is discarded.
	const UFunction* ResolvedFunc = Target->FindFunction(FName(*FunctionName));
	const bool bPure = ResolvedFunc && ResolvedFunc->HasAnyFunctionFlags(FUNC_BlueprintPure | FUNC_Const);
	Result->SetBoolField(TEXT("changed"), ResolvedFunc != nullptr && !bPure);
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	if (bPure)
	{
		Result->SetStringField(TEXT("idempotencyNote"),
			TEXT("The function is declared BlueprintPure or const, so it is a query: it reports a value and writes nothing. Calling it again returns the same answer for the same state."));
	}
	Result->SetStringField(TEXT("rollbackNote"), bPure
		? TEXT("A pure or const function writes nothing, so there is nothing to undo.")
		: TEXT("A UFUNCTION call has no known inverse. Wrap the sequence in editor(begin_transaction) and roll back with editor(cancel_transaction) when the effects are transactional, or undo the effect with whatever call your project treats as its opposite."));

	return CallFunctionWithJsonArgs(Target, FunctionName, Params, ArgsMap, Result);
}

// Run an ordered UObject call sequence in one handler dispatch. ProcessEvent is
// synchronous, so the editor tick loop cannot fire timers between entries.
// This is sequencing, not a transaction: a later failure does not roll back
// calls that already completed.
TSharedPtr<FJsonValue> FEditorHandlers::InvokeObjectFunctions(const TSharedPtr<FJsonObject>& Params)
{
	const TArray<TSharedPtr<FJsonValue>>* Calls = nullptr;
	if (!TryGetArrayParam(Params, TEXT("calls"), Calls) || !Calls || Calls->IsEmpty())
	{
		return MCPError(TEXT("Missing required non-empty array parameter 'calls'"));
	}
	if (Calls->Num() > 64)
	{
		return MCPBatchTooLargeError(TEXT("'calls' accepts at most 64 entries"), 64);
	}

	// Reject malformed entries before running any user code. Runtime failures
	// still stop the sequence without rolling back earlier successful calls.
	TArray<TSharedPtr<FJsonObject>> CallArgs;
	CallArgs.SetNum(Calls->Num());
	for (int32 Index = 0; Index < Calls->Num(); ++Index)
	{
		const TSharedPtr<FJsonObject>* CallParams = nullptr;
		if (!(*Calls)[Index].IsValid() || !(*Calls)[Index]->TryGetObject(CallParams) || !CallParams || !CallParams->IsValid())
		{
			return MCPError(FString::Printf(TEXT("calls[%d] must be an object"), Index));
		}
		FString FunctionName;
		if (!(*CallParams)->TryGetStringField(TEXT("functionName"), FunctionName) || FunctionName.IsEmpty())
		{
			return MCPError(FString::Printf(TEXT("calls[%d] requires non-empty 'functionName'"), Index));
		}
		const FString ObjectPath = OptionalString(*CallParams, TEXT("objectPath"));
		const FString Target = OptionalString(*CallParams, TEXT("target")).ToLower();
		if (ObjectPath.IsEmpty() && Target.IsEmpty())
		{
			return MCPError(FString::Printf(TEXT("calls[%d] requires 'objectPath' or 'target'"), Index));
		}
		if (ObjectPath.IsEmpty()
			&& Target != TEXT("gameinstance") && Target != TEXT("gamemode") && Target != TEXT("gamestate")
			&& Target != TEXT("playercontroller") && Target != TEXT("playerpawn") && Target != TEXT("subsystem"))
		{
			return MCPError(FString::Printf(TEXT("calls[%d] has unknown target '%s'"), Index, *Target));
		}
		if (ObjectPath.IsEmpty() && Target == TEXT("subsystem") && OptionalString(*CallParams, TEXT("subsystemClass")).IsEmpty())
		{
			return MCPError(FString::Printf(TEXT("calls[%d] target=subsystem requires 'subsystemClass'"), Index));
		}
		// Each call's args take the same forms as invoke_object_function's (#811).
		if (auto Err = MCPNormalizeFunctionArgs(
			TryGetParam(*CallParams, TEXT("args")), FString::Printf(TEXT("calls[%d].args"), Index), CallArgs[Index]))
		{
			return Err;
		}
	}

	UWorld* World = ResolveWorldFromParams(Params, TEXT("auto"));
	FGCObjectScopeGuard WorldGuard(World);
	auto Result = MCPSuccess();
	TArray<TSharedPtr<FJsonValue>> Results;
	Results.Reserve(Calls->Num());
	// Set by any entry whose own function was not declared pure. A sequence of
	// pure getters wrote nothing and should not report that it did.
	bool bAnyCallChanged = false;

	for (int32 Index = 0; Index < Calls->Num(); ++Index)
	{
		if (World && !IsValid(World))
		{
			const FString Error = TEXT("Selected world was destroyed by an earlier call");
			Results.Add(MCPError(Error));
			Result->SetBoolField(TEXT("success"), false);
			Result->SetStringField(TEXT("error"), FString::Printf(TEXT("Call %d failed: %s"), Index, *Error));
			Result->SetNumberField(TEXT("failedIndex"), Index);
			break;
		}

		const TSharedPtr<FJsonObject>* CallParams = nullptr;
		(*Calls)[Index]->TryGetObject(CallParams);
		const FString FunctionName = OptionalString(*CallParams, TEXT("functionName"));

		FString Description, Error;
		UObject* Target = ResolveRuntimeObject(*CallParams, World, Description, Error);
		if (!Target)
		{
			Results.Add(MCPError(Error));
			Result->SetBoolField(TEXT("success"), false);
			Result->SetStringField(TEXT("error"), FString::Printf(TEXT("Call %d failed: %s"), Index, *Error));
			Result->SetNumberField(TEXT("failedIndex"), Index);
			break;
		}

		auto CallResultObject = MCPSuccess();
		CallResultObject->SetStringField(TEXT("objectPath"), Description);
		CallResultObject->SetStringField(TEXT("objectClass"), Target->GetClass()->GetName());
		if (World)
		{
			CallResultObject->SetStringField(TEXT("world"), World->GetPathName());
			CallResultObject->SetStringField(TEXT("netMode"), DescribePIENetMode(World));
		}
		TSharedPtr<FJsonValue> CallResult = CallFunctionWithJsonArgs(Target, FunctionName, *CallParams, CallArgs[Index], CallResultObject);
		Results.Add(CallResult);

		const TSharedPtr<FJsonObject>* CallResultPtr = nullptr;
		bool bCallSucceeded = false;
		if (CallResult.IsValid() && CallResult->TryGetObject(CallResultPtr) && CallResultPtr && CallResultPtr->IsValid())
		{
			(*CallResultPtr)->TryGetBoolField(TEXT("success"), bCallSucceeded);
			// Each entry reports its own purity, so the sequence can say whether
			// any of it could have written rather than assuming all of it did.
			bool bCallChanged = false;
			if ((*CallResultPtr)->TryGetBoolField(TEXT("changed"), bCallChanged) && bCallChanged)
			{
				bAnyCallChanged = true;
			}
		}
		if (!bCallSucceeded)
		{
			FString CallError = TEXT("Unknown call failure");
			if (CallResultPtr && CallResultPtr->IsValid())
			{
				(*CallResultPtr)->TryGetStringField(TEXT("error"), CallError);
			}
			Result->SetBoolField(TEXT("success"), false);
			Result->SetStringField(TEXT("error"), FString::Printf(TEXT("Call %d failed: %s"), Index, *CallError));
			Result->SetNumberField(TEXT("failedIndex"), Index);
			break;
		}
	}

	Result->SetArrayField(TEXT("results"), Results);
	const int32 CompletedCalls = Results.Num() - (Result->GetBoolField(TEXT("success")) ? 0 : 1);
	Result->SetNumberField(TEXT("completedCalls"), CompletedCalls);
	Result->SetNumberField(TEXT("requestedCalls"), Calls->Num());
	// Answered from the entries rather than from the count: a sequence that
	// completed no call ran no game code at all, and one made entirely of pure
	// getters ran code that is declared to write nothing.
	Result->SetBoolField(TEXT("changed"), CompletedCalls > 0 && bAnyCallChanged);
	Result->SetBoolField(TEXT("changeDetected"), false);
	// Said once, here, rather than in each of up to 64 entries.
	Result->SetStringField(TEXT("idempotencyNote"),
		TEXT("Each entry carries its own `pure` flag. changed is true when at least one call that ran was not declared BlueprintPure or const; a sequence of pure getters wrote nothing."));
	// No rollback, and none is possible even in principle here: this is
	// sequencing rather than a transaction, so a failure part-way leaves the
	// earlier calls applied, and no inverse is known for any of them.
	// completedCalls says how far it got so a retry can resume.
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("UFUNCTION calls have no known inverse, and the calls that completed before a failure stay applied. Wrap the sequence in editor(begin_transaction) and roll back with editor(cancel_transaction) when the effects are transactional; otherwise resume from completedCalls rather than replaying from the start."));
	return MCPResult(Result);
}

// #739: read reflected properties off any UObject, same resolution rules as
// invoke_object_function. Reading a GameInstance's save-game variable had the
// same "no actor label" problem as calling a function on it.
TSharedPtr<FJsonValue> FEditorHandlers::GetObjectProperties(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before the target is resolved (#1057).
	// #1212: an entry with a dot or an index is a path into a struct or
	// subobject, read on its own; plain names filter the top-level properties.
	TArray<FString> Wanted;
	TArray<FString> WantedPaths;
	const TArray<TSharedPtr<FJsonValue>>* NameValues = nullptr;
	if (TryGetArrayParam(Params, TEXT("propertyNames"), NameValues) && NameValues)
	{
		for (const TSharedPtr<FJsonValue>& V : *NameValues)
		{
			FString N;
			if (!V.IsValid() || !V->TryGetString(N) || N.IsEmpty()) continue;
			if (N.Contains(TEXT(".")) || N.Contains(TEXT("["))) WantedPaths.Add(N);
			else Wanted.Add(N);
		}
	}
	// Bound the response. Exporting every reflected property of something like
	// a GameState with replicated arrays builds a payload big enough to drop
	// the bridge - the same failure asset(list) was just paginated for.
	const int32 MaxProperties = FMath::Clamp(OptionalInt(Params, TEXT("limit"), 200), 1, 5000);
	const int32 MaxValueChars = FMath::Clamp(OptionalInt(Params, TEXT("maxValueLength"), 2000), 64, 100000);

	UWorld* World = ResolveWorldFromParams(Params, TEXT("auto"));

	FString Description, Error;
	UObject* Target = ResolveRuntimeObject(Params, World, Description, Error);
	if (!Target) return MCPError(Error);

	TSharedPtr<FJsonObject> Props = MakeShared<FJsonObject>();
	// #820: export text cannot carry a struct-keyed TMap back into a setter, so
	// map-bearing properties are also reported structurally under `values`, in
	// the shape set_property accepts. Only those: everything else round-trips
	// as text and doubling the payload would cost more than it buys.
	TSharedPtr<FJsonObject> StructuredValues = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> OversizedValues;
	const int32 MaxStructuredPairs = 500;
	TArray<TSharedPtr<FJsonValue>> Missing;
	// Tracked per requested name rather than per emitted name: a request spelled
	// the way the Details panel spells it ("World Context Object") resolves to a
	// property whose reflected name is different, and comparing the two strings
	// afterwards would report the match as missing.
	TArray<bool> WantedMatched;
	WantedMatched.Init(false, Wanted.Num());
	int32 Count = 0;
	int32 Skipped = 0;
	int32 TruncatedValues = 0;
	TSharedPtr<FJsonObject> PathErrors = MakeShared<FJsonObject>();
	for (const FString& Path : WantedPaths)
	{
		FProperty* LeafProp = nullptr;
		void* LeafAddr = nullptr;
		UObject* LeafOwner = nullptr;
		FString PathError;
		if (!ResolveRuntimePropertyPath(Target, Path, LeafProp, LeafAddr, LeafOwner, PathError))
		{
			Missing.Add(MakeShared<FJsonValueString>(Path));
			PathErrors->SetStringField(Path, PathError);
			continue;
		}
		FString S;
		LeafProp->ExportTextItem_Direct(S, LeafAddr, nullptr, LeafOwner ? LeafOwner : Target, PPF_None);
		if (S.Len() > MaxValueChars)
		{
			S = S.Left(MaxValueChars) + FString::Printf(TEXT("... [truncated, %d chars]"), S.Len());
			++TruncatedValues;
		}
		Props->SetStringField(Path, S);
		StructuredValues->SetField(Path, FMCPJsonSerializer::SerializeValue(LeafAddr, LeafProp));
		++Count;
	}
	// Only path entries were asked for: the top-level walk would match nothing.
	const bool bWalkTopLevel = Wanted.Num() > 0 || WantedPaths.Num() == 0;
	for (TFieldIterator<FProperty> It(Target->GetClass(), EFieldIteratorFlags::IncludeSuper); bWalkTopLevel && It; ++It)
	{
		FProperty* P = *It;
		if (!P) continue;
		if (Wanted.Num() > 0)
		{
			int32 WantedIndex = INDEX_NONE;
			for (int32 i = 0; i < Wanted.Num(); ++i)
			{
				if (PropertyNameMatches(P, Wanted[i])) { WantedIndex = i; break; }
			}
			if (WantedIndex == INDEX_NONE) continue;
			// Marked before the cap check so a capped-but-real property is not
			// reported under missingProperties, which means "no such property".
			WantedMatched[WantedIndex] = true;
		}
		if (Count >= MaxProperties)
		{
			++Skipped;
			continue;
		}
		const void* PropValueAddr = P->ContainerPtrToValuePtr<void>(Target);
		FString S;
		P->ExportTextItem_Direct(S, PropValueAddr, nullptr, Target, PPF_None);
		if (S.Len() > MaxValueChars)
		{
			S = S.Left(MaxValueChars) + FString::Printf(TEXT("... [truncated, %d chars]"), S.Len());
			++TruncatedValues;
		}
		Props->SetStringField(P->GetName(), S);
		if (MCPPropertyText::ContainsMap(P))
		{
			// Bounded for the same reason the text form is truncated: a map with
			// thousands of pairs builds a payload big enough to drop the bridge.
			// Past the cap the property is named rather than serialized, so the
			// caller reads it on its own with get_property.
			const int32 Pairs = MCPPropertyText::CountMapPairs(P, PropValueAddr);
			if (Pairs <= MaxStructuredPairs)
			{
				StructuredValues->SetField(P->GetName(), FMCPJsonSerializer::SerializeValue(PropValueAddr, P));
			}
			else
			{
				OversizedValues.Add(MakeShared<FJsonValueString>(P->GetName()));
			}
		}
		++Count;
	}
	// Name a requested property that does not exist, so a typo is reported
	// rather than quietly returning an empty object.
	for (int32 i = 0; i < Wanted.Num(); ++i)
	{
		if (!WantedMatched[i])
		{
			Missing.Add(MakeShared<FJsonValueString>(Wanted[i]));
		}
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("objectPath"), Description);
	Result->SetStringField(TEXT("objectClass"), Target->GetClass()->GetName());
	Result->SetNumberField(TEXT("propertyCount"), Count);
	Result->SetNumberField(TEXT("skippedProperties"), Skipped);
	Result->SetNumberField(TEXT("truncatedValues"), TruncatedValues);
	Result->SetObjectField(TEXT("properties"), Props);
	if (StructuredValues->Values.Num() > 0)
	{
		Result->SetObjectField(TEXT("values"), StructuredValues);
	}
	if (OversizedValues.Num() > 0)
	{
		Result->SetArrayField(TEXT("valuesOmitted"), OversizedValues);
	}
	Result->SetArrayField(TEXT("missingProperties"), Missing);
	if (PathErrors->Values.Num() > 0)
	{
		Result->SetObjectField(TEXT("pathErrors"), PathErrors);
	}
	if (Skipped > 0)
	{
		Result->SetStringField(TEXT("note"), FString::Printf(
			TEXT("%d properties omitted past the %d limit. Pass propertyNames to target specific ones, or raise 'limit'."),
			Skipped, MaxProperties));
	}
	return MCPResult(Result);
}

// #756/#757/#761/#764: sample live skeletal bone and socket transforms. Every
// one of these reports had to drop to Python purely to read where a hand or
// foot actually was at runtime, which is the evidence an animation check is
// built on.
TSharedPtr<FJsonValue> FEditorHandlers::ReadBoneTransforms(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	UWorld* World = ResolveWorldFromParams(Params, TEXT("auto"));
	HasParam(Params, TEXT("actorLabel"));
	HasParam(Params, TEXT("actorPath"));
	const FString ComponentName = OptionalString(Params, TEXT("componentName"));
	// "world" (default) or "component" space. Component space is what an
	// animation assertion usually wants, since it is independent of where the
	// actor happens to be standing.
	const bool bComponentSpace = OptionalString(Params, TEXT("space"), TEXT("world")).ToLower() == TEXT("component");
	const FString RelativeTo = OptionalString(Params, TEXT("relativeTo"));
	TArray<FString> RequestedBones;
	const TArray<TSharedPtr<FJsonValue>>* BoneValues = nullptr;
	if (TryGetArrayParam(Params, TEXT("bones"), BoneValues) && BoneValues)
	{
		for (const TSharedPtr<FJsonValue>& V : *BoneValues)
		{
			FString N;
			if (V.IsValid() && V->TryGetString(N) && !N.IsEmpty()) RequestedBones.Add(N);
		}
	}
	const int32 Limit = FMath::Max(1, OptionalInt(Params, TEXT("limit"), 200));

	if (!World) return MCPError(TEXT("No world available"));

	// Reads actorPath and actorLabel, and refuses when neither was sent.
	FMCPActorSelector ActorSel;
	ActorSel.Match = EMCPActorMatch::LabelNameOrPath;
	ActorSel.WorldLabel = World->IsGameWorld() ? TEXT("PIE") : TEXT("editor");
	TSharedPtr<FJsonValue> ActorErr;
	AActor* Actor = MCPResolveActor(World, Params, ActorErr, ActorSel);
	if (!Actor) return ActorErr;
	const FString ActorLabel = Actor->GetActorLabel();

	USkeletalMeshComponent* Mesh = nullptr;
	TArray<FString> SkeletalComponents;
	for (UActorComponent* Comp : Actor->GetComponents())
	{
		USkeletalMeshComponent* SkelComp = Cast<USkeletalMeshComponent>(Comp);
		if (!SkelComp) continue;
		SkeletalComponents.Add(SkelComp->GetName());
		if (ComponentName.IsEmpty() || SkelComp->GetName().Equals(ComponentName, ESearchCase::IgnoreCase))
		{
			if (!Mesh) Mesh = SkelComp;
		}
	}
	if (!Mesh)
	{
		return MCPError(FString::Printf(
			TEXT("No matching SkeletalMeshComponent on '%s'. Available: [%s]"),
			*ActorLabel, *FString::Join(SkeletalComponents, TEXT(", "))));
	}

	// A component whose transforms have never been evaluated returns
	// FTransform::Identity for every bone, and reporting that as measurement
	// data is worse than failing - this handler exists to supply evidence.
	//
	// GetNumComponentSpaceTransforms alone is NOT a validity test:
	// AllocateTransformData fills the array with identity on register, so an
	// unevaluated component sails past a count check. The engine's own flag
	// (bHasValidBoneTransform / AreBoneTransformsValid) is protected and not
	// reflected, so detect the pathological signature directly: a multi-bone
	// skeleton whose component-space transforms are ALL exactly identity has
	// not been posed. A posed mesh exits on the first non-identity bone.
	// A leader-pose follower deliberately has an EMPTY component-space array
	// (AllocateTransformData skips it when a leader is set) yet resolves
	// transforms correctly through the leader, which is what GetSocketTransform
	// below actually uses. Only validate components that own their pose.
	const bool bFollowsLeader = Mesh->LeaderPoseComponent.IsValid();
	if (!Mesh->GetSkinnedAsset())
	{
		return MCPError(FString::Printf(
			TEXT("SkeletalMeshComponent '%s' on '%s' has no skinned asset."),
			*Mesh->GetName(), *ActorLabel));
	}
	if (!bFollowsLeader && Mesh->GetNumComponentSpaceTransforms() == 0)
	{
		return MCPError(FString::Printf(
			TEXT("SkeletalMeshComponent '%s' on '%s' has no bone transform data (not registered)."),
			*Mesh->GetName(), *ActorLabel));
	}
	{
		// A follower's own array is empty by design; the pose it resolves comes
		// from the leader, so that is what has to have been evaluated.
		const USkinnedMeshComponent* PoseSource =
			bFollowsLeader ? Mesh->LeaderPoseComponent.Get() : static_cast<const USkinnedMeshComponent*>(Mesh);
		const TArray<FTransform>& Spaces = PoseSource->GetComponentSpaceTransforms();
		if (Spaces.Num() == 0)
		{
			// The zero-transform guard above is skipped for followers, so this
			// is the only thing standing between an unregistered LEADER and a
			// full set of identity transforms reported as measurements.
			return MCPError(FString::Printf(
				TEXT("SkeletalMeshComponent '%s' on '%s' has no bone transform data%s (not registered)."),
				*Mesh->GetName(), *ActorLabel,
				bFollowsLeader ? TEXT(" on its leader pose component") : TEXT("")));
		}
		// A single-bone skeleton is legitimately identity; more than one is not.
		bool bAnyPosed = Spaces.Num() == 1;
		const int32 Probe = FMath::Min(Spaces.Num(), 32);
		for (int32 i = 0; i < Probe && !bAnyPosed; ++i)
		{
			if (!Spaces[i].Equals(FTransform::Identity, UE_KINDA_SMALL_NUMBER)) bAnyPosed = true;
		}
		if (!bAnyPosed)
		{
			return MCPError(FString::Printf(
				TEXT("SkeletalMeshComponent '%s' on '%s' has not evaluated its bone transforms yet - every bone reads as identity, which would be reported as real measurement data. Is PIE running, and has the mesh ticked?%s"),
				*Mesh->GetName(), *ActorLabel,
				bFollowsLeader ? TEXT(" (the pose comes from its leader pose component, which is the one that has not evaluated)") : TEXT("")));
		}
	}

	// GetSocketTransform(RTS_Component) composes socket-local onto the bone's
	// WORLD transform and only then divides the component transform back out.
	// Rotation and componentwise scaling do not commute, so a non-uniform
	// component scale rotates into the socket offset and does not cancel: the
	// socket lands in the wrong place by exactly that shear. Composing
	// socket-local onto the bone's component-space transform skips world space
	// entirely, so the measurement is free of it.
	auto ResolveComponentTransform = [Mesh](FName Name, FTransform& OutTransform, bool& bOutIsSocket)
	{
		FTransform SocketLocalTransform;
		int32 SocketBoneIndex = INDEX_NONE;
		if (Mesh->GetSocketInfoByName(Name, SocketLocalTransform, SocketBoneIndex))
		{
			bOutIsSocket = true;
			OutTransform = SocketBoneIndex == INDEX_NONE
				? FTransform::Identity
				: SocketLocalTransform * Mesh->GetBoneTransform(SocketBoneIndex, FTransform::Identity);
			return true;
		}

		const int32 BoneIndex = Mesh->GetBoneIndex(Name);
		if (BoneIndex == INDEX_NONE) return false;
		bOutIsSocket = false;
		OutTransform = Mesh->GetBoneTransform(BoneIndex, FTransform::Identity);
		return true;
	};

	const bool bRelative = !RelativeTo.IsEmpty();
	FTransform RelativeToComponent = FTransform::Identity;
	if (bRelative)
	{
		const FName RelativeToName(*RelativeTo);
		bool bRelativeToIsSocket = false;
		if (!ResolveComponentTransform(RelativeToName, RelativeToComponent, bRelativeToIsSocket))
		{
			return MCPError(FString::Printf(
				TEXT("Relative bone or socket not found on SkeletalMeshComponent '%s': %s"),
				*Mesh->GetName(), *RelativeTo));
		}
	}

	TArray<TSharedPtr<FJsonValue>> Samples;
	TArray<TSharedPtr<FJsonValue>> Unknown;

	// ComponentTransform is the caller-resolved component-space transform for
	// Name; it is only read for the component-space and relative outputs.
	auto AddSample = [&](const FString& Name, bool bIsSocket, const FTransform& ComponentTransform)
	{
		FTransform OutputTransform;
		if (bRelative)
		{
			// Both sides are evaluated component-space transforms, so the delta
			// never round-trips through the component's world transform.
			OutputTransform = ComponentTransform.GetRelativeTransform(RelativeToComponent);
		}
		else if (bComponentSpace)
		{
			OutputTransform = ComponentTransform;
		}
		else
		{
			// World space is where the engine itself puts anything attached to
			// this socket, so report exactly what GetSocketTransform resolves.
			// It covers sockets first, then bones, in one call.
			OutputTransform = Mesh->GetSocketTransform(FName(*Name), RTS_World);
		}
		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("name"), Name);
		Entry->SetBoolField(TEXT("isSocket"), bIsSocket);
		Entry->SetObjectField(TEXT("transform"), MCPTransformToJsonObject(OutputTransform));
		Samples.Add(MakeShared<FJsonValueObject>(Entry));
	};

	if (RequestedBones.Num() > 0)
	{
		for (const FString& Name : RequestedBones)
		{
			const FName AsName(*Name);
			FTransform ComponentTransform;
			bool bIsSocket = false;
			if (!ResolveComponentTransform(AsName, ComponentTransform, bIsSocket))
			{
				Unknown.Add(MakeShared<FJsonValueString>(Name));
				continue;
			}
			// A socket wins the lookup even when a bone shares its name, so
			// report isSocket by what actually resolved, not by exclusion.
			AddSample(Name, bIsSocket, ComponentTransform);
		}
	}
	else
	{
		// No explicit list: report every bone, capped by limit so a full
		// skeleton on a dense rig cannot blow up the response.
		const int32 NumBones = Mesh->GetNumBones();
		const bool bNeedComponentTransform = bRelative || bComponentSpace;
		for (int32 i = 0; i < NumBones && Samples.Num() < Limit; ++i)
		{
			// Index straight off the bone here: these names came from the bone
			// array, so there is nothing to resolve and no socket to shadow them.
			const FTransform BoneComponentTransform = bNeedComponentTransform
				? Mesh->GetBoneTransform(i, FTransform::Identity)
				: FTransform::Identity;
			AddSample(Mesh->GetBoneName(i).ToString(), false, BoneComponentTransform);
		}
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("actorLabel"), ActorLabel);
	Result->SetStringField(TEXT("actorPath"), Actor->GetPathName());
	Result->SetStringField(TEXT("component"), Mesh->GetName());
	Result->SetStringField(TEXT("space"), bRelative ? TEXT("relative") : (bComponentSpace ? TEXT("component") : TEXT("world")));
	if (bRelative) Result->SetStringField(TEXT("relativeTo"), RelativeTo);
	Result->SetStringField(TEXT("world"), World->GetPathName());
	Result->SetNumberField(TEXT("boneCount"), Mesh->GetNumBones());
	Result->SetArrayField(TEXT("samples"), Samples);
	Result->SetArrayField(TEXT("unknownNames"), Unknown);
	if (UAnimInstance* Anim = Mesh->GetAnimInstance())
	{
		Result->SetStringField(TEXT("animInstanceClass"), Anim->GetClass()->GetName());
		Result->SetStringField(TEXT("animInstancePath"), Anim->GetPathName());
	}
	return MCPResult(Result);
}

// #770/#777: move a live actor in PIE and have it stay moved. Plain
// SetActorLocation on a Character is immediately undone by CharacterMovement,
// so the reports had to stop movement, teleport, and stop movement again by
// hand in Python.
TSharedPtr<FJsonValue> FEditorHandlers::TeleportRuntimeActor(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	UWorld* World = ResolveWorldFromParams(Params, TEXT("pie"));
	HasParam(Params, TEXT("actorLabel"));
	HasParam(Params, TEXT("actorPath"));
	const bool bHasLocation = HasParam(Params, TEXT("location"));
	const FVector RequestedLocation = bHasLocation ? OptionalVec3(Params, TEXT("location")) : FVector::ZeroVector;
	const bool bHasRotation = HasParam(Params, TEXT("rotation"));
	const FRotator RequestedRotation = bHasRotation ? OptionalRotator(Params, TEXT("rotation")) : FRotator::ZeroRotator;
	const bool bStopMovement = OptionalBool(Params, TEXT("stopMovement"), true);
	const bool bSweep = OptionalBool(Params, TEXT("sweep"), false);

	if (!World) return MCPError(TEXT("PIE is not running - teleport_runtime_actor targets a live world"));

	// Reads actorPath and actorLabel, and refuses when neither was sent.
	FMCPActorSelector ActorSel;
	ActorSel.Match = EMCPActorMatch::LabelNameOrPath;
	ActorSel.WorldLabel = World->IsGameWorld() ? TEXT("PIE") : TEXT("editor");
	TSharedPtr<FJsonValue> ActorErr;
	AActor* Actor = MCPResolveActor(World, Params, ActorErr, ActorSel);
	if (!Actor) return ActorErr;
	const FString ActorLabel = Actor->GetActorLabel();

	const FVector StartLocation = Actor->GetActorLocation();
	// Captured alongside the location because the read below is consumed as the
	// requested rotation when the caller omits one, and an inverse call needs
	// the value the actor actually had before the move.
	const FRotator StartRotation = Actor->GetActorRotation();
	const FVector Location = bHasLocation ? RequestedLocation : StartLocation;
	const FRotator Rotation = bHasRotation ? RequestedRotation : Actor->GetActorRotation();

	// Stop the movement component first, otherwise the pending velocity is
	// re-applied on the next tick and the actor slides straight back.
	UPawnMovementComponent* Movement = nullptr;
	if (APawn* Pawn = Cast<APawn>(Actor))
	{
		Movement = Pawn->GetMovementComponent();
	}
	if (bStopMovement && Movement)
	{
		Movement->StopMovementImmediately();
	}

	// sweep moves the root along the way and stops at the first blocking hit, dispatched like any swept
	// move (#1449). TeleportTo only checks the destination, and its fallback passed through walls.
	FHitResult SweepHit;
	bool bMoved = false;
	if (bSweep)
	{
		bMoved = Actor->SetActorLocationAndRotation(Location, Rotation, /*bSweep=*/true, &SweepHit, ETeleportType::None);
	}
	else
	{
		bMoved = Actor->TeleportTo(Location, Rotation, /*bIsATest=*/false, /*bNoCheck=*/true);
		if (!bMoved)
		{
			bMoved = Actor->SetActorLocationAndRotation(Location, Rotation, /*bSweep=*/false);
		}
	}

	// Stop again after the move: a character that was mid-fall regains velocity
	// during the teleport itself.
	if (bStopMovement && Movement)
	{
		Movement->StopMovementImmediately();
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("actorLabel"), ActorLabel);
	Result->SetStringField(TEXT("actorPath"), Actor->GetPathName());
	Result->SetStringField(TEXT("world"), World->GetPathName());
	Result->SetStringField(TEXT("netMode"), DescribePIENetMode(World));
	Result->SetBoolField(TEXT("teleported"), bMoved);
	Result->SetBoolField(TEXT("movementStopped"), bStopMovement && Movement != nullptr);
	if (bSweep)
	{
		Result->SetBoolField(TEXT("blocked"), SweepHit.bBlockingHit);
		if (SweepHit.bBlockingHit)
		{
			TSharedPtr<FJsonObject> Hit = MakeShared<FJsonObject>();
			if (AActor* HitActor = SweepHit.GetActor())
			{
				Hit->SetStringField(TEXT("actorLabel"), HitActor->GetActorLabel());
				Hit->SetStringField(TEXT("actorPath"), HitActor->GetPathName());
			}
			if (UPrimitiveComponent* HitComponent = SweepHit.GetComponent())
			{
				Hit->SetStringField(TEXT("component"), HitComponent->GetName());
			}
			Hit->SetObjectField(TEXT("impactPoint"), MCPVec3ToJsonObject(SweepHit.ImpactPoint));
			Hit->SetObjectField(TEXT("impactNormal"), MCPVec3ToJsonObject(SweepHit.ImpactNormal));
			Hit->SetNumberField(TEXT("time"), SweepHit.Time);
			Result->SetObjectField(TEXT("hit"), Hit);
		}
	}
	Result->SetObjectField(TEXT("requestedLocation"), MCPVec3ToJsonObject(Location));
	// Read the transform back rather than reporting what was asked for.
	Result->SetObjectField(TEXT("actualLocation"), MCPVec3ToJsonObject(Actor->GetActorLocation()));
	Result->SetObjectField(TEXT("actualRotation"), MCPRotatorToJsonObject(Actor->GetActorRotation()));
	if (!Movement)
	{
		Result->SetStringField(TEXT("note"),
			TEXT("Actor has no movement component; nothing would have fought the move."));
	}
	Result->SetObjectField(TEXT("previousLocation"), MCPVec3ToJsonObject(StartLocation));
	Result->SetObjectField(TEXT("previousRotation"), MCPRotatorToJsonObject(StartRotation));
	// Compared against the transform read back, not against what was requested:
	// a blocked sweep or a clamped placement can leave the actor where it was.
	const bool bChanged = !Actor->GetActorLocation().Equals(StartLocation)
		|| !Actor->GetActorRotation().Equals(StartRotation);
	Result->SetBoolField(TEXT("changed"), bChanged);

	// Self-inverse: the same handler teleporting back to the transform this
	// call moved the actor off. Addressed by path so the undo cannot land on a
	// namesake. sweep is deliberately NOT carried: the rollback has to reach the
	// place the actor provably occupied a moment ago, and replaying a swept move
	// could stop it short against something that has since moved into the path,
	// leaving the actor somewhere neither the caller nor the flow chose.
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("actorPath"), Actor->GetPathName());
	Payload->SetObjectField(TEXT("location"), MCPVec3ToJsonObject(StartLocation));
	Payload->SetObjectField(TEXT("rotation"), MCPRotatorToJsonObject(StartRotation));
	Payload->SetBoolField(TEXT("stopMovement"), bStopMovement);
	if (HasParam(Params, TEXT("world"))) Payload->SetStringField(TEXT("world"), OptionalString(Params, TEXT("world")));
	if (HasParam(Params, TEXT("pieInstance"))) Payload->SetNumberField(TEXT("pieInstance"), OptionalInt(Params, TEXT("pieInstance"), 0));
	MCPSetRollback(Result, TEXT("teleport_runtime_actor"), Payload);
	const bool bVelocityDiscarded = bStopMovement && Movement != nullptr;
	Result->SetBoolField(TEXT("rollbackLossy"), bVelocityDiscarded || bSweep);
	FString RollbackNote = TEXT("Restores the transform only.");
	if (bVelocityDiscarded)
	{
		RollbackNote += TEXT(" StopMovementImmediately zeroed the movement component's velocity and pending forces, and those are not captured or restored, so a character that was mid-fall comes back standing still.");
	}
	if (bSweep)
	{
		RollbackNote += TEXT(" This call swept to its destination and the rollback does not sweep back: it places the actor at the recorded transform outright, so a body that moved into the return path is passed through rather than blocking the restore.");
	}
	RollbackNote += TEXT(" The rollback needs the same PIE session to still be running: once play ends the actor it names no longer exists.");
	Result->SetStringField(TEXT("rollbackNote"), RollbackNote);
	return MCPResult(Result);
}


// #757: set a live character's movement mode and velocity directly.
//
// The generic paths do exist - invoke_function with component=CharMoveComp can
// reach SetMovementMode, and set_component_property can write Velocity - but
// both require the caller to already know the component's name, the enum's
// numeric value, and that MOVE_Custom needs a second argument. That is exactly
// the knowledge the original report had to reconstruct in Python, and getting
// the enum wrong fails silently: the character simply keeps its old mode.
//
// Params:
//   actorLabel (the character), mode? ("walking"|"falling"|"flying"|"swimming"|
//   "none"|"custom"), customMode? (0-255, only with mode=custom),
//   velocity? {x,y,z}, world? (default pie), pieInstance?
TSharedPtr<FJsonValue> FEditorHandlers::SetMovementMode(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	UWorld* World = ResolveWorldFromParams(Params, TEXT("pie"));
	HasParam(Params, TEXT("actorLabel"));
	HasParam(Params, TEXT("actorPath"));
	const FString ModeStr = OptionalString(Params, TEXT("mode"));
	const bool bHasCustomMode = HasParam(Params, TEXT("customMode"));
	const int32 CustomMode = OptionalInt(Params, TEXT("customMode"), 0);
	const bool bHasVelocity = HasParam(Params, TEXT("velocity"));
	const FVector RequestedVelocity = bHasVelocity ? OptionalVec3(Params, TEXT("velocity")) : FVector::ZeroVector;

	if (!World) return MCPError(TEXT("PIE is not running - set_movement_mode targets a live world"));

	// Reads actorPath and actorLabel, and refuses when neither was sent.
	FMCPActorSelector ActorSel;
	ActorSel.Match = EMCPActorMatch::LabelNameOrPath;
	ActorSel.WorldLabel = World->IsGameWorld() ? TEXT("PIE") : TEXT("editor");
	TSharedPtr<FJsonValue> ActorErr;
	AActor* Actor = MCPResolveActor(World, Params, ActorErr, ActorSel);
	if (!Actor) return ActorErr;
	const FString ActorLabel = Actor->GetActorLabel();

	UCharacterMovementComponent* Movement = Actor->FindComponentByClass<UCharacterMovementComponent>();
	if (!Movement)
	{
		return MCPError(FString::Printf(
			TEXT("'%s' has no CharacterMovementComponent. Movement modes are a character concept; for other pawns write the movement component's properties with level(set_component_property, world='pie')."),
			*ActorLabel));
	}

	const EMovementMode PrevModeEnum = Movement->MovementMode;
	const FString PrevMode = UEnum::GetValueAsString(Movement->MovementMode);
	const uint8 PrevCustom = Movement->CustomMovementMode;
	const FVector PrevVelocity = Movement->Velocity;

	bool bModeChanged = false;
	EMovementMode RequestedMode = MOVE_None;
	if (!ModeStr.IsEmpty())
	{
		// Named modes only. Accepting a raw number here would let a caller set a
		// value outside the enum, which reads as success and then behaves as None.
		EMovementMode Mode = MOVE_None;
		const FString Lower = ModeStr.ToLower();
		if      (Lower == TEXT("none"))     Mode = MOVE_None;
		else if (Lower == TEXT("walking"))  Mode = MOVE_Walking;
		else if (Lower == TEXT("navwalking")) Mode = MOVE_NavWalking;
		else if (Lower == TEXT("falling"))  Mode = MOVE_Falling;
		else if (Lower == TEXT("swimming")) Mode = MOVE_Swimming;
		else if (Lower == TEXT("flying"))   Mode = MOVE_Flying;
		else if (Lower == TEXT("custom"))   Mode = MOVE_Custom;
		else
		{
			return MCPError(FString::Printf(
				TEXT("Unknown movement mode '%s'. Expected one of: none, walking, navwalking, falling, swimming, flying, custom."),
				*ModeStr));
		}

		if (Mode != MOVE_Custom && bHasCustomMode)
		{
			return MCPError(TEXT("customMode only applies with mode='custom'; passing it with another mode would be silently ignored."));
		}
		if (CustomMode < 0 || CustomMode > 255)
		{
			return MCPError(TEXT("customMode must be 0-255 (it is a uint8 on CharacterMovementComponent)."));
		}

		Movement->SetMovementMode(Mode, static_cast<uint8>(CustomMode));
		RequestedMode = Mode;
		bModeChanged = true;
	}

	bool bVelocityChanged = false;
	FString Result_VelocityNote;
	if (bHasVelocity)
	{
		// Write through the component, not the actor: the actor has no velocity
		// of its own and CharacterMovement is what integrates this next tick.
		Movement->Velocity = RequestedVelocity;
		bVelocityChanged = true;
		if (Actor->GetLocalRole() != ROLE_Authority)
		{
			// On a simulated proxy or a corrected autonomous client the next
			// replicated move overwrites this, and the response would otherwise
			// report a value that is already gone.
			Result_VelocityNote = TEXT("This actor is not the authority, so the next replicated move will overwrite the velocity written here. Drive it on the server (or use a listen-server PIE instance) for a value that persists.");
		}
	}

	if (!bModeChanged && !bVelocityChanged)
	{
		return MCPError(TEXT("Nothing to do: pass 'mode' and/or 'velocity'."));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("actorLabel"), ActorLabel);
	Result->SetStringField(TEXT("actorPath"), Actor->GetPathName());
	Result->SetStringField(TEXT("component"), Movement->GetName());
	Result->SetStringField(TEXT("world"), World->GetPathName());
	Result->SetStringField(TEXT("netMode"), DescribePIENetMode(World));
	Result->SetStringField(TEXT("previousMode"), PrevMode);
	Result->SetNumberField(TEXT("previousCustomMode"), PrevCustom);
	Result->SetObjectField(TEXT("previousVelocity"), MCPVec3ToJsonObject(PrevVelocity));
	// Read back rather than echoing the request. SetMovementMode substitutes
	// MOVE_NavWalking with MOVE_Walking when there is no nav data; that is the
	// only substitution it makes, so this catches that one case honestly
	// instead of implying a broader validation the engine does not do.
	Result->SetStringField(TEXT("mode"), UEnum::GetValueAsString(Movement->MovementMode));
	Result->SetNumberField(TEXT("customMode"), Movement->CustomMovementMode);
	Result->SetObjectField(TEXT("velocity"), MCPVec3ToJsonObject(Movement->Velocity));
	if (!Result_VelocityNote.IsEmpty()) Result->SetStringField(TEXT("velocityNote"), Result_VelocityNote);
	if (bModeChanged && Movement->MovementMode != RequestedMode)
	{
		Result->SetStringField(TEXT("note"), TEXT("The component substituted a different mode (SetMovementMode falls back from NavWalking to Walking when the world has no navigation data)."));
	}
	// The mode is accepted now but the physics update decides whether it holds:
	// PhysSwimming drops back to Falling outside a water volume on the next
	// tick, and nothing rejects it here. Say so rather than let a same-frame
	// read-back read as confirmation that it stuck.
	if (bModeChanged)
	{
		Result->SetStringField(TEXT("modeNote"),
			TEXT("This is the mode as of this call. CharacterMovement re-evaluates on the next tick and can leave it (e.g. Swimming outside a water volume falls back to Falling) - sample it again after a tick to confirm it held."));
	}
	// Read back rather than trusting the request: SetMovementMode substitutes,
	// and a write of the value already in place is a genuine no-op.
	const bool bChanged = Movement->MovementMode != PrevModeEnum
		|| Movement->CustomMovementMode != PrevCustom
		|| !Movement->Velocity.Equals(PrevVelocity);
	Result->SetBoolField(TEXT("changed"), bChanged);

	// Self-inverse: the same handler with the mode and velocity this call
	// replaced. Only the named modes this handler parses can be spelled back,
	// so an enum value outside that set gets no rollback rather than one that
	// would be refused when replayed.
	const TCHAR* PrevModeToken = nullptr;
	switch (PrevModeEnum)
	{
	case MOVE_None:       PrevModeToken = TEXT("none"); break;
	case MOVE_Walking:    PrevModeToken = TEXT("walking"); break;
	case MOVE_NavWalking: PrevModeToken = TEXT("navwalking"); break;
	case MOVE_Falling:    PrevModeToken = TEXT("falling"); break;
	case MOVE_Swimming:   PrevModeToken = TEXT("swimming"); break;
	case MOVE_Flying:     PrevModeToken = TEXT("flying"); break;
	case MOVE_Custom:     PrevModeToken = TEXT("custom"); break;
	default:              PrevModeToken = nullptr; break;
	}
	if (PrevModeToken)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("actorPath"), Actor->GetPathName());
		Payload->SetStringField(TEXT("mode"), PrevModeToken);
		// customMode is refused with any other mode, so it is sent only for the
		// one mode that accepts it.
		if (PrevModeEnum == MOVE_Custom) Payload->SetNumberField(TEXT("customMode"), PrevCustom);
		Payload->SetObjectField(TEXT("velocity"), MCPVec3ToJsonObject(PrevVelocity));
		if (HasParam(Params, TEXT("world"))) Payload->SetStringField(TEXT("world"), OptionalString(Params, TEXT("world")));
		if (HasParam(Params, TEXT("pieInstance"))) Payload->SetNumberField(TEXT("pieInstance"), OptionalInt(Params, TEXT("pieInstance"), 0));
		MCPSetRollback(Result, TEXT("set_movement_mode"), Payload);
		// NavWalking is the one mode the component can refuse and replace on the
		// way back in, exactly as it can on the way in.
		const bool bLossy = PrevModeEnum == MOVE_NavWalking;
		Result->SetBoolField(TEXT("rollbackLossy"), bLossy);
		Result->SetStringField(TEXT("rollbackNote"), bLossy
			? TEXT("The previous mode was NavWalking, which CharacterMovement substitutes with Walking when the world has no navigation data, so the replay can land on a different mode than the one recorded. The rollback also needs the same PIE session: once play ends the actor it names no longer exists.")
			: TEXT("Restores the movement mode and the velocity this call replaced. The rollback needs the same PIE session to still be running, and a live character keeps moving under its own physics and input afterwards."));
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("The component was in %s before this call, which is not one of the named modes this handler accepts, so replaying it would be refused. No rollback is offered."),
			*PrevMode));
	}
	return MCPResult(Result);
}

namespace
{
	// The world a live object plays in (#1543). Most runtime objects sit under a
	// UWorld, but UMG widgets are outered to the GameInstance, and a LocalPlayer
	// and its subsystems hang off the engine, so a typed-outer UWorld misses
	// them. The first world, GameInstance or LocalPlayer up the outer chain
	// decides; a GameInstance answers with the world it is playing.
	UWorld* FindPlayingWorld(UObject* Obj)
	{
		for (UObject* It = Obj; It; It = It->GetOuter())
		{
			if (UWorld* World = Cast<UWorld>(It)) return World;
			if (UGameInstance* GameInstance = Cast<UGameInstance>(It)) return GameInstance->GetWorld();
			if (ULocalPlayer* LocalPlayer = Cast<ULocalPlayer>(It))
			{
				UGameInstance* GameInstance = LocalPlayer->GetGameInstance();
				return GameInstance ? GameInstance->GetWorld() : nullptr;
			}
		}
		return nullptr;
	}

	TSharedPtr<FJsonObject> DescribeLiveObject(UObject* Obj)
	{
		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("objectPath"), Obj->GetPathName());
		Entry->SetStringField(TEXT("name"), Obj->GetName());
		Entry->SetStringField(TEXT("class"), Obj->GetClass()->GetName());
		Entry->SetStringField(TEXT("classPath"), Obj->GetClass()->GetPathName());
		Entry->SetStringField(TEXT("outerPath"), Obj->GetOuter() ? Obj->GetOuter()->GetPathName() : FString());
		Entry->SetBoolField(TEXT("isDefaultObject"), Obj->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject));
		if (UWorld* OwningWorld = FindPlayingWorld(Obj))
		{
			Entry->SetStringField(TEXT("world"), OwningWorld->GetPathName());
			Entry->SetStringField(TEXT("worldType"), MCPDescribeWorldType(OwningWorld));
		}
		if (AActor* Actor = Cast<AActor>(Obj))
		{
			Entry->SetStringField(TEXT("actorLabel"), Actor->GetActorLabel());
		}
		return Entry;
	}
}

// #802: find a live UObject and report the path that addresses it.
// invoke_object_function and get_object_properties both accept an objectPath,
// but nothing produced one. An instance that only exists at runtime (an editor
// utility widget just spawned, a UMG widget, a component subobject) has a path
// no caller can guess, so every session that needed one called
// unreal.find_object from Python to get it.
TSharedPtr<FJsonValue> FEditorHandlers::FindLiveObjects(const TSharedPtr<FJsonObject>& Params)
{
	// The search half reads these only on its own path (#1057).
	MCPReadParamsAhead(Params, { TEXT("world"), TEXT("pieInstance"), TEXT("cursor"), TEXT("limit") });
	const FString ObjectPath = OptionalString(Params, TEXT("objectPath"));
	const FString ClassSpec = OptionalString(Params, TEXT("className"));
	const FString NameContains = OptionalString(Params, TEXT("nameContains"));
	const FString OuterPath = OptionalString(Params, TEXT("outerPath"));
	const bool bIncludeDefaults = OptionalBool(Params, TEXT("includeDefaults"), false);
	const bool bExactClass = OptionalBool(Params, TEXT("exactClass"), false);

	// An exact path is a lookup, not a search: report whether it resolves
	// rather than failing the call, because "is this instance still there" is
	// half of what the path is asked about.
	if (!ObjectPath.IsEmpty())
	{
		// FindObject first: in PIE the live instance already exists, and loading
		// would resolve the editor-world asset of the same name instead.
		UObject* Found = FindObject<UObject>(nullptr, *ObjectPath);
		if (!Found) Found = LoadObject<UObject>(nullptr, *ObjectPath);

		auto Result = MCPSuccess();
		Result->SetStringField(TEXT("objectPath"), ObjectPath);
		Result->SetBoolField(TEXT("found"), Found != nullptr);
		if (!Found)
		{
			Result->SetStringField(TEXT("note"), TEXT("No object at that path. Search for it with className and/or nameContains instead."));
			return MCPResult(Result);
		}
		// A pending-kill object still answers to its path, and calling into it
		// is the crash the caller is walking towards. Report it here.
		Result->SetBoolField(TEXT("isValid"), IsValid(Found));
		Result->SetObjectField(TEXT("object"), DescribeLiveObject(Found));
		return MCPResult(Result);
	}

	if (ClassSpec.IsEmpty() && NameContains.IsEmpty())
	{
		return MCPError(TEXT("Provide 'objectPath' to resolve one object, or 'className' and/or 'nameContains' to search."));
	}

	UClass* FilterClass = nullptr;
	if (!ClassSpec.IsEmpty())
	{
		FilterClass = MCPResolveClass(ClassSpec);
		if (!FilterClass) return MCPClassNotFoundError(ClassSpec);
	}

	// world defaults to every world. A scope is a filter here, and defaulting it
	// would hide the editor-world instance an agent is looking for whenever PIE
	// happens to be running.
	const FString WorldScope = OptionalString(Params, TEXT("world"), TEXT("any"));
	UWorld* ScopeWorld = nullptr;
	const bool bScopeToWorld = !WorldScope.Equals(TEXT("any"), ESearchCase::IgnoreCase);
	if (bScopeToWorld)
	{
		ScopeWorld = ResolveWorldFromParams(Params, TEXT("editor"));
		if (!ScopeWorld)
		{
			return MCPError(FString::Printf(TEXT("No world for scope '%s'. Use world=any to search every world."), *WorldScope));
		}
	}

	// T3: paged. This used to collect `limit` matches and set `truncated`,
	// which told a caller there were more without giving it any way to read
	// them. Read the whole match set and page it instead. The request is read
	// here rather than at the top of the handler because the objectPath branch
	// above is a single-object lookup, not a collection.
	MCPPagination::FPageRequest Page;
	if (auto Err = MCPPagination::ReadPageRequest(
			Params,
			FString::Printf(
				TEXT("find_object|className=%s|nameContains=%s|outerPath=%s|world=%s|includeDefaults=%d|exactClass=%d"),
				*ClassSpec, *NameContains, *OuterPath, *WorldScope,
				bIncludeDefaults ? 1 : 0, bExactClass ? 1 : 0),
			/*DefaultLimit*/ 50, /*MaxLimit*/ 1000, Page))
	{
		return Err;
	}

	TArray<MCPPagination::FPageRow> Rows;
	auto Consider = [&](UObject* Obj)
	{
		if (!IsValid(Obj)) return;
		if (!bIncludeDefaults && Obj->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject)) return;
		if (!NameContains.IsEmpty() && !Obj->GetName().Contains(NameContains)) return;
		if (!OuterPath.IsEmpty())
		{
			bool bUnderOuter = false;
			for (UObject* Outer = Obj->GetOuter(); Outer; Outer = Outer->GetOuter())
			{
				if (Outer->GetPathName() == OuterPath) { bUnderOuter = true; break; }
			}
			if (!bUnderOuter) return;
		}
		if (bScopeToWorld && FindPlayingWorld(Obj) != ScopeWorld) return;

		// The object's full path is the page anchor: it is the one string that
		// names this instance across two separate enumerations, and it is what
		// the caller passes back as objectPath to inspect the row further.
		Rows.Add({ Obj->GetPathName(), MakeShared<FJsonValueObject>(DescribeLiveObject(Obj)) });
	};

	if (FilterClass)
	{
		// Hash lookup rather than a full object scan: a loaded editor holds
		// millions of live UObjects and a class filter is the common case.
		TArray<UObject*> Candidates;
		GetObjectsOfClass(FilterClass, Candidates, !bExactClass,
			bIncludeDefaults ? RF_NoFlags : RF_ClassDefaultObject);
		for (UObject* Obj : Candidates) Consider(Obj);
	}
	else
	{
		for (TObjectIterator<UObject> It; It; ++It) Consider(*It);
	}

	// GetObjectsOfClass and TObjectIterator both walk the object hash, whose
	// order is not a contract and moves as objects are created and destroyed,
	// so the rows are sorted by path before paging. A cursor over an unordered
	// enumeration is not resumable.
	Rows.Sort([](const MCPPagination::FPageRow& A, const MCPPagination::FPageRow& B)
		{ return A.Id < B.Id; });

	const int32 TotalMatches = Rows.Num();
	auto Result = MCPSuccess();
	Result->SetNumberField(TEXT("totalMatches"), TotalMatches);
	MCPPagination::EmitPage(Page, Rows, TEXT("matches"), Result);
	if (FilterClass)
	{
		Result->SetStringField(TEXT("resolvedClass"), FilterClass->GetPathName());
	}
	if (ScopeWorld)
	{
		Result->SetStringField(TEXT("world"), ScopeWorld->GetPathName());
	}
	if (TotalMatches == 0)
	{
		Result->SetStringField(TEXT("note"), TEXT("Nothing matched. A Blueprint class only exists once its asset is loaded, and an instance only exists once something spawns it. Pass includeDefaults=true to include class default objects."));
	}
	return MCPResult(Result);
}


// #802: write a reflected property on a live UObject instance, with the same
// targeting as invoke_object_function. editor(set_property) is the asset path:
// it marks the package dirty and saves it, which is wrong for a PIE actor or a
// spawned widget, so setting a variable on a live instance to reproduce or
// unblock a bug went through Python.
TSharedPtr<FJsonValue> FEditorHandlers::SetObjectProperty(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	FString PropertyName;
	TSharedPtr<FJsonValue> PropertyErr = RequireString(Params, TEXT("propertyName"), PropertyName);
	TSharedPtr<FJsonValue> NewValue = TryGetParam(Params, TEXT("value"));
	const bool bPostEditChange = OptionalBool(Params, TEXT("postEditChange"), false);

	if (PropertyErr) return PropertyErr;
	if (!NewValue.IsValid()) return MCPError(TEXT("Missing 'value' parameter"));

	UWorld* World = ResolveWorldFromParams(Params, TEXT("auto"));

	FString Description, Error;
	UObject* Target = ResolveRuntimeObject(Params, World, Description, Error);
	if (!Target) return MCPError(Error);

	const FString ResolvedName = CanonicalizeLeadingToken(Target->GetClass(), PropertyName);

	FProperty* Prop = nullptr;
	void* ValueAddr = nullptr;
	UObject* LeafOwner = nullptr;
	FString ResolveError;
	MCPJsonProperty::FResolvedPathInfo PathInfo;
	if (!MCPJsonProperty::ResolveDottedPath(Target, ResolvedName, Prop, ValueAddr, LeafOwner, ResolveError, &PathInfo))
	{
		// Guessing a variable name is the main failure mode, exactly as it is
		// for a function name, so answer with what the class does have.
		TArray<FString> Names;
		for (TFieldIterator<FProperty> It(Target->GetClass(), EFieldIteratorFlags::IncludeSuper); It && Names.Num() < 40; ++It)
		{
			Names.Add(It->GetName());
		}
		return MCPError(FString::Printf(
			TEXT("%s on %s. Available: [%s]"),
			*ResolveError, *Target->GetClass()->GetName(), *FString::Join(Names, TEXT(", "))));
	}

	UObject* ExportOwner = LeafOwner ? LeafOwner : Target;

	// A skinned mesh's mesh pointer goes through the engine setter (#1099).
	if (MCPSkinnedAsset::IsMeshProperty(Prop))
	{
		USkinnedMeshComponent* SkinnedComp = Cast<USkinnedMeshComponent>(ExportOwner);
		FString PreviousMesh;
		FString MeshErr;
		if (!SkinnedComp || !MCPSkinnedAsset::AssignFromJson(SkinnedComp, NewValue, PreviousMesh, MeshErr))
		{
			return MCPError(FString::Printf(TEXT("Failed to set '%s': %s"), *PropertyName,
				SkinnedComp ? *MeshErr : TEXT("the owning skinned mesh component could not be resolved")));
		}
		auto MeshResult = MCPSuccess();
		MCPSetUpdated(MeshResult);
		MeshResult->SetStringField(TEXT("target"), Description);
		MeshResult->SetStringField(TEXT("objectPath"), Target->GetPathName());
		MeshResult->SetStringField(TEXT("propertyName"), ResolvedName);
		MeshResult->SetStringField(TEXT("resolvedPropertyName"), PathInfo.IndexedPath);
		if (PathInfo.bUsedKeySelector) MeshResult->SetStringField(TEXT("indexedPath"), PathInfo.IndexedPath);
		MCPSkinnedAsset::Report(MeshResult, SkinnedComp, PreviousMesh);
		MCPSetNoRollback(MeshResult,
			TEXT("No rollback payload is built for a mesh swap here. Restore previousValue with level(set_component_skeletal_mesh)."));
		return MCPResult(MeshResult);
	}

	// A static mesh component's mesh goes through SetStaticMesh (#1548).
	if (MCPStaticMeshAsset::IsMeshProperty(Prop))
	{
		UStaticMeshComponent* MeshComp = Cast<UStaticMeshComponent>(ExportOwner);
		FString PreviousMesh;
		FString MeshErr;
		if (!MeshComp || !MCPStaticMeshAsset::AssignFromJson(MeshComp, NewValue, PreviousMesh, MeshErr))
		{
			return MCPError(FString::Printf(TEXT("Failed to set '%s': %s"), *PropertyName,
				MeshComp ? *MeshErr : TEXT("the owning static mesh component could not be resolved")));
		}
		auto MeshResult = MCPSuccess();
		MCPSetUpdated(MeshResult);
		MeshResult->SetStringField(TEXT("target"), Description);
		MeshResult->SetStringField(TEXT("objectPath"), Target->GetPathName());
		MeshResult->SetStringField(TEXT("propertyName"), ResolvedName);
		MeshResult->SetStringField(TEXT("resolvedPropertyName"), PathInfo.IndexedPath);
		if (PathInfo.bUsedKeySelector) MeshResult->SetStringField(TEXT("indexedPath"), PathInfo.IndexedPath);
		MCPStaticMeshAsset::Report(MeshResult, MeshComp, PreviousMesh);
		MCPSetNoRollback(MeshResult,
			TEXT("No rollback payload is built for a mesh swap here. Restore previousValue with this action and value set to it."));
		return MCPResult(MeshResult);
	}

	// A Geometry Collection component's RestCollection goes through
	// SetRestCollection; the raw write crashes the renderer (#2234).
	if (MCPGeometryCollectionAsset::IsRestCollectionProperty(Prop))
	{
		FString PreviousCollection;
		FString CollectionErr;
		if (!MCPGeometryCollectionAsset::AssignFromJson(ExportOwner, Prop, NewValue, PreviousCollection, CollectionErr))
		{
			return MCPError(FString::Printf(TEXT("Failed to set '%s': %s"), *PropertyName, *CollectionErr));
		}
		auto CollectionResult = MCPSuccess();
		MCPSetUpdated(CollectionResult);
		CollectionResult->SetStringField(TEXT("target"), Description);
		CollectionResult->SetStringField(TEXT("objectPath"), Target->GetPathName());
		CollectionResult->SetStringField(TEXT("propertyName"), ResolvedName);
		CollectionResult->SetStringField(TEXT("resolvedPropertyName"), PathInfo.IndexedPath);
		MCPGeometryCollectionAsset::Report(CollectionResult, ExportOwner, Prop, PreviousCollection);
		MCPSetNoRollback(CollectionResult,
			TEXT("No rollback payload is built for a Geometry Collection swap here. Restore previousValue with this action and value set to it."));
		return MCPResult(CollectionResult);
	}

	// Structured, not export text, and reported under the same field names and
	// in the same form editor(set_property) uses: a caller reading
	// previousValue/value off one of the two actions must not have to re-parse
	// them off the other. Export text is refused or misread on replay for a
	// struct-keyed TMap, a gameplay tag and a null object reference.
	//
	// It does NOT make a float exact. MCPJsonProperty::SetJsonOnPropertyImpl
	// has no numeric branch, so a JSON number falls to its export-text
	// fallback, is stringified by FString::SanitizeFloat, and SanitizeFloat is
	// Printf("%f"): six fractional digits. The truncation moved from the reader
	// to the writer rather than going away, and the probe below reports it as
	// lossy instead of letting it restore wrong in silence.
	TSharedPtr<FJsonValue> PreviousStructured = FMCPJsonSerializer::SerializeValue(ValueAddr, Prop);

	// A raw copy, so "did this change anything" is the property's own
	// comparison rather than one between two truncated strings, and so the
	// rollback can be verified before it is advertised.
	const bool bComparable = MCPJsonProperty::PropertyIsComparableByIdentity(Prop);
	FDefaultConstructedPropertyElement PreviousRaw(Prop);
	Prop->CopySingleValue(PreviousRaw.GetObjAddress(), ValueAddr);

	// Prove the round trip rather than asserting it, keeping the two ways it
	// can fail apart: a value the setter REFUSES cannot be rolled back at all
	// and must not be advertised (an FTransform is the common case, serialized
	// as translation/rotation/scale with a Rotator against reflected fields
	// Translation, Rotation as an FQuat and Scale3D), while a value it accepts
	// that lands elsewhere is lossy but usable.
	bool bRollbackApplies = false;
	bool bRollbackRoundTrips = false;
	FString ProbeError;
	if (bComparable)
	{
		FDefaultConstructedPropertyElement Probe(Prop);
		bRollbackApplies =
			MCPJsonProperty::SetJsonOnProperty(Prop, Probe.GetObjAddress(), PreviousStructured, ProbeError);
		bRollbackRoundTrips = bRollbackApplies
			&& Prop->Identical(Probe.GetObjAddress(), PreviousRaw.GetObjAddress(), PPF_None);
	}
	else
	{
		// Not comparable, so the probe would prove nothing either way. The
		// rollback is still offered: it is the same call that wrote the value.
		bRollbackApplies = true;
	}

	// An object inside a package that is saved to disk (a Widget Blueprint's
	// WidgetTree template, a Blueprint, an actor placed in an editor level) is
	// part of that asset, not a live instance: the write is dirtied and
	// reported as pending a save instead of as lost (#1544). A PIE world, the
	// transient package, /Temp and anything under a transient outer stay
	// live-only and are never dirtied.
	UPackage* OwnerPackage = ExportOwner->GetPackage();
	bool bTransientOuter = false;
	for (const UObject* Outer = ExportOwner; Outer; Outer = Outer->GetOuter())
	{
		if (Outer->HasAnyFlags(RF_Transient)) { bTransientOuter = true; break; }
	}
	const bool bInSavedPackage = OwnerPackage
		&& OwnerPackage != GetTransientPackage()
		&& !OwnerPackage->HasAnyPackageFlags(PKG_PlayInEditor)
		&& !bTransientOuter
		&& !OwnerPackage->GetName().StartsWith(TEXT("/Temp/"));
	UBlueprint* OwningBlueprint = nullptr;
	const bool bInLevel = bInSavedPackage && ExportOwner->GetTypedOuter<UWorld>() != nullptr;
	if (bInSavedPackage)
	{
		OwningBlueprint = Cast<UBlueprint>(ExportOwner);
		if (!OwningBlueprint) OwningBlueprint = ExportOwner->GetTypedOuter<UBlueprint>();
		ExportOwner->Modify(false);
	}

	FString SetError;
	if (!MCPJsonProperty::SetJsonOnPropertyWithOwner(Prop, ValueAddr, NewValue, ExportOwner, SetError))
	{
		// A refused write may have landed part of the value; put it back.
		Prop->CopySingleValue(ValueAddr, PreviousRaw.GetObjAddress());
		return MCPError(FString::Printf(TEXT("Failed to set '%s': %s"), *ResolvedName, *SetError));
	}

	// No save here, and no dirtying of a live instance: a PIE package or a
	// spawned widget's outer does not exist on disk. Saving belongs to
	// editor(set_property) and asset(save).
	if (bPostEditChange)
	{
		FPropertyChangedEvent ChangeEvent(Prop);
		ExportOwner->PostEditChangeProperty(ChangeEvent);
	}

	// The property's own comparison, not a string one: two exported strings
	// agree on values that differ past the sixth decimal.
	const bool bChanged = !bComparable
		|| !Prop->Identical(ValueAddr, PreviousRaw.GetObjAddress(), PPF_None);

	if (bInSavedPackage && bChanged)
	{
		// A Blueprint's own templates reach its generated class only through a
		// compile, so it is flagged as needing one, as a Details-panel edit is.
		if (OwningBlueprint) FBlueprintEditorUtils::MarkBlueprintAsModified(OwningBlueprint);
		else ExportOwner->MarkPackageDirty();
	}

	auto Result = MCPSuccess();
	if (bChanged) MCPSetUpdated(Result);
	Result->SetStringField(TEXT("objectPath"), Description);
	Result->SetStringField(TEXT("objectClass"), Target->GetClass()->GetName());
	Result->SetStringField(TEXT("propertyName"), PropertyName);
	Result->SetStringField(TEXT("resolvedPropertyName"), PathInfo.IndexedPath);
	if (PathInfo.bUsedKeySelector) Result->SetStringField(TEXT("indexedPath"), PathInfo.IndexedPath);
	Result->SetStringField(TEXT("leafPropertyName"), Prop->GetName());
	Result->SetStringField(TEXT("type"), Prop->GetCPPType());
	Result->SetField(TEXT("previousValue"), PreviousStructured);
	Result->SetField(TEXT("value"), FMCPJsonSerializer::SerializeValue(ValueAddr, Prop));
	Result->SetBoolField(TEXT("persisted"), false);
	if (World)
	{
		Result->SetStringField(TEXT("world"), World->GetPathName());
		Result->SetStringField(TEXT("netMode"), DescribePIENetMode(World));
	}
	Result->SetStringField(TEXT("owner"), bInSavedPackage ? (bInLevel ? TEXT("level") : TEXT("asset")) : TEXT("liveInstance"));
	if (bInSavedPackage)
	{
		Result->SetStringField(TEXT("package"), OwnerPackage->GetName());
		Result->SetBoolField(TEXT("packageDirty"), OwnerPackage->IsDirty());
		Result->SetBoolField(TEXT("saveRequired"), OwnerPackage->IsDirty());
		if (OwningBlueprint)
		{
			Result->SetStringField(TEXT("blueprint"), OwningBlueprint->GetPathName());
			Result->SetBoolField(TEXT("compileRequired"), bChanged || OwningBlueprint->Status == BS_Dirty);
		}
		const FString SaveHint = bInLevel
			? TEXT("level(save)")
			: FString::Printf(TEXT("asset(save, assetPath=\"%s\")"), *OwnerPackage->GetName());
		Result->SetStringField(TEXT("note"), OwningBlueprint
			? FString::Printf(TEXT("Written to an object that is part of the Blueprint %s and marked dirty, not yet saved. Run blueprint(compile) to carry it into the generated class, then %s to keep it on disk."),
				*OwningBlueprint->GetPathName(), *SaveHint)
			: FString::Printf(TEXT("Written to an object that is part of %s and marked dirty, not yet saved. Run %s to keep it on disk."),
				*OwnerPackage->GetName(), *SaveHint));
	}
	else
	{
		Result->SetStringField(TEXT("note"), TEXT("Written to the live instance only. It is not saved and does not survive PIE ending or the object being destroyed; use editor(set_property) to write an asset."));
	}
	Result->SetBoolField(TEXT("changed"), bChanged);
	// changeDetected has ONE meaning everywhere it appears: true when `changed`
	// came from comparing the value before against the value after.
	Result->SetBoolField(TEXT("changeDetected"), bComparable);

	if (bRollbackApplies)
	{
		// Self-inverse: the same handler with the value this call replaced, in
		// the structured form the setter takes back. Addressed by the resolved
		// object path rather than by target/playerIndex, so the undo cannot land
		// on a different instance, and a keyed path by the index it resolved
		// to, since this write may have changed the key.
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("objectPath"), Description);
		Payload->SetStringField(TEXT("propertyName"), PathInfo.bUsedKeySelector ? PathInfo.IndexedPath : ResolvedName);
		Payload->SetField(TEXT("value"), PreviousStructured);
		Payload->SetBoolField(TEXT("postEditChange"), bPostEditChange);
		MCPSetRollback(Result, TEXT("set_object_property"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), !bRollbackRoundTrips);
		Result->SetStringField(TEXT("rollbackNote"), bRollbackRoundTrips
			? TEXT("The rollback value was applied to a scratch copy of this property and came back identical, so it restores the property's own value. That is what was measured; any PostEditChangeProperty side effect the first write had is replayed but not verified. It names the live instance by path, so it needs that instance to still exist: once PIE ends or the object is destroyed it reports the object was not found. Nothing was persisted either way.")
			: (bComparable
				? TEXT("The rollback value applied to a scratch copy but did not come back identical, so the restore is approximate. The usual cause is a number: the shared setter has no numeric branch, so a JSON number is written through FString::SanitizeFloat and keeps six fractional digits. It also names the live instance by path and needs that instance to still exist once the rollback runs.")
				: TEXT("The rollback value could not be verified: FText and instanced subobjects are fresh instances on every import and are never identical to the original. It also names the live instance by path and needs that instance to still exist once the rollback runs.")));
	}
	else
	{
		// The setter refused its own serialization of this value, so replaying
		// it would fail rather than restore.
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("No rollback is offered: the value this call replaced does not survive its own round trip. Applying the serialized form to a scratch copy of the property was refused with: %s"),
			*ProbeError));
	}
	return MCPResult(Result);
}
