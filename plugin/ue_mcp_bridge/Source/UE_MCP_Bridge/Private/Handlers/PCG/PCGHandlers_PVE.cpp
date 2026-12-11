// pve_export (#2088): run a Procedural Vegetation asset's Export nodes with no
// dialog. UE 5.9's Procedural Vegetation Editor subsystem exports a graph from
// its latest execution with each node's saved settings, the same code path as
// the toolbar Export. The plugin is experimental and optional, so the
// subsystem is found by class path and its functions are called by reflection;
// an engine without it gets a clear error naming the dialog route instead.

#include "PCGHandlers.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "EditorSubsystem.h"
#include "JsonObjectConverter.h"
#include "UObject/UnrealType.h"

namespace MCPPve
{
	UObject* Subsystem(FString& OutError)
	{
		UClass* Cls = FindObject<UClass>(nullptr, TEXT("/Script/ProceduralVegetationEditor.ProceduralVegetationEditorSubsystem"));
		if (!Cls)
		{
			OutError = TEXT("The Procedural Vegetation Editor subsystem with a scriptable Export is not available: it ships with UE 5.9's Procedural Vegetation Editor plugin, enabled in the project. ")
				TEXT("On an earlier engine, press the toolbar Export, then answer the Modify Export Settings window with editor(respond_to_dialog, buttonLabel='Export').");
			return nullptr;
		}
		UEditorSubsystem* Sub = GEditor ? GEditor->GetEditorSubsystemBase(Cls) : nullptr;
		if (!Sub) OutError = TEXT("The Procedural Vegetation Editor subsystem is not running in this editor.");
		return Sub;
	}

	/** Call Fn on Target with Args by parameter name; the return value comes back as JSON. */
	bool Call(UObject* Target, const TCHAR* FnName, const TMap<FString, TSharedPtr<FJsonValue>>& Args, TSharedPtr<FJsonValue>& OutReturn, FString& OutError)
	{
		UFunction* Fn = Target->FindFunction(FName(FnName));
		if (!Fn)
		{
			OutError = FString::Printf(TEXT("%s has no function %s in this engine version."), *Target->GetClass()->GetName(), FnName);
			return false;
		}
		uint8* Buffer = static_cast<uint8*>(FMemory_Alloca_Aligned(Fn->ParmsSize, Fn->GetMinAlignment()));
		Fn->InitializeStruct(Buffer);
		bool bOk = true;
		FProperty* ReturnProp = nullptr;
		for (TFieldIterator<FProperty> It(Fn); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_ReturnParm)) { ReturnProp = *It; continue; }
			const TSharedPtr<FJsonValue>* Arg = Args.Find(It->GetName());
			if (!Arg || !Arg->IsValid()) continue;
			void* Value = It->ContainerPtrToValuePtr<void>(Buffer);
			if (FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(*It))
			{
				UObject* Obj = (*Arg)->Type == EJson::String ? StaticLoadObject(UObject::StaticClass(), nullptr, *(*Arg)->AsString()) : nullptr;
				if (!Obj) { OutError = FString::Printf(TEXT("Could not load %s '%s'."), *It->GetName(), *(*Arg)->AsString()); bOk = false; break; }
				ObjProp->SetObjectPropertyValue(Value, Obj);
			}
			else if (!FJsonObjectConverter::JsonValueToUProperty(*Arg, *It, Value, 0, 0))
			{
				OutError = FString::Printf(TEXT("%s could not take the value given for %s."), FnName, *It->GetName());
				bOk = false;
				break;
			}
		}
		if (bOk)
		{
			Target->ProcessEvent(Fn, Buffer);
			if (ReturnProp)
			{
				if (FObjectPropertyBase* ObjRet = CastField<FObjectPropertyBase>(ReturnProp))
				{
					UObject* Obj = ObjRet->GetObjectPropertyValue(ReturnProp->ContainerPtrToValuePtr<void>(Buffer));
					if (Obj) OutReturn = MakeShared<FJsonValueString>(Obj->GetPathName());
					else OutReturn = MakeShared<FJsonValueNull>();
				}
				else
				{
					OutReturn = FJsonObjectConverter::UPropertyToJsonValue(ReturnProp, ReturnProp->ContainerPtrToValuePtr<void>(Buffer));
				}
			}
		}
		Fn->DestroyStruct(Buffer);
		return bOk;
	}
}

TSharedPtr<FJsonValue> FPCGHandlers::PveExport(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("op"), TEXT("exportNode"), TEXT("save"), TEXT("overwriteExisting") });
	const FString Op = OptionalString(Params, TEXT("op"), TEXT("export")).ToLower();
	const FString AssetPath = OptionalString(Params, TEXT("assetPath"));
	const FString ExportNode = OptionalString(Params, TEXT("exportNode"));
	const bool bSave = OptionalBool(Params, TEXT("save"), false);
	const bool bOverwrite = OptionalBool(Params, TEXT("overwriteExisting"), false);

	static const TMap<FString, const TCHAR*> Functions = {
		{ TEXT("support"), TEXT("GetExportSupport") },
		{ TEXT("settings"), TEXT("GetExportSettings") },
		{ TEXT("execute"), TEXT("ExecuteGraph") },
		{ TEXT("export"), TEXT("Export") },
		{ TEXT("state"), TEXT("GetExportState") },
		{ TEXT("cancel"), TEXT("CancelExport") },
	};
	const TCHAR* const* FnName = Functions.Find(Op);
	if (!FnName) return MCPError(TEXT("op must be support, settings, execute, export, state or cancel"));
	if (Op != TEXT("support") && AssetPath.IsEmpty()) return MCPError(FString::Printf(TEXT("op %s needs assetPath, the Procedural Vegetation asset or its graph"), *Op));

	FString Error;
	UObject* Sub = MCPPve::Subsystem(Error);
	if (!Sub) return MCPError(Error);

	TMap<FString, TSharedPtr<FJsonValue>> Args;
	if (!AssetPath.IsEmpty()) Args.Add(TEXT("GraphOrAsset"), MakeShared<FJsonValueString>(AssetPath));
	Args.Add(TEXT("ExportNode"), MakeShared<FJsonValueString>(ExportNode));
	Args.Add(TEXT("bSave"), MakeShared<FJsonValueBoolean>(bSave));
	Args.Add(TEXT("bOverwriteExisting"), MakeShared<FJsonValueBoolean>(bOverwrite));

	TSharedPtr<FJsonValue> Return;
	if (!MCPPve::Call(Sub, *FnName, Args, Return, Error)) return MCPError(Error);

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("op"), Op);
	if (!AssetPath.IsEmpty()) Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetField(TEXT("result"), Return.IsValid() ? Return : MakeShared<FJsonValueNull>());
	// The subsystem runs the work over later frames and reports no changed
	// flag of its own, so this call cannot say whether anything changed.
	Result->SetBoolField(TEXT("idempotencyObservable"), false);
	Result->SetStringField(TEXT("idempotencyNote"), TEXT("The Procedural Vegetation subsystem does the work on later frames; read op='state' for what it did."));
	if (Op == TEXT("export") || Op == TEXT("execute"))
	{
		// Both run over later editor frames; the state op reports progress and,
		// once finished, each node's status, created assets and warnings.
		TSharedPtr<FJsonValue> State;
		FString StateError;
		if (MCPPve::Call(Sub, Op == TEXT("export") ? TEXT("GetExportState") : TEXT("GetExecutionState"), Args, State, StateError) && State.IsValid())
		{
			Result->SetField(TEXT("state"), State);
		}
		Result->SetStringField(TEXT("next"), Op == TEXT("export")
			? TEXT("Poll pcg(pve_export, op='state') until the export finishes; its result lists each node's created assets and warnings.")
			: TEXT("Then call pcg(pve_export, op='export'); an export started while the graph executes waits for it."));
		if (Op == TEXT("export"))
		{
			MCPSetNoRollback(Result, TEXT("an export writes new assets; delete them with asset(delete) using the paths the state op reports"));
		}
	}
	return MCPResult(Result);
}
