#include "SkeletalMeshHandlers.h"

#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "HandlerSkinSection.h"
#include "SkeletalMeshVertexRead.h"

#include "Engine/SkeletalMesh.h"
// FSkeletalMeshLODInfo. 5.5+ reaches it transitively; 5.4 does not.
#include "Engine/SkinnedAssetCommon.h"
#include "SkeletalMeshEditorSubsystem.h"

#include "BoneWeights.h"
#include "GPUSkinVertexFactory.h"
#include "MeshDescription.h"
#include "ScopedTransaction.h"
#include "SkeletalMeshAttributes.h"

namespace
{
	constexpr int32 MCPSkinWeightMaxVerticesPerCall = 256;
	constexpr int32 MCPSkinWeightMaxInputInfluences = 64;

	struct FTargetLod
	{
		int32 Index = INDEX_NONE;
		FSkeletalMeshBuildSettings Before;
	};

	TSharedPtr<FJsonValue> ResolveTargetLods(
		const TSharedPtr<FJsonObject>& Params,
		USkeletalMesh* Mesh,
		TArray<FTargetLod>& OutLods)
	{
		if (!Mesh) return MCPError(TEXT("SkeletalMesh is null"));
		const int32 LodCount = Mesh->GetLODNum();
		if (LodCount <= 0) return MCPError(TEXT("SkeletalMesh has no LODs"));

		const bool bAllLods = OptionalBool(Params, TEXT("allLods"), false);
		if (bAllLods && HasParam(Params, TEXT("lodIndex")))
		{
			return MCPError(TEXT("Specify either allLods=true or lodIndex, not both"));
		}

		TArray<int32> Indices;
		if (bAllLods)
		{
			for (int32 Index = 0; Index < LodCount; ++Index) Indices.Add(Index);
		}
		else
		{
			int32 LodIndex = 0;
			if (HasParam(Params, TEXT("lodIndex")))
			{
				double LodNumber = 0.0;
				if (!TryGetNumberParam(Params, TEXT("lodIndex"), LodNumber)
					|| !FMath::IsFinite(LodNumber)
					|| !FMath::IsNearlyEqual(LodNumber, FMath::RoundToDouble(LodNumber)))
				{
					return MCPError(TEXT("lodIndex must be a finite integer"));
				}
				if (LodNumber < static_cast<double>(MIN_int32) || LodNumber > static_cast<double>(MAX_int32))
				{
					return MCPError(TEXT("lodIndex is outside the supported integer range"));
				}
				LodIndex = static_cast<int32>(LodNumber);
			}
			Indices.Add(LodIndex);
		}

		for (const int32 Index : Indices)
		{
			if (Index < 0 || Index >= LodCount)
			{
				return MCPError(FString::Printf(TEXT("Invalid lodIndex %d; mesh has %d LODs"), Index, LodCount));
			}
			FTargetLod& Target = OutLods.AddDefaulted_GetRef();
			Target.Index = Index;
			USkeletalMeshEditorSubsystem::GetLodBuildSettings(Mesh, Index, Target.Before);
		}
		return nullptr;
	}

	TSharedPtr<FJsonObject> SerializeBuildSettings(const FSkeletalMeshBuildSettings& Settings)
	{
		auto Out = MakeShared<FJsonObject>();
		Out->SetBoolField(TEXT("bRecomputeNormals"), Settings.bRecomputeNormals);
		Out->SetBoolField(TEXT("bRecomputeTangents"), Settings.bRecomputeTangents);
		Out->SetBoolField(TEXT("bUseMikkTSpace"), Settings.bUseMikkTSpace);
		Out->SetBoolField(TEXT("bComputeWeightedNormals"), Settings.bComputeWeightedNormals);
		Out->SetBoolField(TEXT("bRemoveDegenerates"), Settings.bRemoveDegenerates);
		Out->SetBoolField(TEXT("bUseHighPrecisionTangentBasis"), Settings.bUseHighPrecisionTangentBasis);
		Out->SetBoolField(TEXT("bUseHighPrecisionSkinWeights"), Settings.bUseHighPrecisionSkinWeights);
		Out->SetBoolField(TEXT("bUseFullPrecisionUVs"), Settings.bUseFullPrecisionUVs);
		Out->SetBoolField(TEXT("bUseBackwardsCompatibleF16TruncUVs"), Settings.bUseBackwardsCompatibleF16TruncUVs);
#if UE_MCP_HAS_5_8_API
		Out->SetBoolField(TEXT("bOptimizeForInstancing"), Settings.bOptimizeForInstancing);
#endif
		Out->SetNumberField(TEXT("thresholdPosition"), Settings.ThresholdPosition);
		Out->SetNumberField(TEXT("thresholdTangentNormal"), Settings.ThresholdTangentNormal);
		Out->SetNumberField(TEXT("thresholdUV"), Settings.ThresholdUV);
		Out->SetNumberField(TEXT("morphThresholdPosition"), Settings.MorphThresholdPosition);
		Out->SetNumberField(TEXT("boneInfluenceLimit"), Settings.BoneInfluenceLimit);
		return Out;
	}

	TSharedPtr<FJsonObject> MakeLodResult(int32 Index, const FSkeletalMeshBuildSettings& Before, const FSkeletalMeshBuildSettings& After)
	{
		auto Lod = MakeShared<FJsonObject>();
		Lod->SetNumberField(TEXT("lodIndex"), Index);
		Lod->SetObjectField(TEXT("beforeBuildSettings"), SerializeBuildSettings(Before));
		Lod->SetObjectField(TEXT("afterBuildSettings"), SerializeBuildSettings(After));
#if UE_MCP_HAS_5_8_API
		Lod->SetBoolField(TEXT("beforeOptimizeForInstancing"), Before.bOptimizeForInstancing);
		Lod->SetBoolField(TEXT("afterOptimizeForInstancing"), After.bOptimizeForInstancing);
		Lod->SetBoolField(TEXT("changed"), Before.bOptimizeForInstancing != After.bOptimizeForInstancing);
#else
		// Every field below reports one 5.8-only build setting, so on an older
		// engine they are omitted and named instead. Reporting false would say
		// the flag is off, which is a different answer from the engine having no
		// such flag at all.
		Lod->SetStringField(TEXT("optimizeForInstancingNote"),
			TEXT("beforeOptimizeForInstancing, afterOptimizeForInstancing, changed and ")
			TEXT("buildSettings.bOptimizeForInstancing are omitted: ")
			TEXT("FSkeletalMeshBuildSettings::bOptimizeForInstancing needs UE 5.8, and this editor is older."));
#endif
		return Lod;
	}

	struct FMCPSkinWeightTarget
	{
		USkeletalMesh* Mesh = nullptr;
		FMeshDescription* Description = nullptr;
		int32 LodIndex = 0;
		int32 MaxInfluences = UE::AnimationCore::MaxInlineBoneWeightCount;
		FName ProfileName = NAME_None;
		FString DisplayProfileName = TEXT("default");
	};

	struct FMCPSkinWeightEdit
	{
		int32 VertexIndex = INDEX_NONE;
		int32 RequestedInfluenceCount = 0;
		UE::AnimationCore::FBoneWeights Before;
		UE::AnimationCore::FBoneWeights Desired;
		UE::AnimationCore::FBoneWeights After;
	};

	TSharedPtr<FJsonValue> MCPResolveSkinWeightTarget(
		const TSharedPtr<FJsonObject>& Params,
		FMCPSkinWeightTarget& Out)
	{
		FString AssetPath;
		if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

		Out.Mesh = LoadAssetByPath<USkeletalMesh>(AssetPath);
		if (!Out.Mesh)
		{
			return MCPError(FString::Printf(TEXT("SkeletalMesh not found: %s"), *AssetPath));
		}

		if (HasParam(Params, TEXT("lodIndex")))
		{
			if (TSharedPtr<FJsonValue> Error = MCPParseFiniteInteger(Params, TEXT("lodIndex"), Out.LodIndex, TEXT("params")))
			{
				return Error;
			}
		}
		const int32 SourceLodCount = Out.Mesh->GetNumSourceModels();
		if (Out.LodIndex < 0 || Out.LodIndex >= SourceLodCount)
		{
			return MCPError(FString::Printf(
				TEXT("lodIndex %d is out of range: '%s' has %d source LOD(s)"),
				Out.LodIndex,
				*Out.Mesh->GetPathName(),
				SourceLodCount));
		}
		if (!Out.Mesh->HasMeshDescription(Out.LodIndex))
		{
			return MCPError(FString::Printf(
				TEXT("LOD %d of '%s' has no authorable source MeshDescription; generated LOD skin weights cannot be edited directly"),
				Out.LodIndex,
				*Out.Mesh->GetPathName()));
		}
		if (const FSkeletalMeshLODInfo* LodInfo = Out.Mesh->GetLODInfo(Out.LodIndex))
		{
			Out.MaxInfluences = FMath::Clamp(
				FGPUBaseSkinVertexFactory::GetBoneInfluenceLimitForAsset(
					LodInfo->BuildSettings.BoneInfluenceLimit),
				1,
				UE::AnimationCore::MaxInlineBoneWeightCount);
		}
		Out.Description = Out.Mesh->GetMeshDescription(Out.LodIndex);
		if (!Out.Description)
		{
			return MCPError(FString::Printf(
				TEXT("Failed to load the source MeshDescription for LOD %d of '%s'"),
				Out.LodIndex,
				*Out.Mesh->GetPathName()));
		}

		if (HasParam(Params, TEXT("profileName")))
		{
			FString RequestedProfile;
			if (!TryGetStringParam(Params, TEXT("profileName"), RequestedProfile))
			{
				return MCPError(TEXT("profileName must be a string"));
			}
			RequestedProfile.TrimStartAndEndInline();
			if (RequestedProfile.IsEmpty())
			{
				return MCPError(TEXT("profileName cannot be empty; omit it or pass 'default' for the default profile"));
			}
			if (!RequestedProfile.Equals(TEXT("default"), ESearchCase::IgnoreCase))
			{
				Out.ProfileName = FName(*RequestedProfile);
				Out.DisplayProfileName = RequestedProfile;
			}
		}

		FSkeletalMeshConstAttributes Attributes(*Out.Description);
		if (!Out.ProfileName.IsNone() && !Attributes.GetSkinWeightProfileNames().Contains(Out.ProfileName))
		{
			return MCPError(FString::Printf(
				TEXT("Skin weight profile '%s' does not exist on LOD %d of '%s'; this action edits existing profiles only"),
				*Out.DisplayProfileName,
				Out.LodIndex,
				*Out.Mesh->GetPathName()));
		}
		if (!Attributes.GetVertexSkinWeights(Out.ProfileName).IsValid())
		{
			return MCPError(FString::Printf(
				TEXT("Skin weight profile '%s' has no vertex-weight attribute on LOD %d of '%s'"),
				*Out.DisplayProfileName,
				Out.LodIndex,
				*Out.Mesh->GetPathName()));
		}
		return nullptr;
	}

	TSharedPtr<FJsonObject> MCPSerializeSkinWeightVertex(
		const int32 VertexIndex,
		const UE::AnimationCore::FBoneWeights& Weights,
		const FReferenceSkeleton& ReferenceSkeleton)
	{
		auto Vertex = MakeShared<FJsonObject>();
		Vertex->SetNumberField(TEXT("vertexIndex"), VertexIndex);
		TArray<TSharedPtr<FJsonValue>> Influences;
		double Sum = 0.0;
		for (int32 InfluenceIndex = 0; InfluenceIndex < Weights.Num(); ++InfluenceIndex)
		{
			const UE::AnimationCore::FBoneWeight Weight = Weights[InfluenceIndex];
			const int32 BoneIndex = static_cast<int32>(Weight.GetBoneIndex());
			auto Influence = MakeShared<FJsonObject>();
			Influence->SetNumberField(TEXT("boneIndex"), BoneIndex);
			Influence->SetStringField(
				TEXT("boneName"),
				ReferenceSkeleton.IsValidIndex(BoneIndex)
					? ReferenceSkeleton.GetBoneName(BoneIndex).ToString()
					: FString());
			Influence->SetNumberField(TEXT("weight"), Weight.GetWeight());
			Influence->SetNumberField(TEXT("rawWeight"), Weight.GetRawWeight());
			Sum += Weight.GetWeight();
			Influences.Add(MakeShared<FJsonValueObject>(Influence));
		}
		Vertex->SetNumberField(TEXT("influenceCount"), Influences.Num());
		Vertex->SetNumberField(TEXT("weightSum"), Sum);
		Vertex->SetArrayField(TEXT("influences"), Influences);
		return Vertex;
	}

	TSharedPtr<FJsonValue> MCPParseSkinWeightVertexIndices(
		const TSharedPtr<FJsonObject>& Params,
		const FMeshDescription& Description,
		TArray<int32>& OutVertexIndices)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!TryGetArrayParam(Params, TEXT("vertexIndices"), Values) || !Values || Values->IsEmpty())
		{
			return MCPError(TEXT("vertexIndices must contain at least one source MeshDescription vertex index"));
		}
		if (Values->Num() > MCPSkinWeightMaxVerticesPerCall)
		{
			return MCPBatchTooLargeError(FString::Printf(
				TEXT("vertexIndices contains %d entries; the maximum per read is %d"),
				Values->Num(),
				MCPSkinWeightMaxVerticesPerCall), MCPSkinWeightMaxVerticesPerCall);
		}

		TSet<int32> Seen;
		for (int32 InputIndex = 0; InputIndex < Values->Num(); ++InputIndex)
		{
			double Number = 0.0;
			if (!(*Values)[InputIndex].IsValid() || !(*Values)[InputIndex]->TryGetNumber(Number)
				|| !FMath::IsFinite(Number)
				|| !FMath::IsNearlyEqual(Number, FMath::RoundToDouble(Number))
				|| Number < 0.0
				|| Number > static_cast<double>(MAX_int32))
			{
				return MCPError(FString::Printf(TEXT("vertexIndices[%d] must be a non-negative finite integer"), InputIndex));
			}
			const int32 VertexIndex = static_cast<int32>(Number);
			if (!Description.IsVertexValid(FVertexID(VertexIndex)))
			{
				return MCPError(FString::Printf(TEXT("vertexIndices[%d]=%d is not a valid source vertex ID"), InputIndex, VertexIndex));
			}
			if (Seen.Contains(VertexIndex))
			{
				return MCPError(FString::Printf(TEXT("vertexIndices contains duplicate vertex ID %d"), VertexIndex));
			}
			Seen.Add(VertexIndex);
			OutVertexIndices.Add(VertexIndex);
		}
		return nullptr;
	}

	/**
	 * Copy one vertex's stored source weights without normalizing or clipping them.
	 * The ordinary FBoneWeights::Create defaults are unsafe for a snapshot: they
	 * normalize and cap at MaxInlineBoneWeightCount. This tool's read result and
	 * rollback payload must instead be able to express every positive source
	 * influence that it exposes.
	 */
	TSharedPtr<FJsonValue> MCPReadExactSkinWeights(
		const FVertexBoneWeightsConst& SourceWeights,
		const FReferenceSkeleton& ReferenceSkeleton,
		const FString& Context,
		UE::AnimationCore::FBoneWeights& OutWeights)
	{
		const int32 SourceCount = SourceWeights.Num();
		if (SourceCount <= 0 || SourceCount > MCPSkinWeightMaxInputInfluences)
		{
			return MCPError(FString::Printf(
				TEXT("%s must contain between 1 and %d source influences to support an exact rollback"),
				*Context,
				MCPSkinWeightMaxInputInfluences));
		}

		TSet<int32> SeenBones;
		int32 RawWeightSum = 0;
		for (int32 InfluenceIndex = 0; InfluenceIndex < SourceCount; ++InfluenceIndex)
		{
			const UE::AnimationCore::FBoneWeight Weight = SourceWeights[InfluenceIndex];
			const int32 BoneIndex = static_cast<int32>(Weight.GetBoneIndex());
			if (!ReferenceSkeleton.IsValidIndex(BoneIndex))
			{
				return MCPError(FString::Printf(
					TEXT("%s has source influence %d with invalid bone index %d"),
					*Context,
					InfluenceIndex,
					BoneIndex));
			}
			if (SeenBones.Contains(BoneIndex))
			{
				return MCPError(FString::Printf(
					TEXT("%s has duplicate source bone index %d and cannot be rolled back exactly"),
					*Context,
					BoneIndex));
			}
			SeenBones.Add(BoneIndex);

			const uint16 RawWeight = Weight.GetRawWeight();
			if (RawWeight == 0)
			{
				return MCPError(FString::Printf(
					TEXT("%s has a zero source rawWeight and cannot be represented by the rollback contract"),
					*Context));
			}
			RawWeightSum += RawWeight;
		}
		if (RawWeightSum != static_cast<int32>(UE::AnimationCore::FBoneWeight::GetMaxRawWeight()))
		{
			return MCPError(FString::Printf(
				TEXT("%s source rawWeight values sum to %d instead of %d and cannot be restored exactly"),
				*Context,
				RawWeightSum,
				UE::AnimationCore::FBoneWeight::GetMaxRawWeight()));
		}

		UE::AnimationCore::FBoneWeightsSettings ExactSettings;
		// The engine clamps this setting to a raw threshold of 1, preserving every
		// positive uint16 source weight including the smallest representable value.
		ExactSettings.SetWeightThreshold(0.0f);
		ExactSettings.SetNormalizeType(UE::AnimationCore::EBoneWeightNormalizeType::None);
		ExactSettings.SetMaxWeightCount(SourceCount);
		OutWeights = UE::AnimationCore::FBoneWeights::Create(SourceWeights, ExactSettings);
		if (OutWeights.Num() != SourceCount)
		{
			return MCPError(FString::Printf(
				TEXT("%s could not be copied into an exact source-weight snapshot"),
				*Context));
		}
		return nullptr;
	}

	TSharedPtr<FJsonValue> MCPParseSkinWeightEdits(
		const TSharedPtr<FJsonObject>& Params,
		const FMCPSkinWeightTarget& Target,
		TArray<FMCPSkinWeightEdit>& OutEdits)
	{
		bool bRestoreRawWeights = false;
		if (HasParam(Params, TEXT("restoreRawWeights"))
			&& !TryGetBoolParam(Params, TEXT("restoreRawWeights"), bRestoreRawWeights))
		{
			return MCPError(TEXT("restoreRawWeights must be a boolean"));
		}

		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!TryGetArrayParam(Params, TEXT("edits"), Values) || !Values || Values->IsEmpty())
		{
			return MCPError(TEXT("edits must contain at least one {vertexIndex, influences} entry"));
		}
		if (Values->Num() > MCPSkinWeightMaxVerticesPerCall)
		{
			return MCPBatchTooLargeError(FString::Printf(
				TEXT("edits contains %d vertices; the maximum per call is %d"),
				Values->Num(),
				MCPSkinWeightMaxVerticesPerCall), MCPSkinWeightMaxVerticesPerCall);
		}

		const FReferenceSkeleton& RefSkeleton = Target.Mesh->GetRefSkeleton();
		FSkeletalMeshConstAttributes Attributes(*Target.Description);
		const FSkinWeightsVertexAttributesConstRef ExistingWeights = Attributes.GetVertexSkinWeights(Target.ProfileName);
		TSet<int32> SeenVertices;

		for (int32 EditIndex = 0; EditIndex < Values->Num(); ++EditIndex)
		{
			const TSharedPtr<FJsonValue>& Value = (*Values)[EditIndex];
			if (!Value.IsValid() || Value->Type != EJson::Object)
			{
				return MCPError(FString::Printf(TEXT("edits[%d] must be an object"), EditIndex));
			}
			const TSharedPtr<FJsonObject> EditObject = Value->AsObject();
			FMCPSkinWeightEdit Prepared;
			if (TSharedPtr<FJsonValue> Error = MCPParseFiniteInteger(
				EditObject,
				TEXT("vertexIndex"),
				Prepared.VertexIndex,
				FString::Printf(TEXT("edits[%d]"), EditIndex)))
			{
				return Error;
			}
			if (Prepared.VertexIndex < 0 || !Target.Description->IsVertexValid(FVertexID(Prepared.VertexIndex)))
			{
				return MCPError(FString::Printf(
					TEXT("edits[%d].vertexIndex=%d is not a valid source vertex ID"),
					EditIndex,
					Prepared.VertexIndex));
			}
			if (SeenVertices.Contains(Prepared.VertexIndex))
			{
				return MCPError(FString::Printf(TEXT("edits contains duplicate vertex ID %d"), Prepared.VertexIndex));
			}
			SeenVertices.Add(Prepared.VertexIndex);

			const TArray<TSharedPtr<FJsonValue>>* InfluenceValues = nullptr;
			if (!EditObject->TryGetArrayField(TEXT("influences"), InfluenceValues)
				|| !InfluenceValues
				|| InfluenceValues->IsEmpty())
			{
				return MCPError(FString::Printf(TEXT("edits[%d].influences must contain at least one {boneName, weight} entry"), EditIndex));
			}
			if (InfluenceValues->Num() > MCPSkinWeightMaxInputInfluences)
			{
				return MCPError(FString::Printf(
					TEXT("edits[%d].influences contains %d entries; the input safety maximum is %d"),
					EditIndex,
					InfluenceValues->Num(),
					MCPSkinWeightMaxInputInfluences));
			}
			if (bRestoreRawWeights && InfluenceValues->Num() > MCPSkinWeightMaxInputInfluences)
			{
				return MCPError(FString::Printf(
					TEXT("edits[%d].influences contains %d entries; exact raw restores support at most %d source influences"),
					EditIndex,
					InfluenceValues->Num(),
					MCPSkinWeightMaxInputInfluences));
			}

			TArray<UE::AnimationCore::FBoneWeight> RequestedWeights;
			RequestedWeights.Reserve(InfluenceValues->Num());
			TSet<int32> SeenBones;
			double PositiveWeightSum = 0.0;
			int32 RawWeightSum = 0;
			for (int32 InfluenceIndex = 0; InfluenceIndex < InfluenceValues->Num(); ++InfluenceIndex)
			{
				const TSharedPtr<FJsonValue>& InfluenceValue = (*InfluenceValues)[InfluenceIndex];
				if (!InfluenceValue.IsValid() || InfluenceValue->Type != EJson::Object)
				{
					return MCPError(FString::Printf(TEXT("edits[%d].influences[%d] must be an object"), EditIndex, InfluenceIndex));
				}
				const TSharedPtr<FJsonObject> InfluenceObject = InfluenceValue->AsObject();
				FString BoneName;
				if (!InfluenceObject->TryGetStringField(TEXT("boneName"), BoneName))
				{
					return MCPError(FString::Printf(TEXT("edits[%d].influences[%d].boneName must be a string"), EditIndex, InfluenceIndex));
				}
				BoneName.TrimStartAndEndInline();
				if (BoneName.IsEmpty())
				{
					return MCPError(FString::Printf(TEXT("edits[%d].influences[%d].boneName cannot be empty"), EditIndex, InfluenceIndex));
				}
				const int32 BoneIndex = RefSkeleton.FindBoneIndex(FName(*BoneName));
				if (BoneIndex == INDEX_NONE || BoneIndex > static_cast<int32>(MAX_uint16))
				{
					return MCPError(FString::Printf(
						TEXT("edits[%d].influences[%d] names unknown or unsupported bone '%s'"),
						EditIndex,
						InfluenceIndex,
						*BoneName));
				}
				if (SeenBones.Contains(BoneIndex))
				{
					return MCPError(FString::Printf(
						TEXT("edits[%d].influences contains duplicate bone '%s'"),
						EditIndex,
						*BoneName));
				}
				SeenBones.Add(BoneIndex);

				if (bRestoreRawWeights)
				{
					if (InfluenceObject->HasField(TEXT("weight")))
					{
						return MCPError(FString::Printf(
							TEXT("edits[%d].influences[%d] must use rawWeight only when restoreRawWeights=true"),
							EditIndex,
							InfluenceIndex));
					}
					int32 RawWeight = 0;
					if (TSharedPtr<FJsonValue> Error = MCPParseFiniteInteger(
						InfluenceObject,
						TEXT("rawWeight"),
						RawWeight,
						FString::Printf(TEXT("edits[%d].influences[%d]"), EditIndex, InfluenceIndex)))
					{
						return Error;
					}
					if (RawWeight <= 0 || RawWeight > static_cast<int32>(UE::AnimationCore::FBoneWeight::GetMaxRawWeight()))
					{
						return MCPError(FString::Printf(
							TEXT("edits[%d].influences[%d].rawWeight must be an integer between 1 and %d"),
							EditIndex,
							InfluenceIndex,
							UE::AnimationCore::FBoneWeight::GetMaxRawWeight()));
					}
					RawWeightSum += RawWeight;
					RequestedWeights.Emplace(static_cast<FBoneIndexType>(BoneIndex), static_cast<uint16>(RawWeight));
				}
				else
				{
					if (InfluenceObject->HasField(TEXT("rawWeight")))
					{
						return MCPError(FString::Printf(
							TEXT("edits[%d].influences[%d].rawWeight requires restoreRawWeights=true"),
							EditIndex,
							InfluenceIndex));
					}
					double Weight = 0.0;
					if (!InfluenceObject->TryGetNumberField(TEXT("weight"), Weight)
						|| !FMath::IsFinite(Weight)
						|| Weight < 0.0
						|| Weight > 1.0)
					{
						return MCPError(FString::Printf(
							TEXT("edits[%d].influences[%d].weight must be finite and between 0 and 1"),
							EditIndex,
							InfluenceIndex));
					}
					PositiveWeightSum += Weight;
					RequestedWeights.Emplace(static_cast<FBoneIndexType>(BoneIndex), static_cast<float>(Weight));
				}
			}
			if (!bRestoreRawWeights && PositiveWeightSum <= 0.0)
			{
				return MCPError(FString::Printf(TEXT("edits[%d].influences cannot be all zero"), EditIndex));
			}
			if (bRestoreRawWeights && RawWeightSum != static_cast<int32>(UE::AnimationCore::FBoneWeight::GetMaxRawWeight()))
			{
				return MCPError(FString::Printf(
					TEXT("edits[%d].influences rawWeight values must sum to %d for an exact restore"),
					EditIndex,
					UE::AnimationCore::FBoneWeight::GetMaxRawWeight()));
			}

			Prepared.RequestedInfluenceCount = RequestedWeights.Num();
			UE::AnimationCore::FBoneWeightsSettings WeightSettings;
			if (bRestoreRawWeights)
			{
				// Rollbacks preserve source weights even when the render LOD has a
				// lower BoneInfluenceLimit. Validated raw values need no normalization.
				WeightSettings.SetNormalizeType(UE::AnimationCore::EBoneWeightNormalizeType::None);
				WeightSettings.SetMaxWeightCount(RequestedWeights.Num());
			}
			else
			{
				WeightSettings.SetMaxWeightCount(Target.MaxInfluences);
			}
			Prepared.Desired = UE::AnimationCore::FBoneWeights::Create(RequestedWeights, WeightSettings);
			if (Prepared.Desired.Num() == 0)
			{
				return MCPError(FString::Printf(
					TEXT("edits[%d].influences quantize to all zero at the engine's 16-bit source-weight precision"),
					EditIndex));
			}
			const FVertexBoneWeightsConst SourceWeights = ExistingWeights.Get(FVertexID(Prepared.VertexIndex));
			if (TSharedPtr<FJsonValue> Error = MCPReadExactSkinWeights(
				SourceWeights,
				RefSkeleton,
				FString::Printf(TEXT("edits[%d].vertexIndex=%d"), EditIndex, Prepared.VertexIndex),
				Prepared.Before))
			{
				return Error;
			}
			OutEdits.Add(MoveTemp(Prepared));
		}
		return nullptr;
	}

	TSharedPtr<FJsonObject> MCPSerializeSkinWeightEdit(
		const FMCPSkinWeightEdit& Edit,
		const FReferenceSkeleton& RefSkeleton)
	{
		auto Result = MakeShared<FJsonObject>();
		Result->SetNumberField(TEXT("vertexIndex"), Edit.VertexIndex);
		Result->SetNumberField(TEXT("requestedInfluenceCount"), Edit.RequestedInfluenceCount);
		Result->SetNumberField(TEXT("storedInfluenceCount"), Edit.After.Num());
		Result->SetNumberField(TEXT("prunedInfluenceCount"), Edit.RequestedInfluenceCount - Edit.After.Num());
		Result->SetBoolField(TEXT("changed"), Edit.Before != Edit.After);
		Result->SetObjectField(TEXT("before"), MCPSerializeSkinWeightVertex(Edit.VertexIndex, Edit.Before, RefSkeleton));
		Result->SetObjectField(TEXT("after"), MCPSerializeSkinWeightVertex(Edit.VertexIndex, Edit.After, RefSkeleton));
		return Result;
	}

	TSharedPtr<FJsonObject> MCPMakeSkinWeightRollbackPayload(
		const FMCPSkinWeightTarget& Target,
		const TArray<FMCPSkinWeightEdit>& Edits)
	{
		const FReferenceSkeleton& RefSkeleton = Target.Mesh->GetRefSkeleton();
		auto Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), Target.Mesh->GetPathName());
		Payload->SetNumberField(TEXT("lodIndex"), Target.LodIndex);
		if (!Target.ProfileName.IsNone())
		{
			Payload->SetStringField(TEXT("profileName"), Target.DisplayProfileName);
		}
		TArray<TSharedPtr<FJsonValue>> RollbackEdits;
		for (const FMCPSkinWeightEdit& Edit : Edits)
		{
			if (Edit.Before == Edit.After) continue;
			auto RollbackEdit = MakeShared<FJsonObject>();
			RollbackEdit->SetNumberField(TEXT("vertexIndex"), Edit.VertexIndex);
			TArray<TSharedPtr<FJsonValue>> Influences;
			for (int32 InfluenceIndex = 0; InfluenceIndex < Edit.Before.Num(); ++InfluenceIndex)
			{
				const UE::AnimationCore::FBoneWeight Weight = Edit.Before[InfluenceIndex];
				const int32 BoneIndex = static_cast<int32>(Weight.GetBoneIndex());
				auto Influence = MakeShared<FJsonObject>();
				Influence->SetStringField(
					TEXT("boneName"),
					RefSkeleton.IsValidIndex(BoneIndex) ? RefSkeleton.GetBoneName(BoneIndex).ToString() : FString());
				Influence->SetNumberField(TEXT("rawWeight"), Weight.GetRawWeight());
				Influences.Add(MakeShared<FJsonValueObject>(Influence));
			}
			RollbackEdit->SetArrayField(TEXT("influences"), Influences);
			RollbackEdits.Add(MakeShared<FJsonValueObject>(RollbackEdit));
		}
		Payload->SetArrayField(TEXT("edits"), RollbackEdits);
		// This payload is made from source weights read before mutation. It restores
		// their exact uint16 values without applying a lower render LOD limit.
		Payload->SetBoolField(TEXT("restoreRawWeights"), true);
		return Payload;
	}
}
void FSkeletalMeshHandlers::RegisterHandlers(FMCPHandlerRegistry& Registry)
{
	// Exposed by the asset tool, so the specs generate into its surface (#1057).
	FMCPHandlerRegistry::FCategoryScope CategoryScope(Registry, TEXT("asset"));
	using EType = EMCPParamType;
	const FMCPParamSpec SpecAssetPath = MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("SkeletalMesh asset path"));
	const FMCPParamSpec SpecBuildLodIndex = MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("LOD to target (default 0); not with allLods"));
	const FMCPParamSpec SpecAllLods = MCPParam::Optional(TEXT("allLods"), EType::Boolean, TEXT("Target every LOD instead of one; not with lodIndex"));
	const FMCPParamSpec SpecSkinLodIndex = MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("Source LOD (default 0); generated LODs without source geometry are refused"));
	const FMCPParamSpec SpecProfileName = MCPParam::Optional(TEXT("profileName"), EType::String, TEXT("Existing skin-weight profile; omit or pass 'default' for the default profile"));
	Registry.RegisterHandler(TEXT("set_skeletal_mesh_optimize_for_instancing"), &SetOptimizeForInstancing, {
		SpecAssetPath,
		MCPParam::Required(TEXT("enabled"), EType::Boolean, TEXT("Value to write to bOptimizeForInstancing")),
		SpecBuildLodIndex, SpecAllLods,
	});
	Registry.RegisterHandler(TEXT("read_skeletal_mesh_build_settings"), &ReadBuildSettings, {
		SpecAssetPath, SpecBuildLodIndex, SpecAllLods,
	});
	Registry.RegisterHandlerWithTimeout(TEXT("set_skeletal_mesh_build_settings"), &SetBuildSettings, 300.0f, {
		SpecAssetPath,
		MCPParam::Optional(TEXT("settings"), EType::Object, TEXT("Build settings to write by FSkeletalMeshBuildSettings name, with or without the b prefix: bRecomputeNormals, bRecomputeTangents, bUseMikkTSpace, bComputeWeightedNormals, bRemoveDegenerates, thresholdPosition and the rest read_skeletal_mesh_build_settings lists")),
		MCPParam::Optional(TEXT("lodSettings"), EType::Array, TEXT("Per-LOD settings instead: [{lodIndex, settings}]; not with settings")).Items(EType::Object),
		SpecBuildLodIndex, SpecAllLods,
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the mesh (default true)")).Default(true),
	}, MCPSpec::ExactlyOne({ { TEXT("settings") }, { TEXT("lodSettings") } }));
	Registry.RegisterHandler(TEXT("read_skeletal_mesh_skin_weights"), &ReadSkinWeights, {
		SpecAssetPath,
		MCPParam::Required(TEXT("vertexIndices"), EType::Array, TEXT("Source MeshDescription vertex IDs to read (1-256)")).Items(EType::Integer),
		SpecSkinLodIndex, SpecProfileName,
	});
	Registry.RegisterHandler(TEXT("read_skeletal_mesh_bone_vertex_bounds"), &ReadBoneVertexBounds, {
		SpecAssetPath,
		MCPParam::Optional(TEXT("boneNames"), EType::Array, TEXT("Bones to report; omit for every bone that owns at least one vertex")).Items(EType::String),
		MCPParam::Optional(TEXT("minWeight"), EType::Number, TEXT("Count a vertex for every bone weighing at least this much (0 < minWeight <= 1); omit to count each vertex once, for its dominant bone")),
		SpecSkinLodIndex, SpecProfileName,
	});
	Registry.RegisterHandlerWithTimeout(TEXT("read_skeletal_mesh_vertices"), &ReadSkeletalMeshVertices, 300.0f, {
		SpecAssetPath,
		MCPParam::Optional(TEXT("boneNames"), EType::Array, TEXT("Keep vertices weighted to any of these bones; omit to keep every vertex")).Items(EType::String),
		MCPParam::Optional(TEXT("includeChildBones"), EType::Boolean, TEXT("With boneNames, also select every bone below each named bone (default false)")),
		MCPParam::Optional(TEXT("minWeight"), EType::Number, TEXT("With boneNames, keep a vertex only when its summed weight on the selected bones is at least this (0 < minWeight <= 1; default any positive weight)")),
		MCPParam::Optional(TEXT("box"), EType::Object, TEXT("Keep vertices inside this component-space bind-pose box (inclusive)")).WithFields({
			MCPParam::RequiredField(TEXT("min"), EType::Vec3, TEXT("Box minimum (cm)")),
			MCPParam::RequiredField(TEXT("max"), EType::Vec3, TEXT("Box maximum (cm)")),
		}),
		MCPParam::Optional(TEXT("include"), EType::Array, TEXT("Data per vertex: any of positions, weights, triangles (default positions and weights)")).Items(EType::String),
		MCPParam::Optional(TEXT("offset"), EType::Number, TEXT("First selected vertex to return (default 0); ignored with dumpToFile")),
		MCPParam::Optional(TEXT("limit"), EType::Integer, TEXT("Selected vertices to return inline, 1 to 20000 (default 2000); ignored with dumpToFile")),
		MCPParam::Optional(TEXT("dumpToFile"), EType::Boolean, TEXT("Write the whole selection to a JSON file and return only the summary")),
		MCPParam::Optional(TEXT("outputPath"), EType::String, TEXT("File for dumpToFile; relative paths resolve under Saved/ (default Saved/UE_MCP/SkeletalMeshVertices/)")),
		SpecSkinLodIndex, SpecProfileName,
	});
	{
		// A placed component, so the level tool exposes it (#1452).
		FMCPHandlerRegistry::FCategoryScope LevelScope(Registry, TEXT("level"));
		Registry.RegisterHandlerWithTimeout(TEXT("get_skinned_vertices"), &GetSkinnedVertices, 300.0f, {
			MCPSharedParam::ActorLabel().Describe(TEXT("Actor label, name or path; pass actorLabel or actorPath")),
			MCPSharedParam::ActorPath(),
			MCPParam::Optional(TEXT("componentName"), EType::String, TEXT("Skinned mesh component (default: the first on the actor); a leader-pose follower reads as drawn")),
			MCPSharedParam::World().Describe(TEXT("World scope: editor (default) | pie")),
			MCPSharedParam::PieInstance().Describe(TEXT("Which PIE world when world is pie: 0 = server or primary, 1..N = clients")),
			MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("Render LOD to skin (default: the LOD the component draws)")),
			MCPParam::Optional(TEXT("space"), EType::String, TEXT("Space of positions, box and nearPoint (default component)")).Enum({ TEXT("component"), TEXT("world") }),
			MCPParam::Optional(TEXT("boneNames"), EType::Array, TEXT("Keep vertices weighted to any of these bones; omit to keep every vertex")).Items(EType::String),
			MCPParam::Optional(TEXT("includeChildBones"), EType::Boolean, TEXT("With boneNames, also select every bone below each named bone (default false)")),
			MCPParam::Optional(TEXT("minWeight"), EType::Number, TEXT("With boneNames, keep a vertex only when its summed weight on the selected bones is at least this (0 < minWeight <= 1; default any positive weight)")),
			MCPParam::Optional(TEXT("box"), EType::Object, TEXT("Keep vertices whose posed position is inside this box (inclusive), in space")).WithFields({
				MCPParam::RequiredField(TEXT("min"), EType::Vec3, TEXT("Box minimum (cm)")),
				MCPParam::RequiredField(TEXT("max"), EType::Vec3, TEXT("Box maximum (cm)")),
			}),
			MCPParam::Optional(TEXT("nearPoint"), EType::Vec3, TEXT("Keep vertices within radius of this point, in space; needs radius")),
			MCPParam::Optional(TEXT("radius"), EType::Number, TEXT("Distance from nearPoint in cm, above 0; needs nearPoint")),
			MCPParam::Optional(TEXT("include"), EType::Array, TEXT("Data per vertex: any of positions, weights, triangles (default positions and weights)")).Items(EType::String),
			MCPParam::Optional(TEXT("startIndex"), EType::Integer, TEXT("First selected vertex to return (default 0); ignored with dumpToFile")),
			MCPParam::Optional(TEXT("limit"), EType::Integer, TEXT("Selected vertices to return inline, 1 to 20000 (default 2000); ignored with dumpToFile")),
			MCPParam::Optional(TEXT("dumpToFile"), EType::Boolean, TEXT("Write the whole selection to a JSON file and return only the summary")),
			MCPParam::Optional(TEXT("outputPath"), EType::String, TEXT("File for dumpToFile; relative paths resolve under Saved/ (default Saved/UE_MCP/SkinnedVertices/)")),
		}, MCPSpec::AtLeastOne({ { TEXT("actorLabel") }, { TEXT("actorPath") } }));
	}
	Registry.RegisterHandler(TEXT("set_skeletal_mesh_skin_weights"), &SetSkinWeights, {
		SpecAssetPath,
		MCPParam::Required(TEXT("edits"), EType::Array, TEXT("Selected source vertices and their complete replacement influences (1-256)")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("vertexIndex"), EType::Integer, TEXT("Source MeshDescription vertex ID")),
			MCPParam::RequiredField(TEXT("influences"), EType::Array, TEXT("1-64 entries of {boneName, weight? (0 to 1) | rawWeight? (1 to 65535)}")).Items(EType::Object),
		}),
		SpecSkinLodIndex, SpecProfileName,
		MCPParam::Optional(TEXT("restoreRawWeights"), EType::Boolean, TEXT("Rollback payloads only: restore the exact uint16 rawWeight values")),
	});
	// Garment fitting over whole sections (#2175, #2176). No 256-vertex cap: a
	// selection is a render section or any number of source vertex IDs.
	const FMCPParamSpec SpecSectionIndex = MCPParam::Optional(TEXT("sectionIndex"), EType::Integer, TEXT("Render section whose source vertices to select; not with vertexIds"));
	const FMCPParamSpec SpecVertexIds = MCPParam::Optional(TEXT("vertexIds"), EType::Array, TEXT("Source vertex IDs to select, any number; not with sectionIndex")).Items(EType::Integer);
	const FMCPParamSpec SpecBoneGroups = MCPParam::Optional(TEXT("boneGroups"), EType::Array, TEXT("Named bone sets to total, such as arms, at most 64")).Items(EType::Object).WithFields({
		MCPParam::RequiredField(TEXT("name"), EType::String, TEXT("Group name, unique")),
		MCPParam::RequiredField(TEXT("bones"), EType::Array, TEXT("Bones in the group")).Items(EType::String),
		MCPParam::OptionalField(TEXT("includeChildBones"), EType::Boolean, TEXT("Also count every bone below each named bone (default false)")),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("read_skeletal_mesh_weight_report"), &ReadWeightReport, 300.0f, {
		SpecAssetPath, SpecSectionIndex, SpecVertexIds, SpecBoneGroups, SpecSkinLodIndex, SpecProfileName,
		MCPParam::Optional(TEXT("box"), EType::Object, TEXT("Keep only selected vertices whose bind-pose position is inside {min: {x,y,z}, max: {x,y,z}}, in the mesh's component space (cm)")).WithFields({
			MCPParam::RequiredField(TEXT("min"), EType::Vec3, TEXT("Box minimum (cm)")),
			MCPParam::RequiredField(TEXT("max"), EType::Vec3, TEXT("Box maximum (cm)")),
		}),
		MCPParam::Optional(TEXT("jointBands"), EType::Object, TEXT("{joint, from?: -12, to?: 12, step?: 2, radius?}: the share on the joint's bone and below it in bands of cm along the limb from the joint, with the top other bones per band")),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("restrict_skeletal_mesh_influences"), &RestrictInfluences, 600.0f, {
		SpecAssetPath, SpecSectionIndex, SpecVertexIds,
		MCPParam::Required(TEXT("allowedBones"), EType::Array, TEXT("The only bones the selected vertices may stay weighted to")).Items(EType::String),
		MCPParam::Optional(TEXT("includeChildBones"), EType::Boolean, TEXT("Also allow every bone below each allowed bone (default false)")),
		MCPParam::Optional(TEXT("removedWeight"), EType::String, TEXT("Where weight on other bones goes: nearestAncestor, the closest allowed bone up the hierarchy (default), or proportional, spread over the vertex's remaining allowed weights")).Enum({ TEXT("nearestAncestor"), TEXT("proportional") }),
		SpecBoneGroups, SpecSkinLodIndex, SpecProfileName,
		MCPSharedParam::DryRun().Describe(TEXT("Report how many vertices would change and the current shares without writing")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the mesh after the rebuild (default true)")).Default(true),
	}, MCPSpec::ExactlyOne({ { TEXT("sectionIndex") }, { TEXT("vertexIds") } }));
	Registry.RegisterHandlerWithTimeout(TEXT("restore_skeletal_mesh_snapshot"), &RestoreSnapshot, 600.0f, {
		MCPParam::Required(TEXT("snapshotPath"), EType::String, TEXT("Snapshot file a garment edit wrote, as its rollback names it")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the mesh after the rebuild (default true)")).Default(true),
	});
	const FMCPParamSpec SpecMeshPath = MCPParam::Required(TEXT("skeletalMeshPath"), EType::String, TEXT("SkeletalMesh asset path"));
	const FMCPParamSpec SpecGarmentSection = MCPParam::Required(TEXT("garmentSection"), EType::Integer, TEXT("Render section of the garment"));
	const FMCPParamSpec SpecBodySections = MCPParam::Required(TEXT("bodySections"), EType::Array, TEXT("Render sections of the body the garment must stay outside")).Items(EType::Integer);
	Registry.RegisterHandlerWithTimeout(TEXT("measure_section_penetration"), &MeasureSectionPenetration, 300.0f, {
		SpecMeshPath, SpecGarmentSection, SpecBodySections,
		MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("Source LOD (default 0)")),
		MCPParam::Optional(TEXT("animationPath"), EType::String, TEXT("AnimSequence to pose both sections with; omit for the reference pose")),
		MCPParam::Optional(TEXT("time"), EType::Number, TEXT("Seconds into animationPath (default 0)")),
		MCPParam::Optional(TEXT("offset"), EType::Number, TEXT("First penetrating vertex to list, deepest first (default 0)")),
		MCPParam::Optional(TEXT("limit"), EType::Integer, TEXT("Penetrating vertices to list, 0 to 20000 (default 100)")),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("offset_section_outward"), &OffsetSectionOutward, 600.0f, {
		SpecMeshPath, SpecGarmentSection, SpecBodySections,
		MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("Source LOD (default 0)")),
		MCPParam::Optional(TEXT("clearance"), EType::Number, TEXT("Gap to leave between garment and body, in cm, 0 to 50 (default 0.5)")),
		MCPParam::Optional(TEXT("smoothingIterations"), EType::Integer, TEXT("Passes that spread each move to its garment neighbours, 0 to 20 (default 2)")),
		MCPParam::Optional(TEXT("maxIterations"), EType::Number, TEXT("Measure and offset rounds before giving up, 1 to 20 (default 6)")),
		MCPSharedParam::DryRun().Describe(TEXT("Measure and plan the move without writing")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the mesh after the rebuild (default true)")).Default(true),
	});
	// Double-walled garments and the single-layer proxy cloth simulates in their place (#2180).
	const FMCPParamSpec SpecMaxGap = MCPParam::Optional(TEXT("maxGapCm"), EType::Number, TEXT("Farthest apart two layers can be and still count as one double wall, in cm, above 0 and at most 50 (default 2)"));
	const FMCPParamSpec SpecOpposition = MCPParam::Optional(TEXT("minOpposition"), EType::Number, TEXT("How opposed the two layers' normals must be, 0 to 1, as minus their dot product (default 0.5)"));
	Registry.RegisterHandlerWithTimeout(TEXT("measure_section_layers"), &MeasureSectionLayers, 300.0f, {
		SpecMeshPath, SpecGarmentSection, SpecMaxGap, SpecOpposition,
		MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("Source LOD (default 0)")),
		MCPParam::Optional(TEXT("includeVertexIds"), EType::Boolean, TEXT("List the outer, inner and single-walled vertex IDs (default true)")),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("build_garment_proxy_section"), &BuildGarmentProxySection, 600.0f, {
		SpecMeshPath, SpecGarmentSection, SpecMaxGap, SpecOpposition,
		MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("Source LOD (default 0)")),
		MCPParam::Optional(TEXT("targetEdgeLengthCm"), EType::Number, TEXT("Edge length the sheet is remeshed to, 0.1 to 100 cm (default the garment's longest side / 40, clamped to 0.5 to 8)")),
		MCPParam::Optional(TEXT("maxHolePerimeterCm"), EType::Number, TEXT("Holes with a shorter perimeter are filled; longer ones are openings (neck, arms, hem) and are kept (default 8 x targetEdgeLengthCm)")),
		MCPParam::Optional(TEXT("boundarySmoothingIterations"), EType::Integer, TEXT("Smoothing passes over each opening's outline, 0 to 50 (default 3)")),
		MCPParam::Optional(TEXT("inwardOffsetCm"), EType::Number, TEXT("How far inside the garment's outer surface the sheet sits, 0 to 10 cm (default 0.1)")),
		MCPParam::Optional(TEXT("bodySections"), EType::Array, TEXT("Render sections of the body; when given, sheet vertices inside them count against maxPenetratingVertices")).Items(EType::Integer),
		MCPParam::Optional(TEXT("maxDoubleWalledShare"), EType::Number, TEXT("Refuse when more of the sheet than this is still double-walled, 0 to 1 (default 0)")),
		MCPParam::Optional(TEXT("minCoverage"), EType::Number, TEXT("Refuse when the sheet covers less of the garment's surface than this, 0 to 1 (default 0.95)")),
		MCPParam::Optional(TEXT("minTriangleAngleDegrees"), EType::Number, TEXT("Refuse when any sheet triangle has a smaller angle, 0 to 60 (default 10)")),
		MCPParam::Optional(TEXT("maxEdgeLengthSpread"), EType::Number, TEXT("Refuse when the edge lengths' standard deviation over their mean is above this (default 0.45)")),
		MCPParam::Optional(TEXT("maxBoundaryDeviationCm"), EType::Number, TEXT("Refuse when the sheet's outline strays farther than this from the garment's (default 1.5 x targetEdgeLengthCm)")),
		MCPParam::Optional(TEXT("maxSelfIntersections"), EType::Integer, TEXT("Refuse when more pairs of sheet triangles cross than this (default 0)")),
		MCPParam::Optional(TEXT("maxPenetratingVertices"), EType::Integer, TEXT("With bodySections, refuse when more sheet vertices than this are inside the body (default 0)")),
		MCPParam::Optional(TEXT("materialSlotName"), EType::String, TEXT("Material slot of the new section (default <garment slot>_Proxy); must not exist yet")),
		MCPSharedParam::DryRun().Describe(TEXT("Build and validate the sheet and return its quality report without writing")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the mesh after the rebuild (default true)")).Default(true),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("remove_skeletal_mesh_section"), &RemoveSkeletalMeshSection, 600.0f, {
		SpecMeshPath,
		MCPParam::Required(TEXT("sectionIndex"), EType::Integer, TEXT("Render section whose geometry to delete from the source LOD")),
		MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("Source LOD (default 0)")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the mesh after the rebuild (default true)")).Default(true),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("fit_rigged_mesh_to_skeleton"), &FitRiggedMeshToSkeleton, 600.0f, {
		MCPParam::Required(TEXT("sourceFile"), EType::String, TEXT("Rigged character to fit: a .glb, .gltf or .fbx file whose bone names match referenceMesh's")),
		MCPParam::Required(TEXT("referenceMesh"), EType::String, TEXT("SkeletalMesh on targetSkeleton whose bone hierarchy, frames and height the fit takes")),
		MCPParam::Required(TEXT("targetSkeleton"), EType::String, TEXT("Skeleton asset the new meshes use; it must hold every bone of referenceMesh")),
		MCPParam::Optional(TEXT("targetHeight"), EType::Any, TEXT("Height of the fitted character: \"match\" for referenceMesh's height (default), \"source\" for the file's own, or a height in cm")),
		MCPParam::Optional(TEXT("pieceNodes"), EType::Object, TEXT("Map from each output piece name to the file's mesh node names (or material slot names) it holds; omit for one mesh named after the file")),
		MCPParam::Required(TEXT("destination"), EType::String, TEXT("Content folder the meshes and their materials are written to, such as /Game/Characters/Boy")),
		MCPParam::Optional(TEXT("namePrefix"), EType::String, TEXT("Prefix of each mesh's asset name, before the piece name (default SKM_)")),
		MCPParam::Optional(TEXT("replaceExisting"), EType::Boolean, TEXT("Replace a mesh already at an output path when nothing references it (default false)")).Default(false),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the new meshes and materials (default true)")).Default(true),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("transform_skinned_part"), &TransformSkinnedPart, 600.0f, {
		SpecAssetPath,
		MCPParam::Required(TEXT("boneName"), EType::String, TEXT("Bone to move; every vertex skinned to it or to a bone below it moves by its weight")),
		MCPParam::Optional(TEXT("translation"), EType::Vec3, TEXT("Offset in space's axes (cm)")),
		MCPParam::Optional(TEXT("rotation"), EType::Rotator, TEXT("Rotation about the bone's origin, in space's axes (degrees)")),
		MCPParam::Optional(TEXT("scaleFactor"), EType::Vec3, TEXT("Scale about the bone's origin along space's axes, a number for uniform or {x,y,z}; applied before rotation and translation. Requires moveBone=false")).Or(EType::Number),
		MCPParam::Optional(TEXT("space"), EType::String, TEXT("Axes of translation, rotation and scale: the bone's bind-pose frame (default) or the mesh's component space")).Enum({ TEXT("bone"), TEXT("component") }),
		MCPParam::Optional(TEXT("moveBone"), EType::Boolean, TEXT("Move the bone's reference pose with its vertices (default true); false moves only the vertices")),
		MCPParam::Optional(TEXT("allVertices"), EType::Boolean, TEXT("Move every vertex of the selected LODs at full weight, whatever it is skinned to (default false)")),
		MCPParam::Optional(TEXT("lods"), EType::Array, TEXT("LOD indices whose source vertices move (default every LOD); generated LODs follow their base LOD")).Items(EType::Integer),
		MCPSharedParam::DryRun().Describe(TEXT("Validate every LOD and report what would move without writing anything")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the mesh after the rebuild (default true)")).Default(true),
	}, MCPSpec::AtLeastOne({ { TEXT("translation") }, { TEXT("rotation") }, { TEXT("scaleFactor") } }));
	// New meshes from parts of others, in SkeletalMeshHandlers_Parts.cpp (#2098, #2209, #2207).
	Registry.RegisterHandlerWithTimeout(TEXT("create_skeletal_mesh_from_parts"), &CreateSkeletalMeshFromParts, 600.0f, {
		MCPParam::Required(TEXT("sourceMesh"), EType::String, TEXT("SkeletalMesh whose triangles, Skeleton and reference pose the new mesh takes; never written")),
		MCPParam::Required(TEXT("destinationPath"), EType::String, TEXT("Package path of the new SkeletalMesh, such as /Game/Weapons/SK_Station")),
		MCPParam::Optional(TEXT("keepBones"), EType::Array, TEXT("Keep only triangles whose three corners are each weighted most to one of these bones (default every triangle; [] keeps none)")).Items(EType::String),
		MCPParam::Optional(TEXT("keepDescendants"), EType::Boolean, TEXT("Count the bones below each keepBones entry as kept too (default false)")),
		MCPParam::Optional(TEXT("parts"), EType::Array, TEXT("Static meshes to add, each {staticMesh, boneName, location?, rotation?, scale?, space?: component|bone, materialSlotName?}, skinned wholly to boneName; space bone places it relative to the bone's reference pose (default component)")).Items(EType::Object),
		MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("Source LOD to read (default 0); the new mesh has one LOD")),
		MCPParam::Optional(TEXT("replaceExisting"), EType::Boolean, TEXT("Replace a SkeletalMesh already at destinationPath when nothing references it (default false)")).Default(false),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the new mesh (default true)")).Default(true),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("bake_static_mesh_to_bone"), &BakeStaticMeshToBone, 600.0f, {
		MCPParam::Required(TEXT("staticMesh"), EType::String, TEXT("StaticMesh to bake, such as hair, a helmet or a prop")),
		MCPParam::Required(TEXT("skeleton"), EType::String, TEXT("Skeleton the new mesh is on, or a SkeletalMesh on it whose reference pose places the part (a Skeleton uses its preview mesh, else the first mesh on it)")),
		MCPParam::Required(TEXT("destinationPath"), EType::String, TEXT("Package path of the new SkeletalMesh")),
		MCPParam::Optional(TEXT("socketName"), EType::String, TEXT("Socket on the mesh or its Skeleton whose transform places the part; its bone is the one skinned to. asset(add_socket) makes one")),
		MCPParam::Optional(TEXT("relativeTransform"), EType::Object, TEXT("The part's {location, rotation, scale} relative to boneName's reference pose, instead of socketName")),
		MCPParam::Optional(TEXT("boneName"), EType::String, TEXT("Bone every vertex is skinned to; required with relativeTransform, and must match the socket's bone when both are given")),
		MCPParam::Optional(TEXT("pushOutMesh"), EType::String, TEXT("SkeletalMesh on the same Skeleton whose surface the part is pushed out of, such as the body it sits on")),
		MCPParam::Optional(TEXT("pushOutGapCm"), EType::Number, TEXT("With pushOutMesh, push part vertices inside its surface, or closer than this, out along the surface normal to this gap (default 0.2 cm)")),
		MCPParam::Optional(TEXT("pushOutReachCm"), EType::Number, TEXT("With pushOutMesh, only part vertices within this distance of its surface are pushed (default 5)")),
		MCPParam::Optional(TEXT("maxTriangles"), EType::Integer, TEXT("Reduce the part to at most this many triangles first, keeping its normals and first UV (default 0, no budget)")),
		MCPParam::Optional(TEXT("materialSlotName"), EType::String, TEXT("Slot name for a part with one material (default the part's own)")),
		MCPParam::Optional(TEXT("replaceExisting"), EType::Boolean, TEXT("Replace a SkeletalMesh already at destinationPath when nothing references it (default false)")).Default(false),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the new mesh (default true)")).Default(true),
	}, MCPSpec::ExactlyOne({ { TEXT("socketName") }, { TEXT("relativeTransform") } }));
	Registry.RegisterHandlerWithTimeout(TEXT("split_skeletal_mesh"), &SplitSkeletalMesh, 600.0f, {
		SpecAssetPath,
		MCPParam::Required(TEXT("pieceSpecs"), EType::Array, TEXT("At least two pieces, each {name, bones?, includeDescendants? (default true), materialSlots?, minShare?}. A triangle goes to the first piece listing its material slot, else the first whose minShare its bone-weight share reaches, else the piece with the largest share")).Items(EType::Object),
		MCPParam::Required(TEXT("destination"), EType::String, TEXT("Content folder the pieces are written to")),
		MCPParam::Optional(TEXT("namePrefix"), EType::String, TEXT("Prefix of each piece's asset name, before the piece name (default SKM_)")),
		MCPParam::Optional(TEXT("defaultPiece"), EType::String, TEXT("Piece that takes triangles no rule claims (default the last)")),
		MCPParam::Optional(TEXT("absorbIslandsBelow"), EType::Integer, TEXT("Relabel connected islands of fewer triangles than this to their neighbours' piece (default 0, off)")),
		MCPParam::Optional(TEXT("keepSeamNormals"), EType::Boolean, TEXT("Draw every piece with the whole mesh's normals, so seams shade alike (default true)")),
		MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("Source LOD to split (default 0); each piece has one LOD")),
		MCPSharedParam::DryRun().Describe(TEXT("Report each piece's triangles and the seams without writing anything")),
		MCPParam::Optional(TEXT("replaceExisting"), EType::Boolean, TEXT("Replace meshes already at the output paths when nothing references them (default false)")).Default(false),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the pieces (default true)")).Default(true),
	});
	// Fit finishing, in SkeletalMeshHandlers_Parts.cpp (#2206).
	Registry.RegisterHandlerWithTimeout(TEXT("copy_skin_weights_from_reference"), &CopySkinWeightsFromReference, 600.0f, {
		SpecAssetPath,
		MCPParam::Required(TEXT("referenceMesh"), EType::String, TEXT("SkeletalMesh whose weights the region takes, posed and placed over assetPath, with bones of the same names")),
		MCPParam::Required(TEXT("bones"), EType::Array, TEXT("Bones of the region, such as the spine and clavicles or the thighs and calves")).Items(EType::String),
		MCPParam::Optional(TEXT("includeDescendants"), EType::Boolean, TEXT("Count the bones below each entry too (default false)")),
		MCPParam::Optional(TEXT("featherStart"), EType::Number, TEXT("A vertex whose own weight share on the region is at or below this keeps its weights (default 0.2)")),
		MCPParam::Optional(TEXT("featherEnd"), EType::Number, TEXT("At or above this share a vertex takes the reference's weights wholly; between the two it blends on a smoothstep (default 0.6)")),
		MCPParam::Optional(TEXT("maxDistanceCm"), EType::Number, TEXT("Vertices farther than this from the reference's region surface keep their weights (default 10)")),
		MCPSharedParam::DryRun().Describe(TEXT("Report what would change without writing")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the mesh (default true)")).Default(true),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("weld_skeletal_mesh_seams"), &WeldSkeletalMeshSeams, 600.0f, {
		SpecAssetPath,
		MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("Source LOD to weld (default 0)")),
		MCPParam::Optional(TEXT("weldToleranceCm"), EType::Number, TEXT("Vertices this close become one; their UVs stay apart as separate corners (default 0.001)")),
		MCPParam::Optional(TEXT("recomputeNormals"), EType::Boolean, TEXT("Recompute normals and tangents over the welded mesh and draw those (default true)")),
		MCPSharedParam::DryRun().Describe(TEXT("Count the vertices that would weld without writing")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the mesh (default true)")).Default(true),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("generate_skeletal_mesh_lods"), &GenerateSkeletalMeshLods, 600.0f, {
		MCPParam::Optional(TEXT("assetPath"), EType::String, TEXT("One SkeletalMesh")),
		MCPParam::Optional(TEXT("assetPaths"), EType::Array, TEXT("SkeletalMeshes, at most 500")).Items(EType::String),
		MCPParam::Optional(TEXT("directory"), EType::String, TEXT("Every SkeletalMesh in this folder")),
		MCPParam::Optional(TEXT("recursive"), EType::Boolean, TEXT("With directory, include subfolders (default true)")),
		MCPParam::Required(TEXT("lodCount"), EType::Integer, TEXT("Total LODs including LOD 0, 1 to 8")),
		MCPParam::Optional(TEXT("trianglePercentages"), EType::Array, TEXT("Triangle percentage of LOD 0 for each LOD after it, lodCount - 1 values above 0 and at most 100 (default the engine's reduction settings)")).Items(EType::Number),
		MCPParam::Optional(TEXT("regenerateImported"), EType::Boolean, TEXT("Also regenerate LODs that were imported rather than generated (default false)")),
		MCPParam::Optional(TEXT("skipExisting"), EType::Boolean, TEXT("Skip a mesh already at lodCount (default true)")),
		MCPSharedParam::DryRun().Describe(TEXT("Report each mesh's LODs and what would happen without changing anything")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save each changed mesh (default true)")).Default(true),
	}, MCPSpec::ExactlyOne({ { TEXT("assetPath") }, { TEXT("assetPaths") }, { TEXT("directory") } }));
	Registry.RegisterHandlerWithTimeout(TEXT("regenerate_skeletal_lods"), &RegenerateSkeletalLods, 600.0f, {
		SpecAssetPath,
		MCPParam::Optional(TEXT("shares"), EType::Array, TEXT("Fraction of LOD 0's triangles each LOD after it keeps, one value above 0 and at most 1 per LOD; more values than the mesh has LODs adds LODs (default halves per existing LOD: 0.5, 0.25, ...)")).Items(EType::Number),
		MCPParam::Optional(TEXT("method"), EType::String, TEXT("Simplifier (default AttributeAware)")).Enum({ TEXT("StandardQEM"), TEXT("VolumePreserving"), TEXT("AttributeAware"), TEXT("AttributeAwareV2") }),
		MCPParam::Optional(TEXT("preserveVertexPositions"), EType::Boolean, TEXT("Keep every remaining vertex at a position LOD 0 has, so small parts are not moved by collapses (default false)")),
		MCPParam::Optional(TEXT("allowSeamCollapse"), EType::Boolean, TEXT("Let the simplifier collapse UV and normal seams (default true)")),
		MCPSharedParam::DryRun().Describe(TEXT("Report each LOD's target triangle count without changing anything")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the mesh (default true)")).Default(true),
	});
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::ReadSkinWeights(const TSharedPtr<FJsonObject>& Params)
{
	// Read before the target resolves; also on engines that refuse the call (#1057).
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("vertexIndices"), TEXT("lodIndex"), TEXT("profileName") });
	FMCPSkinWeightTarget Target;
	if (TSharedPtr<FJsonValue> Error = MCPResolveSkinWeightTarget(Params, Target)) return Error;

	TArray<int32> VertexIndices;
	if (TSharedPtr<FJsonValue> Error = MCPParseSkinWeightVertexIndices(Params, *Target.Description, VertexIndices)) return Error;

	const FSkeletalMeshConstAttributes Attributes(*Target.Description);
	const FSkinWeightsVertexAttributesConstRef SkinWeights = Attributes.GetVertexSkinWeights(Target.ProfileName);
	const FReferenceSkeleton& RefSkeleton = Target.Mesh->GetRefSkeleton();
	TArray<TSharedPtr<FJsonValue>> Vertices;
	for (const int32 VertexIndex : VertexIndices)
	{
		UE::AnimationCore::FBoneWeights Weights;
		const FVertexBoneWeightsConst SourceWeights = SkinWeights.Get(FVertexID(VertexIndex));
		if (TSharedPtr<FJsonValue> Error = MCPReadExactSkinWeights(
			SourceWeights,
			RefSkeleton,
			FString::Printf(TEXT("vertexIndices[%d]=%d"), Vertices.Num(), VertexIndex),
			Weights))
		{
			return Error;
		}
		Vertices.Add(MakeShared<FJsonValueObject>(MCPSerializeSkinWeightVertex(VertexIndex, Weights, RefSkeleton)));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), Target.Mesh->GetPathName());
	Result->SetNumberField(TEXT("lodIndex"), Target.LodIndex);
	Result->SetStringField(TEXT("profileName"), Target.DisplayProfileName);
	Result->SetNumberField(TEXT("vertexCount"), Target.Description->Vertices().Num());
	Result->SetNumberField(TEXT("count"), Vertices.Num());
	Result->SetNumberField(TEXT("maxVerticesPerCall"), MCPSkinWeightMaxVerticesPerCall);
	Result->SetNumberField(TEXT("maxInfluences"), Target.MaxInfluences);
	Result->SetStringField(
		TEXT("weightEncoding"),
		TEXT("source MeshDescription weights are normalized and quantized to uint16; rawWeight is exact source storage, while the rebuilt render buffer may use 8-bit weights unless high-precision skin weights are enabled"));
	Result->SetArrayField(TEXT("vertices"), Vertices);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::ReadBoneVertexBounds(const TSharedPtr<FJsonObject>& Params)
{
	// Read before the target resolves; also on engines that refuse the call (#1057).
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("boneNames"), TEXT("minWeight"), TEXT("lodIndex"), TEXT("profileName") });
	FMCPSkinWeightTarget Target;
	if (TSharedPtr<FJsonValue> Error = MCPResolveSkinWeightTarget(Params, Target)) return Error;

	const FReferenceSkeleton& RefSkeleton = Target.Mesh->GetRefSkeleton();
	const int32 BoneCount = RefSkeleton.GetNum();
	if (BoneCount <= 0)
	{
		return MCPError(FString::Printf(TEXT("'%s' has an empty reference skeleton"), *Target.Mesh->GetPathName()));
	}

	// minWeight switches from one bone per vertex to every bone at or above the threshold.
	bool bThresholdMode = false;
	double MinWeight = 0.0;
	if (HasParam(Params, TEXT("minWeight")))
	{
		if (!TryGetNumberParam(Params, TEXT("minWeight"), MinWeight)
			|| !FMath::IsFinite(MinWeight) || MinWeight <= 0.0 || MinWeight > 1.0)
		{
			return MCPError(TEXT("minWeight must be a finite number with 0 < minWeight <= 1"));
		}
		bThresholdMode = true;
	}

	TArray<int32> RequestedBones;
	if (HasParam(Params, TEXT("boneNames")))
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!TryGetArrayParam(Params, TEXT("boneNames"), Values) || !Values || Values->IsEmpty())
		{
			return MCPError(TEXT("boneNames must be a non-empty array of bone names; omit it for every weighted bone"));
		}
		for (int32 InputIndex = 0; InputIndex < Values->Num(); ++InputIndex)
		{
			FString BoneName;
			if (!(*Values)[InputIndex].IsValid() || !(*Values)[InputIndex]->TryGetString(BoneName) || BoneName.IsEmpty())
			{
				return MCPError(FString::Printf(TEXT("boneNames[%d] must be a non-empty string"), InputIndex));
			}
			const int32 BoneIndex = RefSkeleton.FindBoneIndex(FName(*BoneName));
			if (BoneIndex == INDEX_NONE)
			{
				return MCPError(FString::Printf(
					TEXT("boneNames[%d]='%s' is not a bone of '%s'"), InputIndex, *BoneName, *Target.Mesh->GetPathName()));
			}
			if (RequestedBones.Contains(BoneIndex))
			{
				return MCPError(FString::Printf(TEXT("boneNames contains duplicate bone '%s'"), *BoneName));
			}
			RequestedBones.Add(BoneIndex);
		}
	}

	// Bind-pose component-space transform of every bone. Parents precede children in a reference skeleton.
	const TArray<FTransform>& RefBonePose = RefSkeleton.GetRefBonePose();
	TArray<FTransform> ComponentPose;
	ComponentPose.SetNum(BoneCount);
	for (int32 BoneIndex = 0; BoneIndex < BoneCount; ++BoneIndex)
	{
		const int32 ParentIndex = RefSkeleton.GetParentIndex(BoneIndex);
		ComponentPose[BoneIndex] = ParentIndex == INDEX_NONE
			? RefBonePose[BoneIndex]
			: RefBonePose[BoneIndex] * ComponentPose[ParentIndex];
	}

	struct FBoneAccumulator
	{
		int32 VertexCount = 0;
		FBox ComponentBox = FBox(ForceInit);
		FBox BoneBox = FBox(ForceInit);
	};
	TArray<FBoneAccumulator> Accumulators;
	Accumulators.SetNum(BoneCount);

	const FMeshDescription& Description = *Target.Description;
	const FSkeletalMeshConstAttributes Attributes(Description);
	const FSkinWeightsVertexAttributesConstRef SkinWeights = Attributes.GetVertexSkinWeights(Target.ProfileName);
	const TVertexAttributesConstRef<FVector3f> Positions = Description.GetVertexPositions();

	auto AddVertex = [&](const int32 BoneIndex, const FVector& Position)
	{
		FBoneAccumulator& Accumulator = Accumulators[BoneIndex];
		++Accumulator.VertexCount;
		Accumulator.ComponentBox += Position;
		Accumulator.BoneBox += ComponentPose[BoneIndex].InverseTransformPosition(Position);
	};

	int32 SourceVertexCount = 0;
	int32 UnweightedVertexCount = 0;
	int32 BelowThresholdVertexCount = 0;
	for (const FVertexID VertexID : Description.Vertices().GetElementIDs())
	{
		++SourceVertexCount;
		const FVector Position(Positions[VertexID]);
		const FVertexBoneWeightsConst Weights = SkinWeights.Get(VertexID);
		int32 DominantBone = INDEX_NONE;
		float DominantWeight = 0.0f;
		bool bCounted = false;
		bool bHasInfluence = false;
		for (int32 InfluenceIndex = 0; InfluenceIndex < Weights.Num(); ++InfluenceIndex)
		{
			const UE::AnimationCore::FBoneWeight Weight = Weights[InfluenceIndex];
			const int32 BoneIndex = static_cast<int32>(Weight.GetBoneIndex());
			if (!RefSkeleton.IsValidIndex(BoneIndex) || Weight.GetRawWeight() == 0)
			{
				continue;
			}
			bHasInfluence = true;
			if (bThresholdMode)
			{
				if (Weight.GetWeight() >= MinWeight)
				{
					AddVertex(BoneIndex, Position);
					bCounted = true;
				}
			}
			// Ties go to the lower bone index so the result does not depend on influence order.
			else if (Weight.GetWeight() > DominantWeight
				|| (Weight.GetWeight() == DominantWeight && BoneIndex < DominantBone))
			{
				DominantBone = BoneIndex;
				DominantWeight = Weight.GetWeight();
			}
		}
		if (!bThresholdMode && DominantBone != INDEX_NONE)
		{
			AddVertex(DominantBone, Position);
			bCounted = true;
		}
		if (!bHasInfluence)
		{
			++UnweightedVertexCount;
		}
		else if (!bCounted)
		{
			++BelowThresholdVertexCount;
		}
	}

	auto BoxToJson = [](const FBox& Box)
	{
		auto Object = MakeShared<FJsonObject>();
		Object->SetObjectField(TEXT("min"), MCPVec3ToJsonObject(Box.Min));
		Object->SetObjectField(TEXT("max"), MCPVec3ToJsonObject(Box.Max));
		Object->SetObjectField(TEXT("center"), MCPVec3ToJsonObject(Box.GetCenter()));
		Object->SetObjectField(TEXT("extent"), MCPVec3ToJsonObject(Box.GetExtent()));
		return Object;
	};

	TArray<int32> ReportedBones = RequestedBones;
	if (ReportedBones.IsEmpty())
	{
		for (int32 BoneIndex = 0; BoneIndex < BoneCount; ++BoneIndex)
		{
			if (Accumulators[BoneIndex].VertexCount > 0) ReportedBones.Add(BoneIndex);
		}
	}

	TArray<TSharedPtr<FJsonValue>> Bones;
	for (const int32 BoneIndex : ReportedBones)
	{
		const FBoneAccumulator& Accumulator = Accumulators[BoneIndex];
		const int32 ParentIndex = RefSkeleton.GetParentIndex(BoneIndex);
		auto Bone = MakeShared<FJsonObject>();
		Bone->SetStringField(TEXT("boneName"), RefSkeleton.GetBoneName(BoneIndex).ToString());
		Bone->SetNumberField(TEXT("boneIndex"), BoneIndex);
		Bone->SetStringField(TEXT("parentName"), ParentIndex == INDEX_NONE ? FString() : RefSkeleton.GetBoneName(ParentIndex).ToString());
		Bone->SetNumberField(TEXT("vertexCount"), Accumulator.VertexCount);
		Bone->SetObjectField(TEXT("bindPose"), MCPTransformToJsonObject(ComponentPose[BoneIndex]));
		if (Accumulator.VertexCount > 0)
		{
			Bone->SetObjectField(TEXT("componentSpace"), BoxToJson(Accumulator.ComponentBox));
			Bone->SetObjectField(TEXT("boneSpace"), BoxToJson(Accumulator.BoneBox));
		}
		Bones.Add(MakeShared<FJsonValueObject>(Bone));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), Target.Mesh->GetPathName());
	Result->SetNumberField(TEXT("lodIndex"), Target.LodIndex);
	Result->SetStringField(TEXT("profileName"), Target.DisplayProfileName);
	Result->SetStringField(TEXT("mode"), bThresholdMode ? TEXT("minWeight") : TEXT("dominant"));
	if (bThresholdMode)
	{
		Result->SetNumberField(TEXT("minWeight"), MinWeight);
		Result->SetNumberField(TEXT("belowThresholdVertexCount"), BelowThresholdVertexCount);
	}
	Result->SetNumberField(TEXT("vertexCount"), SourceVertexCount);
	Result->SetNumberField(TEXT("unweightedVertexCount"), UnweightedVertexCount);
	Result->SetNumberField(TEXT("skeletonBoneCount"), BoneCount);
	Result->SetNumberField(TEXT("count"), Bones.Num());
	Result->SetStringField(
		TEXT("coordinateSpace"),
		TEXT("componentSpace boxes are source MeshDescription positions in the mesh's bind (reference) pose; boneSpace boxes are the same positions in each bone's bind-pose frame, which is the frame a physics body on that bone uses; bindPose is the bone's component-space reference transform"));
	Result->SetArrayField(TEXT("bones"), Bones);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::ReadSkeletalMeshVertices(const TSharedPtr<FJsonObject>& Params)
{
	// Read before the target resolves; also on engines that refuse the call (#1057).
	MCPReadParamsAhead(Params, {
		TEXT("assetPath"), TEXT("boneNames"), TEXT("includeChildBones"), TEXT("minWeight"), TEXT("box"),
		TEXT("include"), TEXT("offset"), TEXT("limit"), TEXT("dumpToFile"), TEXT("outputPath"),
		TEXT("lodIndex"), TEXT("profileName") });
	FMCPSkinWeightTarget Target;
	if (TSharedPtr<FJsonValue> Error = MCPResolveSkinWeightTarget(Params, Target)) return Error;
	const FReferenceSkeleton& RefSkeleton = Target.Mesh->GetRefSkeleton();

	// Every selector and the page are checked before any vertex is read.
	MCPVertexRead::FIncludes Include;
	MCPVertexRead::FBoneSelection Bones;
	bool bByBox = false;
	FBox SelectionBox(ForceInit);
	MCPVertexRead::FPage Page;
	if (TSharedPtr<FJsonValue> Error = MCPVertexRead::ParseIncludes(Params, Include)) return Error;
	if (TSharedPtr<FJsonValue> Error = MCPVertexRead::ParseBoneSelection(Params, RefSkeleton, Target.Mesh->GetPathName(), Bones)) return Error;
	if (TSharedPtr<FJsonValue> Error = MCPVertexRead::ParseBox(Params, bByBox, SelectionBox)) return Error;
	if (TSharedPtr<FJsonValue> Error = MCPVertexRead::ParsePage(Params, TEXT("offset"), Page)) return Error;

	const FMeshDescription& Description = *Target.Description;
	const FSkeletalMeshConstAttributes Attributes(Description);
	const FSkinWeightsVertexAttributesConstRef SkinWeights = Attributes.GetVertexSkinWeights(Target.ProfileName);
	const TVertexAttributesConstRef<FVector3f> Positions = Description.GetVertexPositions();

	// Selected in vertex ID order, so pages are stable between calls.
	struct FSelectedVertex
	{
		FVertexID ID;
		float SelectedWeight = 0.0f;
	};
	TArray<FSelectedVertex> Selected;
	TArray<int32> SelectionOrdinal;
	SelectionOrdinal.Init(INDEX_NONE, Description.Vertices().GetArraySize());
	FBox SelectedBounds(ForceInit);
	int32 SourceVertexCount = 0;
	for (const FVertexID VertexID : Description.Vertices().GetElementIDs())
	{
		++SourceVertexCount;
		const FVector Position(Positions[VertexID]);
		if (bByBox && !SelectionBox.IsInsideOrOn(Position)) continue;
		float BoneWeight = 0.0f;
		if (Bones.bActive)
		{
			const FVertexBoneWeightsConst Weights = SkinWeights.Get(VertexID);
			for (int32 InfluenceIndex = 0; InfluenceIndex < Weights.Num(); ++InfluenceIndex)
			{
				const UE::AnimationCore::FBoneWeight Weight = Weights[InfluenceIndex];
				if (Bones.IsSelected(static_cast<int32>(Weight.GetBoneIndex()))) BoneWeight += Weight.GetWeight();
			}
			if (!Bones.Keeps(BoneWeight)) continue;
		}
		SelectionOrdinal[VertexID.GetValue()] = Selected.Num();
		Selected.Add({ VertexID, BoneWeight });
		SelectedBounds += Position;
	}
	Page.Resolve(Selected.Num());

	TArray<TSharedPtr<FJsonValue>> Vertices;
	Vertices.Reserve(Page.End - Page.First);
	for (int32 Ordinal = Page.First; Ordinal < Page.End; ++Ordinal)
	{
		const FSelectedVertex& Entry = Selected[Ordinal];
		auto Vertex = MakeShared<FJsonObject>();
		Vertex->SetNumberField(TEXT("vertexIndex"), Entry.ID.GetValue());
		if (Include.bPositions)
		{
			Vertex->SetObjectField(TEXT("position"), MCPVec3ToJsonObject(FVector(Positions[Entry.ID])));
		}
		if (Bones.bActive)
		{
			Vertex->SetNumberField(TEXT("selectedWeight"), Entry.SelectedWeight);
		}
		if (Include.bWeights)
		{
			const FVertexBoneWeightsConst Weights = SkinWeights.Get(Entry.ID);
			TArray<TSharedPtr<FJsonValue>> Influences;
			for (int32 InfluenceIndex = 0; InfluenceIndex < Weights.Num(); ++InfluenceIndex)
			{
				const UE::AnimationCore::FBoneWeight Weight = Weights[InfluenceIndex];
				if (Weight.GetRawWeight() == 0) continue;
				const int32 BoneIndex = static_cast<int32>(Weight.GetBoneIndex());
				auto Influence = MakeShared<FJsonObject>();
				Influence->SetStringField(
					TEXT("boneName"),
					RefSkeleton.IsValidIndex(BoneIndex) ? RefSkeleton.GetBoneName(BoneIndex).ToString() : FString());
				Influence->SetNumberField(TEXT("boneIndex"), BoneIndex);
				Influence->SetNumberField(TEXT("weight"), Weight.GetWeight());
				Influences.Add(MakeShared<FJsonValueObject>(Influence));
			}
			Vertex->SetArrayField(TEXT("influences"), Influences);
		}
		Vertices.Add(MakeShared<FJsonValueObject>(Vertex));
	}

	TArray<TSharedPtr<FJsonValue>> Triangles;
	int32 SelectedTriangleCount = 0;
	if (Include.bTriangles)
	{
		SelectedTriangleCount = MCPVertexRead::CollectTriangles(
			[&Description](auto&& Visit)
			{
				for (const FTriangleID TriangleID : Description.Triangles().GetElementIDs())
				{
					const TArrayView<const FVertexID> Corners = Description.GetTriangleVertices(TriangleID);
					if (Corners.Num() != 3) continue;
					MCPVertexRead::FTriangle Triangle;
					Triangle.Index = TriangleID.GetValue();
					for (int32 Corner = 0; Corner < 3; ++Corner) Triangle.Corners[Corner] = Corners[Corner].GetValue();
					Triangle.Group = Description.GetTrianglePolygonGroup(TriangleID).GetValue();
					Visit(Triangle);
				}
			},
			SelectionOrdinal, Page, TEXT("polygonGroup"), Triangles);
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), Target.Mesh->GetPathName());
	Result->SetNumberField(TEXT("lodIndex"), Target.LodIndex);
	Result->SetStringField(TEXT("profileName"), Target.DisplayProfileName);
	MCPVertexRead::SetSelectionSummary(Result, SourceVertexCount, Selected.Num(), Bones, SelectedBounds);
	if (Include.bTriangles)
	{
		Result->SetNumberField(TEXT("selectedTriangleCount"), SelectedTriangleCount);
	}
	Result->SetStringField(
		TEXT("coordinateSpace"),
		TEXT("positions, box and selectedBounds are source MeshDescription positions in the mesh's bind (reference) pose, in cm; vertexIndex and triangleIndex are source IDs, the IDs read_skeletal_mesh_skin_weights and set_skeletal_mesh_skin_weights take"));

	const FString PathHash = FString::Printf(TEXT("%08x"), GetTypeHash(Target.Mesh->GetPathName()));
	const FString DefaultDumpPath = FPaths::Combine(
		TEXT("UE_MCP"), TEXT("SkeletalMeshVertices"),
		FPaths::MakeValidFileName(FString::Printf(
			TEXT("%s_LOD%d_%s"), *Target.Mesh->GetName(), Target.LodIndex, *PathHash)) + TEXT(".json"));
	return MCPVertexRead::Finish(
		Result, Vertices, Triangles, Include.bTriangles, Page, TEXT("offset"), Selected.Num(),
		DefaultDumpPath, TEXT("skeletal mesh vertex dump"));
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::SetSkinWeights(const TSharedPtr<FJsonObject>& Params)
{
	// Read before the target resolves; also on engines that refuse the call (#1057).
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("edits"), TEXT("lodIndex"), TEXT("profileName"), TEXT("restoreRawWeights") });
	FMCPSkinWeightTarget Target;
	if (TSharedPtr<FJsonValue> Error = MCPResolveSkinWeightTarget(Params, Target)) return Error;

	// The complete batch is parsed, range checked, bone resolved, de-duplicated,
	// quantized and normalized before Modify() or ModifyMeshDescription(). A bad
	// final entry therefore cannot leave the valid prefix written.
	TArray<FMCPSkinWeightEdit> Edits;
	if (TSharedPtr<FJsonValue> Error = MCPParseSkinWeightEdits(Params, Target, Edits)) return Error;

	bool bNeedsMutation = false;
	for (const FMCPSkinWeightEdit& Edit : Edits)
	{
		if (Edit.Before != Edit.Desired)
		{
			bNeedsMutation = true;
			break;
		}
	}
	if (bNeedsMutation)
	{
		if (TSharedPtr<FJsonValue> Blocked = MCPAssetWriteBlockedError(
			Target.Mesh,
			Target.Mesh->GetPathName(),
			TEXT("set skeletal mesh skin weights")))
		{
			return Blocked;
		}
	}

	FSkeletalMeshAttributes Attributes(*Target.Description);
	FSkinWeightsVertexAttributesRef SkinWeights = Attributes.GetVertexSkinWeights(Target.ProfileName);
	const FSkinWeightsVertexAttributesConstRef ReadbackWeights =
		FSkeletalMeshConstAttributes(*Target.Description).GetVertexSkinWeights(Target.ProfileName);
	if (bNeedsMutation)
	{
		// ModifyMeshDescription returns false when no transaction is open, so open
		// one; the edit is then undoable and the false return is not a failure.
		FScopedTransaction Transaction(NSLOCTEXT("UEMCP", "SetSkinWeights", "Set Skeletal Mesh Skin Weights"));
		Target.Mesh->Modify();
		Target.Mesh->ModifyMeshDescription(Target.LodIndex);
		TSharedPtr<FJsonValue> ReadbackError;
		for (FMCPSkinWeightEdit& Edit : Edits)
		{
			if (Edit.Before != Edit.Desired)
			{
				SkinWeights.Set(FVertexID(Edit.VertexIndex), Edit.Desired);
			}
			// Read exact source storage back. A failed validation is restored below
			// before this handler reports an error.
			const FVertexBoneWeightsConst SourceWeights = ReadbackWeights.Get(FVertexID(Edit.VertexIndex));
			if (TSharedPtr<FJsonValue> Error = MCPReadExactSkinWeights(
				SourceWeights,
				Target.Mesh->GetRefSkeleton(),
				FString::Printf(TEXT("edited vertex %d"), Edit.VertexIndex),
				Edit.After))
			{
				ReadbackError = Error;
				break;
			}
		}
		if (ReadbackError.IsValid())
		{
			for (const FMCPSkinWeightEdit& Edit : Edits)
			{
				SkinWeights.Set(FVertexID(Edit.VertexIndex), Edit.Before);
			}
			Target.Mesh->CommitMeshDescription(Target.LodIndex);
			return ReadbackError;
		}

		USkeletalMesh::FCommitMeshDescriptionParams CommitParams;
#if UE_MCP_HAS_5_5_API
		CommitParams.bUpdateMorphTargets = false;
		// A named profile needs mesh-level profile metadata synchronized for rebuilt
		// render data. This does not write another profile's source weights.
		CommitParams.bUpdateSkinWeightProfiles = !Target.ProfileName.IsNone();
		CommitParams.bUpdateVertexAttributes = false;
		CommitParams.bUpdateVertexColors = false;
#else
		// 5.4's params carry only bMarkPackageDirty and bForceUpdate; it always
		// refreshes the derived data the four flags above select on 5.5+.
#endif
		CommitParams.bForceUpdate = true;
		if (!Target.Mesh->CommitMeshDescription(Target.LodIndex, CommitParams))
		{
			// Keep a failed commit from leaving the selected source attributes changed
			// in memory. No other vertex, LOD or profile was addressed at any point.
			for (const FMCPSkinWeightEdit& Edit : Edits)
			{
				SkinWeights.Set(FVertexID(Edit.VertexIndex), Edit.Before);
			}
			Target.Mesh->CommitMeshDescription(Target.LodIndex, CommitParams);
			return MCPError(FString::Printf(
				TEXT("Failed to commit skin weights to LOD %d of '%s'; selected weights were restored in memory"),
				Target.LodIndex,
				*Target.Mesh->GetPathName()));
		}
		Target.Mesh->Build();
		Target.Mesh->PostEditChange();
		Target.Mesh->MarkPackageDirty();
		FString SaveError;
		if (!SaveAssetPackageChecked(Target.Mesh, SaveError))
		{
			auto Result = MCPErrorObject(FString::Printf(
				TEXT("Failed to save SkeletalMesh: %s. The selected source weights changed in memory and remain dirty; use the rollback payload to restore them or save the package after fixing the write failure."),
				*Target.Mesh->GetPathName()));
			Result->SetStringField(TEXT("saveError"), SaveError);
			Result->SetStringField(TEXT("assetPath"), Target.Mesh->GetPathName());
			Result->SetNumberField(TEXT("lodIndex"), Target.LodIndex);
			Result->SetStringField(TEXT("profileName"), Target.DisplayProfileName);
			Result->SetBoolField(TEXT("updated"), true);
			Result->SetBoolField(TEXT("saved"), false);
			Result->SetBoolField(TEXT("changedButUnsaved"), true);
			TArray<TSharedPtr<FJsonValue>> FailedEditResults;
			const FReferenceSkeleton& RefSkeleton = Target.Mesh->GetRefSkeleton();
			for (const FMCPSkinWeightEdit& Edit : Edits)
			{
				FailedEditResults.Add(MakeShared<FJsonValueObject>(MCPSerializeSkinWeightEdit(Edit, RefSkeleton)));
			}
			Result->SetArrayField(TEXT("edits"), FailedEditResults);
			MCPSetRollback(Result, TEXT("set_skeletal_mesh_skin_weights"), MCPMakeSkinWeightRollbackPayload(Target, Edits));
			return MCPResult(Result);
		}
	}
	else
	{
		for (FMCPSkinWeightEdit& Edit : Edits)
		{
			Edit.After = Edit.Before;
		}
	}

	const FReferenceSkeleton& RefSkeleton = Target.Mesh->GetRefSkeleton();
	TArray<TSharedPtr<FJsonValue>> EditResults;
	int32 ChangedVertices = 0;
	for (const FMCPSkinWeightEdit& Edit : Edits)
	{
		ChangedVertices += Edit.Before != Edit.After ? 1 : 0;
		EditResults.Add(MakeShared<FJsonValueObject>(MCPSerializeSkinWeightEdit(Edit, RefSkeleton)));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), Target.Mesh->GetPathName());
	Result->SetNumberField(TEXT("lodIndex"), Target.LodIndex);
	Result->SetStringField(TEXT("profileName"), Target.DisplayProfileName);
	Result->SetBoolField(TEXT("updated"), ChangedVertices > 0);
	Result->SetBoolField(TEXT("saved"), ChangedVertices > 0);
	Result->SetNumberField(TEXT("changedVertices"), ChangedVertices);
	Result->SetNumberField(TEXT("unchangedVertices"), Edits.Num() - ChangedVertices);
	Result->SetNumberField(TEXT("maxInfluences"), Target.MaxInfluences);
	Result->SetStringField(
		TEXT("weightEncoding"),
		TEXT("after is read back from uint16 source MeshDescription storage after native normalization/pruning; the rebuilt render buffer may use 8-bit weights unless high-precision skin weights are enabled"));
	Result->SetArrayField(TEXT("edits"), EditResults);
	if (ChangedVertices > 0)
	{
		MCPSetRollback(Result, TEXT("set_skeletal_mesh_skin_weights"), MCPMakeSkinWeightRollbackPayload(Target, Edits));
	}
	else
	{
		MCPSetNoRollback(Result, TEXT("Every selected vertex already held the requested normalized weights, so nothing was written."));
	}
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::ReadBuildSettings(const TSharedPtr<FJsonObject>& Params)
{
	// ResolveTargetLods reads these after the load (#1057).
	MCPReadParamsAhead(Params, { TEXT("lodIndex"), TEXT("allLods") });
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	USkeletalMesh* Mesh = LoadAssetByPath<USkeletalMesh>(AssetPath);
	if (!Mesh) return MCPError(FString::Printf(TEXT("SkeletalMesh not found: %s"), *AssetPath));

	TArray<FTargetLod> Targets;
	if (TSharedPtr<FJsonValue> Error = ResolveTargetLods(Params, Mesh, Targets)) return Error;

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), Mesh->GetPathName());
	Result->SetNumberField(TEXT("lodCount"), Mesh->GetLODNum());
	TArray<TSharedPtr<FJsonValue>> Lods;
	for (const FTargetLod& Target : Targets)
	{
		Lods.Add(MakeShared<FJsonValueObject>(MakeLodResult(Target.Index, Target.Before, Target.Before)));
	}
	Result->SetArrayField(TEXT("lods"), Lods);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::SetOptimizeForInstancing(const TSharedPtr<FJsonObject>& Params)
{
	// Read before the load; also on engines that refuse the call (#1057).
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("enabled"), TEXT("lodIndex"), TEXT("allLods") });
#if !UE_MCP_HAS_5_8_API
	// bOptimizeForInstancing is a 5.8 engine feature with no earlier equivalent,
	// so there is nothing to write and nothing to stand in for it. The action
	// stays registered and says why, rather than answering "Unknown method".
	return MCPUnsupportedEngineError(TEXT("set_skeletal_mesh_optimize_for_instancing"), TEXT("5.8"),
		TEXT("FSkeletalMeshBuildSettings::bOptimizeForInstancing does not exist in this engine, ")
		TEXT("and no earlier skeletal mesh build setting stands in for it, so there is nothing to set here"));
#else
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	bool bEnabled = false;
	if (!TryGetBoolParam(Params, TEXT("enabled"), bEnabled))
	{
		return MCPError(TEXT("Missing required parameter 'enabled'"));
	}

	USkeletalMesh* Mesh = LoadAssetByPath<USkeletalMesh>(AssetPath);
	if (!Mesh) return MCPError(FString::Printf(TEXT("SkeletalMesh not found: %s"), *AssetPath));

	TArray<FTargetLod> Targets;
	if (TSharedPtr<FJsonValue> Error = ResolveTargetLods(Params, Mesh, Targets)) return Error;

	bool bNeedsMutation = false;
	for (const FTargetLod& Target : Targets)
	{
		if (Target.Before.bOptimizeForInstancing != bEnabled)
		{
			bNeedsMutation = true;
			break;
		}
	}

	TArray<TSharedPtr<FJsonValue>> Lods;
	// Which LODs this call actually flipped, not how many. The rollback below has
	// to address exactly those and no others.
	TArray<int32> ChangedLodIndices;
	if (bNeedsMutation)
	{
		// Establish the transaction before the first setter. The subsystem also
		// protects its scoped rebuild, but this preserves the handler's explicit
		// mutation boundary for undo/redo and fail-closed preflight behavior.
		Mesh->Modify();
		for (const FTargetLod& Target : Targets)
		{
			if (Target.Before.bOptimizeForInstancing != bEnabled)
			{
				ChangedLodIndices.Add(Target.Index);
				FSkeletalMeshBuildSettings Updated = Target.Before;
				Updated.bOptimizeForInstancing = bEnabled;
				USkeletalMeshEditorSubsystem::SetLodBuildSettings(Mesh, Target.Index, Updated);
			}
			FSkeletalMeshBuildSettings After;
			USkeletalMeshEditorSubsystem::GetLodBuildSettings(Mesh, Target.Index, After);
			Lods.Add(MakeShared<FJsonValueObject>(MakeLodResult(Target.Index, Target.Before, After)));
		}
		FString SaveError;
		if (!SaveAssetPackageChecked(Mesh, SaveError))
		{
			return MCPError(FString::Printf(TEXT("Failed to save SkeletalMesh: %s. %s"), *Mesh->GetPathName(), *SaveError));
		}
	}
	else
	{
		for (const FTargetLod& Target : Targets)
		{
			Lods.Add(MakeShared<FJsonValueObject>(MakeLodResult(Target.Index, Target.Before, Target.Before)));
		}
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), Mesh->GetPathName());
	Result->SetBoolField(TEXT("enabled"), bEnabled);
	Result->SetBoolField(TEXT("updated"), bNeedsMutation);
	Result->SetBoolField(TEXT("saved"), bNeedsMutation);
	Result->SetNumberField(TEXT("changedLods"), ChangedLodIndices.Num());
	Result->SetArrayField(TEXT("lods"), Lods);

	// The inverse is this same action carrying the flag the mesh used to hold.
	// bOptimizeForInstancing is a bool, so every LOD this call flipped held
	// !bEnabled, and one replay restores all of them. What limits the rollback is
	// addressing: the action targets one lodIndex or every LOD, so a partial set
	// of flipped LODs cannot be named.
	const int32 LodCount = Mesh->GetLODNum();
	if (ChangedLodIndices.IsEmpty())
	{
		MCPSetNoRollback(Result,
			TEXT("Every targeted LOD already held the requested bOptimizeForInstancing value, ")
			TEXT("so no build setting was written and there is nothing to undo."));
	}
	else if (ChangedLodIndices.Num() == 1 || ChangedLodIndices.Num() == LodCount)
	{
		auto Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), Mesh->GetPathName());
		Payload->SetBoolField(TEXT("enabled"), !bEnabled);
		if (ChangedLodIndices.Num() == LodCount)
		{
			Payload->SetBoolField(TEXT("allLods"), true);
		}
		else
		{
			Payload->SetNumberField(TEXT("lodIndex"), ChangedLodIndices[0]);
		}
		MCPSetRollback(Result, TEXT("set_skeletal_mesh_optimize_for_instancing"), Payload);
	}
	else
	{
		MCPSetNoRollback(Result, FString::Printf(
			TEXT("bOptimizeForInstancing was flipped on %d of this mesh's %d LODs, and ")
			TEXT("set_skeletal_mesh_optimize_for_instancing addresses a single lodIndex or all LODs; ")
			TEXT("restoring that mixed state needs a call that accepts a list of LOD indices."),
			ChangedLodIndices.Num(),
			LodCount));
	}
	return MCPResult(Result);
#endif // UE_MCP_HAS_5_8_API
}

// ---------------------------------------------------------------------------
// set_skeletal_mesh_build_settings (#1816): write any of a LOD's build settings
// (the LOD's Build Settings in the mesh editor), for instance to put back what a
// re-import reset. Fields go by their FSkeletalMeshBuildSettings name, with or
// without the b prefix, in camelCase or snake_case.
// ---------------------------------------------------------------------------
namespace MCPSkelBuildSettings
{
	FString Normalize(const FString& Name, bool bStripBoolPrefix)
	{
		FString Out = Name.Replace(TEXT("_"), TEXT("")).ToLower();
		if (bStripBoolPrefix && Out.Len() > 1 && Out[0] == TEXT('b')) Out.RightChopInline(1);
		return Out;
	}

	/** Write Fields onto Settings. False with Error on an unknown field or a bad value. */
	bool Apply(const TSharedPtr<FJsonObject>& Fields, FSkeletalMeshBuildSettings& Settings, TArray<FString>& OutWritten, FString& Error)
	{
		UScriptStruct* Struct = FSkeletalMeshBuildSettings::StaticStruct();
		for (const auto& Pair : Fields->Values)
		{
			FProperty* Match = nullptr;
			const FString RawKey(*Pair.Key);
			const FString Key = Normalize(RawKey, false);
			for (TFieldIterator<FProperty> It(Struct); It; ++It)
			{
				const bool bIsBool = It->IsA<FBoolProperty>();
				if (Normalize(It->GetName(), bIsBool) == Normalize(RawKey, bIsBool) || Normalize(It->GetName(), false) == Key) { Match = *It; break; }
			}
			if (!Match)
			{
				TArray<FString> Names;
				for (TFieldIterator<FProperty> It(Struct); It; ++It) Names.Add(It->GetName());
				Error = FString::Printf(TEXT("Unknown build setting '%s'. Settings: [%s]."), *Pair.Key, *FString::Join(Names, TEXT(", ")));
				return false;
			}
			void* Address = Match->ContainerPtrToValuePtr<void>(&Settings);
			if (FBoolProperty* Bool = CastField<FBoolProperty>(Match))
			{
				bool bValue = false;
				if (!Pair.Value->TryGetBool(bValue)) { Error = FString::Printf(TEXT("%s takes true or false"), *Match->GetName()); return false; }
				Bool->SetPropertyValue(Address, bValue);
			}
			else if (FNumericProperty* Number = CastField<FNumericProperty>(Match))
			{
				double Value = 0;
				if (!Pair.Value->TryGetNumber(Value) || !FMath::IsFinite(Value) || Value < 0) { Error = FString::Printf(TEXT("%s takes a finite number of at least 0"), *Match->GetName()); return false; }
				if (Number->IsFloatingPoint()) Number->SetFloatingPointPropertyValue(Address, Value);
				else Number->SetIntPropertyValue(Address, (int64)FMath::RoundToDouble(Value));
			}
			else
			{
				Error = FString::Printf(TEXT("%s cannot be set here"), *Match->GetName());
				return false;
			}
			OutWritten.AddUnique(Match->GetName());
		}
		return true;
	}
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::SetBuildSettings(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("settings"), TEXT("lodSettings"), TEXT("lodIndex"), TEXT("allLods"), TEXT("save") });
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	const TSharedPtr<FJsonObject>* SettingsObject = nullptr;
	const bool bHasSettings = TryGetObjectParam(Params, TEXT("settings"), SettingsObject) && SettingsObject;
	const TArray<TSharedPtr<FJsonValue>>* LodsArray = nullptr;
	const bool bHasLods = TryGetArrayParam(Params, TEXT("lodSettings"), LodsArray) && LodsArray;
	const bool bSave = OptionalBool(Params, TEXT("save"), true);
	if (bHasSettings == bHasLods)
	{
		return MCPError(TEXT("Pass settings (with lodIndex or allLods) or lodSettings [{lodIndex, settings}], not both."));
	}

	USkeletalMesh* Mesh = LoadAssetByPath<USkeletalMesh>(AssetPath);
	if (!Mesh) return MCPError(FString::Printf(TEXT("SkeletalMesh not found: %s"), *AssetPath));
	if (auto Blocked = MCPAssetWriteBlockedError(Mesh, Mesh->GetPathName(), TEXT("set skeletal mesh build settings"))) return Blocked;

	// Each target LOD with the fields to write on it, all validated before the first write.
	struct FPlan { int32 Index; FSkeletalMeshBuildSettings Before; FSkeletalMeshBuildSettings After; TArray<FString> Written; };
	TArray<FPlan> Plans;
	if (bHasSettings)
	{
		TArray<FTargetLod> Targets;
		if (TSharedPtr<FJsonValue> Error = ResolveTargetLods(Params, Mesh, Targets)) return Error;
		for (const FTargetLod& Target : Targets)
		{
			FPlan& Plan = Plans.Add_GetRef({ Target.Index, Target.Before, Target.Before, {} });
			FString Error;
			if (!MCPSkelBuildSettings::Apply(*SettingsObject, Plan.After, Plan.Written, Error)) return MCPError(Error);
		}
	}
	else
	{
		for (int32 I = 0; I < LodsArray->Num(); ++I)
		{
			const TSharedPtr<FJsonObject>* Entry = nullptr;
			const TSharedPtr<FJsonObject>* Fields = nullptr;
			double Index = -1;
			if (!(*LodsArray)[I]->TryGetObject(Entry) || !(*Entry)->TryGetNumberField(TEXT("lodIndex"), Index) || !(*Entry)->TryGetObjectField(TEXT("settings"), Fields))
				return MCPError(FString::Printf(TEXT("lods[%d] must be {lodIndex, settings}"), I));
			const int32 Lod = (int32)Index;
			if (Lod != Index || Lod < 0 || Lod >= Mesh->GetLODNum())
				return MCPError(FString::Printf(TEXT("lods[%d].lodIndex %g is not one of this mesh's %d LODs"), I, Index, Mesh->GetLODNum()));
			FSkeletalMeshBuildSettings Before;
			USkeletalMeshEditorSubsystem::GetLodBuildSettings(Mesh, Lod, Before);
			FPlan& Plan = Plans.Add_GetRef({ Lod, Before, Before, {} });
			FString Error;
			if (!MCPSkelBuildSettings::Apply(*Fields, Plan.After, Plan.Written, Error)) return MCPError(FString::Printf(TEXT("lods[%d]: %s"), I, *Error));
		}
	}

	UScriptStruct* Struct = FSkeletalMeshBuildSettings::StaticStruct();
	TArray<TSharedPtr<FJsonValue>> Lods, RollbackLods;
	int32 Changed = 0;
	for (FPlan& Plan : Plans)
	{
		const bool bDiffers = !Struct->CompareScriptStruct(&Plan.Before, &Plan.After, PPF_None);
		if (bDiffers)
		{
			if (Changed == 0) Mesh->Modify();
			++Changed;
			USkeletalMeshEditorSubsystem::SetLodBuildSettings(Mesh, Plan.Index, Plan.After);
			USkeletalMeshEditorSubsystem::GetLodBuildSettings(Mesh, Plan.Index, Plan.After);
			auto Previous = MakeShared<FJsonObject>();
			auto Full = SerializeBuildSettings(Plan.Before);
			for (const FString& Name : Plan.Written)
			{
				// Serialized names drop nothing but the leading lower-case run; look the field up by normalized name.
				for (const auto& Field : Full->Values)
				{
					const bool bBool = Field.Value->Type == EJson::Boolean;
					const FString FieldKey(*Field.Key);
					if (MCPSkelBuildSettings::Normalize(FieldKey, bBool) == MCPSkelBuildSettings::Normalize(Name, bBool)) Previous->SetField(FieldKey, Field.Value);
				}
			}
			auto Entry = MakeShared<FJsonObject>();
			Entry->SetNumberField(TEXT("lodIndex"), Plan.Index);
			Entry->SetObjectField(TEXT("settings"), Previous);
			RollbackLods.Add(MakeShared<FJsonValueObject>(Entry));
		}
		auto Lod = MakeLodResult(Plan.Index, Plan.Before, Plan.After);
		Lod->SetBoolField(TEXT("buildSettingsChanged"), bDiffers);
		Lods.Add(MakeShared<FJsonValueObject>(Lod));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), Mesh->GetPathName());
	Result->SetNumberField(TEXT("lodCount"), Mesh->GetLODNum());
	Result->SetNumberField(TEXT("changedLods"), Changed);
	Result->SetArrayField(TEXT("lods"), Lods);
	if (Changed == 0)
	{
		MCPSetExisted(Result);
		MCPSetNoRollback(Result, TEXT("Every targeted LOD already held these build settings; nothing was written."));
		return MCPResult(Result);
	}
	MCPSetUpdated(Result);
	if (bSave)
	{
		FString SaveError;
		const bool bSaved = SaveAssetPackageChecked(Mesh, SaveError);
		MCPNoteSaveOutcome(Result, Mesh->GetPathName(), bSaved, SaveError);
	}
	auto Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), Mesh->GetPathName());
	Payload->SetArrayField(TEXT("lodSettings"), RollbackLods);
	Payload->SetBoolField(TEXT("save"), bSave);
	MCPSetRollback(Result, TEXT("set_skeletal_mesh_build_settings"), Payload);
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// Weight share and influence restriction over whole sections (#2175)
//
// A generated character's automatic skinning can put half a poncho's weight on
// the arms, so the garment balloons when the arms move. These answer "what share
// of this section rides on which bones" in one call and move a section's
// weights onto named bones, for thousands of vertices at once. Both work on the
// source MeshDescription, so a rebuild keeps the result.
// ---------------------------------------------------------------------------
namespace MCPSkinWeightShare
{
	constexpr int32 MaxBoneGroups = 64;

	struct FSelection
	{
		TArray<FVertexID> Vertices;
		bool bSection = false;
		MCPSkinSection::FSection Section;
	};

	/** sectionIndex, vertexIds, or neither for every source vertex of the LOD. */
	TSharedPtr<FJsonValue> ResolveSelection(const TSharedPtr<FJsonObject>& Params, const FMCPSkinWeightTarget& Target, FSelection& Out)
	{
		const bool bSection = HasParam(Params, TEXT("sectionIndex"));
		const bool bIds = HasParam(Params, TEXT("vertexIds"));
		if (bSection && bIds) return MCPError(TEXT("Pass sectionIndex or vertexIds, not both"));
		if (bSection)
		{
			int32 SectionIndex = 0;
			if (TSharedPtr<FJsonValue> Error = MCPParseFiniteInteger(Params, TEXT("sectionIndex"), SectionIndex, TEXT("params"))) return Error;
			if (TSharedPtr<FJsonValue> Error = MCPSkinSection::ResolveSection(
				Target.Mesh, Target.LodIndex, *Target.Description, SectionIndex, TEXT("sectionIndex"), Out.Section))
			{
				return Error;
			}
			Out.bSection = true;
			Out.Vertices = Out.Section.Vertices;
			return nullptr;
		}
		if (bIds)
		{
			const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
			TryGetArrayParam(Params, TEXT("vertexIds"), Values);
			return MCPSkinSection::ParseVertexIds(Values, *Target.Description, TEXT("vertexIds"), Out.Vertices);
		}
		for (const FVertexID Vertex : Target.Description->Vertices().GetElementIDs()) Out.Vertices.Add(Vertex);
		return nullptr;
	}

	struct FGroup
	{
		FString Name;
		TArray<bool> Mask;
	};

	TSharedPtr<FJsonValue> ParseGroups(const TSharedPtr<FJsonObject>& Params, const FReferenceSkeleton& Ref, TArray<FGroup>& Out)
	{
		if (!HasParam(Params, TEXT("boneGroups"))) return nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!TryGetArrayParam(Params, TEXT("boneGroups"), Values) || !Values || Values->IsEmpty())
		{
			return MCPError(TEXT("boneGroups must be a non-empty array of {name, bones, includeChildBones?}"));
		}
		if (Values->Num() > MaxBoneGroups)
		{
			return MCPError(FString::Printf(TEXT("boneGroups has %d entries; at most %d"), Values->Num(), MaxBoneGroups));
		}
		TSet<FString> Names;
		for (int32 Index = 0; Index < Values->Num(); ++Index)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!(*Values)[Index].IsValid() || !(*Values)[Index]->TryGetObject(Object) || !Object)
			{
				return MCPError(FString::Printf(TEXT("boneGroups[%d] must be an object"), Index));
			}
			FGroup& Group = Out.AddDefaulted_GetRef();
			if (!(*Object)->TryGetStringField(TEXT("name"), Group.Name) || Group.Name.IsEmpty())
			{
				return MCPError(FString::Printf(TEXT("boneGroups[%d].name is required"), Index));
			}
			bool bRepeated = false;
			Names.Add(Group.Name, &bRepeated);
			if (bRepeated) return MCPError(FString::Printf(TEXT("boneGroups names '%s' twice"), *Group.Name));
			const TArray<TSharedPtr<FJsonValue>>* Bones = nullptr;
			(*Object)->TryGetArrayField(TEXT("bones"), Bones);
			bool bChildren = false;
			(*Object)->TryGetBoolField(TEXT("includeChildBones"), bChildren);
			if (TSharedPtr<FJsonValue> Error = MCPSkinSection::ParseBoneMask(
				Bones, Ref, bChildren, FString::Printf(TEXT("boneGroups[%d].bones"), Index), Group.Mask))
			{
				return Error;
			}
		}
		return nullptr;
	}

	/** Summed and mean weight per bone and per group over Vertices, from the source weights. */
	TSharedPtr<FJsonObject> Report(const FMCPSkinWeightTarget& Target, const TArray<FVertexID>& Vertices, const TArray<FGroup>& Groups)
	{
		const FReferenceSkeleton& Ref = Target.Mesh->GetRefSkeleton();
		const int32 BoneCount = Ref.GetNum();
		TArray<double> Sum;
		Sum.Init(0.0, BoneCount);
		TArray<int32> Touching;
		Touching.Init(0, BoneCount);
		TArray<double> GroupSum;
		GroupSum.Init(0.0, Groups.Num());
		TArray<int32> GroupTouching;
		GroupTouching.Init(0, Groups.Num());
		TArray<bool> GroupHit;
		double Total = 0.0;
		int32 Unweighted = 0;

		const FSkeletalMeshConstAttributes Attributes(*Target.Description);
		const FSkinWeightsVertexAttributesConstRef Weights = Attributes.GetVertexSkinWeights(Target.ProfileName);
		for (const FVertexID Vertex : Vertices)
		{
			const FVertexBoneWeightsConst Influences = Weights.Get(Vertex);
			GroupHit.Init(false, Groups.Num());
			double VertexTotal = 0.0;
			for (int32 Influence = 0; Influence < Influences.Num(); ++Influence)
			{
				const int32 Bone = static_cast<int32>(Influences[Influence].GetBoneIndex());
				const double Weight = Influences[Influence].GetWeight();
				if (!Ref.IsValidIndex(Bone) || Weight <= 0.0) continue;
				Sum[Bone] += Weight;
				++Touching[Bone];
				VertexTotal += Weight;
				for (int32 Group = 0; Group < Groups.Num(); ++Group)
				{
					if (Groups[Group].Mask.IsValidIndex(Bone) && Groups[Group].Mask[Bone])
					{
						GroupSum[Group] += Weight;
						GroupHit[Group] = true;
					}
				}
			}
			Total += VertexTotal;
			if (VertexTotal <= 0.0) ++Unweighted;
			for (int32 Group = 0; Group < Groups.Num(); ++Group)
			{
				if (GroupHit[Group]) ++GroupTouching[Group];
			}
		}

		TArray<int32> Order;
		for (int32 Bone = 0; Bone < BoneCount; ++Bone)
		{
			if (Touching[Bone] > 0) Order.Add(Bone);
		}
		Order.Sort([&Sum](const int32 A, const int32 B) { return Sum[A] != Sum[B] ? Sum[A] > Sum[B] : A < B; });
		const double VertexCount = FMath::Max(1, Vertices.Num());
		TArray<TSharedPtr<FJsonValue>> Bones;
		for (const int32 Bone : Order)
		{
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("boneName"), Ref.GetBoneName(Bone).ToString());
			Row->SetNumberField(TEXT("boneIndex"), Bone);
			Row->SetNumberField(TEXT("summedWeight"), Sum[Bone]);
			Row->SetNumberField(TEXT("meanWeight"), Sum[Bone] / VertexCount);
			Row->SetNumberField(TEXT("share"), Total > 0.0 ? Sum[Bone] / Total : 0.0);
			Row->SetNumberField(TEXT("vertexCount"), Touching[Bone]);
			Bones.Add(MakeShared<FJsonValueObject>(Row));
		}
		TArray<TSharedPtr<FJsonValue>> GroupRows;
		for (int32 Group = 0; Group < Groups.Num(); ++Group)
		{
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("name"), Groups[Group].Name);
			Row->SetArrayField(TEXT("bones"), MCPSkinSection::MaskNames(Groups[Group].Mask, Ref));
			Row->SetNumberField(TEXT("summedWeight"), GroupSum[Group]);
			Row->SetNumberField(TEXT("meanWeight"), GroupSum[Group] / VertexCount);
			Row->SetNumberField(TEXT("share"), Total > 0.0 ? GroupSum[Group] / Total : 0.0);
			Row->SetNumberField(TEXT("vertexCount"), GroupTouching[Group]);
			GroupRows.Add(MakeShared<FJsonValueObject>(Row));
		}

		TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
		Out->SetNumberField(TEXT("vertexCount"), Vertices.Num());
		Out->SetNumberField(TEXT("unweightedVertexCount"), Unweighted);
		Out->SetNumberField(TEXT("totalWeight"), Total);
		Out->SetArrayField(TEXT("bones"), Bones);
		if (Groups.Num() > 0) Out->SetArrayField(TEXT("groups"), GroupRows);
		return Out;
	}

	/**
	 * Group shares over the render vertices the build made for a section, from the
	 * editor's imported model. It shows what the drawn mesh carries after a
	 * rebuild, beside the source totals the report is computed from.
	 */
	TSharedPtr<FJsonObject> RenderReport(USkeletalMesh* Mesh, int32 LodIndex, int32 SectionIndex, const TArray<FGroup>& Groups)
	{
		TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
		const FSkeletalMeshModel* Model = Mesh->GetImportedModel();
		if (!Model || !Model->LODModels.IsValidIndex(LodIndex) || !Model->LODModels[LodIndex].Sections.IsValidIndex(SectionIndex))
		{
			Out->SetStringField(TEXT("note"), TEXT("The LOD has no built render section to read"));
			return Out;
		}
		const FSkelMeshSection& Section = Model->LODModels[LodIndex].Sections[SectionIndex];
		TArray<double> GroupShare;
		GroupShare.Init(0.0, Groups.Num());
		TArray<int32> GroupTouching;
		GroupTouching.Init(0, Groups.Num());
		for (const FSoftSkinVertex& Vertex : Section.SoftVertices)
		{
			double VertexTotal = 0.0;
			TArray<double, TInlineAllocator<16>> OnGroup;
			OnGroup.Init(0.0, Groups.Num());
			for (int32 Influence = 0; Influence < MAX_TOTAL_INFLUENCES; ++Influence)
			{
				const double Weight = Vertex.InfluenceWeights[Influence];
				if (Weight <= 0.0) continue;
				VertexTotal += Weight;
				const int32 Local = Vertex.InfluenceBones[Influence];
				if (!Section.BoneMap.IsValidIndex(Local)) continue;
				const int32 Bone = Section.BoneMap[Local];
				for (int32 Group = 0; Group < Groups.Num(); ++Group)
				{
					if (Groups[Group].Mask.IsValidIndex(Bone) && Groups[Group].Mask[Bone]) OnGroup[Group] += Weight;
				}
			}
			if (VertexTotal <= 0.0) continue;
			for (int32 Group = 0; Group < Groups.Num(); ++Group)
			{
				GroupShare[Group] += OnGroup[Group] / VertexTotal;
				if (OnGroup[Group] > 0.0) ++GroupTouching[Group];
			}
		}
		const double Count = FMath::Max(1, Section.SoftVertices.Num());
		TArray<TSharedPtr<FJsonValue>> Rows;
		for (int32 Group = 0; Group < Groups.Num(); ++Group)
		{
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("name"), Groups[Group].Name);
			Row->SetNumberField(TEXT("share"), GroupShare[Group] / Count);
			Row->SetNumberField(TEXT("vertexCount"), GroupTouching[Group]);
			Rows.Add(MakeShared<FJsonValueObject>(Row));
		}
		Out->SetNumberField(TEXT("renderVertexCount"), Section.SoftVertices.Num());
		if (Groups.Num() > 0) Out->SetArrayField(TEXT("groups"), Rows);
		return Out;
	}

	TSharedPtr<FJsonObject> SelectionJson(const FSelection& Selection)
	{
		TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
		Out->SetStringField(TEXT("kind"), Selection.bSection ? TEXT("section") : TEXT("vertices"));
		if (Selection.bSection)
		{
			Out->SetNumberField(TEXT("sectionIndex"), Selection.Section.SectionIndex);
			Out->SetNumberField(TEXT("materialIndex"), Selection.Section.MaterialIndex);
			Out->SetStringField(TEXT("materialSlotName"), Selection.Section.MaterialSlotName);
		}
		Out->SetNumberField(TEXT("vertexCount"), Selection.Vertices.Num());
		return Out;
	}

	/** The exact source weights of one vertex as snapshot pairs. */
	void SnapshotWeights(const UE::AnimationCore::FBoneWeights& Weights, const FReferenceSkeleton& Ref, TArray<TPair<FName, uint16>>& Out)
	{
		for (int32 Influence = 0; Influence < Weights.Num(); ++Influence)
		{
			const int32 Bone = static_cast<int32>(Weights[Influence].GetBoneIndex());
			Out.Add(TPair<FName, uint16>(Ref.GetBoneName(Bone), Weights[Influence].GetRawWeight()));
		}
	}
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::ReadWeightReport(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("sectionIndex"), TEXT("vertexIds"), TEXT("boneGroups"), TEXT("lodIndex"), TEXT("profileName"), TEXT("box"), TEXT("jointBands") });
	using namespace MCPSkinWeightShare;
	bool bByBox = false;
	FBox Box(ForceInit);
	if (TSharedPtr<FJsonValue> Error = MCPVertexRead::ParseBox(Params, bByBox, Box)) return Error;
	FMCPSkinWeightTarget Target;
	if (TSharedPtr<FJsonValue> Error = MCPResolveSkinWeightTarget(Params, Target)) return Error;
	FSelection Selection;
	if (TSharedPtr<FJsonValue> Error = ResolveSelection(Params, Target, Selection)) return Error;
	TArray<FGroup> Groups;
	if (TSharedPtr<FJsonValue> Error = ParseGroups(Params, Target.Mesh->GetRefSkeleton(), Groups)) return Error;
	const TVertexAttributesConstRef<FVector3f> BoxPositions = Target.Description->GetVertexPositions();
	if (bByBox)
	{
		// A spatial region (#2210): keep the selected vertices whose bind-pose
		// position falls inside the box, in the mesh's component space.
		Selection.Vertices.RemoveAll([&](const FVertexID V) { return !Box.IsInsideOrOn(FVector(BoxPositions[V])); });
	}
	TSharedPtr<FJsonObject> BandsJson;
	if (HasParam(Params, TEXT("jointBands")))
	{
		// How sharply weight hands over across a joint (#2210): the share on the
		// joint's bone (and below it) in bands of signed distance along the
		// limb, measured from the joint toward its child.
		const TSharedPtr<FJsonObject>* BandObj = nullptr;
		if (!TryGetObjectParam(Params, TEXT("jointBands"), BandObj) || !BandObj) return MCPError(TEXT("jointBands must be {joint, from?, to?, step?, radius?}"));
		FString JointName;
		(*BandObj)->TryGetStringField(TEXT("joint"), JointName);
		const FReferenceSkeleton& Ref = Target.Mesh->GetRefSkeleton();
		const int32 Joint = Ref.FindRawBoneIndex(FName(*JointName));
		if (Joint == INDEX_NONE) return MCPError(FString::Printf(TEXT("jointBands.joint '%s' is not a bone of this mesh"), *JointName));
		double From = -12.0, To = 12.0, Step = 2.0, Radius = 0.0;
		(*BandObj)->TryGetNumberField(TEXT("from"), From);
		(*BandObj)->TryGetNumberField(TEXT("to"), To);
		(*BandObj)->TryGetNumberField(TEXT("step"), Step);
		(*BandObj)->TryGetNumberField(TEXT("radius"), Radius);
		if (Step <= 0.0 || To <= From || (To - From) / Step > 200) return MCPError(TEXT("jointBands needs from < to and at most 200 bands of step > 0"));
		const TArray<FTransform> Bind = MCPSkinSection::BindPose(Ref);
		const TArray<FMeshBoneInfo>& Info = Ref.GetRawRefBoneInfo();
		int32 Child = INDEX_NONE;
		for (int32 b = 0; b < Info.Num(); ++b) { if (Info[b].ParentIndex == Joint) { Child = b; break; } }
		const FVector JointPos = Bind[Joint].GetLocation();
		FVector Axis = Child != INDEX_NONE ? Bind[Child].GetLocation() - JointPos : (Info[Joint].ParentIndex != INDEX_NONE ? JointPos - Bind[Info[Joint].ParentIndex].GetLocation() : FVector::UpVector);
		Axis = Axis.GetSafeNormal();
		TArray<bool> Below;
		Below.Init(false, Info.Num());
		Below[Joint] = true;
		for (int32 b = Joint + 1; b < Info.Num(); ++b) { if (Info[b].ParentIndex != INDEX_NONE && Below[Info[b].ParentIndex]) Below[b] = true; }
		const FSkeletalMeshConstAttributes Attributes(*Target.Description);
		const FSkinWeightsVertexAttributesConstRef Weights = Attributes.GetVertexSkinWeights(Target.ProfileName);
		const int32 BandCount = FMath::CeilToInt((To - From) / Step);
		TArray<double> JointSum, Total;
		TArray<int32> Counts;
		TArray<TMap<int32, double>> Others;
		JointSum.Init(0.0, BandCount); Total.Init(0.0, BandCount); Counts.Init(0, BandCount); Others.SetNum(BandCount);
		for (const FVertexID V : Selection.Vertices)
		{
			const FVector Offset = FVector(BoxPositions[V]) - JointPos;
			const double Along = FVector::DotProduct(Offset, Axis);
			if (Along < From || Along >= To) continue;
			if (Radius > 0.0 && (Offset - Axis * Along).Size() > Radius) continue;
			const int32 Band = FMath::Clamp(FMath::FloorToInt((Along - From) / Step), 0, BandCount - 1);
			++Counts[Band];
			const FVertexBoneWeightsConst Influences = Weights.Get(V);
			for (int32 i = 0; i < Influences.Num(); ++i)
			{
				const int32 Bone = static_cast<int32>(Influences[i].GetBoneIndex());
				const double W = Influences[i].GetWeight();
				if (!Info.IsValidIndex(Bone) || W <= 0.0) continue;
				Total[Band] += W;
				if (Below[Bone]) JointSum[Band] += W;
				if (Bone != Joint && Bone != Info[Joint].ParentIndex) Others[Band].FindOrAdd(Bone) += W;
			}
		}
		TArray<TSharedPtr<FJsonValue>> Rows;
		for (int32 Band = 0; Band < BandCount; ++Band)
		{
			TSharedPtr<FJsonObject> R = MakeShared<FJsonObject>();
			R->SetNumberField(TEXT("from"), From + Band * Step);
			R->SetNumberField(TEXT("to"), FMath::Min(To, From + (Band + 1) * Step));
			R->SetNumberField(TEXT("vertices"), Counts[Band]);
			R->SetNumberField(TEXT("jointShare"), Total[Band] > 0.0 ? JointSum[Band] / Total[Band] : 0.0);
			TArray<TPair<int32, double>> Sorted;
			for (const TPair<int32, double>& P : Others[Band]) Sorted.Add(P);
			Sorted.Sort([](const TPair<int32, double>& A, const TPair<int32, double>& B) { return A.Value > B.Value; });
			TArray<TSharedPtr<FJsonValue>> OtherRows;
			for (int32 i = 0; i < FMath::Min(3, Sorted.Num()); ++i)
			{
				TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
				O->SetStringField(TEXT("bone"), Info[Sorted[i].Key].Name.ToString());
				O->SetNumberField(TEXT("share"), Total[Band] > 0.0 ? Sorted[i].Value / Total[Band] : 0.0);
				OtherRows.Add(MakeShared<FJsonValueObject>(O));
			}
			R->SetArrayField(TEXT("otherBones"), OtherRows);
			Rows.Add(MakeShared<FJsonValueObject>(R));
		}
		BandsJson = MakeShared<FJsonObject>();
		BandsJson->SetStringField(TEXT("joint"), JointName);
		BandsJson->SetStringField(TEXT("towardBone"), Child != INDEX_NONE ? Info[Child].Name.ToString() : TEXT(""));
		BandsJson->SetObjectField(TEXT("jointPosition"), MCPVec3ToJsonObject(JointPos));
		BandsJson->SetStringField(TEXT("meaning"), TEXT("from/to are cm along the limb from the joint (negative toward the parent); jointShare is the weight on the joint's bone and every bone below it; otherBones excludes the joint and its parent"));
		BandsJson->SetArrayField(TEXT("bands"), Rows);
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), Target.Mesh->GetPathName());
	Result->SetNumberField(TEXT("lodIndex"), Target.LodIndex);
	Result->SetStringField(TEXT("profileName"), Target.DisplayProfileName);
	Result->SetObjectField(TEXT("selection"), SelectionJson(Selection));
	const TSharedPtr<FJsonObject> Report = MCPSkinWeightShare::Report(Target, Selection.Vertices, Groups);
	for (const auto& Field : Report->Values) Result->SetField(FString(*Field.Key), Field.Value);
	if (BandsJson.IsValid()) Result->SetObjectField(TEXT("jointBands"), BandsJson);
	if (bByBox) Result->SetNumberField(TEXT("verticesInBox"), Selection.Vertices.Num());
	if (Selection.bSection && Target.ProfileName.IsNone())
	{
		Result->SetObjectField(TEXT("render"), RenderReport(Target.Mesh, Target.LodIndex, Selection.Section.SectionIndex, Groups));
	}
	Result->SetStringField(TEXT("shareMeaning"),
		TEXT("share is a bone's summed weight over the selection's total weight; every vertex's weights sum to 1, so a share of 0.25 means a quarter of the selection rides on that bone"));
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::RestrictInfluences(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	MCPReadParamsAhead(Params, {
		TEXT("assetPath"), TEXT("sectionIndex"), TEXT("vertexIds"), TEXT("allowedBones"), TEXT("includeChildBones"),
		TEXT("removedWeight"), TEXT("boneGroups"), TEXT("lodIndex"), TEXT("profileName"), TEXT("dryRun"), TEXT("save") });
	using namespace MCPSkinWeightShare;
	if (!HasParam(Params, TEXT("sectionIndex")) && !HasParam(Params, TEXT("vertexIds")))
	{
		return MCPError(TEXT("Pass sectionIndex or vertexIds: the vertices whose influences to restrict"));
	}
	FMCPSkinWeightTarget Target;
	if (TSharedPtr<FJsonValue> Error = MCPResolveSkinWeightTarget(Params, Target)) return Error;
	FSelection Selection;
	if (TSharedPtr<FJsonValue> Error = ResolveSelection(Params, Target, Selection)) return Error;
	const FReferenceSkeleton& Ref = Target.Mesh->GetRefSkeleton();

	const TArray<TSharedPtr<FJsonValue>>* AllowedValues = nullptr;
	TryGetArrayParam(Params, TEXT("allowedBones"), AllowedValues);
	const bool bChildren = OptionalBool(Params, TEXT("includeChildBones"), false);
	TArray<bool> Allowed;
	if (TSharedPtr<FJsonValue> Error = MCPSkinSection::ParseBoneMask(AllowedValues, Ref, bChildren, TEXT("allowedBones"), Allowed)) return Error;
	const FString Mode = OptionalString(Params, TEXT("removedWeight"), TEXT("nearestAncestor"));
	bool bProportional = false;
	if (Mode.Equals(TEXT("proportional"), ESearchCase::IgnoreCase)) bProportional = true;
	else if (!Mode.Equals(TEXT("nearestAncestor"), ESearchCase::IgnoreCase))
	{
		return MCPError(FString::Printf(TEXT("removedWeight is '%s'; use nearestAncestor or proportional"), *Mode));
	}
	TArray<FGroup> Groups;
	if (TSharedPtr<FJsonValue> Error = ParseGroups(Params, Ref, Groups)) return Error;
	const bool bDryRun = OptionalBool(Params, TEXT("dryRun"), false);
	const bool bSave = OptionalBool(Params, TEXT("save"), true);

	// The closest allowed bone up the hierarchy from every bone.
	const int32 RawCount = Ref.GetRawBoneNum();
	const TArray<FMeshBoneInfo>& Info = Ref.GetRawRefBoneInfo();
	TArray<int32> AllowedAncestor;
	AllowedAncestor.Init(INDEX_NONE, RawCount);
	TArray<int32> AllowedList;
	for (int32 Bone = 0; Bone < RawCount; ++Bone)
	{
		if (Allowed[Bone]) AllowedList.Add(Bone);
		int32 Parent = Info[Bone].ParentIndex;
		while (Parent != INDEX_NONE && !Allowed[Parent]) Parent = Info[Parent].ParentIndex;
		AllowedAncestor[Bone] = Parent;
	}
	const TArray<FTransform> Bind = MCPSkinSection::BindPose(Ref);
	const FSkeletalMeshConstAttributes ConstAttributes(*Target.Description);
	const FSkinWeightsVertexAttributesConstRef SourceWeights = ConstAttributes.GetVertexSkinWeights(Target.ProfileName);
	const TVertexAttributesConstRef<FVector3f> Positions = Target.Description->GetVertexPositions();

	struct FPlan
	{
		FVertexID Vertex;
		UE::AnimationCore::FBoneWeights Before;
		UE::AnimationCore::FBoneWeights Desired;
	};
	TArray<FPlan> Plans;
	int32 Fallback = 0;
	int32 ByDistance = 0;
	for (const FVertexID Vertex : Selection.Vertices)
	{
		UE::AnimationCore::FBoneWeights Before;
		if (TSharedPtr<FJsonValue> Error = MCPReadExactSkinWeights(
			SourceWeights.Get(Vertex), Ref, FString::Printf(TEXT("vertex %d"), Vertex.GetValue()), Before))
		{
			return Error;
		}
		TArray<TPair<int32, float>, TInlineAllocator<16>> Kept;
		auto AddTo = [&Kept](const int32 Bone, const float Weight)
		{
			for (TPair<int32, float>& Entry : Kept)
			{
				if (Entry.Key == Bone) { Entry.Value += Weight; return; }
			}
			Kept.Add(TPair<int32, float>(Bone, Weight));
		};
		float KeptWeight = 0.0f;
		float RemovedWeight = 0.0f;
		for (int32 Influence = 0; Influence < Before.Num(); ++Influence)
		{
			const int32 Bone = static_cast<int32>(Before[Influence].GetBoneIndex());
			const float Weight = Before[Influence].GetWeight();
			if (Bone < RawCount && Allowed[Bone]) { AddTo(Bone, Weight); KeptWeight += Weight; }
			else RemovedWeight += Weight;
		}
		if (RemovedWeight <= 0.0f) continue;

		const bool bUseAncestor = !bProportional || KeptWeight <= 0.0f;
		if (bProportional && KeptWeight <= 0.0f) ++Fallback;
		if (!bUseAncestor)
		{
			const float Scale = (KeptWeight + RemovedWeight) / KeptWeight;
			for (TPair<int32, float>& Entry : Kept) Entry.Value *= Scale;
		}
		else
		{
			bool bUsedDistance = false;
			for (int32 Influence = 0; Influence < Before.Num(); ++Influence)
			{
				const int32 Bone = static_cast<int32>(Before[Influence].GetBoneIndex());
				if (Bone < RawCount && Allowed[Bone]) continue;
				int32 TargetBone = Bone < RawCount ? AllowedAncestor[Bone] : INDEX_NONE;
				if (TargetBone == INDEX_NONE)
				{
					// No allowed bone above it: the allowed bone nearest the vertex in the bind pose.
					const FVector Position(Positions[Vertex]);
					double Best = TNumericLimits<double>::Max();
					for (const int32 Candidate : AllowedList)
					{
						const double Distance = FVector::DistSquared(Bind[Candidate].GetLocation(), Position);
						if (Distance < Best) { Best = Distance; TargetBone = Candidate; }
					}
					bUsedDistance = true;
				}
				AddTo(TargetBone, Before[Influence].GetWeight());
			}
			if (bUsedDistance) ++ByDistance;
		}

		TArray<UE::AnimationCore::FBoneWeight> Requested;
		for (const TPair<int32, float>& Entry : Kept)
		{
			if (Entry.Value > 0.0f) Requested.Emplace(static_cast<FBoneIndexType>(Entry.Key), Entry.Value);
		}
		UE::AnimationCore::FBoneWeightsSettings Settings;
		Settings.SetMaxWeightCount(Target.MaxInfluences);
		FPlan& Plan = Plans.AddDefaulted_GetRef();
		Plan.Vertex = Vertex;
		Plan.Before = Before;
		Plan.Desired = UE::AnimationCore::FBoneWeights::Create(Requested, Settings);
		if (Plan.Desired.Num() == 0 || Plan.Desired == Plan.Before) Plans.Pop();
	}

	const TSharedPtr<FJsonObject> BeforeReport = Report(Target, Selection.Vertices, Groups);
	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), Target.Mesh->GetPathName());
	Result->SetNumberField(TEXT("lodIndex"), Target.LodIndex);
	Result->SetStringField(TEXT("profileName"), Target.DisplayProfileName);
	Result->SetObjectField(TEXT("selection"), SelectionJson(Selection));
	Result->SetArrayField(TEXT("allowedBones"), MCPSkinSection::MaskNames(Allowed, Ref));
	Result->SetStringField(TEXT("removedWeight"), bProportional ? TEXT("proportional") : TEXT("nearestAncestor"));
	Result->SetNumberField(TEXT("proportionalFallbackVertices"), Fallback);
	Result->SetNumberField(TEXT("nearestByDistanceVertices"), ByDistance);
	Result->SetObjectField(TEXT("before"), BeforeReport);

	if (bDryRun || Plans.IsEmpty())
	{
		Result->SetBoolField(TEXT("dryRun"), bDryRun);
		Result->SetNumberField(bDryRun ? TEXT("wouldChangeVertices") : TEXT("changedVertices"), Plans.Num());
		Result->SetNumberField(TEXT("unchangedVertices"), Selection.Vertices.Num() - Plans.Num());
		Result->SetBoolField(TEXT("updated"), false);
		Result->SetBoolField(TEXT("unchanged"), true);
		Result->SetBoolField(TEXT("saved"), false);
		if (!bDryRun) Result->SetObjectField(TEXT("after"), BeforeReport);
		MCPSetNoRollback(Result, bDryRun
			? TEXT("dryRun changed nothing.")
			: TEXT("Every selected vertex was already weighted to allowed bones only, so nothing was written."));
		return MCPResult(Result);
	}

	if (TSharedPtr<FJsonValue> Blocked = MCPAssetWriteBlockedError(Target.Mesh, Target.Mesh->GetPathName(), TEXT("restrict skeletal mesh influences")))
	{
		return Blocked;
	}

	// What is about to be overwritten goes to disk first, so the rollback exists before the write.
	MCPSkinSection::FSnapshot Snapshot;
	Snapshot.AssetPath = Target.Mesh->GetPathName();
	Snapshot.LodIndex = Target.LodIndex;
	Snapshot.ProfileName = Target.DisplayProfileName;
	Snapshot.CreatedBy = TEXT("restrict_skeletal_mesh_influences");
	for (const FPlan& Plan : Plans)
	{
		MCPSkinSection::FSnapshotVertex& Row = Snapshot.Vertices.AddDefaulted_GetRef();
		Row.Id = Plan.Vertex.GetValue();
		SnapshotWeights(Plan.Before, Ref, Row.Weights);
	}
	FString SnapshotPath;
	FString SnapshotError;
	if (!MCPSkinSection::WriteSnapshot(Snapshot, SnapshotPath, SnapshotError))
	{
		return MCPError(FString::Printf(TEXT("The rollback snapshot could not be written, so nothing was changed: %s"), *SnapshotError));
	}

	{
		FScopedTransaction Transaction(NSLOCTEXT("UEMCP", "RestrictInfluences", "Restrict Skeletal Mesh Influences"));
		Target.Mesh->Modify();
		Target.Mesh->ModifyMeshDescription(Target.LodIndex);
		FSkeletalMeshAttributes Attributes(*Target.Description);
		FSkinWeightsVertexAttributesRef Writable = Attributes.GetVertexSkinWeights(Target.ProfileName);
		for (const FPlan& Plan : Plans) Writable.Set(Plan.Vertex, Plan.Desired);
		if (!MCPSkinSection::CommitAndBuild(Target.Mesh, Target.LodIndex, !Target.ProfileName.IsNone()))
		{
			for (const FPlan& Plan : Plans) Writable.Set(Plan.Vertex, Plan.Before);
			MCPSkinSection::CommitAndBuild(Target.Mesh, Target.LodIndex, !Target.ProfileName.IsNone());
			return MCPError(FString::Printf(TEXT("Failed to commit the weights to LOD %d of '%s'; the previous weights were put back in memory"),
				Target.LodIndex, *Target.Mesh->GetPathName()));
		}
	}

	// Read the stored weights back: no selected vertex may keep a bone outside the allowed set.
	int32 Disallowed = 0;
	{
		const FSkeletalMeshConstAttributes After(*Target.Description);
		const FSkinWeightsVertexAttributesConstRef Stored = After.GetVertexSkinWeights(Target.ProfileName);
		for (const FVertexID Vertex : Selection.Vertices)
		{
			const FVertexBoneWeightsConst Influences = Stored.Get(Vertex);
			for (int32 Influence = 0; Influence < Influences.Num(); ++Influence)
			{
				const int32 Bone = static_cast<int32>(Influences[Influence].GetBoneIndex());
				if (Influences[Influence].GetRawWeight() > 0 && (Bone >= RawCount || !Allowed[Bone])) ++Disallowed;
			}
		}
	}

	Result->SetBoolField(TEXT("dryRun"), false);
	MCPSetUpdated(Result);
	Result->SetNumberField(TEXT("changedVertices"), Plans.Num());
	Result->SetNumberField(TEXT("unchangedVertices"), Selection.Vertices.Num() - Plans.Num());
	Result->SetNumberField(TEXT("disallowedInfluencesAfter"), Disallowed);
	Result->SetObjectField(TEXT("after"), Report(Target, Selection.Vertices, Groups));
	if (Selection.bSection && Target.ProfileName.IsNone())
	{
		Result->SetObjectField(TEXT("render"), RenderReport(Target.Mesh, Target.LodIndex, Selection.Section.SectionIndex, Groups));
	}
	Result->SetStringField(TEXT("snapshotPath"), SnapshotPath);
	auto Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("snapshotPath"), SnapshotPath);
	Payload->SetBoolField(TEXT("save"), bSave);
	MCPSetRollback(Result, TEXT("restore_skeletal_mesh_snapshot"), Payload);
	if (Disallowed > 0)
	{
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), FString::Printf(
			TEXT("%d influences on bones outside allowedBones read back after the write; the rollback restores the previous weights"), Disallowed));
	}
	if (bSave)
	{
		FString SaveError;
		if (!SaveAssetPackageChecked(Target.Mesh, SaveError))
		{
			Result->SetBoolField(TEXT("saved"), false);
			Result->SetStringField(TEXT("saveError"), SaveError);
			Result->SetStringField(TEXT("warning"), TEXT("The weights changed in memory but the package did not save; it stays dirty."));
			return MCPResult(Result);
		}
	}
	Result->SetBoolField(TEXT("saved"), bSave);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FSkeletalMeshHandlers::RestoreSnapshot(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	MCPReadParamsAhead(Params, { TEXT("snapshotPath"), TEXT("save") });
	FString RequestedPath;
	if (auto Error = RequireString(Params, TEXT("snapshotPath"), RequestedPath)) return Error;
	const bool bSave = OptionalBool(Params, TEXT("save"), true);

	MCPSkinSection::FSnapshot Snapshot;
	FString ResolvedPath;
	if (TSharedPtr<FJsonValue> Error = MCPSkinSection::ReadSnapshot(RequestedPath, Snapshot, ResolvedPath)) return Error;

	// The snapshot names its own mesh, LOD and profile.
	TSharedPtr<FJsonObject> TargetParams = MakeShared<FJsonObject>();
	TargetParams->SetStringField(TEXT("assetPath"), Snapshot.AssetPath);
	TargetParams->SetNumberField(TEXT("lodIndex"), Snapshot.LodIndex);
	if (!Snapshot.ProfileName.IsEmpty() && !Snapshot.ProfileName.Equals(TEXT("default"), ESearchCase::IgnoreCase))
	{
		TargetParams->SetStringField(TEXT("profileName"), Snapshot.ProfileName);
	}
	FMCPSkinWeightTarget Target;
	if (TSharedPtr<FJsonValue> Error = MCPResolveSkinWeightTarget(TargetParams, Target)) return Error;
	const FReferenceSkeleton& Ref = Target.Mesh->GetRefSkeleton();
	const FSkeletalMeshConstAttributes ConstAttributes(*Target.Description);
	const FSkinWeightsVertexAttributesConstRef CurrentWeights = ConstAttributes.GetVertexSkinWeights(Target.ProfileName);
	const TVertexAttributesConstRef<FVector3f> CurrentPositions = Target.Description->GetVertexPositions();

	// Validate every row and capture what it will overwrite before anything changes.
	struct FRestore
	{
		FVertexID Vertex;
		bool bPosition = false;
		FVector3f Position = FVector3f::ZeroVector;
		bool bWeights = false;
		UE::AnimationCore::FBoneWeights Weights;
	};
	TArray<FRestore> Restores;
	MCPSkinSection::FSnapshot Inverse;
	Inverse.AssetPath = Snapshot.AssetPath;
	Inverse.LodIndex = Snapshot.LodIndex;
	Inverse.ProfileName = Target.DisplayProfileName;
	Inverse.CreatedBy = TEXT("restore_skeletal_mesh_snapshot");
	for (const MCPSkinSection::FSnapshotVertex& Row : Snapshot.Vertices)
	{
		const FVertexID Vertex(Row.Id);
		if (!Target.Description->IsVertexValid(Vertex))
		{
			return MCPError(FString::Printf(TEXT("The snapshot names vertex %d, which LOD %d of '%s' no longer has; nothing was changed"),
				Row.Id, Target.LodIndex, *Target.Mesh->GetPathName()));
		}
		FRestore& Restore = Restores.AddDefaulted_GetRef();
		Restore.Vertex = Vertex;
		MCPSkinSection::FSnapshotVertex& Undo = Inverse.Vertices.AddDefaulted_GetRef();
		Undo.Id = Row.Id;
		if (Row.bHasPosition)
		{
			Restore.bPosition = true;
			Restore.Position = Row.Position;
			Undo.bHasPosition = true;
			Undo.Position = CurrentPositions[Vertex];
		}
		if (!Row.Weights.IsEmpty())
		{
			TArray<UE::AnimationCore::FBoneWeight> Raw;
			int32 RawSum = 0;
			for (const TPair<FName, uint16>& Weight : Row.Weights)
			{
				const int32 Bone = Ref.FindRawBoneIndex(Weight.Key);
				if (Bone == INDEX_NONE)
				{
					return MCPError(FString::Printf(TEXT("The snapshot weights vertex %d to bone '%s', which the mesh no longer has; nothing was changed"),
						Row.Id, *Weight.Key.ToString()));
				}
				RawSum += Weight.Value;
				Raw.Emplace(static_cast<FBoneIndexType>(Bone), Weight.Value);
			}
			if (RawSum != static_cast<int32>(UE::AnimationCore::FBoneWeight::GetMaxRawWeight()))
			{
				return MCPError(FString::Printf(TEXT("The snapshot's raw weights for vertex %d sum to %d instead of %d; nothing was changed"),
					Row.Id, RawSum, UE::AnimationCore::FBoneWeight::GetMaxRawWeight()));
			}
			UE::AnimationCore::FBoneWeightsSettings Exact;
			Exact.SetNormalizeType(UE::AnimationCore::EBoneWeightNormalizeType::None);
			Exact.SetMaxWeightCount(Raw.Num());
			Restore.bWeights = true;
			Restore.Weights = UE::AnimationCore::FBoneWeights::Create(Raw, Exact);
			UE::AnimationCore::FBoneWeights Current;
			if (TSharedPtr<FJsonValue> Error = MCPReadExactSkinWeights(
				CurrentWeights.Get(Vertex), Ref, FString::Printf(TEXT("vertex %d"), Row.Id), Current))
			{
				return Error;
			}
			MCPSkinWeightShare::SnapshotWeights(Current, Ref, Undo.Weights);
		}
	}
	if (Restores.IsEmpty()) return MCPError(TEXT("The snapshot holds no vertices"));
	if (TSharedPtr<FJsonValue> Blocked = MCPAssetWriteBlockedError(Target.Mesh, Target.Mesh->GetPathName(), TEXT("restore a skeletal mesh snapshot")))
	{
		return Blocked;
	}
	FString InversePath;
	FString InverseError;
	if (!MCPSkinSection::WriteSnapshot(Inverse, InversePath, InverseError))
	{
		return MCPError(FString::Printf(TEXT("The rollback snapshot could not be written, so nothing was changed: %s"), *InverseError));
	}

	int32 PositionCount = 0;
	int32 WeightCount = 0;
	{
		FScopedTransaction Transaction(NSLOCTEXT("UEMCP", "RestoreSkeletalMeshSnapshot", "Restore Skeletal Mesh Snapshot"));
		Target.Mesh->Modify();
		Target.Mesh->ModifyMeshDescription(Target.LodIndex);
		FSkeletalMeshAttributes Attributes(*Target.Description);
		FSkinWeightsVertexAttributesRef Writable = Attributes.GetVertexSkinWeights(Target.ProfileName);
		TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
		for (const FRestore& Restore : Restores)
		{
			if (Restore.bPosition) { Positions[Restore.Vertex] = Restore.Position; ++PositionCount; }
			if (Restore.bWeights) { Writable.Set(Restore.Vertex, Restore.Weights); ++WeightCount; }
		}
		if (!MCPSkinSection::CommitAndBuild(Target.Mesh, Target.LodIndex, !Target.ProfileName.IsNone()))
		{
			return MCPError(FString::Printf(TEXT("Failed to commit LOD %d of '%s'; replay %s with this action to undo the in-memory change"),
				Target.LodIndex, *Target.Mesh->GetPathName(), *InversePath));
		}
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), Target.Mesh->GetPathName());
	Result->SetNumberField(TEXT("lodIndex"), Target.LodIndex);
	Result->SetStringField(TEXT("profileName"), Target.DisplayProfileName);
	Result->SetStringField(TEXT("snapshotPath"), ResolvedPath);
	Result->SetStringField(TEXT("snapshotCreatedBy"), Snapshot.CreatedBy);
	Result->SetNumberField(TEXT("restoredVertices"), Restores.Num());
	Result->SetNumberField(TEXT("positionsRestored"), PositionCount);
	Result->SetNumberField(TEXT("weightsRestored"), WeightCount);
	MCPSetUpdated(Result);
	auto Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("snapshotPath"), InversePath);
	Payload->SetBoolField(TEXT("save"), bSave);
	MCPSetRollback(Result, TEXT("restore_skeletal_mesh_snapshot"), Payload);
	if (bSave)
	{
		FString SaveError;
		if (!SaveAssetPackageChecked(Target.Mesh, SaveError))
		{
			Result->SetBoolField(TEXT("saved"), false);
			Result->SetStringField(TEXT("saveError"), SaveError);
			Result->SetStringField(TEXT("warning"), TEXT("The snapshot was restored in memory but the package did not save; it stays dirty."));
			return MCPResult(Result);
		}
	}
	Result->SetBoolField(TEXT("saved"), bSave);
	return MCPResult(Result);
}
