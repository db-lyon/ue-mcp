// animation(measure_pose) (#1808): pose-relative measurements over a clip's
// timeline, computed in the editor from component-space bone transforms, so a
// caller asks for "chest yaw against hip yaw" instead of pulling every bone at
// every sample and doing the frame maths itself.
//
// Translation-unit partition of FAnimationHandlers; registration lives in
// AnimationHandlers.cpp.

#include "AnimationHandlers.h"
#include "HandlerUtils.h"

#include "AnimPose.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"

namespace
{
	struct FMCPPoseMeasure
	{
		FString Type;
		FString Name;
		TArray<FName> Bones;
		TArray<FName> Against;
		FName Bone;
		TArray<FName> Right;
		TArray<FName> Origin;
	};

	bool MCPPoseMeasureNames(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, TArray<FName>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Obj->TryGetArrayField(Field, Arr) || !Arr) return false;
		for (const TSharedPtr<FJsonValue>& V : *Arr) Out.Add(FName(*V->AsString()));
		return true;
	}

	/** Yaw in degrees of the horizontal projection of the line A->B. */
	double MCPPoseMeasureYaw(const FVector& A, const FVector& B)
	{
		const FVector D = B - A;
		return FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X));
	}

	double MCPPoseMeasureWrap(double Deg)
	{
		return FRotator::NormalizeAxis(Deg);
	}
}

TSharedPtr<FJsonValue> FAnimationHandlers::MeasurePose(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("measures"), TEXT("times"), TEXT("sampleCount"), TEXT("skeletalMeshPath") });
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	const TArray<TSharedPtr<FJsonValue>>* MeasureValues = nullptr;
	if (!TryGetArrayParam(Params, TEXT("measures"), MeasureValues) || !MeasureValues || MeasureValues->Num() == 0)
	{
		return MCPError(TEXT("measures lists what to compute: {type: distance, bones: [a, b]}, {type: yaw, bones: [a, b], against?: [c, d]} or {type: lateral, bone, right: [a, b], origin?: [bones]}"));
	}
	TArray<FMCPPoseMeasure> Measures;
	for (int32 i = 0; i < MeasureValues->Num(); ++i)
	{
		const TSharedPtr<FJsonObject>* MObj = nullptr;
		if (!(*MeasureValues)[i]->TryGetObject(MObj) || !MObj) return MCPError(FString::Printf(TEXT("measures[%d] is not an object"), i));
		FMCPPoseMeasure M;
		M.Type = (*MObj)->GetStringField(TEXT("type")).ToLower();
		M.Name = (*MObj)->HasField(TEXT("name")) ? (*MObj)->GetStringField(TEXT("name")) : FString::Printf(TEXT("%s_%d"), *M.Type, i);
		MCPPoseMeasureNames(*MObj, TEXT("bones"), M.Bones);
		MCPPoseMeasureNames(*MObj, TEXT("against"), M.Against);
		MCPPoseMeasureNames(*MObj, TEXT("right"), M.Right);
		MCPPoseMeasureNames(*MObj, TEXT("origin"), M.Origin);
		if ((*MObj)->HasField(TEXT("bone"))) M.Bone = FName(*(*MObj)->GetStringField(TEXT("bone")));
		if (M.Type == TEXT("distance") || M.Type == TEXT("yaw"))
		{
			if (M.Bones.Num() != 2) return MCPError(FString::Printf(TEXT("measures[%d]: %s takes bones: [a, b]"), i, *M.Type));
			if (M.Type == TEXT("yaw") && M.Against.Num() != 0 && M.Against.Num() != 2) return MCPError(FString::Printf(TEXT("measures[%d]: against takes two bones"), i));
		}
		else if (M.Type == TEXT("lateral"))
		{
			if (M.Bone.IsNone() || M.Right.Num() != 2) return MCPError(FString::Printf(TEXT("measures[%d]: lateral takes bone and right: [a, b]"), i));
		}
		else
		{
			return MCPError(FString::Printf(TEXT("measures[%d]: type is distance, yaw or lateral, not '%s'"), i, *M.Type));
		}
		Measures.Add(MoveTemp(M));
	}

	UAnimSequence* Seq = LoadAssetByPath<UAnimSequence>(AssetPath);
	if (!Seq || !Seq->GetSkeleton()) return MCPAssetLoadError(AssetPath, TEXT("UAnimSequence"));
	USkeletalMesh* Mesh = nullptr;
	const FString MeshPath = OptionalString(Params, TEXT("skeletalMeshPath"));
	if (!MeshPath.IsEmpty())
	{
		Mesh = LoadAssetByPath<USkeletalMesh>(MeshPath);
		if (!Mesh) return MCPAssetLoadError(MeshPath, TEXT("USkeletalMesh"));
	}
	const FReferenceSkeleton& Ref = Seq->GetSkeleton()->GetReferenceSkeleton();
	TArray<FString> Unknown;
	auto Check = [&Ref, &Unknown](const FName& B) { if (!B.IsNone() && Ref.FindBoneIndex(B) == INDEX_NONE) Unknown.AddUnique(B.ToString()); };
	for (const FMCPPoseMeasure& M : Measures)
	{
		for (const FName& B : M.Bones) Check(B);
		for (const FName& B : M.Against) Check(B);
		for (const FName& B : M.Right) Check(B);
		for (const FName& B : M.Origin) Check(B);
		Check(M.Bone);
	}
	if (Unknown.Num() > 0) return MCPError(FString::Printf(TEXT("Not bones of %s: %s"), *Seq->GetSkeleton()->GetName(), *FString::Join(Unknown, TEXT(", "))));

	const double Length = Seq->GetPlayLength();
	TArray<double> Times;
	const TArray<TSharedPtr<FJsonValue>>* TimeValues = nullptr;
	if (TryGetArrayParam(Params, TEXT("times"), TimeValues) && TimeValues && TimeValues->Num() > 0)
	{
		for (const TSharedPtr<FJsonValue>& V : *TimeValues) Times.Add(FMath::Clamp(V->AsNumber(), 0.0, Length));
	}
	else
	{
		const int32 Samples = FMath::Clamp(OptionalInt(Params, TEXT("sampleCount"), 30), 1, 2000);
		for (int32 i = 0; i < Samples; ++i) Times.Add(Samples == 1 ? 0.0 : Length * i / (Samples - 1));
	}

	FAnimPoseEvaluationOptions Options;
	Options.EvaluationType = EAnimDataEvalType::Raw;
	Options.bShouldRetarget = Mesh != nullptr;
	Options.bExtractRootMotion = false;
	Options.bRetrieveAdditiveAsFullPose = true;
	Options.bEvaluateCurves = false;
	Options.OptionalSkeletalMesh = Mesh;

	TArray<TArray<double>> Series;
	Series.SetNum(Measures.Num());
	for (double T : Times)
	{
		FAnimPose Pose;
		UAnimPoseExtensions::GetAnimPoseAtTime(Seq, T, Options, Pose);
		auto At = [&Pose](const FName& B) { return UAnimPoseExtensions::GetBonePose(Pose, B, EAnimPoseSpaces::World).GetLocation(); };
		for (int32 m = 0; m < Measures.Num(); ++m)
		{
			const FMCPPoseMeasure& M = Measures[m];
			double V = 0.0;
			if (M.Type == TEXT("distance"))
			{
				V = FVector::Dist(At(M.Bones[0]), At(M.Bones[1]));
			}
			else if (M.Type == TEXT("yaw"))
			{
				V = MCPPoseMeasureYaw(At(M.Bones[0]), At(M.Bones[1]));
				if (M.Against.Num() == 2) V = MCPPoseMeasureWrap(V - MCPPoseMeasureYaw(At(M.Against[0]), At(M.Against[1])));
			}
			else
			{
				const FVector A = At(M.Right[0]);
				const FVector B = At(M.Right[1]);
				FVector Axis = B - A;
				Axis.Z = 0.0;
				Axis = Axis.GetSafeNormal();
				FVector Origin = (A + B) * 0.5;
				if (M.Origin.Num() > 0)
				{
					Origin = FVector::ZeroVector;
					for (const FName& O : M.Origin) Origin += At(O);
					Origin /= M.Origin.Num();
				}
				V = FVector::DotProduct(At(M.Bone) - Origin, Axis);
			}
			Series[m].Add(V);
		}
	}

	TArray<TSharedPtr<FJsonValue>> Out;
	for (int32 m = 0; m < Measures.Num(); ++m)
	{
		TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("name"), Measures[m].Name);
		O->SetStringField(TEXT("type"), Measures[m].Type);
		O->SetStringField(TEXT("unit"), Measures[m].Type == TEXT("yaw") ? TEXT("degrees") : TEXT("cm"));
		TArray<TSharedPtr<FJsonValue>> Values;
		double Min = TNumericLimits<double>::Max(), Max = TNumericLimits<double>::Lowest(), Sum = 0.0;
		for (double V : Series[m])
		{
			Values.Add(MakeShared<FJsonValueNumber>(V));
			Min = FMath::Min(Min, V);
			Max = FMath::Max(Max, V);
			Sum += V;
		}
		O->SetArrayField(TEXT("values"), Values);
		O->SetNumberField(TEXT("min"), Min);
		O->SetNumberField(TEXT("max"), Max);
		O->SetNumberField(TEXT("mean"), Series[m].Num() ? Sum / Series[m].Num() : 0.0);
		Out.Add(MakeShared<FJsonValueObject>(O));
	}
	TArray<TSharedPtr<FJsonValue>> TimeJson;
	for (double T : Times) TimeJson.Add(MakeShared<FJsonValueNumber>(T));

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), Seq->GetPathName());
	Result->SetNumberField(TEXT("playLength"), Length);
	Result->SetStringField(TEXT("space"), TEXT("component; yaw is the horizontal (XY) angle, lateral the signed distance along the horizontal right axis"));
	Result->SetArrayField(TEXT("times"), TimeJson);
	Result->SetArrayField(TEXT("measures"), Out);
	return MCPResult(Result);
}
