// editor(snapshot_actor_hierarchy) (#2002): an actor's bones, its child actors
// and the collision of every primitive on both, read inside one game-thread
// call, so they all describe the same frame. Reading them in separate calls
// lets a ragdoll move (or the actor be destroyed) between the reads.
//
// Translation-unit partition of FEditorHandlers; registration lives in
// EditorHandlers.cpp.

#include "EditorHandlers.h"
#include "HandlerUtils.h"

#include "Components/ChildActorComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace
{
	const TCHAR* MCPSnapshotResponseName(ECollisionResponse R)
	{
		switch (R)
		{
		case ECR_Ignore: return TEXT("Ignore");
		case ECR_Overlap: return TEXT("Overlap");
		default: return TEXT("Block");
		}
	}

	const TCHAR* MCPSnapshotEnabledName(ECollisionEnabled::Type E)
	{
		switch (E)
		{
		case ECollisionEnabled::NoCollision: return TEXT("NoCollision");
		case ECollisionEnabled::QueryOnly: return TEXT("QueryOnly");
		case ECollisionEnabled::PhysicsOnly: return TEXT("PhysicsOnly");
		case ECollisionEnabled::QueryAndPhysics: return TEXT("QueryAndPhysics");
		default: return TEXT("Other");
		}
	}

	TSharedPtr<FJsonObject> MCPSnapshotCollision(const UPrimitiveComponent* Prim)
	{
		TSharedPtr<FJsonObject> C = MakeShared<FJsonObject>();
		C->SetStringField(TEXT("component"), Prim->GetName());
		C->SetStringField(TEXT("class"), Prim->GetClass()->GetName());
		C->SetStringField(TEXT("collisionEnabled"), MCPSnapshotEnabledName(Prim->GetCollisionEnabled()));
		C->SetStringField(TEXT("profile"), Prim->GetCollisionProfileName().ToString());
		UCollisionProfile* Profiles = UCollisionProfile::Get();
		C->SetStringField(TEXT("objectType"), Profiles->ReturnChannelNameFromContainerIndex(Prim->GetCollisionObjectType()).ToString());
		C->SetBoolField(TEXT("simulatingPhysics"), Prim->IsSimulatingPhysics());
		TSharedPtr<FJsonObject> Responses = MakeShared<FJsonObject>();
		for (int32 Channel = 0; Channel < ECC_MAX; ++Channel)
		{
			const FName Name = Profiles->ReturnChannelNameFromContainerIndex(Channel);
			if (Name.IsNone() || Name.ToString().StartsWith(TEXT("ECC_"))) continue;
			Responses->SetStringField(Name.ToString(), MCPSnapshotResponseName(Prim->GetCollisionResponseToChannel(static_cast<ECollisionChannel>(Channel))));
		}
		C->SetObjectField(TEXT("responses"), Responses);
		return C;
	}

	void MCPSnapshotCollisionOf(const AActor* Actor, TArray<TSharedPtr<FJsonValue>>& Out)
	{
		TArray<UPrimitiveComponent*> Prims;
		Actor->GetComponents(Prims);
		for (const UPrimitiveComponent* Prim : Prims)
		{
			TSharedPtr<FJsonObject> C = MCPSnapshotCollision(Prim);
			C->SetStringField(TEXT("actor"), Actor->GetActorLabel());
			Out.Add(MakeShared<FJsonValueObject>(C));
		}
	}
}

TSharedPtr<FJsonValue> FEditorHandlers::SnapshotActorHierarchy(const TSharedPtr<FJsonObject>& Params)
{
	UWorld* World = ResolveWorldFromParams(Params, TEXT("auto"));
	HasParam(Params, TEXT("actorLabel"));
	HasParam(Params, TEXT("actorPath"));
	MCPReadParamsAhead(Params, { TEXT("bones"), TEXT("includeChildActors"), TEXT("includeCollision"), TEXT("componentName") });
	const bool bChildren = OptionalBool(Params, TEXT("includeChildActors"), true);
	const bool bCollision = OptionalBool(Params, TEXT("includeCollision"), true);
	const FString ComponentName = OptionalString(Params, TEXT("componentName"));
	TArray<FName> Bones;
	const TArray<TSharedPtr<FJsonValue>>* BoneValues = nullptr;
	if (TryGetArrayParam(Params, TEXT("bones"), BoneValues) && BoneValues)
	{
		for (const TSharedPtr<FJsonValue>& V : *BoneValues) Bones.Add(FName(*V->AsString()));
	}
	if (!World) return MCPError(TEXT("No world available"));

	FMCPActorSelector Sel;
	Sel.Match = EMCPActorMatch::LabelNameOrPath;
	Sel.WorldLabel = World->IsGameWorld() ? TEXT("PIE") : TEXT("editor");
	TSharedPtr<FJsonValue> ActorErr;
	AActor* Actor = MCPResolveActor(World, Params, ActorErr, Sel);
	if (!Actor) return ActorErr;

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	Result->SetStringField(TEXT("actor"), Actor->GetActorLabel());
	Result->SetStringField(TEXT("actorPath"), Actor->GetPathName());
	Result->SetStringField(TEXT("world"), World->IsGameWorld() ? TEXT("pie") : TEXT("editor"));
	Result->SetNumberField(TEXT("worldTimeSeconds"), World->GetTimeSeconds());
	Result->SetNumberField(TEXT("frame"), static_cast<double>(GFrameCounter));
	Result->SetObjectField(TEXT("actorLocation"), MCPVec3ToJsonObject(Actor->GetActorLocation()));

	// Every bone or socket is read from the first matching skeletal mesh.
	USkeletalMeshComponent* Mesh = nullptr;
	TArray<USkeletalMeshComponent*> Meshes;
	Actor->GetComponents(Meshes);
	for (USkeletalMeshComponent* M : Meshes)
	{
		if (ComponentName.IsEmpty() || M->GetName().Equals(ComponentName, ESearchCase::IgnoreCase)) { Mesh = M; break; }
	}
	if (Mesh)
	{
		Result->SetStringField(TEXT("meshComponent"), Mesh->GetName());
		Result->SetBoolField(TEXT("simulatingPhysics"), Mesh->IsSimulatingPhysics());
		TArray<FName> Names = Bones;
		if (Names.Num() == 0)
		{
			const int32 Num = FMath::Min(Mesh->GetNumBones(), 300);
			for (int32 i = 0; i < Num; ++i) Names.Add(Mesh->GetBoneName(i));
		}
		TArray<TSharedPtr<FJsonValue>> BoneRows;
		TArray<FString> Missing;
		for (const FName& Name : Names)
		{
			if (!Mesh->DoesSocketExist(Name)) { Missing.Add(Name.ToString()); continue; }
			const FTransform T = Mesh->GetSocketTransform(Name, RTS_World);
			TSharedPtr<FJsonObject> B = MakeShared<FJsonObject>();
			B->SetStringField(TEXT("name"), Name.ToString());
			B->SetObjectField(TEXT("location"), MCPVec3ToJsonObject(T.GetLocation()));
			B->SetObjectField(TEXT("rotation"), MCPRotatorToJsonObject(T.Rotator()));
			BoneRows.Add(MakeShared<FJsonValueObject>(B));
		}
		Result->SetArrayField(TEXT("bones"), BoneRows);
		if (Missing.Num() > 0) Result->SetArrayField(TEXT("bonesNotFound"), MCPStringListToJson(Missing));
	}

	TArray<TSharedPtr<FJsonValue>> Collision;
	if (bCollision) MCPSnapshotCollisionOf(Actor, Collision);

	if (bChildren)
	{
		TArray<UChildActorComponent*> ChildComps;
		Actor->GetComponents(ChildComps);
		TArray<TSharedPtr<FJsonValue>> Children;
		for (UChildActorComponent* CAC : ChildComps)
		{
			TSharedPtr<FJsonObject> C = MakeShared<FJsonObject>();
			C->SetStringField(TEXT("component"), CAC->GetName());
			const FName Socket = CAC->GetAttachSocketName();
			USceneComponent* Parent = CAC->GetAttachParent();
			C->SetStringField(TEXT("attachSocket"), Socket.ToString());
			C->SetStringField(TEXT("attachParent"), Parent ? Parent->GetName() : TEXT(""));
			C->SetStringField(TEXT("childActorClass"), CAC->GetChildActorClass() ? CAC->GetChildActorClass()->GetName() : TEXT(""));
			AActor* Child = CAC->GetChildActor();
			if (Child)
			{
				C->SetStringField(TEXT("childActor"), Child->GetActorLabel());
				C->SetStringField(TEXT("childActorPath"), Child->GetPathName());
				const FVector ChildLoc = Child->GetActorLocation();
				C->SetObjectField(TEXT("location"), MCPVec3ToJsonObject(ChildLoc));
				if (Parent)
				{
					const FVector SocketLoc = Socket.IsNone() ? Parent->GetComponentLocation() : Parent->GetSocketLocation(Socket);
					C->SetObjectField(TEXT("socketLocation"), MCPVec3ToJsonObject(SocketLoc));
					C->SetNumberField(TEXT("distanceToSocket"), FVector::Dist(ChildLoc, SocketLoc));
				}
				if (bCollision) MCPSnapshotCollisionOf(Child, Collision);
			}
			Children.Add(MakeShared<FJsonValueObject>(C));
		}
		Result->SetArrayField(TEXT("childActors"), Children);
	}
	if (bCollision) Result->SetArrayField(TEXT("collision"), Collision);
	return MCPResult(Result);
}
