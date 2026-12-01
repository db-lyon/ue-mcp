#pragma once

// Source-geometry selections over a SkeletalMesh, shared by the garment-fit
// actions in asset (weight report, influence restriction, section
// penetration) and the physics asset fit check in animation (#2175, #2176,
// #2177). A selection is a render section of a source LOD, resolved to the
// polygon groups that build it, or an explicit list of source vertex IDs. Both
// address the source MeshDescription, so an edit made through them is what the
// next build reads and survives every rebuild.

#include "CoreMinimal.h"
#include "HandlerUtils.h"

#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "MeshDescription.h"
#include "ReferenceSkeleton.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#include "SkeletalMeshAttributes.h"

namespace MCPSkinSection
{
	/** Bind-pose component-space transform of every raw bone. Parents precede children. */
	inline TArray<FTransform> BindPose(const FReferenceSkeleton& Ref)
	{
		const TArray<FTransform>& Local = Ref.GetRawRefBonePose();
		const TArray<FMeshBoneInfo>& Info = Ref.GetRawRefBoneInfo();
		TArray<FTransform> Out;
		Out.SetNum(Local.Num());
		for (int32 Bone = 0; Bone < Local.Num(); ++Bone)
		{
			const int32 Parent = Info[Bone].ParentIndex;
			Out[Bone] = Parent == INDEX_NONE ? Local[Bone] : Local[Bone] * Out[Parent];
		}
		return Out;
	}

	/** The source MeshDescription of LodIndex, or an error naming why there is none. */
	inline TSharedPtr<FJsonValue> SourceLod(USkeletalMesh* Mesh, int32 LodIndex, FMeshDescription*& OutDescription)
	{
		OutDescription = nullptr;
		const int32 SourceLods = Mesh->GetNumSourceModels();
		if (LodIndex < 0 || LodIndex >= SourceLods)
		{
			return MCPError(FString::Printf(TEXT("lodIndex %d is out of range: '%s' has %d source LOD(s)"),
				LodIndex, *Mesh->GetPathName(), SourceLods));
		}
		if (!Mesh->HasMeshDescription(LodIndex))
		{
			return MCPError(FString::Printf(
				TEXT("LOD %d of '%s' has no source geometry (it is generated from another LOD); pass the LOD it is reduced from"),
				LodIndex, *Mesh->GetPathName()));
		}
		OutDescription = Mesh->GetMeshDescription(LodIndex);
		if (!OutDescription)
		{
			return MCPError(FString::Printf(TEXT("Failed to load the source geometry of LOD %d of '%s'"), LodIndex, *Mesh->GetPathName()));
		}
		return nullptr;
	}

	/** The render sections the build made for a LOD, from the editor's imported model. */
	inline int32 SectionCount(USkeletalMesh* Mesh, int32 LodIndex)
	{
		const FSkeletalMeshModel* Model = Mesh ? Mesh->GetImportedModel() : nullptr;
		return Model && Model->LODModels.IsValidIndex(LodIndex) ? Model->LODModels[LodIndex].Sections.Num() : 0;
	}

	/** One resolved section: the polygon groups that build it and its material slot. */
	struct FSection
	{
		int32 SectionIndex = INDEX_NONE;
		int32 MaterialIndex = INDEX_NONE;
		FString MaterialSlotName;
		TArray<FPolygonGroupID> Groups;
		/** Sorted, unique source vertices of the groups' triangles. */
		TArray<FVertexID> Vertices;
		/** Every triangle of the groups, as three source vertex IDs. */
		TArray<FIntVector> Triangles;
	};

	/**
	 * The polygon groups of the source LOD that build render section SectionIndex.
	 * A face's material index is its polygon group ID, which the build remaps to the
	 * mesh's material slots by imported slot name on LOD 0 when every group finds a
	 * slot (FLODUtilities::AdjustImportDataFaceMaterialIndex), and the build makes a
	 * section per material index. This mirrors that, so the groups are the ones the
	 * section's triangles came from. Two sections that share a material share groups.
	 */
	inline TSharedPtr<FJsonValue> ResolveSection(
		USkeletalMesh* Mesh,
		int32 LodIndex,
		const FMeshDescription& Description,
		int32 SectionIndex,
		const TCHAR* ParamName,
		FSection& Out)
	{
		Out = FSection();
		Out.SectionIndex = SectionIndex;
		const FSkeletalMeshModel* Model = Mesh->GetImportedModel();
		if (!Model || !Model->LODModels.IsValidIndex(LodIndex))
		{
			return MCPError(FString::Printf(TEXT("LOD %d of '%s' has no built render model to read sections from"), LodIndex, *Mesh->GetPathName()));
		}
		const FSkeletalMeshLODModel& Lod = Model->LODModels[LodIndex];
		if (!Lod.Sections.IsValidIndex(SectionIndex))
		{
			return MCPError(FString::Printf(TEXT("%s %d is out of range: LOD %d of '%s' has %d render section(s)"),
				ParamName, SectionIndex, LodIndex, *Mesh->GetPathName(), Lod.Sections.Num()));
		}
		Out.MaterialIndex = Lod.Sections[SectionIndex].MaterialIndex;
		const TArray<FSkeletalMaterial>& Materials = Mesh->GetMaterials();
		if (Materials.IsValidIndex(Out.MaterialIndex))
		{
			Out.MaterialSlotName = Materials[Out.MaterialIndex].MaterialSlotName.ToString();
		}

		FSkeletalMeshConstAttributes Attributes(Description);
		const TPolygonGroupAttributesConstRef<FName> SlotNames = Attributes.GetPolygonGroupMaterialSlotNames();
		const int32 GroupCount = Description.PolygonGroups().Num();
		TMap<int32, int32> Remap;
		bool bRemap = LodIndex == 0 && SlotNames.IsValid() && !(Materials.Num() <= 1 && GroupCount <= 1);
		if (bRemap)
		{
			for (const FPolygonGroupID Group : Description.PolygonGroups().GetElementIDs())
			{
				int32 Found = INDEX_NONE;
				for (int32 Slot = 0; Slot < Materials.Num(); ++Slot)
				{
					if (Materials[Slot].ImportedMaterialSlotName == SlotNames[Group])
					{
						Found = Slot;
						break;
					}
				}
				if (Found == INDEX_NONE)
				{
					bRemap = false;
					break;
				}
				Remap.Add(Group.GetValue(), Found);
			}
		}
		for (const FPolygonGroupID Group : Description.PolygonGroups().GetElementIDs())
		{
			const int32 Built = bRemap ? Remap.FindRef(Group.GetValue()) : Group.GetValue();
			if (Built == Out.MaterialIndex) Out.Groups.Add(Group);
		}
		if (Out.Groups.IsEmpty())
		{
			return MCPError(FString::Printf(
				TEXT("%s %d (material slot '%s') could not be matched to a polygon group of the source geometry of LOD %d of '%s'; pass vertexIds instead"),
				ParamName, SectionIndex, *Out.MaterialSlotName, LodIndex, *Mesh->GetPathName()));
		}

		TSet<FVertexID> Seen;
		for (const FPolygonGroupID Group : Out.Groups)
		{
			for (const FTriangleID Triangle : Description.GetPolygonGroupTriangles(Group))
			{
				const TArrayView<const FVertexID> Corners = Description.GetTriangleVertices(Triangle);
				if (Corners.Num() != 3) continue;
				Out.Triangles.Add(FIntVector(Corners[0].GetValue(), Corners[1].GetValue(), Corners[2].GetValue()));
				for (const FVertexID Corner : Corners)
				{
					bool bAlready = false;
					Seen.Add(Corner, &bAlready);
					if (!bAlready) Out.Vertices.Add(Corner);
				}
			}
		}
		Out.Vertices.Sort([](const FVertexID A, const FVertexID B) { return A.GetValue() < B.GetValue(); });
		if (Out.Vertices.IsEmpty())
		{
			return MCPError(FString::Printf(TEXT("%s %d has no triangles in the source geometry of LOD %d"), ParamName, SectionIndex, LodIndex));
		}
		return nullptr;
	}

	/** An explicit vertex ID list from Values: integers, valid in Description, no duplicates. Uncapped. */
	inline TSharedPtr<FJsonValue> ParseVertexIds(
		const TArray<TSharedPtr<FJsonValue>>* Values,
		const FMeshDescription& Description,
		const TCHAR* ParamName,
		TArray<FVertexID>& Out)
	{
		Out.Reset();
		if (!Values || Values->IsEmpty())
		{
			return MCPError(FString::Printf(TEXT("%s must be a non-empty array of source vertex IDs"), ParamName));
		}
		TSet<int32> Seen;
		for (int32 Index = 0; Index < Values->Num(); ++Index)
		{
			double Number = 0.0;
			if (!(*Values)[Index].IsValid() || !(*Values)[Index]->TryGetNumber(Number) || !FMath::IsFinite(Number)
				|| !FMath::IsNearlyEqual(Number, FMath::RoundToDouble(Number)) || Number < 0.0 || Number > static_cast<double>(MAX_int32))
			{
				return MCPError(FString::Printf(TEXT("%s[%d] must be a non-negative integer"), ParamName, Index));
			}
			const int32 Id = static_cast<int32>(Number);
			if (!Description.IsVertexValid(FVertexID(Id)))
			{
				return MCPError(FString::Printf(TEXT("%s[%d]=%d is not a source vertex ID of this LOD"), ParamName, Index, Id));
			}
			bool bAlready = false;
			Seen.Add(Id, &bAlready);
			if (bAlready) return MCPError(FString::Printf(TEXT("%s repeats vertex ID %d"), ParamName, Id));
			Out.Add(FVertexID(Id));
		}
		return nullptr;
	}

	/**
	 * A bone mask from a list of names. bIncludeChildren adds every bone below each
	 * named bone. Unknown and repeated names are refused.
	 */
	inline TSharedPtr<FJsonValue> ParseBoneMask(
		const TArray<TSharedPtr<FJsonValue>>* Values,
		const FReferenceSkeleton& Ref,
		bool bIncludeChildren,
		const FString& ParamName,
		TArray<bool>& OutMask)
	{
		const int32 BoneCount = Ref.GetRawBoneNum();
		OutMask.Init(false, BoneCount);
		if (!Values || Values->IsEmpty())
		{
			return MCPError(FString::Printf(TEXT("%s must be a non-empty array of bone names"), *ParamName));
		}
		for (int32 Index = 0; Index < Values->Num(); ++Index)
		{
			FString Name;
			if (!(*Values)[Index].IsValid() || !(*Values)[Index]->TryGetString(Name) || Name.TrimStartAndEnd().IsEmpty())
			{
				return MCPError(FString::Printf(TEXT("%s[%d] must be a bone name"), *ParamName, Index));
			}
			const int32 Bone = Ref.FindRawBoneIndex(FName(*Name.TrimStartAndEnd()));
			if (Bone == INDEX_NONE)
			{
				return MCPError(FString::Printf(TEXT("%s[%d]='%s' is not a bone of this mesh"), *ParamName, Index, *Name));
			}
			if (OutMask[Bone])
			{
				return MCPError(FString::Printf(TEXT("%s names '%s' twice"), *ParamName, *Name));
			}
			OutMask[Bone] = true;
		}
		if (bIncludeChildren)
		{
			const TArray<FMeshBoneInfo>& Info = Ref.GetRawRefBoneInfo();
			for (int32 Bone = 0; Bone < BoneCount; ++Bone)
			{
				const int32 Parent = Info[Bone].ParentIndex;
				if (Parent != INDEX_NONE && OutMask[Parent]) OutMask[Bone] = true;
			}
		}
		return nullptr;
	}

	/** Names of the bones set in Mask, in skeleton order. */
	inline TArray<TSharedPtr<FJsonValue>> MaskNames(const TArray<bool>& Mask, const FReferenceSkeleton& Ref)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		for (int32 Bone = 0; Bone < Mask.Num(); ++Bone)
		{
			if (Mask[Bone]) Out.Add(MakeShared<FJsonValueString>(Ref.GetBoneName(Bone).ToString()));
		}
		return Out;
	}

	/**
	 * Commits an edited source LOD and rebuilds the mesh from it, so render data,
	 * dependent generated LODs and every later rebuild read the edit. The caller
	 * holds the transaction and has called ModifyMeshDescription. False when the
	 * commit failed and nothing was rebuilt.
	 */
	inline bool CommitAndBuild(USkeletalMesh* Mesh, int32 LodIndex, bool bNamedProfile, bool bTopologyChanged = false)
	{
		USkeletalMesh::FCommitMeshDescriptionParams CommitParams;
#if UE_MCP_HAS_5_5_API
		// Added or removed vertices change every per-vertex stream, so a topology
		// edit refreshes them all; a weight or position edit refreshes only what it touched.
		CommitParams.bUpdateMorphTargets = bTopologyChanged;
		// A named profile needs the mesh-level profile data refreshed for the rebuild.
		CommitParams.bUpdateSkinWeightProfiles = bNamedProfile || bTopologyChanged;
		CommitParams.bUpdateVertexAttributes = bTopologyChanged;
		CommitParams.bUpdateVertexColors = bTopologyChanged;
#else
		// 5.4's params carry only bMarkPackageDirty and bForceUpdate and always
		// refresh the derived data the flags above select on 5.5+.
		(void)bNamedProfile;
		(void)bTopologyChanged;
#endif
		CommitParams.bForceUpdate = true;
		if (!Mesh->CommitMeshDescription(LodIndex, CommitParams)) return false;
		Mesh->Build();
		Mesh->PostEditChange();
		Mesh->MarkPackageDirty();
		return true;
	}

	// ── Snapshots ────────────────────────────────────────────────────────────
	// A whole-section edit can change thousands of vertices, more than a rollback
	// payload should carry inline. The edit writes what it is about to overwrite to
	// a JSON file under Saved/UE_MCP/SkeletalMeshSnapshots, and its rollback is
	// asset(restore_skeletal_mesh_snapshot) with that file. Weights are stored as
	// bone names and exact uint16 raw values, so a restore is bit-exact.

	constexpr const TCHAR* SnapshotKind = TEXT("ue-mcp-skeletal-mesh-snapshot");

	struct FSnapshotVertex
	{
		int32 Id = INDEX_NONE;
		bool bHasPosition = false;
		FVector3f Position = FVector3f::ZeroVector;
		/** Bone name and raw uint16 weight; empty when the snapshot holds no weights for this vertex. */
		TArray<TPair<FName, uint16>> Weights;
	};

	struct FSnapshot
	{
		FString AssetPath;
		int32 LodIndex = 0;
		/** "default" or the skin weight profile the weights belong to. */
		FString ProfileName = TEXT("default");
		FString CreatedBy;
		TArray<FSnapshotVertex> Vertices;
	};

	/** Writes Snapshot under Saved/UE_MCP/SkeletalMeshSnapshots and returns the absolute path in OutPath. */
	inline bool WriteSnapshot(const FSnapshot& Snapshot, FString& OutPath, FString& OutError)
	{
		TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetStringField(TEXT("kind"), SnapshotKind);
		Root->SetNumberField(TEXT("version"), 1);
		Root->SetStringField(TEXT("assetPath"), Snapshot.AssetPath);
		Root->SetNumberField(TEXT("lodIndex"), Snapshot.LodIndex);
		Root->SetStringField(TEXT("profileName"), Snapshot.ProfileName);
		Root->SetStringField(TEXT("createdBy"), Snapshot.CreatedBy);
		TArray<TSharedPtr<FJsonValue>> Vertices;
		Vertices.Reserve(Snapshot.Vertices.Num());
		for (const FSnapshotVertex& Vertex : Snapshot.Vertices)
		{
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetNumberField(TEXT("id"), Vertex.Id);
			if (Vertex.bHasPosition)
			{
				Row->SetArrayField(TEXT("p"), {
					MakeShared<FJsonValueNumber>(Vertex.Position.X),
					MakeShared<FJsonValueNumber>(Vertex.Position.Y),
					MakeShared<FJsonValueNumber>(Vertex.Position.Z) });
			}
			if (!Vertex.Weights.IsEmpty())
			{
				TArray<TSharedPtr<FJsonValue>> Weights;
				for (const TPair<FName, uint16>& Weight : Vertex.Weights)
				{
					Weights.Add(MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{
						MakeShared<FJsonValueString>(Weight.Key.ToString()),
						MakeShared<FJsonValueNumber>(Weight.Value) }));
				}
				Row->SetArrayField(TEXT("w"), Weights);
			}
			Vertices.Add(MakeShared<FJsonValueObject>(Row));
		}
		Root->SetArrayField(TEXT("vertices"), Vertices);

		FString Text;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
		if (!FJsonSerializer::Serialize(Root.ToSharedRef(), Writer))
		{
			OutError = TEXT("The snapshot could not be serialized");
			return false;
		}
		const FString Stem = FPaths::GetBaseFilename(Snapshot.AssetPath.IsEmpty() ? FString(TEXT("Mesh")) : Snapshot.AssetPath);
		const FString Relative = FString::Printf(TEXT("UE_MCP/SkeletalMeshSnapshots/%s_%s_%s.json"),
			*FPaths::MakeValidFileName(Stem), *FDateTime::UtcNow().ToString(TEXT("%Y%m%d%H%M%S")),
			*FGuid::NewGuid().ToString(EGuidFormats::Digits));
		if (!MCPWriteDumpFile(Relative, Text, TEXT("skeletal mesh snapshot"), OutError)) return false;
		OutPath = FPaths::ConvertRelativePathToFull(MCPResolveDumpPath(Relative));
		return true;
	}

	/** Reads and validates the shape of a snapshot file; the caller validates it against the mesh. */
	inline TSharedPtr<FJsonValue> ReadSnapshot(const FString& RequestedPath, FSnapshot& Out, FString& OutResolvedPath)
	{
		FString Error;
		if (!MCPResolvePathInside(RequestedPath, MCPDefaultWritableRoots(), OutResolvedPath, Error, FPaths::ProjectSavedDir()))
		{
			return MCPError(FString::Printf(TEXT("snapshotPath: %s"), *Error));
		}
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *OutResolvedPath))
		{
			return MCPError(FString::Printf(TEXT("snapshotPath: no readable file at %s"), *OutResolvedPath));
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(Text);
		FString Kind;
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid() || !Root->TryGetStringField(TEXT("kind"), Kind) || Kind != SnapshotKind)
		{
			return MCPError(FString::Printf(TEXT("snapshotPath: %s is not a skeletal mesh snapshot written by ue-mcp"), *OutResolvedPath));
		}
		Root->TryGetStringField(TEXT("assetPath"), Out.AssetPath);
		Root->TryGetStringField(TEXT("profileName"), Out.ProfileName);
		Root->TryGetStringField(TEXT("createdBy"), Out.CreatedBy);
		double Lod = 0.0;
		Root->TryGetNumberField(TEXT("lodIndex"), Lod);
		Out.LodIndex = static_cast<int32>(Lod);
		const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
		if (Out.AssetPath.IsEmpty() || !Root->TryGetArrayField(TEXT("vertices"), Rows) || !Rows)
		{
			return MCPError(FString::Printf(TEXT("snapshotPath: %s has no assetPath or vertices"), *OutResolvedPath));
		}
		for (int32 Index = 0; Index < Rows->Num(); ++Index)
		{
			const TSharedPtr<FJsonObject>* Row = nullptr;
			double Id = -1.0;
			if (!(*Rows)[Index].IsValid() || !(*Rows)[Index]->TryGetObject(Row) || !Row || !(*Row)->TryGetNumberField(TEXT("id"), Id) || Id < 0.0)
			{
				return MCPError(FString::Printf(TEXT("snapshotPath: vertices[%d] has no id"), Index));
			}
			FSnapshotVertex& Vertex = Out.Vertices.AddDefaulted_GetRef();
			Vertex.Id = static_cast<int32>(Id);
			const TArray<TSharedPtr<FJsonValue>>* P = nullptr;
			if ((*Row)->TryGetArrayField(TEXT("p"), P) && P)
			{
				if (P->Num() != 3) return MCPError(FString::Printf(TEXT("snapshotPath: vertices[%d].p must hold three numbers"), Index));
				Vertex.bHasPosition = true;
				Vertex.Position = FVector3f((*P)[0]->AsNumber(), (*P)[1]->AsNumber(), (*P)[2]->AsNumber());
			}
			const TArray<TSharedPtr<FJsonValue>>* W = nullptr;
			if ((*Row)->TryGetArrayField(TEXT("w"), W) && W)
			{
				for (const TSharedPtr<FJsonValue>& Pair : *W)
				{
					const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
					if (!Pair.IsValid() || !Pair->TryGetArray(Items) || !Items || Items->Num() != 2)
					{
						return MCPError(FString::Printf(TEXT("snapshotPath: vertices[%d].w entries must be [boneName, rawWeight]"), Index));
					}
					const double Raw = (*Items)[1]->AsNumber();
					if (Raw < 1.0 || Raw > 65535.0)
					{
						return MCPError(FString::Printf(TEXT("snapshotPath: vertices[%d] has a rawWeight outside 1 to 65535"), Index));
					}
					Vertex.Weights.Add(TPair<FName, uint16>(FName(*(*Items)[0]->AsString()), static_cast<uint16>(Raw)));
				}
			}
		}
		return nullptr;
	}
}
