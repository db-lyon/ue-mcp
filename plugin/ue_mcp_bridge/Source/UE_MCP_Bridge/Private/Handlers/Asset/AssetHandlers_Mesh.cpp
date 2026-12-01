// Split from AssetHandlers.cpp to keep that file under 3k lines.
// All functions below are still members of FAssetHandlers - this file is a
// translation-unit partition, not a new class. Handler registration
// stays in AssetHandlers.cpp::RegisterHandlers.

#include "AssetHandlers.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
// FSkeletalMaterial moved out of Engine/SkeletalMesh.h in later UE versions.
// Pull it explicitly via SkinnedAssetCommon when available.
#if __has_include("Engine/SkinnedAssetCommon.h")
#include "Engine/SkinnedAssetCommon.h"
#endif
#include "HandlerJsonProperty.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/Package.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "EditorScriptingUtilities/Public/EditorAssetLibrary.h"
#include "EditorFramework/AssetImportData.h"
#include "Engine/StaticMesh.h"
#include "Engine/SkeletalMesh.h"
#include "ClothingAsset.h"
#include "ClothLODData.h"
#include "PointWeightMap.h"
#include "ClothConfigBase.h"
#include "AssetClothShared.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkeletalMeshModel.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "SkeletalMeshTypes.h"
#include "Animation/Skeleton.h"
#include "StaticMeshResources.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/BodySetup.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SplineMeshComponent.h"
#include "UObject/UObjectIterator.h"
#include "AI/Navigation/NavCollisionBase.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

TSharedPtr<FJsonValue> FAssetHandlers::SetMeshMaterial(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString MaterialPath;
	if (auto Err = RequireString(Params, TEXT("materialPath"), MaterialPath)) return Err;

	int32 SlotIndex = OptionalInt(Params, TEXT("slotIndex"), 0);

	UStaticMesh* Mesh = LoadAssetByPath<UStaticMesh>(AssetPath);
	if (!Mesh)
	{
		return MCPError(FString::Printf(TEXT("Failed to load static mesh at '%s'"), *AssetPath));
	}

	UMaterialInterface* Material = LoadAssetByPath<UMaterialInterface>(MaterialPath);
	if (!Material)
	{
		return MCPError(FString::Printf(TEXT("Failed to load material at '%s'"), *MaterialPath));
	}

	if (SlotIndex < 0 || SlotIndex >= Mesh->GetStaticMaterials().Num())
	{
		return MCPError(FString::Printf(TEXT("Slot index %d out of range (mesh has %d slots)"), SlotIndex, Mesh->GetStaticMaterials().Num()));
	}

	// Capture previous material for self-inverse rollback.
	FString PreviousMaterialPath;
	if (UMaterialInterface* Prev = Mesh->GetMaterial(SlotIndex))
	{
		PreviousMaterialPath = Prev->GetPathName();
	}

	Mesh->SetMaterial(SlotIndex, Material);
	FString SaveReason;
	const bool bSaved = SaveAssetPackageChecked(Mesh, SaveReason);

	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveReason);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("materialPath"), MaterialPath);
	Result->SetNumberField(TEXT("slotIndex"), SlotIndex);
	Result->SetStringField(TEXT("previousMaterialPath"), PreviousMaterialPath);

	if (!PreviousMaterialPath.IsEmpty())
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), AssetPath);
		Payload->SetStringField(TEXT("materialPath"), PreviousMaterialPath);
		Payload->SetNumberField(TEXT("slotIndex"), SlotIndex);
		MCPSetRollback(Result, TEXT("set_mesh_material"), Payload);
	}

	return MCPResult(Result);
}

// ─── #822 set_mesh_materials_batch ──────────────────────────────────
// Batch counterpart to set_mesh_material. Assigning materials to an imported
// kit is N meshes x M slots, and one call per pair made material assignment
// the only step in the import path that scales with kit size.
//
// Slots are addressable by NAME as well as by index. A reimport is free to
// reorder slot indices while the imported slot names stay put, so a batch
// keyed on index alone silently writes the wrong material after a reimport.
// Static and skeletal meshes are both accepted; the handler reads the
// material array that matches the asset it loaded.
namespace
{
	constexpr int32 MaxMeshMaterialAssignments = 500;

	// Per-item outcome vocabulary. Every submitted assignment gets exactly one
	// of these back, so a caller can always account for all N entries it sent.
	const TCHAR* const MeshMatStatusOk           = TEXT("ok");
	const TCHAR* const MeshMatStatusInvalid      = TEXT("invalid");
	const TCHAR* const MeshMatStatusProtected    = TEXT("protected");
	const TCHAR* const MeshMatStatusDuplicate    = TEXT("duplicate");
	const TCHAR* const MeshMatStatusNotFound     = TEXT("not_found");
	const TCHAR* const MeshMatStatusSlotNotFound = TEXT("slot_not_found");
	const TCHAR* const MeshMatStatusUpdated      = TEXT("updated");
	const TCHAR* const MeshMatStatusUnchanged    = TEXT("unchanged");
	const TCHAR* const MeshMatStatusFailed       = TEXT("failed");
	const TCHAR* const MeshMatStatusSkipped      = TEXT("skipped");

	struct FPreparedMeshMaterialAssignment
	{
		int32 ItemIndex = 0;
		FString AssetPath;
		FString MaterialPath;
		/** Slot addressing exactly as submitted, echoed back on rejection. */
		FString RequestedSlotName;
		int32 RequestedSlotIndex = INDEX_NONE;
		bool bHasSlotName = false;
		bool bHasSlotIndex = false;
		/** Slot the preflight resolved the request to. */
		int32 SlotIndex = INDEX_NONE;
		FString SlotName;
		FString PreviousMaterialPath;
		UMaterialInterface* Material = nullptr;
		int32 TargetIndex = INDEX_NONE;
		/** Preflight verdict. An empty error means the item is eligible to apply. */
		FString Status;
		FString Error;
		bool bWouldChange = false;
		bool bApplied = false;
		bool bChanged = false;
		bool PassedPreflight() const { return Error.IsEmpty(); }
	};

	/** One mesh asset plus every assignment aimed at it, so a mesh is loaded,
	 *  written and saved once no matter how many of its slots the batch names. */
	struct FPreparedMeshTarget
	{
		UStaticMesh* StaticMesh = nullptr;
		USkeletalMesh* SkeletalMesh = nullptr;
		/** Working copy for skeletal meshes; USkeletalMesh has no per-slot setter. */
		TArray<FSkeletalMaterial> SkeletalMaterials;
		TArray<int32> AssignmentIndices;
		bool bChanged = false;
		bool bSaved = false;
		FString SaveError;
	};

	/** Human-readable slot inventory, so a slotName miss says what WAS there. */
	FString DescribeMeshSlots(const FPreparedMeshTarget& Target)
	{
		TArray<FString> Names;
		if (Target.StaticMesh)
		{
			for (const FStaticMaterial& Slot : Target.StaticMesh->GetStaticMaterials())
			{
				Names.Add(Slot.MaterialSlotName.ToString());
			}
		}
		else
		{
			for (const FSkeletalMaterial& Slot : Target.SkeletalMaterials)
			{
				Names.Add(Slot.MaterialSlotName.ToString());
			}
		}
		return FString::Join(Names, TEXT(", "));
	}

	/** Per-item record. Shape matches the other batch handlers: index, ok,
	 *  status, error, plus the resolved addressing so the caller can diff. */
	TSharedPtr<FJsonObject> MakeMeshMaterialItemResult(
		const FPreparedMeshMaterialAssignment& Item,
		const TCHAR* Status,
		bool bOk,
		bool bDryRun,
		bool bSaved)
	{
		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetNumberField(TEXT("index"), Item.ItemIndex);
		Entry->SetBoolField(TEXT("ok"), bOk);
		Entry->SetStringField(TEXT("status"), Status);
		Entry->SetStringField(TEXT("assetPath"), Item.AssetPath);
		Entry->SetStringField(TEXT("materialPath"), Item.MaterialPath);
		if (Item.SlotIndex != INDEX_NONE)
		{
			Entry->SetNumberField(TEXT("slotIndex"), Item.SlotIndex);
			Entry->SetStringField(TEXT("slotName"), Item.SlotName);
			Entry->SetStringField(TEXT("previousMaterialPath"), Item.PreviousMaterialPath);
		}
		Entry->SetBoolField(TEXT("changed"), Item.bChanged);
		Entry->SetBoolField(TEXT("wouldChange"), bDryRun && Item.bWouldChange);
		Entry->SetBoolField(TEXT("saved"), bSaved);
		if (!Item.Error.IsEmpty()) Entry->SetStringField(TEXT("error"), Item.Error);
		return Entry;
	}
}

// Every submitted assignment comes back with its own ok/status/index/error.
// The default is all-or-nothing: a preflight rejection anywhere aborts before
// a single mesh is touched. continueOnError applies the assignments that did
// pass and reports the rejects alongside them. The apply pass never
// early-returns, so writes that already landed are always described.
TSharedPtr<FJsonValue> FAssetHandlers::SetMeshMaterialsBatch(const TSharedPtr<FJsonObject>& Params)
{
	const TArray<TSharedPtr<FJsonValue>>* Assignments = nullptr;
	const bool bHasAssignments = TryGetArrayParam(Params, TEXT("assignments"), Assignments);
	// Read before the checks below can refuse (#1057).
	const bool bSave = OptionalBool(Params, TEXT("save"), true);
	const bool bDryRun = OptionalBool(Params, TEXT("dryRun"), false);
	const bool bContinueOnError = OptionalBool(Params, TEXT("continueOnError"), false);
	if (!bHasAssignments || !Assignments)
	{
		return MCPError(TEXT("Missing 'assignments' array"));
	}
	if (Assignments->Num() == 0)
	{
		return MCPError(TEXT("'assignments' must contain at least one entry"));
	}
	if (Assignments->Num() > MaxMeshMaterialAssignments)
	{
		return MCPBatchTooLargeError(FString::Printf(
			TEXT("'assignments' exceeds the maximum batch size of %d (received %d)"),
			MaxMeshMaterialAssignments, Assignments->Num()), MaxMeshMaterialAssignments);
	}

	TArray<FPreparedMeshMaterialAssignment> Prepared;
	Prepared.Reserve(Assignments->Num());
	TArray<FPreparedMeshTarget> Targets;
	TMap<FString, int32> TargetByPath;
	TSet<FString> ClaimedSlots;
	int32 PreflightFailedCount = 0;
	FString FirstPreflightError;

	// Preflight: resolve every mesh, material and slot without mutating
	// anything. Rejections are recorded on the item rather than returned, so
	// the caller sees all of them at once instead of only the first.
	for (int32 ItemIndex = 0; ItemIndex < Assignments->Num(); ++ItemIndex)
	{
		FPreparedMeshMaterialAssignment Item;
		Item.ItemIndex = ItemIndex;

		auto Reject = [&Item, &PreflightFailedCount, &FirstPreflightError]
			(const TCHAR* Status, const FString& Message)
		{
			Item.Status = Status;
			Item.Error = Message;
			++PreflightFailedCount;
			if (FirstPreflightError.IsEmpty()) FirstPreflightError = Message;
		};

		const TSharedPtr<FJsonObject>* ItemObject = nullptr;
		if (!(*Assignments)[ItemIndex].IsValid()
			|| !(*Assignments)[ItemIndex]->TryGetObject(ItemObject)
			|| !ItemObject || !(*ItemObject).IsValid())
		{
			Reject(MeshMatStatusInvalid, FString::Printf(TEXT("assignments[%d] must be an object"), ItemIndex));
			Prepared.Add(MoveTemp(Item));
			continue;
		}

		FString AssetPath;
		if (!(*ItemObject)->TryGetStringField(TEXT("assetPath"), AssetPath) || AssetPath.IsEmpty())
		{
			Reject(MeshMatStatusInvalid, FString::Printf(TEXT("assignments[%d].assetPath must be a non-empty string"), ItemIndex));
			Prepared.Add(MoveTemp(Item));
			continue;
		}
		Item.AssetPath = AssetPath;

		if (MCPIsProtectedAssetPath(AssetPath))
		{
			Reject(MeshMatStatusProtected, FString::Printf(
				TEXT("Refusing to mutate protected mount: %s. Engine, /Script/, /Memory/, /Temp/ are read-only via the bridge. %s"),
				*AssetPath, *MCPProtectedMountWayForward()));
			Prepared.Add(MoveTemp(Item));
			continue;
		}

		FString MaterialPath;
		if (!(*ItemObject)->TryGetStringField(TEXT("materialPath"), MaterialPath) || MaterialPath.IsEmpty())
		{
			Reject(MeshMatStatusInvalid, FString::Printf(TEXT("assignments[%d].materialPath must be a non-empty string"), ItemIndex));
			Prepared.Add(MoveTemp(Item));
			continue;
		}
		Item.MaterialPath = MaterialPath;

		double RawSlotIndex = 0;
		Item.bHasSlotIndex = (*ItemObject)->TryGetNumberField(TEXT("slotIndex"), RawSlotIndex);
		if (Item.bHasSlotIndex) Item.RequestedSlotIndex = (int32)RawSlotIndex;
		FString RequestedSlotName;
		Item.bHasSlotName = (*ItemObject)->TryGetStringField(TEXT("slotName"), RequestedSlotName) && !RequestedSlotName.IsEmpty();
		Item.RequestedSlotName = RequestedSlotName;

		UStaticMesh* AsStaticMesh = LoadAssetByPath<UStaticMesh>(AssetPath);
		USkeletalMesh* AsSkeletalMesh = AsStaticMesh ? nullptr : LoadAssetByPath<USkeletalMesh>(AssetPath);
		if (!AsStaticMesh && !AsSkeletalMesh)
		{
			Reject(MeshMatStatusNotFound, FString::Printf(
				TEXT("Preflight failed: no StaticMesh or SkeletalMesh at '%s'"), *AssetPath));
			Prepared.Add(MoveTemp(Item));
			continue;
		}

		UMaterialInterface* Material = LoadAssetByPath<UMaterialInterface>(MaterialPath);
		if (!Material)
		{
			Reject(MeshMatStatusNotFound, FString::Printf(
				TEXT("Preflight failed: could not load material '%s'"), *MaterialPath));
			Prepared.Add(MoveTemp(Item));
			continue;
		}
		Item.Material = Material;

		// Group on the loaded object's path so two spellings of the same asset
		// ("/Game/A/SM_X" and "/Game/A/SM_X.SM_X") land in one target.
		const FString CanonicalPath = AsStaticMesh ? AsStaticMesh->GetPathName() : AsSkeletalMesh->GetPathName();
		if (const int32* Existing = TargetByPath.Find(CanonicalPath))
		{
			Item.TargetIndex = *Existing;
		}
		else
		{
			FPreparedMeshTarget Target;
			Target.StaticMesh = AsStaticMesh;
			Target.SkeletalMesh = AsSkeletalMesh;
			if (AsSkeletalMesh) Target.SkeletalMaterials = AsSkeletalMesh->GetMaterials();
			Item.TargetIndex = Targets.Add(MoveTemp(Target));
			TargetByPath.Add(CanonicalPath, Item.TargetIndex);
		}
		const FPreparedMeshTarget& Target = Targets[Item.TargetIndex];
		const int32 SlotCount = AsStaticMesh ? AsStaticMesh->GetStaticMaterials().Num() : Target.SkeletalMaterials.Num();

		auto SlotNameAt = [&Target, AsStaticMesh](int32 Index) -> FName
		{
			return AsStaticMesh
				? AsStaticMesh->GetStaticMaterials()[Index].MaterialSlotName
				: Target.SkeletalMaterials[Index].MaterialSlotName;
		};

		int32 ResolvedSlot = INDEX_NONE;
		if (Item.bHasSlotName)
		{
			const FName Wanted(*Item.RequestedSlotName);
			for (int32 Slot = 0; Slot < SlotCount; ++Slot)
			{
				if (SlotNameAt(Slot) == Wanted) { ResolvedSlot = Slot; break; }
			}
			if (ResolvedSlot == INDEX_NONE)
			{
				Reject(MeshMatStatusSlotNotFound, FString::Printf(
					TEXT("slotName '%s' not found on '%s' (slots: %s)"),
					*Item.RequestedSlotName, *AssetPath, *DescribeMeshSlots(Target)));
				Prepared.Add(MoveTemp(Item));
				continue;
			}
			// Both forms given and disagreeing is ambiguous. Silently honouring
			// one of them is how the wrong slot gets overwritten.
			if (Item.bHasSlotIndex && Item.RequestedSlotIndex != ResolvedSlot)
			{
				Reject(MeshMatStatusInvalid, FString::Printf(
					TEXT("slotName '%s' resolves to index %d on '%s' but slotIndex %d was also passed. Pass one, or make them agree."),
					*Item.RequestedSlotName, ResolvedSlot, *AssetPath, Item.RequestedSlotIndex));
				Prepared.Add(MoveTemp(Item));
				continue;
			}
		}
		else
		{
			// Matches set_mesh_material: slotIndex defaults to 0.
			ResolvedSlot = Item.bHasSlotIndex ? Item.RequestedSlotIndex : 0;
			if (ResolvedSlot < 0 || ResolvedSlot >= SlotCount)
			{
				Reject(MeshMatStatusSlotNotFound, FString::Printf(
					TEXT("slotIndex %d out of range on '%s' (mesh has %d slots: %s)"),
					ResolvedSlot, *AssetPath, SlotCount, *DescribeMeshSlots(Target)));
				Prepared.Add(MoveTemp(Item));
				continue;
			}
		}

		const FString SlotKey = FString::Printf(TEXT("%s#%d"), *CanonicalPath, ResolvedSlot);
		if (ClaimedSlots.Contains(SlotKey))
		{
			Reject(MeshMatStatusDuplicate, FString::Printf(
				TEXT("Duplicate target in batch: '%s' slot %d is assigned more than once. Keep one assignment per slot so the write order is unambiguous."),
				*AssetPath, ResolvedSlot));
			Prepared.Add(MoveTemp(Item));
			continue;
		}
		ClaimedSlots.Add(SlotKey);

		Item.SlotIndex = ResolvedSlot;
		Item.SlotName = SlotNameAt(ResolvedSlot).ToString();
		UMaterialInterface* PreviousMaterial = AsStaticMesh
			? AsStaticMesh->GetStaticMaterials()[ResolvedSlot].MaterialInterface
			: Target.SkeletalMaterials[ResolvedSlot].MaterialInterface;
		if (PreviousMaterial) Item.PreviousMaterialPath = PreviousMaterial->GetPathName();
		Item.bWouldChange = PreviousMaterial != Material;

		Targets[Item.TargetIndex].AssignmentIndices.Add(Prepared.Num());
		Prepared.Add(MoveTemp(Item));
	}

	// All-or-nothing default: report every verdict, mutate nothing.
	if (PreflightFailedCount > 0 && !bContinueOnError)
	{
		TArray<TSharedPtr<FJsonValue>> RejectResults;
		RejectResults.Reserve(Prepared.Num());
		for (const FPreparedMeshMaterialAssignment& Item : Prepared)
		{
			const bool bPassed = Item.PassedPreflight();
			RejectResults.Add(MakeShared<FJsonValueObject>(MakeMeshMaterialItemResult(
				Item, bPassed ? MeshMatStatusSkipped : *Item.Status, bPassed, bDryRun, false)));
		}

		auto Rejected = MCPSuccess();
		Rejected->SetBoolField(TEXT("success"), false);
		Rejected->SetStringField(TEXT("error"), FString::Printf(
			TEXT("Preflight failed for %d of %d assignments; no meshes were modified. First failure: %s. Pass continueOnError=true to apply the assignments that did pass."),
			PreflightFailedCount, Prepared.Num(), *FirstPreflightError));
		Rejected->SetBoolField(TEXT("dryRun"), bDryRun);
		Rejected->SetBoolField(TEXT("continueOnError"), false);
		Rejected->SetBoolField(TEXT("preflightPassed"), false);
		Rejected->SetNumberField(TEXT("requestedCount"), Prepared.Num());
		Rejected->SetNumberField(TEXT("meshCount"), Targets.Num());
		Rejected->SetNumberField(TEXT("preflightFailedCount"), PreflightFailedCount);
		Rejected->SetNumberField(TEXT("updatedCount"), 0);
		Rejected->SetNumberField(TEXT("unchangedCount"), 0);
		Rejected->SetNumberField(TEXT("failedCount"), PreflightFailedCount);
		Rejected->SetNumberField(TEXT("skippedCount"), Prepared.Num() - PreflightFailedCount);
		Rejected->SetNumberField(TEXT("savedMeshCount"), 0);
		Rejected->SetNumberField(TEXT("saveFailedCount"), 0);
		Rejected->SetArrayField(TEXT("items"), RejectResults);
		return MCPResult(Rejected);
	}

	// Apply, one mesh at a time so each package is written and saved once.
	// A failure here is recorded on its item; the remaining meshes still run.
	int32 SavedMeshCount = 0;
	int32 SaveFailedCount = 0;
	if (!bDryRun)
	{
		for (FPreparedMeshTarget& Target : Targets)
		{
			for (const int32 PreparedIndex : Target.AssignmentIndices)
			{
				FPreparedMeshMaterialAssignment& Item = Prepared[PreparedIndex];
				if (!Item.PassedPreflight()) continue;

				if (Target.StaticMesh)
				{
					if (!Target.StaticMesh->GetStaticMaterials().IsValidIndex(Item.SlotIndex))
					{
						Item.Status = MeshMatStatusFailed;
						Item.Error = FString::Printf(
							TEXT("Apply failed after preflight for '%s' slot %d: the slot no longer exists"),
							*Item.AssetPath, Item.SlotIndex);
						continue;
					}
					// UStaticMesh::SetMaterial owns its own transaction and
					// property-change notification, so no manual PostEditChange.
					Target.StaticMesh->SetMaterial(Item.SlotIndex, Item.Material);
					if (Target.StaticMesh->GetStaticMaterials()[Item.SlotIndex].MaterialInterface != Item.Material)
					{
						Item.Status = MeshMatStatusFailed;
						Item.Error = FString::Printf(
							TEXT("Apply failed after preflight for '%s' slot %d: the mesh did not accept '%s'"),
							*Item.AssetPath, Item.SlotIndex, *Item.MaterialPath);
						continue;
					}
				}
				else
				{
					if (!Target.SkeletalMaterials.IsValidIndex(Item.SlotIndex))
					{
						Item.Status = MeshMatStatusFailed;
						Item.Error = FString::Printf(
							TEXT("Apply failed after preflight for '%s' slot %d: the slot no longer exists"),
							*Item.AssetPath, Item.SlotIndex);
						continue;
					}
					Target.SkeletalMaterials[Item.SlotIndex].MaterialInterface = Item.Material;
				}

				Item.bApplied = true;
				Item.bChanged = Item.bWouldChange;
				Target.bChanged |= Item.bChanged;
			}

			// USkeletalMesh has no per-slot setter; the whole array goes back at
			// once, after every assignment for this mesh has been folded in.
			if (Target.SkeletalMesh && Target.bChanged)
			{
				Target.SkeletalMesh->Modify();
				Target.SkeletalMesh->SetMaterials(Target.SkeletalMaterials);
				Target.SkeletalMesh->PostEditChange();
				Target.SkeletalMesh->MarkPackageDirty();
			}

			if (bSave && Target.bChanged)
			{
				UObject* Mesh = Target.StaticMesh
					? static_cast<UObject*>(Target.StaticMesh)
					: static_cast<UObject*>(Target.SkeletalMesh);
				Target.bSaved = SaveAssetPackageChecked(Mesh, Target.SaveError);
				if (Target.bSaved) ++SavedMeshCount;
				else ++SaveFailedCount;
			}
		}
	}

	TArray<TSharedPtr<FJsonValue>> ItemResults;
	TArray<TSharedPtr<FJsonValue>> RollbackAssignments;
	ItemResults.Reserve(Prepared.Num());
	int32 UpdatedCount = 0;
	int32 UnchangedCount = 0;
	int32 FailedCount = 0;
	int32 RollbackSkippedCount = 0;

	for (const FPreparedMeshMaterialAssignment& Item : Prepared)
	{
		const bool bSaved = Item.bApplied && Item.TargetIndex != INDEX_NONE && Targets[Item.TargetIndex].bSaved;
		const TCHAR* Status = MeshMatStatusUnchanged;
		bool bOk = true;
		if (!Item.Error.IsEmpty())
		{
			Status = *Item.Status;
			bOk = false;
			++FailedCount;
		}
		else if (bDryRun)
		{
			Status = MeshMatStatusOk;
		}
		else if (Item.bChanged)
		{
			Status = MeshMatStatusUpdated;
			++UpdatedCount;
		}
		else
		{
			++UnchangedCount;
		}

		TSharedPtr<FJsonObject> ItemResult = MakeMeshMaterialItemResult(Item, Status, bOk, bDryRun, bSaved);
		if (Item.bApplied && Item.TargetIndex != INDEX_NONE && !Targets[Item.TargetIndex].SaveError.IsEmpty())
		{
			ItemResult->SetStringField(TEXT("saveError"), Targets[Item.TargetIndex].SaveError);
		}
		ItemResults.Add(MakeShared<FJsonValueObject>(ItemResult));

		if (!bDryRun && Item.bApplied && Item.bChanged)
		{
			// A slot that was empty before cannot be restored through a handler
			// that requires a materialPath, so it is counted rather than faked.
			if (Item.PreviousMaterialPath.IsEmpty())
			{
				++RollbackSkippedCount;
			}
			else
			{
				TSharedPtr<FJsonObject> Undo = MakeShared<FJsonObject>();
				Undo->SetStringField(TEXT("assetPath"), Item.AssetPath);
				Undo->SetNumberField(TEXT("slotIndex"), Item.SlotIndex);
				Undo->SetStringField(TEXT("materialPath"), Item.PreviousMaterialPath);
				RollbackAssignments.Add(MakeShared<FJsonValueObject>(Undo));
			}
		}
	}

	auto Result = MCPSuccess();
	Result->SetBoolField(TEXT("success"), FailedCount == 0 && SaveFailedCount == 0);
	if (FailedCount > 0)
	{
		Result->SetStringField(TEXT("error"), FString::Printf(
			TEXT("%d of %d assignments failed; see items[] for the per-item status."),
			FailedCount, Prepared.Num()));
	}
	else if (SaveFailedCount > 0)
	{
		Result->SetStringField(TEXT("error"), FString::Printf(
			TEXT("%d mesh(es) changed in memory but were not written to disk; see items[].saveError."), SaveFailedCount));
	}
	Result->SetBoolField(TEXT("dryRun"), bDryRun);
	Result->SetBoolField(TEXT("continueOnError"), bContinueOnError);
	Result->SetBoolField(TEXT("preflightPassed"), PreflightFailedCount == 0);
	Result->SetNumberField(TEXT("requestedCount"), Prepared.Num());
	Result->SetNumberField(TEXT("meshCount"), Targets.Num());
	Result->SetNumberField(TEXT("preflightFailedCount"), PreflightFailedCount);
	Result->SetNumberField(TEXT("updatedCount"), UpdatedCount);
	Result->SetNumberField(TEXT("unchangedCount"), UnchangedCount);
	Result->SetNumberField(TEXT("failedCount"), FailedCount);
	Result->SetNumberField(TEXT("savedMeshCount"), SavedMeshCount);
	Result->SetNumberField(TEXT("saveFailedCount"), SaveFailedCount);
	Result->SetArrayField(TEXT("items"), ItemResults);
	if (!bDryRun) Result->SetNumberField(TEXT("rollbackSkippedCount"), RollbackSkippedCount);
	if (!bDryRun && UpdatedCount > 0) MCPSetUpdated(Result);
	if (RollbackAssignments.Num() > 0)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetArrayField(TEXT("assignments"), RollbackAssignments);
		Payload->SetBoolField(TEXT("save"), bSave);
		Payload->SetBoolField(TEXT("dryRun"), false);
		Payload->SetBoolField(TEXT("continueOnError"), true);
		MCPSetRollback(Result, TEXT("set_mesh_materials_batch"), Payload);
	}
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAssetHandlers::RecenterPivot(const TSharedPtr<FJsonObject>& Params)
{
	// Support single assetPath or array of assetPaths
	TArray<FString> AssetPaths;
	const TArray<TSharedPtr<FJsonValue>>* PathsArray = nullptr;
	FString SinglePath;

	if (TryGetArrayParam(Params, TEXT("assetPaths"), PathsArray))
	{
		for (const auto& Val : *PathsArray)
		{
			FString P;
			if (Val->TryGetString(P) && !P.IsEmpty())
			{
				AssetPaths.Add(P);
			}
		}
	}
	else if (TryGetStringParam(Params, TEXT("assetPath"), SinglePath))
	{
		if (!SinglePath.IsEmpty())
		{
			AssetPaths.Add(SinglePath);
		}
	}

	if (AssetPaths.Num() == 0)
	{
		return MCPError(TEXT("Missing 'assetPath' (string) or 'assetPaths' (array of strings)"));
	}

	// Load all meshes
	TArray<UStaticMesh*> Meshes;
	for (const FString& Path : AssetPaths)
	{
		UStaticMesh* Mesh = LoadAssetByPath<UStaticMesh>(Path);
		if (!Mesh)
		{
			return MCPError(FString::Printf(TEXT("Failed to load static mesh at '%s'"), *Path));
		}
		Meshes.Add(Mesh);
	}

	// Compute the center from the FIRST mesh (reference mesh)
	FMeshDescription* RefDesc = Meshes[0]->GetMeshDescription(0);
	if (!RefDesc)
	{
		return MCPError(TEXT("Failed to get mesh description for reference mesh LOD 0"));
	}

	FVertexArray& RefVerts = RefDesc->Vertices();
	TVertexAttributesRef<FVector3f> RefPositions = RefDesc->GetVertexPositions();

	FVector3f Center = FVector3f::ZeroVector;
	int32 RefVertCount = RefVerts.Num();
	if (RefVertCount == 0)
	{
		return MCPError(TEXT("Reference mesh has no vertices"));
	}

	for (FVertexID VertID : RefVerts.GetElementIDs())
	{
		Center += RefPositions[VertID];
	}
	Center /= (float)RefVertCount;

	// Apply the SAME offset to ALL meshes
	TArray<TSharedPtr<FJsonValue>> ResultArray;
	FString LastSaveFailedPath;
	FString LastSaveError;
	for (int32 i = 0; i < Meshes.Num(); i++)
	{
		FMeshDescription* MeshDesc = Meshes[i]->GetMeshDescription(0);
		if (!MeshDesc) continue;

		FVertexArray& Verts = MeshDesc->Vertices();
		TVertexAttributesRef<FVector3f> Positions = MeshDesc->GetVertexPositions();

		for (FVertexID VertID : Verts.GetElementIDs())
		{
			Positions[VertID] -= Center;
		}

		Meshes[i]->CommitMeshDescription(0);
		Meshes[i]->Build(false);
		Meshes[i]->PostEditChange();
		Meshes[i]->MarkPackageDirty();
		FString SaveReason;
		const bool bSaved = SaveAssetPackageChecked(Meshes[i], SaveReason);

		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("assetPath"), AssetPaths[i]);
		Entry->SetBoolField(TEXT("saved"), bSaved);
		if (!bSaved)
		{
			Entry->SetStringField(TEXT("saveError"), SaveReason);
			LastSaveFailedPath = AssetPaths[i];
			LastSaveError = SaveReason;
		}
		Entry->SetNumberField(TEXT("vertexCount"), Verts.Num());
		ResultArray.Add(MakeShared<FJsonValueObject>(Entry));
	}

	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	Result->SetArrayField(TEXT("meshes"), ResultArray);
	Result->SetStringField(TEXT("offsetApplied"), FString::Printf(TEXT("(%.2f, %.2f, %.2f)"), Center.X, Center.Y, Center.Z));
	Result->SetNumberField(TEXT("meshCount"), Meshes.Num());
	if (!LastSaveFailedPath.IsEmpty()) MCPNoteSaveOutcome(Result, LastSaveFailedPath, false, LastSaveError);
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
		TEXT("The offset (%.2f, %.2f, %.2f) was baked into the mesh descriptions and committed, and the bridge has no action ")
		TEXT("that translates mesh vertices, so nothing can add it back. Calling recenter_pivot again shifts by the new centroid, ")
		TEXT("which is not the same operation. There is no inverse action."),
		Center.X, Center.Y, Center.Z));

	return MCPResult(Result);
}


// ─── #155 asset(set_sk_material_slots) ──────────────────────────────
// Blueprint component property writes to SkeletalMeshComponent.OverrideMaterials
// are silently reverted by UE's ICH pipeline; the reliable path is to mutate
// USkeletalMesh.Materials directly. Accepts either slotName or slotIndex per
// entry. Missing slot names are reported, not skipped silently.
TSharedPtr<FJsonValue> FAssetHandlers::SetSkeletalMeshMaterialSlots(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	const TArray<TSharedPtr<FJsonValue>>* SlotsArr = nullptr;
	if (!TryGetArrayParam(Params, TEXT("slots"), SlotsArr))
	{
		return MCPError(TEXT("Missing 'slots' array parameter"));
	}

	USkeletalMesh* Mesh = LoadAssetByPath<USkeletalMesh>(AssetPath);
	if (!Mesh) return MCPError(FString::Printf(TEXT("SkeletalMesh not found: %s"), *AssetPath));

	Mesh->Modify();
	TArray<FSkeletalMaterial> Materials = Mesh->GetMaterials();

	TArray<TSharedPtr<FJsonValue>> Applied;
	TArray<FString> Errors;
	// The slots this call is about to overwrite, captured once each: a caller
	// may name the same slot twice, and only the first capture is the state
	// that existed before this call ran.
	TArray<TSharedPtr<FJsonValue>> RollbackSlots;
	TSet<int32> RollbackSlotIndices;
	int32 EmptySlotsOverwritten = 0;

	for (const TSharedPtr<FJsonValue>& SlotVal : *SlotsArr)
	{
		const TSharedPtr<FJsonObject>* SlotObjPtr = nullptr;
		if (!SlotVal.IsValid() || !SlotVal->TryGetObject(SlotObjPtr)) continue;
		const TSharedPtr<FJsonObject>& Slot = *SlotObjPtr;

		FString MaterialPath;
		if (!Slot->TryGetStringField(TEXT("materialPath"), MaterialPath))
		{
			Errors.Add(TEXT("slot entry missing 'materialPath'"));
			continue;
		}

		UMaterialInterface* Material = LoadAssetByPath<UMaterialInterface>(MaterialPath);
		if (!Material)
		{
			Errors.Add(FString::Printf(TEXT("material not found: %s"), *MaterialPath));
			continue;
		}

		int32 Index = INDEX_NONE;
		double SlotIdxNum = 0;
		if (Slot->TryGetNumberField(TEXT("slotIndex"), SlotIdxNum))
		{
			Index = (int32)SlotIdxNum;
		}
		else
		{
			FString SlotName;
			if (Slot->TryGetStringField(TEXT("slotName"), SlotName))
			{
				const FName Target(*SlotName);
				for (int32 I = 0; I < Materials.Num(); ++I)
				{
					if (Materials[I].MaterialSlotName == Target)
					{
						Index = I; break;
					}
				}
				if (Index == INDEX_NONE)
				{
					Errors.Add(FString::Printf(TEXT("slotName '%s' not found on %s"), *SlotName, *AssetPath));
					continue;
				}
			}
		}

		if (Index < 0 || Index >= Materials.Num())
		{
			Errors.Add(FString::Printf(TEXT("slotIndex %d out of range (mesh has %d slots)"), Index, Materials.Num()));
			continue;
		}

		// The slot's prior material, before it is overwritten, is the inverse
		// entry for this slot. An empty slot has no materialPath to name, so
		// it is counted rather than reversed.
		if (!RollbackSlotIndices.Contains(Index))
		{
			RollbackSlotIndices.Add(Index);
			if (UMaterialInterface* Previous = Materials[Index].MaterialInterface)
			{
				TSharedPtr<FJsonObject> Prev = MakeShared<FJsonObject>();
				Prev->SetNumberField(TEXT("slotIndex"), Index);
				Prev->SetStringField(TEXT("materialPath"), Previous->GetPathName());
				RollbackSlots.Add(MakeShared<FJsonValueObject>(Prev));
			}
			else
			{
				++EmptySlotsOverwritten;
			}
		}

		Materials[Index].MaterialInterface = Material;

		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetNumberField(TEXT("slotIndex"), Index);
		Entry->SetStringField(TEXT("slotName"), Materials[Index].MaterialSlotName.ToString());
		Entry->SetStringField(TEXT("materialPath"), MaterialPath);
		Applied.Add(MakeShared<FJsonValueObject>(Entry));
	}

	Mesh->SetMaterials(Materials);
	Mesh->PostEditChange();
	Mesh->MarkPackageDirty();
	FString SaveReason;
	const bool bSaved = SaveAssetPackageChecked(Mesh, SaveReason);

	auto Result = MCPSuccess();
	// Guarded: a call where every slot entry errored used to report
	// updated:true next to an empty applied list.
	if (Applied.Num() > 0) MCPSetUpdated(Result);
	Result->SetBoolField(TEXT("unchanged"), Applied.Num() == 0);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetNumberField(TEXT("slotCount"), Materials.Num());
	Result->SetArrayField(TEXT("applied"), Applied);
	MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveReason);
	if (Errors.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> ErrArr;
		for (const FString& E : Errors) ErrArr.Add(MakeShared<FJsonValueString>(E));
		Result->SetArrayField(TEXT("errors"), ErrArr);
	}

	// Only when there is a material to put back. A payload with an empty slots
	// array restores nothing, and the SaveLoadedAsset call above runs with
	// bOnlyIfIsDirty=false, so replaying one would spend an unconditional
	// package write to accomplish nothing and report it as a successful
	// rollback.
	if (RollbackSlots.Num() > 0)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), AssetPath);
		Payload->SetArrayField(TEXT("slots"), RollbackSlots);
		MCPSetRollback(Result, TEXT("set_sk_material_slots"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), EmptySlotsOverwritten > 0);
		if (EmptySlotsOverwritten > 0)
		{
			Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
				TEXT("The inverse writes each slot's previous material back by index. %d slot(s) held no material before this call, ")
				TEXT("and this action only assigns a materialPath, so those slots stay assigned rather than going back to empty."),
				EmptySlotsOverwritten));
		}
	}
	else if (EmptySlotsOverwritten > 0)
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("All %d slot(s) this call wrote were empty beforehand, and this action can only assign a materialPath, never clear ")
			TEXT("one, so no inverse call can put them back to empty."), EmptySlotsOverwritten));
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), TEXT("No slot was written, so there is nothing to undo."));
	}
	return MCPResult(Result);
}

// ─── #155 asset(diagnose_registry) ──────────────────────────────────
// Explains the gap between disk state and the in-memory AssetRegistry.
// Returns on-disk vs registry-including-memory counts so callers can
// recognise pending-kill ghost entries after delete(). reconcile=true
// forces a synchronous rescan (matches the Python workaround).


// ---------------------------------------------------------------------------
// v1.0.0-rc.3 - #193 get_mesh_bounds
// ---------------------------------------------------------------------------
// #431: one-call asset QA - bounds + material slots + skeleton + LOD/vertex
// counts in one shot. Works for both UStaticMesh and USkeletalMesh.
TSharedPtr<FJsonValue> FAssetHandlers::GetMeshInfo(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	UStaticMesh* AsStaticMesh = LoadAssetByPath<UStaticMesh>(AssetPath);
	USkeletalMesh* AsSkeletalMesh = AsStaticMesh ? nullptr : LoadAssetByPath<USkeletalMesh>(AssetPath);
	if (!AsStaticMesh && !AsSkeletalMesh)
	{
		return MCPError(FString::Printf(TEXT("Mesh not found at '%s' (tried StaticMesh and SkeletalMesh)"), *AssetPath));
	}

	FBox BoundingBox(ForceInit);
	FString MeshKind;
	int32 LodCount = 0;
	int32 VertexCount = 0;
	FString SkeletonPath;
	TArray<TSharedPtr<FJsonValue>> SlotsJson;

	if (AsStaticMesh)
	{
		MeshKind = TEXT("StaticMesh");
		BoundingBox = AsStaticMesh->GetBoundingBox();
		LodCount = AsStaticMesh->GetNumLODs();
		if (LodCount > 0 && AsStaticMesh->GetRenderData() && AsStaticMesh->GetRenderData()->LODResources.Num() > 0)
		{
			VertexCount = AsStaticMesh->GetRenderData()->LODResources[0].GetNumVertices();
		}
		const TArray<FStaticMaterial>& Mats = AsStaticMesh->GetStaticMaterials();
		for (int32 i = 0; i < Mats.Num(); ++i)
		{
			const FStaticMaterial& M = Mats[i];
			TSharedPtr<FJsonObject> SlotObj = MakeShared<FJsonObject>();
			SlotObj->SetNumberField(TEXT("index"), i);
			SlotObj->SetStringField(TEXT("slotName"), M.MaterialSlotName.ToString());
			SlotObj->SetStringField(TEXT("materialPath"), M.MaterialInterface ? M.MaterialInterface->GetPathName() : FString());
			SlotObj->SetBoolField(TEXT("isDefaultFallback"), M.MaterialInterface == nullptr);
			SlotsJson.Add(MakeShared<FJsonValueObject>(SlotObj));
		}
	}
	else
	{
		MeshKind = TEXT("SkeletalMesh");
		const FBoxSphereBounds Bounds = AsSkeletalMesh->GetBounds();
		BoundingBox = FBox(Bounds.Origin - Bounds.BoxExtent, Bounds.Origin + Bounds.BoxExtent);
		if (USkeleton* Skel = AsSkeletalMesh->GetSkeleton()) SkeletonPath = Skel->GetPathName();
		if (const FSkeletalMeshRenderData* RD = AsSkeletalMesh->GetResourceForRendering())
		{
			LodCount = RD->LODRenderData.Num();
			if (LodCount > 0) VertexCount = RD->LODRenderData[0].GetNumVertices();
		}
		const TArray<FSkeletalMaterial>& Mats = AsSkeletalMesh->GetMaterials();
		for (int32 i = 0; i < Mats.Num(); ++i)
		{
			const FSkeletalMaterial& M = Mats[i];
			TSharedPtr<FJsonObject> SlotObj = MakeShared<FJsonObject>();
			SlotObj->SetNumberField(TEXT("index"), i);
			SlotObj->SetStringField(TEXT("slotName"), M.MaterialSlotName.ToString());
			SlotObj->SetStringField(TEXT("materialPath"), M.MaterialInterface ? M.MaterialInterface->GetPathName() : FString());
			SlotObj->SetBoolField(TEXT("isDefaultFallback"), M.MaterialInterface == nullptr);
			SlotsJson.Add(MakeShared<FJsonValueObject>(SlotObj));
		}
	}

	const FVector Extent = BoundingBox.GetExtent();
	const FVector Origin = BoundingBox.GetCenter();

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("meshKind"), MeshKind);
	Result->SetObjectField(TEXT("boundsOrigin"), MCPVec3ToJsonObject(Origin));
	Result->SetObjectField(TEXT("boundsExtent"), MCPVec3ToJsonObject(Extent));
	Result->SetNumberField(TEXT("heightM"), (Extent.Z * 2.0) / 100.0);
	Result->SetNumberField(TEXT("lodCount"), LodCount);
	Result->SetNumberField(TEXT("vertexCount"), VertexCount);
	Result->SetStringField(TEXT("skeletonPath"), SkeletonPath);
	Result->SetArrayField(TEXT("materialSlots"), SlotsJson);
	Result->SetNumberField(TEXT("materialCount"), SlotsJson.Num());
	auto SocketResult = ListSockets(Params)->AsObject();
	const TArray<TSharedPtr<FJsonValue>>* Sockets = nullptr;
	if (SocketResult->TryGetArrayField(TEXT("sockets"), Sockets))
	{
		Result->SetArrayField(TEXT("sockets"), *Sockets);
		Result->SetNumberField(TEXT("socketCount"), Sockets->Num());
	}
	return MCPResult(Result);
}

// #593 list_skeleton_bones - bone names + rest-pose transforms straight from a
// SkeletalMesh or Skeleton asset (no live actor required). Complements the
// actor-based animation(list_bones). Returns local and component-space rest
// transforms so callers can place attachments without spawning anything.
TSharedPtr<FJsonValue> FAssetHandlers::ListSkeletonBones(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	const bool bIncludeTransforms = OptionalBool(Params, TEXT("includeTransforms"), true);
	int32 Limit = -1;
	bool bHasLimit = TryGetNumberParam(Params, TEXT("limit"), Limit);
	const int32 Offset = FMath::Max(0, OptionalInt(Params, TEXT("offset"), 0));
	// The category's shared limit is a page size of at least one, so the summary-only read is its own flag.
	const bool bIncludeBones = OptionalBool(Params, TEXT("includeBones"), true);
	if (bHasLimit && Limit < 0) return MCPError(TEXT("limit must be 0 or more"));
	if (!bIncludeBones)
	{
		bHasLimit = true;
		Limit = 0;
	}

	FString SourceKind;
	const FReferenceSkeleton* RefPtr = nullptr;
	if (USkeletalMesh* SkelMesh = LoadAssetByPath<USkeletalMesh>(AssetPath))
	{
		RefPtr = &SkelMesh->GetRefSkeleton();
		SourceKind = TEXT("SkeletalMesh");
	}
	else if (USkeleton* Skeleton = LoadAssetByPath<USkeleton>(AssetPath))
	{
		RefPtr = &Skeleton->GetReferenceSkeleton();
		SourceKind = TEXT("Skeleton");
	}
	else
	{
		return MCPError(FString::Printf(TEXT("No SkeletalMesh or Skeleton found at '%s'"), *AssetPath));
	}

	const FReferenceSkeleton& Ref = *RefPtr;
	const int32 NumBones = Ref.GetNum();
	const TArray<FTransform>& RefPose = Ref.GetRefBonePose();

	// Component-space accumulation. Bones are stored parent-before-child, so a
	// single forward pass yields valid parent transforms for every child.
	TArray<FTransform> CompSpace;
	{
		CompSpace.SetNum(NumBones);
		for (int32 i = 0; i < NumBones; ++i)
		{
			const int32 ParentIdx = Ref.GetParentIndex(i);
			CompSpace[i] = (ParentIdx != INDEX_NONE && RefPose.IsValidIndex(i))
				? RefPose[i] * CompSpace[ParentIdx]
				: (RefPose.IsValidIndex(i) ? RefPose[i] : FTransform::Identity);
		}
	}

	// Scale summary over every bone, whatever the page: a scaled root that every
	// child inherits is the usual units problem, and it shows as componentScale (#1201).
	TSharedPtr<FJsonObject> Summary = MakeShared<FJsonObject>();
	{
		int32 NonUnitLocal = 0;
		double MinComponent = TNumericLimits<double>::Max();
		double MaxComponent = 0.0;
		TArray<TSharedPtr<FJsonValue>> Scaled;
		for (int32 i = 0; i < NumBones; ++i)
		{
			const FVector Local = RefPose.IsValidIndex(i) ? RefPose[i].GetScale3D() : FVector::OneVector;
			const FVector Component = CompSpace[i].GetScale3D();
			MinComponent = FMath::Min(MinComponent, Component.GetAbsMin());
			MaxComponent = FMath::Max(MaxComponent, Component.GetAbsMax());
			if (!Local.Equals(FVector::OneVector, 1.e-4))
			{
				++NonUnitLocal;
				if (Scaled.Num() < 32)
				{
					TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
					Entry->SetStringField(TEXT("name"), Ref.GetBoneName(i).ToString());
					Entry->SetObjectField(TEXT("localScale"), MCPVec3ToJsonObject(Local));
					Entry->SetObjectField(TEXT("componentScale"), MCPVec3ToJsonObject(Component));
					Scaled.Add(MakeShared<FJsonValueObject>(Entry));
				}
			}
		}
		Summary->SetNumberField(TEXT("bonesWithNonUnitLocalScale"), NonUnitLocal);
		Summary->SetNumberField(TEXT("minComponentScale"), NumBones > 0 ? MinComponent : 1.0);
		Summary->SetNumberField(TEXT("maxComponentScale"), NumBones > 0 ? MaxComponent : 1.0);
		if (NumBones > 0) Summary->SetObjectField(TEXT("rootScale"), MCPVec3ToJsonObject(CompSpace[0].GetScale3D()));
		Summary->SetArrayField(TEXT("scaledBones"), Scaled);
	}

	const int32 First = FMath::Min(Offset, NumBones);
	const int32 Last = bHasLimit ? FMath::Min(NumBones, First + Limit) : NumBones;
	TArray<TSharedPtr<FJsonValue>> Bones;
	for (int32 i = First; i < Last; ++i)
	{
		TSharedPtr<FJsonObject> B = MakeShared<FJsonObject>();
		B->SetStringField(TEXT("name"), Ref.GetBoneName(i).ToString());
		B->SetNumberField(TEXT("index"), i);
		const int32 ParentIdx = Ref.GetParentIndex(i);
		B->SetNumberField(TEXT("parentIndex"), ParentIdx);
		if (ParentIdx != INDEX_NONE) B->SetStringField(TEXT("parentName"), Ref.GetBoneName(ParentIdx).ToString());

		if (bIncludeTransforms && RefPose.IsValidIndex(i))
		{
			const FTransform& Local = RefPose[i];
			TSharedPtr<FJsonObject> LocalObj = MakeShared<FJsonObject>();
			LocalObj->SetObjectField(TEXT("location"), MCPVec3ToJsonObject(Local.GetLocation()));
			const FRotator LocalRot = Local.Rotator();
			TSharedPtr<FJsonObject> LocalRotObj = MCPRotatorToJsonObject(LocalRot);
			LocalObj->SetObjectField(TEXT("rotation"), LocalRotObj);
			LocalObj->SetObjectField(TEXT("scale"), MCPVec3ToJsonObject(Local.GetScale3D()));
			B->SetObjectField(TEXT("localTransform"), LocalObj);

			B->SetObjectField(TEXT("componentSpaceLocation"), MCPVec3ToJsonObject(CompSpace[i].GetLocation()));
		}
		Bones.Add(MakeShared<FJsonValueObject>(B));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("sourceKind"), SourceKind);
	Result->SetNumberField(TEXT("boneCount"), NumBones);
	Result->SetObjectField(TEXT("scaleSummary"), Summary);
	Result->SetNumberField(TEXT("offset"), First);
	Result->SetNumberField(TEXT("returned"), Bones.Num());
	// A summary-only read pages nothing, so it has no next page to point at.
	if (Last < NumBones && Limit != 0) Result->SetNumberField(TEXT("nextOffset"), Last);
	Result->SetArrayField(TEXT("bones"), Bones);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAssetHandlers::GetMeshBounds(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	// #351: accept SkeletalMesh too - get_mesh_bounds previously errored
	// on SkeletalMesh assets and callers had to fall back to Python
	// (load_asset + get_bounds). Probe StaticMesh first, then SkeletalMesh.
	FBox BoundingBox(ForceInit);
	FString MeshKind;
	if (UStaticMesh* AsStaticMesh = LoadAssetByPath<UStaticMesh>(AssetPath))
	{
		BoundingBox = AsStaticMesh->GetBoundingBox();
		MeshKind = TEXT("StaticMesh");
	}
	else if (USkeletalMesh* AsSkeletalMesh = LoadAssetByPath<USkeletalMesh>(AssetPath))
	{
		const FBoxSphereBounds Bounds = AsSkeletalMesh->GetBounds();
		BoundingBox = FBox(Bounds.Origin - Bounds.BoxExtent, Bounds.Origin + Bounds.BoxExtent);
		MeshKind = TEXT("SkeletalMesh");
	}
	else
	{
		return MCPError(FString::Printf(
			TEXT("Mesh not found at '%s' (tried StaticMesh and SkeletalMesh)"), *AssetPath));
	}

	FVector Min = BoundingBox.Min;
	FVector Max = BoundingBox.Max;
	FVector Extent = BoundingBox.GetExtent();
	FVector Center = BoundingBox.GetCenter();

	TSharedPtr<FJsonObject> MinObj = MCPVec3ToJsonObject(Min);

	TSharedPtr<FJsonObject> MaxObj = MCPVec3ToJsonObject(Max);

	TSharedPtr<FJsonObject> ExtentObj = MCPVec3ToJsonObject(Extent);

	TSharedPtr<FJsonObject> CenterObj = MCPVec3ToJsonObject(Center);

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("meshKind"), MeshKind);
	Result->SetObjectField(TEXT("min"), MinObj);
	Result->SetObjectField(TEXT("max"), MaxObj);
	Result->SetObjectField(TEXT("boxExtent"), ExtentObj);
	Result->SetObjectField(TEXT("boxCenter"), CenterObj);
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// #270: surface AssetImportData->SourceData filenames on imported assets so
// callers can validate legacy imports without dropping to Python. Works for
// any UObject that owns an AssetImportData (StaticMesh, SkeletalMesh, Texture,
// Animation*, etc.) - resolved via reflection on the asset class.
// ---------------------------------------------------------------------------


// ---------------------------------------------------------------------------
// #270: surface AssetImportData->SourceData filenames on imported assets so
// callers can validate legacy imports without dropping to Python. Works for
// any UObject that owns an AssetImportData (StaticMesh, SkeletalMesh, Texture,
// Animation*, etc.) - resolved via reflection on the asset class.
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAssetHandlers::ReadImportSources(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	UObject* Asset = LoadAssetByPath<UObject>(AssetPath);
	if (!Asset)
	{
		return MCPError(FString::Printf(TEXT("Asset not found: %s"), *AssetPath));
	}

	UAssetImportData* ImportData = nullptr;
	if (UStaticMesh* SM = Cast<UStaticMesh>(Asset))
	{
		ImportData = SM->GetAssetImportData();
	}
	else if (USkeletalMesh* SKM = Cast<USkeletalMesh>(Asset))
	{
		ImportData = SKM->GetAssetImportData();
	}
	else
	{
		// Most other importable assets expose an `AssetImportData` UPROPERTY.
		if (FObjectProperty* Prop = CastField<FObjectProperty>(Asset->GetClass()->FindPropertyByName(TEXT("AssetImportData"))))
		{
			ImportData = Cast<UAssetImportData>(Prop->GetObjectPropertyValue_InContainer(Asset));
		}
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), Asset->GetPathName());
	Result->SetStringField(TEXT("assetClass"), Asset->GetClass()->GetName());

	if (!ImportData)
	{
		Result->SetBoolField(TEXT("hasImportData"), false);
		TArray<TSharedPtr<FJsonValue>> Empty;
		Result->SetArrayField(TEXT("sources"), Empty);
		return MCPResult(Result);
	}

	Result->SetBoolField(TEXT("hasImportData"), true);
	TArray<TSharedPtr<FJsonValue>> Sources;
	for (const FAssetImportInfo::FSourceFile& SF : ImportData->SourceData.SourceFiles)
	{
		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("relativeFilename"), SF.RelativeFilename);
		Entry->SetStringField(TEXT("timestamp"), SF.Timestamp.ToString());
		Entry->SetStringField(TEXT("fileHash"), LexToString(SF.FileHash));
		Entry->SetStringField(TEXT("displayLabelName"), SF.DisplayLabelName);
		// Resolve absolute path: SourceFilenames returns the resolved paths in
		// the same order as SourceData.SourceFiles. The internal Resolve method
		// is protected, so we lift the public ExtractFilenames helper instead.
		Sources.Add(MakeShared<FJsonValueObject>(Entry));
	}
	TArray<FString> AbsoluteFilenames;
	ImportData->ExtractFilenames(AbsoluteFilenames);
	for (int32 i = 0; i < Sources.Num() && i < AbsoluteFilenames.Num(); ++i)
	{
		Sources[i]->AsObject()->SetStringField(TEXT("absolutePath"), AbsoluteFilenames[i]);
	}
	Result->SetArrayField(TEXT("sources"), Sources);
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// v1.0.0-rc.3 - #177 get_mesh_collision
// ---------------------------------------------------------------------------


namespace
{
	const TCHAR* MCPCollisionTraceFlagName(ECollisionTraceFlag Flag)
	{
		switch (Flag)
		{
		case CTF_UseDefault:          return TEXT("CTF_UseDefault");
		case CTF_UseSimpleAndComplex: return TEXT("CTF_UseSimpleAndComplex");
		case CTF_UseSimpleAsComplex:  return TEXT("CTF_UseSimpleAsComplex");
		case CTF_UseComplexAsSimple:  return TEXT("CTF_UseComplexAsSimple");
		default:                      return TEXT("Unknown");
		}
	}

	/** The trace flag a caller named, with or without the CTF_ prefix. False for a name that is none of the four. */
	bool MCPParseCollisionTraceFlag(const FString& Spec, ECollisionTraceFlag& Out)
	{
		FString Name = Spec.TrimStartAndEnd();
		Name.RemoveFromStart(TEXT("CTF_"), ESearchCase::IgnoreCase);
		if (Name.Equals(TEXT("UseDefault"), ESearchCase::IgnoreCase))          { Out = CTF_UseDefault; return true; }
		if (Name.Equals(TEXT("UseSimpleAndComplex"), ESearchCase::IgnoreCase)) { Out = CTF_UseSimpleAndComplex; return true; }
		if (Name.Equals(TEXT("UseSimpleAsComplex"), ESearchCase::IgnoreCase))  { Out = CTF_UseSimpleAsComplex; return true; }
		if (Name.Equals(TEXT("UseComplexAsSimple"), ESearchCase::IgnoreCase))  { Out = CTF_UseComplexAsSimple; return true; }
		return false;
	}

	/** Every box, sphere and capsule on a body setup, in the shapes[] form set_mesh_simple_collision takes, so a read
	 *  can be handed straight back as a write. Boxes first, then spheres, then capsules. */
	TArray<TSharedPtr<FJsonValue>> MCPSimpleCollisionShapesToJson(const FKAggregateGeom& Geom)
	{
		TArray<TSharedPtr<FJsonValue>> Shapes;
		for (const FKBoxElem& Box : Geom.BoxElems)
		{
			TSharedPtr<FJsonObject> Shape = MakeShared<FJsonObject>();
			Shape->SetStringField(TEXT("type"), TEXT("box"));
			Shape->SetObjectField(TEXT("center"), MCPVec3ToJsonObject(Box.Center));
			Shape->SetObjectField(TEXT("rotation"), MCPRotatorToJsonObject(Box.Rotation));
			Shape->SetObjectField(TEXT("extent"), MCPVec3ToJsonObject(FVector(Box.X, Box.Y, Box.Z)));
			Shapes.Add(MakeShared<FJsonValueObject>(Shape));
		}
		for (const FKSphereElem& Sphere : Geom.SphereElems)
		{
			TSharedPtr<FJsonObject> Shape = MakeShared<FJsonObject>();
			Shape->SetStringField(TEXT("type"), TEXT("sphere"));
			Shape->SetObjectField(TEXT("center"), MCPVec3ToJsonObject(Sphere.Center));
			Shape->SetNumberField(TEXT("radius"), Sphere.Radius);
			Shapes.Add(MakeShared<FJsonValueObject>(Shape));
		}
		for (const FKSphylElem& Capsule : Geom.SphylElems)
		{
			TSharedPtr<FJsonObject> Shape = MakeShared<FJsonObject>();
			Shape->SetStringField(TEXT("type"), TEXT("capsule"));
			Shape->SetObjectField(TEXT("center"), MCPVec3ToJsonObject(Capsule.Center));
			Shape->SetObjectField(TEXT("rotation"), MCPRotatorToJsonObject(Capsule.Rotation));
			Shape->SetNumberField(TEXT("radius"), Capsule.Radius);
			Shape->SetNumberField(TEXT("length"), Capsule.Length);
			Shapes.Add(MakeShared<FJsonValueObject>(Shape));
		}
		return Shapes;
	}

	/** Elements the shapes[] form cannot express: convex hulls, tapered capsules, level sets. */
	int32 MCPSimpleCollisionOtherCount(const FKAggregateGeom& Geom)
	{
		return Geom.GetElementCount() - Geom.BoxElems.Num() - Geom.SphereElems.Num() - Geom.SphylElems.Num();
	}

	/** The boxes, spheres and capsules to fixed precision, in the order MCPSimpleCollisionShapesToJson lists them.
	 *  Equal strings mean the primitive shapes are the same to a hundredth of a centimetre or degree. */
	FString MCPSimpleCollisionSignature(const FKAggregateGeom& Geom)
	{
		FString Out;
		for (const FKBoxElem& Box : Geom.BoxElems)
		{
			Out += FString::Printf(TEXT("box(%.2f,%.2f,%.2f|%.2f,%.2f,%.2f|%.2f,%.2f,%.2f) "),
				Box.Center.X, Box.Center.Y, Box.Center.Z, Box.Rotation.Pitch, Box.Rotation.Yaw, Box.Rotation.Roll,
				(double)Box.X, (double)Box.Y, (double)Box.Z);
		}
		for (const FKSphereElem& Sphere : Geom.SphereElems)
		{
			Out += FString::Printf(TEXT("sphere(%.2f,%.2f,%.2f|%.2f) "),
				Sphere.Center.X, Sphere.Center.Y, Sphere.Center.Z, (double)Sphere.Radius);
		}
		for (const FKSphylElem& Capsule : Geom.SphylElems)
		{
			Out += FString::Printf(TEXT("capsule(%.2f,%.2f,%.2f|%.2f,%.2f,%.2f|%.2f,%.2f) "),
				Capsule.Center.X, Capsule.Center.Y, Capsule.Center.Z,
				Capsule.Rotation.Pitch, Capsule.Rotation.Yaw, Capsule.Rotation.Roll,
				(double)Capsule.Radius, (double)Capsule.Length);
		}
		return Out;
	}

	TSharedPtr<FJsonObject> MCPSimpleCollisionCounts(const FKAggregateGeom& Geom)
	{
		TSharedPtr<FJsonObject> Counts = MakeShared<FJsonObject>();
		Counts->SetNumberField(TEXT("box"), Geom.BoxElems.Num());
		Counts->SetNumberField(TEXT("sphere"), Geom.SphereElems.Num());
		Counts->SetNumberField(TEXT("capsule"), Geom.SphylElems.Num());
		Counts->SetNumberField(TEXT("convex"), Geom.ConvexElems.Num());
		Counts->SetNumberField(TEXT("other"), MCPSimpleCollisionOtherCount(Geom) - Geom.ConvexElems.Num());
		return Counts;
	}

	/** Parse shapes[] into the primitives to add, refusing the first entry that is not a complete shape. A field
	 *  that does not belong to the shape's type is refused rather than ignored, so a sphere sent an extent does
	 *  not come back as a different sphere than the caller meant. */
	bool MCPParseSimpleCollisionShapes(const TArray<TSharedPtr<FJsonValue>>& Values, FKAggregateGeom& Out, FString& OutError)
	{
		for (int32 Index = 0; Index < Values.Num(); ++Index)
		{
			const TSharedPtr<FJsonObject> Shape = Values[Index].IsValid() ? Values[Index]->AsObject() : nullptr;
			const FString At = FString::Printf(TEXT("shapes[%d]"), Index);
			if (!Shape.IsValid())
			{
				OutError = FString::Printf(TEXT("%s is not an object."), *At);
				return false;
			}
			FString Type;
			Shape->TryGetStringField(TEXT("type"), Type);
			Type = Type.ToLower();
			if (Type != TEXT("box") && Type != TEXT("sphere") && Type != TEXT("capsule"))
			{
				OutError = FString::Printf(TEXT("%s.type must be box, sphere or capsule, not '%s'."), *At, *Type);
				return false;
			}

			FVector Center = FVector::ZeroVector;
			const TSharedPtr<FJsonObject>* CenterObject = nullptr;
			if (!Shape->TryGetObjectField(TEXT("center"), CenterObject) || !CenterObject || !ReadVec3FieldsStrict(*CenterObject, Center))
			{
				OutError = FString::Printf(TEXT("%s.center is required as {x, y, z}."), *At);
				return false;
			}

			FRotator Rotation = FRotator::ZeroRotator;
			const TSharedPtr<FJsonObject>* RotationObject = nullptr;
			if (Shape->TryGetObjectField(TEXT("rotation"), RotationObject) && RotationObject)
			{
				if (Type == TEXT("sphere"))
				{
					OutError = FString::Printf(TEXT("%s is a sphere, which has no rotation."), *At);
					return false;
				}
				if (!ReadRotatorFieldsStrict(*RotationObject, Rotation))
				{
					OutError = FString::Printf(TEXT("%s.rotation must be {pitch, yaw, roll}."), *At);
					return false;
				}
			}

			const bool bHasExtent = Shape->HasField(TEXT("extent"));
			double Radius = 0.0;
			const bool bHasRadius = Shape->TryGetNumberField(TEXT("radius"), Radius);
			double Length = 0.0;
			const bool bHasLength = Shape->TryGetNumberField(TEXT("length"), Length);

			if (Type == TEXT("box"))
			{
				if (bHasRadius || bHasLength)
				{
					OutError = FString::Printf(TEXT("%s is a box: give it extent, not radius or length."), *At);
					return false;
				}
				FVector Extent = FVector::ZeroVector;
				const TSharedPtr<FJsonObject>* ExtentObject = nullptr;
				if (!Shape->TryGetObjectField(TEXT("extent"), ExtentObject) || !ExtentObject || !ReadVec3FieldsStrict(*ExtentObject, Extent))
				{
					OutError = FString::Printf(TEXT("%s.extent is required for a box as {x, y, z}, the full lengths along each axis."), *At);
					return false;
				}
				if (Extent.X <= 0.0 || Extent.Y <= 0.0 || Extent.Z <= 0.0)
				{
					OutError = FString::Printf(TEXT("%s.extent must be positive on every axis."), *At);
					return false;
				}
				FKBoxElem Box;
				Box.Center = Center;
				Box.Rotation = Rotation;
				Box.X = static_cast<decltype(Box.X)>(Extent.X);
				Box.Y = static_cast<decltype(Box.Y)>(Extent.Y);
				Box.Z = static_cast<decltype(Box.Z)>(Extent.Z);
				Out.BoxElems.Add(Box);
				continue;
			}

			if (bHasExtent)
			{
				OutError = FString::Printf(TEXT("%s is a %s: extent is for boxes only."), *At, *Type);
				return false;
			}
			if (!bHasRadius || Radius <= 0.0)
			{
				OutError = FString::Printf(TEXT("%s.radius is required and must be positive."), *At);
				return false;
			}

			if (Type == TEXT("sphere"))
			{
				if (bHasLength)
				{
					OutError = FString::Printf(TEXT("%s is a sphere: length is for capsules only."), *At);
					return false;
				}
				FKSphereElem Sphere;
				Sphere.Center = Center;
				Sphere.Radius = static_cast<decltype(Sphere.Radius)>(Radius);
				Out.SphereElems.Add(Sphere);
				continue;
			}

			if (!bHasLength || Length < 0.0)
			{
				OutError = FString::Printf(TEXT("%s.length is required for a capsule and must not be negative."), *At);
				return false;
			}
			FKSphylElem Capsule;
			Capsule.Center = Center;
			Capsule.Rotation = Rotation;
			Capsule.Radius = static_cast<decltype(Capsule.Radius)>(Radius);
			Capsule.Length = static_cast<decltype(Capsule.Length)>(Length);
			Out.SphylElems.Add(Capsule);
		}
		return true;
	}
}

// ---------------------------------------------------------------------------
// v1.0.0-rc.3 - #177 get_mesh_collision
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAssetHandlers::GetMeshCollision(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	REQUIRE_ASSET(UStaticMesh, Mesh, AssetPath);

	UBodySetup* BodySetup = Mesh->GetBodySetup();
	if (!BodySetup)
	{
		return MCPError(FString::Printf(TEXT("No BodySetup found on mesh: %s"), *AssetPath));
	}

	const FString TraceFlag = MCPCollisionTraceFlagName(BodySetup->CollisionTraceFlag);

	const FKAggregateGeom& AggGeom = BodySetup->AggGeom;

	int32 NumConvex  = AggGeom.ConvexElems.Num();
	int32 NumBox     = AggGeom.BoxElems.Num();
	int32 NumSphere  = AggGeom.SphereElems.Num();
	int32 NumSphyl   = AggGeom.SphylElems.Num();

	bool bHasSimple = (NumConvex + NumBox + NumSphere + NumSphyl) > 0;

	// Complex collision is available when the trace flag allows it
	bool bHasComplex = (BodySetup->CollisionTraceFlag == CTF_UseDefault
		|| BodySetup->CollisionTraceFlag == CTF_UseSimpleAndComplex
		|| BodySetup->CollisionTraceFlag == CTF_UseComplexAsSimple);

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("collisionTraceFlag"), TraceFlag);
	Result->SetBoolField(TEXT("hasSimpleCollision"), bHasSimple);
	Result->SetBoolField(TEXT("hasComplexCollision"), bHasComplex);
	Result->SetNumberField(TEXT("numConvexElems"), NumConvex);
	Result->SetNumberField(TEXT("numBoxElems"), NumBox);
	Result->SetNumberField(TEXT("numSphereElems"), NumSphere);
	Result->SetNumberField(TEXT("numSphylElems"), NumSphyl);
	// The boxes, spheres and capsules in the form set_mesh_simple_collision
	// takes, and the GUID a SplineMeshComponent compares to decide whether its
	// copy of this collision is stale.
	Result->SetArrayField(TEXT("shapes"), MCPSimpleCollisionShapesToJson(AggGeom));
	Result->SetStringField(TEXT("bodySetupGuid"), BodySetup->BodySetupGuid.ToString(EGuidFormats::DigitsWithHyphens));

	// NavCollision info (#167)
	Result->SetBoolField(TEXT("bCanEverAffectNavigation"), Mesh->bHasNavigationData);
	if (Mesh->GetNavCollision())
	{
		Result->SetBoolField(TEXT("hasNavCollision"), true);
		Result->SetBoolField(TEXT("bIsDynamicObstacle"), Mesh->GetNavCollision()->IsDynamicObstacle());
	}
	else
	{
		Result->SetBoolField(TEXT("hasNavCollision"), false);
	}

	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// asset(set_mesh_simple_collision)
//
// Write a StaticMesh's simple collision from explicit dimensions: the half
// asset(generate_mesh_collision) cannot do, since that one derives shapes from
// the mesh. Before this a caller had to write AggGeom through execute_python.
//
// The write follows the editor's own collision tools (StaticMeshEditorSubsystem
// and GeomFitUtils): Modify the body setup, write AggGeom, InvalidatePhysicsData
// for a new BodySetupGuid, rebuild the cooked shapes, PostEditChange the mesh,
// and recreate the physics state of every component using it.
//
// The GUID is the step a direct AggGeom write misses. A SplineMeshComponent
// keeps its own deformed copy of the mesh's body setup and rebuilds it in
// OnCreatePhysicsState only when the GUID it cached differs from the mesh's, so
// with the GUID unchanged every spline user keeps the old collision.
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAssetHandlers::SetMeshSimpleCollision(const TSharedPtr<FJsonObject>& Params)
{
	MCP_CHECK_GAME_THREAD();
	// Every parameter is read before a check below can refuse (#1057).
	MCPReadParamsAhead(Params, {
		TEXT("assetPath"), TEXT("shapes"), TEXT("replace"), TEXT("collisionTraceFlag"), TEXT("save"), TEXT("dryRun") });

	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	const TArray<TSharedPtr<FJsonValue>>* ShapeValues = nullptr;
	if (!TryGetArrayParam(Params, TEXT("shapes"), ShapeValues) || !ShapeValues)
	{
		return MCPError(TEXT("'shapes' is required: an array of {type, center, ...}. An empty array with replace=true removes every simple shape."));
	}
	const bool bReplace = OptionalBool(Params, TEXT("replace"), true);
	const FString TraceFlagSpec = OptionalString(Params, TEXT("collisionTraceFlag"));
	const bool bSave = OptionalBool(Params, TEXT("save"), true);
	const bool bDryRun = OptionalBool(Params, TEXT("dryRun"), false);

	constexpr int32 MaxShapes = 256;
	if (ShapeValues->Num() > MaxShapes)
	{
		return MCPError(FString::Printf(TEXT("%d shapes is over the limit of %d. Nothing was changed."), ShapeValues->Num(), MaxShapes));
	}
	FKAggregateGeom Requested;
	FString ShapeError;
	if (!MCPParseSimpleCollisionShapes(*ShapeValues, Requested, ShapeError))
	{
		return MCPError(ShapeError + TEXT(" Nothing was changed."));
	}
	ECollisionTraceFlag RequestedTraceFlag = CTF_UseDefault;
	const bool bSetTraceFlag = !TraceFlagSpec.IsEmpty();
	if (bSetTraceFlag && !MCPParseCollisionTraceFlag(TraceFlagSpec, RequestedTraceFlag))
	{
		return MCPError(FString::Printf(
			TEXT("Unknown collisionTraceFlag '%s'. Use UseDefault, UseSimpleAndComplex, UseSimpleAsComplex or UseComplexAsSimple. Nothing was changed."),
			*TraceFlagSpec));
	}

	if (MCPIsProtectedAssetPath(AssetPath)) return MCPProtectedPathError(AssetPath);
	UObject* AssetObject = MCPLoadAssetObject(AssetPath);
	UStaticMesh* Mesh = Cast<UStaticMesh>(AssetObject);
	if (!Mesh)
	{
		return AssetObject
			? MCPAssetWrongTypeError(AssetPath, AssetObject, TEXT("StaticMesh"))
			: MCPAssetNotFoundError(AssetPath, TEXT("Mesh"));
	}
	// A read-only or protected package is refused before the body setup is touched (#932).
	if (bSave && !bDryRun)
	{
		if (auto Blocked = MCPAssetWriteBlockedError(Mesh, AssetPath, TEXT("set this mesh's collision"))) return Blocked;
	}

	UBodySetup* Setup = Mesh->GetBodySetup();
	const FKAggregateGeom EmptyGeom;
	const FKAggregateGeom& Previous = Setup ? Setup->AggGeom : EmptyGeom;
	const TArray<TSharedPtr<FJsonValue>> PreviousShapes = MCPSimpleCollisionShapesToJson(Previous);
	const TSharedPtr<FJsonObject> PreviousCounts = MCPSimpleCollisionCounts(Previous);
	const int32 PreviousShapeCount = Previous.GetElementCount();
	const int32 PreviousOtherCount = MCPSimpleCollisionOtherCount(Previous);
	const FString PreviousSignature = MCPSimpleCollisionSignature(Previous);
	const ECollisionTraceFlag PreviousTraceFlag = Setup ? Setup->CollisionTraceFlag.GetValue() : CTF_UseDefault;
	const FString PreviousGuid = Setup ? Setup->BodySetupGuid.ToString(EGuidFormats::DigitsWithHyphens) : FString();

	const int32 RequestedCount = Requested.GetElementCount();
	const bool bTraceFlagChanges = bSetTraceFlag && RequestedTraceFlag != PreviousTraceFlag;
	// Replacing with exactly the primitives already there, and nothing else
	// present, writes the collision that is already on the mesh.
	const bool bShapesChange = bReplace
		? (PreviousOtherCount > 0 || MCPSimpleCollisionSignature(Requested) != PreviousSignature)
		: RequestedCount > 0;
	const bool bChanges = bShapesChange || bTraceFlagChanges;

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetBoolField(TEXT("replace"), bReplace);
	Result->SetNumberField(TEXT("previousShapeCount"), PreviousShapeCount);
	Result->SetObjectField(TEXT("previousCounts"), PreviousCounts);
	Result->SetArrayField(TEXT("previousShapes"), PreviousShapes);
	Result->SetStringField(TEXT("previousCollisionTraceFlag"), MCPCollisionTraceFlagName(PreviousTraceFlag));
	Result->SetStringField(TEXT("previousBodySetupGuid"), PreviousGuid);
	Result->SetStringField(TEXT("splineMeshNote"),
		TEXT("A SplineMeshComponent keeps its own copy of this collision and rebuilds it only when the mesh's BodySetupGuid ")
		TEXT("differs from the one it cached. This action changes the GUID and recreates the physics state of every loaded ")
		TEXT("component using the mesh, so loaded spline copies are rebuilt in memory; their actor packages are not saved. ")
		TEXT("level(resave_mesh_users) rebuilds and saves them."));

	if (!bChanges)
	{
		MCPSetExisted(Result);
		Result->SetBoolField(TEXT("changed"), false);
		Result->SetNumberField(TEXT("shapeCount"), PreviousShapeCount);
		Result->SetArrayField(TEXT("shapes"), PreviousShapes);
		Result->SetStringField(TEXT("collisionTraceFlag"), MCPCollisionTraceFlagName(PreviousTraceFlag));
		Result->SetStringField(TEXT("bodySetupGuid"), PreviousGuid);
		Result->SetBoolField(TEXT("guidChanged"), false);
		Result->SetBoolField(TEXT("saved"), false);
		Result->SetStringField(TEXT("unchangedReason"), FString::Printf(
			TEXT("'%s' already carries these shapes and trace flag, so nothing was written."), *AssetPath));
		return MCPResult(Result);
	}

	if (bDryRun)
	{
		Result->SetBoolField(TEXT("dryRun"), true);
		Result->SetBoolField(TEXT("changed"), false);
		Result->SetBoolField(TEXT("wouldChange"), true);
		Result->SetNumberField(TEXT("wouldShapeCount"), (bReplace ? 0 : PreviousShapeCount) + RequestedCount);
		Result->SetArrayField(TEXT("requestedShapes"), MCPSimpleCollisionShapesToJson(Requested));
		Result->SetStringField(TEXT("wouldCollisionTraceFlag"),
			MCPCollisionTraceFlagName(bSetTraceFlag ? RequestedTraceFlag : PreviousTraceFlag));
		return MCPResult(Result);
	}

	if (!Setup)
	{
		Mesh->CreateBodySetup();
		Setup = Mesh->GetBodySetup();
		if (!Setup)
		{
			return MCPError(FString::Printf(TEXT("'%s' has no body setup and one could not be created. Nothing was changed."), *AssetPath));
		}
	}

	Mesh->Modify();
	Setup->Modify();
	if (bReplace)
	{
		Setup->AggGeom.EmptyElements();
	}
	Setup->AggGeom.BoxElems.Append(Requested.BoxElems);
	Setup->AggGeom.SphereElems.Append(Requested.SphereElems);
	Setup->AggGeom.SphylElems.Append(Requested.SphylElems);
	if (bSetTraceFlag)
	{
		Setup->CollisionTraceFlag = RequestedTraceFlag;
	}
	// A new BodySetupGuid and the cooked data flushed, then the shapes rebuilt.
	Setup->InvalidatePhysicsData();
	Setup->CreatePhysicsMeshes();

	// What the editor's collision tools set, so a reimport keeps hand-authored
	// collision. Written through reflection, as it is an editor-facing flag.
	bool bMarkedCustomized = false;
	if (FBoolProperty* Customized = FindFProperty<FBoolProperty>(UStaticMesh::StaticClass(), TEXT("bCustomizedCollision")))
	{
		Customized->SetPropertyValue_InContainer(Mesh, true);
		bMarkedCustomized = true;
	}

	// The StaticMeshEditorSubsystem path: rebuild the mesh so its render and
	// navigation state follow the new collision.
	Mesh->PostEditChange();
	Mesh->MarkPackageDirty();

	// What GeomFitUtils' RefreshCollisionChange does for the editor's tools:
	// rebuild the body of every component already simulating this mesh. On a
	// SplineMeshComponent the rebuild sees the new GUID and recreates its copy.
	int32 ComponentsRefreshed = 0;
	int32 SplineComponentsRefreshed = 0;
	for (TObjectIterator<UStaticMeshComponent> It; It; ++It)
	{
		UStaticMeshComponent* Component = *It;
		if (!IsValid(Component) || Component->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject)) continue;
		if (Component->GetStaticMesh() != Mesh || !Component->IsPhysicsStateCreated()) continue;
		Component->RecreatePhysicsState();
		++ComponentsRefreshed;
		if (Component->IsA<USplineMeshComponent>()) ++SplineComponentsRefreshed;
	}

	UBodySetup* NewSetup = Mesh->GetBodySetup();
	const FKAggregateGeom& Written = NewSetup ? NewSetup->AggGeom : EmptyGeom;
	const FString NewGuid = NewSetup ? NewSetup->BodySetupGuid.ToString(EGuidFormats::DigitsWithHyphens) : FString();

	MCPSetUpdated(Result);
	Result->SetBoolField(TEXT("changed"), true);
	Result->SetNumberField(TEXT("shapeCount"), Written.GetElementCount());
	Result->SetObjectField(TEXT("counts"), MCPSimpleCollisionCounts(Written));
	Result->SetArrayField(TEXT("shapes"), MCPSimpleCollisionShapesToJson(Written));
	Result->SetStringField(TEXT("collisionTraceFlag"),
		MCPCollisionTraceFlagName(NewSetup ? NewSetup->CollisionTraceFlag.GetValue() : CTF_UseDefault));
	Result->SetStringField(TEXT("bodySetupGuid"), NewGuid);
	Result->SetBoolField(TEXT("guidChanged"), NewGuid != PreviousGuid);
	Result->SetBoolField(TEXT("markedCustomized"), bMarkedCustomized);
	Result->SetNumberField(TEXT("componentsRefreshed"), ComponentsRefreshed);
	Result->SetNumberField(TEXT("splineMeshComponentsRefreshed"), SplineComponentsRefreshed);

	if (bSave)
	{
		FString SaveReason;
		const bool bSaved = SaveAssetPackageChecked(Mesh, SaveReason);
		MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveReason);
		Result->SetBoolField(TEXT("persisted"), bSaved);
	}
	else
	{
		Result->SetBoolField(TEXT("saved"), false);
		Result->SetBoolField(TEXT("persisted"), false);
	}
	UPackage* Package = Mesh->GetOutermost();
	Result->SetBoolField(TEXT("packageDirty"), Package && Package->IsDirty());

	if (PreviousOtherCount > 0)
	{
		MCPSetNoRollback(Result, FString::Printf(
			TEXT("'%s' carried %d convex hull, tapered capsule or level set element(s) beside its boxes, spheres and capsules. ")
				TEXT("shapes[] has no form for those, so set_mesh_simple_collision cannot put them back, and no other action ")
				TEXT("restores an exact hull. asset(generate_mesh_collision) rebuilds hulls from the mesh, which is a new answer rather than the old one."),
			*AssetPath, PreviousOtherCount));
	}
	else
	{
		// Self-inverse: the previous primitives, written as a replacement, with
		// the previous trace flag and the original call's save choice.
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), AssetPath);
		Payload->SetArrayField(TEXT("shapes"), PreviousShapes);
		Payload->SetBoolField(TEXT("replace"), true);
		Payload->SetStringField(TEXT("collisionTraceFlag"), MCPCollisionTraceFlagName(PreviousTraceFlag));
		Payload->SetBoolField(TEXT("save"), bSave);
		MCPSetRollback(Result, TEXT("set_mesh_simple_collision"), Payload);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("The inverse writes the previous boxes, spheres and capsules and trace flag back. It produces a new BodySetupGuid ")
			TEXT("rather than the old one, and leaves the mesh marked as customized collision."));
	}

	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// v1.0.0-rc.5 - #167 set_mesh_nav
// ---------------------------------------------------------------------------


// ---------------------------------------------------------------------------
// v1.0.0-rc.5 - #167 set_mesh_nav
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAssetHandlers::SetMeshNav(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	// Every parameter is read before anything can fail (#1057).
	bool bHasNavData = false;
	const bool bSetNavData = TryGetBoolParam(Params, TEXT("bHasNavigationData"), bHasNavData);
	bool bClearNavCollision = false;
	const bool bHasClearNavCollision = TryGetBoolParam(Params, TEXT("clearNavCollision"), bClearNavCollision);

	REQUIRE_ASSET(UStaticMesh, Mesh, AssetPath);

	bool bChanged = false;
	const bool bPrevHasNavData = Mesh->bHasNavigationData;

	if (bSetNavData)
	{
		Mesh->bHasNavigationData = bHasNavData;
		bChanged = true;
	}

	bool bClearedNavCollision = false;
	if (bHasClearNavCollision && bClearNavCollision)
	{
		bClearedNavCollision = Mesh->GetNavCollision() != nullptr;
		Mesh->SetNavCollision(nullptr);
		bChanged = true;
	}

	if (!bChanged)
	{
		return MCPError(TEXT("No changes requested. Provide bHasNavigationData and/or clearNavCollision."));
	}

	Mesh->MarkPackageDirty();

	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetBoolField(TEXT("bHasNavigationData"), Mesh->bHasNavigationData);
	Result->SetBoolField(TEXT("hasNavCollision"), Mesh->GetNavCollision() != nullptr);

	// Self-inverse on the flag. clearNavCollision is deliberately absent from
	// the payload: it only ever clears, so replaying it would clear again.
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), AssetPath);
	Payload->SetBoolField(TEXT("bHasNavigationData"), bPrevHasNavData);
	MCPSetRollback(Result, TEXT("set_mesh_nav"), Payload);
	Result->SetBoolField(TEXT("rollbackLossy"), bClearedNavCollision);
	if (bClearedNavCollision)
	{
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("The inverse restores bHasNavigationData. The NavCollision object this call dropped is not restored: nothing ")
			TEXT("in the bridge recreates one, and the engine rebuilds it from the mesh on the next cook or nav build."));
	}
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// v1.0.0-rc.3 - #192 move_folder
// ---------------------------------------------------------------------------

// ─── #595 read_cloth_data ───────────────────────────────────────────
// Read Chaos cloth data on a skeletal mesh: per clothing asset, its configs
// (reflected UPROPERTYs), LOD count, and per-LOD point-weight-map summary
// (name, target, vertex count, min/max) including the MaxDistances mask.
TSharedPtr<FJsonValue> FAssetHandlers::ReadClothData(const TSharedPtr<FJsonObject>& Params)
{
	FString MeshPath;
	if (auto Err = RequireString(Params, TEXT("skeletalMeshPath"), MeshPath)) return Err;
	UObject* Loaded = LoadAssetByPath<UObject>(MeshPath);
	USkeletalMesh* Mesh = Cast<USkeletalMesh>(Loaded);
	if (!Mesh)
	{
		// #2170: a dataflow Chaos Cloth Asset (CA_*) is a skinned asset of its
		// own, not a skeletal mesh with clothing on its sections. Report its
		// LODs rather than "not found" or a count of zero.
		if (USkinnedAsset* Skinned = Cast<USkinnedAsset>(Loaded))
		{
			const int32 LodCount = MCPCloth::SkinnedAssetLodCount(Skinned);
			auto Result = MCPSuccess();
			Result->SetStringField(TEXT("assetPath"), Skinned->GetPathName());
			Result->SetStringField(TEXT("className"), Skinned->GetClass()->GetName());
			Result->SetStringField(TEXT("assetKind"), TEXT("chaosClothAsset"));
			Result->SetNumberField(TEXT("lodCount"), LodCount);
			Result->SetNumberField(TEXT("clothingAssetCount"), 0);
			Result->SetArrayField(TEXT("clothingAssets"), TArray<TSharedPtr<FJsonValue>>());
			Result->SetArrayField(TEXT("sections"), TArray<TSharedPtr<FJsonValue>>());
			Result->SetStringField(TEXT("note"), FString::Printf(
				TEXT("%s is a %s, not a skeletal mesh: its cloth LODs come from its Dataflow graph and it simulates on a Chaos Cloth Component rather than on a mesh section. lodCount is the LOD count the graph produced; 0 means the graph has not produced any yet."),
				*Skinned->GetName(), *Skinned->GetClass()->GetName()));
			return MCPResult(Result);
		}
		return MCPError(FString::Printf(TEXT("SkeletalMesh not found: %s"), *MeshPath));
	}

	// #1139: a clothing asset only simulates on a render section whose
	// ClothingData names it, so report every section's binding.
	TArray<TSharedPtr<FJsonValue>> Sections;
	TMap<FGuid, TArray<TSharedPtr<FJsonValue>>> BindingsByGuid;
	if (const FSkeletalMeshModel* Model = Mesh->GetImportedModel())
	{
		for (int32 LodIdx = 0; LodIdx < Model->LODModels.Num(); ++LodIdx)
		{
			const FSkeletalMeshLODModel& LodModel = Model->LODModels[LodIdx];
			for (int32 SectionIdx = 0; SectionIdx < LodModel.Sections.Num(); ++SectionIdx)
			{
				const FSkelMeshSection& Section = LodModel.Sections[SectionIdx];
				TSharedPtr<FJsonObject> SObj = MakeShared<FJsonObject>();
				SObj->SetNumberField(TEXT("lodIndex"), LodIdx);
				SObj->SetNumberField(TEXT("sectionIndex"), SectionIdx);
				SObj->SetNumberField(TEXT("materialIndex"), Section.MaterialIndex);
				SObj->SetBoolField(TEXT("disabled"), Section.bDisabled);
				const bool bBound = Section.ClothingData.IsValid();
				SObj->SetBoolField(TEXT("usesCloth"), bBound);
				if (bBound)
				{
					UClothingAssetBase* BoundAsset = Mesh->GetClothingAsset(Section.ClothingData.AssetGuid);
					if (BoundAsset) SObj->SetStringField(TEXT("clothingAsset"), BoundAsset->GetName());
					else SObj->SetField(TEXT("clothingAsset"), MakeShared<FJsonValueNull>());
					SObj->SetNumberField(TEXT("assetLodIndex"), Section.ClothingData.AssetLodIndex);

					TSharedPtr<FJsonObject> Binding = MakeShared<FJsonObject>();
					Binding->SetNumberField(TEXT("lodIndex"), LodIdx);
					Binding->SetNumberField(TEXT("sectionIndex"), SectionIdx);
					Binding->SetNumberField(TEXT("assetLodIndex"), Section.ClothingData.AssetLodIndex);
					BindingsByGuid.FindOrAdd(Section.ClothingData.AssetGuid).Add(MakeShared<FJsonValueObject>(Binding));
				}
				else
				{
					SObj->SetField(TEXT("clothingAsset"), MakeShared<FJsonValueNull>());
				}
				Sections.Add(MakeShared<FJsonValueObject>(SObj));
			}
		}
	}

	TArray<TSharedPtr<FJsonValue>> Assets;
	TArray<TSharedPtr<FJsonValue>> Unbound;
	for (UClothingAssetBase* Base : Mesh->GetMeshClothingAssets())
	{
		if (!Base) continue;
		UClothingAssetCommon* Cloth = Cast<UClothingAssetCommon>(Base);
		if (!Cloth)
		{
			// #2170: clothing made from a dataflow Chaos Cloth Asset is not a
			// UClothingAssetCommon. It used to be skipped, so the mesh read as
			// having no clothing at all; report what the base class can say.
			TSharedPtr<FJsonObject> AObj = MakeShared<FJsonObject>();
			AObj->SetStringField(TEXT("name"), Base->GetName());
			AObj->SetStringField(TEXT("className"), Base->GetClass()->GetName());
			AObj->SetNumberField(TEXT("lodCount"), MCPCloth::ClothingLodCount(Base));
#if UE_MCP_HAS_5_8_API
			if (const USkinnedAsset* Source = Base->GetSkinnedAssetDependency()) AObj->SetStringField(TEXT("sourceAsset"), Source->GetPathName());
#endif
			const TArray<TSharedPtr<FJsonValue>>* Bindings = BindingsByGuid.Find(Base->GetAssetGuid());
			AObj->SetArrayField(TEXT("boundSections"), Bindings ? *Bindings : TArray<TSharedPtr<FJsonValue>>());
			AObj->SetBoolField(TEXT("bound"), Bindings && Bindings->Num() > 0);
			AObj->SetBoolField(TEXT("editable"), false);
			AObj->SetStringField(TEXT("note"), TEXT("Dataflow-backed clothing: its configs and weight maps live in the source Chaos Cloth Asset's Dataflow graph, so set_cloth_config and set_cloth_weight_map cannot edit it here."));
			if (!Bindings || Bindings->Num() == 0) Unbound.Add(MakeShared<FJsonValueString>(Base->GetName()));
			Assets.Add(MakeShared<FJsonValueObject>(AObj));
			continue;
		}

		TSharedPtr<FJsonObject> AObj = MakeShared<FJsonObject>();
		AObj->SetStringField(TEXT("name"), Cloth->GetName());
		AObj->SetStringField(TEXT("className"), Cloth->GetClass()->GetName());
		AObj->SetNumberField(TEXT("lodCount"), Cloth->LodData.Num());
		AObj->SetBoolField(TEXT("editable"), true);
		const TArray<TSharedPtr<FJsonValue>>* Bindings = BindingsByGuid.Find(Cloth->GetAssetGuid());
		AObj->SetArrayField(TEXT("boundSections"), Bindings ? *Bindings : TArray<TSharedPtr<FJsonValue>>());
		AObj->SetBoolField(TEXT("bound"), Bindings && Bindings->Num() > 0);
		if (!Bindings || Bindings->Num() == 0) Unbound.Add(MakeShared<FJsonValueString>(Cloth->GetName()));
		// #2169: LodMap[meshLod] is the clothing LOD the engine thinks that mesh
		// LOD is bound to. An entry that is not -1 on a mesh LOD where no
		// section names the asset is stale, and makes a later bind fail.
		AObj->SetArrayField(TEXT("lodMap"), MCPCloth::LodMapToJson(Cloth));

		// Configs (each a UClothConfigBase subclass) - dump editable UPROPERTYs.
		TSharedPtr<FJsonObject> Configs = MakeShared<FJsonObject>();
		for (const TPair<FName, TObjectPtr<UClothConfigBase>>& CfgPair : Cloth->ClothConfigs)
		{
			UClothConfigBase* Cfg = CfgPair.Value;
			if (!Cfg) continue;
			TSharedPtr<FJsonObject> Props = MakeShared<FJsonObject>();
			for (TFieldIterator<FProperty> It(Cfg->GetClass()); It; ++It)
			{
				FProperty* Prop = *It;
				if (!Prop->HasAnyPropertyFlags(CPF_Edit)) continue;
				FString ValueStr;
				Prop->ExportTextItem_Direct(ValueStr, Prop->ContainerPtrToValuePtr<void>(Cfg), nullptr, Cfg, PPF_None);
				Props->SetStringField(Prop->GetName(), ValueStr);
			}
			Configs->SetObjectField(CfgPair.Key.ToString(), Props);
		}
		AObj->SetObjectField(TEXT("configs"), Configs);

		// LOD data + point weight maps (MaxDistances etc.).
		TArray<TSharedPtr<FJsonValue>> Lods;
		for (int32 LodIdx = 0; LodIdx < Cloth->LodData.Num(); ++LodIdx)
		{
			const FClothLODDataCommon& Lod = Cloth->LodData[LodIdx];
			TSharedPtr<FJsonObject> LObj = MakeShared<FJsonObject>();
			LObj->SetNumberField(TEXT("lod"), LodIdx);
			LObj->SetNumberField(TEXT("numVertices"), Lod.PhysicalMeshData.Vertices.Num());

			TArray<TSharedPtr<FJsonValue>> Masks;
			for (const FPointWeightMap& Map : Lod.PointWeightMaps)
			{
				TSharedPtr<FJsonObject> MObj = MakeShared<FJsonObject>();
				MObj->SetStringField(TEXT("name"), Map.Name.ToString());
				MObj->SetNumberField(TEXT("target"), Map.CurrentTarget);
				MObj->SetNumberField(TEXT("valueCount"), Map.Values.Num());
				float MinV = TNumericLimits<float>::Max(), MaxV = -TNumericLimits<float>::Max();
				for (float V : Map.Values) { MinV = FMath::Min(MinV, V); MaxV = FMath::Max(MaxV, V); }
				if (Map.Values.Num() > 0) { MObj->SetNumberField(TEXT("min"), MinV); MObj->SetNumberField(TEXT("max"), MaxV); }
				Masks.Add(MakeShared<FJsonValueObject>(MObj));
			}
			LObj->SetArrayField(TEXT("pointWeightMaps"), Masks);
			Lods.Add(MakeShared<FJsonValueObject>(LObj));
		}
		AObj->SetArrayField(TEXT("lods"), Lods);
		Assets.Add(MakeShared<FJsonValueObject>(AObj));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("skeletalMesh"), Mesh->GetPathName());
	Result->SetNumberField(TEXT("clothingAssetCount"), Assets.Num());
	Result->SetArrayField(TEXT("clothingAssets"), Assets);
	Result->SetArrayField(TEXT("sections"), Sections);
	Result->SetArrayField(TEXT("unboundClothingAssets"), Unbound);
	if (Unbound.Num() > 0)
	{
		Result->SetStringField(TEXT("note"), TEXT("A clothing asset bound to no section never simulates. Bind it with asset(bind_cloth_to_section)."));
	}
	return MCPResult(Result);
}

// ─── #1139 bind_cloth_to_section ────────────────────────────────────
// Apply a clothing asset to one render section, the way the skeletal mesh
// editor's section clothing dropdown does. Whatever the section held is
// unbound first, a stale LodMap entry is cleared, and the section is read back:
// a bind that did not take is an error, not a success (#2169).
TSharedPtr<FJsonValue> FAssetHandlers::BindClothToSection(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	MCPReadParamsAhead(Params, {
		TEXT("skeletalMeshPath"), TEXT("lodIndex"), TEXT("sectionIndex"), TEXT("clothingAsset"), TEXT("assetLodIndex"),
	});
	FString MeshPath;
	if (auto Err = RequireString(Params, TEXT("skeletalMeshPath"), MeshPath)) return Err;
	int32 LodIndex = 0;
	if (auto Err = RequireNumber(Params, TEXT("lodIndex"), LodIndex)) return Err;
	int32 SectionIndex = 0;
	if (auto Err = RequireNumber(Params, TEXT("sectionIndex"), SectionIndex)) return Err;
	const FString ClothingAssetName = OptionalString(Params, TEXT("clothingAsset"));
	int32 RequestedAssetLodIndex = 0;
	const bool bHasAssetLodIndex = TryGetNumberParam(Params, TEXT("assetLodIndex"), RequestedAssetLodIndex);

	USkeletalMesh* Mesh = LoadAssetByPath<USkeletalMesh>(MeshPath);
	if (!Mesh) return MCPError(FString::Printf(TEXT("SkeletalMesh not found: %s"), *MeshPath));
	if (MCPIsProtectedAssetPath(Mesh->GetPathName())) return MCPProtectedPathError(Mesh->GetPathName());

	FString Error;
	// Any clothing class binds: a UClothingAssetCommon, or clothing made from a
	// dataflow Chaos Cloth Asset (#2170), which binds clothing LOD = mesh LOD.
	UClothingAssetBase* Cloth = MCPCloth::FindMeshClothingAssetAny(Mesh, ClothingAssetName, Error);
	if (!Cloth) return MCPError(Error);
	UClothingAssetCommon* ClothCommon = Cast<UClothingAssetCommon>(Cloth);
	FSkelMeshSection* Section = MCPCloth::FindClothSection(Mesh, LodIndex, SectionIndex, Error);
	if (!Section) return MCPError(Error);
	if (Section->bDisabled)
	{
		return MCPError(FString::Printf(TEXT("Section %d of LOD %d is disabled and cannot carry cloth"), SectionIndex, LodIndex));
	}

	const int32 AssetLodCount = MCPCloth::ClothingLodCount(Cloth);
	if (AssetLodCount == 0)
	{
		return MCPError(ClothCommon
			? FString::Printf(TEXT("Clothing asset '%s' has no LOD data to bind"), *Cloth->GetName())
			: FString::Printf(TEXT("Clothing asset '%s' (%s) has no LODs: its Chaos Cloth Asset's Dataflow graph has produced none. Evaluate the graph in the Chaos Cloth Asset editor, or build the clothing from a section with create_clothing_from_section."), *Cloth->GetName(), *Cloth->GetClass()->GetName()));
	}
	const int32 AssetLodIndex = bHasAssetLodIndex ? RequestedAssetLodIndex : (ClothCommon ? FMath::Min(LodIndex, AssetLodCount - 1) : LodIndex);
	if (AssetLodIndex < 0 || AssetLodIndex >= AssetLodCount)
	{
		return MCPError(FString::Printf(TEXT("assetLodIndex %d out of range for '%s' (0-%d)"), AssetLodIndex, *Cloth->GetName(), AssetLodCount - 1));
	}
	if (!ClothCommon && AssetLodIndex != LodIndex)
	{
		return MCPError(FString::Printf(TEXT("'%s' is dataflow clothing (%s), which binds clothing LOD = mesh LOD: pass assetLodIndex %d or omit it"), *Cloth->GetName(), *Cloth->GetClass()->GetName(), LodIndex));
	}

	TSharedPtr<FJsonObject> Previous = MCPCloth::DescribeClothSection(Mesh, *Section);
	UClothingAssetBase* PreviousAsset = Section->ClothingData.IsValid() ? Mesh->GetClothingAsset(Section->ClothingData.AssetGuid) : nullptr;
	const int32 PreviousAssetLod = Section->ClothingData.AssetLodIndex;
	if (PreviousAsset == Cloth && PreviousAssetLod == AssetLodIndex)
	{
		auto Noop = MCPSuccess();
		MCPSetExisted(Noop);
		Noop->SetBoolField(TEXT("unchanged"), true);
		Noop->SetStringField(TEXT("skeletalMesh"), Mesh->GetPathName());
		Noop->SetNumberField(TEXT("lodIndex"), LodIndex);
		Noop->SetNumberField(TEXT("sectionIndex"), SectionIndex);
		Noop->SetObjectField(TEXT("section"), Previous);
		if (ClothCommon) Noop->SetArrayField(TEXT("lodMap"), MCPCloth::LodMapToJson(ClothCommon));
		return MCPResult(Noop);
	}

	TSharedPtr<FJsonObject> Verify;
	if (!MCPCloth::BindVerified(Mesh, Cloth, LodIndex, SectionIndex, AssetLodIndex, PreviousAsset, Verify, Error))
	{
		TSharedPtr<FJsonObject> Err = MCPErrorObject(Error);
		Err->SetStringField(TEXT("errorCode"), TEXT("cloth_bind_not_applied"));
		Err->SetStringField(TEXT("skeletalMesh"), Mesh->GetPathName());
		Err->SetStringField(TEXT("clothingAsset"), Cloth->GetName());
		Err->SetObjectField(TEXT("previous"), Previous);
		Err->SetObjectField(TEXT("verification"), Verify);
		return MakeShared<FJsonValueObject>(Err);
	}

	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("skeletalMesh"), Mesh->GetPathName());
	Result->SetStringField(TEXT("clothingAsset"), Cloth->GetName());
	Result->SetNumberField(TEXT("lodIndex"), LodIndex);
	Result->SetNumberField(TEXT("sectionIndex"), SectionIndex);
	Result->SetNumberField(TEXT("assetLodIndex"), AssetLodIndex);
	Result->SetObjectField(TEXT("previous"), Previous);
	Result->SetObjectField(TEXT("section"), Verify->GetObjectField(TEXT("section")));
	Result->SetObjectField(TEXT("verification"), Verify);
	Result->SetBoolField(TEXT("hasActiveClothingAssetsForLod"), Mesh->HasActiveClothingAssetsForLOD(LodIndex));
	{
		FString SaveReason;
		const bool bSaved = SaveAssetPackageChecked(Mesh, SaveReason);
		MCPNoteSaveOutcome(Result, Mesh->GetPathName(), bSaved, SaveReason);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("skeletalMeshPath"), Mesh->GetPathName());
	Payload->SetNumberField(TEXT("lodIndex"), LodIndex);
	Payload->SetNumberField(TEXT("sectionIndex"), SectionIndex);
	if (PreviousAsset)
	{
		Payload->SetStringField(TEXT("clothingAsset"), PreviousAsset->GetName());
		Payload->SetNumberField(TEXT("assetLodIndex"), PreviousAssetLod);
		MCPSetRollback(Result, TEXT("bind_cloth_to_section"), Payload);
	}
	else
	{
		MCPSetRollback(Result, TEXT("unbind_cloth_from_section"), Payload);
	}
	return MCPResult(Result);
}

// ─── #1139 unbind_cloth_from_section ────────────────────────────────
// Remove the clothing asset bound to one render section. The engine unbinds
// per LOD, so any other section of the same LOD bound to that asset is
// released too and reported.
TSharedPtr<FJsonValue> FAssetHandlers::UnbindClothFromSection(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	MCPReadParamsAhead(Params, { TEXT("skeletalMeshPath"), TEXT("lodIndex"), TEXT("sectionIndex"), TEXT("clothingAsset") });
	FString MeshPath;
	if (auto Err = RequireString(Params, TEXT("skeletalMeshPath"), MeshPath)) return Err;
	int32 LodIndex = 0;
	if (auto Err = RequireNumber(Params, TEXT("lodIndex"), LodIndex)) return Err;
	int32 SectionIndex = 0;
	if (auto Err = RequireNumber(Params, TEXT("sectionIndex"), SectionIndex)) return Err;
	const FString ExpectedName = OptionalString(Params, TEXT("clothingAsset"));

	USkeletalMesh* Mesh = LoadAssetByPath<USkeletalMesh>(MeshPath);
	if (!Mesh) return MCPError(FString::Printf(TEXT("SkeletalMesh not found: %s"), *MeshPath));
	if (MCPIsProtectedAssetPath(Mesh->GetPathName())) return MCPProtectedPathError(Mesh->GetPathName());

	FString Error;
	FSkelMeshSection* Section = MCPCloth::FindClothSection(Mesh, LodIndex, SectionIndex, Error);
	if (!Section) return MCPError(Error);

	UClothingAssetBase* Bound = Section->ClothingData.IsValid() ? Mesh->GetClothingAsset(Section->ClothingData.AssetGuid) : nullptr;
	if (!Bound)
	{
		auto Noop = MCPSuccess();
		MCPSetExisted(Noop);
		Noop->SetBoolField(TEXT("unchanged"), true);
		Noop->SetStringField(TEXT("skeletalMesh"), Mesh->GetPathName());
		Noop->SetNumberField(TEXT("lodIndex"), LodIndex);
		Noop->SetNumberField(TEXT("sectionIndex"), SectionIndex);
		Noop->SetObjectField(TEXT("section"), MCPCloth::DescribeClothSection(Mesh, *Section));
		return MCPResult(Noop);
	}
	if (!ExpectedName.IsEmpty() && Bound->GetName() != ExpectedName)
	{
		return MCPError(FString::Printf(TEXT("Section %d of LOD %d is bound to '%s', not '%s'"), SectionIndex, LodIndex, *Bound->GetName(), *ExpectedName));
	}
	const int32 PreviousAssetLod = Section->ClothingData.AssetLodIndex;

	// 5.8 unbinds one section; older engines release every section of the LOD bound to the asset.
	TArray<TSharedPtr<FJsonValue>> Released;
#if UE_MCP_HAS_5_8_API
	Released.Add(MakeShared<FJsonValueNumber>(SectionIndex));
#else
	{
		const FGuid BoundGuid = Bound->GetAssetGuid();
		const FSkeletalMeshLODModel& LodModel = Mesh->GetImportedModel()->LODModels[LodIndex];
		for (int32 i = 0; i < LodModel.Sections.Num(); ++i)
		{
			if (LodModel.Sections[i].ClothingData.AssetGuid == BoundGuid) Released.Add(MakeShared<FJsonValueNumber>(i));
		}
	}
#endif

	{
		Mesh->Modify();
		FScopedSkeletalMeshPostEditChange ScopedPostEditChange(Mesh);
		MCPCloth::UnbindSection(Bound, Mesh, LodIndex, SectionIndex);
	}

	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("skeletalMesh"), Mesh->GetPathName());
	Result->SetStringField(TEXT("clothingAsset"), Bound->GetName());
	Result->SetNumberField(TEXT("lodIndex"), LodIndex);
	Result->SetNumberField(TEXT("sectionIndex"), SectionIndex);
	Result->SetArrayField(TEXT("releasedSections"), Released);
	if (FSkelMeshSection* After = MCPCloth::FindClothSection(Mesh, LodIndex, SectionIndex, Error))
	{
		Result->SetObjectField(TEXT("section"), MCPCloth::DescribeClothSection(Mesh, *After));
	}
	if (UClothingAssetCommon* BoundCommon = Cast<UClothingAssetCommon>(Bound))
	{
		Result->SetArrayField(TEXT("lodMap"), MCPCloth::LodMapToJson(BoundCommon));
	}
	{
		FString SaveReason;
		const bool bSaved = SaveAssetPackageChecked(Mesh, SaveReason);
		MCPNoteSaveOutcome(Result, Mesh->GetPathName(), bSaved, SaveReason);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("skeletalMeshPath"), Mesh->GetPathName());
	Payload->SetStringField(TEXT("clothingAsset"), Bound->GetName());
	Payload->SetNumberField(TEXT("lodIndex"), LodIndex);
	Payload->SetNumberField(TEXT("sectionIndex"), SectionIndex);
	Payload->SetNumberField(TEXT("assetLodIndex"), PreviousAssetLod);
	MCPSetRollback(Result, TEXT("bind_cloth_to_section"), Payload);
	Result->SetBoolField(TEXT("rollbackLossy"), Released.Num() > 1);
	if (Released.Num() > 1)
	{
		Result->SetStringField(TEXT("rollbackNote"), TEXT("The unbind released every section of this LOD bound to the asset; the rollback rebinds only sectionIndex. Rebind the others listed in releasedSections."));
	}
	return MCPResult(Result);
}

// ─── #595 set_cloth_config ──────────────────────────────────────────
// Set UPROPERTYs on a clothing asset's config object via reflection.
TSharedPtr<FJsonValue> FAssetHandlers::SetClothConfig(const TSharedPtr<FJsonObject>& Params)
{
	FString MeshPath;
	if (auto Err = RequireString(Params, TEXT("skeletalMeshPath"), MeshPath)) return Err;
	// Every parameter is read before anything can fail (#1057).
	const FString ClothName = OptionalString(Params, TEXT("clothingAsset"));
	const FString ConfigType = OptionalString(Params, TEXT("configType"));
	const TSharedPtr<FJsonObject>* PropsObj = nullptr;
	const bool bHasProps = TryGetObjectParam(Params, TEXT("properties"), PropsObj);

	USkeletalMesh* Mesh = LoadAssetByPath<USkeletalMesh>(MeshPath);
	if (!Mesh) return MCPError(FString::Printf(TEXT("SkeletalMesh not found: %s"), *MeshPath));

	if (!bHasProps || !PropsObj)
	{
		return MCPError(TEXT("Missing 'properties' object"));
	}

	int32 Applied = 0;
	TArray<TSharedPtr<FJsonValue>> Modified;
	// The prior value of each property, exported as the same text this handler
	// imports, taken from the first config that matched. ConfigsTouched says
	// whether that one snapshot describes every config that was written.
	TSharedPtr<FJsonObject> PrevProps = MakeShared<FJsonObject>();
	int32 ConfigsTouched = 0;
	for (UClothingAssetBase* Base : Mesh->GetMeshClothingAssets())
	{
		UClothingAssetCommon* Cloth = Cast<UClothingAssetCommon>(Base);
		if (!Cloth) continue;
		if (!ClothName.IsEmpty() && Cloth->GetName() != ClothName) continue;
		for (const TPair<FName, TObjectPtr<UClothConfigBase>>& CfgPair : Cloth->ClothConfigs)
		{
			UClothConfigBase* Cfg = CfgPair.Value;
			if (!Cfg) continue;
			if (!ConfigType.IsEmpty() && !CfgPair.Key.ToString().Contains(ConfigType) && !Cfg->GetClass()->GetName().Contains(ConfigType)) continue;
			Cfg->Modify();
			bool bTouchedThisConfig = false;
			for (const auto& Pair : (*PropsObj)->Values)
			{
				FProperty* Prop = Cfg->GetClass()->FindPropertyByName(FName(*Pair.Key));
				if (!Prop) continue;
				FString ValueStr;
				if (Pair.Value->Type == EJson::String) ValueStr = Pair.Value->AsString();
				else if (Pair.Value->Type == EJson::Number) ValueStr = FString::SanitizeFloat(Pair.Value->AsNumber());
				else if (Pair.Value->Type == EJson::Boolean) ValueStr = Pair.Value->AsBool() ? TEXT("true") : TEXT("false");
				else continue;
				if (ConfigsTouched == 0)
				{
					// ExportTextItem_Direct is what read_cloth_data reports and
					// ImportText_Direct is what the line below consumes, so the
					// captured text replays through this same action.
					FString PrevStr;
					Prop->ExportTextItem_Direct(PrevStr, Prop->ContainerPtrToValuePtr<void>(Cfg), nullptr, Cfg, PPF_None);
					PrevProps->SetStringField(Pair.Key, PrevStr);
				}
				Prop->ImportText_Direct(*ValueStr, Prop->ContainerPtrToValuePtr<void>(Cfg), Cfg, PPF_None);
				Modified.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("%s.%s"), *CfgPair.Key.ToString(), *Pair.Key)));
				bTouchedThisConfig = true;
				++Applied;
			}
			if (bTouchedThisConfig) ++ConfigsTouched;
			Cfg->PostEditChange();
		}
	}
	if (Applied == 0) return MCPError(TEXT("No matching cloth config / properties applied (check clothingAsset/configType/property names)"));

	FString SaveReason;
	const bool bSaved = SaveAssetPackageChecked(Mesh, SaveReason);
	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	MCPNoteSaveOutcome(Result, Mesh->GetPathName(), bSaved, SaveReason);
	Result->SetStringField(TEXT("skeletalMesh"), Mesh->GetPathName());
	Result->SetNumberField(TEXT("applied"), Applied);
	Result->SetNumberField(TEXT("configsTouched"), ConfigsTouched);
	Result->SetArrayField(TEXT("modified"), Modified);

	// Self-inverse, through the same clothingAsset / configType filters this
	// call resolved, so the rollback reaches exactly the configs it wrote.
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("skeletalMeshPath"), MeshPath);
	if (!ClothName.IsEmpty())  Payload->SetStringField(TEXT("clothingAsset"), ClothName);
	if (!ConfigType.IsEmpty()) Payload->SetStringField(TEXT("configType"), ConfigType);
	Payload->SetObjectField(TEXT("properties"), PrevProps);
	MCPSetRollback(Result, TEXT("set_cloth_config"), Payload);
	Result->SetBoolField(TEXT("rollbackLossy"), ConfigsTouched > 1);
	if (ConfigsTouched > 1)
	{
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("The filters matched %d configs and this action writes one value to all of them, so the inverse carries the ")
			TEXT("values read off the first config and writes those to all %d. Where the configs held different values before, ")
			TEXT("only the first one is restored exactly. Narrow clothingAsset and configType to one config for an exact inverse."),
			ConfigsTouched, ConfigsTouched));
	}
	return MCPResult(Result);
}
