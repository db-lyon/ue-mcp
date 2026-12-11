// level(audit_instance_ground_contact) (#1823): how deep instanced static mesh
// instances (ISM, HISM, PCG partition output) sit below the ground. Samples
// instances per mesh, traces the ground under each one, and compares the
// ground height with the instance's pivot and its scaled mesh bounds.
//
// Translation-unit partition of FLevelHandlers; registration lives in
// LevelHandlers.cpp.

#include "LevelHandlers.h"
#include "HandlerUtils.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "LandscapeProxy.h"

namespace
{
	struct FMCPGroundSample
	{
		double PivotDepth = 0.0;
		double VisibleFraction = 1.0;
		bool bBuried = false;
		FVector Location = FVector::ZeroVector;
		FString Actor;
	};

	struct FMCPGroundGroup
	{
		FString Mesh;
		int32 Instances = 0;
		int32 NoGround = 0;
		TArray<FMCPGroundSample> Samples;
	};

	double MCPGroundPercentile(TArray<double> Values, double P)
	{
		if (Values.Num() == 0) return 0.0;
		Values.Sort();
		const int32 Index = FMath::Clamp(FMath::CeilToInt(P * Values.Num()) - 1, 0, Values.Num() - 1);
		return Values[Index];
	}
}

TSharedPtr<FJsonValue> FLevelHandlers::AuditInstanceGroundContact(const TSharedPtr<FJsonObject>& Params)
{
	UWorld* World = ResolveWorldFromParams(Params, TEXT("editor"));
	MCPReadParamsAhead(Params, { TEXT("meshContains"), TEXT("samplesPerMesh"), TEXT("landscapeOnly"), TEXT("traceHeight"), TEXT("worstCount") });
	const FString MeshContains = OptionalString(Params, TEXT("meshContains"));
	const int32 SamplesPerMesh = FMath::Clamp(OptionalInt(Params, TEXT("samplesPerMesh"), 200), 1, 100000);
	const bool bLandscapeOnly = OptionalBool(Params, TEXT("landscapeOnly"), true);
	const double TraceHeight = FMath::Max(100.0, OptionalNumber(Params, TEXT("traceHeight"), 100000.0));
	const int32 WorstCount = FMath::Clamp(OptionalInt(Params, TEXT("worstCount"), 3), 0, 50);
	if (!World) return MCPError(TEXT("No world available"));

	TMap<FString, FMCPGroundGroup> Groups;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MCPGroundContact), /*bTraceComplex=*/true);
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		TArray<UInstancedStaticMeshComponent*> Comps;
		It->GetComponents(Comps);
		for (UInstancedStaticMeshComponent* ISM : Comps)
		{
			UStaticMesh* Mesh = ISM->GetStaticMesh();
			if (!Mesh) continue;
			const FString MeshPath = Mesh->GetPathName();
			if (!MeshContains.IsEmpty() && !MeshPath.Contains(MeshContains)) continue;
			FMCPGroundGroup& Group = Groups.FindOrAdd(MeshPath);
			Group.Mesh = MeshPath;
			const int32 Count = ISM->GetInstanceCount();
			Group.Instances += Count;
			const FBox LocalBox = Mesh->GetBoundingBox();
			const int32 Budget = SamplesPerMesh - Group.Samples.Num() - Group.NoGround;
			if (Budget <= 0 || Count == 0) continue;
			const int32 Step = FMath::Max(1, Count / Budget);
			for (int32 i = 0; i < Count && (Group.Samples.Num() + Group.NoGround) < SamplesPerMesh; i += Step)
			{
				FTransform T;
				if (!ISM->GetInstanceTransform(i, T, /*bWorldSpace=*/true)) continue;
				const FVector P = T.GetLocation();
				// A multi trace stops at the first blocking hit, which is often the instance itself, so trace
				// again past every hit that is not ground, ignoring what it hit, until ground or nothing.
				FCollisionQueryParams PointQuery = Query;
				PointQuery.AddIgnoredComponent(ISM);
				PointQuery.AddIgnoredActor(*It);
				bool bGround = false;
				double GroundZ = 0.0;
				for (int32 Attempt = 0; Attempt < 32; ++Attempt)
				{
					FHitResult Hit;
					if (!World->LineTraceSingleByChannel(Hit, P + FVector(0, 0, TraceHeight), P - FVector(0, 0, TraceHeight), ECC_Visibility, PointQuery)) break;
					const AActor* HitActor = Hit.GetActor();
					const bool bInstanced = Cast<UInstancedStaticMeshComponent>(Hit.GetComponent()) != nullptr;
					if (bInstanced || (bLandscapeOnly && !Cast<ALandscapeProxy>(HitActor)))
					{
						if (UPrimitiveComponent* Skip = Hit.GetComponent()) PointQuery.AddIgnoredComponent(Skip);
						else break;
						continue;
					}
					GroundZ = Hit.ImpactPoint.Z;
					bGround = true;
					break;
				}
				if (!bGround) { ++Group.NoGround; continue; }
				const FBox WorldBox = LocalBox.TransformBy(T);
				FMCPGroundSample S;
				S.PivotDepth = GroundZ - P.Z;
				const double Height = FMath::Max(WorldBox.Max.Z - WorldBox.Min.Z, KINDA_SMALL_NUMBER);
				S.VisibleFraction = FMath::Clamp((WorldBox.Max.Z - GroundZ) / Height, 0.0, 1.0);
				S.bBuried = WorldBox.Max.Z < GroundZ;
				S.Location = P;
				S.Actor = It->GetActorLabel();
				Group.Samples.Add(S);
			}
		}
	}

	TArray<FMCPGroundGroup*> Sorted;
	for (TPair<FString, FMCPGroundGroup>& Pair : Groups) Sorted.Add(&Pair.Value);
	Sorted.Sort([](const FMCPGroundGroup& A, const FMCPGroundGroup& B) { return A.Mesh < B.Mesh; });
	TArray<TSharedPtr<FJsonValue>> Rows;
	int32 TotalSampled = 0, TotalBuried = 0;
	for (FMCPGroundGroup* G : Sorted)
	{
		TSharedPtr<FJsonObject> R = MakeShared<FJsonObject>();
		R->SetStringField(TEXT("mesh"), G->Mesh);
		R->SetNumberField(TEXT("instances"), G->Instances);
		R->SetNumberField(TEXT("sampled"), G->Samples.Num());
		R->SetNumberField(TEXT("noGround"), G->NoGround);
		TArray<double> Depths;
		double VisibleSum = 0.0;
		int32 Buried = 0;
		for (const FMCPGroundSample& S : G->Samples)
		{
			Depths.Add(S.PivotDepth);
			VisibleSum += S.VisibleFraction;
			Buried += S.bBuried ? 1 : 0;
		}
		TotalSampled += G->Samples.Num();
		TotalBuried += Buried;
		if (G->Samples.Num() > 0)
		{
			R->SetNumberField(TEXT("pivotDepthMedian"), MCPGroundPercentile(Depths, 0.5));
			R->SetNumberField(TEXT("pivotDepthP90"), MCPGroundPercentile(Depths, 0.9));
			R->SetNumberField(TEXT("pivotDepthMax"), MCPGroundPercentile(Depths, 1.0));
			R->SetNumberField(TEXT("fullyBuriedShare"), static_cast<double>(Buried) / G->Samples.Num());
			R->SetNumberField(TEXT("meanVisibleFraction"), VisibleSum / G->Samples.Num());
			TArray<FMCPGroundSample> Worst = G->Samples;
			Worst.Sort([](const FMCPGroundSample& A, const FMCPGroundSample& B) { return A.PivotDepth > B.PivotDepth; });
			TArray<TSharedPtr<FJsonValue>> WorstRows;
			for (int32 i = 0; i < FMath::Min(WorstCount, Worst.Num()); ++i)
			{
				TSharedPtr<FJsonObject> W = MakeShared<FJsonObject>();
				W->SetStringField(TEXT("actor"), Worst[i].Actor);
				W->SetObjectField(TEXT("location"), MCPVec3ToJsonObject(Worst[i].Location));
				W->SetNumberField(TEXT("pivotDepth"), Worst[i].PivotDepth);
				W->SetNumberField(TEXT("visibleFraction"), Worst[i].VisibleFraction);
				WorstRows.Add(MakeShared<FJsonValueObject>(W));
			}
			R->SetArrayField(TEXT("deepest"), WorstRows);
		}
		Rows.Add(MakeShared<FJsonValueObject>(R));
	}

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	Result->SetStringField(TEXT("world"), World->IsGameWorld() ? TEXT("pie") : TEXT("editor"));
	Result->SetStringField(TEXT("ground"), bLandscapeOnly ? TEXT("landscape") : TEXT("first hit that is not an instanced mesh"));
	Result->SetStringField(TEXT("depthConvention"), TEXT("pivotDepth = ground Z - pivot Z: positive is below ground; visibleFraction is the share of the scaled mesh bounds above ground"));
	Result->SetNumberField(TEXT("meshes"), Rows.Num());
	Result->SetNumberField(TEXT("sampled"), TotalSampled);
	Result->SetNumberField(TEXT("fullyBuried"), TotalBuried);
	Result->SetArrayField(TEXT("groups"), Rows);
	return MCPResult(Result);
}
