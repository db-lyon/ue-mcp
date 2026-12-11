#include "Handlers/PIE/PIEHandlers.h"
#include "HandlerUtils.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimNode_StateMachine.h"
#include "AnimationRuntime.h"
#include "Subsystems/SubsystemBlueprintLibrary.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Subsystems/WorldSubsystem.h"

// actorLabel matches label then object name; ambiguity is refused.
static FMCPActorSelector PieActorSelector()
{
	FMCPActorSelector Selector;
	Selector.Match = EMCPActorMatch::LabelOrName;
	Selector.WorldLabel = TEXT("PIE");
	return Selector;
}

// ─────────────────────────────────────────────────────────────
// get_pie_anim_state
// ─────────────────────────────────────────────────────────────
TSharedPtr<FJsonValue> FPIEHandlers::GetPieAnimState(const TSharedPtr<FJsonObject>& Params)
{
	FString ActorLabel;
	if (auto Err = RequireString(Params, TEXT("actorLabel"), ActorLabel)) return Err;

	FWorldContext* PIEContext = GEditor->GetPIEWorldContext();
	if (!PIEContext || !PIEContext->World())
	{
		return MCPError(MCPNoPlayWorldMessage());
	}

	UWorld* PIEWorld = PIEContext->World();

	TSharedPtr<FJsonValue> ResolveErr;
	AActor* FoundActor = MCPResolveActorToken(PIEWorld, ActorLabel, ResolveErr, PieActorSelector());
	if (!FoundActor) return ResolveErr;

	USkeletalMeshComponent* SkelMesh = FoundActor->FindComponentByClass<USkeletalMeshComponent>();
	if (!SkelMesh)
	{
		return MCPError(TEXT("Actor does not have a SkeletalMeshComponent"));
	}

	UAnimInstance* AnimInst = SkelMesh->GetAnimInstance();
	if (!AnimInst)
	{
		return MCPError(TEXT("No AnimInstance on the SkeletalMeshComponent"));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("actorLabel"), ActorLabel);
	Result->SetStringField(TEXT("actorName"), FoundActor->GetName());
	Result->SetStringField(TEXT("animClass"), AnimInst->GetClass()->GetName());

	UAnimMontage* CurrentMontage = AnimInst->GetCurrentActiveMontage();
	Result->SetStringField(TEXT("currentMontage"), CurrentMontage ? CurrentMontage->GetName() : TEXT("None"));
	if (CurrentMontage)
	{
		Result->SetNumberField(TEXT("montagePosition"), AnimInst->Montage_GetPosition(CurrentMontage));
		Result->SetBoolField(TEXT("montageIsPlaying"), AnimInst->Montage_IsPlaying(CurrentMontage));
	}

	TArray<TSharedPtr<FJsonValue>> StatesArr;
	if (const IAnimClassInterface* AnimClassInterface = IAnimClassInterface::GetFromClass(AnimInst->GetClass()))
	{
		const TArray<FBakedAnimationStateMachine>& BakedMachines = AnimClassInterface->GetBakedStateMachines();
		for (int32 MachineIdx = 0; MachineIdx < BakedMachines.Num(); ++MachineIdx)
		{
			const FBakedAnimationStateMachine& BakedMachine = BakedMachines[MachineIdx];
			TSharedPtr<FJsonObject> SMObj = MakeShared<FJsonObject>();
			SMObj->SetStringField(TEXT("machineName"), BakedMachine.MachineName.ToString());
			SMObj->SetNumberField(TEXT("machineIndex"), MachineIdx);
			SMObj->SetNumberField(TEXT("stateCount"), BakedMachine.States.Num());

			const FAnimNode_StateMachine* SM = AnimInst->GetStateMachineInstance(MachineIdx);
			if (SM)
			{
				int32 StateIdx = SM->GetCurrentState();
				SMObj->SetNumberField(TEXT("currentStateIndex"), StateIdx);
				if (BakedMachine.States.IsValidIndex(StateIdx))
				{
					SMObj->SetStringField(TEXT("currentStateName"), BakedMachine.States[StateIdx].StateName.ToString());
				}
			}

			StatesArr.Add(MakeShared<FJsonValueObject>(SMObj));
		}
	}
	Result->SetArrayField(TEXT("stateMachines"), StatesArr);

	return MCPResult(Result);
}

// ─────────────────────────────────────────────────────────────
// get_pie_anim_properties
// ─────────────────────────────────────────────────────────────
TSharedPtr<FJsonValue> FPIEHandlers::GetPieAnimProperties(const TSharedPtr<FJsonObject>& Params)
{
	FString ActorLabel;
	if (auto Err = RequireString(Params, TEXT("actorLabel"), ActorLabel)) return Err;
	TArray<FString> RequestedNames;
	const TArray<TSharedPtr<FJsonValue>>* NamesArr = nullptr;
	if (TryGetArrayParam(Params, TEXT("propertyNames"), NamesArr) && NamesArr)
	{
		for (const TSharedPtr<FJsonValue>& V : *NamesArr)
		{
			FString S;
			if (V.IsValid() && V->TryGetString(S)) RequestedNames.Add(S);
		}
	}

	UWorld* PIEWorld = GetPIEWorld();
	if (!PIEWorld)
	{
		return MCPError(MCPNoPlayWorldMessage());
	}

	TSharedPtr<FJsonValue> ResolveErr;
	AActor* FoundActor = MCPResolveActorToken(PIEWorld, ActorLabel, ResolveErr, PieActorSelector());
	if (!FoundActor) return ResolveErr;

	USkeletalMeshComponent* SkelMesh = FoundActor->FindComponentByClass<USkeletalMeshComponent>();
	if (!SkelMesh) return MCPError(TEXT("Actor has no SkeletalMeshComponent"));
	UAnimInstance* AnimInst = SkelMesh->GetAnimInstance();
	if (!AnimInst) return MCPError(TEXT("No AnimInstance on the SkeletalMeshComponent"));

	auto ExportOne = [AnimInst](FProperty* Prop) -> FString
	{
		FString ValueStr;
		const void* ValuePtr = Prop->ContainerPtrToValuePtr<void>(AnimInst);
		Prop->ExportText_Direct(ValueStr, ValuePtr, ValuePtr, AnimInst, PPF_None);
		return ValueStr;
	};

	TSharedPtr<FJsonObject> Props = MakeShared<FJsonObject>();
	if (RequestedNames.Num() > 0)
	{
		for (const FString& Name : RequestedNames)
		{
			FProperty* Prop = AnimInst->GetClass()->FindPropertyByName(*Name);
			if (!Prop)
			{
				Props->SetStringField(Name, TEXT("<not found>"));
				continue;
			}
			TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetStringField(TEXT("type"), Prop->GetCPPType());
			Entry->SetStringField(TEXT("value"), ExportOne(Prop));
			Props->SetObjectField(Name, Entry);
		}
	}
	else
	{
		for (TFieldIterator<FProperty> It(AnimInst->GetClass()); It; ++It)
		{
			FProperty* Prop = *It;
			TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
			Entry->SetStringField(TEXT("type"), Prop->GetCPPType());
			Entry->SetStringField(TEXT("value"), ExportOne(Prop));
			Props->SetObjectField(Prop->GetName(), Entry);
		}
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("actorLabel"), ActorLabel);
	Result->SetStringField(TEXT("animClass"), AnimInst->GetClass()->GetName());
	Result->SetObjectField(TEXT("properties"), Props);
	return MCPResult(Result);
}

// ─────────────────────────────────────────────────────────────
// pie_montage (#1810): live montage control in one call, so a pose can be
// played, positioned and held without a round trip between the steps.
// ─────────────────────────────────────────────────────────────
TSharedPtr<FJsonValue> FPIEHandlers::PieMontage(const TSharedPtr<FJsonObject>& Params)
{
	FString ActorLabel;
	if (auto Err = RequireString(Params, TEXT("actorLabel"), ActorLabel)) return Err;
	const FString ComponentName = OptionalString(Params, TEXT("componentName"));
	const FString Op = OptionalString(Params, TEXT("op"), TEXT("status")).ToLower();
	const FString MontagePath = OptionalString(Params, TEXT("montagePath"));
	double Position = 0.0;
	const bool bHasPosition = TryGetNumberParam(Params, TEXT("position"), Position);
	const FString Section = OptionalString(Params, TEXT("section"));
	double Rate = 1.0;
	const bool bHasRate = TryGetNumberParam(Params, TEXT("rate"), Rate);
	const bool bPauseAfter = OptionalBool(Params, TEXT("pause"), false);
	double BlendOut = -1.0;
	const bool bHasBlendOut = TryGetNumberParam(Params, TEXT("blendOutTime"), BlendOut);

	static const TArray<FString> Ops = { TEXT("play"), TEXT("seek"), TEXT("pause"), TEXT("resume"), TEXT("stop"), TEXT("status") };
	if (!Ops.Contains(Op)) return MCPError(FString::Printf(TEXT("op must be play, seek, pause, resume, stop or status, not '%s'"), *Op));
	if (bHasRate && (!FMath::IsFinite(Rate) || Rate <= 0.0)) return MCPError(TEXT("rate must be a positive number"));

	UWorld* PIEWorld = GetPIEWorld();
	if (!PIEWorld) return MCPError(MCPNoPlayWorldMessage());

	TSharedPtr<FJsonValue> ResolveErr;
	AActor* FoundActor = MCPResolveActorToken(PIEWorld, ActorLabel, ResolveErr, PieActorSelector());
	if (!FoundActor) return ResolveErr;

	USkeletalMeshComponent* SkelMesh = nullptr;
	TArray<FString> Candidates;
	TArray<USkeletalMeshComponent*> Meshes;
	FoundActor->GetComponents(Meshes);
	for (USkeletalMeshComponent* C : Meshes)
	{
		if (!C) continue;
		Candidates.Add(C->GetName());
		if (!ComponentName.IsEmpty() ? C->GetName().Equals(ComponentName, ESearchCase::IgnoreCase) : (C->GetAnimInstance() != nullptr))
		{
			SkelMesh = C;
			break;
		}
	}
	if (!SkelMesh)
	{
		return MCPError(FString::Printf(TEXT("'%s' has no %s. SkeletalMeshComponents: [%s]."), *ActorLabel,
			ComponentName.IsEmpty() ? TEXT("SkeletalMeshComponent with an anim instance") : *FString::Printf(TEXT("SkeletalMeshComponent named '%s'"), *ComponentName),
			*FString::Join(Candidates, TEXT(", "))));
	}
	UAnimInstance* AnimInst = SkelMesh->GetAnimInstance();
	if (!AnimInst) return MCPError(FString::Printf(TEXT("%s has no anim instance; set its animation mode to an Anim Blueprint."), *SkelMesh->GetName()));

	UAnimMontage* Montage = nullptr;
	if (!MontagePath.IsEmpty())
	{
		Montage = LoadAssetByPath<UAnimMontage>(MontagePath);
		if (!Montage) return MCPError(FString::Printf(TEXT("AnimMontage not found: %s"), *MontagePath));
	}
	else if (Op == TEXT("play"))
	{
		return MCPError(TEXT("op=play needs montagePath."));
	}
	else
	{
		Montage = AnimInst->GetCurrentActiveMontage();
	}

	auto Clamp = [&Montage](double Seconds) { return (float)FMath::Clamp(Seconds, 0.0, (double)Montage->GetPlayLength()); };
	// The state before the op, for the inverse and the changed flag.
	const bool bWasActive = Montage && AnimInst->Montage_IsActive(Montage);
	const bool bWasPlaying = Montage && AnimInst->Montage_IsPlaying(Montage);
	const float PrevPosition = bWasActive ? AnimInst->Montage_GetPosition(Montage) : 0.f;
	const float PrevRate = bWasActive ? AnimInst->Montage_GetPlayRate(Montage) : 1.f;
	FString Note;
	if (Op == TEXT("play"))
	{
		const float Length = AnimInst->Montage_Play(Montage, bHasRate ? (float)Rate : 1.0f, EMontagePlayReturnType::MontageLength, bHasPosition ? Clamp(Position) : 0.0f, true);
		if (Length <= 0.f)
		{
			return MCPError(FString::Printf(TEXT("The anim instance refused to play '%s'. Its skeleton must match the mesh's, and the Anim Blueprint needs a Slot node for '%s' for the montage to show."),
				*Montage->GetName(), Montage->SlotAnimTracks.Num() > 0 ? *Montage->SlotAnimTracks[0].SlotName.ToString() : TEXT("DefaultSlot")));
		}
	}
	else if (!Montage)
	{
		if (Op != TEXT("status")) return MCPError(TEXT("No montage is active on this anim instance; pass montagePath, or play one first."));
	}
	else if (!AnimInst->Montage_IsActive(Montage) && Op != TEXT("status") && Op != TEXT("stop"))
	{
		return MCPError(FString::Printf(TEXT("'%s' is not active on this anim instance; play it first."), *Montage->GetName()));
	}

	if (Montage && (Op == TEXT("play") || Op == TEXT("seek")))
	{
		if (!Section.IsEmpty())
		{
			if (Montage->GetSectionIndex(FName(*Section)) == INDEX_NONE)
			{
				TArray<FString> Names;
				for (const FCompositeSection& S : Montage->CompositeSections) Names.Add(S.SectionName.ToString());
				return MCPError(FString::Printf(TEXT("'%s' has no section '%s'. Sections: [%s]."), *Montage->GetName(), *Section, *FString::Join(Names, TEXT(", "))));
			}
			AnimInst->Montage_JumpToSection(FName(*Section), Montage);
		}
		if (Op == TEXT("seek") && bHasPosition) AnimInst->Montage_SetPosition(Montage, Clamp(Position));
		if (Op == TEXT("seek") && bHasRate) AnimInst->Montage_SetPlayRate(Montage, (float)Rate);
		if (bPauseAfter) AnimInst->Montage_Pause(Montage);
	}
	else if (Montage && Op == TEXT("pause"))
	{
		AnimInst->Montage_Pause(Montage);
	}
	else if (Montage && Op == TEXT("resume"))
	{
		if (bHasRate) AnimInst->Montage_SetPlayRate(Montage, (float)Rate);
		AnimInst->Montage_Resume(Montage);
	}
	else if (Op == TEXT("stop"))
	{
		if (Montage) AnimInst->Montage_Stop(bHasBlendOut ? (float)BlendOut : Montage->BlendOut.GetBlendTime(), Montage);
		else Note = TEXT("No montage was active, so nothing was stopped.");
	}

	// Pose the mesh now, so a bone read or capture straight after sees the held frame.
	if (Op != TEXT("status"))
	{
		SkelMesh->TickAnimation(0.f, false);
		SkelMesh->RefreshBoneTransforms();
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("actorLabel"), ActorLabel);
	Result->SetStringField(TEXT("component"), SkelMesh->GetName());
	Result->SetStringField(TEXT("op"), Op);
	UAnimMontage* Active = AnimInst->GetCurrentActiveMontage();
	Result->SetStringField(TEXT("activeMontage"), Active ? Active->GetPathName() : TEXT(""));
	if (UAnimMontage* Report = Montage ? Montage : Active)
	{
		Result->SetStringField(TEXT("montage"), Report->GetPathName());
		const bool bActive = AnimInst->Montage_IsActive(Report);
		Result->SetBoolField(TEXT("active"), bActive);
		Result->SetBoolField(TEXT("playing"), AnimInst->Montage_IsPlaying(Report));
		Result->SetNumberField(TEXT("length"), Report->GetPlayLength());
		if (bActive)
		{
			Result->SetNumberField(TEXT("position"), AnimInst->Montage_GetPosition(Report));
			Result->SetStringField(TEXT("section"), AnimInst->Montage_GetCurrentSection(Report).ToString());
			Result->SetNumberField(TEXT("playRate"), AnimInst->Montage_GetPlayRate(Report));
		}
	}
	if (!Note.IsEmpty()) Result->SetStringField(TEXT("note"), Note);
	Result->SetStringField(TEXT("scope"), TEXT("runtime: affects the PIE actor only and is gone when PIE stops"));

	// The inverse puts the montage back the way it was: stopped, paused,
	// playing, or at its previous position and rate.
	const bool bNowActive = Montage && AnimInst->Montage_IsActive(Montage);
	const bool bNowPlaying = Montage && AnimInst->Montage_IsPlaying(Montage);
	const bool bChanged = Op != TEXT("status") && (Op == TEXT("play") || bNowActive != bWasActive || bNowPlaying != bWasPlaying
		|| (bNowActive && (!FMath::IsNearlyEqual(AnimInst->Montage_GetPosition(Montage), PrevPosition, 1.0e-3f) || !FMath::IsNearlyEqual(AnimInst->Montage_GetPlayRate(Montage), PrevRate))));
	if (!bChanged)
	{
		MCPSetExisted(Result);
		MCPSetNoRollback(Result, Op == TEXT("status") ? TEXT("status only reads the montage") : TEXT("nothing changed"));
		return MCPResult(Result);
	}
	MCPSetUpdated(Result);
	auto Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("actorLabel"), ActorLabel);
	Payload->SetStringField(TEXT("componentName"), SkelMesh->GetName());
	Payload->SetStringField(TEXT("montagePath"), Montage->GetPathName());
	if (!bWasActive)
	{
		Payload->SetStringField(TEXT("op"), TEXT("stop"));
		Payload->SetNumberField(TEXT("blendOutTime"), 0.0);
	}
	else
	{
		Payload->SetStringField(TEXT("op"), bNowActive ? TEXT("seek") : TEXT("play"));
		Payload->SetNumberField(TEXT("position"), PrevPosition);
		Payload->SetNumberField(TEXT("rate"), PrevRate);
		Payload->SetBoolField(TEXT("pause"), !bWasPlaying);
		// seek holds a paused montage but never resumes one: replay it from there.
		if (bWasPlaying && !bNowPlaying) Payload->SetStringField(TEXT("op"), TEXT("play"));
	}
	MCPSetRollback(Result, TEXT("pie_montage"), Payload);
	return MCPResult(Result);
}
