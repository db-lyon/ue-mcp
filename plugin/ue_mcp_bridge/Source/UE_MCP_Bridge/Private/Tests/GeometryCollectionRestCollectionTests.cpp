#if WITH_DEV_AUTOMATION_TESTS

#include "HandlerGeometryCollectionAsset.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"
#include "Components/ActorComponent.h"
#include "UObject/Package.h"
#include "Dom/JsonValue.h"

/**
 * #2234: a raw write of a Geometry Collection component's RestCollection left
 * the render proxy sized for the old asset and the editor asserted on the next
 * frame. The property writers route it through SetRestCollection instead.
 */

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMCPGeometryCollectionRestCollectionSetterTest,
	"UE.MCP.Level.GeometryCollection.RestCollectionGoesThroughSetter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMCPGeometryCollectionRestCollectionSetterTest::RunTest(const FString& Parameters)
{
	FModuleManager::Get().LoadModule(TEXT("GeometryCollectionEngine"));
	UClass* ComponentClass = FindObject<UClass>(nullptr, TEXT("/Script/GeometryCollectionEngine.GeometryCollectionComponent"));
	UClass* CollectionClass = FindObject<UClass>(nullptr, TEXT("/Script/GeometryCollectionEngine.GeometryCollection"));
	if (!TestNotNull(TEXT("GeometryCollectionComponent is loaded"), ComponentClass)) return false;
	if (!TestNotNull(TEXT("GeometryCollection is loaded"), CollectionClass)) return false;

	FProperty* RestProp = ComponentClass->FindPropertyByName(TEXT("RestCollection"));
	TestTrue(TEXT("RestCollection is recognised as the guarded property"), MCPGeometryCollectionAsset::IsRestCollectionProperty(RestProp));
	TestFalse(TEXT("an unrelated property is not"), MCPGeometryCollectionAsset::IsRestCollectionProperty(ComponentClass->FindPropertyByName(TEXT("bEnableClustering"))));

	UObject* Component = NewObject<UObject>(GetTransientPackage(), ComponentClass, MakeUniqueObjectName(GetTransientPackage(), ComponentClass, TEXT("MCPTestGCComp")), RF_Transient);
	UObject* Collection = NewObject<UObject>(GetTransientPackage(), CollectionClass, MakeUniqueObjectName(GetTransientPackage(), CollectionClass, TEXT("MCPTestGC")), RF_Transient);
	if (!TestNotNull(TEXT("component"), Component) || !TestNotNull(TEXT("collection"), Collection)) return false;

	FString Previous;
	FString Error;
	const bool bAssigned = MCPGeometryCollectionAsset::AssignFromJson(Component, RestProp,
		MakeShared<FJsonValueString>(Collection->GetPathName()), Previous, Error);
	TestTrue(FString::Printf(TEXT("assigning a Geometry Collection succeeds (%s)"), *Error), bAssigned);
	TestTrue(TEXT("the previous value was empty"), Previous.IsEmpty());
	TestEqual(TEXT("the component now holds the collection"), MCPGeometryCollectionAsset::CurrentPath(Component, RestProp), Collection->GetPathName());

	Error.Reset();
	const bool bWrongType = MCPGeometryCollectionAsset::AssignFromJson(Component, RestProp,
		MakeShared<FJsonValueString>(TEXT("/Engine/BasicShapes/Cube.Cube")), Previous, Error);
	TestFalse(TEXT("a static mesh is refused"), bWrongType);
	TestTrue(TEXT("the refusal names the expected class"), Error.Contains(TEXT("GeometryCollection")));
	TestEqual(TEXT("a refused write leaves the collection in place"), MCPGeometryCollectionAsset::CurrentPath(Component, RestProp), Collection->GetPathName());

	Error.Reset();
	const bool bNotGC = MCPGeometryCollectionAsset::AssignFromJson(Collection, RestProp,
		MakeShared<FJsonValueString>(Collection->GetPathName()), Previous, Error);
	TestFalse(TEXT("an object that is not a Geometry Collection component is refused"), bNotGC);

	Component->MarkAsGarbage();
	Collection->MarkAsGarbage();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
