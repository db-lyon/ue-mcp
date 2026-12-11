// Split from LevelHandlers.cpp. Batch edits of placed actors that have to land
// as one undo step: converting lights (#1811) and applying a planned set of
// transforms with a guard against actors changed since the plan (#1812).
// Members of FLevelHandlers; registration stays in LevelHandlers.cpp.

#include "LevelHandlers.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "ScopedTransaction.h"
#include "Subsystems/EditorActorSubsystem.h"
#include "Misc/Guid.h"
#include "Engine/World.h"
#include "Engine/PointLight.h"
#include "Engine/SpotLight.h"
#include "Engine/RectLight.h"
#include "Components/LightComponent.h"
#include "Components/LocalLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/RectLightComponent.h"
#include "GameFramework/Actor.h"
#include "UObject/UnrealType.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

namespace
{
	/** Every editor-world actor carrying a label in the set, or matching a prefix or a folder. */
	TArray<AActor*> MCPBatchSelectActors(UWorld* World, const TSet<FString>& Labels, const FString& Prefix, const FString& Folder,
		TFunctionRef<bool(AActor*)> Filter)
	{
		TArray<AActor*> Out;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Actor = *It;
			if (!IsValid(Actor) || !Filter(Actor)) continue;
			const FString Label = Actor->GetActorLabel();
			const bool bByLabel = Labels.Contains(Label);
			const bool bByPrefix = !Prefix.IsEmpty() && Label.StartsWith(Prefix);
			const bool bByFolder = !Folder.IsEmpty() && Actor->GetFolderPath().ToString().Equals(Folder, ESearchCase::IgnoreCase);
			if (bByLabel || bByPrefix || bByFolder) Out.Add(Actor);
		}
		Out.Sort([](const AActor& A, const AActor& B) { return A.GetActorLabel() < B.GetActorLabel(); });
		return Out;
	}

	AActor* MCPBatchFindByLabel(UWorld* World, const FString& Label, int32& OutMatches)
	{
		AActor* Found = nullptr;
		OutMatches = 0;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (IsValid(*It) && It->GetActorLabel() == Label)
			{
				++OutMatches;
				if (!Found) Found = *It;
			}
		}
		return Found;
	}

	/**
	 * Copy every editable light setting the two components share: properties
	 * declared on ULightComponentBase or below that both classes have. Raw
	 * values are copied, so intensity keeps its units without conversion.
	 */
	TArray<FString> MCPCopySharedLightSettings(const ULightComponentBase* From, ULightComponentBase* To)
	{
		TArray<FString> Copied;
		for (TFieldIterator<FProperty> It(From->GetClass()); It; ++It)
		{
			FProperty* Prop = *It;
			UClass* Owner = Prop->GetOwnerClass();
			if (!Owner || !Owner->IsChildOf(ULightComponentBase::StaticClass()) || !To->GetClass()->IsChildOf(Owner)) continue;
			if (!Prop->HasAnyPropertyFlags(CPF_Edit) || Prop->HasAnyPropertyFlags(CPF_Transient | CPF_EditConst | CPF_DisableEditOnInstance)) continue;
			Prop->CopyCompleteValue_InContainer(To, From);
			Copied.Add(Prop->GetName());
		}
		return Copied;
	}

	bool MCPRotatorNear(const FRotator& A, const FRotator& B, double Tolerance)
	{
		// Compare orientations, not Euler triples: (90, 0, 0) and (90, 45, 45) can be the same rotation.
		return A.Quaternion().AngularDistance(B.Quaternion()) <= FMath::DegreesToRadians(Tolerance);
	}
}

TSharedPtr<FJsonValue> FLevelHandlers::ConvertLights(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, {
		TEXT("actorLabels"), TEXT("labelPrefix"), TEXT("folderPath"), TEXT("toType"), TEXT("rotation"),
		TEXT("innerConeAngle"), TEXT("outerConeAngle"), TEXT("castShadows"), TEXT("mobility"), TEXT("hideSource"),
		TEXT("labelSuffix"), TEXT("dryRun"),
	});
	REQUIRE_EDITOR_WORLD(World);

	TSet<FString> Labels;
	const TArray<TSharedPtr<FJsonValue>>* LabelValues = nullptr;
	if (TryGetArrayParam(Params, TEXT("actorLabels"), LabelValues) && LabelValues)
	{
		for (const TSharedPtr<FJsonValue>& V : *LabelValues) Labels.Add(V->AsString());
	}
	const FString Prefix = OptionalString(Params, TEXT("labelPrefix"));
	const FString Folder = OptionalString(Params, TEXT("folderPath"));
	if (Labels.Num() == 0 && Prefix.IsEmpty() && Folder.IsEmpty())
	{
		return MCPError(TEXT("Pick the source lights with actorLabels, labelPrefix or folderPath"));
	}

	const FString ToType = OptionalString(Params, TEXT("toType"), TEXT("spot")).ToLower();
	UClass* TargetClass = ToType == TEXT("spot") ? ASpotLight::StaticClass()
		: ToType == TEXT("point") ? APointLight::StaticClass()
		: ToType == TEXT("rect") ? ARectLight::StaticClass() : nullptr;
	if (!TargetClass) return MCPError(FString::Printf(TEXT("toType '%s' is not spot, point or rect"), *ToType));

	const bool bDryRun = OptionalBool(Params, TEXT("dryRun"), false);
	const bool bHideSource = OptionalBool(Params, TEXT("hideSource"), true);
	const FString Suffix = OptionalString(Params, TEXT("labelSuffix"),
		*(TEXT("_") + ToType.Left(1).ToUpper() + ToType.Mid(1)));
	const bool bHasRotation = HasParam(Params, TEXT("rotation"));
	const FRotator Rotation = OptionalRotator(Params, TEXT("rotation"), FRotator(-90.0, 0.0, 0.0));

	// Sources are local lights of another class than the target; a light already of the target class is skipped.
	TArray<AActor*> Sources = MCPBatchSelectActors(World, Labels, Prefix, Folder, [](AActor* A)
	{
		return A->FindComponentByClass<ULocalLightComponent>() != nullptr;
	});

	TArray<TSharedPtr<FJsonValue>> Converted, Skipped;
	TSet<FString> Matched;
	TOptional<FScopedTransaction> Transaction;
	if (!bDryRun) Transaction.Emplace(FText::FromString(TEXT("Convert Lights")));

	for (AActor* Source : Sources)
	{
		const FString SourceLabel = Source->GetActorLabel();
		Matched.Add(SourceLabel);
		auto Skip = [&](const FString& Why)
		{
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("source"), SourceLabel);
			Row->SetStringField(TEXT("reason"), Why);
			Skipped.Add(MakeShared<FJsonValueObject>(Row));
		};
		ULocalLightComponent* From = Source->FindComponentByClass<ULocalLightComponent>();
		if (Source->IsA(TargetClass))
		{
			Skip(FString::Printf(TEXT("already a %s"), *TargetClass->GetName()));
			continue;
		}
		const FString NewLabel = SourceLabel + Suffix;
		int32 Existing = 0;
		if (MCPBatchFindByLabel(World, NewLabel, Existing))
		{
			// A re-run finds the light it made last time and leaves both alone.
			Skip(FString::Printf(TEXT("'%s' already exists (converted earlier)"), *NewLabel));
			continue;
		}

		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("source"), SourceLabel);
		Row->SetStringField(TEXT("newLabel"), NewLabel);
		Row->SetStringField(TEXT("folderPath"), Source->GetFolderPath().ToString());
		Row->SetObjectField(TEXT("location"), MCPVec3ToJsonObject(Source->GetActorLocation()));
		const FRotator NewRotation = bHasRotation || ToType != TEXT("point") ? Rotation : Source->GetActorRotation();
		Row->SetObjectField(TEXT("rotation"), MCPRotatorToJsonObject(NewRotation));
		if (bDryRun)
		{
			Converted.Add(MakeShared<FJsonValueObject>(Row));
			continue;
		}

		FActorSpawnParameters Spawn;
		Spawn.OverrideLevel = Source->GetLevel();
		AActor* NewLight = World->SpawnActor<AActor>(TargetClass, FTransform(NewRotation, Source->GetActorLocation()), Spawn);
		ULightComponent* To = NewLight ? NewLight->FindComponentByClass<ULightComponent>() : nullptr;
		if (!To)
		{
			if (NewLight) World->EditorDestroyActor(NewLight, true);
			Skip(TEXT("the new light could not be spawned"));
			continue;
		}
		NewLight->Modify();
		To->Modify();
		const TArray<FString> Copied = MCPCopySharedLightSettings(From, To);
		To->SetMobility(From->Mobility);
		const FString Mobility = OptionalString(Params, TEXT("mobility"));
		if (Mobility.Equals(TEXT("Movable"), ESearchCase::IgnoreCase)) To->SetMobility(EComponentMobility::Movable);
		else if (Mobility.Equals(TEXT("Stationary"), ESearchCase::IgnoreCase)) To->SetMobility(EComponentMobility::Stationary);
		else if (Mobility.Equals(TEXT("Static"), ESearchCase::IgnoreCase)) To->SetMobility(EComponentMobility::Static);
		bool bCastShadows = false;
		if (TryGetBoolParam(Params, TEXT("castShadows"), bCastShadows)) To->SetCastShadows(bCastShadows);
		if (USpotLightComponent* Spot = Cast<USpotLightComponent>(To))
		{
			double Inner = 0.0, Outer = 0.0;
			if (TryGetNumberParam(Params, TEXT("innerConeAngle"), Inner)) Spot->SetInnerConeAngle(static_cast<float>(Inner));
			if (TryGetNumberParam(Params, TEXT("outerConeAngle"), Outer)) Spot->SetOuterConeAngle(static_cast<float>(Outer));
			Row->SetNumberField(TEXT("innerConeAngle"), Spot->InnerConeAngle);
			Row->SetNumberField(TEXT("outerConeAngle"), Spot->OuterConeAngle);
		}
		// Spawning composes the class's default root rotation with the spawn transform (a spot light's root
		// is already pitched down), so set the world rotation outright to land exactly on NewRotation.
		NewLight->SetActorLocationAndRotation(Source->GetActorLocation(), NewRotation, false, nullptr, ETeleportType::TeleportPhysics);
		To->MarkRenderStateDirty();
		NewLight->SetActorLabel(NewLabel);
		NewLight->SetFolderPath(Source->GetFolderPath());
		if (bHideSource)
		{
			// Hidden, not deleted: the light stops lighting and stays in the level to compare or restore.
			Source->Modify();
			From->Modify();
			From->SetVisibility(false);
			Source->SetIsTemporarilyHiddenInEditor(true);
		}
		NewLight->MarkPackageDirty();
		Source->MarkPackageDirty();
		Row->SetStringField(TEXT("newPath"), NewLight->GetPathName());
		Row->SetNumberField(TEXT("intensity"), To->Intensity);
		Row->SetBoolField(TEXT("castShadows"), To->CastShadows);
		Row->SetNumberField(TEXT("copiedSettings"), Copied.Num());
		Row->SetBoolField(TEXT("sourceHidden"), bHideSource);
		Converted.Add(MakeShared<FJsonValueObject>(Row));
	}

	TArray<TSharedPtr<FJsonValue>> Missing;
	for (const FString& Label : Labels)
	{
		if (!Matched.Contains(Label)) Missing.Add(MakeShared<FJsonValueString>(Label));
	}

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	if (!bDryRun && Converted.Num() > 0)
	{
		MCPSetCreated(Result);
		// One transaction holds every spawn and every hidden source, so one undo reverts the batch.
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetNumberField(TEXT("steps"), 1);
		Payload->SetStringField(TEXT("direction"), TEXT("undo"));
		MCPSetRollback(Result, TEXT("undo_redo_steps"), Payload);
	}
	else
	{
		Result->SetBoolField(TEXT("unchanged"), true);
	}
	Result->SetBoolField(TEXT("dryRun"), bDryRun);
	Result->SetStringField(TEXT("toType"), ToType);
	Result->SetNumberField(TEXT("convertedCount"), Converted.Num());
	Result->SetArrayField(TEXT("converted"), Converted);
	Result->SetArrayField(TEXT("skipped"), Skipped);
	Result->SetArrayField(TEXT("notFound"), Missing);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FLevelHandlers::BatchSetTransforms(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("items"), TEXT("toleranceDeg"), TEXT("toleranceCm"), TEXT("dryRun") });
	const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
	if (auto Err = RequireArray(Params, TEXT("items"), Items)) return Err;
	if (Items->Num() == 0) return MCPError(TEXT("'items' is empty"));
	if (Items->Num() > 2000) return MCPError(TEXT("'items' holds more than 2000 entries; split the plan"));
	REQUIRE_EDITOR_WORLD(World);

	const double TolDeg = OptionalNumber(Params, TEXT("toleranceDeg"), 1.0);
	const double TolCm = OptionalNumber(Params, TEXT("toleranceCm"), 1.0);
	const bool bDryRun = OptionalBool(Params, TEXT("dryRun"), false);

	TArray<TSharedPtr<FJsonValue>> Rows, Revert;
	int32 Applied = 0, SkippedCount = 0;
	TOptional<FScopedTransaction> Transaction;
	if (!bDryRun) Transaction.Emplace(FText::FromString(TEXT("Batch Set Transforms")));

	for (int32 i = 0; i < Items->Num(); ++i)
	{
		const TSharedPtr<FJsonObject> Item = (*Items)[i]->AsObject();
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("index"), i);
		auto Skip = [&](const FString& Why)
		{
			Row->SetStringField(TEXT("status"), TEXT("skipped"));
			Row->SetStringField(TEXT("reason"), Why);
			Rows.Add(MakeShared<FJsonValueObject>(Row));
			++SkippedCount;
		};
		FString Label, Path;
		if (!Item.IsValid() || (!Item->TryGetStringField(TEXT("actorLabel"), Label) && !Item->TryGetStringField(TEXT("actorPath"), Path)))
		{
			Skip(TEXT("the item names no actorLabel or actorPath"));
			continue;
		}
		Row->SetStringField(TEXT("actor"), Label.IsEmpty() ? Path : Label);
		AActor* Actor = nullptr;
		if (!Path.IsEmpty())
		{
			Actor = FindObject<AActor>(nullptr, *Path);
		}
		else
		{
			int32 Matches = 0;
			Actor = MCPBatchFindByLabel(World, Label, Matches);
			if (Matches > 1)
			{
				Skip(FString::Printf(TEXT("%d actors carry the label '%s'; name it by actorPath"), Matches, *Label));
				continue;
			}
		}
		if (!IsValid(Actor) || !Actor->GetRootComponent())
		{
			Skip(Actor ? TEXT("the actor has no root component") : TEXT("no such actor in the editor world"));
			continue;
		}

		const FVector OldLocation = Actor->GetActorLocation();
		const FRotator OldRotation = Actor->GetActorRotation();
		Row->SetObjectField(TEXT("oldLocation"), MCPVec3ToJsonObject(OldLocation));
		Row->SetObjectField(TEXT("oldRotation"), MCPRotatorToJsonObject(OldRotation));
		// The guard: an actor that no longer stands where the plan expected was changed since; leave it alone.
		if (Item->HasField(TEXT("expectRotation")))
		{
			const FRotator Expected = OptionalRotator(Item, TEXT("expectRotation"));
			if (!MCPRotatorNear(OldRotation, Expected, TolDeg))
			{
				Skip(FString::Printf(TEXT("rotation is %s, the plan expected %s"), *OldRotation.ToCompactString(), *Expected.ToCompactString()));
				continue;
			}
		}
		if (Item->HasField(TEXT("expectLocation")))
		{
			const FVector Expected = OptionalVec3(Item, TEXT("expectLocation"));
			if (FVector::Dist(OldLocation, Expected) > TolCm)
			{
				Skip(FString::Printf(TEXT("location is %s, the plan expected %s"), *OldLocation.ToCompactString(), *Expected.ToCompactString()));
				continue;
			}
		}

		const FRotator NewRotation = OptionalRotator(Item, TEXT("rotation"), OldRotation);
		FVector NewLocation = OptionalVec3(Item, TEXT("location"), OldLocation);
		const FString Pivot = OptionalString(Item, TEXT("pivot"), TEXT("origin"));
		if (Pivot.Equals(TEXT("boundsCenter"), ESearchCase::IgnoreCase) && !Item->HasField(TEXT("location")))
		{
			// Rotate about the bounds centre: the centre's offset from the pivot turns with the actor, so move the
			// pivot by the difference to keep the centre where it was.
			FVector Origin, Extent;
			Actor->GetActorBounds(false, Origin, Extent);
			const FVector Offset = Origin - OldLocation;
			const FVector Turned = NewRotation.RotateVector(OldRotation.UnrotateVector(Offset));
			NewLocation = OldLocation + Offset - Turned;
		}
		else if (!Pivot.Equals(TEXT("origin"), ESearchCase::IgnoreCase) && !Pivot.Equals(TEXT("boundsCenter"), ESearchCase::IgnoreCase))
		{
			Skip(FString::Printf(TEXT("pivot '%s' is not origin or boundsCenter"), *Pivot));
			continue;
		}
		NewLocation += OptionalVec3(Item, TEXT("offset"));
		Row->SetObjectField(TEXT("newLocation"), MCPVec3ToJsonObject(NewLocation));
		Row->SetObjectField(TEXT("newRotation"), MCPRotatorToJsonObject(NewRotation));

		// The revert item puts the actor back, guarded on where this call left it.
		TSharedPtr<FJsonObject> Back = MakeShared<FJsonObject>();
		Back->SetStringField(TEXT("actorPath"), Actor->GetPathName());
		Back->SetObjectField(TEXT("expectRotation"), MCPRotatorToJsonObject(NewRotation));
		Back->SetObjectField(TEXT("expectLocation"), MCPVec3ToJsonObject(NewLocation));
		Back->SetObjectField(TEXT("rotation"), MCPRotatorToJsonObject(OldRotation));
		Back->SetObjectField(TEXT("location"), MCPVec3ToJsonObject(OldLocation));

		if (bDryRun)
		{
			Row->SetStringField(TEXT("status"), TEXT("wouldApply"));
		}
		else
		{
			Actor->Modify();
			Actor->GetRootComponent()->Modify();
			Actor->SetActorLocationAndRotation(NewLocation, NewRotation, false, nullptr, ETeleportType::TeleportPhysics);
			Actor->PostEditMove(true);
			Actor->MarkPackageDirty();
			UPackage* Package = Actor->GetPackage();
			Row->SetStringField(TEXT("status"), TEXT("applied"));
			Row->SetBoolField(TEXT("packageDirty"), Package && Package->IsDirty());
			++Applied;
		}
		Revert.Add(MakeShared<FJsonValueObject>(Back));
		Rows.Add(MakeShared<FJsonValueObject>(Row));
	}

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	if (Applied > 0)
	{
		MCPSetUpdated(Result);
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetArrayField(TEXT("items"), Revert);
		MCPSetRollback(Result, TEXT("batch_set_transforms"), Payload);
	}
	Result->SetBoolField(TEXT("dryRun"), bDryRun);
	Result->SetNumberField(TEXT("applied"), Applied);
	Result->SetNumberField(TEXT("skipped"), SkippedCount);
	Result->SetArrayField(TEXT("results"), Rows);
	// The same call with these items puts every applied actor back, and refuses any moved again since.
	Result->SetArrayField(TEXT("revertItems"), Revert);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FLevelHandlers::DuplicateActors(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("actorLabels"), TEXT("actorPaths"), TEXT("offset"), TEXT("count"), TEXT("labelSuffix"), TEXT("folderPath") });
	REQUIRE_EDITOR_WORLD(World);
	UEditorActorSubsystem* Actors = GEditor ? GEditor->GetEditorSubsystem<UEditorActorSubsystem>() : nullptr;
	if (!Actors) return MCPError(TEXT("The editor actor subsystem is not available"));

	TArray<AActor*> Sources;
	TArray<TSharedPtr<FJsonValue>> Missing;
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (TryGetArrayParam(Params, TEXT("actorLabels"), Values) && Values)
	{
		for (const TSharedPtr<FJsonValue>& V : *Values)
		{
			int32 Matches = 0;
			AActor* Found = MCPBatchFindByLabel(World, V->AsString(), Matches);
			if (Found) Sources.AddUnique(Found);
			else Missing.Add(MakeShared<FJsonValueString>(V->AsString()));
		}
	}
	if (TryGetArrayParam(Params, TEXT("actorPaths"), Values) && Values)
	{
		for (const TSharedPtr<FJsonValue>& V : *Values)
		{
			AActor* Found = FindObject<AActor>(nullptr, *V->AsString());
			if (IsValid(Found) && Found->GetWorld() == World) Sources.AddUnique(Found);
			else Missing.Add(MakeShared<FJsonValueString>(V->AsString()));
		}
	}
	if (Sources.Num() == 0)
	{
		return MCPError(Missing.Num() > 0 ? TEXT("None of the named actors is in the editor level") : TEXT("Name the actors to copy with actorLabels or actorPaths"));
	}

	const int32 Count = static_cast<int32>(OptionalNumber(Params, TEXT("count"), 1.0));
	if (Count < 1 || Count * Sources.Num() > 1000)
	{
		return MCPError(FString::Printf(TEXT("count is how many copies of each actor, from 1, with at most 1000 copies in all (%d actors x %d asked)"), Sources.Num(), Count));
	}
	const FVector Offset = OptionalVec3(Params, TEXT("offset"), FVector::ZeroVector);
	const FString Suffix = OptionalString(Params, TEXT("labelSuffix"), TEXT("_Copy"));
	const FString Folder = OptionalString(Params, TEXT("folderPath"));
	// Every copy carries one tag, so the rollback removes exactly these copies and nothing else.
	const FName UndoTag(*FString::Printf(TEXT("MCPDuplicate_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short)));

	FScopedTransaction Transaction(NSLOCTEXT("UEMCP", "DuplicateActors", "Duplicate Actors"));
	TArray<TSharedPtr<FJsonValue>> Rows;
	for (AActor* Source : Sources)
	{
		for (int32 i = 1; i <= Count; ++i)
		{
			AActor* Copy = Actors->DuplicateActor(Source, World, Offset * static_cast<double>(i));
			if (!Copy) continue;
			Copy->Modify();
			Copy->SetActorLabel(Source->GetActorLabel() + Suffix + (Count > 1 ? FString::FromInt(i) : FString()));
			Copy->SetFolderPath(Folder.IsEmpty() ? Source->GetFolderPath() : FName(*Folder));
			Copy->Tags.AddUnique(UndoTag);
			Copy->MarkPackageDirty();
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("source"), Source->GetActorLabel());
			Row->SetStringField(TEXT("label"), Copy->GetActorLabel());
			Row->SetStringField(TEXT("path"), Copy->GetPathName());
			const FVector L = Copy->GetActorLocation();
			Row->SetArrayField(TEXT("location"), { MakeShared<FJsonValueNumber>(L.X), MakeShared<FJsonValueNumber>(L.Y), MakeShared<FJsonValueNumber>(L.Z) });
			Rows.Add(MakeShared<FJsonValueObject>(Row));
		}
	}

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	if (Rows.Num() > 0)
	{
		MCPSetCreated(Result);
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("tag"), UndoTag.ToString());
		Payload->SetBoolField(TEXT("dryRun"), false);
		MCPSetRollback(Result, TEXT("delete_actors"), Payload);
	}
	Result->SetNumberField(TEXT("createdCount"), Rows.Num());
	Result->SetArrayField(TEXT("created"), Rows);
	Result->SetArrayField(TEXT("notFound"), Missing);
	Result->SetStringField(TEXT("tag"), UndoTag.ToString());
	return MCPResult(Result);
}
