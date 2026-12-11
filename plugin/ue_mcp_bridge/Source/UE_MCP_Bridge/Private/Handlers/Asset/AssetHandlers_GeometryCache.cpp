// Geometry Cache assets (#2089): read what an imported cache holds (frame
// range, duration, tracks, material slots) and fill its material slots by index
// or slot name. GeometryCache is an engine plugin this module does not link,
// so the asset is reached through reflection.

#include "AssetHandlers.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Materials/MaterialInterface.h"
#include "ScopedTransaction.h"

namespace MCPGeometryCacheAsset
{
	UClass* CacheClass() { return FindObject<UClass>(nullptr, TEXT("/Script/GeometryCache.GeometryCache")); }

	template <typename T>
	bool ReadNumber(UObject* Obj, const TCHAR* Name, T& Out)
	{
		if (const FNumericProperty* P = CastField<FNumericProperty>(Obj->GetClass()->FindPropertyByName(Name)))
		{
			const void* Address = P->ContainerPtrToValuePtr<void>(Obj);
			Out = P->IsFloatingPoint() ? (T)P->GetFloatingPointPropertyValue(Address) : (T)P->GetSignedIntPropertyValue(Address);
			return true;
		}
		return false;
	}

	FArrayProperty* ArrayProp(UObject* Obj, const TCHAR* Name) { return CastField<FArrayProperty>(Obj->GetClass()->FindPropertyByName(Name)); }

	TArray<UObject*> ObjectArray(UObject* Obj, const TCHAR* Name)
	{
		TArray<UObject*> Out;
		if (FArrayProperty* P = ArrayProp(Obj, Name))
		{
			if (FObjectPropertyBase* Inner = CastField<FObjectPropertyBase>(P->Inner))
			{
				FScriptArrayHelper Helper(P, P->ContainerPtrToValuePtr<void>(Obj));
				for (int32 I = 0; I < Helper.Num(); ++I) Out.Add(Inner->GetObjectPropertyValue(Helper.GetRawPtr(I)));
			}
		}
		return Out;
	}

	TArray<FName> SlotNames(UObject* Obj)
	{
		TArray<FName> Out;
		if (FArrayProperty* P = ArrayProp(Obj, TEXT("MaterialSlotNames")))
		{
			if (FNameProperty* Inner = CastField<FNameProperty>(P->Inner))
			{
				FScriptArrayHelper Helper(P, P->ContainerPtrToValuePtr<void>(Obj));
				for (int32 I = 0; I < Helper.Num(); ++I) Out.Add(Inner->GetPropertyValue(Helper.GetRawPtr(I)));
			}
		}
		return Out;
	}

	TSharedPtr<FJsonObject> Describe(UObject* Cache)
	{
		auto Out = MakeShared<FJsonObject>();
		Out->SetStringField(TEXT("assetPath"), Cache->GetPathName());
		int32 Start = 0, End = 0;
		ReadNumber(Cache, TEXT("StartFrame"), Start);
		ReadNumber(Cache, TEXT("EndFrame"), End);
		Out->SetNumberField(TEXT("startFrame"), Start);
		Out->SetNumberField(TEXT("endFrame"), End);
		Out->SetNumberField(TEXT("frameCount"), End >= Start ? End - Start + 1 : 0);
		double Duration = 0;
		TArray<TSharedPtr<FJsonValue>> Tracks;
		for (UObject* Track : ObjectArray(Cache, TEXT("Tracks")))
		{
			if (!Track) continue;
			double TrackDuration = 0;
			ReadNumber(Track, TEXT("Duration"), TrackDuration);
			Duration = FMath::Max(Duration, TrackDuration);
			auto T = MakeShared<FJsonObject>();
			T->SetStringField(TEXT("name"), Track->GetName());
			T->SetStringField(TEXT("class"), Track->GetClass()->GetName());
			T->SetNumberField(TEXT("duration"), TrackDuration);
			Tracks.Add(MakeShared<FJsonValueObject>(T));
		}
		Out->SetNumberField(TEXT("duration"), Duration);
		Out->SetNumberField(TEXT("trackCount"), Tracks.Num());
		Out->SetArrayField(TEXT("tracks"), Tracks);
		const TArray<UObject*> Materials = ObjectArray(Cache, TEXT("Materials"));
		const TArray<FName> Names = SlotNames(Cache);
		TArray<TSharedPtr<FJsonValue>> Slots;
		for (int32 I = 0; I < FMath::Max(Materials.Num(), Names.Num()); ++I)
		{
			auto S = MakeShared<FJsonObject>();
			S->SetNumberField(TEXT("index"), I);
			S->SetStringField(TEXT("slotName"), Names.IsValidIndex(I) ? Names[I].ToString() : FString());
			S->SetStringField(TEXT("material"), Materials.IsValidIndex(I) && Materials[I] ? Materials[I]->GetPathName() : FString());
			Slots.Add(MakeShared<FJsonValueObject>(S));
		}
		Out->SetArrayField(TEXT("materialSlots"), Slots);
		return Out;
	}

	UObject* LoadCache(const FString& Path, TSharedPtr<FJsonValue>& OutError)
	{
		UClass* Class = CacheClass();
		if (!Class) { OutError = MCPPluginUnavailableError(TEXT("Geometry Cache"), TEXT("GeometryCache")); return nullptr; }
		UObject* Asset = MCPLoadAssetObject(Path);
		if (!Asset) { OutError = MCPAssetLoadError(Path, TEXT("GeometryCache")); return nullptr; }
		if (!Asset->IsA(Class)) { OutError = MCPAssetWrongTypeError(Path, Asset, TEXT("GeometryCache")); return nullptr; }
		return Asset;
	}
}

TSharedPtr<FJsonValue> FAssetHandlers::ReadGeometryCache(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	TSharedPtr<FJsonValue> Error;
	UObject* Cache = MCPGeometryCacheAsset::LoadCache(AssetPath, Error);
	if (!Cache) return Error;
	auto Result = MCPGeometryCacheAsset::Describe(Cache);
	Result->SetBoolField(TEXT("success"), true);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAssetHandlers::SetGeometryCacheMaterials(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPGeometryCacheAsset;
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("materials"), TEXT("save") });
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	const bool bSave = OptionalBool(Params, TEXT("save"), true);
	const TSharedPtr<FJsonValue> MaterialsValue = TryGetParam(Params, TEXT("materials"));
	if (!MaterialsValue.IsValid()) return MCPError(TEXT("materials is required: an array of material paths by slot index, or an object of slot name or index to material path"));

	// Slot key (index or name) to material path, in the order given.
	TArray<TPair<FString, FString>> Requested;
	const TArray<TSharedPtr<FJsonValue>>* AsArray = nullptr;
	const TSharedPtr<FJsonObject>* AsObject = nullptr;
	if (MaterialsValue->TryGetArray(AsArray))
	{
		for (int32 I = 0; I < AsArray->Num(); ++I)
		{
			FString Path;
			if ((*AsArray)[I]->IsNull()) continue;
			if (!(*AsArray)[I]->TryGetString(Path)) return MCPError(FString::Printf(TEXT("materials[%d] must be a material path or null"), I));
			Requested.Add({ FString::FromInt(I), Path });
		}
	}
	else if (MaterialsValue->TryGetObject(AsObject))
	{
		for (const auto& Pair : (*AsObject)->Values)
		{
			FString Path;
			if (!Pair.Value->TryGetString(Path)) return MCPError(FString::Printf(TEXT("materials.%s must be a material path"), *Pair.Key));
			Requested.Emplace(FString(*Pair.Key), Path);
		}
	}
	else return MCPError(TEXT("materials must be an array or an object"));
	if (Requested.Num() == 0) return MCPError(TEXT("materials names no slot to fill"));

	TSharedPtr<FJsonValue> Error;
	UObject* Cache = LoadCache(AssetPath, Error);
	if (!Cache) return Error;
	if (auto Blocked = MCPAssetWriteBlockedError(Cache, Cache->GetPathName(), TEXT("set geometry cache materials"))) return Blocked;
	FArrayProperty* MaterialsProp = ArrayProp(Cache, TEXT("Materials"));
	FObjectPropertyBase* Inner = MaterialsProp ? CastField<FObjectPropertyBase>(MaterialsProp->Inner) : nullptr;
	if (!Inner) return MCPError(TEXT("This engine's GeometryCache has no Materials array"));

	const TArray<FName> Names = SlotNames(Cache);
	const TArray<UObject*> Before = ObjectArray(Cache, TEXT("Materials"));
	const int32 SlotCount = FMath::Max(Before.Num(), Names.Num());
	TArray<TPair<int32, UMaterialInterface*>> Writes;
	for (const auto& Pair : Requested)
	{
		int32 Index = INDEX_NONE;
		if (Pair.Key.IsNumeric()) Index = FCString::Atoi(*Pair.Key);
		else Index = Names.IndexOfByPredicate([&](const FName& N) { return N.ToString().Equals(Pair.Key, ESearchCase::IgnoreCase); });
		if (Index < 0 || Index >= SlotCount)
		{
			TArray<FString> Listed;
			for (int32 I = 0; I < SlotCount; ++I) Listed.Add(FString::Printf(TEXT("%d %s"), I, Names.IsValidIndex(I) ? *Names[I].ToString() : TEXT("")));
			return MCPError(FString::Printf(TEXT("No material slot '%s'. Slots: [%s]."), *Pair.Key, *FString::Join(Listed, TEXT(", "))));
		}
		UMaterialInterface* Material = Cast<UMaterialInterface>(MCPLoadAssetObject(Pair.Value));
		if (!Material) return MCPAssetLoadError(Pair.Value, TEXT("MaterialInterface"));
		Writes.Add({ Index, Material });
	}

	FScopedTransaction Transaction(NSLOCTEXT("UEMCP", "SetGeometryCacheMaterials", "Set Geometry Cache Materials"));
	Cache->Modify();
	FScriptArrayHelper Helper(MaterialsProp, MaterialsProp->ContainerPtrToValuePtr<void>(Cache));
	if (Helper.Num() < SlotCount) Helper.AddValues(SlotCount - Helper.Num());
	int32 Changed = 0;
	for (const auto& Write : Writes)
	{
		if (Inner->GetObjectPropertyValue(Helper.GetRawPtr(Write.Key)) == Write.Value) continue;
		Inner->SetObjectPropertyValue(Helper.GetRawPtr(Write.Key), Write.Value);
		++Changed;
	}
	FPropertyChangedEvent Event(MaterialsProp, EPropertyChangeType::ValueSet);
	Cache->PostEditChangeProperty(Event);
	Cache->MarkPackageDirty();

	auto Result = Describe(Cache);
	Result->SetBoolField(TEXT("success"), true);
	Result->SetNumberField(TEXT("changedSlots"), Changed);
	if (Changed == 0)
	{
		MCPSetExisted(Result);
		MCPSetNoRollback(Result, TEXT("Every slot already held the requested material."));
		return MCPResult(Result);
	}
	MCPSetUpdated(Result);
	if (bSave)
	{
		FString SaveError;
		const bool bSaved = SaveAssetPackageChecked(Cache, SaveError);
		MCPNoteSaveOutcome(Result, Cache->GetPathName(), bSaved, SaveError);
	}
	auto Previous = MakeShared<FJsonObject>();
	for (const auto& Write : Writes)
	{
		UObject* Old = Before.IsValidIndex(Write.Key) ? Before[Write.Key] : nullptr;
		if (Old) Previous->SetStringField(FString::FromInt(Write.Key), Old->GetPathName());
	}
	if (Previous->Values.Num() == Writes.Num())
	{
		auto Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), Cache->GetPathName());
		Payload->SetObjectField(TEXT("materials"), Previous);
		Payload->SetBoolField(TEXT("save"), bSave);
		MCPSetRollback(Result, TEXT("set_geometry_cache_materials"), Payload);
	}
	else
	{
		MCPSetNoRollback(Result, TEXT("At least one slot was empty before; an empty slot cannot be written back through this action. Use editor undo."));
	}
	return MCPResult(Result);
}
