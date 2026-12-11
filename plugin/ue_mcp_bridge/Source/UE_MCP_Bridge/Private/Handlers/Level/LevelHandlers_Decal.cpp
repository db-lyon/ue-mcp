// Placing a decal. Registration stays in LevelHandlers.cpp.

#include "LevelHandlers.h"
#include "LevelSpawnFinalize.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "Engine/World.h"
#include "Engine/DecalActor.h"
#include "Components/DecalComponent.h"
#include "Materials/MaterialInterface.h"

// #1861: a decal actor with a material, half extents, transform and, in a play
// world, a lifetime: what GameplayStatics::SpawnDecalAtLocation does, with the
// placement reported back instead of a fire-and-forget spawn.
TSharedPtr<FJsonValue> FLevelHandlers::SpawnDecal(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, {
		TEXT("material"), TEXT("label"), TEXT("onConflict"), TEXT("location"), TEXT("rotation"), TEXT("decalSize"),
		TEXT("sortOrder"), TEXT("lifeSpan"), TEXT("world"), TEXT("pieInstance"),
	});

	FString MaterialPath;
	if (auto Err = RequireString(Params, TEXT("material"), MaterialPath)) return Err;

	const FString WorldScope = OptionalString(Params, TEXT("world"), TEXT("editor"));
	UWorld* World = ResolveWorldFromParams(Params, *WorldScope);
	if (!World)
	{
		return WorldScope.Equals(TEXT("editor"), ESearchCase::IgnoreCase)
			? MCPError(MCPEditorWorldUnavailableMessage())
			: MCPWorldUnavailableError(WorldScope);
	}
	const bool bPlayWorld = World->IsGameWorld();

	const double LifeSpan = OptionalNumber(Params, TEXT("lifeSpan"), 0.0);
	if (LifeSpan < 0.0)
	{
		return MCPError(TEXT("lifeSpan must be 0 (the decal stays) or a positive number of seconds"));
	}
	if (LifeSpan > 0.0 && !bPlayWorld)
	{
		return MCPError(TEXT("lifeSpan counts down only in a running game: pass world='pie' to place a decal that fades out, or omit lifeSpan to place one that stays in the editor world"));
	}

	const FVector DecalSize = OptionalVec3(Params, TEXT("decalSize"), FVector(128.0, 256.0, 256.0));
	if (DecalSize.X <= 0.0 || DecalSize.Y <= 0.0 || DecalSize.Z <= 0.0)
	{
		return MCPError(FString::Printf(TEXT("decalSize holds half extents and every axis must be positive; got %s"), *DecalSize.ToString()));
	}

	UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, *MaterialPath);
	if (!Material)
	{
		return MCPError(FString::Printf(TEXT("Material not found: %s. Pass the asset path of a material or material instance (asset(search) finds one)"), *MaterialPath));
	}

	const FString Label = OptionalString(Params, TEXT("label"));
	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));
	if (auto Existing = MCPCheckActorLabelExists(World, Label, OnConflict, TEXT("Decal")))
	{
		return Existing;
	}

	const FVector Location = OptionalVec3(Params, TEXT("location"));
	// A decal projects along its local X axis; pitch -90 projects straight down
	// onto the ground, the same default SpawnDecalAtLocation's callers use.
	const FRotator Rotation = HasParam(Params, TEXT("rotation"))
		? OptionalRotator(Params, TEXT("rotation"))
		: FRotator(-90.0, 0.0, 0.0);

	ADecalActor* Decal = World->SpawnActor<ADecalActor>(ADecalActor::StaticClass(), FTransform(Rotation, Location));
	if (!Decal || !Decal->GetDecal())
	{
		return MCPError(TEXT("The engine refused to spawn the decal actor; the output log names the cause"));
	}
	UDecalComponent* Component = Decal->GetDecal();
	// Keep the rotator as given: the spawn transform goes through a quaternion,
	// which turns pitch -90 into a gimbal-equivalent rotator.
	Decal->SetActorRelativeRotation(Rotation);
	Component->SetDecalMaterial(Material);
	Component->DecalSize = DecalSize;
	if (HasParam(Params, TEXT("sortOrder")))
	{
		Component->SetSortOrder(OptionalInt(Params, TEXT("sortOrder"), 0));
	}
	if (LifeSpan > 0.0)
	{
		// Fades over the last quarter, then destroys the actor.
		const float Fade = (float)LifeSpan * 0.25f;
		Component->SetFadeOut((float)LifeSpan - Fade, Fade, true);
	}
	Component->MarkRenderStateDirty();

	if (!Label.IsEmpty())
	{
		Decal->SetActorLabel(Label);
	}
	MCPSpawnFinalize::FinishEditorSpawn(Decal);

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("actorLabel"), Decal->GetActorLabel());
	Result->SetStringField(TEXT("actorPath"), Decal->GetPathName());
	Result->SetStringField(TEXT("world"), MCPDescribeWorldType(World));
	Result->SetStringField(TEXT("material"), Material->GetPathName());
	Result->SetObjectField(TEXT("decalSize"), MCPVec3ToJsonObject(Component->DecalSize));
	Result->SetObjectField(TEXT("location"), MCPVec3ToJsonObject(Decal->GetActorLocation()));
	Result->SetObjectField(TEXT("rotation"), MCPRotatorToJsonObject(Decal->GetRootComponent()->GetRelativeRotation()));
	Result->SetNumberField(TEXT("sortOrder"), Component->SortOrder);
	Result->SetNumberField(TEXT("lifeSpan"), LifeSpan);

	if (!bPlayWorld)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("actorPath"), Decal->GetPathName());
		MCPSetRollback(Result, TEXT("delete_actor"), Payload);
	}
	return MCPResult(Result);
}
