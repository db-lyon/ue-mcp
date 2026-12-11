// #2226: level(describe_actors), the read-only dump of the actors a selector
// picks. Building an offline lighting reference needed, for every actor whose
// label started with a prefix, its world bounds, the material in each slot and
// the parameters of its lights. get_actors_by_component_class returns names,
// set_light_properties is write-only, and get_component_details answers one
// component per call, so the session fell back to an execute_python loop.
//
// The selector is the one the level batch writes take (LevelBatchSelector.h),
// so a call that previews a batch write with describe_actors picks the same
// actors the write will touch. Bounds are computed the way get_actor_bounds
// and actors_in_box compute them, so the three reads agree on an actor.

#include "LevelHandlers.h"
#include "LevelBatchSelector.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/LightComponent.h"
#include "Components/LightComponentBase.h"
#include "Components/LocalLightComponent.h"
#include "Components/MeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/RectLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/Scene.h"
#include "GameFramework/WorldSettings.h"
#include "HandlerJsonConvert.h"
#include "HandlerUtils.h"
#include "HandlerWorld.h"
#include "Materials/MaterialInterface.h"

namespace MCPDescribeActors
{
	inline TSharedPtr<FJsonObject> ColorJson(const FColor& C)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("r"), C.R);
		Obj->SetNumberField(TEXT("g"), C.G);
		Obj->SetNumberField(TEXT("b"), C.B);
		Obj->SetNumberField(TEXT("a"), C.A);
		return Obj;
	}

	inline FString MobilityName(const USceneComponent* Component)
	{
		switch (Component->GetMobility())
		{
		case EComponentMobility::Static: return TEXT("Static");
		case EComponentMobility::Stationary: return TEXT("Stationary");
		default: return TEXT("Movable");
		}
	}

	inline TSharedPtr<FJsonObject> BoundsJson(AActor* Actor)
	{
		// An actor with no primitive (an empty Actor, a bare light) is its location.
		FBox Bounds = Actor->GetComponentsBoundingBox(/*bNonColliding*/ true, /*bIncludeFromChildActors*/ true);
		const bool bFromComponents = Bounds.IsValid != 0;
		if (!bFromComponents)
		{
			Bounds = FBox(Actor->GetActorLocation(), Actor->GetActorLocation());
		}
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetObjectField(TEXT("origin"), MCPVec3ToJsonObject(Bounds.GetCenter()));
		Obj->SetObjectField(TEXT("extent"), MCPVec3ToJsonObject(Bounds.GetExtent()));
		Obj->SetObjectField(TEXT("min"), MCPVec3ToJsonObject(Bounds.Min));
		Obj->SetObjectField(TEXT("max"), MCPVec3ToJsonObject(Bounds.Max));
		Obj->SetStringField(TEXT("source"), bFromComponents ? TEXT("components") : TEXT("location"));
		return Obj;
	}

	/** One row per mesh component: every slot, its name and the material it renders with. */
	inline TArray<TSharedPtr<FJsonValue>> MaterialsJson(AActor* Actor)
	{
		TArray<UMeshComponent*> Meshes;
		Actor->GetComponents<UMeshComponent>(Meshes);
		Meshes.Sort([](const UMeshComponent& A, const UMeshComponent& B) { return A.GetName() < B.GetName(); });

		TArray<TSharedPtr<FJsonValue>> Rows;
		for (UMeshComponent* Mesh : Meshes)
		{
			if (!Mesh) continue;
			const TArray<FName> SlotNames = Mesh->GetMaterialSlotNames();
			TArray<TSharedPtr<FJsonValue>> Slots;
			for (int32 Index = 0; Index < Mesh->GetNumMaterials(); ++Index)
			{
				TSharedPtr<FJsonObject> Slot = MakeShared<FJsonObject>();
				Slot->SetNumberField(TEXT("index"), Index);
				Slot->SetStringField(TEXT("slotName"), SlotNames.IsValidIndex(Index) ? SlotNames[Index].ToString() : FString());
				UMaterialInterface* Material = Mesh->GetMaterial(Index);
				if (Material)
				{
					Slot->SetStringField(TEXT("material"), Material->GetPathName());
				}
				else
				{
					Slot->SetField(TEXT("material"), MakeShared<FJsonValueNull>());
				}
				// True when the component overrides the mesh asset's own material for this slot.
				Slot->SetBoolField(TEXT("overridden"),
					Mesh->OverrideMaterials.IsValidIndex(Index) && Mesh->OverrideMaterials[Index] != nullptr);
				Slots.Add(MakeShared<FJsonValueObject>(Slot));
			}
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("component"), Mesh->GetName());
			Row->SetStringField(TEXT("componentClass"), Mesh->GetClass()->GetName());
			Row->SetArrayField(TEXT("slots"), Slots);
			Rows.Add(MakeShared<FJsonValueObject>(Row));
		}
		return Rows;
	}

	/** One row per light component, with the fields its class has. */
	inline TArray<TSharedPtr<FJsonValue>> LightsJson(AActor* Actor)
	{
		TArray<ULightComponentBase*> Lights;
		Actor->GetComponents<ULightComponentBase>(Lights);
		Lights.Sort([](const ULightComponentBase& A, const ULightComponentBase& B) { return A.GetName() < B.GetName(); });

		TArray<TSharedPtr<FJsonValue>> Rows;
		for (ULightComponentBase* Base : Lights)
		{
			if (!Base) continue;
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("component"), Base->GetName());
			Row->SetStringField(TEXT("componentClass"), Base->GetClass()->GetName());
			Row->SetNumberField(TEXT("intensity"), Base->Intensity);
			// color is in the units spawn_light and set_light_properties take and
			// report, so a value read here can be written back unchanged.
			// lightColorSRGB is the stored FColor the details panel shows.
			const FLinearColor Linear = Base->GetLightColor();
			TSharedPtr<FJsonObject> Color = MakeShared<FJsonObject>();
			Color->SetNumberField(TEXT("r"), Linear.R * 255.0f);
			Color->SetNumberField(TEXT("g"), Linear.G * 255.0f);
			Color->SetNumberField(TEXT("b"), Linear.B * 255.0f);
			Row->SetObjectField(TEXT("color"), Color);
			Row->SetObjectField(TEXT("lightColorSRGB"), ColorJson(Base->LightColor));
			Row->SetBoolField(TEXT("castShadows"), Base->CastShadows != 0);
			Row->SetBoolField(TEXT("affectsWorld"), Base->bAffectsWorld != 0);
			Row->SetBoolField(TEXT("visible"), Base->IsVisible());
			Row->SetStringField(TEXT("mobility"), MobilityName(Base));

			if (const ULightComponent* Light = Cast<ULightComponent>(Base))
			{
				Row->SetBoolField(TEXT("useTemperature"), Light->bUseTemperature != 0);
				Row->SetNumberField(TEXT("temperature"), Light->Temperature);
			}
			if (const ULocalLightComponent* Local = Cast<ULocalLightComponent>(Base))
			{
				const UEnum* Units = StaticEnum<ELightUnits>();
				Row->SetStringField(TEXT("intensityUnits"),
					Units ? Units->GetNameStringByValue(static_cast<int64>(Local->IntensityUnits)) : FString());
				Row->SetNumberField(TEXT("attenuationRadius"), Local->AttenuationRadius);
			}
			if (const UPointLightComponent* Point = Cast<UPointLightComponent>(Base))
			{
				Row->SetNumberField(TEXT("sourceRadius"), Point->SourceRadius);
				Row->SetNumberField(TEXT("softSourceRadius"), Point->SoftSourceRadius);
				Row->SetNumberField(TEXT("sourceLength"), Point->SourceLength);
			}
			if (const USpotLightComponent* Spot = Cast<USpotLightComponent>(Base))
			{
				Row->SetNumberField(TEXT("innerConeAngle"), Spot->InnerConeAngle);
				Row->SetNumberField(TEXT("outerConeAngle"), Spot->OuterConeAngle);
			}
			if (const URectLightComponent* Rect = Cast<URectLightComponent>(Base))
			{
				Row->SetNumberField(TEXT("sourceWidth"), Rect->SourceWidth);
				Row->SetNumberField(TEXT("sourceHeight"), Rect->SourceHeight);
			}
			if (const UDirectionalLightComponent* Directional = Cast<UDirectionalLightComponent>(Base))
			{
				Row->SetNumberField(TEXT("lightSourceAngle"), Directional->LightSourceAngle);
			}
			// The direction the light points, which the actor rotation alone can
			// misstate for a light parented under a rotated component.
			Row->SetObjectField(TEXT("worldRotation"), MCPRotatorToJsonObject(Base->GetComponentRotation()));
			Rows.Add(MakeShared<FJsonValueObject>(Row));
		}
		return Rows;
	}
}

TSharedPtr<FJsonValue> FLevelHandlers::DescribeActors(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, {
		TEXT("actorLabels"), TEXT("labelPrefix"), TEXT("labelContains"), TEXT("tag"), TEXT("classFilter"),
		TEXT("folderPath"), TEXT("folderPathPrefix"), TEXT("matchSubclasses"),
		TEXT("includeBounds"), TEXT("includeMaterials"), TEXT("includeLights"),
		TEXT("startIndex"), TEXT("limit"), TEXT("world"), TEXT("pieInstance"),
	});

	FMCPBatchSelector Selector;
	if (TSharedPtr<FJsonValue> Err = MCPBatchReadSelector(Params, Selector)) return Err;
	if (!Selector.bAny)
	{
		return MCPError(TEXT("Pass at least one selector: actorLabels, labelPrefix, labelContains, tag, classFilter, folderPath or folderPathPrefix. List the labels first with level(get_world_outliner)."));
	}

	const bool bBounds = OptionalBool(Params, TEXT("includeBounds"), true);
	const bool bMaterials = OptionalBool(Params, TEXT("includeMaterials"), true);
	const bool bLights = OptionalBool(Params, TEXT("includeLights"), true);
	const int32 StartIndex = FMath::Max(0, OptionalInt(Params, TEXT("startIndex"), 0));
	const int32 Limit = FMath::Clamp(OptionalInt(Params, TEXT("limit"), 200), 1, 2000);

	const FString WorldScope = OptionalString(Params, TEXT("world"), TEXT("editor"));
	UWorld* World = ResolveWorldFromParams(Params, *WorldScope);
	if (!World) return MCPWorldUnavailableError(WorldScope);

	TArray<AActor*> Matched;
	MCPBatchCollectActors(World, Selector, Matched);
	Matched.RemoveAll([](const AActor* Actor) { return !IsValid(Actor) || Actor->IsA<AWorldSettings>(); });
	// Sorted by label so startIndex and limit cut the same rows on every call;
	// the path breaks ties between actors that share a label.
	Matched.Sort([](const AActor& A, const AActor& B)
	{
		const FString LabelA = A.GetActorLabel();
		const FString LabelB = B.GetActorLabel();
		return LabelA == LabelB ? A.GetPathName() < B.GetPathName() : LabelA < LabelB;
	});

	TArray<TSharedPtr<FJsonValue>> Rows;
	const int32 End = FMath::Min(Matched.Num(), StartIndex + Limit);
	for (int32 Index = StartIndex; Index < End; ++Index)
	{
		AActor* Actor = Matched[Index];
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("label"), Actor->GetActorLabel());
		Row->SetStringField(TEXT("path"), Actor->GetPathName());
		Row->SetStringField(TEXT("class"), Actor->GetClass()->GetName());
		Row->SetStringField(TEXT("folderPath"), MCPActorFolderPath(Actor));
		Row->SetObjectField(TEXT("location"), MCPVec3ToJsonObject(Actor->GetActorLocation()));
		Row->SetObjectField(TEXT("rotation"), MCPRotatorToJsonObject(Actor->GetActorRotation()));
		Row->SetObjectField(TEXT("scale"), MCPVec3ToJsonObject(Actor->GetActorScale3D()));
		if (bBounds) Row->SetObjectField(TEXT("bounds"), MCPDescribeActors::BoundsJson(Actor));
		if (bMaterials) Row->SetArrayField(TEXT("materials"), MCPDescribeActors::MaterialsJson(Actor));
		if (bLights) Row->SetArrayField(TEXT("lights"), MCPDescribeActors::LightsJson(Actor));
		Rows.Add(MakeShared<FJsonValueObject>(Row));
	}

	auto Result = MCPSuccess();
	Result->SetArrayField(TEXT("actors"), Rows);
	Result->SetNumberField(TEXT("count"), Rows.Num());
	Result->SetNumberField(TEXT("total"), Matched.Num());
	Result->SetNumberField(TEXT("startIndex"), StartIndex);
	Result->SetBoolField(TEXT("truncated"), End < Matched.Num());
	const TArray<FString> Missing = MCPBatchMissingLabels(Selector, Matched);
	if (Missing.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> MissingJson;
		for (const FString& Label : Missing) MissingJson.Add(MakeShared<FJsonValueString>(Label));
		Result->SetArrayField(TEXT("missingLabels"), MissingJson);
	}
	Result->SetStringField(TEXT("world"), World->IsGameWorld() ? TEXT("pie") : TEXT("editor"));
	return MCPResult(Result);
}
