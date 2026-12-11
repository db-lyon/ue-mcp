// #1917: Animation Layer Interfaces, built the way the editor builds them: the
// asset through UAnimLayerInterfaceFactory (Content Browser > Animation >
// Animation Layer Interface), a layer as a new animation graph added as a
// function graph (the + beside Animation Layers), and an input pose as a
// Linked Input Pose node in that graph (the + on the layer's Inputs). Every
// graph and node is created fresh, so nothing shares a GUID with another
// interface the way a duplicated asset does.

#include "AnimationHandlers.h"
#include "HandlerRegistry.h"
#include "HandlerAssetCreate.h"
#include "AnimationGraph.h"
#include "AnimationGraphSchema.h"
#include "AnimGraphNode_LinkedInputPose.h"
#include "AnimGraphNode_Root.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimLayerInterface.h"
#include "EdGraph/EdGraph.h"
#include "Factories/AnimBlueprintFactory.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/Kismet2NameValidators.h"

namespace MCPAnimLayers
{
	bool IsLayerGraph(const UEdGraph* Graph)
	{
		return Graph && Graph->GetSchema() && Graph->GetSchema()->IsA<UAnimationGraphSchema>();
	}

	UEdGraph* FindLayer(UAnimBlueprint* Blueprint, const FString& Name)
	{
		for (UEdGraph* Graph : Blueprint->FunctionGraphs)
		{
			if (IsLayerGraph(Graph) && Graph->GetName().Equals(Name, ESearchCase::IgnoreCase)) return Graph;
		}
		return nullptr;
	}

	TArray<UAnimGraphNode_LinkedInputPose*> InputPoses(UEdGraph* Graph)
	{
		TArray<UAnimGraphNode_LinkedInputPose*> Out;
		if (Graph) Graph->GetNodesOfClass(Out);
		return Out;
	}

	UAnimGraphNode_LinkedInputPose* FindInputPose(UEdGraph* Graph, const FName Name)
	{
		for (UAnimGraphNode_LinkedInputPose* Node : InputPoses(Graph))
		{
			if (Node && Node->Node.Name == Name) return Node;
		}
		return nullptr;
	}

	UAnimGraphNode_LinkedInputPose* AddInputPose(UEdGraph* Graph, const FName Name)
	{
		const int32 Existing = InputPoses(Graph).Num();
		FGraphNodeCreator<UAnimGraphNode_LinkedInputPose> Creator(*Graph);
		UAnimGraphNode_LinkedInputPose* Node = Creator.CreateNode(false);
		Node->NodePosX = -400;
		Node->NodePosY = Existing * 150;
		Creator.Finalize();
		// Placing the node gives it a unique default name (InPose, InPose_0);
		// name it afterwards, as renaming it in the details panel does.
		Node->Node.Name = Name;
		Node->ReconstructNode();
		return Node;
	}

	/** Leave Graph with one root node, named Name, creating it when absent. */
	void EnsureSingleRoot(UEdGraph* Graph, const FName Name)
	{
		TArray<UAnimGraphNode_Root*> Roots;
		Graph->GetNodesOfClass(Roots);
		for (int32 I = 1; I < Roots.Num(); ++I) Graph->RemoveNode(Roots[I]);
		UAnimGraphNode_Root* Root = Roots.Num() ? Roots[0] : nullptr;
		if (!Root)
		{
			FGraphNodeCreator<UAnimGraphNode_Root> Creator(*Graph);
			Root = Creator.CreateNode();
			Creator.Finalize();
		}
		Root->Node.SetName(Name);
	}

	TSharedPtr<FJsonObject> LayerJson(UEdGraph* Graph)
	{
		TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("name"), Graph->GetName());
		O->SetStringField(TEXT("graphGuid"), Graph->GraphGuid.ToString());
		TArray<TSharedPtr<FJsonValue>> Poses;
		for (UAnimGraphNode_LinkedInputPose* Node : InputPoses(Graph))
		{
			if (Node) Poses.Add(MakeShared<FJsonValueString>(Node->Node.Name.ToString()));
		}
		O->SetArrayField(TEXT("inputPoses"), Poses);
		return O;
	}

	TArray<TSharedPtr<FJsonValue>> AllLayers(UAnimBlueprint* Blueprint)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		for (UEdGraph* Graph : Blueprint->FunctionGraphs)
		{
			if (IsLayerGraph(Graph)) Out.Add(MakeShared<FJsonValueObject>(LayerJson(Graph)));
		}
		return Out;
	}

	UAnimBlueprint* LoadAnimBlueprint(const FString& Path, TSharedPtr<FJsonValue>& OutError)
	{
		UAnimBlueprint* Blueprint = Cast<UAnimBlueprint>(MCPLoadAssetObject(Path));
		if (!Blueprint)
		{
			OutError = MCPError(FString::Printf(TEXT("No Animation Layer Interface or Anim Blueprint at '%s'."), *Path));
		}
		return Blueprint;
	}

	/** Compile and save, recording both on Result. */
	void Commit(const TSharedPtr<FJsonObject>& Result, UAnimBlueprint* Blueprint)
	{
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
		Result->SetBoolField(TEXT("compiled"), Blueprint->Status != BS_Error);
		MCPAnimSaveOutcome(Result, Blueprint, Blueprint->GetPathName());
	}

	/** Names from a JSON string array, in order, empty ones dropped. */
	TArray<FName> ReadNames(const TArray<TSharedPtr<FJsonValue>>* Values)
	{
		TArray<FName> Out;
		if (!Values) return Out;
		for (const TSharedPtr<FJsonValue>& V : *Values)
		{
			FString S;
			if (V.IsValid() && V->TryGetString(S) && !S.TrimStartAndEnd().IsEmpty()) Out.AddUnique(FName(*S.TrimStartAndEnd()));
		}
		return Out;
	}
}

TSharedPtr<FJsonValue> FAnimationHandlers::CreateAnimLayerInterface(const TSharedPtr<FJsonObject>& Params)
{
	FString Name;
	if (auto Err = RequireString(Params, TEXT("name"), Name)) return Err;
	const FString PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game/Animations"));
	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));

	FText NameError;
	if (!FName::IsValidXName(Name, INVALID_OBJECTNAME_CHARACTERS INVALID_LONGPACKAGE_CHARACTERS, &NameError))
	{
		return MCPError(FString::Printf(TEXT("'%s' is not a valid asset name: %s Pass the folder as packagePath."), *Name, *NameError.ToString()));
	}

	UAnimLayerInterfaceFactory* Factory = NewObject<UAnimLayerInterfaceFactory>();
	Factory->BlueprintType = BPTYPE_Interface;
	auto Created = MCPCreateAssetIdempotent<UAnimBlueprint>(Name, PackagePath, OnConflict, TEXT("AnimBlueprint"), Factory);
	if (Created.EarlyReturn) return Created.EarlyReturn;
	UAnimBlueprint* Blueprint = Created.Asset;
	if (Blueprint->BlueprintType != BPTYPE_Interface)
	{
		return MCPError(FString::Printf(TEXT("'%s' exists and is an Anim Blueprint, not an Animation Layer Interface."), *Blueprint->GetPathName()));
	}

	auto Result = MCPSuccess();
	MCPAnimSaveOutcome(Result, Blueprint, Blueprint->GetPathName());
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("path"), Blueprint->GetPathName());
	Result->SetStringField(TEXT("name"), Blueprint->GetName());
	Result->SetArrayField(TEXT("layers"), MCPAnimLayers::AllLayers(Blueprint));
	MCPSetDeleteAssetRollback(Result, Blueprint->GetPathName());
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAnimationHandlers::AddAnimLayer(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	FString LayerName;
	if (auto Err = RequireString(Params, TEXT("layerName"), LayerName)) return Err;
	const TArray<TSharedPtr<FJsonValue>>* PoseValues = nullptr;
	TryGetArrayParam(Params, TEXT("inputPoses"), PoseValues);
	const TArray<FName> PoseNames = MCPAnimLayers::ReadNames(PoseValues);

	TSharedPtr<FJsonValue> LoadError;
	UAnimBlueprint* Blueprint = MCPAnimLayers::LoadAnimBlueprint(AssetPath, LoadError);
	if (!Blueprint) return LoadError;

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), Blueprint->GetPathName());
	Result->SetStringField(TEXT("layerName"), LayerName);

	if (UEdGraph* Existing = MCPAnimLayers::FindLayer(Blueprint, LayerName))
	{
		MCPSetExisted(Result);
		Result->SetBoolField(TEXT("alreadyExists"), true);
		Result->SetObjectField(TEXT("layer"), MCPAnimLayers::LayerJson(Existing));
		Result->SetArrayField(TEXT("layers"), MCPAnimLayers::AllLayers(Blueprint));
		return MCPResult(Result);
	}

	FKismetNameValidator Validator(Blueprint);
	if (Validator.IsValid(LayerName) != EValidatorResult::Ok)
	{
		return MCPError(FString::Printf(TEXT("'%s' cannot name a layer in '%s': it is taken by another graph, function or variable, or is not a valid name."),
			*LayerName, *AssetPath));
	}

	Blueprint->Modify();
	UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, FName(*LayerName), UAnimationGraph::StaticClass(), UAnimationGraphSchema::StaticClass());
	if (!Graph) return MCPError(FString::Printf(TEXT("Could not create the layer graph '%s'."), *LayerName));
	// A layer graph holds exactly one Output Pose (root) node named after the
	// layer; the animation schema asserts on any other count. AddFunctionGraph
	// runs both CreateDefaultNodesForGraph and CreateFunctionGraphTerminators,
	// which each place a root on this schema, so build the graph directly.
	MCPAnimLayers::EnsureSingleRoot(Graph, FName(*LayerName));
	Blueprint->FunctionGraphs.Add(Graph);
	for (const FName& Pose : PoseNames)
	{
		MCPAnimLayers::AddInputPose(Graph, Pose);
	}

	MCPAnimLayers::Commit(Result, Blueprint);
	MCPSetCreated(Result);
	Result->SetBoolField(TEXT("alreadyExists"), false);
	Result->SetObjectField(TEXT("layer"), MCPAnimLayers::LayerJson(Graph));
	Result->SetArrayField(TEXT("layers"), MCPAnimLayers::AllLayers(Blueprint));
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), Blueprint->GetPathName());
		Payload->SetStringField(TEXT("functionName"), Graph->GetName());
		MCPSetRollback(Result, TEXT("delete_function"), Payload);
	}
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAnimationHandlers::AddLayerInputPose(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	FString LayerName;
	if (auto Err = RequireString(Params, TEXT("layerName"), LayerName)) return Err;
	FString PoseName;
	if (auto Err = RequireString(Params, TEXT("poseName"), PoseName)) return Err;

	TSharedPtr<FJsonValue> LoadError;
	UAnimBlueprint* Blueprint = MCPAnimLayers::LoadAnimBlueprint(AssetPath, LoadError);
	if (!Blueprint) return LoadError;

	UEdGraph* Graph = MCPAnimLayers::FindLayer(Blueprint, LayerName);
	if (!Graph)
	{
		TArray<FString> Names;
		for (UEdGraph* G : Blueprint->FunctionGraphs) if (MCPAnimLayers::IsLayerGraph(G)) Names.Add(G->GetName());
		return MCPError(FString::Printf(TEXT("'%s' has no layer named '%s'. Layers: [%s]."), *AssetPath, *LayerName, *FString::Join(Names, TEXT(", "))));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), Blueprint->GetPathName());
	Result->SetStringField(TEXT("layerName"), Graph->GetName());
	Result->SetStringField(TEXT("poseName"), PoseName);
	const FName Pose(*PoseName.TrimStartAndEnd());
	if (MCPAnimLayers::FindInputPose(Graph, Pose))
	{
		MCPSetExisted(Result);
		Result->SetBoolField(TEXT("alreadyExists"), true);
		Result->SetObjectField(TEXT("layer"), MCPAnimLayers::LayerJson(Graph));
		return MCPResult(Result);
	}

	Blueprint->Modify();
	Graph->Modify();
	UAnimGraphNode_LinkedInputPose* PoseNode = MCPAnimLayers::AddInputPose(Graph, Pose);
	MCPAnimLayers::Commit(Result, Blueprint);
	MCPSetCreated(Result);
	Result->SetBoolField(TEXT("alreadyExists"), false);
	Result->SetObjectField(TEXT("layer"), MCPAnimLayers::LayerJson(Graph));
	if (PoseNode)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), Blueprint->GetPathName());
		Payload->SetStringField(TEXT("graphName"), Graph->GetName());
		Payload->SetStringField(TEXT("nodeId"), PoseNode->NodeGuid.ToString());
		MCPSetRollback(Result, TEXT("delete_node"), Payload);
	}
	else
	{
		MCPSetNoRollback(Result, TEXT("The Linked Input Pose node was not found after it was added; remove it with blueprint(delete_node) in the layer's graph."));
	}
	return MCPResult(Result);
}
