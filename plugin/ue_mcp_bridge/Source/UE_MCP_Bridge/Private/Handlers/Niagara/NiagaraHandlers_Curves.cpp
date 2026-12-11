// Curve data interfaces in a Niagara system (#1862): the float, vector and
// color curves a module or dynamic input samples (ColorFromCurve and the like).
// Their keys live in FRichCurve properties on a data interface owned by a graph
// node, and what the GPU samples is a lookup table baked from those keys, so a
// write has to rebuild the table and recompile, not only set the keys.

#include "NiagaraHandlers.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EdGraph/EdGraphNode.h"
#include "NiagaraDataInterfaceCurveBase.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraScript.h"
#include "NiagaraSystem.h"
#include "ScopedTransaction.h"
#include "Curves/RichCurve.h"

namespace MCPNiagaraCurves
{
	struct FFound
	{
		UNiagaraDataInterfaceCurveBase* Interface = nullptr;
		FString Emitter;
		FString Kind; // source | user | compiled
	};

	FString EmitterOf(const UObject* Object, const UNiagaraSystem* System)
	{
		for (const UObject* Outer = Object; Outer; Outer = Outer->GetOuter())
		{
			if (const UNiagaraEmitter* Emitter = Cast<UNiagaraEmitter>(Outer))
			{
				for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
				{
					if (Handle.GetInstance().Emitter == Emitter) return Handle.GetName().ToString();
				}
				return Emitter->GetName();
			}
		}
		return FString();
	}

	FString KindOf(const UObject* Object)
	{
		bool bInScript = false;
		for (const UObject* Outer = Object->GetOuter(); Outer; Outer = Outer->GetOuter())
		{
			if (Outer->IsA<UEdGraphNode>()) return TEXT("source");
			if (Outer->IsA<UNiagaraScript>()) bInScript = true;
		}
		return bInScript ? TEXT("compiled") : TEXT("user");
	}

	TArray<FFound> Collect(UNiagaraSystem* System, const FString& EmitterName, const FString& NameContains, bool bIncludeCompiled)
	{
		TArray<FFound> Out;
		TArray<UObject*> Objects;
		MCPGetNestedSubobjects(System, Objects);
		for (UObject* Object : Objects)
		{
			UNiagaraDataInterfaceCurveBase* Curve = Cast<UNiagaraDataInterfaceCurveBase>(Object);
			if (!Curve || Curve->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject)) continue;
			FFound Row;
			Row.Interface = Curve;
			Row.Emitter = EmitterOf(Curve, System);
			Row.Kind = KindOf(Curve);
			if (!bIncludeCompiled && Row.Kind == TEXT("compiled")) continue;
			// A removed user parameter leaves its interface outered to the system
			// until it is collected; only the store's own interfaces are live.
			if (Row.Kind == TEXT("user") && Curve->GetOuter() == System && !System->GetExposedParameters().GetDataInterfaces().Contains(Curve)) continue;
			if (!EmitterName.IsEmpty() && !Row.Emitter.Equals(EmitterName, ESearchCase::IgnoreCase)) continue;
			if (!NameContains.IsEmpty() && !Curve->GetName().Contains(NameContains, ESearchCase::IgnoreCase)) continue;
			Out.Add(Row);
		}
		return Out;
	}

	/** The FRichCurve properties a curve interface edits, in declaration order. */
	TArray<FStructProperty*> CurveProperties(const UClass* Class)
	{
		TArray<FStructProperty*> Out;
		for (TFieldIterator<FStructProperty> It(Class); It; ++It)
		{
			if (It->Struct == FRichCurve::StaticStruct() && It->HasAnyPropertyFlags(CPF_Edit)) Out.Add(*It);
		}
		return Out;
	}

	FStructProperty* FindCurve(const UClass* Class, const FString& Key)
	{
		static const TMap<FString, FString> Aliases = {
			{ TEXT("r"), TEXT("RedCurve") }, { TEXT("g"), TEXT("GreenCurve") }, { TEXT("b"), TEXT("BlueCurve") }, { TEXT("a"), TEXT("AlphaCurve") },
			{ TEXT("x"), TEXT("XCurve") }, { TEXT("y"), TEXT("YCurve") }, { TEXT("z"), TEXT("ZCurve") }, { TEXT("w"), TEXT("WCurve") },
			{ TEXT("value"), TEXT("Curve") }, { TEXT("float"), TEXT("Curve") },
		};
		const FString* Alias = Aliases.Find(Key.ToLower());
		const FString Wanted = Alias ? *Alias : Key;
		for (FStructProperty* Property : CurveProperties(Class))
		{
			if (Property->GetName().Equals(Wanted, ESearchCase::IgnoreCase)) return Property;
		}
		return nullptr;
	}

	const TCHAR* InterpName(ERichCurveInterpMode Mode)
	{
		switch (Mode)
		{
		case RCIM_Linear: return TEXT("linear");
		case RCIM_Constant: return TEXT("constant");
		case RCIM_Cubic: return TEXT("cubic");
		default: return TEXT("none");
		}
	}

	TSharedPtr<FJsonObject> Describe(const FFound& Row, bool bIncludeKeys)
	{
		UNiagaraDataInterfaceCurveBase* Curve = Row.Interface;
		auto Out = MakeShared<FJsonObject>();
		Out->SetStringField(TEXT("dataInterfacePath"), Curve->GetPathName());
		Out->SetStringField(TEXT("name"), Curve->GetName());
		Out->SetStringField(TEXT("class"), Curve->GetClass()->GetName());
		Out->SetStringField(TEXT("emitter"), Row.Emitter);
		Out->SetStringField(TEXT("kind"), Row.Kind);
		if (const FArrayProperty* Lut = CastField<FArrayProperty>(Curve->GetClass()->FindPropertyByName(TEXT("ShaderLUT"))))
		{
			FScriptArrayHelper Helper(Lut, Lut->ContainerPtrToValuePtr<void>(Curve));
			Out->SetNumberField(TEXT("lutValueCount"), Helper.Num());
		}
		auto Curves = MakeShared<FJsonObject>();
		for (FStructProperty* Property : CurveProperties(Curve->GetClass()))
		{
			const FRichCurve* Rich = Property->ContainerPtrToValuePtr<FRichCurve>(Curve);
			auto C = MakeShared<FJsonObject>();
			C->SetNumberField(TEXT("keyCount"), Rich->GetNumKeys());
			if (bIncludeKeys)
			{
				TArray<TSharedPtr<FJsonValue>> Keys;
				for (const FRichCurveKey& Key : Rich->GetConstRefOfKeys())
				{
					auto K = MakeShared<FJsonObject>();
					K->SetNumberField(TEXT("time"), Key.Time);
					K->SetNumberField(TEXT("value"), Key.Value);
					K->SetStringField(TEXT("interp"), InterpName(Key.InterpMode));
					Keys.Add(MakeShared<FJsonValueObject>(K));
				}
				C->SetArrayField(TEXT("keys"), Keys);
			}
			Curves->SetObjectField(Property->GetName(), C);
		}
		Out->SetObjectField(TEXT("curves"), Curves);
		return Out;
	}

	/** The keys of one curve as the curves param takes them, for a rollback. */
	TArray<TSharedPtr<FJsonValue>> KeysJson(const FRichCurve& Rich)
	{
		TArray<TSharedPtr<FJsonValue>> Keys;
		for (const FRichCurveKey& Key : Rich.GetConstRefOfKeys())
		{
			auto K = MakeShared<FJsonObject>();
			K->SetNumberField(TEXT("time"), Key.Time);
			K->SetNumberField(TEXT("value"), Key.Value);
			K->SetStringField(TEXT("interp"), InterpName(Key.InterpMode));
			Keys.Add(MakeShared<FJsonValueObject>(K));
		}
		return Keys;
	}
}

TSharedPtr<FJsonValue> FNiagaraHandlers::ReadCurveDataInterfaces(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPNiagaraCurves;
	MCPReadParamsAhead(Params, { TEXT("systemPath"), TEXT("emitterName"), TEXT("nameContains"), TEXT("includeKeys"), TEXT("includeCompiled") });
	FString SystemPath;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;
	const FString EmitterName = OptionalString(Params, TEXT("emitterName"));
	const FString NameContains = OptionalString(Params, TEXT("nameContains"));
	const bool bIncludeKeys = OptionalBool(Params, TEXT("includeKeys"), true);
	const bool bIncludeCompiled = OptionalBool(Params, TEXT("includeCompiled"), false);

	TSharedPtr<FJsonValue> Error;
	UObject* Asset = MCPRequireAssetObject(SystemPath, Error, TEXT("NiagaraSystem"));
	if (!Asset) return Error;
	UNiagaraSystem* System = Cast<UNiagaraSystem>(Asset);
	if (!System) return MCPAssetWrongTypeError(SystemPath, Asset, TEXT("NiagaraSystem"));

	TArray<TSharedPtr<FJsonValue>> Rows;
	for (const FFound& Row : Collect(System, EmitterName, NameContains, bIncludeCompiled)) Rows.Add(MakeShared<FJsonValueObject>(Describe(Row, bIncludeKeys)));
	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("systemPath"), System->GetPathName());
	Result->SetNumberField(TEXT("count"), Rows.Num());
	Result->SetArrayField(TEXT("dataInterfaces"), Rows);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::SetCurveDataInterface(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPNiagaraCurves;
	MCPReadParamsAhead(Params, { TEXT("systemPath"), TEXT("emitterName"), TEXT("dataInterfacePath"), TEXT("nameContains"), TEXT("curves"), TEXT("all"), TEXT("compile"), TEXT("save") });
	FString SystemPath;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;
	const FString EmitterName = OptionalString(Params, TEXT("emitterName"));
	const FString ExactPath = OptionalString(Params, TEXT("dataInterfacePath"));
	const FString NameContains = OptionalString(Params, TEXT("nameContains"));
	const bool bAll = OptionalBool(Params, TEXT("all"), false);
	const bool bCompile = OptionalBool(Params, TEXT("compile"), true);
	const bool bSave = OptionalBool(Params, TEXT("save"), true);
	const TSharedPtr<FJsonObject>* CurvesObject = nullptr;
	if (!TryGetObjectParam(Params, TEXT("curves"), CurvesObject) || !CurvesObject || (*CurvesObject)->Values.Num() == 0)
		return MCPError(TEXT("curves must be an object of curve name or channel to [{time, value, interp}]"));

	// Parse every key before anything is found or written.
	struct FKeySpec { float Time; float Value; ERichCurveInterpMode Interp; };
	TMap<FString, TArray<FKeySpec>> Requested;
	for (const auto& Pair : (*CurvesObject)->Values)
	{
		const TArray<TSharedPtr<FJsonValue>>* Keys = nullptr;
		if (!Pair.Value.IsValid() || !Pair.Value->TryGetArray(Keys) || !Keys)
			return MCPError(FString::Printf(TEXT("curves.%s must be an array of {time, value, interp}"), *Pair.Key));
		TArray<FKeySpec>& Specs = Requested.Add(FString(*Pair.Key));
		for (int32 I = 0; I < Keys->Num(); ++I)
		{
			const TSharedPtr<FJsonObject>* KeyObject = nullptr;
			double Time = 0, Value = 0;
			if (!(*Keys)[I].IsValid() || !(*Keys)[I]->TryGetObject(KeyObject) || !(*KeyObject)->TryGetNumberField(TEXT("time"), Time) || !(*KeyObject)->TryGetNumberField(TEXT("value"), Value)
				|| !FMath::IsFinite(Time) || !FMath::IsFinite(Value))
				return MCPError(FString::Printf(TEXT("curves.%s[%d] needs finite time and value"), *Pair.Key, I));
			FString Interp = TEXT("cubic");
			(*KeyObject)->TryGetStringField(TEXT("interp"), Interp);
			Interp = Interp.ToLower();
			ERichCurveInterpMode Mode = RCIM_Cubic;
			if (Interp == TEXT("linear")) Mode = RCIM_Linear;
			else if (Interp == TEXT("constant")) Mode = RCIM_Constant;
			else if (Interp != TEXT("cubic") && Interp != TEXT("auto"))
				return MCPError(FString::Printf(TEXT("curves.%s[%d].interp must be linear, constant or cubic"), *Pair.Key, I));
			Specs.Add({ (float)Time, (float)Value, Mode });
		}
	}

	TSharedPtr<FJsonValue> Error;
	UObject* Asset = MCPRequireAssetObject(SystemPath, Error, TEXT("NiagaraSystem"));
	if (!Asset) return Error;
	UNiagaraSystem* System = Cast<UNiagaraSystem>(Asset);
	if (!System) return MCPAssetWrongTypeError(SystemPath, Asset, TEXT("NiagaraSystem"));

	TArray<FFound> Matches = Collect(System, EmitterName, NameContains, false);
	if (!ExactPath.IsEmpty()) Matches.RemoveAll([&ExactPath](const FFound& F) { return F.Interface->GetPathName() != ExactPath; });
	if (Matches.Num() == 0)
	{
		TArray<FString> Names;
		for (const FFound& F : Collect(System, FString(), FString(), false)) Names.Add(FString::Printf(TEXT("%s (%s)"), *F.Interface->GetName(), *F.Emitter));
		return MCPError(FString::Printf(TEXT("No curve data interface matched. Curve data interfaces in this system: [%s]."), *FString::Join(Names, TEXT(", "))));
	}
	if (Matches.Num() > 1 && !bAll)
	{
		TArray<FString> Paths;
		for (const FFound& F : Matches) Paths.Add(F.Interface->GetPathName());
		return MCPError(FString::Printf(TEXT("%d curve data interfaces matched; pass dataInterfacePath for one or all=true for every one: [%s]"), Matches.Num(), *FString::Join(Paths, TEXT(", "))));
	}
	for (const FFound& F : Matches)
	{
		for (const auto& Pair : Requested)
		{
			if (!FindCurve(F.Interface->GetClass(), Pair.Key))
			{
				TArray<FString> Names;
				for (FStructProperty* P : CurveProperties(F.Interface->GetClass())) Names.Add(P->GetName());
				return MCPError(FString::Printf(TEXT("%s has no curve '%s'. Its curves: [%s]."), *F.Interface->GetClass()->GetName(), *Pair.Key, *FString::Join(Names, TEXT(", "))));
			}
		}
	}
	if (auto Blocked = MCPAssetWriteBlockedError(System, System->GetPathName(), TEXT("edit a curve data interface"))) return Blocked;

	FScopedTransaction Transaction(NSLOCTEXT("UEMCP", "SetNiagaraCurve", "Set Niagara Curve"));
	System->Modify();
	TArray<TSharedPtr<FJsonValue>> Written;
	TArray<TSharedPtr<FJsonValue>> RollbackCalls;
	for (const FFound& F : Matches)
	{
		UNiagaraDataInterfaceCurveBase* Curve = F.Interface;
		Curve->SetFlags(RF_Transactional);
		Curve->Modify();
		auto Previous = MakeShared<FJsonObject>();
		for (const auto& Pair : Requested)
		{
			FStructProperty* Property = FindCurve(Curve->GetClass(), Pair.Key);
			FRichCurve* Rich = Property->ContainerPtrToValuePtr<FRichCurve>(Curve);
			Previous->SetArrayField(Property->GetName(), KeysJson(*Rich));
			Rich->Reset();
			for (const FKeySpec& Spec : Pair.Value)
			{
				const FKeyHandle Handle = Rich->AddKey(Spec.Time, Spec.Value);
				Rich->SetKeyInterpMode(Handle, Spec.Interp);
			}
			Rich->AutoSetTangents();
			FPropertyChangedEvent Changed(Property, EPropertyChangeType::ValueSet);
			Curve->PostEditChangeProperty(Changed);
		}
		// PostEditChangeProperty rebuilds the table on editor builds; rebuild it
		// outright as well, since the GPU samples the table and not the keys.
		Curve->UpdateLUT();
		Curve->MarkPackageDirty();
		Written.Add(MakeShared<FJsonValueObject>(Describe(F, true)));
		auto Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("systemPath"), System->GetPathName());
		Payload->SetStringField(TEXT("dataInterfacePath"), Curve->GetPathName());
		Payload->SetObjectField(TEXT("curves"), Previous);
		Payload->SetBoolField(TEXT("save"), bSave);
		RollbackCalls.Add(MakeShared<FJsonValueObject>(Payload));
	}

	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("systemPath"), System->GetPathName());
	Result->SetArrayField(TEXT("dataInterfaces"), Written);
	if (bCompile)
	{
		System->RequestCompile(false);
		System->WaitForCompilationComplete(/*bIncludeGPUShaders*/ false, /*bShowProgress*/ false);
		// Wait has already drained the queue; PollForCompilationComplete would
		// report false here for a system with no pending work.
		Result->SetBoolField(TEXT("compiled"), !System->HasOutstandingCompilationRequests(false));
	}
	if (RollbackCalls.Num() == 1)
	{
		MCPSetRollback(Result, TEXT("set_niagara_curve_data_interface"), RollbackCalls[0]->AsObject());
	}
	else
	{
		Result->SetArrayField(TEXT("rollbackPayloads"), RollbackCalls);
		MCPSetNoRollback(Result, TEXT("Several data interfaces were written; replay each of rollbackPayloads through set_niagara_curve_data_interface, or use editor undo."));
	}
	if (bSave)
	{
		FString SaveError;
		const bool bSaved = SaveAssetPackageChecked(System, SaveError);
		Result->SetBoolField(TEXT("saved"), bSaved);
		if (!bSaved) Result->SetStringField(TEXT("saveError"), SaveError);
	}
	return MCPResult(Result);
}
