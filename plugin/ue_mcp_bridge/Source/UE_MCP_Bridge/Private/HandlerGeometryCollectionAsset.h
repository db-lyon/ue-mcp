#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonValue.h"
#include "Dom/JsonObject.h"
#include "UObject/UnrealType.h"
#include "HandlerSkinnedAsset.h"
#include "HandlerUtils.h"

// A Geometry Collection component's RestCollection is written through
// SetRestCollection, never by a raw property write. The raw write swaps the
// asset under a render proxy and dynamic collection sized for the old one, and
// the next frame asserts (NumTransforms == Transforms.Num(),
// GeometryCollectionSceneProxy.cpp) and takes the editor down (#2234).
//
// GeometryCollectionEngine is not a dependency of this module, so the class,
// the property and the setter are all reached through reflection.
namespace MCPGeometryCollectionAsset
{
	inline bool IsGeometryCollectionComponentClass(const UClass* Class)
	{
		for (const UClass* C = Class; C; C = C->GetSuperClass())
		{
			if (C->GetFName() == FName(TEXT("GeometryCollectionComponent"))) return true;
		}
		return false;
	}

	// True when Prop is UGeometryCollectionComponent::RestCollection.
	inline bool IsRestCollectionProperty(const FProperty* Prop)
	{
		return Prop && Prop->GetFName() == FName(TEXT("RestCollection"))
			&& IsGeometryCollectionComponentClass(Prop->GetOwnerClass());
	}

	inline FString CurrentPath(const UObject* Comp, const FProperty* Prop)
	{
		const FObjectPropertyBase* ObjectProp = CastField<FObjectPropertyBase>(Prop);
		const UObject* Value = (Comp && ObjectProp) ? ObjectProp->GetObjectPropertyValue_InContainer(Comp) : nullptr;
		return Value ? Value->GetPathName() : FString();
	}

	// Loads the Geometry Collection named by Value (a path, {path}, or
	// null/""/"None" to clear) and assigns it through SetRestCollection, which
	// rebuilds the dynamic collection and render state. OutPrevious is the path before.
	inline bool AssignFromJson(UObject* Comp, const FProperty* Prop, const TSharedPtr<FJsonValue>& Value,
		FString& OutPrevious, FString& OutError)
	{
		const FObjectPropertyBase* ObjectProp = CastField<FObjectPropertyBase>(Prop);
		if (!Comp || !ObjectProp || !IsGeometryCollectionComponentClass(Comp->GetClass()))
		{
			OutError = TEXT("No Geometry Collection component to assign to");
			return false;
		}
		FString Path;
		if (!MCPSkinnedAsset::ReadMeshPath(Value, Path, OutError)) return false;
		UObject* Collection = nullptr;
		if (!Path.IsEmpty())
		{
			Collection = MCPLoadAssetObject(Path);
			if (!Collection || !Collection->IsA(ObjectProp->PropertyClass))
			{
				OutError = Collection
					? FString::Printf(TEXT("'%s' is a %s, not a %s"), *Path, *Collection->GetClass()->GetName(), *ObjectProp->PropertyClass->GetName())
					: FString::Printf(TEXT("Geometry Collection not found: %s"), *Path);
				return false;
			}
		}
		OutPrevious = CurrentPath(Comp, Prop);
		if (ObjectProp->GetObjectPropertyValue_InContainer(Comp) == Collection) return true;

		UFunction* Setter = Comp->FindFunction(FName(TEXT("SetRestCollection")));
		if (!Setter)
		{
			OutError = FString::Printf(TEXT("%s has no SetRestCollection, and a raw write of RestCollection crashes the renderer, so nothing was changed."),
				*Comp->GetClass()->GetName());
			return false;
		}

		Comp->Modify();
		uint8* Parms = static_cast<uint8*>(FMemory_Alloca_Aligned(FMath::Max<int32>(Setter->ParmsSize, 1), Setter->GetMinAlignment()));
		FMemory::Memzero(Parms, Setter->ParmsSize);
		bool bCollectionSet = false;
		for (TFieldIterator<FProperty> It(Setter); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			It->InitializeValue_InContainer(Parms);
			if (FObjectPropertyBase* Param = CastField<FObjectPropertyBase>(*It); Param && !bCollectionSet)
			{
				Param->SetObjectPropertyValue_InContainer(Parms, Collection);
				bCollectionSet = true;
			}
			else if (FBoolProperty* Flag = CastField<FBoolProperty>(*It))
			{
				// bApplyAssetDefaults, the setter's own default.
				Flag->SetPropertyValue_InContainer(Parms, true);
			}
		}
		Comp->ProcessEvent(Setter, Parms);
		for (TFieldIterator<FProperty> It(Setter); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			It->DestroyValue_InContainer(Parms);
		}
		return true;
	}

	// Fields every RestCollection write reports, whichever action made it.
	inline void Report(const TSharedPtr<FJsonObject>& Result, const UObject* Comp, const FProperty* Prop, const FString& Previous)
	{
		const FString Now = CurrentPath(Comp, Prop);
		Result->SetStringField(TEXT("previousValue"), Previous.IsEmpty() ? FString(TEXT("None")) : Previous);
		Result->SetStringField(TEXT("value"), Now.IsEmpty() ? FString(TEXT("None")) : Now);
		Result->SetBoolField(TEXT("changed"), Previous != Now);
		Result->SetStringField(TEXT("note"),
			TEXT("Routed through SetRestCollection, which rebuilds the component's dynamic collection and render state for the new asset."));
	}
}
