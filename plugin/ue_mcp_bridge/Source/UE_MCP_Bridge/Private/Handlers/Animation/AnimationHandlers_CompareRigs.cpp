// compare_rigs (#2190): whether a rig from another source can play a project
// skeleton's animations as it is, after a fit, or only through a retarget.
// A member of FAnimationHandlers in its own translation unit; registration
// stays in AnimationHandlers.cpp. The comparison itself is in
// HandlerRigCompare.h, which asset(fit_rigged_mesh_to_skeleton) reuses.

#include "AnimationHandlers.h"
#include "HandlerUtils.h"
#include "HandlerRigCompare.h"
#include "HandlerRigImport.h"

TSharedPtr<FJsonValue> FAnimationHandlers::CompareRigs(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	MCPReadParamsAhead(Params, { TEXT("a"), TEXT("b"), TEXT("angleToleranceDegrees"), TEXT("distanceToleranceCm") });
	FString InputA, InputB;
	if (auto Err = RequireString(Params, TEXT("a"), InputA)) return Err;
	if (auto Err = RequireString(Params, TEXT("b"), InputB)) return Err;
	const double AngleTolerance = OptionalNumber(Params, TEXT("angleToleranceDegrees"), 5.0);
	const double DistanceTolerance = OptionalNumber(Params, TEXT("distanceToleranceCm"), 2.0);
	if (!FMath::IsFinite(AngleTolerance) || AngleTolerance < 0.0 || AngleTolerance > 180.0)
	{
		return MCPError(TEXT("angleToleranceDegrees must be a number from 0 to 180"));
	}
	if (!FMath::IsFinite(DistanceTolerance) || DistanceTolerance < 0.0)
	{
		return MCPError(TEXT("distanceToleranceCm must be a finite number, 0 or more"));
	}

	MCPRigCompare::FRig A, B;
	{
		// A file is imported into a scratch folder that is deleted before this returns.
		MCPRigImport::FScratchFolder Scratch(TEXT("RigCompare"));
		if (auto Err = MCPRigImport::LoadRig(InputA, TEXT("a"), Scratch, A)) return Err;
		if (auto Err = MCPRigImport::LoadRig(InputB, TEXT("b"), Scratch, B)) return Err;
	}
	if (A.Num() == 0 || B.Num() == 0)
	{
		return MCPError(FString::Printf(TEXT("%s has no bones"), A.Num() == 0 ? TEXT("a") : TEXT("b")));
	}

	const MCPRigCompare::FComparison C = MCPRigCompare::Compare(A, B, AngleTolerance, DistanceTolerance);
	auto Result = MCPSuccess();
	Result->SetObjectField(TEXT("a"), MCPRigCompare::RigToJson(A));
	Result->SetObjectField(TEXT("b"), MCPRigCompare::RigToJson(B));
	Result->SetStringField(TEXT("verdict"), C.Verdict);
	TArray<TSharedPtr<FJsonValue>> Reasons;
	for (const FString& Reason : C.Reasons) Reasons.Add(MakeShared<FJsonValueString>(Reason));
	Result->SetArrayField(TEXT("reasons"), Reasons);
	Result->SetArrayField(TEXT("onlyInA"), MCPRigCompare::NamesToJson(C.OnlyInA));
	Result->SetArrayField(TEXT("onlyInB"), MCPRigCompare::NamesToJson(C.OnlyInB));
	Result->SetObjectField(TEXT("normalization"), MCPRigCompare::NormalizationToJson(C));
	Result->SetObjectField(TEXT("summary"), MCPRigCompare::SummaryToJson(C));
	Result->SetArrayField(TEXT("bones"), MCPRigCompare::BonesToJson(C));
	auto Tolerances = MakeShared<FJsonObject>();
	Tolerances->SetNumberField(TEXT("angleDegrees"), AngleTolerance);
	Tolerances->SetNumberField(TEXT("distanceCm"), DistanceTolerance);
	Tolerances->SetNumberField(TEXT("heightRatio"), MCPRigCompare::HeightRatioTolerance);
	Result->SetObjectField(TEXT("tolerances"), Tolerances);
	return MCPResult(Result);
}
