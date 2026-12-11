// Control Rig editing (#1932): replace a rig's bone hierarchy from another
// skeleton, and set the default value of a pin on a RigVM node. Both were
// reachable only through execute_python with the hierarchy and RigVM
// controllers. The rig's controller is reached through its GetControllerByName
// UFUNCTION, which every supported engine exposes on the rig blueprint class
// even though the C++ class that declares it moved in 5.7.
//
// Translation-unit partition of FAnimationHandlers; registration lives in
// AnimationHandlers.cpp.

#include "AnimationHandlers.h"
#include "HandlerUtils.h"

#include "Engine/Blueprint.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/Skeleton.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyController.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMGraph.h"
#include "RigVMModel/RigVMNode.h"
#include "RigVMModel/RigVMPin.h"
#include "ScopedTransaction.h"
#include "UObject/UnrealType.h"
#include "Algo/Reverse.h"

namespace
{
	URigHierarchy* MCPRigEditHierarchy(UBlueprint* Blueprint)
	{
		FObjectProperty* Prop = CastField<FObjectProperty>(Blueprint->GetClass()->FindPropertyByName(TEXT("Hierarchy")));
		return Prop ? Cast<URigHierarchy>(Prop->GetObjectPropertyValue_InContainer(Blueprint)) : nullptr;
	}

	/** Calls a UFUNCTION that takes at most one FString and returns an object, by reflection. */
	UObject* MCPRigEditCallObjectGetter(UObject* Target, const TCHAR* FunctionName, const FString& StringArg)
	{
		UFunction* Fn = Target ? Target->FindFunction(FunctionName) : nullptr;
		if (!Fn) return nullptr;
		uint8* Frame = static_cast<uint8*>(FMemory_Alloca(Fn->ParmsSize));
		FMemory::Memzero(Frame, Fn->ParmsSize);
		FObjectPropertyBase* ReturnProp = nullptr;
		for (TFieldIterator<FProperty> It(Fn); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			It->InitializeValue_InContainer(Frame);
			if (It->HasAnyPropertyFlags(CPF_ReturnParm)) ReturnProp = CastField<FObjectPropertyBase>(*It);
			else if (FStrProperty* Str = CastField<FStrProperty>(*It)) Str->SetPropertyValue_InContainer(Frame, StringArg);
		}
		Target->ProcessEvent(Fn, Frame);
		UObject* Out = ReturnProp ? ReturnProp->GetObjectPropertyValue_InContainer(Frame) : nullptr;
		for (TFieldIterator<FProperty> It(Fn); It && It->HasAnyPropertyFlags(CPF_Parm); ++It) It->DestroyValue_InContainer(Frame);
		return Out;
	}

	/** Asks the rig to rebuild its VM after an edit, when the class offers it. */
	void MCPRigEditRequestRecompile(UBlueprint* Blueprint)
	{
		if (UFunction* Fn = Blueprint->FindFunction(TEXT("RequestAutoVMRecompilation")))
		{
			if (Fn->ParmsSize == 0) Blueprint->ProcessEvent(Fn, nullptr);
		}
		Blueprint->MarkPackageDirty();
	}

	/** The rig controller records each edit as one undo transaction, so one editor undo is the inverse. */
	TSharedPtr<FJsonObject> MCPRigEditUndoPayload()
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetNumberField(TEXT("steps"), 1);
		Payload->SetStringField(TEXT("direction"), TEXT("undo"));
		return Payload;
	}

	/** The rig and the controller of one of its graphs, or an error answer. */
	TSharedPtr<FJsonValue> MCPRigEditOpen(const FString& AssetPath, const FString& GraphName, UBlueprint*& OutBlueprint, URigVMController*& OutController)
	{
		OutBlueprint = Cast<UBlueprint>(MCPLoadAssetObject(AssetPath));
		if (!OutBlueprint) return MCPError(FString::Printf(TEXT("Failed to load a Control Rig at '%s'"), *AssetPath));
		OutController = Cast<URigVMController>(MCPRigEditCallObjectGetter(OutBlueprint, TEXT("GetControllerByName"), GraphName));
		if (!OutController || !OutController->GetGraph())
		{
			return MCPError(FString::Printf(TEXT("No RigVM graph '%s' on %s. read_control_rig_graph lists the graphs; leave graphName out for the main one."),
				*GraphName, *AssetPath));
		}
		return nullptr;
	}

	USkeleton* MCPRigEditSkeletonOf(UObject* Asset)
	{
		if (USkeleton* Skeleton = Cast<USkeleton>(Asset)) return Skeleton;
		if (USkeletalMesh* Mesh = Cast<USkeletalMesh>(Asset)) return Mesh->GetSkeleton();
		return nullptr;
	}
}

TSharedPtr<FJsonValue> FAnimationHandlers::SetControlRigHierarchyFromAsset(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("sourceAsset"), TEXT("replaceExisting"), TEXT("removeObsolete"), TEXT("clearBones") });
	FString AssetPath, SourcePath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	if (auto Err = RequireString(Params, TEXT("sourceAsset"), SourcePath)) return Err;
	const bool bReplace = OptionalBool(Params, TEXT("replaceExisting"), true);
	const bool bRemoveObsolete = OptionalBool(Params, TEXT("removeObsolete"), true);
	const bool bClear = OptionalBool(Params, TEXT("clearBones"), false);

	UBlueprint* Blueprint = Cast<UBlueprint>(MCPLoadAssetObject(AssetPath));
	if (!Blueprint) return MCPError(FString::Printf(TEXT("Failed to load a Control Rig at '%s'"), *AssetPath));
	URigHierarchy* Hierarchy = MCPRigEditHierarchy(Blueprint);
	if (!Hierarchy) return MCPError(TEXT("The asset has no rig hierarchy. Is it a Control Rig?"));
	USkeleton* Skeleton = MCPRigEditSkeletonOf(MCPLoadAssetObject(SourcePath));
	if (!Skeleton) return MCPError(FString::Printf(TEXT("'%s' is not a Skeleton or a SkeletalMesh with a skeleton"), *SourcePath));
	URigHierarchyController* Controller = Hierarchy->GetController(true);
	if (!Controller) return MCPError(TEXT("The rig hierarchy has no controller to edit it with"));

	const TArray<FRigElementKey> BonesBefore = Hierarchy->GetBoneKeys(true);
	FScopedTransaction Transaction(NSLOCTEXT("UEMCP", "ControlRigImportBones", "Import Control Rig Bones"));
	Blueprint->Modify();
	int32 Cleared = 0;
	if (bClear)
	{
		// Leaves first, so no bone is removed while it still has children.
		TArray<FRigElementKey> Doomed = BonesBefore;
		Algo::Reverse(Doomed);
		for (const FRigElementKey& Key : Doomed)
		{
			if (Controller->RemoveElement(Key)) ++Cleared;
		}
	}
	const TArray<FRigElementKey> Imported = Controller->ImportBones(Skeleton, NAME_None, bReplace, bRemoveObsolete);
	MCPRigEditRequestRecompile(Blueprint);

	const TArray<FRigElementKey> BonesAfter = Hierarchy->GetBoneKeys(true);
	TArray<TSharedPtr<FJsonValue>> Names;
	for (int32 i = 0; i < BonesAfter.Num() && i < 500; ++i) Names.Add(MakeShared<FJsonValueString>(BonesAfter[i].Name.ToString()));
	TSharedPtr<FJsonObject> Result = MCPSuccess();
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("assetPath"), Blueprint->GetPathName());
	Result->SetStringField(TEXT("skeleton"), Skeleton->GetPathName());
	Result->SetNumberField(TEXT("bonesBefore"), BonesBefore.Num());
	Result->SetNumberField(TEXT("bonesCleared"), Cleared);
	Result->SetNumberField(TEXT("bonesImported"), Imported.Num());
	Result->SetNumberField(TEXT("bonesAfter"), BonesAfter.Num());
	Result->SetArrayField(TEXT("bones"), Names);
	Result->SetStringField(TEXT("note"), TEXT("Nodes that name a bone the new skeleton lacks keep the old name; read_control_rig_graph shows them. editor(undo) reverts the import."));
	MCPSetRollback(Result, TEXT("undo_redo_steps"), MCPRigEditUndoPayload());
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAnimationHandlers::SetControlRigPinDefault(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("graphName"), TEXT("pinPath"), TEXT("value") });
	FString AssetPath, PinPath, Value;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	if (auto Err = RequireString(Params, TEXT("pinPath"), PinPath)) return Err;
	if (!TryGetStringParam(Params, TEXT("value"), Value))
	{
		const TSharedPtr<FJsonValue> Raw = TryGetParam(Params, TEXT("value"));
		if (!Raw.IsValid()) return MCPError(TEXT("value is the pin's new default, as export text such as '(Type=Bone,Name=\"spine_01\")' or 1.5"));
		double Number = 0.0;
		bool bBool = false;
		if (Raw->TryGetNumber(Number)) Value = FString::SanitizeFloat(Number);
		else if (Raw->TryGetBool(bBool)) Value = bBool ? TEXT("True") : TEXT("False");
		else return MCPError(TEXT("value is export text, a number or a boolean"));
	}
	const FString GraphName = OptionalString(Params, TEXT("graphName"));

	UBlueprint* Blueprint = nullptr;
	URigVMController* Controller = nullptr;
	if (auto Err = MCPRigEditOpen(AssetPath, GraphName, Blueprint, Controller)) return Err;
	URigVMGraph* Graph = Controller->GetGraph();
	URigVMPin* Pin = Graph->FindPin(PinPath);
	if (!Pin)
	{
		return MCPError(FString::Printf(TEXT("No pin '%s' in graph %s. Pin paths are Node.Pin or Node.Pin.SubPin, as read_control_rig_graph reports them in pinPath."),
			*PinPath, *Graph->GetName()));
	}
	const FString Previous = Pin->GetDefaultValue();
	if (!Controller->SetPinDefaultValue(PinPath, Value))
	{
		return MCPError(FString::Printf(TEXT("The rig refused '%s' for %s (%s). Use the pin's export text form; read_control_rig_graph shows the current defaultValue."),
			*Value, *PinPath, *Pin->GetCPPType()));
	}
	MCPRigEditRequestRecompile(Blueprint);
	URigVMPin* After = Graph->FindPin(PinPath);

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("assetPath"), Blueprint->GetPathName());
	Result->SetStringField(TEXT("graph"), Graph->GetName());
	Result->SetStringField(TEXT("pinPath"), PinPath);
	Result->SetStringField(TEXT("cppType"), Pin->GetCPPType());
	Result->SetStringField(TEXT("previousValue"), Previous);
	Result->SetStringField(TEXT("value"), After ? After->GetDefaultValue() : Value);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), Blueprint->GetPathName());
	if (!GraphName.IsEmpty()) Payload->SetStringField(TEXT("graphName"), GraphName);
	Payload->SetStringField(TEXT("pinPath"), PinPath);
	Payload->SetStringField(TEXT("value"), Previous);
	MCPSetRollback(Result, TEXT("set_control_rig_pin_default"), Payload);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAnimationHandlers::AddControlRigNode(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("graphName"), TEXT("unitStruct"), TEXT("nodeName"), TEXT("position") });
	FString AssetPath, UnitStruct;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	if (auto Err = RequireString(Params, TEXT("unitStruct"), UnitStruct)) return Err;
	const FString NodeName = OptionalString(Params, TEXT("nodeName"));
	FVector Position = FVector::ZeroVector;
	const TSharedPtr<FJsonObject>* PositionObj = nullptr;
	if (TryGetObjectParam(Params, TEXT("position"), PositionObj) && PositionObj && PositionObj->IsValid())
	{
		(*PositionObj)->TryGetNumberField(TEXT("x"), Position.X);
		(*PositionObj)->TryGetNumberField(TEXT("y"), Position.Y);
	}
	UBlueprint* Blueprint = nullptr;
	URigVMController* Controller = nullptr;
	if (auto Err = MCPRigEditOpen(AssetPath, OptionalString(Params, TEXT("graphName")), Blueprint, Controller)) return Err;

	// A bare struct name is looked up among loaded script structs, so RigUnit_TwoBoneIKSimplePerItem works as well as its path.
	FString StructPath = UnitStruct;
	if (!StructPath.Contains(TEXT("/")))
	{
		const FString Bare = StructPath.StartsWith(TEXT("F")) && StructPath.Len() > 1 && FChar::IsUpper(StructPath[1]) ? StructPath.Mid(1) : StructPath;
		UScriptStruct* Found = FindFirstObject<UScriptStruct>(*Bare, EFindFirstObjectOptions::NativeFirst);
		if (!Found) return MCPError(FString::Printf(TEXT("No unit struct named '%s'. Pass its path, e.g. /Script/ControlRig.RigUnit_SetBoneTransform"), *UnitStruct));
		StructPath = Found->GetPathName();
	}
	URigVMNode* Node = Controller->AddUnitNodeFromStructPath(StructPath, TEXT("Execute"), FVector2D(Position.X, Position.Y), NodeName);
	if (!Node) return MCPError(FString::Printf(TEXT("The rig could not add a node for '%s'. It must be a RigVM unit struct (a RigUnit_* struct)."), *StructPath));
	MCPRigEditRequestRecompile(Blueprint);

	TArray<TSharedPtr<FJsonValue>> Pins;
	for (URigVMPin* Pin : Node->GetPins())
	{
		TSharedPtr<FJsonObject> P = MakeShared<FJsonObject>();
		P->SetStringField(TEXT("pinPath"), Pin->GetPinPath());
		P->SetStringField(TEXT("cppType"), Pin->GetCPPType());
		P->SetStringField(TEXT("defaultValue"), Pin->GetDefaultValue());
		Pins.Add(MakeShared<FJsonValueObject>(P));
	}
	TSharedPtr<FJsonObject> Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("assetPath"), Blueprint->GetPathName());
	Result->SetStringField(TEXT("graph"), Controller->GetGraph()->GetName());
	Result->SetStringField(TEXT("nodeName"), Node->GetName());
	Result->SetStringField(TEXT("unitStruct"), StructPath);
	Result->SetArrayField(TEXT("pins"), Pins);
	MCPSetRollback(Result, TEXT("undo_redo_steps"), MCPRigEditUndoPayload());
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAnimationHandlers::LinkControlRigPins(const TSharedPtr<FJsonObject>& Params)
{
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("graphName"), TEXT("fromPin"), TEXT("toPin") });
	FString AssetPath, FromPin, ToPin;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	if (auto Err = RequireString(Params, TEXT("fromPin"), FromPin)) return Err;
	if (auto Err = RequireString(Params, TEXT("toPin"), ToPin)) return Err;
	UBlueprint* Blueprint = nullptr;
	URigVMController* Controller = nullptr;
	if (auto Err = MCPRigEditOpen(AssetPath, OptionalString(Params, TEXT("graphName")), Blueprint, Controller)) return Err;
	URigVMGraph* Graph = Controller->GetGraph();
	for (const FString& Path : { FromPin, ToPin })
	{
		if (!Graph->FindPin(Path)) return MCPError(FString::Printf(TEXT("No pin '%s' in graph %s; read_control_rig_graph lists pinPath for every pin"), *Path, *Graph->GetName()));
	}
	if (!Controller->AddLink(FromPin, ToPin))
	{
		return MCPError(FString::Printf(TEXT("The rig refused to link %s to %s: the types must match and the second must be an input"), *FromPin, *ToPin));
	}
	MCPRigEditRequestRecompile(Blueprint);
	TSharedPtr<FJsonObject> Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("graph"), Graph->GetName());
	Result->SetStringField(TEXT("fromPin"), FromPin);
	Result->SetStringField(TEXT("toPin"), ToPin);
	MCPSetRollback(Result, TEXT("undo_redo_steps"), MCPRigEditUndoPayload());
	return MCPResult(Result);
}
