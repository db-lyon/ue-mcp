#pragma once

// PhysicsAsset lookups and body geometry shared by the animation physics asset
// actions: shape readback and writes (#1990), the fit check against the skin,
// adding a body, and the body overlay capture (#2177).

#include "CoreMinimal.h"
#include "HandlerUtils.h"
#include "HandlerSkinSection.h"

#include "Engine/SkeletalMesh.h"
#include "PhysicsEngine/AggregateGeom.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/PhysicsAsset.h"

namespace MCPPhysicsAssetGeometry
{
	/**
	 * The PhysicsAsset at Path, or the one assigned to the SkeletalMesh there. OutMesh
	 * is MeshOverride when given, else the mesh at Path, else the asset's preview
	 * mesh; it can be null when none of those exists.
	 */
	inline TSharedPtr<FJsonValue> ResolveAssetAndMesh(const FString& Path, const FString& MeshOverride, UPhysicsAsset*& OutAsset, USkeletalMesh*& OutMesh)
	{
		OutAsset = nullptr;
		OutMesh = nullptr;
		UObject* Loaded = MCPLoadAssetObject(Path);
		if (USkeletalMesh* Mesh = Cast<USkeletalMesh>(Loaded))
		{
			OutMesh = Mesh;
			OutAsset = Mesh->GetPhysicsAsset();
			if (!OutAsset) return MCPError(TEXT("SkeletalMesh has no PhysicsAsset"));
		}
		else
		{
			OutAsset = Cast<UPhysicsAsset>(Loaded);
			if (!OutAsset)
			{
				return Loaded
					? MCPAssetWrongTypeError(Path, Loaded, TEXT("PhysicsAsset or SkeletalMesh"))
					: MCPAssetNotFoundError(Path);
			}
		}
		if (!MeshOverride.IsEmpty())
		{
			OutMesh = LoadAssetByPath<USkeletalMesh>(MeshOverride);
			if (!OutMesh) return MCPError(FString::Printf(TEXT("SkeletalMesh not found: %s"), *MeshOverride));
		}
		else if (!OutMesh)
		{
			OutMesh = OutAsset->GetPreviewMesh();
		}
		return nullptr;
	}

	/** The mesh is required: an error naming how to pass one when there is none. */
	inline TSharedPtr<FJsonValue> RequireMesh(const UPhysicsAsset* Asset, const USkeletalMesh* Mesh)
	{
		if (Mesh) return nullptr;
		return MCPError(FString::Printf(
			TEXT("%s has no preview mesh to measure against; pass skeletalMeshPath, or the SkeletalMesh as assetPath"),
			Asset ? *Asset->GetName() : TEXT("The PhysicsAsset")));
	}

	inline double BoxDistance(const FVector& Local, const FVector& Half)
	{
		const FVector Q(FMath::Abs(Local.X) - Half.X, FMath::Abs(Local.Y) - Half.Y, FMath::Abs(Local.Z) - Half.Z);
		const FVector Outside(FMath::Max(Q.X, 0.0), FMath::Max(Q.Y, 0.0), FMath::Max(Q.Z, 0.0));
		return Outside.Size() + FMath::Min(FMath::Max3(Q.X, Q.Y, Q.Z), 0.0);
	}

	inline double CapsuleDistance(const FVector& Local, double HalfLength, double Radius)
	{
		const FVector Axis(0.0, 0.0, FMath::Clamp(Local.Z, -HalfLength, HalfLength));
		return (Local - Axis).Size() - Radius;
	}

	/**
	 * Signed distance from a bone-space point to the union of a body's shapes:
	 * negative inside. Tapered capsules use their larger radius and convex hulls
	 * their bounding box. Max when the body has no shape.
	 */
	inline double SignedDistance(const FKAggregateGeom& Geom, const FVector& P)
	{
		double Best = TNumericLimits<double>::Max();
		for (const FKSphereElem& E : Geom.SphereElems) Best = FMath::Min(Best, FVector::Dist(P, FVector(E.Center)) - E.Radius);
		for (const FKSphylElem& E : Geom.SphylElems)
		{
			Best = FMath::Min(Best, CapsuleDistance(E.GetTransform().InverseTransformPosition(P), E.Length * 0.5, E.Radius));
		}
		for (const FKTaperedCapsuleElem& E : Geom.TaperedCapsuleElems)
		{
			Best = FMath::Min(Best, CapsuleDistance(E.GetTransform().InverseTransformPosition(P), E.Length * 0.5, FMath::Max(E.Radius0, E.Radius1)));
		}
		for (const FKBoxElem& E : Geom.BoxElems)
		{
			Best = FMath::Min(Best, BoxDistance(E.GetTransform().InverseTransformPosition(P), FVector(E.X, E.Y, E.Z) * 0.5));
		}
		for (const FKConvexElem& E : Geom.ConvexElems)
		{
			const FBox Box = E.ElemBox.TransformBy(E.GetTransform());
			if (Box.IsValid) Best = FMath::Min(Best, BoxDistance(P - Box.GetCenter(), Box.GetExtent()));
		}
		return Best;
	}

	/** Bone-space capsule fitted around Points: along their longest axis, radius at the 80th percentile. */
	struct FCapsuleFit
	{
		bool bValid = false;
		FVector Center = FVector::ZeroVector;
		FRotator Rotation = FRotator::ZeroRotator;
		double Radius = 0.0;
		double Length = 0.0;
	};

	inline FCapsuleFit FitCapsule(const TArray<FVector>& Points)
	{
		FCapsuleFit Out;
		if (Points.Num() < 4) return Out;
		FBox Box(ForceInit);
		for (const FVector& P : Points) Box += P;
		const FVector Extent = Box.GetExtent();
		const FVector Axis = Extent.X >= Extent.Y && Extent.X >= Extent.Z ? FVector::XAxisVector
			: (Extent.Y >= Extent.Z ? FVector::YAxisVector : FVector::ZAxisVector);
		Out.Center = Box.GetCenter();
		TArray<double> Radial;
		Radial.Reserve(Points.Num());
		for (const FVector& P : Points)
		{
			const FVector D = P - Out.Center;
			Radial.Add((D - Axis * FVector::DotProduct(D, Axis)).Size());
		}
		Radial.Sort();
		Out.Radius = FMath::Max(Radial[FMath::Clamp(FMath::FloorToInt(Radial.Num() * 0.8), 0, Radial.Num() - 1)], 0.5);
		const double Half = FVector::DotProduct(Extent, Axis);
		Out.Length = FMath::Max(0.0, 2.0 * Half - 2.0 * Out.Radius);
		Out.Rotation = FQuat::FindBetweenNormals(FVector::ZAxisVector, Axis).Rotator();
		Out.bValid = true;
		return Out;
	}

	inline TSharedPtr<FJsonObject> CapsuleJson(const FCapsuleFit& Fit)
	{
		TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
		Out->SetObjectField(TEXT("center"), MCPVec3ToJsonObject(Fit.Center));
		Out->SetObjectField(TEXT("rotation"), MCPRotatorToJsonObject(Fit.Rotation));
		Out->SetNumberField(TEXT("radius"), Fit.Radius);
		Out->SetNumberField(TEXT("length"), Fit.Length);
		return Out;
	}

	/**
	 * Bind-pose source vertices of LodIndex per raw bone. MinWeight above 0 counts a
	 * vertex for every bone weighing at least that much; 0 counts it once, for its
	 * dominant bone. Positions are in component space.
	 */
	inline TSharedPtr<FJsonValue> VerticesPerBone(USkeletalMesh* Mesh, int32 LodIndex, double MinWeight, TArray<TArray<FVector>>& Out)
	{
		FMeshDescription* Description = nullptr;
		if (auto Error = MCPSkinSection::SourceLod(Mesh, LodIndex, Description)) return Error;
		const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
		Out.Reset();
		Out.SetNum(Ref.GetRawBoneNum());
		const FSkeletalMeshConstAttributes Attributes(*Description);
		const FSkinWeightsVertexAttributesConstRef Weights = Attributes.GetVertexSkinWeights();
		const TVertexAttributesConstRef<FVector3f> Positions = Attributes.GetVertexPositions();
		if (!Weights.IsValid()) return MCPError(FString::Printf(TEXT("LOD %d of '%s' has no skin weights"), LodIndex, *Mesh->GetPathName()));
		for (const FVertexID Vertex : Description->Vertices().GetElementIDs())
		{
			const FVertexBoneWeightsConst Influences = Weights.Get(Vertex);
			int32 Dominant = INDEX_NONE;
			float DominantWeight = 0.0f;
			for (int32 Influence = 0; Influence < Influences.Num(); ++Influence)
			{
				const int32 Bone = static_cast<int32>(Influences[Influence].GetBoneIndex());
				const float Weight = Influences[Influence].GetWeight();
				if (!Out.IsValidIndex(Bone) || Weight <= 0.0f) continue;
				if (MinWeight > 0.0)
				{
					if (Weight >= MinWeight) Out[Bone].Add(FVector(Positions[Vertex]));
				}
				else if (Weight > DominantWeight || (Weight == DominantWeight && Bone < Dominant))
				{
					Dominant = Bone;
					DominantWeight = Weight;
				}
			}
			if (MinWeight <= 0.0 && Dominant != INDEX_NONE) Out[Dominant].Add(FVector(Positions[Vertex]));
		}
		return nullptr;
	}
}
