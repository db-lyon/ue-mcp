#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "DiffUtils.h"
#include "UObject/UnrealType.h"
#include "HandlerEngineVersion.h"

/**
 * DiffUtils::CompareUnrelatedStructs, with the one thing the engine's version lacks:
 * it cannot recurse forever.
 *
 * The engine's IdenticalHelper walks into an object reference when both sides are
 * EditInlineNew subobjects inside the owning outer, and it keeps no record of the
 * pairs it is already inside. Two subobjects that point at each other (a skeletal
 * mesh's clothing data, or any inline subobject with a back reference) send it round
 * the cycle until the editor dies with EXCEPTION_STACK_OVERFLOW (ue-mcp#2186).
 *
 * This is the same walk, in the same order, with the same rules for what it enters
 * and what it reports, plus two guards on object pairs:
 *  - A pair already being compared further up the stack is not entered again. Its
 *    differences are reported under the path that first reached it, so nothing is
 *    lost; this is how FObjectPropertyBase::Identical's own deep compare
 *    (AreInstancedObjectsIdentical) stops on cycles.
 *  - A pair compared once already, under another path, reports the differences found
 *    the first time under the new path instead of being walked again, so a web of
 *    subobjects that reach each other many ways costs one walk per pair.
 * The output for anything without a cycle is what the engine's function returns.
 */
namespace MCPCkDiffCompare
{
	inline int32 PropertyElementSize(const FProperty* Property)
	{
#if UE_MCP_HAS_PROPERTY_GET_ELEMENT_SIZE
		return Property->GetElementSize();
#else
		return Property->ElementSize;
#endif
	}

	/** Records a subobject's relative differences under RootPath. Without the engine's path join,
	 *  the whole subobject is reported as one difference at RootPath. */
	inline void AddUnder(const FPropertySoftPath& RootPath, const TArray<FPropertySoftPath>& Relative, TArray<FPropertySoftPath>& Out)
	{
#if UE_MCP_HAS_PROPERTY_SOFT_PATH_JOIN
		for (const FPropertySoftPath& Path : Relative) Out.Add(FPropertySoftPath(RootPath, Path));
#else
		if (Relative.Num() > 0) Out.Add(RootPath);
#endif
	}

	struct FObjectPair
	{
		const UObject* A = nullptr;
		const UObject* B = nullptr;
		bool operator==(const FObjectPair& Other) const { return A == Other.A && B == Other.B; }
		friend uint32 GetTypeHash(const FObjectPair& Pair) { return HashCombine(GetTypeHash(Pair.A), GetTypeHash(Pair.B)); }
	};

	struct FWalk
	{
		const UObject* OwningOuterA = nullptr;
		const UObject* OwningOuterB = nullptr;
		/** The object pairs being compared, innermost last. */
		TArray<FObjectPair> Stack;
		/** Each fully compared pair's differences, as paths relative to the pair. */
		TMap<FObjectPair, TArray<FPropertySoftPath>> Done;
		/** Pairs not entered again because they were already being compared further up. */
		int32 CyclesCut = 0;
	};

	inline void Identical(FWalk& Walk, const FProperty* AProperty, const FProperty* BProperty, const void* AValue, const void* BValue,
		const FPropertySoftPath& RootPath, bool bDiffArrayElements, TArray<FPropertySoftPath>& Out);

	/** The properties of two EditInlineNew subobjects of the same class, guarded against cycles. */
	inline void Subobject(FWalk& Walk, const UObject* A, const UObject* B, const FPropertySoftPath& RootPath, TArray<FPropertySoftPath>& Out)
	{
		const FObjectPair Pair{ A, B };
		if (Walk.Stack.Contains(Pair))
		{
			++Walk.CyclesCut;
			return;
		}
		if (const TArray<FPropertySoftPath>* Known = Walk.Done.Find(Pair))
		{
			AddUnder(RootPath, *Known, Out);
			return;
		}

		Walk.Stack.Push(Pair);
		const int32 CutBefore = Walk.CyclesCut;
		TArray<FPropertySoftPath> Relative;
		for (TFieldIterator<FProperty> PropertyIt(A->GetClass()); PropertyIt; ++PropertyIt)
		{
			const FProperty* ClassProp = *PropertyIt;
			Identical(Walk, ClassProp, ClassProp, ClassProp->ContainerPtrToValuePtr<void>(A, 0), ClassProp->ContainerPtrToValuePtr<void>(B, 0),
				FPropertySoftPath(FPropertySoftPath(), ClassProp), true, Relative);
		}
		Walk.Stack.Pop();

		AddUnder(RootPath, Relative, Out);
		// A walk that was cut short by a pair further up is complete only from where it was entered, so it is not reused.
		if (Walk.CyclesCut == CutBefore) Walk.Done.Add(Pair, MoveTemp(Relative));
	}

	/** The engine's IdenticalHelper (UnrealEd DiffUtils.cpp), with object pairs routed through Subobject. */
	inline void Identical(FWalk& Walk, const FProperty* AProperty, const FProperty* BProperty, const void* AValue, const void* BValue,
		const FPropertySoftPath& RootPath, bool bDiffArrayElements, TArray<FPropertySoftPath>& Out)
	{
		if (AProperty == nullptr || BProperty == nullptr || AProperty->ArrayDim != BProperty->ArrayDim || AProperty->GetClass() != BProperty->GetClass())
		{
			Out.Push(RootPath);
			return;
		}
		if (AValue == nullptr || BValue == nullptr)
		{
			if (AValue != BValue) Out.Push(RootPath);
			return;
		}

		if (bDiffArrayElements && AProperty->ArrayDim != 1)
		{
			// A static array: the container already offset to the first element, so each element is offset from there.
			for (int32 I = 0; I < AProperty->ArrayDim; ++I)
			{
				const int32 Offset = PropertyElementSize(AProperty) * I;
				Identical(Walk, AProperty, BProperty, static_cast<const uint8*>(AValue) + Offset, static_cast<const uint8*>(BValue) + Offset,
					FPropertySoftPath(RootPath, I), false, Out);
			}
			return;
		}

		if (const FStructProperty* APropAsStruct = CastField<FStructProperty>(AProperty))
		{
			const FStructProperty* BPropAsStruct = CastFieldChecked<const FStructProperty>(BProperty);
			if (BPropAsStruct->Struct != APropAsStruct->Struct)
			{
				Out.Push(RootPath);
			}
			else if (APropAsStruct->Struct->StructFlags & STRUCT_IdenticalNative)
			{
				if (!AProperty->Identical(AValue, BValue, PPF_DeepComparison)) Out.Push(RootPath);
			}
			else
			{
				for (TFieldIterator<FProperty> PropertyIt(APropAsStruct->Struct); PropertyIt; ++PropertyIt)
				{
					const FProperty* StructProp = *PropertyIt;
					Identical(Walk, StructProp, StructProp, StructProp->ContainerPtrToValuePtr<void>(AValue, 0), StructProp->ContainerPtrToValuePtr<void>(BValue, 0),
						FPropertySoftPath(RootPath, StructProp), true, Out);
				}
			}
		}
		else if (const FArrayProperty* APropAsArray = CastField<FArrayProperty>(AProperty))
		{
			const FArrayProperty* BPropAsArray = CastFieldChecked<const FArrayProperty>(BProperty);
			if (BPropAsArray->Inner->GetClass() != APropAsArray->Inner->GetClass())
			{
				Out.Push(RootPath);
				return;
			}
			FScriptArrayHelper ArrayHelperA(APropAsArray, AValue);
			FScriptArrayHelper ArrayHelperB(BPropAsArray, BValue);
			for (int32 ArrayIndex = 0; ArrayIndex < ArrayHelperA.Num() && ArrayIndex < ArrayHelperB.Num(); ArrayIndex++)
			{
				Identical(Walk, APropAsArray->Inner, BPropAsArray->Inner, ArrayHelperA.GetRawPtr(ArrayIndex), ArrayHelperB.GetRawPtr(ArrayIndex),
					FPropertySoftPath(RootPath, ArrayIndex), true, Out);
			}
			if (ArrayHelperA.Num() != ArrayHelperB.Num()) Out.Push(RootPath);
		}
		else if (const FSetProperty* APropAsSet = CastField<FSetProperty>(AProperty))
		{
			const FSetProperty* BPropAsSet = CastFieldChecked<const FSetProperty>(BProperty);
			if (BPropAsSet->ElementProp->GetClass() != APropAsSet->ElementProp->GetClass())
			{
				Out.Push(RootPath);
				return;
			}
			FScriptSetHelper SetHelperA(APropAsSet, AValue);
			FScriptSetHelper SetHelperB(BPropAsSet, BValue);
			if (SetHelperA.Num() != SetHelperB.Num()) Out.Push(RootPath);
			FScriptSetHelper::FIterator IteratorA(SetHelperA);
			FScriptSetHelper::FIterator IteratorB(SetHelperB);
			for (; IteratorA && IteratorB; ++IteratorA, ++IteratorB)
			{
				Identical(Walk, APropAsSet->ElementProp, BPropAsSet->ElementProp, SetHelperA.GetElementPtr(IteratorA), SetHelperB.GetElementPtr(IteratorB),
					FPropertySoftPath(RootPath, IteratorA.GetLogicalIndex()), true, Out);
			}
		}
		else if (const FMapProperty* APropAsMap = CastField<FMapProperty>(AProperty))
		{
			const FMapProperty* BPropAsMap = CastFieldChecked<const FMapProperty>(BProperty);
			if (APropAsMap->KeyProp->GetClass() != BPropAsMap->KeyProp->GetClass() || APropAsMap->ValueProp->GetClass() != BPropAsMap->ValueProp->GetClass())
			{
				Out.Push(RootPath);
				return;
			}
			FScriptMapHelper MapHelperA(APropAsMap, AValue);
			FScriptMapHelper MapHelperB(BPropAsMap, BValue);
			if (MapHelperA.Num() != MapHelperB.Num()) Out.Push(RootPath);
			FScriptMapHelper::FIterator IteratorA(MapHelperA);
			FScriptMapHelper::FIterator IteratorB(MapHelperB);
			for (; IteratorA && IteratorB; ++IteratorA, ++IteratorB)
			{
				const FPropertySoftPath EntryIndexPath(RootPath, IteratorA.GetLogicalIndex());
				Identical(Walk, APropAsMap->KeyProp, BPropAsMap->KeyProp, MapHelperA.GetKeyPtr(IteratorA), MapHelperB.GetKeyPtr(IteratorB),
					FPropertySoftPath(EntryIndexPath, BPropAsMap->KeyProp), true, Out);
				Identical(Walk, APropAsMap->ValueProp, BPropAsMap->ValueProp, MapHelperA.GetValuePtr(IteratorA), MapHelperB.GetValuePtr(IteratorB),
					FPropertySoftPath(EntryIndexPath, BPropAsMap->ValueProp), true, Out);
			}
		}
		else if (CastField<FObjectProperty>(AProperty))
		{
			if (AProperty->Identical(AValue, BValue, PPF_DeepComparison)) return;

			const UObject* A = *static_cast<const UObject* const*>(AValue);
			const UObject* B = *static_cast<const UObject* const*>(BValue);
			// Objects inside the owning outers are compared by what they hold or where they sit, not by identity.
			if (A && B && A->GetClass() == B->GetClass() && Walk.OwningOuterA && Walk.OwningOuterB && A->IsIn(Walk.OwningOuterA) && B->IsIn(Walk.OwningOuterB))
			{
				const UClass* Class = A->GetClass();
				// Only an EditInlineNew subobject that is not a component is entered, as the details panel shows it inline.
				if (Class->HasAnyClassFlags(CLASS_EditInlineNew) && !Class->IsChildOf(UActorComponent::StaticClass()))
				{
					Subobject(Walk, A, B, RootPath, Out);
				}
				else if (A->GetPathName(Walk.OwningOuterA) != B->GetPathName(Walk.OwningOuterB))
				{
					Out.Push(RootPath);
				}
			}
			else
			{
				Out.Push(RootPath);
			}
		}
		else if (!AProperty->Identical(AValue, BValue, PPF_DeepComparison))
		{
			Out.Push(RootPath);
		}
	}
}

/**
 * DiffUtils::CompareUnrelatedStructs without unbounded recursion: the details-panel
 * properties (CPF_Edit) of each side, those on one side only reported as added, and
 * those on both compared down through structs, containers and inline subobjects.
 * Returns how many subobject pairs were not entered again because the walk was already
 * inside them; their differences are in the result under the path that reached them first.
 */
inline int32 MCPCkDiffCompareStructs(const UStruct* StructA, const void* A, const UObject* OwningOuterA,
	const UStruct* StructB, const void* B, const UObject* OwningOuterB, TArray<FSingleObjectDiffEntry>& OutDifferingProperties)
{
	const FPropertySoftPathSet PropertiesInA(DiffUtils::GetVisiblePropertiesInOrderDeclared(StructA));
	const FPropertySoftPathSet PropertiesInB(DiffUtils::GetVisiblePropertiesInOrderDeclared(StructB));

	for (const FPropertySoftPath& Entry : PropertiesInA.Difference(PropertiesInB).Array())
	{
		OutDifferingProperties.Push(FSingleObjectDiffEntry(Entry, EPropertyDiffType::PropertyAddedToA));
	}
	for (const FPropertySoftPath& Entry : PropertiesInB.Difference(PropertiesInA).Array())
	{
		OutDifferingProperties.Push(FSingleObjectDiffEntry(Entry, EPropertyDiffType::PropertyAddedToB));
	}
	if (!A || !B) return 0;

	MCPCkDiffCompare::FWalk Walk;
	Walk.OwningOuterA = OwningOuterA;
	Walk.OwningOuterB = OwningOuterB;
	for (const FPropertySoftPath& PropertyName : PropertiesInA.Intersect(PropertiesInB))
	{
		const FResolvedProperty AProp = PropertyName.Resolve(StructA, A);
		const FResolvedProperty BProp = PropertyName.Resolve(StructB, B);
		if (!AProp.Property || !BProp.Property) continue;
		TArray<FPropertySoftPath> Differing;
		MCPCkDiffCompare::Identical(Walk, AProp.Property, BProp.Property,
			AProp.Property->ContainerPtrToValuePtr<void>(AProp.Object), BProp.Property->ContainerPtrToValuePtr<void>(BProp.Object),
			PropertyName, true, Differing);
		for (const FPropertySoftPath& Path : Differing)
		{
			OutDifferingProperties.Push(FSingleObjectDiffEntry(Path, EPropertyDiffType::PropertyValueChanged));
		}
	}
	return Walk.CyclesCut;
}
