// check_physics_asset_fit and capture_physics_asset_bodies (#2177).
//
// Translation-unit partition of FAnimationHandlers - registration stays in
// AnimationHandlers.cpp::RegisterHandlers.
//
// Cloth collides with the character's physics asset, so a garment only drapes
// right when the bodies sit on the skin where it hangs. The fit check compares
// each body's shapes with the bind-pose vertices skinned to its bone and lists
// the bones that carry skin, or a garment's weight, but have no body. The
// capture renders the mesh and draws the bodies over it in an offscreen
// preview world, so the fit can be seen without the physics asset editor.

#include "AnimationHandlers.h"
#include "HandlerUtils.h"
#include "HandlerPhysicsAsset.h"
#include "HandlerSceneCapture.h"
#include "HandlerSkinSection.h"
#include "Misc/ScopeExit.h"

#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/BodySetup.h"
// Not a public include on 5.4, where PhysicsAsset.h defines USkeletalBodySetup.
#if __has_include("PhysicsEngine/SkeletalBodySetup.h")
#include "PhysicsEngine/SkeletalBodySetup.h"
#endif
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

// Named, not anonymous: the module is a unity build and anonymous namespaces
// from neighbouring files merge.
namespace MCPPhysicsFit
{
	/** The value at Fraction (0 to 1) of a sorted copy of Values; 0 when empty. */
	double Percentile(TArray<double> Values, double Fraction)
	{
		if (Values.IsEmpty()) return 0.0;
		Values.Sort();
		return Values[FMath::Clamp(FMath::FloorToInt((Values.Num() - 1) * Fraction + 0.5), 0, Values.Num() - 1)];
	}

	/** Garment weight share per raw bone over a section's source vertices. */
	TSharedPtr<FJsonValue> GarmentShares(USkeletalMesh* Mesh, int32 LodIndex, int32 SectionIndex, TArray<double>& OutShare, FString& OutSlot)
	{
		FMeshDescription* Description = nullptr;
		if (auto Error = MCPSkinSection::SourceLod(Mesh, LodIndex, Description)) return Error;
		MCPSkinSection::FSection Section;
		if (auto Error = MCPSkinSection::ResolveSection(Mesh, LodIndex, *Description, SectionIndex, TEXT("garmentSection"), Section)) return Error;
		OutSlot = Section.MaterialSlotName;
		const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
		OutShare.Init(0.0, Ref.GetRawBoneNum());
		const FSkeletalMeshConstAttributes Attributes(*Description);
		const FSkinWeightsVertexAttributesConstRef Weights = Attributes.GetVertexSkinWeights();
		double Total = 0.0;
		for (const FVertexID Vertex : Section.Vertices)
		{
			const FVertexBoneWeightsConst Influences = Weights.Get(Vertex);
			for (int32 Influence = 0; Influence < Influences.Num(); ++Influence)
			{
				const int32 Bone = static_cast<int32>(Influences[Influence].GetBoneIndex());
				const double Weight = Influences[Influence].GetWeight();
				if (!OutShare.IsValidIndex(Bone) || Weight <= 0.0) continue;
				OutShare[Bone] += Weight;
				Total += Weight;
			}
		}
		if (Total > 0.0) for (double& Share : OutShare) Share /= Total;
		return nullptr;
	}

	/** The nearest ancestor body that drives Bone's vertices when it has none of its own. */
	FString ControllingBody(const UPhysicsAsset* Asset, const FReferenceSkeleton& Ref, int32 Bone)
	{
		for (int32 Index = Ref.GetParentIndex(Bone); Index != INDEX_NONE; Index = Ref.GetParentIndex(Index))
		{
			if (Asset->FindBodyIndex(Ref.GetBoneName(Index)) != INDEX_NONE) return Ref.GetBoneName(Index).ToString();
		}
		return FString();
	}

	constexpr const TCHAR* SphereMeshPath = TEXT("/Engine/BasicShapes/Sphere.Sphere");
	constexpr const TCHAR* CylinderMeshPath = TEXT("/Engine/BasicShapes/Cylinder.Cylinder");
	constexpr const TCHAR* CubeMeshPath = TEXT("/Engine/BasicShapes/Cube.Cube");
	constexpr const TCHAR* ShapeMaterialPath = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
}

TSharedPtr<FJsonValue> FAnimationHandlers::CheckPhysicsAssetFit(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPPhysicsFit;
	// Every parameter is read before anything can fail (#1057).
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("skeletalMeshPath"), TEXT("lodIndex"), TEXT("garmentSection"), TEXT("toleranceCm"), TEXT("minVertexCount") });
	FString AssetPath;
	if (auto Error = RequireString(Params, TEXT("assetPath"), AssetPath)) return Error;
	const FString MeshOverride = OptionalString(Params, TEXT("skeletalMeshPath"));
	const int32 LodIndex = OptionalInt(Params, TEXT("lodIndex"), 0);
	const double Tolerance = OptionalNumber(Params, TEXT("toleranceCm"), 2.0);
	if (!FMath::IsFinite(Tolerance) || Tolerance <= 0.0) return MCPError(TEXT("toleranceCm must be a number above 0"));
	const int32 MinVertexCount = OptionalInt(Params, TEXT("minVertexCount"), 8);
	if (MinVertexCount < 1) return MCPError(TEXT("minVertexCount must be at least 1"));

	UPhysicsAsset* PhysicsAsset = nullptr;
	USkeletalMesh* Mesh = nullptr;
	if (auto Error = MCPPhysicsAssetGeometry::ResolveAssetAndMesh(AssetPath, MeshOverride, PhysicsAsset, Mesh)) return Error;
	if (auto Error = MCPPhysicsAssetGeometry::RequireMesh(PhysicsAsset, Mesh)) return Error;
	const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
	const TArray<FTransform> Bind = MCPSkinSection::BindPose(Ref);

	TArray<TArray<FVector>> PerBone;
	if (auto Error = MCPPhysicsAssetGeometry::VerticesPerBone(Mesh, LodIndex, 0.0, PerBone)) return Error;
	TArray<double> GarmentShare;
	FString GarmentSlot;
	const bool bGarment = HasParam(Params, TEXT("garmentSection"));
	int32 GarmentSection = INDEX_NONE;
	if (bGarment)
	{
		GarmentSection = OptionalInt(Params, TEXT("garmentSection"), 0);
		if (auto Error = GarmentShares(Mesh, LodIndex, GarmentSection, GarmentShare, GarmentSlot)) return Error;
	}

	// A body drives its own bone's vertices and those of every bone below it that has
	// no body of its own, as the simulation does; each body is measured against those.
	const int32 RawBones = Ref.GetRawBoneNum();
	TArray<int32> DrivingBody;
	DrivingBody.Init(INDEX_NONE, RawBones);
	for (int32 Bone = 0; Bone < RawBones; ++Bone)
	{
		const int32 Own = PhysicsAsset->FindBodyIndex(Ref.GetBoneName(Bone));
		const int32 Parent = Ref.GetParentIndex(Bone);
		DrivingBody[Bone] = Own != INDEX_NONE ? Own : (Parent != INDEX_NONE ? DrivingBody[Parent] : INDEX_NONE);
	}
	TArray<TArray<FVector>> PerBody;
	PerBody.SetNum(PhysicsAsset->SkeletalBodySetups.Num());
	for (int32 Bone = 0; Bone < RawBones; ++Bone)
	{
		if (PerBody.IsValidIndex(DrivingBody[Bone])) PerBody[DrivingBody[Bone]].Append(PerBone[Bone]);
	}

	TArray<TSharedPtr<FJsonValue>> Bodies;
	int32 TooLarge = 0;
	int32 TooSmall = 0;
	int32 Fitting = 0;
	for (const USkeletalBodySetup* Body : PhysicsAsset->SkeletalBodySetups)
	{
		if (!Body) continue;
		const int32 Bone = Ref.FindRawBoneIndex(Body->BoneName);
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("boneName"), Body->BoneName.ToString());
		Row->SetNumberField(TEXT("shapeCount"), Body->AggGeom.GetElementCount());
		if (Bone == INDEX_NONE)
		{
			Row->SetStringField(TEXT("verdict"), TEXT("noBone"));
			Row->SetStringField(TEXT("note"), TEXT("The mesh's skeleton has no bone of this name"));
			Bodies.Add(MakeShared<FJsonValueObject>(Row));
			continue;
		}
		const TArray<FVector>& Points = PerBody[PhysicsAsset->SkeletalBodySetups.IndexOfByKey(Body)];
		Row->SetNumberField(TEXT("vertexCount"), Points.Num());
		if (Points.IsEmpty() || Body->AggGeom.GetElementCount() == 0)
		{
			Row->SetStringField(TEXT("verdict"), Points.IsEmpty() ? TEXT("noVertices") : TEXT("noShapes"));
			Bodies.Add(MakeShared<FJsonValueObject>(Row));
			continue;
		}

		// Gap: how far the skin lies outside the body. Overflow: how far the body's
		// bounds reach past the skin's, both in bone space.
		TArray<double> Outside;
		int32 OutsideCount = 0;
		FBox SkinBox(ForceInit);
		for (const FVector& Point : Points)
		{
			const FVector Local = Bind[Bone].InverseTransformPosition(Point);
			SkinBox += Local;
			const double Distance = MCPPhysicsAssetGeometry::SignedDistance(Body->AggGeom, Local);
			Outside.Add(FMath::Max(0.0, Distance));
			if (Distance > 0.0) ++OutsideCount;
		}
		const FBox BodyBox = Body->AggGeom.CalcAABB(FTransform::Identity);
		double Overflow = 0.0;
		if (BodyBox.IsValid)
		{
			Overflow = FMath::Max3(BodyBox.Max.X - SkinBox.Max.X, BodyBox.Max.Y - SkinBox.Max.Y, BodyBox.Max.Z - SkinBox.Max.Z);
			Overflow = FMath::Max(Overflow, FMath::Max3(SkinBox.Min.X - BodyBox.Min.X, SkinBox.Min.Y - BodyBox.Min.Y, SkinBox.Min.Z - BodyBox.Min.Z));
			Overflow = FMath::Max(0.0, Overflow);
		}
		// For capsules, how much fatter the capsule is than the skin around its axis.
		double RadialOverflow = 0.0;
		bool bHasRadial = false;
		for (const FKSphylElem& Capsule : Body->AggGeom.SphylElems)
		{
			TArray<double> Radial;
			const FTransform Frame = Capsule.GetTransform();
			for (const FVector& Point : Points)
			{
				const FVector Local = Frame.InverseTransformPosition(Bind[Bone].InverseTransformPosition(Point));
				if (FMath::Abs(Local.Z) <= Capsule.Length * 0.5 + Capsule.Radius) Radial.Add(FVector2D(Local.X, Local.Y).Size());
			}
			if (Radial.IsEmpty()) continue;
			RadialOverflow = FMath::Max(RadialOverflow, Capsule.Radius - Percentile(Radial, 0.95));
			bHasRadial = true;
		}
		const double MaxGap = Percentile(Outside, 1.0);
		const double Gap90 = Percentile(Outside, 0.9);
		Row->SetNumberField(TEXT("maxGapCm"), MaxGap);
		Row->SetNumberField(TEXT("p90GapCm"), Gap90);
		Row->SetNumberField(TEXT("outsideFraction"), static_cast<double>(OutsideCount) / Points.Num());
		Row->SetNumberField(TEXT("overflowCm"), Overflow);
		if (bHasRadial) Row->SetNumberField(TEXT("radialOverflowCm"), FMath::Max(0.0, RadialOverflow));
		const bool bLarge = Overflow > Tolerance || (bHasRadial && RadialOverflow > Tolerance);
		const bool bSmall = Gap90 > Tolerance;
		const TCHAR* Verdict = bLarge ? TEXT("tooLarge") : (bSmall ? TEXT("tooSmall") : TEXT("fits"));
		if (bLarge) ++TooLarge; else if (bSmall) ++TooSmall; else ++Fitting;
		Row->SetStringField(TEXT("verdict"), Verdict);
		if (bGarment && GarmentShare.IsValidIndex(Bone)) Row->SetNumberField(TEXT("garmentShare"), GarmentShare[Bone]);
		Bodies.Add(MakeShared<FJsonValueObject>(Row));
	}

	// Bones with skin or garment weight and no body of their own.
	TArray<TSharedPtr<FJsonValue>> Missing;
	TArray<TSharedPtr<FJsonValue>> GarmentBones;
	TArray<TSharedPtr<FJsonValue>> GarmentMissing;
	for (int32 Bone = 0; Bone < Ref.GetRawBoneNum(); ++Bone)
	{
		const FName Name = Ref.GetBoneName(Bone);
		const bool bHasBody = PhysicsAsset->FindBodyIndex(Name) != INDEX_NONE;
		const double Share = bGarment && GarmentShare.IsValidIndex(Bone) ? GarmentShare[Bone] : 0.0;
		if (bGarment && Share >= 0.01)
		{
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("boneName"), Name.ToString());
			Row->SetNumberField(TEXT("share"), Share);
			Row->SetBoolField(TEXT("hasBody"), bHasBody);
			GarmentBones.Add(MakeShared<FJsonValueObject>(Row));
			if (!bHasBody) GarmentMissing.Add(MakeShared<FJsonValueString>(Name.ToString()));
		}
		if (bHasBody) continue;
		if (PerBone[Bone].Num() < MinVertexCount && Share < 0.01) continue;
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("boneName"), Name.ToString());
		Row->SetNumberField(TEXT("vertexCount"), PerBone[Bone].Num());
		if (bGarment) Row->SetNumberField(TEXT("garmentShare"), Share);
		const FString Controller = ControllingBody(PhysicsAsset, Ref, Bone);
		if (!Controller.IsEmpty()) Row->SetStringField(TEXT("drivenByBody"), Controller);
		TArray<FVector> Local;
		for (const FVector& Point : PerBone[Bone]) Local.Add(Bind[Bone].InverseTransformPosition(Point));
		const MCPPhysicsAssetGeometry::FCapsuleFit Fit = MCPPhysicsAssetGeometry::FitCapsule(Local);
		if (Fit.bValid) Row->SetObjectField(TEXT("suggestedSphyl"), MCPPhysicsAssetGeometry::CapsuleJson(Fit));
		Missing.Add(MakeShared<FJsonValueObject>(Row));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("physicsAssetPath"), PhysicsAsset->GetPathName());
	Result->SetStringField(TEXT("skeletalMeshPath"), Mesh->GetPathName());
	Result->SetNumberField(TEXT("lodIndex"), LodIndex);
	Result->SetNumberField(TEXT("toleranceCm"), Tolerance);
	Result->SetNumberField(TEXT("bodyCount"), PhysicsAsset->SkeletalBodySetups.Num());
	Result->SetNumberField(TEXT("fittingBodies"), Fitting);
	Result->SetNumberField(TEXT("tooLargeBodies"), TooLarge);
	Result->SetNumberField(TEXT("tooSmallBodies"), TooSmall);
	Result->SetArrayField(TEXT("bodies"), Bodies);
	Result->SetArrayField(TEXT("missingBodies"), Missing);
	Result->SetNumberField(TEXT("missingBodyCount"), Missing.Num());
	if (bGarment)
	{
		TSharedPtr<FJsonObject> Garment = MakeShared<FJsonObject>();
		Garment->SetNumberField(TEXT("sectionIndex"), GarmentSection);
		Garment->SetStringField(TEXT("materialSlotName"), GarmentSlot);
		Garment->SetArrayField(TEXT("bones"), GarmentBones);
		Garment->SetArrayField(TEXT("bonesWithoutBody"), GarmentMissing);
		Result->SetObjectField(TEXT("garment"), Garment);
	}
	Result->SetStringField(TEXT("method"),
		TEXT("Each vertex counts for its dominant bone, in the bind pose, and a body is measured against the vertices of its bone and of every bone below it that has no body. maxGapCm and p90GapCm: how far that skin lies outside the body (tooSmall when p90 exceeds toleranceCm). overflowCm: how far the body's bounds reach past the skin's in bone space; radialOverflowCm: how much a capsule's radius exceeds the skin around its axis (tooLarge when either exceeds toleranceCm). suggestedSphyl fits add_physics_asset_body."));
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAnimationHandlers::CapturePhysicsAssetBodies(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPPhysicsFit;
	// Every parameter is read before anything can fail (#1057).
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("skeletalMeshPath"), TEXT("outputPath"), TEXT("width"), TEXT("height"), TEXT("viewDirection") });
	FString AssetPath;
	if (auto Error = RequireString(Params, TEXT("assetPath"), AssetPath)) return Error;
	FString OutputPath;
	if (auto Error = RequireString(Params, TEXT("outputPath"), OutputPath)) return Error;
	const FString MeshOverride = OptionalString(Params, TEXT("skeletalMeshPath"));
	const int32 Width = OptionalInt(Params, TEXT("width"), 1024);
	const int32 Height = OptionalInt(Params, TEXT("height"), 1024);
	if (Width < 64 || Width > 4096 || Height < 64 || Height > 4096) return MCPError(TEXT("width and height must be 64 to 4096"));
	FVector ViewDirection = OptionalVec3(Params, TEXT("viewDirection"), FVector(0.0, 1.0, 0.25));
	if (ViewDirection.ContainsNaN() || ViewDirection.IsNearlyZero()) return MCPError(TEXT("viewDirection must be a finite, non-zero vector"));
	ViewDirection.Normalize();
	if (!OutputPath.EndsWith(TEXT(".png"), ESearchCase::IgnoreCase)) OutputPath += TEXT(".png");
	FString FullPath;
	FString PathError;
	if (!MCPResolvePathInside(OutputPath, MCPDefaultWritableRoots(), FullPath, PathError, FPaths::ProjectSavedDir()))
	{
		return MCPError(FString::Printf(TEXT("outputPath: %s"), *PathError));
	}

	UPhysicsAsset* PhysicsAsset = nullptr;
	USkeletalMesh* Mesh = nullptr;
	if (auto Error = MCPPhysicsAssetGeometry::ResolveAssetAndMesh(AssetPath, MeshOverride, PhysicsAsset, Mesh)) return Error;
	if (auto Error = MCPPhysicsAssetGeometry::RequireMesh(PhysicsAsset, Mesh)) return Error;
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, SphereMeshPath);
	UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, CylinderMeshPath);
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, CubeMeshPath);
	UMaterialInterface* ShapeMaterial = LoadObject<UMaterialInterface>(nullptr, ShapeMaterialPath);
	if (!Sphere || !Cylinder || !Cube) return MCPError(TEXT("The engine's basic shape meshes could not be loaded"));
	const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
	const TArray<FTransform> Bind = MCPSkinSection::BindPose(Ref);

	// A transient preview world: nothing here touches the open level.
	const UWorld::InitializationValues Init = UWorld::InitializationValues()
		.AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(false)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false)
		.SetTransactional(false).CreateFXSystem(false).CreateWorldPartition(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false,
		MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("UEMCP_PhysicsBodies")),
		GetTransientPackage(), true, ERHIFeatureLevel::Num, &Init);
	if (!World) return MCPError(TEXT("Could not create a preview world to render in"));
	GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		TArray<AActor*> Actors;
		for (TActorIterator<AActor> It(World); It; ++It) Actors.Add(*It);
		for (AActor* Actor : Actors) World->DestroyActor(Actor, false, false);
		GEngine->DestroyWorldContext(World);
		MCPDestroyDisposableWorld(World);
	};

	auto Spawn = [World]() -> AActor*
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.ObjectFlags = RF_Transient;
		SpawnParams.bTemporaryEditorActor = true;
		SpawnParams.bHideFromSceneOutliner = true;
		SpawnParams.bCreateActorPackage = false;
		return World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParams);
	};
	AActor* MeshActor = Spawn();
	if (!MeshActor) return MCPError(TEXT("Could not spawn the preview mesh actor"));
	USkeletalMeshComponent* MeshComponent = NewObject<USkeletalMeshComponent>(MeshActor, NAME_None, RF_Transient);
	MeshActor->SetRootComponent(MeshComponent);
	MeshActor->AddInstanceComponent(MeshComponent);
	MeshComponent->SetSkeletalMesh(Mesh, false);
	MeshComponent->bComponentUseFixedSkelBounds = true;
	MeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	MeshComponent->RegisterComponent();

	TArray<UPrimitiveComponent*> ShapeComponents;
	auto AddShape = [&](UStaticMesh* Shape, const FTransform& Transform)
	{
		AActor* Actor = Spawn();
		if (!Actor) return;
		UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(Actor, NAME_None, RF_Transient);
		Actor->SetRootComponent(Component);
		Actor->AddInstanceComponent(Component);
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetStaticMesh(Shape);
		if (ShapeMaterial) Component->SetMaterial(0, ShapeMaterial);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetWorldTransform(Transform);
		Component->RegisterComponent();
		ShapeComponents.Add(Component);
	};
	// The basic shapes are 100 cm across, centred on their origin.
	int32 BodiesDrawn = 0;
	TArray<FString> Skipped;
	for (const USkeletalBodySetup* Body : PhysicsAsset->SkeletalBodySetups)
	{
		if (!Body) continue;
		const int32 Bone = Ref.FindRawBoneIndex(Body->BoneName);
		if (Bone == INDEX_NONE) { Skipped.Add(Body->BoneName.ToString()); continue; }
		const FTransform& BoneTM = Bind[Bone];
		const FKAggregateGeom& Geom = Body->AggGeom;
		for (const FKSphereElem& E : Geom.SphereElems)
		{
			AddShape(Sphere, FTransform(FQuat::Identity, FVector(E.Center), FVector(E.Radius / 50.0)) * BoneTM);
		}
		for (const FKBoxElem& E : Geom.BoxElems)
		{
			AddShape(Cube, FTransform(E.Rotation.Quaternion(), FVector(E.Center), FVector(E.X, E.Y, E.Z) / 100.0) * BoneTM);
		}
		auto AddCapsule = [&](const FTransform& Frame, double Radius, double Length)
		{
			AddShape(Cylinder, FTransform(FQuat::Identity, FVector::ZeroVector, FVector(Radius / 50.0, Radius / 50.0, FMath::Max(Length, 0.01) / 100.0)) * Frame * BoneTM);
			for (const double Sign : { -1.0, 1.0 })
			{
				AddShape(Sphere, FTransform(FQuat::Identity, FVector(0.0, 0.0, Sign * Length * 0.5), FVector(Radius / 50.0)) * Frame * BoneTM);
			}
		};
		for (const FKSphylElem& E : Geom.SphylElems) AddCapsule(E.GetTransform(), E.Radius, E.Length);
		for (const FKTaperedCapsuleElem& E : Geom.TaperedCapsuleElems) AddCapsule(E.GetTransform(), FMath::Max(E.Radius0, E.Radius1), E.Length);
		for (const FKConvexElem& E : Geom.ConvexElems)
		{
			const FBox Box = E.ElemBox.TransformBy(E.GetTransform());
			if (Box.IsValid) AddShape(Cube, FTransform(FQuat::Identity, Box.GetCenter(), Box.GetSize() / 100.0) * BoneTM);
		}
		++BodiesDrawn;
	}

	// Frame both the mesh and every body.
	MeshComponent->UpdateBounds();
	FBox Bounds = MeshComponent->Bounds.GetBox();
	for (UPrimitiveComponent* Component : ShapeComponents)
	{
		Component->UpdateBounds();
		Bounds += Component->Bounds.GetBox();
	}
	if (!Bounds.IsValid || Bounds.GetExtent().IsNearlyZero()) return MCPError(TEXT("The mesh has empty bounds"));
	const double Fov = 30.0;
	const double Radius = Bounds.GetExtent().Size();
	const double Distance = Radius / FMath::Sin(FMath::DegreesToRadians(Fov * 0.5)) * 1.05;
	const FVector Center = Bounds.GetCenter();
	const FVector CameraLocation = Center + ViewDirection * Distance;
	const FRotator CameraRotation = (-ViewDirection).Rotation();

	UEMCP::SceneCapture::FTransientCapture Capture;
	FString CaptureError;
	if (!Capture.Spawn(World, CameraLocation, CameraRotation, Width, Height, Fov, CaptureError)) return MCPError(CaptureError);
	USceneCaptureComponent2D* Capturer = Capture.GetComponent();
	Capturer->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
	// Unlit: no lights are needed in the preview world, and the colours stay flat.
	Capturer->ShowFlags.SetLighting(false);
	Capturer->ShowFlags.SetAtmosphere(false);
	Capturer->ShowFlags.SetFog(false);
	Capturer->ShowFlags.SetMotionBlur(false);
	Capturer->ShowFlags.SetTemporalAA(false);
	// A one-shot capture has no eye adaptation history; a fixed exposure keeps it from going dark.
	FPostProcessSettings& Post = Capturer->PostProcessSettings;
	Post.bOverride_AutoExposureMethod = true;
	Post.AutoExposureMethod = AEM_Manual;
	Post.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	Post.AutoExposureApplyPhysicalCameraExposure = false;
	Post.bOverride_BloomIntensity = true;
	Post.BloomIntensity = 0.0f;
	Capturer->PostProcessBlendWeight = 1.0f;
	Capturer->bOverride_CustomNearClippingPlane = true;
	Capturer->CustomNearClippingPlane = FMath::Clamp(Radius * 0.01, 0.01, 10.0);
	Capture.GetTarget()->ClearColor = FLinearColor::Black;

	auto Pass = [&](const TArray<UPrimitiveComponent*>& Shown, TArray<FColor>& Out) -> bool
	{
		Capturer->ClearShowOnlyComponents();
		for (UPrimitiveComponent* Component : Shown) Capturer->ShowOnlyComponent(Component);
		Capture.Capture(true);
		FTextureRenderTargetResource* Resource = Capture.GetTarget()->GameThread_GetRenderTargetResource();
		return Resource && Resource->ReadPixels(Out) && Out.Num() == Width * Height;
	};
	TArray<FColor> MeshPixels;
	TArray<FColor> BodyPixels;
	if (!Pass({ MeshComponent }, MeshPixels) || !Pass(ShapeComponents, BodyPixels))
	{
		return MCPError(TEXT("The capture could not be read back; the editor may be running without a renderer (-nullrhi)"));
	}

	// The bodies drawn over the mesh: tinted where they cover it, outlined where they end.
	auto Covered = [](const FColor& C) { return C.R > 8 || C.G > 8 || C.B > 8; };
	const FColor Tint(255, 120, 0);
	TArray<FColor> Composite;
	Composite.SetNumUninitialized(MeshPixels.Num());
	int32 MeshCoverage = 0;
	int32 BodyCoverage = 0;
	int32 Overlap = 0;
	for (int32 Y = 0; Y < Height; ++Y)
	{
		for (int32 X = 0; X < Width; ++X)
		{
			const int32 Index = Y * Width + X;
			const bool bMesh = Covered(MeshPixels[Index]);
			const bool bBody = Covered(BodyPixels[Index]);
			MeshCoverage += bMesh ? 1 : 0;
			BodyCoverage += bBody ? 1 : 0;
			Overlap += bMesh && bBody ? 1 : 0;
			FColor Out = MeshPixels[Index];
			if (bBody)
			{
				const bool bEdge = (X > 0 && !Covered(BodyPixels[Index - 1])) || (X + 1 < Width && !Covered(BodyPixels[Index + 1]))
					|| (Y > 0 && !Covered(BodyPixels[Index - Width])) || (Y + 1 < Height && !Covered(BodyPixels[Index + Width]));
				const float Alpha = bEdge ? 1.0f : 0.45f;
				Out = FColor(
					static_cast<uint8>(FMath::Lerp(static_cast<float>(Out.R), static_cast<float>(Tint.R), Alpha)),
					static_cast<uint8>(FMath::Lerp(static_cast<float>(Out.G), static_cast<float>(Tint.G), Alpha)),
					static_cast<uint8>(FMath::Lerp(static_cast<float>(Out.B), static_cast<float>(Tint.B), Alpha)));
			}
			Out.A = 255;
			Composite[Index] = Out;
		}
	}
	IImageWrapperModule& Wrappers = FModuleManager::LoadModuleChecked<IImageWrapperModule>(FName("ImageWrapper"));
	TSharedPtr<IImageWrapper> Png = Wrappers.CreateImageWrapper(EImageFormat::PNG);
	if (!Png.IsValid() || !Png->SetRaw(Composite.GetData(), Composite.Num() * sizeof(FColor), Width, Height, ERGBFormat::BGRA, 8))
	{
		return MCPError(TEXT("The capture could not be PNG-encoded"));
	}
	const TArray64<uint8> Bytes = Png->GetCompressed();
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(FullPath), true);
	if (!FFileHelper::SaveArrayToFile(Bytes, *FullPath)) return MCPError(FString::Printf(TEXT("Could not write %s"), *FullPath));

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("outputPath"), FullPath);
	Result->SetNumberField(TEXT("sizeBytes"), static_cast<double>(IFileManager::Get().FileSize(*FullPath)));
	Result->SetNumberField(TEXT("width"), Width);
	Result->SetNumberField(TEXT("height"), Height);
	Result->SetStringField(TEXT("physicsAssetPath"), PhysicsAsset->GetPathName());
	Result->SetStringField(TEXT("skeletalMeshPath"), Mesh->GetPathName());
	Result->SetNumberField(TEXT("bodiesDrawn"), BodiesDrawn);
	Result->SetNumberField(TEXT("shapesDrawn"), ShapeComponents.Num());
	if (Skipped.Num() > 0) Result->SetArrayField(TEXT("skippedBodies"), MCPStringListToJson(Skipped));
	Result->SetNumberField(TEXT("meshPixels"), MeshCoverage);
	Result->SetNumberField(TEXT("bodyPixels"), BodyCoverage);
	Result->SetNumberField(TEXT("overlapPixels"), Overlap);
	Result->SetObjectField(TEXT("viewDirection"), MCPVec3ToJsonObject(ViewDirection));
	Result->SetStringField(TEXT("legend"), TEXT("Unlit mesh at the reference pose; bodies tinted orange where they cover the mesh, outlined in solid orange."));
	MCPSetCreated(Result);
	MCPSetNoRollback(Result, TEXT("The capture only wrote an image file; no asset or level changed."));
	return MCPResult(Result);
}
