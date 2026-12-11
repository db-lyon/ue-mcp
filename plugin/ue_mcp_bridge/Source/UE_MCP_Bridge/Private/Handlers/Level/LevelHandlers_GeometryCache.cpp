// Geometry Cache components (#2089). Writing GeometryCache as a property leaves
// the component with no tracks loaded: duration 0, zero bounds, nothing drawn.
// SetGeometryCache is what loads them, so these go through it and read the
// state back. GeometryCache is not linked; its UFUNCTIONs are called by name.

#include "LevelHandlers.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "HandlerWorld.h"
#include "HandlerActorResolve.h"

#include "Components/PrimitiveComponent.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "GameFramework/Actor.h"
#include "ScopedTransaction.h"

namespace MCPGeometryCacheComponent
{
	UClass* ComponentClass() { return FindObject<UClass>(nullptr, TEXT("/Script/GeometryCache.GeometryCacheComponent")); }
	UClass* CacheClass() { return FindObject<UClass>(nullptr, TEXT("/Script/GeometryCache.GeometryCache")); }

	/** Call a UFUNCTION taking at most one argument, writing Arg into its first
	 *  parameter, and copy its return value into OutReturn when given. */
	bool Call(UObject* Target, const TCHAR* Name, const void* Arg, void* OutReturn)
	{
		UFunction* Func = Target ? Target->FindFunction(FName(Name)) : nullptr;
		if (!Func) return false;
		uint8* Buffer = (uint8*)FMemory_Alloca(FMath::Max<int32>(Func->ParmsSize, 1));
		FMemory::Memzero(Buffer, FMath::Max<int32>(Func->ParmsSize, 1));
		Func->InitializeStruct(Buffer);
		FProperty* Return = Func->GetReturnProperty();
		for (TFieldIterator<FProperty> It(Func); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			if (*It == Return) continue;
			if (Arg) It->CopyCompleteValue(It->ContainerPtrToValuePtr<void>(Buffer), Arg);
			break;
		}
		Target->ProcessEvent(Func, Buffer);
		if (Return && OutReturn) Return->CopyCompleteValue(OutReturn, Return->ContainerPtrToValuePtr<void>(Buffer));
		Func->DestroyStruct(Buffer);
		return true;
	}

	UObject* CacheOf(UActorComponent* Comp)
	{
		if (const FObjectPropertyBase* P = CastField<FObjectPropertyBase>(Comp->GetClass()->FindPropertyByName(TEXT("GeometryCache"))))
		{
			return P->GetObjectPropertyValue_InContainer(Comp);
		}
		return nullptr;
	}

	TSharedPtr<FJsonObject> State(AActor* Actor, UActorComponent* Comp)
	{
		auto Out = MakeShared<FJsonObject>();
		Out->SetStringField(TEXT("actorLabel"), Actor->GetActorLabel());
		Out->SetStringField(TEXT("actorPath"), Actor->GetPathName());
		Out->SetStringField(TEXT("componentName"), Comp->GetName());
		UObject* Cache = CacheOf(Comp);
		Out->SetStringField(TEXT("geometryCache"), Cache ? Cache->GetPathName() : FString());
		float Duration = 0.f;
		int32 Frames = 0, Tracks = 0;
		Call(Comp, TEXT("GetDuration"), nullptr, &Duration);
		Call(Comp, TEXT("GetNumberOfFrames"), nullptr, &Frames);
		Call(Comp, TEXT("GetNumberOfTracks"), nullptr, &Tracks);
		Out->SetNumberField(TEXT("duration"), Duration);
		Out->SetNumberField(TEXT("frameCount"), Frames);
		Out->SetNumberField(TEXT("trackCount"), Tracks);
		bool bPlaying = false, bLooping = false;
		float Speed = 0.f, Offset = 0.f;
		Call(Comp, TEXT("IsPlaying"), nullptr, &bPlaying);
		Call(Comp, TEXT("IsLooping"), nullptr, &bLooping);
		Call(Comp, TEXT("GetPlaybackSpeed"), nullptr, &Speed);
		Call(Comp, TEXT("GetStartTimeOffset"), nullptr, &Offset);
		Out->SetBoolField(TEXT("playing"), bPlaying);
		Out->SetBoolField(TEXT("looping"), bLooping);
		Out->SetNumberField(TEXT("playbackSpeed"), Speed);
		Out->SetNumberField(TEXT("startTimeOffset"), Offset);
		if (const UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Comp))
		{
			Out->SetObjectField(TEXT("boundsExtent"), MCPVec3ToJsonObject(Prim->Bounds.BoxExtent));
			Out->SetNumberField(TEXT("boundsRadius"), Prim->Bounds.SphereRadius);
		}
		return Out;
	}

	UActorComponent* FindComponent(AActor* Actor, const FString& Name, TSharedPtr<FJsonValue>& OutError)
	{
		UClass* Class = ComponentClass();
		if (!Class) { OutError = MCPPluginUnavailableError(TEXT("Geometry Cache"), TEXT("GeometryCache")); return nullptr; }
		TArray<UActorComponent*> Found;
		for (UActorComponent* C : Actor->GetComponents())
		{
			if (C && C->IsA(Class) && (Name.IsEmpty() || C->GetName().Equals(Name, ESearchCase::IgnoreCase))) Found.Add(C);
		}
		if (Found.Num() == 1) return Found[0];
		if (Found.Num() == 0)
		{
			OutError = MCPError(FString::Printf(TEXT("Actor '%s' has no GeometryCacheComponent%s. Place a GeometryCacheActor, or add the component first."),
				*Actor->GetActorLabel(), Name.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" named '%s'"), *Name)));
			return nullptr;
		}
		TArray<FString> Names;
		for (UActorComponent* C : Found) Names.Add(C->GetName());
		OutError = MCPError(FString::Printf(TEXT("Actor '%s' has %d GeometryCacheComponents; pass componentName: [%s]."), *Actor->GetActorLabel(), Found.Num(), *FString::Join(Names, TEXT(", "))));
		return nullptr;
	}
}

TSharedPtr<FJsonValue> FLevelHandlers::GetGeometryCacheState(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPGeometryCacheComponent;
	const FString ComponentName = OptionalString(Params, TEXT("componentName"));
	REQUIRE_EDITOR_WORLD(World);
	TSharedPtr<FJsonValue> Error;
	AActor* Actor = MCPResolveActor(World, Params, Error);
	if (!Actor) return Error;
	UActorComponent* Comp = FindComponent(Actor, ComponentName, Error);
	if (!Comp) return Error;
	auto Result = State(Actor, Comp);
	Result->SetBoolField(TEXT("success"), true);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FLevelHandlers::SetGeometryCache(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPGeometryCacheComponent;
	MCPReadParamsAhead(Params, { TEXT("actorLabel"), TEXT("actorPath"), TEXT("componentName"), TEXT("geometryCachePath"), TEXT("looping"), TEXT("playbackSpeed"), TEXT("startTimeOffset"), TEXT("playing") });
	FString CachePath;
	if (auto Err = RequireString(Params, TEXT("geometryCachePath"), CachePath)) return Err;
	const FString ComponentName = OptionalString(Params, TEXT("componentName"));
	bool bLooping = false, bPlaying = false;
	const bool bHasLooping = TryGetBoolParam(Params, TEXT("looping"), bLooping);
	const bool bHasPlaying = TryGetBoolParam(Params, TEXT("playing"), bPlaying);
	double Speed = 0, Offset = 0;
	const bool bHasSpeed = TryGetNumberParam(Params, TEXT("playbackSpeed"), Speed);
	const bool bHasOffset = TryGetNumberParam(Params, TEXT("startTimeOffset"), Offset);
	if ((bHasSpeed && !FMath::IsFinite(Speed)) || (bHasOffset && !FMath::IsFinite(Offset))) return MCPError(TEXT("playbackSpeed and startTimeOffset must be finite"));

	REQUIRE_EDITOR_WORLD(World);
	TSharedPtr<FJsonValue> Error;
	AActor* Actor = MCPResolveActor(World, Params, Error);
	if (!Actor) return Error;
	UActorComponent* Comp = FindComponent(Actor, ComponentName, Error);
	if (!Comp) return Error;

	UClass* Class = CacheClass();
	UObject* Cache = nullptr;
	if (!CachePath.Equals(TEXT("none"), ESearchCase::IgnoreCase))
	{
		Cache = MCPLoadAssetObject(CachePath);
		if (!Cache) return MCPAssetLoadError(CachePath, TEXT("GeometryCache"));
		if (!Class || !Cache->IsA(Class)) return MCPAssetWrongTypeError(CachePath, Cache, TEXT("GeometryCache"));
	}

	UObject* Previous = CacheOf(Comp);
	FScopedTransaction Transaction(NSLOCTEXT("UEMCP", "SetGeometryCache", "Set Geometry Cache"));
	Actor->Modify();
	Comp->Modify();
	bool bAccepted = false;
	if (!Call(Comp, TEXT("SetGeometryCache"), &Cache, &bAccepted)) return MCPError(TEXT("This engine's GeometryCacheComponent has no SetGeometryCache"));
	if (bHasLooping) Call(Comp, TEXT("SetLooping"), &bLooping, nullptr);
	if (bHasSpeed) { const float F = (float)Speed; Call(Comp, TEXT("SetPlaybackSpeed"), &F, nullptr); }
	if (bHasOffset) { const float F = (float)Offset; Call(Comp, TEXT("SetStartTimeOffset"), &F, nullptr); }
	if (bHasPlaying) Call(Comp, bPlaying ? TEXT("Play") : TEXT("Stop"), nullptr, nullptr);
	if (USceneComponent* Scene = Cast<USceneComponent>(Comp)) Scene->UpdateBounds();
	if (UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Comp)) Prim->MarkRenderStateDirty();
	Actor->MarkPackageDirty();

	auto Result = State(Actor, Comp);
	Result->SetBoolField(TEXT("success"), true);
	Result->SetBoolField(TEXT("changed"), bAccepted || Previous != Cache);
	if (Previous == Cache && !bHasLooping && !bHasSpeed && !bHasOffset && !bHasPlaying) MCPSetExisted(Result); else MCPSetUpdated(Result);
	Result->SetStringField(TEXT("previousGeometryCache"), Previous ? Previous->GetPathName() : FString());
	if (Cache && Result->GetNumberField(TEXT("trackCount")) == 0)
	{
		Result->SetStringField(TEXT("warning"), TEXT("The component holds the cache but reports no tracks; the cache asset may be empty or failed to import."));
	}
	auto Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("actorPath"), Actor->GetPathName());
	Payload->SetStringField(TEXT("componentName"), Comp->GetName());
	Payload->SetStringField(TEXT("geometryCachePath"), Previous ? Previous->GetPathName() : TEXT("none"));
	MCPSetRollback(Result, TEXT("set_geometry_cache_component"), Payload);
	return MCPResult(Result);
}
