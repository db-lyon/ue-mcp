// A gameplay tag written from the export text a read returns (#1909).
//
// Reads hand an FGameplayTag back as (TagName="A.B") and a container as
// (GameplayTags=((TagName="A.B"),...)). The JSON property writer took only the bare name, so a
// read-modify-write round trip was refused with "gameplay tag not found". The fixture properties
// are UFUNCTION parameters of those types, found by type; the tags are ones tests/ue_mcp registers
// in Config/DefaultGameplayTags.ini.

#if WITH_DEV_AUTOMATION_TESTS

#include "HandlerJsonProperty.h"
#include "GameplayTagContainer.h"
#include "GameplayTagsManager.h"
#include "Dom/JsonValue.h"
#include "Misc/AutomationTest.h"
#include "UObject/UObjectIterator.h"

namespace
{
	FStructProperty* FindGameplayTagParameter(const UScriptStruct* Struct)
	{
		for (TObjectIterator<UFunction> It; It; ++It)
		{
			for (TFieldIterator<FStructProperty> PropIt(*It); PropIt; ++PropIt)
			{
				if (PropIt->Struct == Struct && PropIt->HasAnyPropertyFlags(CPF_Parm)
					&& !PropIt->HasAnyPropertyFlags(CPF_ReturnParm | CPF_OutParm))
				{
					return *PropIt;
				}
			}
		}
		return nullptr;
	}

	FString ExportText(FStructProperty* Prop, const void* Value)
	{
		FString Out;
		Prop->ExportTextItem_Direct(Out, Value, nullptr, nullptr, PPF_None);
		return Out;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMCPGameplayTagJsonRoundTripTest,
	"UE.MCP.Property.GameplayTag.AcceptsExportText",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMCPGameplayTagJsonRoundTripTest::RunTest(const FString& Parameters)
{
	const FGameplayTag TagA = UGameplayTagsManager::Get().RequestGameplayTag(FName(TEXT("MCPTest.SmokeTest")), false);
	const FGameplayTag TagB = UGameplayTagsManager::Get().RequestGameplayTag(FName(TEXT("Test.Live1423.Granted")), false);
	if (!TestTrue(TEXT("tests/ue_mcp registers MCPTest.SmokeTest and Test.Live1423.Granted"), TagA.IsValid() && TagB.IsValid())) return false;

	FStructProperty* TagProp = FindGameplayTagParameter(FGameplayTag::StaticStruct());
	FStructProperty* ContainerProp = FindGameplayTagParameter(FGameplayTagContainer::StaticStruct());
	if (!TestNotNull(TEXT("a function takes an FGameplayTag argument"), TagProp)) return false;
	if (!TestNotNull(TEXT("a function takes an FGameplayTagContainer argument"), ContainerProp)) return false;

	// A single tag: the bare name still works, and the export text of a read writes back.
	{
		FGameplayTag Value;
		FString Error;
		TestTrue(FString::Printf(TEXT("a bare tag name writes (%s)"), *Error),
			MCPJsonProperty::SetJsonOnProperty(TagProp, &Value, MakeShared<FJsonValueString>(TEXT("MCPTest.SmokeTest")), Error));
		TestTrue(TEXT("the bare name sets the tag"), Value == TagA);

		const FString Exported = ExportText(TagProp, &TagB);
		TestTrue(FString::Printf(TEXT("the export text names the tag (%s)"), *Exported), Exported.Contains(TEXT("TagName=")));
		Error.Reset();
		TestTrue(FString::Printf(TEXT("the export text %s writes back (%s)"), *Exported, *Error),
			MCPJsonProperty::SetJsonOnProperty(TagProp, &Value, MakeShared<FJsonValueString>(Exported), Error));
		TestTrue(TEXT("the export text sets the tag it names"), Value == TagB);

		Error.Reset();
		TestTrue(FString::Printf(TEXT("an unset tag's export text clears the tag (%s)"), *Error),
			MCPJsonProperty::SetJsonOnProperty(TagProp, &Value, MakeShared<FJsonValueString>(ExportText(TagProp, &FGameplayTag::EmptyTag)), Error));
		TestFalse(TEXT("the tag is cleared"), Value.IsValid());

		Error.Reset();
		TestFalse(TEXT("an unknown tag in export text is still refused"),
			MCPJsonProperty::SetJsonOnProperty(TagProp, &Value, MakeShared<FJsonValueString>(TEXT("(TagName=\"MCPTest.NoSuchTag1909\")")), Error));
		TestTrue(FString::Printf(TEXT("the refusal names the tag (%s)"), *Error), Error.Contains(TEXT("MCPTest.NoSuchTag1909")));
	}

	// A container: its export text writes back as the same set of tags.
	{
		FGameplayTagContainer Source;
		Source.AddTag(TagA);
		Source.AddTag(TagB);
		const FString Exported = ExportText(ContainerProp, &Source);

		FGameplayTagContainer Value;
		FString Error;
		TestTrue(FString::Printf(TEXT("the container export text %s writes back (%s)"), *Exported, *Error),
			MCPJsonProperty::SetJsonOnProperty(ContainerProp, &Value, MakeShared<FJsonValueString>(Exported), Error));
		TestEqual(TEXT("the container holds two tags"), Value.Num(), 2);
		TestTrue(TEXT("the container holds both tags exactly"), Value.HasTagExact(TagA) && Value.HasTagExact(TagB));

		// An array whose elements are single-tag export text works too.
		TArray<TSharedPtr<FJsonValue>> Elements = {
			MakeShared<FJsonValueString>(ExportText(TagProp, &TagA)),
			MakeShared<FJsonValueString>(TEXT("Test.Live1423.Granted")),
		};
		Error.Reset();
		TestTrue(FString::Printf(TEXT("an array of export text and bare names writes (%s)"), *Error),
			MCPJsonProperty::SetJsonOnProperty(ContainerProp, &Value, MakeShared<FJsonValueArray>(Elements), Error));
		TestTrue(TEXT("the array sets both tags"), Value.Num() == 2 && Value.HasTagExact(TagA) && Value.HasTagExact(TagB));

		Error.Reset();
		const FString EmptyExport = ExportText(ContainerProp, &FGameplayTagContainer::EmptyContainer);
		TestTrue(FString::Printf(TEXT("an empty container's export text %s writes (%s)"), *EmptyExport, *Error),
			MCPJsonProperty::SetJsonOnProperty(ContainerProp, &Value, MakeShared<FJsonValueString>(EmptyExport), Error));
		TestEqual(TEXT("the empty export text empties the container"), Value.Num(), 0);
	}
	return true;
}

#endif
