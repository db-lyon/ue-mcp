// blueprint(export_nodes_t3d) with against: the T3D of a graph as it was in an
// earlier state of the Blueprint. The earlier state here is a checkpoint's copy,
// which loads the way a source control revision does, so the suite needs no
// provider. It reads as an export of the asset in place, names no /Temp package,
// leaves none loaded and does not dirty the asset.
#if WITH_DEV_AUTOMATION_TESTS

#include "HandlerDiffPackage.h"
#include "HandlerPackageSave.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "Handlers/Blueprint/BlueprintHandlers.h"
#include "Handlers/Diff/DiffHandlers.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "K2Node_CallFunction.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_IfThenElse.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"
#include "Tests/MCPScopedTestMount.h"

namespace MCPBlueprintExportAgainstTests
{
	TSharedPtr<FJsonObject> Call(FAutomationTestBase& Test, FMCPHandlerRegistry& Registry, const TCHAR* Method, const TSharedPtr<FJsonObject>& Params)
	{
		const TSharedPtr<FJsonValue> Value = Registry.ExecuteHandler(Method, Params);
		if (!Value.IsValid() || Value->Type != EJson::Object)
		{
			Test.AddError(FString::Printf(TEXT("%s did not return an object"), Method));
			return nullptr;
		}
		return Value->AsObject();
	}

	UK2Node* Place(UEdGraph* Graph, UK2Node* Node, int32 X)
	{
		Node->CreateNewGuid();
		Node->NodePosX = X;
		Graph->AddNode(Node, false, false);
		Node->PostPlacedNewNode();
		Node->AllocateDefaultPins();
		return Node;
	}

	TSharedPtr<FJsonObject> CheckpointParams(const FString& Original, const FString& From, const FString& Graph)
	{
		TSharedPtr<FJsonObject> Params = MakeShared<FJsonObject>();
		Params->SetStringField(TEXT("originalFile"), Original);
		Params->SetStringField(TEXT("fromFile"), From);
		Params->SetStringField(TEXT("graphName"), Graph);
		Params->SetStringField(TEXT("label"), TEXT("checkpoint 1a2b3c4d5e"));
		return Params;
	}

	void SetNodeIds(const TSharedPtr<FJsonObject>& Params, const FGuid& Id)
	{
		TArray<TSharedPtr<FJsonValue>> Ids;
		Ids.Add(MakeShared<FJsonValueString>(Id.ToString()));
		Params->SetArrayField(TEXT("nodeIds"), Ids);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMCPBlueprintExportAgainstCheckpointTest,
	"UE.MCP.Blueprint.ExportAgainst.EarlierStateReadsAsTheAssetInPlace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMCPBlueprintExportAgainstCheckpointTest::RunTest(const FString& Parameters)
{
	using namespace MCPBlueprintExportAgainstTests;
	FMCPScopedTestMount Mount(TEXT("/UEMCPExportAgainstTest/"), TEXT("UEMCPExportAgainstTest"));
	const FString DiffDir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::DiffDir(), TEXT("UE_MCP_ExportAgainstTest")));
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*DiffDir, false, true); };

	const FString PackageName = TEXT("/UEMCPExportAgainstTest/BP_ExportAgainst");
	UPackage* Package = CreatePackage(*PackageName);
	UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), Package, TEXT("BP_ExportAgainst"), BPTYPE_Normal,
		UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
	if (!TestNotNull(TEXT("the Blueprint is created"), Blueprint)) return false;
	FKismetEditorUtilities::CompileBlueprint(Blueprint);
	UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(Blueprint);
	if (!TestNotNull(TEXT("the Blueprint has an event graph"), Graph)) return false;

	// The earlier state: a Print String, and a cast to the Blueprint's own class, which is a reference to its own package.
	UK2Node_CallFunction* Print = NewObject<UK2Node_CallFunction>(Graph, NAME_None, RF_Transactional);
	Print->FunctionReference.SetExternalMember(GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, PrintString), UKismetSystemLibrary::StaticClass());
	Place(Graph, Print, 400);
	UK2Node_DynamicCast* SelfCast = NewObject<UK2Node_DynamicCast>(Graph, NAME_None, RF_Transactional);
	SelfCast->TargetType = Blueprint->GeneratedClass;
	Place(Graph, SelfCast, 800);
	FKismetEditorUtilities::CompileBlueprint(Blueprint);
	FString Reason;
	if (!TestTrue(TEXT("the earlier state saves"), SaveAssetPackageChecked(Blueprint, Reason))) { AddError(Reason); return false; }

	FMCPHandlerRegistry Registry;
	FBlueprintHandlers::RegisterHandlers(Registry);
	FDiffHandlers::RegisterHandlers(Registry);

	// What the asset in place exports at that state, before anything else changes.
	TSharedPtr<FJsonObject> NowParams = MakeShared<FJsonObject>();
	NowParams->SetStringField(TEXT("assetPath"), PackageName);
	NowParams->SetStringField(TEXT("graphName"), TEXT("EventGraph"));
	const TSharedPtr<FJsonObject> InPlace = Call(*this, Registry, TEXT("export_nodes_t3d"), NowParams);
	if (!InPlace.IsValid() || !TestTrue(TEXT("the export in place succeeds"), InPlace->GetBoolField(TEXT("success")))) return false;
	const FString InPlaceText = InPlace->GetStringField(TEXT("t3d"));
	TestTrue(TEXT("the export in place names the Blueprint's package"), InPlaceText.Contains(PackageName + TEXT(".BP_ExportAgainst_C")));
	TestFalse(TEXT("an export without against reports no against"), InPlace->HasField(TEXT("against")));
	TestFalse(TEXT("an export without against reports no loaded package"), InPlace->HasField(TEXT("loadedPackage")));

	FString Original;
	FPackageName::TryConvertLongPackageNameToFilename(PackageName, Original, FPackageName::GetAssetPackageExtension());
	const FString Copy = DiffDir / TEXT("BP_ExportAgainst-1a2b3c4d.uasset");
	if (!TestTrue(TEXT("the earlier state is copied"), IFileManager::Get().Copy(*Copy, *Original) == COPY_OK)) return false;

	// Since then: a Branch in the event graph and a new function graph, left unsaved.
	UK2Node_IfThenElse* Branch = NewObject<UK2Node_IfThenElse>(Graph, NAME_None, RF_Transactional);
	Place(Graph, Branch, 1200);
	UEdGraph* Later = FBlueprintEditorUtils::CreateNewGraph(Blueprint, TEXT("LaterFn"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
	FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Later, /*bIsUserCreated*/ true, nullptr);
	FKismetEditorUtilities::CompileBlueprint(Blueprint);
	Package->SetDirtyFlag(false);

	const TSharedPtr<FJsonObject> Earlier = Call(*this, Registry, TEXT("checkpoint_export_nodes_t3d"), CheckpointParams(Original, Copy, TEXT("EventGraph")));
	if (!Earlier.IsValid() || !TestTrue(TEXT("the earlier export succeeds"), Earlier->GetBoolField(TEXT("success")))) return false;
	TestTrue(TEXT("the copy is a Blueprint"), Earlier->GetBoolField(TEXT("isBlueprint")));
	const FString EarlierText = Earlier->GetStringField(TEXT("t3d"));
	const FString LoadedPackage = Earlier->GetStringField(TEXT("loadedPackage"));

	// The text is the asset's own: no /Temp package in it, and equal to what the asset exported in place at that state.
	TestTrue(TEXT("the copy was loaded into a /Temp package"), LoadedPackage.StartsWith(TEXT("/Temp/")));
	TestFalse(TEXT("the text names no /Temp package"), EarlierText.Contains(TEXT("/Temp/")));
	TestTrue(TEXT("the self cast names the Blueprint's own class"), EarlierText.Contains(PackageName + TEXT(".BP_ExportAgainst_C")));
	TestTrue(TEXT("each node's path was rewritten"), Earlier->GetNumberField(TEXT("packageReferencesRewritten")) >= Earlier->GetNumberField(TEXT("count")));
	TestEqual(TEXT("the earlier state exports as the asset in place did"), EarlierText, InPlaceText);
	TestEqual(TEXT("the same nodes are exported"), Earlier->GetNumberField(TEXT("count")), InPlace->GetNumberField(TEXT("count")));
	TestTrue(TEXT("the node the earlier state had is exported"), EarlierText.Contains(Print->NodeGuid.ToString()));
	TestFalse(TEXT("the node added since is not"), EarlierText.Contains(Branch->NodeGuid.ToString()));

	// Read only: nothing is left loaded, and the asset is neither dirtied nor changed.
	TestNull(TEXT("the /Temp package is unloaded"), FindPackage(nullptr, *LoadedPackage));
	TestFalse(TEXT("the asset's package is not dirtied"), Package->IsDirty());
	TestTrue(TEXT("the asset keeps the node added since"), Graph->Nodes.Contains(Branch));
	TestTrue(TEXT("the copy is left for its owner to remove"), IFileManager::Get().FileExists(*Copy));

	// nodeIds select within the earlier state.
	TSharedPtr<FJsonObject> OneNode = CheckpointParams(Original, Copy, TEXT("EventGraph"));
	SetNodeIds(OneNode, Print->NodeGuid);
	const TSharedPtr<FJsonObject> One = Call(*this, Registry, TEXT("checkpoint_export_nodes_t3d"), OneNode);
	if (!One.IsValid() || !TestTrue(TEXT("one node of the earlier state exports"), One->GetBoolField(TEXT("success")))) return false;
	TestEqual(TEXT("one node is exported"), One->GetNumberField(TEXT("count")), 1.0);
	TestFalse(TEXT("the other node is left out"), One->GetStringField(TEXT("t3d")).Contains(SelfCast->NodeGuid.ToString()));

	// A node or graph the earlier state did not have is an error naming that state.
	TSharedPtr<FJsonObject> LaterNode = CheckpointParams(Original, Copy, TEXT("EventGraph"));
	SetNodeIds(LaterNode, Branch->NodeGuid);
	const TSharedPtr<FJsonObject> NoNode = Call(*this, Registry, TEXT("checkpoint_export_nodes_t3d"), LaterNode);
	if (!NoNode.IsValid()) return false;
	TestFalse(TEXT("a node added since is refused"), NoNode->GetBoolField(TEXT("success")));
	TestTrue(TEXT("the refusal says the node did not exist then"), NoNode->GetStringField(TEXT("error")).Contains(TEXT("did not exist")));
	TestTrue(TEXT("the refusal names the earlier state"), NoNode->GetStringField(TEXT("error")).Contains(TEXT("checkpoint 1a2b3c4d5e")));

	const TSharedPtr<FJsonObject> NoGraph = Call(*this, Registry, TEXT("checkpoint_export_nodes_t3d"), CheckpointParams(Original, Copy, TEXT("LaterFn")));
	if (!NoGraph.IsValid()) return false;
	TestFalse(TEXT("a graph added since is refused"), NoGraph->GetBoolField(TEXT("success")));
	TestTrue(TEXT("the refusal says the graph did not exist then"), NoGraph->GetStringField(TEXT("error")).Contains(TEXT("'LaterFn' did not exist")));
	TestTrue(TEXT("the refusal names the earlier state"), NoGraph->GetStringField(TEXT("error")).Contains(TEXT("checkpoint 1a2b3c4d5e")));
	TestTrue(TEXT("the refusal lists the graphs it had"), NoGraph->GetStringField(TEXT("error")).Contains(TEXT("EventGraph")));
	TestNull(TEXT("a refused export leaves no /Temp package either"), FindPackage(nullptr, *LoadedPackage));

	// The asset as it is now has both, so the same selections succeed without against.
	NowParams->SetStringField(TEXT("graphName"), TEXT("LaterFn"));
	const TSharedPtr<FJsonObject> NowLater = Call(*this, Registry, TEXT("export_nodes_t3d"), NowParams);
	TestTrue(TEXT("the graph added since exports from the asset in place"), NowLater.IsValid() && NowLater->GetBoolField(TEXT("success")));

	// A copy that is not there is not a Blueprint, as checkpoint_diff_blueprint answers.
	const TSharedPtr<FJsonObject> Missing = Call(*this, Registry, TEXT("checkpoint_export_nodes_t3d"), CheckpointParams(Original, DiffDir / TEXT("missing.uasset"), TEXT("EventGraph")));
	TestTrue(TEXT("a missing copy answers isBlueprint false"), Missing.IsValid() && !Missing->GetBoolField(TEXT("isBlueprint")));

	// A checkpoint is the server's to resolve; the editor refuses the form instead of reading it as a revision.
	TSharedPtr<FJsonObject> CheckpointForm = MakeShared<FJsonObject>();
	CheckpointForm->SetStringField(TEXT("assetPath"), PackageName);
	CheckpointForm->SetStringField(TEXT("against"), TEXT("checkpoint:1a2b3c4d"));
	const TSharedPtr<FJsonObject> Refused = Call(*this, Registry, TEXT("export_nodes_t3d"), CheckpointForm);
	if (!Refused.IsValid()) return false;
	TestFalse(TEXT("the editor refuses a checkpoint id"), Refused->GetBoolField(TEXT("success")));
	TestTrue(TEXT("and says the server resolves it"), Refused->GetStringField(TEXT("error")).Contains(TEXT("through the server")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMCPBlueprintExportAgainstRewriteTest,
	"UE.MCP.Blueprint.ExportAgainst.PackageNameIsRewrittenWhole",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMCPBlueprintExportAgainstRewriteTest::RunTest(const FString& Parameters)
{
	const FString Temp = TEXT("/Temp/Diff/BP_Door-1a2b");
	const FString Original = TEXT("/Game/Doors/BP_Door");

	FString Text = TEXT("ExportPath=\"/Script/BlueprintGraph.K2Node_Event'/Temp/Diff/BP_Door-1a2b.BP_Door:EventGraph.K2Node_Event_0'\"\n")
		TEXT("TargetType=\"/Script/Engine.BlueprintGeneratedClass'/temp/diff/bp_door-1a2b.BP_Door_C'\"\n")
		TEXT("Other=\"/Temp/Diff/BP_Door-1a2b3c.BP_Door\" Nested=\"/Game/Temp/Diff/BP_Door-1a2b.BP_Door\" Bare=/Temp/Diff/BP_Door-1a2b");
	const int32 Replaced = MCPDiffPackage::RewritePackageName(Text, Temp, Original);
	TestEqual(TEXT("each whole occurrence is replaced, whatever its case"), Replaced, 3);
	TestTrue(TEXT("a node's path names the asset's package"), Text.Contains(TEXT("'/Game/Doors/BP_Door.BP_Door:EventGraph.K2Node_Event_0'")));
	TestTrue(TEXT("a class path names the asset's package"), Text.Contains(TEXT("'/Game/Doors/BP_Door.BP_Door_C'")));
	TestTrue(TEXT("a longer package name is another package"), Text.Contains(TEXT("\"/Temp/Diff/BP_Door-1a2b3c.BP_Door\"")));
	TestTrue(TEXT("a package the name only ends is another package"), Text.Contains(TEXT("\"/Game/Temp/Diff/BP_Door-1a2b.BP_Door\"")));
	TestTrue(TEXT("a name at the end of the text is replaced"), Text.EndsWith(TEXT("Bare=/Game/Doors/BP_Door")));

	FString Unchanged = TEXT("Begin Object Name=\"K2Node_Event_0\"");
	TestEqual(TEXT("text that names no such package is left alone"), MCPDiffPackage::RewritePackageName(Unchanged, Temp, Original), 0);
	TestEqual(TEXT("and is not rewritten"), Unchanged, FString(TEXT("Begin Object Name=\"K2Node_Event_0\"")));
	FString Same = Temp;
	TestEqual(TEXT("a package loaded under its own name needs no rewrite"), MCPDiffPackage::RewritePackageName(Same, Temp, Temp), 0);
	return true;
}

#endif
