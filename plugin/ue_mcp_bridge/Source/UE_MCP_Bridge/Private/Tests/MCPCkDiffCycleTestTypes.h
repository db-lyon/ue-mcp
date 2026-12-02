#pragma once

#include "CoreMinimal.h"
#include "MCPCkDiffCycleTestTypes.generated.h"

/**
 * An inline-editable subobject that points at a sibling, so two of them form a
 * reference cycle inside the asset that owns them. The engine's details diff
 * walks into an EditInlineNew subobject of the same package and had no guard
 * against coming back to one it was already comparing (ue-mcp#2186).
 */
UCLASS(EditInlineNew)
class UUEMCPCkDiffCycleNode : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Test")
	float Value = 0.f;

	UPROPERTY()
	TObjectPtr<UUEMCPCkDiffCycleNode> Next;
};

/**
 * An asset whose two default subobjects point at each other, on the class
 * default object and on every instance, so both the two-version diff and the
 * diff against class defaults meet the cycle.
 */
UCLASS()
class UUEMCPCkDiffCycleAsset : public UObject
{
	GENERATED_BODY()

public:
	UUEMCPCkDiffCycleAsset()
	{
		First = CreateDefaultSubobject<UUEMCPCkDiffCycleNode>(TEXT("First"));
		Second = CreateDefaultSubobject<UUEMCPCkDiffCycleNode>(TEXT("Second"));
		Link();
	}

	virtual void PostInitProperties() override
	{
		Super::PostInitProperties();
		// Property initialisation copies Next from the archetype's nodes; point it back at this object's own.
		Link();
	}

	void Link()
	{
		if (First && Second)
		{
			First->Next = Second;
			Second->Next = First;
		}
	}

	UPROPERTY(EditAnywhere, Instanced, Category = "Test")
	TObjectPtr<UUEMCPCkDiffCycleNode> First;

	UPROPERTY(EditAnywhere, Instanced, Category = "Test")
	TObjectPtr<UUEMCPCkDiffCycleNode> Second;

	UPROPERTY(EditAnywhere, Category = "Test")
	int32 Plain = 0;
};
