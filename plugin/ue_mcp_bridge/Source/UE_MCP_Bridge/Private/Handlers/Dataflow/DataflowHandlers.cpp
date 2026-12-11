#include "DataflowHandlers.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "Misc/Crc.h"
#include "Serialization/ObjectWriter.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectHash.h"

namespace MCPDataflow
{
	UClass* DataflowClass()
	{
		return FindObject<UClass>(nullptr, TEXT("/Script/DataflowEngine.Dataflow"));
	}

	UClass* LibraryClass()
	{
		return FindObject<UClass>(nullptr, TEXT("/Script/DataflowEngine.DataflowBlueprintLibrary"));
	}

	/** The asset's own Dataflow and terminal name: FDataflowInstance on 5.6 and
	 *  later, the DataflowAsset property before it, then a Dataflow subobject
	 *  (an embedded graph). */
	UObject* FindAssetDataflow(UObject* Asset, UClass* Dataflow, FName& OutTerminal)
	{
		if (!Asset || !Dataflow) return nullptr;
		UObject* Found = nullptr;
		if (const FStructProperty* InstanceProp = CastField<FStructProperty>(Asset->GetClass()->FindPropertyByName(TEXT("DataflowInstance"))))
		{
			const void* Instance = InstanceProp->ContainerPtrToValuePtr<void>(Asset);
			if (const FObjectPropertyBase* AssetProp = CastField<FObjectPropertyBase>(InstanceProp->Struct->FindPropertyByName(TEXT("DataflowAsset"))))
			{
				Found = AssetProp->GetObjectPropertyValue_InContainer(Instance);
			}
			if (const FNameProperty* TerminalProp = CastField<FNameProperty>(InstanceProp->Struct->FindPropertyByName(TEXT("DataflowTerminal"))))
			{
				OutTerminal = TerminalProp->GetPropertyValue_InContainer(Instance);
			}
		}
		if (!Found)
		{
			if (const FObjectPropertyBase* AssetProp = CastField<FObjectPropertyBase>(Asset->GetClass()->FindPropertyByName(TEXT("DataflowAsset"))))
			{
				Found = AssetProp->GetObjectPropertyValue_InContainer(Asset);
			}
		}
		if (!Found)
		{
			TArray<UObject*> Inner;
			MCPGetDirectSubobjects(Asset, Inner);
			for (UObject* Obj : Inner)
			{
				if (Obj && Obj->IsA(Dataflow)) { Found = Obj; break; }
			}
		}
		return (Found && Found->IsA(Dataflow)) ? Found : nullptr;
	}

	/** A CRC of the object's serialized state, so the result can say whether
	 *  the evaluation wrote anything. */
	uint32 Fingerprint(UObject* Obj)
	{
		// Every evaluation stamps a fresh state GUID (a Geometry Collection's
		// StateGuid) whether or not the data moved, so the asset's own GUIDs are
		// zeroed for the hash and put back after.
		TArray<TPair<FGuid*, FGuid>> Saved;
		for (TFieldIterator<FStructProperty> It(Obj->GetClass()); It; ++It)
		{
			if (It->Struct != TBaseStructure<FGuid>::Get()) continue;
			FGuid* Guid = It->ContainerPtrToValuePtr<FGuid>(Obj);
			Saved.Add({ Guid, *Guid });
			Guid->Invalidate();
		}
		TArray<uint8> Bytes;
		FObjectWriter Writer(Obj, Bytes);
		for (const TPair<FGuid*, FGuid>& Pair : Saved) *Pair.Key = Pair.Value;
		return FCrc::MemCrc32(Bytes.GetData(), Bytes.Num());
	}

	/** Root and transform count of a Geometry Collection, read by property
	 *  name since GeometryCollectionEngine is not linked. */
	TSharedPtr<FJsonObject> GeometryCollectionSummary(UObject* Asset)
	{
		const FIntProperty* RootProp = CastField<FIntProperty>(Asset->GetClass()->FindPropertyByName(TEXT("RootIndex")));
		const FArrayProperty* BfsProp = CastField<FArrayProperty>(Asset->GetClass()->FindPropertyByName(TEXT("BreadthFirstTransformIndices")));
		if (!RootProp && !BfsProp) return nullptr;
		TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
		if (RootProp) Out->SetNumberField(TEXT("rootIndex"), RootProp->GetPropertyValue_InContainer(Asset));
		if (BfsProp)
		{
			FScriptArrayHelper Helper(BfsProp, BfsProp->ContainerPtrToValuePtr<void>(Asset));
			Out->SetNumberField(TEXT("transformCount"), Helper.Num());
		}
		return Out;
	}

	/** Calls a static UDataflowBlueprintLibrary function with object and name
	 *  arguments keyed by parameter name. False when the function is missing. */
	bool CallLibrary(const TCHAR* FuncName, const TMap<FName, UObject*>& Objects, const TMap<FName, FName>& Names, bool& bOutReturn)
	{
		UClass* Cls = LibraryClass();
		UFunction* Func = Cls ? Cls->FindFunctionByName(FName(FuncName)) : nullptr;
		if (!Func) return false;
		uint8* Buffer = (uint8*)FMemory_Alloca(FMath::Max<int32>(Func->ParmsSize, 1));
		FMemory::Memzero(Buffer, FMath::Max<int32>(Func->ParmsSize, 1));
		Func->InitializeStruct(Buffer);
		for (const TPair<FName, UObject*>& Pair : Objects)
		{
			if (FObjectPropertyBase* Prop = CastField<FObjectPropertyBase>(Func->FindPropertyByName(Pair.Key)))
			{
				Prop->SetObjectPropertyValue_InContainer(Buffer, Pair.Value);
			}
		}
		for (const TPair<FName, FName>& Pair : Names)
		{
			if (FNameProperty* Prop = CastField<FNameProperty>(Func->FindPropertyByName(Pair.Key)))
			{
				Prop->SetPropertyValue_InContainer(Buffer, Pair.Value);
			}
		}
		Cls->GetDefaultObject()->ProcessEvent(Func, Buffer);
		bOutReturn = true;
		if (FBoolProperty* Ret = CastField<FBoolProperty>(Func->GetReturnProperty()))
		{
			bOutReturn = Ret->GetPropertyValue_InContainer(Buffer);
		}
		Func->DestroyStruct(Buffer);
		return true;
	}
}

TSharedPtr<FJsonValue> FDataflowHandlers::EvaluateTerminal(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	const FString DataflowPath = OptionalString(Params, TEXT("dataflowPath"));
	const FString TerminalParam = OptionalString(Params, TEXT("terminalName"));
	const bool bSave = OptionalBool(Params, TEXT("save"), true);

	UClass* DataflowClass = MCPDataflow::DataflowClass();
	if (!DataflowClass || !MCPDataflow::LibraryClass())
	{
		return MCPError(TEXT("The DataflowEngine module is not loaded in this editor, so there is no Dataflow graph to evaluate."));
	}

	UObject* Asset = MCPLoadAssetObject(AssetPath);
	if (!Asset) return MCPError(FString::Printf(TEXT("Asset not found: %s"), *AssetPath));
	if (Asset->IsA(DataflowClass))
	{
		return MCPError(FString::Printf(TEXT("'%s' is the Dataflow graph itself. Pass the asset it generates (a Geometry Collection, for one) as assetPath, and this graph as dataflowPath."), *AssetPath));
	}

	FName AssetTerminal = NAME_None;
	UObject* Dataflow = nullptr;
	if (!DataflowPath.IsEmpty())
	{
		Dataflow = MCPLoadAssetObject(DataflowPath);
		if (!Dataflow) Dataflow = FindObject<UObject>(nullptr, *DataflowPath);
		if (!Dataflow || !Dataflow->IsA(DataflowClass))
		{
			return MCPError(FString::Printf(TEXT("'%s' is not a Dataflow asset."), *DataflowPath));
		}
		MCPDataflow::FindAssetDataflow(Asset, DataflowClass, AssetTerminal);
	}
	else
	{
		Dataflow = MCPDataflow::FindAssetDataflow(Asset, DataflowClass, AssetTerminal);
		if (!Dataflow)
		{
			return MCPError(FString::Printf(TEXT("'%s' (%s) has no Dataflow graph assigned. Pass dataflowPath, or assign one first."),
				*AssetPath, *Asset->GetClass()->GetName()));
		}
	}

	const FName Terminal = TerminalParam.IsEmpty() ? AssetTerminal : FName(*TerminalParam);
	const uint32 Before = MCPDataflow::Fingerprint(Asset);
	const TSharedPtr<FJsonObject> SummaryBefore = MCPDataflow::GeometryCollectionSummary(Asset);

	Asset->Modify();
	bool bReturned = true;
	FString Mode;
	if (!Terminal.IsNone())
	{
		Mode = TEXT("terminal");
		if (!MCPDataflow::CallLibrary(TEXT("EvaluateTerminalNodeByName"),
			{ { TEXT("Dataflow"), Dataflow }, { TEXT("ResultAsset"), Asset } },
			{ { TEXT("TerminalNodeName"), Terminal } }, bReturned))
		{
			return MCPError(TEXT("This engine's Dataflow library has no EvaluateTerminalNodeByName."));
		}
	}
	else
	{
		Mode = TEXT("allTerminals");
		if (!MCPDataflow::CallLibrary(TEXT("EvaluateDataflow"),
			{ { TEXT("Dataflow"), Dataflow }, { TEXT("AssetToUpdate"), Asset } }, {}, bReturned))
		{
			return MCPError(TEXT("The asset names no terminal node and this engine's Dataflow library cannot evaluate every terminal. Pass terminalName."));
		}
	}

	const uint32 After = MCPDataflow::Fingerprint(Asset);
	const bool bChanged = Before != After;
	if (bChanged)
	{
		Asset->PostEditChange();
		Asset->MarkPackageDirty();
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), Asset->GetPathName());
	Result->SetStringField(TEXT("assetClass"), Asset->GetClass()->GetName());
	Result->SetStringField(TEXT("dataflow"), Dataflow->GetPathName());
	Result->SetStringField(TEXT("mode"), Mode);
	if (!Terminal.IsNone()) Result->SetStringField(TEXT("terminalName"), Terminal.ToString());
	Result->SetBoolField(TEXT("evaluated"), bReturned);
	Result->SetBoolField(TEXT("changed"), bChanged);
	if (SummaryBefore.IsValid()) Result->SetObjectField(TEXT("before"), SummaryBefore);
	if (TSharedPtr<FJsonObject> SummaryAfter = MCPDataflow::GeometryCollectionSummary(Asset))
	{
		Result->SetObjectField(TEXT("geometryCollection"), SummaryAfter);
	}
	if (!bChanged)
	{
		Result->SetStringField(TEXT("warning"), FString::Printf(TEXT(
			"The evaluation left '%s' unchanged. Either the graph already produced this result, or no terminal node named '%s' "
			"writes this asset; dataflow(epic_get_graph_structure) lists the graph's nodes."),
			*Asset->GetName(), Terminal.IsNone() ? TEXT("(any)") : *Terminal.ToString()));
	}

	if (bChanged && bSave)
	{
		FString SaveError;
		const bool bSaved = SaveAssetPackageChecked(Asset, SaveError);
		MCPNoteSaveOutcome(Result, Asset->GetPathName(), bSaved, SaveError);
	}
	if (bChanged)
	{
		MCPSetUpdated(Result);
		MCPSetNoRollback(Result, TEXT("The asset's previous generated data is not kept. Re-evaluate after reverting the graph, or restore the asset from source control."));
	}
	else
	{
		MCPSetExisted(Result);
	}
	return MCPResult(Result);
}

void FDataflowHandlers::RegisterHandlers(FMCPHandlerRegistry& Registry)
{
	FMCPHandlerRegistry::FCategoryScope CategoryScope(Registry, TEXT("dataflow"));
	using EType = EMCPParamType;
	Registry.RegisterHandler(TEXT("dataflow_evaluate_terminal"), &EvaluateTerminal, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("The asset the graph generates, such as a Geometry Collection")),
		MCPParam::Optional(TEXT("dataflowPath"), EType::String, TEXT("Dataflow graph to run, an asset or an embedded object path; default the graph the asset has assigned")),
		MCPParam::Optional(TEXT("terminalName"), EType::String, TEXT("Terminal node to evaluate; default the asset's own terminal, else every terminal")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the asset when the evaluation changed it (default true)")).Default(true),
	});
}
