// animation(render_pose): still images of one or more skeletal meshes posed at
// animation times and/or per-bone rotations, rendered in an isolated preview
// world from fixed views (#1821, with the asks folded in from #2212). No level
// and no PIE are touched, and the framing is deterministic, so images from
// before and after a change can be compared.

#include "AnimationHandlers.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "HandlerSceneCapture.h"
#include "HandlerWorld.h"
#include "HandlerPathGuard.h"
#include "HandlerMaterialCompile.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"

#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "AssetCompilingManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SkyLightComponent.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/TextureCube.h"
#include "Materials/Material.h"
#include "MaterialShared.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "ReferenceSkeleton.h"
#include "ShaderCompiler.h"
#include "ShowFlags.h"

namespace
{
	/** A transient material with a Color vector parameter, usable on skeletal meshes, compiled and ready. */
	UMaterialInterface* MCPPoseRenderColorMaterial(bool bUnlit)
	{
		UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), NAME_None, RF_Transient);
		if (!Mat || !Mat->GetEditorOnlyData()) return nullptr;
		Mat->PreEditChange(nullptr);
		Mat->bUsedWithSkeletalMesh = true;
		Mat->SetShadingModel(bUnlit ? MSM_Unlit : MSM_DefaultLit);
		UMaterialExpressionVectorParameter* Param = NewObject<UMaterialExpressionVectorParameter>(Mat);
		Param->ParameterName = TEXT("Color");
		Param->DefaultValue = FLinearColor::White;
		// A parameter with no GUID is not found by name in the cached parameter data, and a material instance
		// would then ignore every SetVectorParameterValue and render the default white.
		Param->UpdateParameterGuid(true, false);
		Mat->GetExpressionCollection().AddExpression(Param);
		if (bUnlit) Mat->GetEditorOnlyData()->EmissiveColor.Connect(0, Param);
		else Mat->GetEditorOnlyData()->BaseColor.Connect(0, Param);
		Mat->UpdateCachedExpressionData();
		Mat->PostEditChange();
		return Mat;
	}

	/** The fallback when a material instance will not take the Color parameter: the colour baked in as a constant. */
	UMaterialInterface* MCPPoseRenderConstantMaterial(bool bUnlit, const FLinearColor& Color)
	{
		UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), NAME_None, RF_Transient);
		if (!Mat || !Mat->GetEditorOnlyData()) return nullptr;
		Mat->PreEditChange(nullptr);
		Mat->bUsedWithSkeletalMesh = true;
		Mat->SetShadingModel(bUnlit ? MSM_Unlit : MSM_DefaultLit);
		UMaterialExpressionConstant3Vector* Constant = NewObject<UMaterialExpressionConstant3Vector>(Mat);
		Constant->Constant = Color;
		Mat->GetExpressionCollection().AddExpression(Constant);
		if (bUnlit) Mat->GetEditorOnlyData()->EmissiveColor.Connect(0, Constant);
		else Mat->GetEditorOnlyData()->BaseColor.Connect(0, Constant);
		Mat->PostEditChange();
		return Mat;
	}

	struct FPoseRenderMesh
	{
		USkeletalMesh* Mesh = nullptr;
		FLinearColor Color = FLinearColor::White;
		bool bHasColor = false;
		FTransform Transform = FTransform::Identity;
		USkeletalMeshComponent* Evaluator = nullptr;
		UPoseableMeshComponent* Poseable = nullptr;
	};

	/** The named views. Skeletal meshes imported the usual way face +Y with their left side towards +X. */
	bool MCPPoseRenderViewDirection(const FString& Name, FVector& Out)
	{
		static const TMap<FString, FVector> Views = {
			{ TEXT("front"), FVector(0, 1, 0) }, { TEXT("back"), FVector(0, -1, 0) },
			{ TEXT("left"), FVector(1, 0, 0) }, { TEXT("right"), FVector(-1, 0, 0) },
			{ TEXT("top"), FVector(0, 0.001, 1) }, { TEXT("bottom"), FVector(0, 0.001, -1) },
			{ TEXT("threequarter"), FVector(0.7071, 0.7071, 0) }, { TEXT("threequarterright"), FVector(-0.7071, 0.7071, 0) },
			{ TEXT("threequarterback"), FVector(0.7071, -0.7071, 0) },
		};
		if (const FVector* Found = Views.Find(Name.ToLower().Replace(TEXT("_"), TEXT("")).Replace(TEXT("-"), TEXT(""))))
		{
			Out = Found->GetSafeNormal();
			return true;
		}
		return false;
	}

	FLinearColor MCPPoseRenderColor(const TSharedPtr<FJsonObject>& Obj)
	{
		double R = 1, G = 1, B = 1;
		Obj->TryGetNumberField(TEXT("r"), R);
		Obj->TryGetNumberField(TEXT("g"), G);
		Obj->TryGetNumberField(TEXT("b"), B);
		// 0-1 or 0-255: any channel above 1 means the 0-255 scale.
		if (R > 1.0 || G > 1.0 || B > 1.0) { R /= 255.0; G /= 255.0; B /= 255.0; }
		return FLinearColor(FColor(FMath::Clamp(int32(R * 255.0 + 0.5), 0, 255), FMath::Clamp(int32(G * 255.0 + 0.5), 0, 255), FMath::Clamp(int32(B * 255.0 + 0.5), 0, 255)));
	}

	/** Distinct flat colours for meshes given none. */
	FLinearColor MCPPoseRenderPalette(int32 Index)
	{
		static const FColor Palette[] = {
			FColor(230, 159, 0), FColor(86, 180, 233), FColor(0, 158, 115), FColor(240, 228, 66),
			FColor(0, 114, 178), FColor(213, 94, 0), FColor(204, 121, 167), FColor(170, 170, 170),
		};
		return FLinearColor(Palette[Index % UE_ARRAY_COUNT(Palette)]);
	}

	struct FPoseRenderScene
	{
		UWorld* World = nullptr;
		TArray<AActor*> Actors;

		~FPoseRenderScene()
		{
			if (World)
			{
				for (AActor* Actor : Actors) if (IsValid(Actor)) World->DestroyActor(Actor, false, false);
				if (GEngine) GEngine->DestroyWorldContext(World);
				MCPDestroyDisposableWorld(World);
				World = nullptr;
			}
		}

		AActor* Spawn()
		{
			FActorSpawnParameters Params;
			Params.ObjectFlags = RF_Transient;
			Params.bTemporaryEditorActor = true;
			Params.bHideFromSceneOutliner = true;
			Params.bCreateActorPackage = false;
			AActor* Actor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
			if (Actor) Actors.Add(Actor);
			return Actor;
		}

		template <typename T>
		T* Add(AActor* Owner)
		{
			T* Component = NewObject<T>(Owner, NAME_None, RF_Transient);
			if (!Owner->GetRootComponent()) Owner->SetRootComponent(Component);
			else Component->SetupAttachment(Owner->GetRootComponent());
			Component->SetMobility(EComponentMobility::Movable);
			return Component;
		}
	};

	/** The pose at Time (when there is an animation) plus each bone's local rotation added on top. */
	void MCPPoseRenderApplyPose(FPoseRenderMesh& M, UAnimSequenceBase* Anim, double Time,
		const TMap<FName, FRotator>& BoneRotations, TArray<FString>& OutMissingBones)
	{
		if (Anim)
		{
			M.Evaluator->SetPosition(static_cast<float>(Time), false);
			M.Evaluator->TickAnimation(0.f, false);
			M.Evaluator->RefreshBoneTransforms();
			M.Poseable->CopyPoseFromSkeletalComponent(M.Evaluator);
		}
		else
		{
			// The reference pose.
			const FReferenceSkeleton& Ref = M.Mesh->GetRefSkeleton();
			for (int32 i = 0; i < M.Poseable->BoneSpaceTransforms.Num() && i < Ref.GetNum(); ++i)
			{
				M.Poseable->BoneSpaceTransforms[i] = Ref.GetRefBonePose()[i];
			}
		}
		const FReferenceSkeleton& Ref = M.Mesh->GetRefSkeleton();
		for (const TPair<FName, FRotator>& Pair : BoneRotations)
		{
			const int32 Index = Ref.FindBoneIndex(Pair.Key);
			if (Index == INDEX_NONE || !M.Poseable->BoneSpaceTransforms.IsValidIndex(Index))
			{
				OutMissingBones.AddUnique(Pair.Key.ToString());
				continue;
			}
			FTransform& Local = M.Poseable->BoneSpaceTransforms[Index];
			Local.SetRotation((Local.GetRotation() * Pair.Value.Quaternion()).GetNormalized());
		}
		M.Poseable->MarkRefreshTransformDirty();
		M.Poseable->RefreshBoneTransforms();
		M.Poseable->UpdateComponentToWorld();
		M.Poseable->UpdateBounds();
		M.Poseable->MarkRenderTransformDirty();
		M.Poseable->MarkRenderDynamicDataDirty();
	}
}

TSharedPtr<FJsonValue> FAnimationHandlers::RenderPose(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, {
		TEXT("meshes"), TEXT("animationPath"), TEXT("times"), TEXT("boneRotations"), TEXT("views"), TEXT("projection"),
		TEXT("frameBone"), TEXT("frameSizeCm"), TEXT("frameZMin"), TEXT("frameZMax"), TEXT("shading"), TEXT("resolution"),
		TEXT("outputDir"), TEXT("filePrefix"), TEXT("background"),
	});
	if (!GEditor) return MCPError(MCPEditorWorldUnavailableMessage());
	if (!FApp::CanEverRender() || GUsingNullRHI) return MCPError(TEXT("render_pose needs a rendering editor (no -nullrhi)"));

	const TArray<TSharedPtr<FJsonValue>>* MeshValues = nullptr;
	if (auto Err = RequireArray(Params, TEXT("meshes"), MeshValues)) return Err;
	if (MeshValues->Num() < 1 || MeshValues->Num() > 32) return MCPError(TEXT("meshes takes 1 to 32 entries"));
	FString OutputDir;
	if (auto Err = RequireString(Params, TEXT("outputDir"), OutputDir)) return Err;
	FString ResolvedOutput;
	if (auto Err = MCPRequireWritablePath(OutputDir, ResolvedOutput)) return Err;
	OutputDir = ResolvedOutput;
	if (!IFileManager::Get().MakeDirectory(*OutputDir, true)) return MCPError(FString::Printf(TEXT("Could not create outputDir %s"), *OutputDir));
	const FString Prefix = FPaths::MakeValidFileName(OptionalString(Params, TEXT("filePrefix"), TEXT("pose")));

	const int32 Resolution = FMath::Clamp(static_cast<int32>(OptionalNumber(Params, TEXT("resolution"), 768)), 64, 4096);
	const FString Projection = OptionalString(Params, TEXT("projection"), TEXT("orthographic")).ToLower();
	const bool bOrtho = Projection.StartsWith(TEXT("ortho"));
	if (!bOrtho && !Projection.StartsWith(TEXT("persp"))) return MCPError(TEXT("projection must be orthographic or perspective"));

	// Meshes.
	TArray<FPoseRenderMesh> Meshes;
	bool bAnyColor = false;
	for (int32 i = 0; i < MeshValues->Num(); ++i)
	{
		const TSharedPtr<FJsonObject> Obj = (*MeshValues)[i]->AsObject();
		FString Path;
		if (!Obj.IsValid() || !Obj->TryGetStringField(TEXT("meshPath"), Path)) return MCPError(FString::Printf(TEXT("meshes[%d] needs meshPath"), i));
		FPoseRenderMesh M;
		M.Mesh = LoadObject<USkeletalMesh>(nullptr, *Path);
		if (!M.Mesh) return MCPError(FString::Printf(TEXT("meshes[%d]: '%s' is not a SkeletalMesh"), i, *Path));
		const TSharedPtr<FJsonObject>* ColorObj = nullptr;
		if (Obj->TryGetObjectField(TEXT("color"), ColorObj)) { M.Color = MCPPoseRenderColor(*ColorObj); M.bHasColor = true; bAnyColor = true; }
		else M.Color = MCPPoseRenderPalette(i);
		M.Transform = FTransform(OptionalRotator(Obj, TEXT("rotation")), OptionalVec3(Obj, TEXT("location")));
		Meshes.Add(M);
	}

	// Pose.
	UAnimSequenceBase* Anim = nullptr;
	const FString AnimPath = OptionalString(Params, TEXT("animationPath"));
	if (!AnimPath.IsEmpty())
	{
		Anim = LoadObject<UAnimSequenceBase>(nullptr, *AnimPath);
		if (!Anim) return MCPError(FString::Printf(TEXT("'%s' is not an animation sequence or montage"), *AnimPath));
	}
	TArray<double> Times;
	const TArray<TSharedPtr<FJsonValue>>* TimeValues = nullptr;
	if (TryGetArrayParam(Params, TEXT("times"), TimeValues) && TimeValues)
	{
		for (const TSharedPtr<FJsonValue>& V : *TimeValues) Times.Add(V->AsNumber());
	}
	if (Times.Num() > 0 && !Anim) return MCPError(TEXT("times needs animationPath"));
	if (Times.Num() == 0) Times.Add(0.0);
	if (Times.Num() > 64) return MCPError(TEXT("times takes at most 64 entries"));
	if (Anim)
	{
		for (double& T : Times)
		{
			if (T < 0.0 || T > Anim->GetPlayLength() + KINDA_SMALL_NUMBER)
				return MCPError(FString::Printf(TEXT("time %.3f is outside the animation's 0 to %.3f s"), T, Anim->GetPlayLength()));
		}
	}
	TMap<FName, FRotator> BoneRotations;
	const TSharedPtr<FJsonObject>* RotObj = nullptr;
	if (TryGetObjectParam(Params, TEXT("boneRotations"), RotObj) && RotObj)
	{
		for (const auto& Pair : (*RotObj)->Values)
		{
			const FString BoneKey(Pair.Key);
			const TSharedPtr<FJsonObject> R = Pair.Value->AsObject();
			if (!R.IsValid()) return MCPError(FString::Printf(TEXT("boneRotations.%s must be {pitch, yaw, roll}"), *BoneKey));
			BoneRotations.Add(FName(*BoneKey), FRotator(R->GetNumberField(TEXT("pitch")), R->GetNumberField(TEXT("yaw")), R->GetNumberField(TEXT("roll"))));
		}
	}

	// Views.
	TArray<TPair<FString, FVector>> Views;
	const TArray<TSharedPtr<FJsonValue>>* ViewValues = nullptr;
	if (TryGetArrayParam(Params, TEXT("views"), ViewValues) && ViewValues)
	{
		for (int32 i = 0; i < ViewValues->Num(); ++i)
		{
			const TSharedPtr<FJsonValue>& V = (*ViewValues)[i];
			FVector Dir;
			if (V->Type == EJson::String)
			{
				if (!MCPPoseRenderViewDirection(V->AsString(), Dir))
					return MCPError(FString::Printf(TEXT("Unknown view '%s'; use front, back, left, right, top, bottom, threeQuarter, threeQuarterRight, threeQuarterBack or {direction: {x,y,z}}"), *V->AsString()));
				Views.Add({ V->AsString(), Dir });
			}
			else if (V->Type == EJson::Object)
			{
				Dir = OptionalVec3(V->AsObject(), TEXT("direction"));
				if (!Dir.Normalize()) return MCPError(FString::Printf(TEXT("views[%d].direction must be nonzero (from the subject towards the camera)"), i));
				Views.Add({ OptionalString(V->AsObject(), TEXT("name"), *FString::Printf(TEXT("view%d"), i)), Dir });
			}
		}
	}
	if (Views.Num() == 0) { FVector Front; MCPPoseRenderViewDirection(TEXT("front"), Front); Views.Add({ TEXT("front"), Front }); }
	if (Views.Num() * Times.Num() > 128) return MCPError(TEXT("views x times is over 128 images; split the call"));

	const FString Shading = OptionalString(Params, TEXT("shading"), bAnyColor ? TEXT("flatColor") : TEXT("lit")).ToLower().Replace(TEXT("colour"), TEXT("color"));
	if (Shading != TEXT("lit") && Shading != TEXT("flatcolor") && Shading != TEXT("unlit") && Shading != TEXT("wireframe"))
		return MCPError(TEXT("shading must be lit, flatColor, unlit or wireframe"));
	// Colours need a material that may be used on skeletal meshes, which the engine's basic shape material is
	// not (the renderer swaps in the default material). A transient one is built: unlit emissive for flat,
	// unlit and wireframe shading, so the pixels are the colour itself; base colour for lit.
	const bool bFlat = Shading == TEXT("flatcolor") || bAnyColor;
	UMaterialInterface* FlatBase = bFlat ? MCPPoseRenderColorMaterial(Shading != TEXT("lit")) : nullptr;
	if (bFlat && !FlatBase) return MCPError(TEXT("Could not build the colour material for the meshes"));

	// The preview world.
	FPoseRenderScene Scene;
	const UWorld::InitializationValues Init = UWorld::InitializationValues()
		.AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(false)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false)
		.SetTransactional(false).CreateFXSystem(false).CreateWorldPartition(false);
	Scene.World = UWorld::CreateWorld(EWorldType::EditorPreview, false,
		MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("UEMCP_PoseRender")),
		GetTransientPackage(), true, ERHIFeatureLevel::Num, &Init);
	if (!Scene.World) return MCPError(TEXT("Could not create the preview world"));
	GEngine->CreateNewWorldContext(EWorldType::EditorPreview).SetCurrentWorld(Scene.World);

	for (int32 i = 0; i < Meshes.Num(); ++i)
	{
		FPoseRenderMesh& M = Meshes[i];
		AActor* Actor = Scene.Spawn();
		if (!Actor) return MCPError(TEXT("Could not spawn a preview actor"));
		M.Poseable = Scene.Add<UPoseableMeshComponent>(Actor);
		M.Poseable->SetSkinnedAssetAndUpdate(M.Mesh, false);
		M.Poseable->SetRelativeTransform(M.Transform);
		M.Poseable->bComponentUseFixedSkelBounds = false;
		M.Poseable->RegisterComponent();
		if (Anim)
		{
			M.Evaluator = Scene.Add<USkeletalMeshComponent>(Actor);
			M.Evaluator->SetSkinnedAssetAndUpdate(M.Mesh, false);
			M.Evaluator->SetVisibility(false);
			M.Evaluator->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
			M.Evaluator->RegisterComponent();
			M.Evaluator->SetAnimationMode(EAnimationMode::AnimationSingleNode);
			M.Evaluator->SetAnimation(Anim);
			M.Evaluator->SetPlayRate(0.f);
			M.Evaluator->Stop();
		}
		if (bFlat)
		{
			for (int32 Slot = 0; Slot < M.Poseable->GetNumMaterials(); ++Slot)
			{
				FLinearColor ParentDefault;
				if (FlatBase->GetVectorParameterValue(FHashedMaterialParameterInfo(TEXT("Color")), ParentDefault))
				{
					UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(FlatBase, M.Poseable);
					MID->SetVectorParameterValue(TEXT("Color"), M.Color);
					M.Poseable->SetMaterial(Slot, MID);
				}
				else if (UMaterialInterface* Baked = MCPPoseRenderConstantMaterial(Shading != TEXT("lit"), M.Color))
				{
					M.Poseable->SetMaterial(Slot, Baked);
				}
			}
		}
	}

	// Lights: a key light from the front-left above, and a soft sky fill.
	AActor* LightActor = Scene.Spawn();
	auto* Key = Scene.Add<UDirectionalLightComponent>(LightActor);
	Key->SetIntensity(6.f);
	Key->SetRelativeRotation(FRotator(-40.f, -120.f, 0.f));
	Key->RegisterComponent();
	if (UTextureCube* Cubemap = LoadObject<UTextureCube>(nullptr, TEXT("/Engine/MapTemplates/Sky/DaylightAmbientCubemap.DaylightAmbientCubemap")))
	{
		auto* Sky = Scene.Add<USkyLightComponent>(LightActor);
		Sky->SourceType = SLS_SpecifiedCubemap;
		Sky->SetCubemap(Cubemap);
		Sky->SetIntensity(1.0f);
		Sky->RegisterComponent();
	}

	FAssetCompilingManager::Get().FinishAllCompilation();
	if (GShaderCompilingManager) GShaderCompilingManager->FinishAllCompilation();
	// The transient colour material must have its shaders before the capture, or the renderer draws the default
	// material in its place. Compile it outright when the edit did not start a compile.
	// The editor compiles a shader map's shaders on demand, when something first draws with them, and a
	// one-frame capture is that first draw, so finish the compile before it (the material actions do the same).
	bool bColorMaterialReady = !bFlat;
	TSet<UMaterialInterface*> ColorMaterials;
	for (FPoseRenderMesh& M : Meshes)
	{
		for (int32 Slot = 0; bFlat && Slot < M.Poseable->GetNumMaterials(); ++Slot)
		{
			if (UMaterialInterface* Used = M.Poseable->GetMaterial(Slot)) ColorMaterials.Add(Used->GetMaterial());
		}
	}
	if (bFlat)
	{
		bColorMaterialReady = true;
		for (UMaterialInterface* Used : ColorMaterials)
		{
			const MCPMaterialCompile::FOutcome Outcome = MCPMaterialCompile::Finish(Used);
			bColorMaterialReady &= Outcome.bChecked && Outcome.Errors.Num() == 0
				&& MCPMaterialCompile::HasShaderMap(Used->GetMaterialResource(UE_MCP_MATERIAL_RESOURCE_ARG));
		}
	}
	for (FPoseRenderMesh& M : Meshes) M.Poseable->MarkRenderStateDirty();

	UEMCP::SceneCapture::FTransientCapture Capture;
	FString Error;
	if (!Capture.Spawn(Scene.World, FVector::ZeroVector, FRotator::ZeroRotator, Resolution, Resolution, 30.f, Error)) return MCPError(Error);
	USceneCaptureComponent2D* Comp = Capture.GetComponent();
	Comp->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
	for (FPoseRenderMesh& M : Meshes) Comp->ShowOnlyComponent(M.Poseable);
	if (Shading == TEXT("unlit")) ApplyViewMode(VMI_Unlit, !bOrtho, Comp->ShowFlags);
	else if (Shading == TEXT("wireframe")) ApplyViewMode(VMI_Wireframe, !bOrtho, Comp->ShowFlags);
	Comp->ShowFlags.SetAtmosphere(false);
	Comp->ShowFlags.SetFog(false);
	Comp->ShowFlags.SetMotionBlur(false);
	Comp->ShowFlags.SetTemporalAA(false);
	auto& Post = Comp->PostProcessSettings;
	Post.bOverride_AutoExposureMethod = true;
	Post.AutoExposureMethod = AEM_Manual;
	Post.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	Post.AutoExposureApplyPhysicalCameraExposure = false;
	Post.bOverride_AutoExposureBias = true;
	Post.AutoExposureBias = 0.f;
	Post.bOverride_BloomIntensity = true;
	Post.BloomIntensity = 0.f;
	Post.bOverride_VignetteIntensity = true;
	Post.VignetteIntensity = 0.f;
	Comp->PostProcessBlendWeight = 1.f;
	const TSharedPtr<FJsonObject>* BackgroundObj = nullptr;
	Capture.GetTarget()->ClearColor = TryGetObjectParam(Params, TEXT("background"), BackgroundObj) && BackgroundObj
		? MCPPoseRenderColor(*BackgroundObj) : FLinearColor(0.18f, 0.18f, 0.18f, 1.f);
	if (bOrtho) Comp->ProjectionType = ECameraProjectionMode::Orthographic;

	const FString FrameBone = OptionalString(Params, TEXT("frameBone"));
	const double FrameSize = OptionalNumber(Params, TEXT("frameSizeCm"), 0.0);
	const bool bBand = HasParam(Params, TEXT("frameZMin")) || HasParam(Params, TEXT("frameZMax"));

	TArray<TSharedPtr<FJsonValue>> Images;
	TArray<FString> MissingBones;
	for (const double Time : Times)
	{
		for (FPoseRenderMesh& M : Meshes) MCPPoseRenderApplyPose(M, Anim, Time, BoneRotations, MissingBones);
		Scene.World->SendAllEndOfFrameUpdates();

		// What to frame: the whole posed set, a cube around a bone, or a height band of the set.
		FBox Bounds(ForceInit);
		for (FPoseRenderMesh& M : Meshes) Bounds += M.Poseable->Bounds.GetBox();
		if (!FrameBone.IsEmpty())
		{
			bool bFound = false;
			for (FPoseRenderMesh& M : Meshes)
			{
				if (M.Mesh->GetRefSkeleton().FindBoneIndex(FName(*FrameBone)) == INDEX_NONE) continue;
				const FVector Center = M.Poseable->GetBoneLocationByName(FName(*FrameBone), EBoneSpaces::WorldSpace);
				const double Half = (FrameSize > 0.0 ? FrameSize : 50.0) * 0.5;
				Bounds = FBox(Center - FVector(Half), Center + FVector(Half));
				bFound = true;
				break;
			}
			if (!bFound) return MCPError(FString::Printf(TEXT("No mesh has a bone named '%s'"), *FrameBone));
		}
		else if (bBand && Bounds.IsValid)
		{
			Bounds.Min.Z = FMath::Max(Bounds.Min.Z, OptionalNumber(Params, TEXT("frameZMin"), Bounds.Min.Z));
			Bounds.Max.Z = FMath::Min(Bounds.Max.Z, OptionalNumber(Params, TEXT("frameZMax"), Bounds.Max.Z));
			if (Bounds.Max.Z <= Bounds.Min.Z) return MCPError(TEXT("frameZMin..frameZMax does not overlap the meshes"));
		}
		if (!Bounds.IsValid || Bounds.GetExtent().IsNearlyZero()) return MCPError(TEXT("The posed meshes have empty bounds"));

		const FVector Center = Bounds.GetCenter();
		for (const TPair<FString, FVector>& View : Views)
		{
			const FVector Dir = View.Value;
			const FRotator Rotation = (-Dir).Rotation();
			const FVector Right = Rotation.RotateVector(FVector::YAxisVector);
			const FVector Up = Rotation.RotateVector(FVector::ZAxisVector);
			double HalfW = 0, HalfH = 0, Depth = 0;
			for (int32 Corner = 0; Corner < 8; ++Corner)
			{
				const FVector Offset = FVector(Corner & 1 ? Bounds.Max.X : Bounds.Min.X, Corner & 2 ? Bounds.Max.Y : Bounds.Min.Y,
					Corner & 4 ? Bounds.Max.Z : Bounds.Min.Z) - Center;
				HalfW = FMath::Max(HalfW, FMath::Abs(FVector::DotProduct(Offset, Right)));
				HalfH = FMath::Max(HalfH, FMath::Abs(FVector::DotProduct(Offset, Up)));
				Depth = FMath::Max(Depth, FMath::Abs(FVector::DotProduct(Offset, Dir)));
			}
			const double Half = FMath::Max(HalfW, HalfH) * 1.08;
			double Distance;
			if (bOrtho)
			{
				Comp->OrthoWidth = static_cast<float>(Half * 2.0);
				Distance = Depth + 1000.0;
			}
			else
			{
				Distance = Depth + Half / FMath::Tan(FMath::DegreesToRadians(15.0));
			}
			const FVector Location = Center + Dir * Distance;
			Capture.SetView(Location, Rotation, 30.f);
			Capture.Capture(true);

			const FString Stem = FString::Printf(TEXT("%s_t%s_%s"), *Prefix,
				*FString::Printf(TEXT("%.3f"), Time).Replace(TEXT("."), TEXT("_")), *FPaths::MakeValidFileName(View.Key));
			const FString File = FPaths::Combine(OutputDir, Stem + TEXT(".png"));
			int64 Size = 0;
			if (!Capture.ExportPng(File, Size, Error)) return MCPError(FString::Printf(TEXT("Could not write %s: %s"), *File, *Error));
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("file"), File);
			Row->SetNumberField(TEXT("sizeBytes"), static_cast<double>(Size));
			Row->SetNumberField(TEXT("time"), Time);
			Row->SetStringField(TEXT("view"), View.Key);
			Row->SetObjectField(TEXT("cameraLocation"), MCPVec3ToJsonObject(Location));
			Row->SetObjectField(TEXT("cameraRotation"), MCPRotatorToJsonObject(Rotation));
			Row->SetNumberField(TEXT("frameWidthCm"), Half * 2.0);
			TSharedPtr<FJsonObject> B = MakeShared<FJsonObject>();
			B->SetObjectField(TEXT("min"), MCPVec3ToJsonObject(Bounds.Min));
			B->SetObjectField(TEXT("max"), MCPVec3ToJsonObject(Bounds.Max));
			Row->SetObjectField(TEXT("framedBounds"), B);
			Images.Add(MakeShared<FJsonValueObject>(Row));
		}
	}

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	Result->SetNumberField(TEXT("imageCount"), Images.Num());
	Result->SetArrayField(TEXT("images"), Images);
	Result->SetStringField(TEXT("shading"), Shading);
	Result->SetStringField(TEXT("projection"), bOrtho ? TEXT("orthographic") : TEXT("perspective"));
	TArray<TSharedPtr<FJsonValue>> Colors;
	for (const FPoseRenderMesh& M : Meshes)
	{
		TSharedPtr<FJsonObject> C = MakeShared<FJsonObject>();
		C->SetStringField(TEXT("meshPath"), M.Mesh->GetPathName());
		const FColor Srgb = M.Color.ToFColorSRGB();
		C->SetStringField(TEXT("color"), FString::Printf(TEXT("#%02x%02x%02x"), Srgb.R, Srgb.G, Srgb.B));
		C->SetNumberField(TEXT("materialSlots"), M.Poseable->GetNumMaterials());
		Colors.Add(MakeShared<FJsonValueObject>(C));
	}
	Result->SetArrayField(TEXT("meshes"), Colors);
	if (bFlat)
	{
		Result->SetBoolField(TEXT("colorMaterialReady"), bColorMaterialReady);
		if (!bColorMaterialReady)
		{
			Result->SetStringField(TEXT("warning"), TEXT("The colour material's shaders were not ready, so the meshes may show the default material instead of their colours"));
		}
	}
	if (MissingBones.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> Missing;
		for (const FString& Bone : MissingBones) Missing.Add(MakeShared<FJsonValueString>(Bone));
		Result->SetArrayField(TEXT("bonesNotOnEveryMesh"), Missing);
	}
	return MCPResult(Result);
}
