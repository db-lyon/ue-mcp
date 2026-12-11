// animation(dump_bone_poses) (#1867): every bone's transform at every frame of
// many AnimSequences, written to a file in one call. analyze_animation samples
// one clip per call, and an offline analysis of a few hundred clips needs them
// all. JSON for anything that reads it, or float32 for size: a flat little-endian
// array with a JSON manifest beside it giving the layout.
//
// Translation-unit partition of FAnimationHandlers; registration lives in
// AnimationHandlers.cpp.

#include "AnimationHandlers.h"
#include "HandlerUtils.h"

#include "AnimPose.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
	/** 10 floats per bone: translation xyz, rotation quaternion xyzw, scale xyz. */
	constexpr int32 MCPPoseDumpStride = 10;

	void MCPPoseDumpAppend(TArray<float>& Out, const FTransform& T)
	{
		const FVector L = T.GetLocation();
		const FQuat Q = T.GetRotation();
		const FVector S = T.GetScale3D();
		Out.Append({ (float)L.X, (float)L.Y, (float)L.Z, (float)Q.X, (float)Q.Y, (float)Q.Z, (float)Q.W, (float)S.X, (float)S.Y, (float)S.Z });
	}
}

TSharedPtr<FJsonValue> FAnimationHandlers::DumpBonePoses(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("assetPaths"), TEXT("bones"), TEXT("frames"), TEXT("space"), TEXT("skeletalMeshPath"), TEXT("outputPath"), TEXT("format") });
	const TArray<TSharedPtr<FJsonValue>>* AssetValues = nullptr;
	if (!TryGetArrayParam(Params, TEXT("assetPaths"), AssetValues) || !AssetValues || AssetValues->Num() == 0 || AssetValues->Num() > 2000)
	{
		return MCPError(TEXT("assetPaths lists the AnimSequences to dump (1 to 2000)"));
	}
	FString OutputPath;
	if (auto Err = RequireString(Params, TEXT("outputPath"), OutputPath)) return Err;
	const FString Format = OptionalString(Params, TEXT("format"), TEXT("json")).ToLower();
	if (Format != TEXT("json") && Format != TEXT("float32")) return MCPError(TEXT("format is json or float32"));
	const FString Space = OptionalString(Params, TEXT("space"), TEXT("local")).ToLower();
	if (Space != TEXT("local") && Space != TEXT("component")) return MCPError(TEXT("space is local (parent-relative, default) or component"));
	const EAnimPoseSpaces PoseSpace = Space == TEXT("local") ? EAnimPoseSpaces::Local : EAnimPoseSpaces::World;
	TArray<FName> WantedBones;
	const TArray<TSharedPtr<FJsonValue>>* BoneValues = nullptr;
	if (TryGetArrayParam(Params, TEXT("bones"), BoneValues) && BoneValues)
	{
		for (const TSharedPtr<FJsonValue>& V : *BoneValues) WantedBones.Add(FName(*V->AsString()));
	}
	TArray<int32> WantedFrames;
	const TArray<TSharedPtr<FJsonValue>>* FrameValues = nullptr;
	if (TryGetArrayParam(Params, TEXT("frames"), FrameValues) && FrameValues)
	{
		for (const TSharedPtr<FJsonValue>& V : *FrameValues) WantedFrames.Add(static_cast<int32>(V->AsNumber()));
	}
	USkeletalMesh* Mesh = nullptr;
	const FString MeshPath = OptionalString(Params, TEXT("skeletalMeshPath"));
	if (!MeshPath.IsEmpty())
	{
		Mesh = LoadAssetByPath<USkeletalMesh>(MeshPath);
		if (!Mesh) return MCPAssetLoadError(MeshPath, TEXT("USkeletalMesh"));
	}
	FString Absolute;
	if (auto Err = MCPRequireWritablePath(OutputPath, Absolute)) return Err;

	FAnimPoseEvaluationOptions Options;
	Options.EvaluationType = EAnimDataEvalType::Raw;
	Options.bShouldRetarget = Mesh != nullptr;
	Options.bExtractRootMotion = false;
	Options.bRetrieveAdditiveAsFullPose = true;
	Options.bEvaluateCurves = false;
	Options.OptionalSkeletalMesh = Mesh;

	TArray<float> Floats;
	TArray<TSharedPtr<FJsonValue>> Clips;
	TArray<TSharedPtr<FJsonValue>> Failed;
	int64 Samples = 0;
	for (const TSharedPtr<FJsonValue>& V : *AssetValues)
	{
		const FString Path = V->AsString();
		UAnimSequence* Seq = LoadAssetByPath<UAnimSequence>(Path);
		if (!Seq || !Seq->GetSkeleton())
		{
			TSharedPtr<FJsonObject> F = MakeShared<FJsonObject>();
			F->SetStringField(TEXT("path"), Path);
			F->SetStringField(TEXT("error"), TEXT("not an AnimSequence with a skeleton"));
			Failed.Add(MakeShared<FJsonValueObject>(F));
			continue;
		}
		const FReferenceSkeleton& Ref = Seq->GetSkeleton()->GetReferenceSkeleton();
		TArray<FName> Bones = WantedBones;
		if (Bones.Num() == 0)
		{
			for (int32 i = 0; i < Ref.GetNum(); ++i) Bones.Add(Ref.GetBoneName(i));
		}
		const int32 NumFrames = Seq->GetNumberOfSampledKeys();
		TArray<int32> Frames = WantedFrames;
		if (Frames.Num() == 0)
		{
			for (int32 f = 0; f < NumFrames; ++f) Frames.Add(f);
		}
		Frames.RemoveAll([NumFrames](int32 F) { return F < 0 || F >= NumFrames; });

		TSharedPtr<FJsonObject> Clip = MakeShared<FJsonObject>();
		Clip->SetStringField(TEXT("path"), Seq->GetPathName());
		Clip->SetStringField(TEXT("skeleton"), Seq->GetSkeleton()->GetPathName());
		Clip->SetNumberField(TEXT("frameRate"), Seq->GetSamplingFrameRate().AsDecimal());
		Clip->SetNumberField(TEXT("numFrames"), NumFrames);
		Clip->SetArrayField(TEXT("bones"), MCPStringListToJson([&Bones]() { TArray<FString> S; for (const FName& B : Bones) S.Add(B.ToString()); return S; }()));
		TArray<TSharedPtr<FJsonValue>> FrameIndices;
		for (int32 F : Frames) FrameIndices.Add(MakeShared<FJsonValueNumber>(F));
		Clip->SetArrayField(TEXT("frames"), FrameIndices);
		if (Format == TEXT("float32")) Clip->SetNumberField(TEXT("floatOffset"), Floats.Num());

		TArray<TSharedPtr<FJsonValue>> Poses;
		TArray<FString> MissingBones;
		for (int32 F : Frames)
		{
			FAnimPose Pose;
			UAnimPoseExtensions::GetAnimPoseAtFrame(Seq, F, Options, Pose);
			TArray<TSharedPtr<FJsonValue>> Row;
			for (const FName& Bone : Bones)
			{
				const bool bKnown = Ref.FindBoneIndex(Bone) != INDEX_NONE;
				if (!bKnown && F == Frames[0]) MissingBones.Add(Bone.ToString());
				const FTransform T = bKnown ? UAnimPoseExtensions::GetBonePose(Pose, Bone, PoseSpace) : FTransform::Identity;
				if (Format == TEXT("float32"))
				{
					MCPPoseDumpAppend(Floats, T);
				}
				else
				{
					TArray<float> Ten;
					MCPPoseDumpAppend(Ten, T);
					TArray<TSharedPtr<FJsonValue>> Nums;
					for (float X : Ten) Nums.Add(MakeShared<FJsonValueNumber>(X));
					Row.Add(MakeShared<FJsonValueArray>(Nums));
				}
				++Samples;
			}
			if (Format == TEXT("json")) Poses.Add(MakeShared<FJsonValueArray>(Row));
		}
		if (Format == TEXT("json")) Clip->SetArrayField(TEXT("poses"), Poses);
		if (MissingBones.Num() > 0) Clip->SetArrayField(TEXT("bonesNotOnSkeleton"), MCPStringListToJson(MissingBones));
		Clips.Add(MakeShared<FJsonValueObject>(Clip));
	}

	TSharedPtr<FJsonObject> Doc = MakeShared<FJsonObject>();
	Doc->SetStringField(TEXT("format"), Format == TEXT("json") ? TEXT("ue-mcp.bone-poses/1") : TEXT("ue-mcp.bone-poses-float32/1"));
	Doc->SetStringField(TEXT("space"), Space);
	Doc->SetStringField(TEXT("transformLayout"), TEXT("[tx, ty, tz, qx, qy, qz, qw, sx, sy, sz]"));
	if (Format == TEXT("float32"))
	{
		Doc->SetStringField(TEXT("binaryLayout"), TEXT("little-endian float32; clip c starts at clips[c].floatOffset; then frames x bones x 10"));
	}
	Doc->SetArrayField(TEXT("clips"), Clips);
	FString Text;
	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
	FJsonSerializer::Serialize(Doc.ToSharedRef(), Writer);

	FString ManifestPath = Absolute;
	FString BinaryPath;
	if (Format == TEXT("float32"))
	{
		BinaryPath = Absolute;
		ManifestPath = FPaths::ChangeExtension(Absolute, TEXT("json"));
		if (ManifestPath == BinaryPath) ManifestPath += TEXT(".json");
		TArray<uint8> Bytes;
		Bytes.Append(reinterpret_cast<const uint8*>(Floats.GetData()), Floats.Num() * sizeof(float));
		if (!FFileHelper::SaveArrayToFile(Bytes, *BinaryPath)) return MCPError(FString::Printf(TEXT("Failed to write %s"), *BinaryPath));
	}
	if (!FFileHelper::SaveStringToFile(Text, *ManifestPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		return MCPError(FString::Printf(TEXT("Failed to write %s"), *ManifestPath));
	}

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	Result->SetStringField(TEXT("outputPath"), Format == TEXT("float32") ? BinaryPath : ManifestPath);
	if (Format == TEXT("float32")) Result->SetStringField(TEXT("manifestPath"), ManifestPath);
	Result->SetStringField(TEXT("format"), Format);
	Result->SetNumberField(TEXT("clips"), Clips.Num());
	Result->SetNumberField(TEXT("boneSamples"), static_cast<double>(Samples));
	Result->SetArrayField(TEXT("failed"), Failed);
	return MCPResult(Result);
}
