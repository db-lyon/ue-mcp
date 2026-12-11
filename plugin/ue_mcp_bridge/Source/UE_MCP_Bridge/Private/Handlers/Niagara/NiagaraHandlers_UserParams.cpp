// #2044: user parameters (User.*) on a Niagara system, added with a type and a
// default and removed again: what the "+" in the system's User Parameters panel
// does. They live in the system's exposed parameter store, which a component
// overrides per instance (niagara(set_parameter)) and a module input links to
// (niagara(link_module_input)).

#include "NiagaraHandlers.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "NiagaraDataInterfaceColorCurve.h"
#include "NiagaraDataInterfaceCurve.h"
#include "NiagaraDataInterfaceVectorCurve.h"
#include "NiagaraSystem.h"
#include "NiagaraTypes.h"
#include "NiagaraUserRedirectionParameterStore.h"
#include "ScopedTransaction.h"

namespace MCPNiagaraUserParams
{
	struct FTypeChoice { const TCHAR* Name; int32 Floats; };

	bool ResolveType(const FString& In, FNiagaraTypeDefinition& Out, int32& OutFloats)
	{
		const FString T = In.ToLower();
		OutFloats = 0;
		if (T == TEXT("float")) { Out = FNiagaraTypeDefinition::GetFloatDef(); OutFloats = 1; return true; }
		if (T == TEXT("int") || T == TEXT("int32")) { Out = FNiagaraTypeDefinition::GetIntDef(); return true; }
		if (T == TEXT("bool")) { Out = FNiagaraTypeDefinition::GetBoolDef(); return true; }
		if (T == TEXT("vector2") || T == TEXT("vec2")) { Out = FNiagaraTypeDefinition::GetVec2Def(); OutFloats = 2; return true; }
		if (T == TEXT("vector") || T == TEXT("vector3") || T == TEXT("vec3")) { Out = FNiagaraTypeDefinition::GetVec3Def(); OutFloats = 3; return true; }
		if (T == TEXT("position")) { Out = FNiagaraTypeDefinition::GetPositionDef(); OutFloats = 3; return true; }
		if (T == TEXT("vector4") || T == TEXT("vec4")) { Out = FNiagaraTypeDefinition::GetVec4Def(); OutFloats = 4; return true; }
		if (T == TEXT("color") || T == TEXT("linearcolor")) { Out = FNiagaraTypeDefinition::GetColorDef(); OutFloats = 4; return true; }
		// Curve data interfaces, edited afterwards with set_curve_data_interface (#1862).
		if (T == TEXT("floatcurve") || T == TEXT("curve")) { Out = FNiagaraTypeDefinition(UNiagaraDataInterfaceCurve::StaticClass()); return true; }
		if (T == TEXT("colorcurve")) { Out = FNiagaraTypeDefinition(UNiagaraDataInterfaceColorCurve::StaticClass()); return true; }
		if (T == TEXT("vectorcurve")) { Out = FNiagaraTypeDefinition(UNiagaraDataInterfaceVectorCurve::StaticClass()); return true; }
		return false;
	}

	FString TypeName(const FNiagaraTypeDefinition& Type)
	{
		if (Type == FNiagaraTypeDefinition::GetFloatDef()) return TEXT("float");
		if (Type == FNiagaraTypeDefinition::GetIntDef()) return TEXT("int");
		if (Type == FNiagaraTypeDefinition::GetBoolDef()) return TEXT("bool");
		if (Type == FNiagaraTypeDefinition::GetVec2Def()) return TEXT("vector2");
		if (Type == FNiagaraTypeDefinition::GetVec3Def()) return TEXT("vector");
		if (Type == FNiagaraTypeDefinition::GetPositionDef()) return TEXT("position");
		if (Type == FNiagaraTypeDefinition::GetVec4Def()) return TEXT("vector4");
		if (Type == FNiagaraTypeDefinition::GetColorDef()) return TEXT("color");
		if (Type.GetClass() == UNiagaraDataInterfaceCurve::StaticClass()) return TEXT("floatCurve");
		if (Type.GetClass() == UNiagaraDataInterfaceColorCurve::StaticClass()) return TEXT("colorCurve");
		if (Type.GetClass() == UNiagaraDataInterfaceVectorCurve::StaticClass()) return TEXT("vectorCurve");
		return Type.GetName();
	}

	/** Floats from a number, an array, or an {x,y,z,w} / {r,g,b,a} object. */
	bool ReadFloats(const TSharedPtr<FJsonValue>& Value, int32 Count, TArray<float>& Out, FString& Error)
	{
		Out.Init(0.f, Count);
		if (Count == 4) Out[3] = 1.f;
		double Number = 0;
		const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (Count == 1 && Value->TryGetNumber(Number)) { Out[0] = (float)Number; }
		else if (Value->TryGetArray(Array) && Array->Num() >= FMath::Min(Count, 3))
		{
			for (int32 I = 0; I < Count && I < Array->Num(); ++I)
			{
				if (!(*Array)[I]->TryGetNumber(Number)) { Error = TEXT("every array element must be a number"); return false; }
				Out[I] = (float)Number;
			}
		}
		else if (Value->TryGetObject(Object))
		{
			static const TCHAR* XYZW[] = { TEXT("x"), TEXT("y"), TEXT("z"), TEXT("w") };
			static const TCHAR* RGBA[] = { TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a") };
			for (int32 I = 0; I < Count; ++I)
			{
				if ((*Object)->TryGetNumberField(XYZW[I], Number) || (*Object)->TryGetNumberField(RGBA[I], Number)) Out[I] = (float)Number;
				else if (I < 3 || Count != 4) { Error = FString::Printf(TEXT("the object has no '%s'"), XYZW[I]); return false; }
			}
		}
		else { Error = FString::Printf(TEXT("expected %d number(s)"), Count); return false; }
		for (float F : Out) if (!FMath::IsFinite(F)) { Error = TEXT("values must be finite"); return false; }
		return true;
	}

	TSharedPtr<FJsonValue> ValueJson(const FNiagaraUserRedirectionParameterStore& Store, const FNiagaraVariable& Var)
	{
		if (Var.IsDataInterface())
		{
			UNiagaraDataInterface* Interface = Store.GetDataInterface(Var);
			if (Interface) return MakeShared<FJsonValueString>(Interface->GetPathName());
			return MakeShared<FJsonValueNull>();
		}
		const uint8* Data = Store.GetParameterData(Var);
		if (!Data) return MakeShared<FJsonValueNull>();
		const FNiagaraTypeDefinition& Type = Var.GetType();
		if (Type == FNiagaraTypeDefinition::GetIntDef()) return MakeShared<FJsonValueNumber>(*reinterpret_cast<const int32*>(Data));
		if (Type == FNiagaraTypeDefinition::GetBoolDef()) return MakeShared<FJsonValueBoolean>(reinterpret_cast<const FNiagaraBool*>(Data)->GetValue());
		int32 Floats = 0;
		FNiagaraTypeDefinition Ignored;
		if (!ResolveType(TypeName(Type), Ignored, Floats) || Floats == 0) return MakeShared<FJsonValueNull>();
		const float* F = reinterpret_cast<const float*>(Data);
		if (Floats == 1) return MakeShared<FJsonValueNumber>(F[0]);
		TArray<TSharedPtr<FJsonValue>> Out;
		for (int32 I = 0; I < Floats; ++I) Out.Add(MakeShared<FJsonValueNumber>(F[I]));
		return MakeShared<FJsonValueArray>(Out);
	}

	FString UserName(const FString& Name)
	{
		const FString Trimmed = Name.TrimStartAndEnd();
		return Trimmed.StartsWith(TEXT("User."), ESearchCase::IgnoreCase) ? TEXT("User.") + Trimmed.Mid(5) : TEXT("User.") + Trimmed;
	}

	const FNiagaraVariable* Find(const TArray<FNiagaraVariable>& Vars, const FString& Name)
	{
		return Vars.FindByPredicate([&](const FNiagaraVariable& V) { return V.GetName().ToString().Equals(Name, ESearchCase::IgnoreCase); });
	}

	bool Finish(UNiagaraSystem* System, bool bSave, const TSharedPtr<FJsonObject>& Result)
	{
		System->MarkPackageDirty();
		System->RequestCompile(false);
		System->WaitForCompilationComplete(false, false);
		if (!bSave) return true;
		FString SaveError;
		const bool bSaved = SaveAssetPackageChecked(System, SaveError);
		MCPNoteSaveOutcome(Result, System->GetPathName(), bSaved, SaveError);
		return bSaved;
	}
}

TSharedPtr<FJsonValue> FNiagaraHandlers::AddUserParameter(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPNiagaraUserParams;
	MCPReadParamsAhead(Params, { TEXT("systemPath"), TEXT("name"), TEXT("type"), TEXT("defaultValue"), TEXT("save") });
	FString SystemPath, Name, TypeString;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;
	if (auto Err = RequireString(Params, TEXT("name"), Name)) return Err;
	TypeString = OptionalString(Params, TEXT("type"), TEXT("float"));
	const TSharedPtr<FJsonValue> Default = Params->TryGetField(TEXT("defaultValue"));
	const bool bSave = OptionalBool(Params, TEXT("save"), true);

	FNiagaraTypeDefinition Type;
	int32 Floats = 0;
	if (!ResolveType(TypeString, Type, Floats))
	{
		return MCPError(FString::Printf(TEXT("Unknown type '%s'. Use float, int, bool, vector2, vector, position, vector4, color, floatCurve, colorCurve or vectorCurve."), *TypeString));
	}
	if (Type.IsDataInterface() && Default.IsValid() && !Default->IsNull())
	{
		return MCPError(TEXT("A curve parameter takes no defaultValue; set its keys with niagara(set_curve_data_interface) after adding it."));
	}
	const FString FullName = UserName(Name);
	if (FullName.Len() <= 5 || FullName.Mid(5).Contains(TEXT(".")) || FullName.Mid(5).Contains(TEXT(" ")))
	{
		return MCPError(FString::Printf(TEXT("'%s' is not a usable parameter name: give one word, such as Tint, with or without the User. prefix."), *Name));
	}

	// Read the default before anything is looked up or written.
	TArray<uint8> Bytes;
	Bytes.SetNumZeroed(Type.GetSize());
	if (Default.IsValid() && !Default->IsNull())
	{
		if (Type == FNiagaraTypeDefinition::GetIntDef())
		{
			double Number = 0;
			if (!Default->TryGetNumber(Number) || FMath::RoundToDouble(Number) != Number) return MCPError(TEXT("defaultValue for an int parameter must be a whole number"));
			*reinterpret_cast<int32*>(Bytes.GetData()) = (int32)Number;
		}
		else if (Type == FNiagaraTypeDefinition::GetBoolDef())
		{
			bool bValue = false;
			if (!Default->TryGetBool(bValue)) return MCPError(TEXT("defaultValue for a bool parameter must be true or false"));
			reinterpret_cast<FNiagaraBool*>(Bytes.GetData())->SetValue(bValue);
		}
		else
		{
			TArray<float> Values;
			FString Error;
			if (!ReadFloats(Default, Floats, Values, Error)) return MCPError(FString::Printf(TEXT("defaultValue for a %s parameter: %s"), *TypeName(Type), *Error));
			FMemory::Memcpy(Bytes.GetData(), Values.GetData(), FMath::Min<int32>(Bytes.Num(), Values.Num() * sizeof(float)));
		}
	}
	else if (Floats == 4 && Type == FNiagaraTypeDefinition::GetColorDef())
	{
		reinterpret_cast<float*>(Bytes.GetData())[3] = 1.f;
	}

	TSharedPtr<FJsonValue> Error;
	UObject* Asset = MCPRequireAssetObject(SystemPath, Error, TEXT("NiagaraSystem"));
	if (!Asset) return Error;
	UNiagaraSystem* System = Cast<UNiagaraSystem>(Asset);
	if (!System) return MCPAssetWrongTypeError(SystemPath, Asset, TEXT("NiagaraSystem"));
	if (MCPIsProtectedAssetPath(System->GetPathName())) return MCPProtectedPathError(System->GetPathName());

	FNiagaraUserRedirectionParameterStore& Store = System->GetExposedParameters();
	TArray<FNiagaraVariable> Vars;
	Store.GetParameters(Vars);
	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("systemPath"), System->GetPathName());
	Result->SetStringField(TEXT("name"), FullName);
	if (const FNiagaraVariable* Existing = Find(Vars, FullName))
	{
		if (Existing->GetType() != Type)
		{
			return MCPError(FString::Printf(TEXT("'%s' already exists as %s. Remove it with niagara(remove_user_parameter) to change its type."), *FullName, *TypeName(Existing->GetType())));
		}
		MCPSetExisted(Result);
		Result->SetStringField(TEXT("type"), TypeName(Type));
		Result->SetField(TEXT("value"), ValueJson(Store, *Existing));
		Result->SetBoolField(TEXT("alreadyExists"), true);
		return MCPResult(Result);
	}

	FScopedTransaction Transaction(NSLOCTEXT("UEMCP", "AddNiagaraUserParameter", "Add Niagara User Parameter"));
	System->Modify();
	FNiagaraVariable Var(Type, FName(*FullName));
	const bool bInterface = Type.IsDataInterface();
	if (!bInterface) Var.SetData(Bytes.GetData());
	// A data interface parameter gets its own default object from the store.
	if (!Store.AddParameter(Var, /*bInitialize*/ true, /*bTriggerRebind*/ true))
	{
		return MCPError(FString::Printf(TEXT("The system's parameter store refused '%s'."), *FullName));
	}
	if (!bInterface) Store.SetParameterData(Bytes.GetData(), Var, /*bAdd*/ false);
	Store.OnInterfaceChange();

	Finish(System, bSave, Result);
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("type"), TypeName(Type));
	Result->SetField(TEXT("value"), ValueJson(Store, Var));
	Result->SetBoolField(TEXT("alreadyExists"), false);
	auto Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("systemPath"), System->GetPathName());
	Payload->SetStringField(TEXT("name"), FullName);
	MCPSetRollback(Result, TEXT("remove_niagara_user_parameter"), Payload);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::RemoveUserParameter(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPNiagaraUserParams;
	MCPReadParamsAhead(Params, { TEXT("systemPath"), TEXT("name"), TEXT("save") });
	FString SystemPath, Name;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;
	if (auto Err = RequireString(Params, TEXT("name"), Name)) return Err;
	const bool bSave = OptionalBool(Params, TEXT("save"), true);
	const FString FullName = UserName(Name);

	TSharedPtr<FJsonValue> Error;
	UObject* Asset = MCPRequireAssetObject(SystemPath, Error, TEXT("NiagaraSystem"));
	if (!Asset) return Error;
	UNiagaraSystem* System = Cast<UNiagaraSystem>(Asset);
	if (!System) return MCPAssetWrongTypeError(SystemPath, Asset, TEXT("NiagaraSystem"));
	if (MCPIsProtectedAssetPath(System->GetPathName())) return MCPProtectedPathError(System->GetPathName());

	FNiagaraUserRedirectionParameterStore& Store = System->GetExposedParameters();
	TArray<FNiagaraVariable> Vars;
	Store.GetParameters(Vars);
	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("systemPath"), System->GetPathName());
	Result->SetStringField(TEXT("name"), FullName);
	const FNiagaraVariable* Existing = Find(Vars, FullName);
	if (!Existing)
	{
		MCPSetExisted(Result);
		Result->SetBoolField(TEXT("removed"), false);
		Result->SetStringField(TEXT("note"), TEXT("The system has no such user parameter; nothing was changed."));
		return MCPResult(Result);
	}
	FNiagaraTypeDefinition KnownType;
	int32 KnownFloats = 0;
	// A data interface also counts as a UObject type, so test it first.
	const bool bCurve = Existing->IsDataInterface() && ResolveType(TypeName(Existing->GetType()), KnownType, KnownFloats);
	if (!bCurve && (Existing->IsDataInterface() || Existing->IsUObject()))
	{
		return MCPError(FString::Printf(TEXT("'%s' is an object or non-curve data interface parameter; remove it in the system's User Parameters panel."), *FullName));
	}

	const FNiagaraVariable Removed = *Existing;
	const TSharedPtr<FJsonValue> PreviousValue = ValueJson(Store, Removed);
	FScopedTransaction Transaction(NSLOCTEXT("UEMCP", "RemoveNiagaraUserParameter", "Remove Niagara User Parameter"));
	System->Modify();
	Store.RemoveParameter(Removed);
	Store.OnInterfaceChange();
	Finish(System, bSave, Result);
	MCPSetUpdated(Result);
	Result->SetBoolField(TEXT("removed"), true);
	Result->SetStringField(TEXT("type"), TypeName(Removed.GetType()));
	auto Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("systemPath"), System->GetPathName());
	Payload->SetStringField(TEXT("name"), FullName);
	Payload->SetStringField(TEXT("type"), TypeName(Removed.GetType()));
	if (!Removed.IsDataInterface()) Payload->SetField(TEXT("defaultValue"), PreviousValue);
	else Result->SetBoolField(TEXT("rollbackLossy"), true); // the curve's keys are not carried back
	MCPSetRollback(Result, TEXT("add_niagara_user_parameter"), Payload);
	return MCPResult(Result);
}
