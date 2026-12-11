#include "NiagaraHandlers.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "HandlerPagination.h"
#include "NiagaraHandlers_Internal.h"
#include "HandlerQuery.h"

#include "UObject/StrongObjectPtr.h"
#include "HandlerJsonProperty.h"
#include "HandlerAssetCreate.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "EditorScriptingUtilities/Public/EditorAssetLibrary.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/TopLevelAssetPath.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "NiagaraSystem.h"
#include "NiagaraEmitter.h"
#include "NiagaraComponent.h"
#include "NiagaraActor.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraRendererProperties.h"
#include "NiagaraMeshRendererProperties.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraRibbonRendererProperties.h"
#include "NiagaraDataInterface.h"
#include "NiagaraScriptSource.h"
#include "NiagaraScript.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeCustomHlsl.h"
#include "NiagaraNodeOutput.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"
#include "NiagaraStackFunctionInputBinder.h"
#include "NiagaraParameterMapHistory.h"
#include "NiagaraTypes.h"
#include "EdGraphSchema_Niagara.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitterFactoryNew.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Factories/Factory.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphNode.h"

namespace
{
	UFactory* CreateNiagaraEditorFactoryByClassPath(const TCHAR* ClassPath)
	{
		UClass* FactoryClass = MCPResolveClassOfType(ClassPath, UFactory::StaticClass());
		if (!FactoryClass)
		{
			return nullptr;
		}
		return NewObject<UFactory>(GetTransientPackage(), FactoryClass);
	}

#if !UE_MCP_HAS_NIAGARA_COMPONENT_VARIABLE_GETTERS
	/** One user parameter off a component's override store.
	 *
	 *  5.7 added the UNiagaraComponent::GetVariable* getters. Before it only the
	 *  setters exist, so the previous value is read straight out of the store
	 *  those setters write into. CopyParameterData is used rather than a raw
	 *  offset read because it is the call that converts a stored LWC struct
	 *  back to the type the caller asked for. The store is keyed with the
	 *  "User." namespace the setters redirect into, and the bare name is tried
	 *  as well for a parameter that was written without the redirection. */
	template <typename ValueType>
	bool MCPNiagaraReadUserParameter(
		const UNiagaraComponent* Component,
		FName ParameterName,
		const FNiagaraTypeDefinition& Type,
		ValueType& OutValue)
	{
		if (!Component) return false;
		const FNiagaraParameterStore& Store = Component->GetOverrideParameters();

		const FNiagaraVariable UserVariable(
			Type, FName(*FString::Printf(TEXT("User.%s"), *ParameterName.ToString())));
		if (Store.CopyParameterData(UserVariable, reinterpret_cast<uint8*>(&OutValue)))
		{
			return true;
		}

		const FNiagaraVariable BareVariable(Type, ParameterName);
		return Store.CopyParameterData(BareVariable, reinterpret_cast<uint8*>(&OutValue));
	}
#endif
}

void FNiagaraHandlers::RegisterHandlers(FMCPHandlerRegistry& Registry)
{
	// Reports parameters its handlers never read (#1057).
	FMCPHandlerRegistry::FCategoryScope CategoryScope(Registry, TEXT("niagara"));

	// #1057: a handler registered with a spec declares its parameters here and
	// nowhere else; the TS surface is generated from a recording of these.
	// The create actions other than create_niagara_emitter are contract-exempt:
	// their values would create an asset before anything failed. The emitter's
	// templatePath fails to load first.
	using EType = EMCPParamType;
	auto SystemPathParam = []()
	{
		return MCPParam::Required(TEXT("systemPath"), EType::String, TEXT("NiagaraSystem asset path")).Alias(TEXT("assetPath"));
	};
	auto EmitterNameParam = []()
	{
		return MCPParam::Optional(TEXT("emitterName"), EType::String, TEXT("Emitter handle name. Omit to address the emitter by emitterIndex"));
	};
	auto EmitterIndexParam = []()
	{
		return MCPParam::Optional(TEXT("emitterIndex"), EType::Number, TEXT("Emitter handle index, used when emitterName is omitted"));
	};
	auto StackContextParam = []()
	{
		return MCPParam::Required(TEXT("stackContext"), EType::String, TEXT("ParticleSpawn|ParticleUpdate|EmitterSpawn|EmitterUpdate"));
	};
	auto StackFilterParam = []()
	{
		return MCPParam::Optional(TEXT("stackContext"), EType::String, TEXT("ParticleSpawn|ParticleUpdate|EmitterSpawn|EmitterUpdate|all (default all)"));
	};
	auto ModuleNameParam = []()
	{
		return MCPParam::Required(TEXT("moduleName"), EType::String, TEXT("Name of the module function call node"));
	};
	auto ModuleFilterParam = []()
	{
		return MCPParam::Optional(TEXT("moduleName"), EType::String, TEXT("Only this module (default: every module)"));
	};
	auto CursorParam = []()
	{
		return MCPParam::Optional(TEXT("cursor"), EType::String, TEXT("Resume a paged read: pass back the 'nextCursor' from the previous page, unmodified"));
	};
	auto LimitParam = []()
	{
		return MCPParam::Optional(TEXT("limit"), EType::Integer, TEXT("Rows to return on this page (default 200, max 2000)"));
	};
	auto LabelParam = []()
	{
		return MCPParam::Optional(TEXT("label"), EType::String, TEXT("Editor label. Also the idempotency key: an existing actor with this label is reported rather than duplicated"));
	};
	auto LocationParam = []()
	{
		return MCPParam::Optional(TEXT("location"), EType::Vec3, TEXT("World location {x,y,z} (default origin)"));
	};
	auto RotationParam = []()
	{
		return MCPParam::Optional(TEXT("rotation"), EType::Rotator, TEXT("World rotation {pitch,yaw,roll}"));
	};
	auto NameParam = [](const TCHAR* Description)
	{
		return MCPParam::Required(TEXT("name"), EType::String, Description);
	};
	auto PackagePathParam = [](const TCHAR* Description)
	{
		return MCPParam::Optional(TEXT("packagePath"), EType::String, Description);
	};
	auto OnConflictParam = []()
	{
		return MCPSharedParam::OnConflict();
	};
	auto PinListParam = [](const TCHAR* Name, const TCHAR* Description)
	{
		return MCPParam::Optional(Name, EType::Array, Description).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("name"), EType::String, TEXT("Pin name")),
			MCPParam::OptionalField(TEXT("type"), EType::String, TEXT("HLSL type (default float)")),
		});
	};
	const FMCPParamSpec ActorLabelParam = MCPSharedParam::ActorLabel().Describe(TEXT("Editor label of the actor holding the NiagaraComponent; a label naming several actors is refused"));
	const FMCPParamSpec ActorPathParam = MCPSharedParam::ActorPath();
	const FMCPSpecRules ActorChoice = MCPSpec::ExactlyOne({ { TEXT("actorLabel") }, { TEXT("actorPath") } });
	// The custom HLSL pair address a graph by script asset, or by system + stack.
	const FMCPParamSpec HlslScriptPathParam = MCPParam::Optional(TEXT("scriptPath"), EType::String, TEXT("NiagaraScript asset holding the CustomHLSL node"));
	const FMCPParamSpec HlslSystemPathParam = MCPParam::Optional(TEXT("systemPath"), EType::String, TEXT("NiagaraSystem whose emitter stack holds the CustomHLSL node"));
	const FMCPParamSpec HlslStackContextParam = MCPParam::Optional(TEXT("stackContext"), EType::String, TEXT("Stack of the addressed system graph: ParticleSpawn|ParticleUpdate|EmitterSpawn|EmitterUpdate (default ParticleUpdate)"));
	const FMCPSpecRules HlslGraphChoice = MCPSpec::ExactlyOne({ { TEXT("scriptPath") }, { TEXT("systemPath") } });

	Registry.RegisterHandler(TEXT("list_niagara_systems"), &ListNiagaraSystems, {
		CursorParam(),
		LimitParam(),
	});
	Registry.RegisterHandler(TEXT("list_niagara_modules"), &ListNiagaraModules, {
		MCPParam::Optional(TEXT("pathFilter"), EType::String, TEXT("Case-sensitive substring of the module script object path, applied to the whole set before paging")),
		CursorParam(),
		LimitParam(),
	});
	Registry.RegisterHandler(TEXT("create_niagara_system"), &CreateNiagaraSystem, {
		NameParam(TEXT("System asset name")),
		PackagePathParam(TEXT("Folder for the new system (default /Game/VFX)")),
		OnConflictParam(),
	}, MCPSpec::ContractExempt(TEXT("Creates and saves a system under the contract values; nothing it reads fails first")));
	Registry.RegisterHandler(TEXT("get_niagara_info"), &GetNiagaraInfo, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("NiagaraSystem asset path")).Alias(TEXT("path")).Alias(TEXT("systemPath")),
	});
	Registry.RegisterHandler(TEXT("list_emitters_in_system"), &ListEmittersInSystem, {
		SystemPathParam(),
	});
	// The contract values' templatePath fails to load before anything is created.
	Registry.RegisterHandler(TEXT("create_niagara_emitter"), &CreateNiagaraEmitter, {
		NameParam(TEXT("Emitter asset name")),
		PackagePathParam(TEXT("Folder for the new emitter (default /Game/VFX)")),
		OnConflictParam(),
		MCPParam::Optional(TEXT("templatePath"), EType::String, TEXT("Emitter asset to copy as the starting point (default: the empty emitter with the standard modules and a sprite renderer)")),
		MCPParam::Optional(TEXT("inherit"), EType::Boolean, TEXT("Make a child that tracks templatePath instead of a copy (default false)")),
	});
	Registry.RegisterHandler(TEXT("spawn_niagara_at_location"), &SpawnNiagaraAtLocation, {
		SystemPathParam(),
		LocationParam(),
		RotationParam(),
		LabelParam(),
		MCPParam::Optional(TEXT("scaleX"), EType::Number, TEXT("X scale of the spawned host actor (default 1)")),
		MCPParam::Optional(TEXT("scaleY"), EType::Number, TEXT("Y scale of the spawned host actor (default 1)")),
		MCPParam::Optional(TEXT("scaleZ"), EType::Number, TEXT("Z scale of the spawned host actor (default 1)")),
		MCPParam::Optional(TEXT("autoDestroy"), EType::Boolean, TEXT("Destroy the spawned host actor once the system finishes (default false)")),
	});
	Registry.RegisterHandler(TEXT("spawn_niagara_actor"), &SpawnNiagaraActor, {
		SystemPathParam(),
		LocationParam(),
		RotationParam(),
		LabelParam(),
		MCPParam::Optional(TEXT("activate"), EType::Boolean, TEXT("Activate the system on spawn (default true) (#537)")),
	});
	Registry.RegisterHandler(TEXT("reactivate_niagara"), &ReactivateNiagara, {
		ActorLabelParam, ActorPathParam,
	}, ActorChoice);
	// Called once per branch of each choice by the contract test; the actor lookup fails first.
	Registry.RegisterHandler(TEXT("set_niagara_parameter"), &SetNiagaraParameter, {
		ActorLabelParam, ActorPathParam,
		MCPParam::Required(TEXT("parameterName"), EType::String, TEXT("User parameter name")),
		MCPParam::Optional(TEXT("parameterType"), EType::String, TEXT("float (default) | vector | bool | int")),
		MCPParam::Optional(TEXT("value"), EType::Any, TEXT("The value of a float, int or bool parameter")),
		MCPParam::Optional(TEXT("valueX"), EType::Number, TEXT("X component of a vector parameter")),
		MCPParam::Optional(TEXT("valueY"), EType::Number, TEXT("Y component of a vector parameter")),
		MCPParam::Optional(TEXT("valueZ"), EType::Number, TEXT("Z component of a vector parameter")),
	}, ActorChoice.ExactlyOne({ { TEXT("value") }, { TEXT("valueX"), TEXT("valueY"), TEXT("valueZ") } }));
	Registry.RegisterHandler(TEXT("add_emitter_to_system"), &AddEmitterToSystem, {
		SystemPathParam(),
		MCPParam::Required(TEXT("emitterPath"), EType::String, TEXT("NiagaraEmitter asset to add")),
	});
	Registry.RegisterHandler(TEXT("set_emitter_property"), &SetEmitterProperty, {
		MCPParam::Required(TEXT("systemPath"), EType::String, TEXT("NiagaraSystem asset path")).Alias(TEXT("assetPath")),
		MCPParam::Optional(TEXT("emitterName"), EType::String, TEXT("Emitter handle name (default: the first emitter)")),
		MCPParam::Required(TEXT("propertyName"), EType::String, TEXT("Emitter property to set")),
		MCPParam::Required(TEXT("value"), EType::Any, TEXT("New value, as a string")),
	});
	Registry.RegisterHandler(TEXT("get_emitter_info"), &GetEmitterInfo, {
		MCPParam::Optional(TEXT("assetPath"), EType::String, TEXT("NiagaraEmitter asset path, or a NiagaraSystem asset path to read one of its emitters")),
		MCPParam::Optional(TEXT("systemPath"), EType::String, TEXT("NiagaraSystem whose emitter to read, picked by emitterName or emitterIndex")),
		EmitterNameParam(),
		EmitterIndexParam(),
	}, MCPSpec::ExactlyOne({ { TEXT("assetPath") }, { TEXT("systemPath") } }));

	// v0.7.10 - depth
	Registry.RegisterHandler(TEXT("list_emitter_renderers"), &ListEmitterRenderers, {
		SystemPathParam(),
		EmitterNameParam(),
		EmitterIndexParam(),
	});
	Registry.RegisterHandler(TEXT("add_emitter_renderer"), &AddEmitterRenderer, {
		SystemPathParam(),
		MCPParam::Required(TEXT("rendererType"), EType::String, TEXT("sprite|mesh|ribbon or full class name")),
		EmitterNameParam(),
		EmitterIndexParam(),
	});
	Registry.RegisterHandler(TEXT("remove_emitter_renderer"), &RemoveEmitterRenderer, {
		SystemPathParam(),
		MCPParam::Required(TEXT("rendererIndex"), EType::Integer, TEXT("Index of the renderer on the emitter")),
		EmitterNameParam(),
		EmitterIndexParam(),
	});
	Registry.RegisterHandler(TEXT("set_renderer_property"), &SetRendererProperty, {
		SystemPathParam(),
		MCPParam::Optional(TEXT("rendererIndex"), EType::Integer, TEXT("Index of the renderer on the emitter (default 0)")),
		MCPParam::Required(TEXT("propertyName"), EType::String, TEXT("Renderer property to set")),
		MCPParam::Required(TEXT("value"), EType::Any, TEXT("New value: a bool, number or string, an asset path for an object property, or JSON for a struct, enum, name or array")),
		EmitterNameParam(),
		EmitterIndexParam(),
	});
	Registry.RegisterHandler(TEXT("inspect_data_interface"), &InspectDataInterface, {
		SystemPathParam(),
	});
	Registry.RegisterHandler(TEXT("read_niagara_curve_data_interfaces"), &ReadCurveDataInterfaces, {
		SystemPathParam(),
		EmitterNameParam(),
		MCPParam::Optional(TEXT("nameContains"), EType::String, TEXT("Case-insensitive substring over the data interface's object name, e.g. ColorFromCurve")),
		MCPParam::Optional(TEXT("includeKeys"), EType::Boolean, TEXT("Return every key of every curve (default true)")),
		MCPParam::Optional(TEXT("includeCompiled"), EType::Boolean, TEXT("Also list the compiled scripts' cached copies (default false)")),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("set_niagara_curve_data_interface"), &SetCurveDataInterface, 300.0f, {
		SystemPathParam(),
		EmitterNameParam(),
		MCPParam::Optional(TEXT("dataInterfacePath"), EType::String, TEXT("Exact object path of the data interface, as read_niagara_curve_data_interfaces lists it")),
		MCPParam::Optional(TEXT("nameContains"), EType::String, TEXT("Case-insensitive substring over the data interface's object name; must match one source data interface unless all=true")),
		MCPParam::Required(TEXT("curves"), EType::Object, TEXT("Curve name or channel (r g b a, x y z w, value) to [{time, value, interp: linear|constant|cubic}]; each listed curve's keys are replaced")),
		MCPParam::Optional(TEXT("all"), EType::Boolean, TEXT("Write every source data interface that matches (default false)")),
		MCPParam::Optional(TEXT("compile"), EType::Boolean, TEXT("Recompile the system so the change renders (default true)")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the system (default true)")),
	});
	Registry.RegisterHandler(TEXT("create_niagara_system_from_spec"), &CreateNiagaraSystemFromSpec, {
		NameParam(TEXT("System asset name")),
		PackagePathParam(TEXT("Folder for the new system (default /Game/VFX)")),
		OnConflictParam(),
		MCPParam::Optional(TEXT("emitters"), EType::Array, TEXT("Emitters to add; one that does not load is skipped")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("path"), EType::String, TEXT("NiagaraEmitter asset path, e.g. /Game/VFX/E_Fire")),
		}),
	}, MCPSpec::ContractExempt(TEXT("Creates and saves a system under the contract values; nothing it reads fails first")));
	Registry.RegisterHandler(TEXT("get_niagara_compiled_hlsl"), &GetCompiledHLSL, {
		SystemPathParam(),
		EmitterNameParam(),
		EmitterIndexParam(),
	});
	Registry.RegisterHandler(TEXT("list_niagara_system_parameters"), &ListSystemParameters, {
		SystemPathParam(),
	});

	// v0.7.14 - module inputs, static switches, HLSL modules
	Registry.RegisterHandler(TEXT("list_niagara_module_inputs"), &ListModuleInputs, {
		SystemPathParam(),
		EmitterNameParam(),
		EmitterIndexParam(),
		StackFilterParam(),
		ModuleFilterParam(),
	});
	Registry.RegisterHandler(TEXT("set_niagara_module_input"), &SetModuleInput, {
		SystemPathParam(),
		ModuleNameParam(),
		MCPParam::Required(TEXT("inputName"), EType::String, TEXT("Module input pin name")),
		MCPParam::Required(TEXT("value"), EType::Any, TEXT("A scalar, [x,y,z], {x,y,z[,w]} or {r,g,b[,a]} (alpha defaults to 1); a gapped object, an empty array or a non-finite number is refused")),
		EmitterNameParam(),
		EmitterIndexParam(),
		StackFilterParam(),
	});
	Registry.RegisterHandler(TEXT("add_niagara_module"), &AddModule, {
		SystemPathParam(),
		MCPParam::Required(TEXT("moduleScript"), EType::String, TEXT("Stock module script path, e.g. /Niagara/Modules/Emitter/SpawnRate")),
		StackContextParam(),
		EmitterNameParam(),
		EmitterIndexParam(),
		MCPParam::Optional(TEXT("targetIndex"), EType::Integer, TEXT("Stack insert position; -1 (default) appends")),
	});
	Registry.RegisterHandler(TEXT("list_niagara_dynamic_inputs"), &ListDynamicInputs, {
		SystemPathParam(),
		EmitterNameParam(),
		EmitterIndexParam(),
		StackFilterParam(),
		ModuleFilterParam(),
	});
	Registry.RegisterHandler(TEXT("set_niagara_dynamic_input"), &SetDynamicInput, {
		SystemPathParam(),
		StackContextParam(),
		ModuleNameParam(),
		MCPParam::Required(TEXT("inputName"), EType::String, TEXT("Module input pin name")),
		MCPParam::Required(TEXT("dynamicInputScript"), EType::String, TEXT("The dynamic-input NiagaraScript to wire in")),
		EmitterNameParam(),
		EmitterIndexParam(),
	});
	Registry.RegisterHandler(TEXT("set_niagara_module_input_link"), &SetModuleInputLink, {
		SystemPathParam(),
		StackContextParam(),
		ModuleNameParam(),
		MCPParam::Required(TEXT("inputName"), EType::String, TEXT("Module input pin name")),
		MCPParam::Optional(TEXT("linkTo"), EType::String, TEXT("Parameter to read the input from, e.g. User.Tint or Particles.NormalizedAge")),
		MCPParam::Optional(TEXT("hlslExpression"), EType::String, TEXT("Inline HLSL expression whose value the input takes, e.g. Particles.NormalizedAge * 2")),
		EmitterNameParam(),
		EmitterIndexParam(),
	}, MCPSpec::ExactlyOne({ { TEXT("linkTo") }, { TEXT("hlslExpression") } }));
	Registry.RegisterHandlerWithTimeout(TEXT("add_niagara_user_parameter"), &AddUserParameter, 300.0f, {
		SystemPathParam(),
		MCPParam::Required(TEXT("name"), EType::String, TEXT("Parameter name, with or without the User. prefix")),
		MCPParam::Optional(TEXT("type"), EType::String, TEXT("float (default) | int | bool | vector2 | vector | position | vector4 | color")),
		MCPParam::Optional(TEXT("defaultValue"), EType::Any, TEXT("A number, a bool, [x,y,z(,w)], {x,y,z(,w)} or {r,g,b(,a)}; default zero (alpha 1)")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the system (default true)")),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("remove_niagara_user_parameter"), &RemoveUserParameter, 300.0f, {
		SystemPathParam(),
		MCPParam::Required(TEXT("name"), EType::String, TEXT("Parameter name, with or without the User. prefix")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the system (default true)")),
	});
	Registry.RegisterHandler(TEXT("remove_niagara_dynamic_input"), &RemoveDynamicInput, {
		SystemPathParam(),
		StackContextParam(),
		ModuleNameParam(),
		MCPParam::Required(TEXT("inputName"), EType::String, TEXT("Module input pin name")),
		EmitterNameParam(),
		EmitterIndexParam(),
	});
	Registry.RegisterHandler(TEXT("add_niagara_simulation_stage"), &AddSimulationStage, {
		SystemPathParam(),
		MCPParam::Required(TEXT("stageName"), EType::String, TEXT("Simulation stage name")),
		EmitterNameParam(),
		EmitterIndexParam(),
		MCPParam::Optional(TEXT("enabled"), EType::Boolean, TEXT("Create the stage enabled (default true)")),
	});
	Registry.RegisterHandler(TEXT("remove_niagara_simulation_stage"), &RemoveSimulationStage, {
		SystemPathParam(),
		MCPParam::Required(TEXT("stageName"), EType::String, TEXT("Simulation stage name")),
		EmitterNameParam(),
		EmitterIndexParam(),
	});
	Registry.RegisterHandler(TEXT("add_niagara_event_handler"), &AddEventHandler, {
		SystemPathParam(),
		MCPParam::Required(TEXT("eventName"), EType::String, TEXT("Event handler name")),
		EmitterNameParam(),
		EmitterIndexParam(),
		MCPParam::Optional(TEXT("sourceEmitterId"), EType::String, TEXT("Id of the emitter whose events this handler listens to (default: this emitter)")),
	});
	Registry.RegisterHandler(TEXT("remove_niagara_event_handler"), &RemoveEventHandler, {
		SystemPathParam(),
		MCPParam::Required(TEXT("eventName"), EType::String, TEXT("Event handler name")),
		EmitterNameParam(),
		EmitterIndexParam(),
	});
	// Called once per branch by the contract test; the script or system load fails first.
	Registry.RegisterHandler(TEXT("get_niagara_custom_hlsl"), &GetCustomHlsl, {
		HlslScriptPathParam, HlslSystemPathParam, HlslStackContextParam,
		EmitterNameParam(),
		EmitterIndexParam(),
		MCPParam::Optional(TEXT("nodeIndex"), EType::Integer, TEXT("Only this CustomHLSL node (default: every one in the graph)")),
	}, HlslGraphChoice);
	Registry.RegisterHandler(TEXT("set_niagara_custom_hlsl"), &SetCustomHlsl, {
		MCPParam::Required(TEXT("hlsl"), EType::String, TEXT("The new HLSL body")),
		HlslScriptPathParam, HlslSystemPathParam, HlslStackContextParam,
		EmitterNameParam(),
		EmitterIndexParam(),
		MCPParam::Optional(TEXT("nodeIndex"), EType::Integer, TEXT("Which CustomHLSL node when the graph has several (default 0)")),
	}, HlslGraphChoice);
	Registry.RegisterHandler(TEXT("remove_niagara_module"), &RemoveModule, {
		SystemPathParam(),
		StackContextParam(),
		ModuleNameParam(),
		EmitterNameParam(),
		EmitterIndexParam(),
	});
	Registry.RegisterHandler(TEXT("set_niagara_module_enabled"), &SetModuleEnabled, {
		SystemPathParam(),
		StackContextParam(),
		ModuleNameParam(),
		MCPParam::Required(TEXT("enabled"), EType::Boolean, TEXT("The state to set")),
		EmitterNameParam(),
		EmitterIndexParam(),
	});
	Registry.RegisterHandler(TEXT("remove_emitter_from_system"), &RemoveEmitterFromSystem, {
		SystemPathParam(),
		EmitterNameParam(),
		EmitterIndexParam(),
	});
	Registry.RegisterHandler(TEXT("validate_niagara_system"), &ValidateSystem, {
		SystemPathParam(),
	});
	Registry.RegisterHandler(TEXT("list_niagara_static_switches"), &ListStaticSwitches, {
		SystemPathParam(),
		ModuleFilterParam(),
		EmitterNameParam(),
		EmitterIndexParam(),
		StackFilterParam(),
	});
	Registry.RegisterHandler(TEXT("set_niagara_static_switch"), &SetStaticSwitch, {
		SystemPathParam(),
		ModuleNameParam(),
		MCPParam::Required(TEXT("switchName"), EType::String, TEXT("Static switch input name")),
		MCPParam::Required(TEXT("value"), EType::Any, TEXT("Switch value, as a string")),
		EmitterNameParam(),
		EmitterIndexParam(),
		StackFilterParam(),
	});
	Registry.RegisterHandler(TEXT("create_niagara_module_from_hlsl"), &CreateModuleFromHlsl, {
		NameParam(TEXT("Module script asset name")),
		MCPParam::Required(TEXT("hlsl"), EType::String, TEXT("Body of the module's CustomHLSL node; its pins are parsed from it")),
		PackagePathParam(TEXT("Folder for the new module (default /Game/VFX/Modules)")),
		OnConflictParam(),
		PinListParam(TEXT("inputs"), TEXT("Requested inputs, counted back as requestedInputs; the pins come from the HLSL body")),
		PinListParam(TEXT("outputs"), TEXT("Requested outputs, counted back as requestedOutputs; the pins come from the HLSL body")),
	}, MCPSpec::ContractExempt(TEXT("Creates and saves a module script under the contract values; nothing it reads fails first")));
	// #185: Create an empty scratch-pad-style module
	Registry.RegisterHandler(TEXT("create_scratch_module"), &CreateScratchModule, {
		NameParam(TEXT("Module script asset name")),
		PackagePathParam(TEXT("Folder for the new module (default /Game/VFX)")),
		OnConflictParam(),
		PinListParam(TEXT("inputs"), TEXT("Inputs declared on a pass-through CustomHLSL node")),
		PinListParam(TEXT("outputs"), TEXT("Outputs declared on a pass-through CustomHLSL node")),
	}, MCPSpec::ContractExempt(TEXT("Creates and saves a module script under the contract values; nothing it reads fails first")));
	Registry.RegisterHandler(TEXT("compile_niagara_system"), &CompileSystem, {
		SystemPathParam(),
		MCPParam::Optional(TEXT("force"), EType::Boolean, TEXT("Recompile even when nothing looks dirty (default true)")),
		MCPParam::Optional(TEXT("includeGpuShaders"), EType::Boolean, TEXT("Also wait for GPU shader compilation to finish (default false)")),
	});
	// The actor lookup fails first on the contract values.
	Registry.RegisterHandler(TEXT("capture_niagara_sim_cache"), &CaptureNiagaraSimCache, {
		ActorLabelParam, ActorPathParam,
		MCPParam::Optional(TEXT("componentName"), EType::String, TEXT("NiagaraComponent instance name when the actor holds several (default: the first)")),
		MCPParam::Optional(TEXT("frames"), EType::Integer, TEXT("Frames to record, 1..120 (default 1). Every frame after the first advances the simulation by tickDelta")),
		MCPParam::Optional(TEXT("advanceSimulation"), EType::Boolean, TEXT("Advance one tick before the first frame too (default false)")),
		MCPParam::Optional(TEXT("tickDelta"), EType::Number, TEXT("Seconds per advanced tick (default 1/60)")),
		MCPParam::Optional(TEXT("attributeCaptureMode"), EType::String, TEXT("All (default) | RenderingOnly | ExplicitAttributes")),
		MCPParam::Optional(TEXT("explicitAttributes"), EType::Array, TEXT("With ExplicitAttributes: names written Emitter.Particles.Attribute")).Items(EType::String),
		MCPSharedParam::World().Describe(TEXT("World scope: editor (default) | pie")),
		MCPSharedParam::PieInstance().Describe(TEXT("Which PIE world when world is pie: 0 = server or primary, 1..N = clients")),
	}, ActorChoice);
	Registry.RegisterHandler(TEXT("read_niagara_sim_cache"), &ReadNiagaraSimCache, {
		MCPParam::Required(TEXT("simCachePath"), EType::String, TEXT("simCachePath from capture_niagara_sim_cache, or a NiagaraSimCache asset path")),
		MCPParam::Optional(TEXT("emitterName"), EType::String, TEXT("Emitter to read (default: the only emitter; required when there are several)")),
		MCPParam::Optional(TEXT("attributes"), EType::Array, TEXT("Attribute names to read. Bare (Position) or qualified (Particles.Position). Omit to list the layout only")).Items(EType::String),
		MCPParam::Optional(TEXT("frameIndex"), EType::Integer, TEXT("Frame to read (default 0)")),
		MCPParam::Optional(TEXT("limit"), EType::Integer, TEXT("Values returned per attribute (default 16); min/max/avg always cover every instance")),
		MCPParam::Optional(TEXT("summarize"), EType::Boolean, TEXT("Include per-component min/max/avg (default true)")),
	});
}

TSharedPtr<FJsonValue> FNiagaraHandlers::ListNiagaraSystems(const TSharedPtr<FJsonObject>& Params)
{
	// T3: paged. Systems and emitters are both rows of one `assets` collection,
	// each already tagged with its `type`, so one cursor pages one list.
	MCPPagination::FPageRequest Page;
	if (auto Err = MCPPagination::ReadPageRequest(
			Params, TEXT("list_niagara_systems"), /*DefaultLimit*/ 200, /*MaxLimit*/ 2000, Page))
	{
		return Err;
	}

	IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();

	// The registry returns assets in scan order, which is not a contract, so
	// each group is sorted by object path before the two are concatenated.
	const auto Collect = [&AR](const TCHAR* ClassName, const TCHAR* Type)
	{
		TArray<FAssetData> Assets;
		AR.GetAssetsByClass(FTopLevelAssetPath(TEXT("/Script/Niagara"), ClassName), Assets, true);

		TArray<MCPPagination::FPageRow> Out;
		Out.Reserve(Assets.Num());
		for (const FAssetData& Asset : Assets)
		{
			TSharedPtr<FJsonObject> AssetObj = MakeShared<FJsonObject>();
			AssetObj->SetStringField(TEXT("name"), Asset.AssetName.ToString());
			AssetObj->SetStringField(TEXT("path"), Asset.GetObjectPathString());
			AssetObj->SetStringField(TEXT("type"), Type);
			// The asset's object path is the page anchor.
			Out.Add({ Asset.GetObjectPathString(), MakeShared<FJsonValueObject>(AssetObj) });
		}
		Out.Sort([](const MCPPagination::FPageRow& A, const MCPPagination::FPageRow& B)
			{ return A.Id < B.Id; });
		return Out;
	};

	TArray<MCPPagination::FPageRow> Rows = Collect(TEXT("NiagaraSystem"), TEXT("System"));
	const int32 SystemCount = Rows.Num();
	// Emitter assets too (#67).
	Rows.Append(Collect(TEXT("NiagaraEmitter"), TEXT("Emitter")));

	auto Result = MCPSuccess();
	Result->SetNumberField(TEXT("systemCount"), SystemCount);
	Result->SetNumberField(TEXT("emitterCount"), Rows.Num() - SystemCount);
	MCPPagination::EmitPage(Page, Rows, TEXT("assets"), Result);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::ListNiagaraModules(const TSharedPtr<FJsonObject>& Params)
{
	const FString PathFilter = OptionalString(Params, TEXT("pathFilter"));

	// T3: paged. The engine ships around 200 NiagaraScripts and a project with
	// a VFX library adds more. The old form stopped the walk at `limit` BEFORE
	// applying pathFilter, so a filter that matched nothing in the first 200
	// assets reported an empty module list for modules that plainly exist.
	MCPPagination::FPageRequest Page;
	if (auto Err = MCPPagination::ReadPageRequest(
			Params,
			FString::Printf(TEXT("list_niagara_modules|pathFilter=%s"), *PathFilter),
			/*DefaultLimit*/ 200, /*MaxLimit*/ 2000, Page))
	{
		return Err;
	}

	IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	TArray<FAssetData> Assets;
	AR.GetAssetsByClass(FTopLevelAssetPath(TEXT("/Script/Niagara"), TEXT("NiagaraScript")), Assets, true);

	TArray<MCPPagination::FPageRow> Rows;
	Rows.Reserve(Assets.Num());
	for (const FAssetData& Asset : Assets)
	{
		const FString PathStr = Asset.GetObjectPathString();
		if (!PathFilter.IsEmpty() && !PathStr.Contains(PathFilter)) continue;

		TSharedPtr<FJsonObject> AssetObj = MakeShared<FJsonObject>();
		AssetObj->SetStringField(TEXT("name"), Asset.AssetName.ToString());
		AssetObj->SetStringField(TEXT("path"), PathStr);
		// The asset's object path is the page anchor.
		Rows.Add({ PathStr, MakeShared<FJsonValueObject>(AssetObj) });
	}
	// The registry returns assets in scan order, which is not a contract.
	Rows.Sort([](const MCPPagination::FPageRow& A, const MCPPagination::FPageRow& B)
		{ return A.Id < B.Id; });

	auto Result = MCPSuccess();
	Result->SetNumberField(TEXT("totalAvailable"), Assets.Num());
	MCPPagination::EmitPage(Page, Rows, TEXT("modules"), Result);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::CreateNiagaraSystem(const TSharedPtr<FJsonObject>& Params)
{
	FString Name;
	if (auto Err = RequireString(Params, TEXT("name"), Name)) return Err;

	FString PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game/VFX"));
	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));

	UClass* FactoryClass = FindObject<UClass>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraSystemFactoryNew"));
	UFactory* Factory = nullptr;
	if (FactoryClass)
	{
		Factory = Cast<UFactory>(NewObject<UObject>(GetTransientPackage(), FactoryClass));
	}

	auto Created = MCPCreateAssetIdempotent<UNiagaraSystem>(Name, PackagePath, OnConflict, TEXT("NiagaraSystem"), Factory);
	if (Created.EarlyReturn) return Created.EarlyReturn;

	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Created.Asset, SaveError);

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("path"), Created.Asset->GetPathName());
	Result->SetStringField(TEXT("name"), Name);
	MCPSetDeleteAssetRollback(Result, Created.Asset->GetPathName());
	MCPNoteSaveOutcome(Result, Created.Asset->GetPathName(), bSaved, SaveError);

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::GetNiagaraInfo(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	REQUIRE_ASSET(UNiagaraSystem, System, AssetPath);

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("name"), System->GetName());
	Result->SetStringField(TEXT("path"), AssetPath);

	const TArray<FNiagaraEmitterHandle>& EmitterHandles = System->GetEmitterHandles();
	Result->SetNumberField(TEXT("emitterCount"), EmitterHandles.Num());

	TArray<TSharedPtr<FJsonValue>> EmitterArray;
	for (const FNiagaraEmitterHandle& Handle : EmitterHandles)
	{
		TSharedPtr<FJsonObject> EmitterObj = MakeShared<FJsonObject>();
		EmitterObj->SetStringField(TEXT("name"), Handle.GetName().ToString());
		EmitterObj->SetBoolField(TEXT("enabled"), Handle.GetIsEnabled());
		EmitterArray.Add(MakeShared<FJsonValueObject>(EmitterObj));
	}
	Result->SetArrayField(TEXT("emitters"), EmitterArray);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::ListEmittersInSystem(const TSharedPtr<FJsonObject>& Params)
{
	FString SystemPath;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;

	REQUIRE_ASSET(UNiagaraSystem, System, SystemPath);

	const TArray<FNiagaraEmitterHandle>& EmitterHandles = System->GetEmitterHandles();
	TArray<TSharedPtr<FJsonValue>> EmitterArray;
	for (const FNiagaraEmitterHandle& Handle : EmitterHandles)
	{
		TSharedPtr<FJsonObject> EmitterObj = MakeShared<FJsonObject>();
		EmitterObj->SetStringField(TEXT("name"), Handle.GetName().ToString());
		EmitterObj->SetBoolField(TEXT("enabled"), Handle.GetIsEnabled());
		EmitterObj->SetStringField(TEXT("uniqueName"), Handle.GetUniqueInstanceName());
		EmitterArray.Add(MakeShared<FJsonValueObject>(EmitterObj));
	}

	auto Result = MCPSuccess();
	Result->SetArrayField(TEXT("emitters"), EmitterArray);
	Result->SetNumberField(TEXT("count"), EmitterArray.Num());
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::CreateNiagaraEmitter(const TSharedPtr<FJsonObject>& Params)
{
	FString Name;
	if (auto Err = RequireString(Params, TEXT("name"), Name)) return Err;

	FString PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game/VFX"));
	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));
	const FString TemplatePath = OptionalString(Params, TEXT("templatePath"));
	const bool bInherit = OptionalBool(Params, TEXT("inherit"), false);

	UClass* EmitterClass = FindObject<UClass>(nullptr, TEXT("/Script/Niagara.NiagaraEmitter"));
	if (!EmitterClass)
	{
		return MCPPluginUnavailableError(TEXT("NiagaraEmitter class"), TEXT("Niagara"));
	}

	// Build the emitter through UNiagaraEmitterFactoryNew, not a bare NewObject.
	// The factory's empty-emitter path initializes a UNiagaraScriptSource +
	// graph (GraphSource) plus default modules and a sprite renderer - the same
	// asset the "Niagara Emitter" content-browser action produces. A bare
	// NewObject'd emitter has GraphSource==nullptr, "succeeds" here, then
	// crashes the editor the moment it is added to a system. IAssetTools::
	// CreateAsset runs FactoryCreateNew headlessly (no ConfigureProperties UI),
	// and the factory defaults (EmitterToCopy=null) select the empty path.
	UNiagaraEmitterFactoryNew* Factory = NewObject<UNiagaraEmitterFactoryNew>();
	FGCRootScope FactoryRoot(Factory);

	// templatePath was documented and never read, so "create an emitter from
	// this template" silently produced an empty default emitter instead - the
	// caller only found out when the new emitter did none of what the template
	// does. The factory's copy path is the same one the content browser's
	// "create from template" uses.
	TStrongObjectPtr<UNiagaraEmitter> TemplateGuard;
	if (TemplatePath.IsEmpty() && bInherit)
	{
		return MCPError(TEXT("inherit=true needs a templatePath - there is nothing to inherit from otherwise."));
	}
	if (!TemplatePath.IsEmpty())
	{
		// LoadAssetByPath, not a bare LoadObject: asset(list)/asset(search)
		// return "/Game/VFX/E_Fire" and only "/Game/VFX/E_Fire.E_Fire" loads,
		// so the documented path form failed with a misleading type error.
		UNiagaraEmitter* Template = LoadAssetByPath<UNiagaraEmitter>(TemplatePath);
		if (!Template)
		{
			return MCPError(FString::Printf(
				TEXT("templatePath did not resolve to a NiagaraEmitter: %s"), *TemplatePath));
		}
		// EmitterToCopy is a TWeakObjectPtr and nothing else references a
		// freshly loaded asset. If it goes stale before FactoryCreateNew runs,
		// the factory silently falls into its empty-emitter branch and produces
		// the default asset this parameter exists to avoid.
		TemplateGuard.Reset(Template);
		Factory->EmitterToCopy = Template;
		// Copy rather than inherit: an inherited emitter tracks the template and
		// refuses local edits to inherited modules, which is not what a caller
		// asking for a starting point wants, and is not reversible from here.
		Factory->bUseInheritance = bInherit;
	}

	auto Created = MCPCreateAssetIdempotent<UObject>(Name, PackagePath, OnConflict, TEXT("NiagaraEmitter"), EmitterClass, Factory);
	if (Created.EarlyReturn) return Created.EarlyReturn;

	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Created.Asset, SaveError);

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("path"), Created.Asset->GetPathName());
	Result->SetStringField(TEXT("name"), Name);
	if (!TemplatePath.IsEmpty())
	{
		Result->SetStringField(TEXT("templatePath"), TemplatePath);
		Result->SetBoolField(TEXT("inherited"), Factory->bUseInheritance);
	}
	MCPSetDeleteAssetRollback(Result, Created.Asset->GetPathName());
	MCPNoteSaveOutcome(Result, Created.Asset->GetPathName(), bSaved, SaveError);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::SpawnNiagaraAtLocation(const TSharedPtr<FJsonObject>& Params)
{
	FString SystemPath;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;

	// Every parameter is read before anything can fail (#1057).
	// Location accepts nested {x,y,z} or flat x/y/z params (#70).
	FVector Location = OptionalVec3(Params, TEXT("location"));
	if (Location == FVector::ZeroVector)
	{
		ReadVec3Fields(Params, Location);
	}
	FRotator Rotation = OptionalRotator(Params, TEXT("rotation"));
	if (Rotation == FRotator::ZeroRotator)
	{
		ReadRotatorFields(Params, Rotation);
	}

	// Parse scale. Every axis is read; stopping at the first one present lost the rest.
	FVector Scale = FVector::OneVector;
	double ScaleX = 1, ScaleY = 1, ScaleZ = 1;
	const bool bHasScaleX = TryGetNumberParam(Params, TEXT("scaleX"), ScaleX);
	const bool bHasScaleY = TryGetNumberParam(Params, TEXT("scaleY"), ScaleY);
	const bool bHasScaleZ = TryGetNumberParam(Params, TEXT("scaleZ"), ScaleZ);
	if (bHasScaleX || bHasScaleY || bHasScaleZ)
	{
		Scale = FVector(ScaleX, ScaleY, ScaleZ);
	}

	// Default autoDestroy to false so editor spawns persist (#66)
	bool bAutoDestroy = OptionalBool(Params, TEXT("autoDestroy"), false);

	FString Label = OptionalString(Params, TEXT("label"));

	REQUIRE_ASSET(UNiagaraSystem, NiagaraSystem, SystemPath);

	REQUIRE_EDITOR_WORLD(World);

	// Idempotency: if a label is provided and an actor with that label already exists, short-circuit
	if (auto ExistingActor = MCPCheckActorLabelExists(World, Label, TEXT("skip"), TEXT("Niagara actor")))
	{
		return ExistingActor;
	}

	// Every spawn gets its own ANiagaraActor host. SpawnSystemAtLocation in an
	// editor world parents the component to WorldSettings, so a label or a
	// delete_actor rollback would land on WorldSettings (#1396).
	FActorSpawnParameters SpawnParams;
	ANiagaraActor* Host = World->SpawnActor<ANiagaraActor>(ANiagaraActor::StaticClass(), Location, Rotation, SpawnParams);
	if (!Host)
	{
		return MCPError(TEXT("Failed to spawn an ANiagaraActor host for the Niagara system"));
	}
	UNiagaraComponent* SpawnedComponent = Host->GetNiagaraComponent();
	if (!SpawnedComponent)
	{
		Host->Destroy();
		return MCPError(TEXT("Spawned ANiagaraActor host has no NiagaraComponent"));
	}
	Host->SetActorScale3D(Scale);
	Host->SetDestroyOnSystemFinish(bAutoDestroy);
	SpawnedComponent->SetAsset(NiagaraSystem);
	if (!Label.IsEmpty())
	{
		Host->SetActorLabel(*Label);
	}
	SpawnedComponent->Activate(/*bReset=*/true);

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("systemPath"), SystemPath);
	Result->SetStringField(TEXT("componentName"), SpawnedComponent->GetName());
	Result->SetStringField(TEXT("actorLabel"), Host->GetActorLabel());
	Result->SetStringField(TEXT("actorPath"), Host->GetPathName());
	Result->SetStringField(TEXT("actorName"), Host->GetName());
	Result->SetStringField(TEXT("actorClass"), Host->GetClass()->GetName());
	Result->SetBoolField(TEXT("hostCreated"), true);

	// The path names only the host this call created, so the inverse cannot reach a namesake.
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("actorPath"), Host->GetPathName());
	MCPSetRollback(Result, TEXT("delete_actor"), Payload);

	TSharedPtr<FJsonObject> LocationObj = MakeShared<FJsonObject>();
	LocationObj->SetNumberField(TEXT("x"), Location.X);
	LocationObj->SetNumberField(TEXT("y"), Location.Y);
	LocationObj->SetNumberField(TEXT("z"), Location.Z);
	Result->SetObjectField(TEXT("location"), LocationObj);

	TSharedPtr<FJsonObject> RotationObj = MakeShared<FJsonObject>();
	RotationObj->SetNumberField(TEXT("pitch"), Rotation.Pitch);
	RotationObj->SetNumberField(TEXT("yaw"), Rotation.Yaw);
	RotationObj->SetNumberField(TEXT("roll"), Rotation.Roll);
	Result->SetObjectField(TEXT("rotation"), RotationObj);

	Result->SetBoolField(TEXT("autoDestroy"), bAutoDestroy);
	return MCPResult(Result);
}

// spawn_niagara_actor: place a labeled ANiagaraActor in the editor world, assign
// the system and activate unless activate=false (#537).
TSharedPtr<FJsonValue> FNiagaraHandlers::SpawnNiagaraActor(const TSharedPtr<FJsonObject>& Params)
{
	FString SystemPath;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;

	// Every parameter is read before anything can fail (#1057).
	FVector Location = OptionalVec3(Params, TEXT("location"));
	if (Location == FVector::ZeroVector) ReadVec3Fields(Params, Location);
	FRotator Rotation = OptionalRotator(Params, TEXT("rotation"));
	if (Rotation == FRotator::ZeroRotator) ReadRotatorFields(Params, Rotation);
	const FString Label = OptionalString(Params, TEXT("label"));
	const bool bActivate = OptionalBool(Params, TEXT("activate"), true);

	REQUIRE_ASSET(UNiagaraSystem, NiagaraSystem, SystemPath);

	REQUIRE_EDITOR_WORLD(World);

	if (auto ExistingActor = MCPCheckActorLabelExists(World, Label, TEXT("skip"), TEXT("Niagara actor")))
	{
		return ExistingActor;
	}

	FActorSpawnParameters SpawnParams;
	ANiagaraActor* Actor = World->SpawnActor<ANiagaraActor>(ANiagaraActor::StaticClass(), Location, Rotation, SpawnParams);
	if (!Actor)
	{
		return MCPError(TEXT("Failed to spawn ANiagaraActor"));
	}

	UNiagaraComponent* Comp = Actor->GetNiagaraComponent();
	if (!Comp)
	{
		Actor->Destroy();
		return MCPError(TEXT("Spawned ANiagaraActor has no NiagaraComponent"));
	}

	Comp->SetAsset(NiagaraSystem);
	if (!Label.IsEmpty()) Actor->SetActorLabel(*Label);
	if (bActivate) Comp->Activate(/*bReset=*/true);

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("systemPath"), SystemPath);
	Result->SetStringField(TEXT("actorLabel"), Actor->GetActorLabel());
	Result->SetStringField(TEXT("actorPath"), Actor->GetPathName());
	Result->SetStringField(TEXT("actorName"), Actor->GetName());
	Result->SetBoolField(TEXT("activated"), bActivate);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("actorPath"), Actor->GetPathName());
	MCPSetRollback(Result, TEXT("delete_actor"), Payload);
	return MCPResult(Result);
}

// reactivate_niagara -- reset + reactivate the Niagara component on a placed
// actor (e.g. to replay a burst before an offscreen capture). (#537)
// Params: actorLabel.
TSharedPtr<FJsonValue> FNiagaraHandlers::ReactivateNiagara(const TSharedPtr<FJsonObject>& Params)
{
	REQUIRE_EDITOR_WORLD(World);

	TSharedPtr<FJsonValue> ActorErr;
	AActor* Actor = MCPResolveActor(World, Params, ActorErr);
	if (!Actor) return ActorErr;
	const FString ActorLabel = Actor->GetActorLabel();
	UNiagaraComponent* Comp = Actor->FindComponentByClass<UNiagaraComponent>();
	if (!Comp)
	{
		return MCPError(FString::Printf(TEXT("No NiagaraComponent on actor: %s"), *ActorLabel));
	}

	Comp->Deactivate();
	Comp->ResetSystem();
	Comp->Activate(/*bReset=*/true);

	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("actorLabel"), ActorLabel);
	Result->SetStringField(TEXT("actorPath"), Actor->GetPathName());

	// No inverse. This restarts a running simulation: the particles that were
	// alive are gone and the age the system had reached cannot be put back.
	// Calling it again restarts it a second time rather than restoring anything.
	// Nothing on the asset or the actor changed, so there is no authored state
	// to undo either.
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("Resetting a running Niagara system has no inverse: the simulation state it discarded is not recorded anywhere and reactivating again only restarts it once more. No asset or actor property was modified by this call."));
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::SetNiagaraParameter(const TSharedPtr<FJsonObject>& Params)
{
	FString ActorLabel;
	if (auto Err = RequireStringAlt(Params, TEXT("actorLabel"), TEXT("actorPath"), ActorLabel)) return Err;

	FString ParameterName;
	if (auto Err = RequireString(Params, TEXT("parameterName"), ParameterName)) return Err;

	FString ParameterType = OptionalString(Params, TEXT("parameterType"), TEXT("float"));
	// Read by the branch parameterType selects, after the actor lookup.
	MCPReadParamsAhead(Params, { TEXT("value"), TEXT("valueX"), TEXT("valueY"), TEXT("valueZ") });

	REQUIRE_EDITOR_WORLD(World);

	TSharedPtr<FJsonValue> ActorErr;
	AActor* FoundActor = MCPResolveActor(World, Params, ActorErr);
	if (!FoundActor) return ActorErr;
	ActorLabel = FoundActor->GetActorLabel();

	// Get Niagara component from the actor
	UNiagaraComponent* NiagaraComp = FoundActor->FindComponentByClass<UNiagaraComponent>();
	if (!NiagaraComp)
	{
		return MCPError(FString::Printf(TEXT("No NiagaraComponent found on actor: %s"), *ActorLabel));
	}

	auto Result = MCPSuccess();

	// The override this call writes lives on the component and persists with the
	// actor, so it has a previous value worth carrying. Each branch reads its own
	// through the matching getter, whose bIsValid says whether the parameter was
	// there to read at all.
	TSharedPtr<FJsonObject> RollbackPayload = MakeShared<FJsonObject>();
	bool bHadPreviousValue = false;
	bool bValueChanged = true;

	// Set parameter based on type
	FName ParamFName(*ParameterName);
	if (ParameterType == TEXT("float"))
	{
		double Value = 0;
		if (!TryGetNumberParam(Params, TEXT("value"), Value))
		{
			return MCPError(TEXT("Missing 'value' parameter for float type"));
		}
		bool bIsValid = false;
#if UE_MCP_HAS_NIAGARA_COMPONENT_VARIABLE_GETTERS
		const float PreviousFloat = NiagaraComp->GetVariableFloat(ParamFName, bIsValid);
#else
		float PreviousFloatRead = 0.f;
		bIsValid = MCPNiagaraReadUserParameter(NiagaraComp, ParamFName,
			FNiagaraTypeDefinition::GetFloatDef(), PreviousFloatRead);
		const float PreviousFloat = PreviousFloatRead;
#endif
		if (bIsValid)
		{
			bHadPreviousValue = true;
			bValueChanged = !FMath::IsNearlyEqual(PreviousFloat, (float)Value);
			RollbackPayload->SetNumberField(TEXT("value"), PreviousFloat);
			Result->SetNumberField(TEXT("previousValue"), PreviousFloat);
		}
		NiagaraComp->SetVariableFloat(ParamFName, (float)Value);
		Result->SetNumberField(TEXT("value"), Value);
	}
	else if (ParameterType == TEXT("vector"))
	{
		double VX = 0, VY = 0, VZ = 0;
		TryGetNumberParam(Params, TEXT("valueX"), VX);
		TryGetNumberParam(Params, TEXT("valueY"), VY);
		TryGetNumberParam(Params, TEXT("valueZ"), VZ);
		FVector VecValue(VX, VY, VZ);
		bool bIsValid = false;
#if UE_MCP_HAS_NIAGARA_COMPONENT_VARIABLE_GETTERS
		const FVector PreviousVec = NiagaraComp->GetVariableVec3(ParamFName, bIsValid);
#else
		FVector3f PreviousVecRead(0.f);
		bIsValid = MCPNiagaraReadUserParameter(NiagaraComp, ParamFName,
			FNiagaraTypeDefinition::GetVec3Def(), PreviousVecRead);
		const FVector PreviousVec(PreviousVecRead);
#endif
		if (bIsValid)
		{
			bHadPreviousValue = true;
			bValueChanged = !PreviousVec.Equals(VecValue);
			RollbackPayload->SetNumberField(TEXT("valueX"), PreviousVec.X);
			RollbackPayload->SetNumberField(TEXT("valueY"), PreviousVec.Y);
			RollbackPayload->SetNumberField(TEXT("valueZ"), PreviousVec.Z);
		}
		NiagaraComp->SetVariableVec3(ParamFName, VecValue);

		TSharedPtr<FJsonObject> VecObj = MakeShared<FJsonObject>();
		VecObj->SetNumberField(TEXT("x"), VX);
		VecObj->SetNumberField(TEXT("y"), VY);
		VecObj->SetNumberField(TEXT("z"), VZ);
		Result->SetObjectField(TEXT("value"), VecObj);
	}
	else if (ParameterType == TEXT("bool"))
	{
		bool bValue = OptionalBool(Params, TEXT("value"), false);
		bool bIsValid = false;
#if UE_MCP_HAS_NIAGARA_COMPONENT_VARIABLE_GETTERS
		const bool bPreviousBool = NiagaraComp->GetVariableBool(ParamFName, bIsValid);
#else
		FNiagaraBool PreviousBoolRead;
		bIsValid = MCPNiagaraReadUserParameter(NiagaraComp, ParamFName,
			FNiagaraTypeDefinition::GetBoolDef(), PreviousBoolRead);
		const bool bPreviousBool = PreviousBoolRead.GetValue();
#endif
		if (bIsValid)
		{
			bHadPreviousValue = true;
			bValueChanged = bPreviousBool != bValue;
			RollbackPayload->SetBoolField(TEXT("value"), bPreviousBool);
			Result->SetBoolField(TEXT("previousValue"), bPreviousBool);
		}
		NiagaraComp->SetVariableBool(ParamFName, bValue);
		Result->SetBoolField(TEXT("value"), bValue);
	}
	else if (ParameterType == TEXT("int"))
	{
		double IntValue = OptionalNumber(Params, TEXT("value"), 0.0);
		bool bIsValid = false;
#if UE_MCP_HAS_NIAGARA_COMPONENT_VARIABLE_GETTERS
		const int32 PreviousInt = NiagaraComp->GetVariableInt(ParamFName, bIsValid);
#else
		int32 PreviousIntRead = 0;
		bIsValid = MCPNiagaraReadUserParameter(NiagaraComp, ParamFName,
			FNiagaraTypeDefinition::GetIntDef(), PreviousIntRead);
		const int32 PreviousInt = PreviousIntRead;
#endif
		if (bIsValid)
		{
			bHadPreviousValue = true;
			bValueChanged = PreviousInt != (int32)IntValue;
			RollbackPayload->SetNumberField(TEXT("value"), PreviousInt);
			Result->SetNumberField(TEXT("previousValue"), PreviousInt);
		}
		NiagaraComp->SetVariableInt(ParamFName, (int32)IntValue);
		Result->SetNumberField(TEXT("value"), IntValue);
	}
	else
	{
		return MCPError(FString::Printf(TEXT("Unsupported parameter type: %s (use float, vector, bool, or int)"), *ParameterType));
	}

	if (bValueChanged) MCPSetUpdated(Result);
	else Result->SetBoolField(TEXT("unchanged"), true);
	Result->SetStringField(TEXT("actorLabel"), ActorLabel);
	Result->SetStringField(TEXT("actorPath"), FoundActor->GetPathName());
	Result->SetStringField(TEXT("parameterName"), ParameterName);
	Result->SetStringField(TEXT("parameterType"), ParameterType);
	Result->SetBoolField(TEXT("hadPreviousValue"), bHadPreviousValue);

	if (bHadPreviousValue)
	{
		// Rollback: the same write aimed back at the value the component held.
		// Addressed by actorPath rather than the label, which is not unique.
		RollbackPayload->SetStringField(TEXT("actorPath"), FoundActor->GetPathName());
		RollbackPayload->SetStringField(TEXT("parameterName"), ParameterName);
		RollbackPayload->SetStringField(TEXT("parameterType"), ParameterType);
		MCPSetRollback(Result, TEXT("set_niagara_parameter"), RollbackPayload);
		Result->SetBoolField(TEXT("rollbackLossy"), false);
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("The component had no readable '%s' of type %s before this call, so there is no previous value to write back and no action that removes a user-parameter override. Check the name against niagara(list_system_parameters) if this is unexpected."),
			*ParameterName, *ParameterType));
	}
	return MCPResult(Result);
}

// An emitter is only safely addable to a system when its target version has a
// GraphSource. A bare NewObject'd UNiagaraEmitter (how create_niagara_emitter
// used to build them) or any asset left in a broken state has
// GraphSource==nullptr; passing one to FNiagaraEditorUtilities::AddEmitterToSystem
// makes Niagara's RebuildEmitterNodes dereference it and hard-crashes the editor
// (ensure GraphSource != nullptr at NiagaraEmitter.cpp, then an access violation).
// Every add-path must gate on this instead of trusting the emitter loaded clean.
static bool EmitterHasGraphSource(UNiagaraEmitter* Emitter, const FGuid& Version)
{
	if (!Emitter) return false;
	const FVersionedNiagaraEmitterData* Data = Version.IsValid()
		? Emitter->GetEmitterData(Version)
		: Emitter->GetLatestEmitterData();
	return Data != nullptr && Data->GraphSource != nullptr;
}

TSharedPtr<FJsonValue> FNiagaraHandlers::AddEmitterToSystem(const TSharedPtr<FJsonObject>& Params)
{
	FString SystemPath;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;

	FString EmitterPath;
	if (auto Err = RequireString(Params, TEXT("emitterPath"), EmitterPath)) return Err;

	REQUIRE_ASSET(UNiagaraSystem, System, SystemPath);
	REQUIRE_ASSET(UNiagaraEmitter, Emitter, EmitterPath);

	// Idempotency: if an emitter with the same source asset is already present, short-circuit
	const FName EmitterFName = Emitter->GetFName();
	for (const FNiagaraEmitterHandle& H : System->GetEmitterHandles())
	{
		if (H.GetInstance().Emitter == Emitter || H.GetName() == EmitterFName)
		{
			auto Existed = MCPSuccess();
			MCPSetExisted(Existed);
			Existed->SetStringField(TEXT("systemPath"), SystemPath);
			Existed->SetStringField(TEXT("emitterPath"), EmitterPath);
			Existed->SetStringField(TEXT("emitterHandleName"), H.GetName().ToString());
			Existed->SetNumberField(TEXT("emitterCount"), System->GetEmitterHandles().Num());
			return MCPResult(Existed);
		}
	}

	// #275: the original implementation called System->AddEmitterHandle
	// directly, which crashed the editor when the parent system had zero
	// emitters (live system instances were not killed before mutating the
	// handle list, the overview graph wasn't rebuilt, and name collisions
	// against the system's outer triggered a checkSlow). Use the canonical
	// NiagaraEditor helper instead - it kills system instances, resolves a
	// unique handle name, calls RebuildEmitterNodes, and synchronizes the
	// system's overview graph. This is the same path the editor uses for
	// "Add Emitter to System" in the Niagara System editor.
	const FGuid EmitterVersion = Emitter->GetExposedVersion().VersionGuid;
	// Guard: a GraphSource-less emitter crashes AddEmitterToSystem. Fail cleanly.
	if (!EmitterHasGraphSource(Emitter, EmitterVersion))
	{
		return MCPError(FString::Printf(
			TEXT("Emitter '%s' has no GraphSource - it was created empty/invalid and cannot be added to a system (adding it would crash the editor). Recreate it with create_niagara_emitter, which now initializes a valid graph."),
			*EmitterPath));
	}
	const FGuid HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(*System, *Emitter, EmitterVersion);
	if (!HandleId.IsValid())
	{
		return MCPError(FString::Printf(TEXT("FNiagaraEditorUtilities::AddEmitterToSystem returned invalid handle for %s"), *EmitterPath));
	}

	// Save the loaded system object itself (#223): a save by path can resolve
	// a different in-memory instance and drop the new handle.
	System->PostEditChange();
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(System, SaveError);

	// Re-find the handle by id so the response reports the actual stored name
	// (AddEmitterToSystem deduplicates / renumbers when there's a collision).
	FName StoredHandleName = NAME_None;
	for (const FNiagaraEmitterHandle& H : System->GetEmitterHandles())
	{
		if (H.GetId() == HandleId)
		{
			StoredHandleName = H.GetName();
			break;
		}
	}

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("systemPath"), SystemPath);
	Result->SetStringField(TEXT("emitterPath"), EmitterPath);
	Result->SetStringField(TEXT("emitterHandleName"), StoredHandleName.ToString());
	Result->SetStringField(TEXT("emitterHandleId"), HandleId.ToString());
	Result->SetNumberField(TEXT("emitterCount"), System->GetEmitterHandles().Num());

	// Rollback: take the handle back out. remove_emitter_from_system matches on
	// the handle name it is given, which is why the STORED name is passed rather
	// than the emitter asset's - AddEmitterToSystem renumbers on a collision, so
	// the two are not always the same string.
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("systemPath"), SystemPath);
	Payload->SetStringField(TEXT("emitterName"), StoredHandleName.ToString());
	MCPSetRollback(Result, TEXT("remove_emitter_from_system"), Payload);
	Result->SetBoolField(TEXT("rollbackLossy"), false);
	MCPNoteSaveOutcome(Result, SystemPath, bSaved, SaveError);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::SetEmitterProperty(const TSharedPtr<FJsonObject>& Params)
{
	FString SystemPath;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;

	FString EmitterName = OptionalString(Params, TEXT("emitterName"));

	FString PropName;
	if (auto Err = RequireString(Params, TEXT("propertyName"), PropName)) return Err;

	FString Value;
	if (auto Err = RequireString(Params, TEXT("value"), Value)) return Err;

	REQUIRE_ASSET(UNiagaraSystem, System, SystemPath);

	// Find the emitter handle by name (use first if no name specified)
	const TArray<FNiagaraEmitterHandle>& Handles = System->GetEmitterHandles();
	int32 TargetIdx = -1;
	if (EmitterName.IsEmpty() && Handles.Num() > 0)
	{
		TargetIdx = 0;
	}
	else
	{
		for (int32 i = 0; i < Handles.Num(); i++)
		{
			if (Handles[i].GetName().ToString() == EmitterName || Handles[i].GetUniqueInstanceName() == EmitterName)
			{
				TargetIdx = i;
				break;
			}
		}
	}

	if (TargetIdx < 0)
	{
		TArray<FString> Names;
		for (const FNiagaraEmitterHandle& H : Handles) Names.Add(H.GetName().ToString());
		return MCPError(FString::Printf(
			TEXT("Emitter '%s' not found. Available: [%s]"), *EmitterName, *FString::Join(Names, TEXT(", "))));
	}

	// Try to set the property via reflection on the emitter handle's emitter data
	FVersionedNiagaraEmitterData* EmitterData = Handles[TargetIdx].GetInstance().GetEmitterData();
	if (!EmitterData)
	{
		return MCPError(TEXT("Could not access emitter data"));
	}

	auto Result = MCPSuccess();

	// The handle name this call resolved to. Passing it back in the rollback
	// means the replay lands on the same emitter even when the caller addressed
	// it by leaving emitterName empty (which means "the first one").
	const FString ResolvedEmitterName = Handles[TargetIdx].GetName().ToString();

	// Handle common properties
	bool bSet = false;
	bool bHasPreviousValue = false;
	bool bChanged = true;
	FString PreviousValue;
	if (PropName.Equals(TEXT("enabled"), ESearchCase::IgnoreCase))
	{
		const bool bEnabled = Value.ToBool();
		const bool bWasEnabled = Handles[TargetIdx].GetIsEnabled();
		PreviousValue = bWasEnabled ? TEXT("true") : TEXT("false");
		bHasPreviousValue = true;
		bChanged = bWasEnabled != bEnabled;
		System->Modify();
		// GetEmitterHandles() is const; the editor mutates via a non-const handle.
		FNiagaraEmitterHandle& MutableHandle = const_cast<FNiagaraEmitterHandle&>(Handles[TargetIdx]);
		MutableHandle.SetIsEnabled(bEnabled, *System, /*bRecompileIfChanged*/ true);
		bSet = true;
		Result->SetBoolField(TEXT("enabled"), bEnabled);
		Result->SetBoolField(TEXT("previousEnabled"), bWasEnabled);
	}
	else if (PropName.Equals(TEXT("name"), ESearchCase::IgnoreCase))
	{
		PreviousValue = ResolvedEmitterName;
		bHasPreviousValue = true;
		System->Modify();
		// SetName also renames the emitter's unique name, so its Emitter.*
		// parameter namespace follows. It de-duplicates against the system's
		// other emitters, so the name it lands on can differ from Value.
		FNiagaraEmitterHandle& MutableHandle = const_cast<FNiagaraEmitterHandle&>(Handles[TargetIdx]);
		MutableHandle.SetName(FName(*Value), *System);
		System->RequestCompile(false);
		bChanged = MutableHandle.GetName().ToString() != PreviousValue;
		bSet = true;
		Result->SetStringField(TEXT("newEmitterName"), MutableHandle.GetName().ToString());
	}

	// Try reflection on the EmitterData's properties
	if (!bSet)
	{
		UStruct* Struct = FVersionedNiagaraEmitterData::StaticStruct();
		FProperty* Prop = Struct->FindPropertyByName(FName(*PropName));
		if (Prop)
		{
			void* ValuePtr = Prop->ContainerPtrToValuePtr<void>(EmitterData);
			// Export before import. The same property read back through the same
			// reflection path produces text this handler imports, so the inverse
			// is this call with that text as its value.
			Prop->ExportText_Direct(PreviousValue, ValuePtr, ValuePtr, nullptr, PPF_None);
			const TCHAR* ImportResult = Prop->ImportText_Direct(*Value, ValuePtr, nullptr, PPF_None);
			bSet = (ImportResult != nullptr);
			// An empty export is not a value this action can be handed back:
			// 'value' goes through RequireString, which rejects the empty
			// string, so a rollback carrying one would fail with "Missing
			// required parameter 'value'" instead of restoring anything. An
			// empty FString, a None FName and an empty container all land here.
			bHasPreviousValue = bSet && !PreviousValue.IsEmpty();
			if (bSet)
			{
				FString AfterValue;
				Prop->ExportText_Direct(AfterValue, ValuePtr, ValuePtr, nullptr, PPF_None);
				bChanged = AfterValue != PreviousValue;
			}
		}
	}

	FString SaveError;
	const bool bSaved = bSet && SaveAssetPackageChecked(System, SaveError);

	if (bSet && bChanged) MCPSetUpdated(Result);
	else if (bSet) Result->SetBoolField(TEXT("unchanged"), true);
	Result->SetStringField(TEXT("systemPath"), SystemPath);
	Result->SetStringField(TEXT("emitterName"), EmitterName);
	Result->SetStringField(TEXT("resolvedEmitterName"), ResolvedEmitterName);
	Result->SetStringField(TEXT("propertyName"), PropName);
	Result->SetStringField(TEXT("value"), Value);
	Result->SetBoolField(TEXT("success"), bSet);
	if (bSet) MCPNoteSaveOutcome(Result, SystemPath, bSaved, SaveError);

	if (bSet && !bChanged)
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("The property already held the value asked for, so nothing changed and there is nothing to undo."));
	}
	else if (bSet && bHasPreviousValue)
	{
		Result->SetStringField(TEXT("previousValue"), PreviousValue);
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("systemPath"), SystemPath);
		// The handle's current name rather than ResolvedEmitterName, so the
		// inverse of a rename addresses the emitter by the name it now has.
		Payload->SetStringField(TEXT("emitterName"), Handles[TargetIdx].GetName().ToString());
		Payload->SetStringField(TEXT("propertyName"), PropName);
		Payload->SetStringField(TEXT("value"), PreviousValue);
		MCPSetRollback(Result, TEXT("set_emitter_property"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), false);
	}
	else if (bSet)
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("'%s' exported to an empty string before this call (an empty FString, a None FName or an empty container). set_emitter_property takes its value through a required-string check that rejects the empty string, so no inverse is offered rather than one that would fail on replay. Clear the property in the Niagara editor if the change has to be undone."),
			*PropName));
	}
	if (!bSet)
	{
		// List available properties
		TArray<FString> PropNames;
		UStruct* Struct = FVersionedNiagaraEmitterData::StaticStruct();
		for (TFieldIterator<FProperty> It(Struct); It; ++It)
		{
			PropNames.Add(It->GetName());
		}
		Result->SetStringField(TEXT("error"), FString::Printf(
			TEXT("Property '%s' not found or could not be set. Available: [%s]"),
			*PropName, *FString::Join(PropNames, TEXT(", "))));
	}
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::GetEmitterInfo(const TSharedPtr<FJsonObject>& Params)
{
	const FString AssetPath = OptionalString(Params, TEXT("assetPath"), TEXT(""));
	FString SystemPath = OptionalString(Params, TEXT("systemPath"), TEXT(""));
	const FString EmitterName = OptionalString(Params, TEXT("emitterName"), TEXT(""));
	const int32 EmitterIndex = OptionalInt(Params, TEXT("emitterIndex"), 0);
	if (AssetPath.IsEmpty() == SystemPath.IsEmpty())
	{
		return MCPError(TEXT("Pass exactly one of 'assetPath' (a NiagaraEmitter or NiagaraSystem asset) or 'systemPath' (a NiagaraSystem, with emitterName or emitterIndex)."));
	}

	// An emitter inside a system is addressed by systemPath plus emitterName or
	// emitterIndex; a system path passed as assetPath means the same (#1552).
	UNiagaraSystem* System = nullptr;
	UNiagaraEmitter* Emitter = nullptr;
	if (!SystemPath.IsEmpty())
	{
		REQUIRE_ASSET(UNiagaraSystem, LoadedSystem, SystemPath);
		System = LoadedSystem;
	}
	else
	{
		UObject* Loaded = LoadAssetByPath<UObject>(AssetPath);
		if (!Loaded) return MCPAssetLoadError(AssetPath, TEXT("UNiagaraEmitter"));
		System = Cast<UNiagaraSystem>(Loaded);
		Emitter = Cast<UNiagaraEmitter>(Loaded);
		if (!System && !Emitter)
		{
			return MCPError(FString::Printf(
				TEXT("'%s' is a %s, not a NiagaraEmitter or NiagaraSystem."), *AssetPath, *Loaded->GetClass()->GetName()));
		}
		if (System) SystemPath = AssetPath;
	}

	auto Result = MCPSuccess();
	FVersionedNiagaraEmitterData* Data = nullptr;
	if (System)
	{
		FString ResolveError;
		const int32 HandleIndex = MCPNiagara::ResolveEmitterHandleIndex(System, EmitterName, EmitterIndex, ResolveError);
		if (HandleIndex == INDEX_NONE) return MCPError(ResolveError);
		FGuid Version;
		Data = MCPNiagara::ResolveEmitter(System, FString(), HandleIndex, Emitter, Version, ResolveError);
		if (!Data) return MCPError(ResolveError);
		const FNiagaraEmitterHandle& Handle = System->GetEmitterHandles()[HandleIndex];
		Result->SetStringField(TEXT("systemPath"), SystemPath);
		Result->SetStringField(TEXT("emitterName"), Handle.GetName().ToString());
		Result->SetNumberField(TEXT("emitterIndex"), HandleIndex);
		Result->SetBoolField(TEXT("enabled"), Handle.GetIsEnabled());
		Result->SetStringField(TEXT("path"), Emitter ? Emitter->GetPathName() : FString());
	}
	else
	{
		// A standalone emitter asset: its latest version (#68).
		Result->SetStringField(TEXT("path"), AssetPath);
		const TArray<FNiagaraAssetVersion>& Versions = Emitter->GetAllAvailableVersions();
		if (Versions.Num() > 0)
		{
			Data = Emitter->GetEmitterData(Versions.Last().VersionGuid);
		}
	}
	if (Emitter)
	{
		Result->SetStringField(TEXT("name"), Emitter->GetName());
		Result->SetStringField(TEXT("class"), Emitter->GetClass()->GetName());
	}

	if (Data)
	{
		// Simulation stages / sim target
		Result->SetStringField(TEXT("simTarget"),
			Data->SimTarget == ENiagaraSimTarget::CPUSim ? TEXT("CPU") : TEXT("GPU"));

		// Renderers
		TArray<TSharedPtr<FJsonValue>> RenderersArray;
		for (UNiagaraRendererProperties* Renderer : Data->GetRenderers())
		{
			if (!Renderer) continue;
			TSharedPtr<FJsonObject> RendObj = MakeShared<FJsonObject>();
			RendObj->SetStringField(TEXT("class"), Renderer->GetClass()->GetName());
			RendObj->SetBoolField(TEXT("enabled"), Renderer->GetIsEnabled());
			RenderersArray.Add(MakeShared<FJsonValueObject>(RendObj));
		}
		Result->SetArrayField(TEXT("renderers"), RenderersArray);
		Result->SetNumberField(TEXT("rendererCount"), RenderersArray.Num());

		// Every reflected emitter-data property with its value. Containers are
		// listed without one: the renderer array is reported above and the rest
		// are graph plumbing.
		TArray<TSharedPtr<FJsonValue>> PropsArray;
		UStruct* Struct = FVersionedNiagaraEmitterData::StaticStruct();
		for (TFieldIterator<FProperty> It(Struct); It; ++It)
		{
			TSharedPtr<FJsonObject> PropObj = MakeShared<FJsonObject>();
			PropObj->SetStringField(TEXT("name"), It->GetName());
			PropObj->SetStringField(TEXT("type"), It->GetCPPType());
			if (!It->IsA<FArrayProperty>() && !It->IsA<FMapProperty>() && !It->IsA<FSetProperty>())
			{
				PropObj->SetField(TEXT("value"), MCPQuery::PropertyToJson(*It, It->ContainerPtrToValuePtr<void>(Data)));
			}
			PropsArray.Add(MakeShared<FJsonValueObject>(PropObj));
		}
		Result->SetArrayField(TEXT("properties"), PropsArray);

		// The module stack per context. Spawn rate, loop behaviour and the
		// other stack settings are module inputs, read with list_module_inputs.
		TArray<MCPNiagara::FStackSlot> Slots;
		FString ContextError;
		MCPNiagara::CollectStackContexts(Data, TEXT("all"), Slots, ContextError);
		TArray<TSharedPtr<FJsonValue>> ModulesArray;
		for (const MCPNiagara::FStackSlot& Slot : Slots)
		{
			TArray<UNiagaraNodeFunctionCall*> Modules;
			MCPNiagara::OrderedModulesOfSlot(Slot, Modules);
			for (int32 StackIndex = 0; StackIndex < Modules.Num(); ++StackIndex)
			{
				const UNiagaraNodeFunctionCall* FC = Modules[StackIndex];
				TSharedPtr<FJsonObject> ModObj = MakeShared<FJsonObject>();
				ModObj->SetStringField(TEXT("stackContext"), Slot.Context);
				ModObj->SetNumberField(TEXT("stackIndex"), StackIndex);
				ModObj->SetStringField(TEXT("moduleName"), FC->GetFunctionName());
				ModObj->SetStringField(TEXT("scriptAsset"), FC->FunctionScript ? FC->FunctionScript->GetPathName() : FString());
				ModObj->SetBoolField(TEXT("enabled"), FC->GetDesiredEnabledState() != ENodeEnabledState::Disabled);
				ModulesArray.Add(MakeShared<FJsonValueObject>(ModObj));
			}
		}
		Result->SetArrayField(TEXT("modules"), ModulesArray);
		Result->SetNumberField(TEXT("moduleCount"), ModulesArray.Num());
		if (System)
		{
			Result->SetStringField(TEXT("hint"),
				TEXT("Module input values (SpawnRate, EmitterState loop settings, Lifetime) come from niagara(list_module_inputs) with this systemPath and emitterName."));
		}
	}

	return MCPResult(Result);
}

// ===========================================================================
// v0.7.10 - Niagara depth
// ===========================================================================

TSharedPtr<FJsonValue> FNiagaraHandlers::ListEmitterRenderers(const TSharedPtr<FJsonObject>& Params)
{
	FString SystemPath;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;
	FString EmitterName = OptionalString(Params, TEXT("emitterName"), TEXT(""));
	int32 EmitterIndex = OptionalInt(Params, TEXT("emitterIndex"), 0);

	REQUIRE_ASSET(UNiagaraSystem, System, SystemPath);

	UNiagaraEmitter* Emitter = nullptr;
	FGuid Version;
	FString ResolveError;
	FVersionedNiagaraEmitterData* Data = MCPNiagara::ResolveEmitter(System, EmitterName, EmitterIndex, Emitter, Version, ResolveError);
	if (!Data) return MCPError(ResolveError);

	TArray<TSharedPtr<FJsonValue>> RArr;
	int32 Idx = 0;
	for (UNiagaraRendererProperties* R : Data->GetRenderers())
	{
		if (!R) { ++Idx; continue; }
		TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetNumberField(TEXT("index"), Idx++);
		O->SetStringField(TEXT("class"), R->GetClass()->GetName());
		O->SetBoolField(TEXT("enabled"), R->GetIsEnabled());
		RArr.Add(MakeShared<FJsonValueObject>(O));
	}

	TSharedPtr<FJsonObject> Res = MCPSuccess();
	Res->SetStringField(TEXT("systemPath"), SystemPath);
	Res->SetStringField(TEXT("emitter"), Emitter ? Emitter->GetName() : TEXT(""));
	Res->SetArrayField(TEXT("renderers"), RArr);
	Res->SetNumberField(TEXT("rendererCount"), RArr.Num());
	return MCPResult(Res);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::AddEmitterRenderer(const TSharedPtr<FJsonObject>& Params)
{
	FString SystemPath;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;
	FString RendererType;
	if (auto Err = RequireString(Params, TEXT("rendererType"), RendererType)) return Err;
	FString EmitterName = OptionalString(Params, TEXT("emitterName"), TEXT(""));
	int32 EmitterIndex = OptionalInt(Params, TEXT("emitterIndex"), 0);

	REQUIRE_ASSET(UNiagaraSystem, System, SystemPath);

	UNiagaraEmitter* Emitter = nullptr;
	FGuid Version;
	FString ResolveError;
	FVersionedNiagaraEmitterData* Data = MCPNiagara::ResolveEmitter(System, EmitterName, EmitterIndex, Emitter, Version, ResolveError);
	if (!Data || !Emitter) return MCPError(ResolveError.IsEmpty() ? FString(TEXT("Emitter not resolved")) : ResolveError);

	UClass* RendererClass = nullptr;
	if (RendererType.Equals(TEXT("sprite"), ESearchCase::IgnoreCase))        RendererClass = UNiagaraSpriteRendererProperties::StaticClass();
	else if (RendererType.Equals(TEXT("mesh"), ESearchCase::IgnoreCase))     RendererClass = UNiagaraMeshRendererProperties::StaticClass();
	else if (RendererType.Equals(TEXT("ribbon"), ESearchCase::IgnoreCase))   RendererClass = UNiagaraRibbonRendererProperties::StaticClass();
	else
	{
		RendererClass = MCPResolveClassOfType(RendererType, UNiagaraRendererProperties::StaticClass());
	}
	if (!RendererClass || !RendererClass->IsChildOf(UNiagaraRendererProperties::StaticClass()))
	{
		return MCPError(FString::Printf(TEXT("Unknown renderer type: %s"), *RendererType));
	}

	UNiagaraRendererProperties* NewRenderer = NewObject<UNiagaraRendererProperties>(Emitter, RendererClass, NAME_None, RF_Transactional);
	Emitter->Modify();
	Emitter->AddRenderer(NewRenderer, Version);
	Emitter->PostEditChange();
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(System, SaveError);

	// Where the renderer landed, read off the emitter rather than assumed to be
	// the end of the list: rendererIndex is the only key remove_emitter_renderer
	// accepts, so it has to be the real one.
	const TArray<UNiagaraRendererProperties*> AfterAdd = Data->GetRenderers();
	const int32 NewRendererIndex = AfterAdd.IndexOfByKey(NewRenderer);

	TSharedPtr<FJsonObject> Res = MCPSuccess();
	MCPSetCreated(Res);
	MCPNoteSaveOutcome(Res, SystemPath, bSaved, SaveError);
	Res->SetStringField(TEXT("rendererClass"), RendererClass->GetName());
	Res->SetStringField(TEXT("emitter"), Emitter->GetName());
	Res->SetNumberField(TEXT("rendererIndex"), NewRendererIndex);
	Res->SetNumberField(TEXT("rendererCount"), AfterAdd.Num());

	if (NewRendererIndex != INDEX_NONE)
	{
		// Rollback: remove the renderer this call added. The emitter is
		// addressed with the caller's own emitterName/emitterIndex, which
		// already resolved once through the same resolver.
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("systemPath"), SystemPath);
		Payload->SetStringField(TEXT("emitterName"), EmitterName);
		Payload->SetNumberField(TEXT("emitterIndex"), EmitterIndex);
		Payload->SetNumberField(TEXT("rendererIndex"), NewRendererIndex);
		MCPSetRollback(Res, TEXT("remove_emitter_renderer"), Payload);
		// Not lossy: replayed against this emitter as it stands, the rollback
		// removes exactly the renderer this call added and nothing is left
		// behind. What it carries is a PRECONDITION rather than a loss, because
		// rendererIndex is the only key the remove action takes.
		Res->SetBoolField(TEXT("rollbackLossy"), false);
		Res->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("Exact while the renderer list is unchanged: the rollback removes index %d, which is where this call put the new renderer. remove_emitter_renderer has no key other than position, so a renderer added or removed on this emitter first shifts what that index names. Re-read list_emitter_renderers before rolling back out of order."),
			NewRendererIndex));
	}
	else
	{
		Res->SetBoolField(TEXT("rollbackPossible"), false);
		Res->SetStringField(TEXT("rollbackNote"),
			TEXT("The renderer was added but does not appear in the emitter's renderer list, so there is no index remove_emitter_renderer could be given. Re-read the emitter with list_emitter_renderers before removing anything."));
	}
	return MCPResult(Res);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::RemoveEmitterRenderer(const TSharedPtr<FJsonObject>& Params)
{
	FString SystemPath;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;
	const int32 RendererIndex = OptionalInt(Params, TEXT("rendererIndex"), -1);
	FString EmitterName = OptionalString(Params, TEXT("emitterName"), TEXT(""));
	int32 EmitterIndex = OptionalInt(Params, TEXT("emitterIndex"), 0);

	if (RendererIndex < 0) return MCPError(TEXT("Missing 'rendererIndex'"));

	REQUIRE_ASSET(UNiagaraSystem, System, SystemPath);

	UNiagaraEmitter* Emitter = nullptr;
	FGuid Version;
	FString ResolveError;
	FVersionedNiagaraEmitterData* Data = MCPNiagara::ResolveEmitter(System, EmitterName, EmitterIndex, Emitter, Version, ResolveError);
	if (!Data || !Emitter) return MCPError(ResolveError.IsEmpty() ? FString(TEXT("Emitter not resolved")) : ResolveError);

	TArray<UNiagaraRendererProperties*> Renderers = Data->GetRenderers();
	if (RendererIndex >= Renderers.Num()) return MCPError(TEXT("rendererIndex out of range"));

	UNiagaraRendererProperties* ToRemove = Renderers[RendererIndex];
	const FString RemovedClassName = ToRemove->GetClass()->GetName();
	const bool bRemovedWasEnabled = ToRemove->GetIsEnabled();
	Emitter->Modify();
	Emitter->RemoveRenderer(ToRemove, Version);
	Emitter->PostEditChange();
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(System, SaveError);

	TSharedPtr<FJsonObject> Res = MCPSuccess();
	MCPSetUpdated(Res);
	MCPNoteSaveOutcome(Res, SystemPath, bSaved, SaveError);
	Res->SetStringField(TEXT("emitter"), Emitter->GetName());
	Res->SetNumberField(TEXT("removedIndex"), RendererIndex);
	Res->SetStringField(TEXT("removedClass"), RemovedClassName);
	Res->SetBoolField(TEXT("removedWasEnabled"), bRemovedWasEnabled);

	// Rollback: put a renderer of the same class back. add_emitter_renderer
	// resolves a class name through MCPResolveClassOfType, so the
	// class this one really had is what gets recreated - but it comes back with
	// its class defaults and at the end of the list, which is the lossy part.
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("systemPath"), SystemPath);
	Payload->SetStringField(TEXT("emitterName"), EmitterName);
	Payload->SetNumberField(TEXT("emitterIndex"), EmitterIndex);
	Payload->SetStringField(TEXT("rendererType"), RemovedClassName);
	MCPSetRollback(Res, TEXT("add_emitter_renderer"), Payload);
	Res->SetBoolField(TEXT("rollbackLossy"), true);
	Res->SetStringField(TEXT("rollbackNote"), FString::Printf(
		TEXT("The rollback adds a fresh %s with class defaults. Nothing this renderer had configured comes back - its material, bindings, sort order, alignment and enabled state (%s) were not snapshotted before the removal. It is also appended to the end of the renderer list rather than restored at index %d, so any other index in flight shifts."),
		*RemovedClassName, bRemovedWasEnabled ? TEXT("enabled") : TEXT("disabled"), RendererIndex));
	return MCPResult(Res);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::SetRendererProperty(const TSharedPtr<FJsonObject>& Params)
{
	FString SystemPath;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;
	FString PropertyName;
	if (auto Err = RequireString(Params, TEXT("propertyName"), PropertyName)) return Err;
	const int32 RendererIndex = OptionalInt(Params, TEXT("rendererIndex"), 0);
	FString EmitterName = OptionalString(Params, TEXT("emitterName"), TEXT(""));
	int32 EmitterIndex = OptionalInt(Params, TEXT("emitterIndex"), 0);
	// Read before anything can fail (#1057). Each property branch below reads
	// it again in the shape that property takes.
	(void)TryGetParam(Params, TEXT("value"));

	REQUIRE_ASSET(UNiagaraSystem, System, SystemPath);

	UNiagaraEmitter* Emitter = nullptr;
	FGuid Version;
	FString ResolveError;
	FVersionedNiagaraEmitterData* Data = MCPNiagara::ResolveEmitter(System, EmitterName, EmitterIndex, Emitter, Version, ResolveError);
	if (!Data || !Emitter) return MCPError(ResolveError.IsEmpty() ? FString(TEXT("Emitter not resolved")) : ResolveError);

	TArray<UNiagaraRendererProperties*> Renderers = Data->GetRenderers();
	if (RendererIndex >= Renderers.Num() || !Renderers[RendererIndex])
	{
		return MCPError(TEXT("rendererIndex out of range or null"));
	}
	UNiagaraRendererProperties* R = Renderers[RendererIndex];

	FProperty* Prop = R->GetClass()->FindPropertyByName(*PropertyName);
	if (!Prop) return MCPError(FString::Printf(TEXT("Property not found: %s"), *PropertyName));

	FString StringValue;
	bool BoolValue = false;
	double NumValue = 0.0;
	// The inverse of a property write is the value that was there, in the shape
	// the branch that wrote it reads back. A branch that cannot express its
	// previous state (an object reference that was null) says so instead.
	TSharedPtr<FJsonObject> RollbackPayload = MakeShared<FJsonObject>();
	bool bRollbackExpressible = false;
	FString RollbackBlockedReason;
	R->Modify();
	if (FBoolProperty* BP = CastField<FBoolProperty>(Prop))
	{
		if (!TryGetBoolParam(Params, TEXT("value"), BoolValue)) return MCPError(TEXT("Expected bool 'value'"));
		void* Addr = BP->ContainerPtrToValuePtr<void>(R);
		RollbackPayload->SetBoolField(TEXT("value"), BP->GetPropertyValue(Addr));
		bRollbackExpressible = true;
		BP->SetPropertyValue(Addr, BoolValue);
	}
	else if (FNumericProperty* NP = CastField<FNumericProperty>(Prop))
	{
		if (!TryGetNumberParam(Params, TEXT("value"), NumValue)) return MCPError(TEXT("Expected numeric 'value'"));
		// SetFloatingPointPropertyValue is only implemented for float/double
		// properties; integer and enum-backed numerics need the integer setter.
		void* Addr = NP->ContainerPtrToValuePtr<void>(R);
		if (NP->IsFloatingPoint())
		{
			RollbackPayload->SetNumberField(TEXT("value"), NP->GetFloatingPointPropertyValue(Addr));
			bRollbackExpressible = true;
			NP->SetFloatingPointPropertyValue(Addr, NumValue);
		}
		else
		{
			RollbackPayload->SetNumberField(TEXT("value"), (double)NP->GetSignedIntPropertyValue(Addr));
			bRollbackExpressible = true;
			NP->SetIntPropertyValue(Addr, (int64)FMath::RoundToDouble(NumValue));
		}
	}
	else if (FStrProperty* SP = CastField<FStrProperty>(Prop))
	{
		if (!TryGetStringParam(Params, TEXT("value"), StringValue)) return MCPError(TEXT("Expected string 'value'"));
		void* Addr = SP->ContainerPtrToValuePtr<void>(R);
		RollbackPayload->SetStringField(TEXT("value"), SP->GetPropertyValue(Addr));
		bRollbackExpressible = true;
		SP->SetPropertyValue(Addr, StringValue);
	}
	else if (FObjectPropertyBase* OP = CastField<FObjectPropertyBase>(Prop))
	{
		// Object/asset reference (e.g. a sprite renderer's Material): 'value' is
		// the asset path.
		if (!TryGetStringParam(Params, TEXT("value"), StringValue)) return MCPError(TEXT("Expected string asset path 'value'"));
		UObject* Asset = MCPLoadAssetObject(StringValue);
		if (!Asset) return MCPAssetNotFoundError(StringValue);
		if (OP->PropertyClass && !Asset->IsA(OP->PropertyClass))
		{
			return MCPError(FString::Printf(TEXT("Asset %s is a %s, not a %s"), *StringValue, *Asset->GetClass()->GetName(), *OP->PropertyClass->GetName()));
		}
		void* Addr = OP->ContainerPtrToValuePtr<void>(R);
		if (UObject* PreviousAsset = OP->GetObjectPropertyValue(Addr))
		{
			RollbackPayload->SetStringField(TEXT("value"), PreviousAsset->GetPathName());
			bRollbackExpressible = true;
		}
		else
		{
			RollbackBlockedReason = FString::Printf(
				TEXT("'%s' held no asset before this call, and set_renderer_property cannot clear an object reference: it loads whatever path it is given and rejects one that resolves to nothing."), *PropertyName);
		}
		OP->SetObjectPropertyValue(Addr, Asset);
	}
	else
	{
		// #783: every renderer property type that is not bool/number/string/object
		// used to dead-end here, so authoring stalled on the first struct, enum,
		// name or array property. Route the rest through the shared recursive
		// JSON setter (the one behind set_pcg_node_settings and
		// set_component_property) instead of maintaining a type whitelist.
		const TSharedPtr<FJsonValue> RawValue = TryGetParam(Params, TEXT("value"));
		if (!RawValue.IsValid())
		{
			return MCPError(TEXT("Expected a 'value' for this property"));
		}
		void* Addr = Prop->ContainerPtrToValuePtr<void>(R);
		// Export before import. SetJsonOnProperty's last resort is to coerce a
		// JSON string and import it as UE export text, which is exactly the
		// form ExportText_Direct produces, so a struct, enum, name or array
		// round-trips back through this same branch.
		FString PreviousValueText;
		Prop->ExportText_Direct(PreviousValueText, Addr, Addr, R, PPF_None);
		FString SetError;
		if (!MCPJsonProperty::SetJsonOnProperty(Prop, Addr, RawValue, SetError))
		{
			return MCPError(FString::Printf(
				TEXT("Could not set %s (%s): %s"), *PropertyName, *Prop->GetCPPType(), *SetError));
		}
		// An empty export cannot be handed back: the JSON setter's last resort
		// imports the string as export text, and an empty one fails for most
		// property types rather than clearing the value.
		if (!PreviousValueText.IsEmpty())
		{
			RollbackPayload->SetStringField(TEXT("value"), PreviousValueText);
			bRollbackExpressible = true;
		}
		else
		{
			RollbackBlockedReason = FString::Printf(
				TEXT("'%s' exported to an empty string before this call (an empty FString, a None FName or an empty container). Replaying set_renderer_property with an empty value would fail its import rather than restore anything, so no inverse is offered."),
				*PropertyName);
		}
	}
	R->PostEditChange();
	Emitter->PostEditChange();
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(System, SaveError);

	TSharedPtr<FJsonObject> Res = MCPSuccess();
	MCPSetUpdated(Res);
	MCPNoteSaveOutcome(Res, SystemPath, bSaved, SaveError);
	Res->SetStringField(TEXT("property"), PropertyName);
	Res->SetStringField(TEXT("systemPath"), SystemPath);
	Res->SetNumberField(TEXT("rendererIndex"), RendererIndex);

	if (bRollbackExpressible)
	{
		// Rollback: the same write aimed back at the value read off the renderer
		// a moment ago, addressed by the caller's own emitter and renderer keys.
		RollbackPayload->SetStringField(TEXT("systemPath"), SystemPath);
		RollbackPayload->SetStringField(TEXT("propertyName"), PropertyName);
		RollbackPayload->SetNumberField(TEXT("rendererIndex"), RendererIndex);
		RollbackPayload->SetStringField(TEXT("emitterName"), EmitterName);
		RollbackPayload->SetNumberField(TEXT("emitterIndex"), EmitterIndex);
		MCPSetRollback(Res, TEXT("set_renderer_property"), RollbackPayload);
		Res->SetBoolField(TEXT("rollbackLossy"), false);
	}
	else
	{
		Res->SetBoolField(TEXT("rollbackPossible"), false);
		Res->SetStringField(TEXT("rollbackNote"), RollbackBlockedReason.IsEmpty()
			? TEXT("The previous value of this property could not be put into a form set_renderer_property accepts, so no inverse call is offered rather than one that would write something else.")
			: RollbackBlockedReason);
	}
	return MCPResult(Res);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::InspectDataInterface(const TSharedPtr<FJsonObject>& Params)
{
	FString SystemPath;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;

	REQUIRE_ASSET(UNiagaraSystem, System, SystemPath);

	TArray<TSharedPtr<FJsonValue>> DIs;

	const FNiagaraUserRedirectionParameterStore& UserParams = System->GetExposedParameters();
	TArray<FNiagaraVariable> AllVars;
	UserParams.GetParameters(AllVars);
	for (const FNiagaraVariable& Var : AllVars)
	{
		if (!Var.IsDataInterface()) continue;
		UNiagaraDataInterface* DI = UserParams.GetDataInterface(Var);
		if (!DI) continue;
		TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("name"), Var.GetName().ToString());
		O->SetStringField(TEXT("class"), DI->GetClass()->GetName());
		O->SetStringField(TEXT("scope"), TEXT("user"));
		DIs.Add(MakeShared<FJsonValueObject>(O));
	}

	TSharedPtr<FJsonObject> Res = MCPSuccess();
	Res->SetStringField(TEXT("systemPath"), SystemPath);
	Res->SetArrayField(TEXT("dataInterfaces"), DIs);
	Res->SetNumberField(TEXT("count"), DIs.Num());
	return MCPResult(Res);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::CreateNiagaraSystemFromSpec(const TSharedPtr<FJsonObject>& Params)
{
	FString Name;
	if (auto Err = RequireString(Params, TEXT("name"), Name)) return Err;
	FString PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game/VFX"));

	const TArray<TSharedPtr<FJsonValue>>* EmittersArr = nullptr;
	TryGetArrayParam(Params, TEXT("emitters"), EmittersArr);

	// Create the system through UNiagaraSystemFactoryNew, not a bare NewObject.
	// A NewObject'd UNiagaraSystem has no system spawn/update scripts and no
	// editor data; FNiagaraEditorUtilities::AddEmitterToSystem then dereferences
	// that missing state and hard-crashes the editor (access violation). The
	// factory's InitializeSystem sets up the scripts + editor data + default
	// nodes - the same asset the plain `create` action produces. (Mirrors
	// CreateNiagaraSystem.)
	UClass* SystemFactoryClass = FindObject<UClass>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraSystemFactoryNew"));
	UFactory* SystemFactory = SystemFactoryClass
		? Cast<UFactory>(NewObject<UObject>(GetTransientPackage(), SystemFactoryClass))
		: nullptr;
	auto Created = MCPCreateAssetIdempotent<UNiagaraSystem>(Name, PackagePath, OptionalString(Params, TEXT("onConflict"), TEXT("skip")), TEXT("NiagaraSystem"), SystemFactory);
	if (Created.EarlyReturn) return Created.EarlyReturn;
	UNiagaraSystem* System = Created.Asset;

	int32 AddedEmitters = 0;
	TArray<FString> SkippedEmitters;
	if (EmittersArr)
	{
		for (const TSharedPtr<FJsonValue>& V : *EmittersArr)
		{
			const TSharedPtr<FJsonObject>* EmitterObj = nullptr;
			if (!V->TryGetObject(EmitterObj)) continue;
			FString EmitterPath;
			if (!(*EmitterObj)->TryGetStringField(TEXT("path"), EmitterPath)) continue;
			UNiagaraEmitter* Source = LoadAssetByPath<UNiagaraEmitter>(EmitterPath);
			if (!Source) continue;
			const FGuid Version = Source->GetExposedVersion().VersionGuid;
			// Guard: skip GraphSource-less emitters instead of crashing the
			// editor. Surfaced in the result so the caller knows which ones
			// failed and can recreate them.
			if (!EmitterHasGraphSource(Source, Version))
			{
				SkippedEmitters.Add(EmitterPath);
				continue;
			}
			// #275: route through FNiagaraEditorUtilities so we get
			// KillSystemInstances + RebuildEmitterNodes + unique-name
			// resolution instead of mutating the handle list raw.
			const FGuid HandleId = FNiagaraEditorUtilities::AddEmitterToSystem(*System, *Source, Version);
			if (HandleId.IsValid()) ++AddedEmitters;
		}
	}

	System->PostEditChange();
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(System, SaveError);

	TSharedPtr<FJsonObject> Res = MCPSuccess();
	MCPSetCreated(Res);
	MCPNoteSaveOutcome(Res, System->GetPathName(), bSaved, SaveError);
	Res->SetStringField(TEXT("path"), System->GetPathName());
	Res->SetNumberField(TEXT("emittersAdded"), AddedEmitters);
	if (SkippedEmitters.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> Skipped;
		for (const FString& S : SkippedEmitters) Skipped.Add(MakeShared<FJsonValueString>(S));
		Res->SetArrayField(TEXT("skippedEmitters"), Skipped);
		Res->SetStringField(TEXT("warning"), FString::Printf(
			TEXT("%d emitter(s) were skipped because they have no GraphSource (created empty/invalid). Recreate them with create_niagara_emitter."),
			SkippedEmitters.Num()));
	}
	MCPSetDeleteAssetRollback(Res, System->GetPathName());
	return MCPResult(Res);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::GetCompiledHLSL(const TSharedPtr<FJsonObject>& Params)
{
	FString SystemPath;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;
	FString EmitterName = OptionalString(Params, TEXT("emitterName"), TEXT(""));
	int32 EmitterIndex = OptionalInt(Params, TEXT("emitterIndex"), 0);

	REQUIRE_ASSET(UNiagaraSystem, System, SystemPath);

	UNiagaraEmitter* Emitter = nullptr;
	FGuid Version;
	FString ResolveError;
	FVersionedNiagaraEmitterData* Data = MCPNiagara::ResolveEmitter(System, EmitterName, EmitterIndex, Emitter, Version, ResolveError);
	if (!Data) return MCPError(ResolveError);

	TSharedPtr<FJsonObject> Res = MCPSuccess();
	Res->SetStringField(TEXT("systemPath"), SystemPath);

	if (Data->SimTarget == ENiagaraSimTarget::GPUComputeSim)
	{
		UNiagaraScript* Script = Data->GetGPUComputeScript();
		if (Script)
		{
			Res->SetStringField(TEXT("scriptName"), Script->GetName());
			Res->SetBoolField(TEXT("isCompiled"), Script->IsCompilable());
		}
	}
	else
	{
		Res->SetStringField(TEXT("note"), TEXT("Emitter is CPU-sim; no compiled HLSL available"));
	}
	return MCPResult(Res);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::ListSystemParameters(const TSharedPtr<FJsonObject>& Params)
{
	FString SystemPath;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;

	REQUIRE_ASSET(UNiagaraSystem, System, SystemPath);

	const FNiagaraUserRedirectionParameterStore& UserParams = System->GetExposedParameters();
	TArray<FNiagaraVariable> Vars;
	UserParams.GetParameters(Vars);

	TArray<TSharedPtr<FJsonValue>> Arr;
	for (const FNiagaraVariable& V : Vars)
	{
		TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("name"), V.GetName().ToString());
		O->SetStringField(TEXT("type"), V.GetType().GetName());
		O->SetBoolField(TEXT("isDataInterface"), V.IsDataInterface());
		Arr.Add(MakeShared<FJsonValueObject>(O));
	}

	TSharedPtr<FJsonObject> Res = MCPSuccess();
	Res->SetStringField(TEXT("systemPath"), SystemPath);
	Res->SetArrayField(TEXT("parameters"), Arr);
	Res->SetNumberField(TEXT("parameterCount"), Arr.Num());
	return MCPResult(Res);
}

// ===========================================================================
// v0.7.14 - module inputs, static switches, HLSL modules
// ===========================================================================

namespace
{
	TSharedPtr<FJsonObject> NiagaraPinToJson(const UEdGraphPin* Pin)
	{
		TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("name"), Pin->PinName.ToString());
		O->SetStringField(TEXT("type"), Pin->PinType.PinCategory.ToString());
		O->SetStringField(TEXT("subCategory"), Pin->PinType.PinSubCategory.ToString());
		O->SetStringField(TEXT("defaultValue"), Pin->DefaultValue);
		O->SetBoolField(TEXT("linked"), Pin->LinkedTo.Num() > 0);
		return O;
	}

	// Parse a string into the raw byte layout of a Niagara input type. Covers the
	// scalar/vector/color types module inputs almost always use. Returns false
	// with a reason for unsupported types.
	bool FillNiagaraValueBytes(const FNiagaraTypeDefinition& T, const FString& Value, TArray<uint8>& Out, FString& OutErr)
	{
		auto ParseFloats = [](const FString& S, int32 N, TArray<float>& F)
		{
			TArray<FString> Parts;
			S.ParseIntoArray(Parts, TEXT(","), true);
			if (Parts.Num() == 1) S.ParseIntoArray(Parts, TEXT(" "), true);
			for (const FString& P : Parts) F.Add(FCString::Atof(*P.TrimStartAndEnd()));
			return F.Num() >= N;
		};

		if (T == FNiagaraTypeDefinition::GetFloatDef())
		{
			float V = FCString::Atof(*Value);
			Out.SetNumUninitialized(sizeof(float)); FMemory::Memcpy(Out.GetData(), &V, sizeof(float)); return true;
		}
		if (T == FNiagaraTypeDefinition::GetIntDef())
		{
			int32 V = FCString::Atoi(*Value);
			Out.SetNumUninitialized(sizeof(int32)); FMemory::Memcpy(Out.GetData(), &V, sizeof(int32)); return true;
		}
		if (T == FNiagaraTypeDefinition::GetBoolDef())
		{
			FNiagaraBool B; B.SetValue(Value.ToBool() || Value == TEXT("1"));
			Out.SetNumUninitialized(sizeof(FNiagaraBool)); FMemory::Memcpy(Out.GetData(), &B, sizeof(FNiagaraBool)); return true;
		}
		if (T == FNiagaraTypeDefinition::GetVec2Def())
		{
			TArray<float> F; if (!ParseFloats(Value, 2, F)) { OutErr = TEXT("expected 2 comma-separated floats"); return false; }
			FVector2f V(F[0], F[1]); Out.SetNumUninitialized(sizeof(V)); FMemory::Memcpy(Out.GetData(), &V, sizeof(V)); return true;
		}
		if (T == FNiagaraTypeDefinition::GetVec3Def())
		{
			TArray<float> F; if (!ParseFloats(Value, 3, F)) { OutErr = TEXT("expected 3 comma-separated floats"); return false; }
			FVector3f V(F[0], F[1], F[2]); Out.SetNumUninitialized(sizeof(V)); FMemory::Memcpy(Out.GetData(), &V, sizeof(V)); return true;
		}
		if (T == FNiagaraTypeDefinition::GetVec4Def() || T == FNiagaraTypeDefinition::GetColorDef())
		{
			TArray<float> F; if (!ParseFloats(Value, 4, F)) { OutErr = TEXT("expected 4 comma-separated floats"); return false; }
			FVector4f V(F[0], F[1], F[2], F[3]); Out.SetNumUninitialized(sizeof(V)); FMemory::Memcpy(Out.GetData(), &V, sizeof(V)); return true;
		}
		OutErr = FString::Printf(TEXT("unsupported input type '%s' for override-map set"), *T.GetName());
		return false;
	}

}


TSharedPtr<FJsonValue> FNiagaraHandlers::ListModuleInputs(const TSharedPtr<FJsonObject>& Params)
{
	// Read on every engine version, so the spec holds on 5.4 too (#1057).
	FString SystemPath;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;
	FString EmitterName = OptionalString(Params, TEXT("emitterName"), TEXT(""));
	int32 EmitterIndex = OptionalInt(Params, TEXT("emitterIndex"), 0);
	FString StackContext = OptionalString(Params, TEXT("stackContext"), TEXT("all"));
	FString ModuleFilter = OptionalString(Params, TEXT("moduleName"), TEXT(""));

#if !UE_MCP_HAS_5_5_API
	(void)EmitterIndex;
	// FNiagaraStackGraphUtilities::GetStackFunctionInputs and
	// FNiagaraStackFunctionInputBinder are declared but not exported in 5.4, and no reflected API stands in for them.
	return MCPUnsupportedEngineError(TEXT("Niagara module input editing"), TEXT("5.5"),
		TEXT("The NiagaraEditor stack API it reads and writes through is not exported in 5.4. On 5.4, set module inputs in the Niagara editor."));
#else

	REQUIRE_ASSET(UNiagaraSystem, System, SystemPath);

	UNiagaraEmitter* Emitter = nullptr;
	FGuid Version;
	FString ResolveError;
	FVersionedNiagaraEmitterData* Data = MCPNiagara::ResolveEmitter(System, EmitterName, EmitterIndex, Emitter, Version, ResolveError);
	if (!Data) return MCPError(ResolveError);

	TArray<MCPNiagara::FStackSlot> Scripts;
	FString ContextError;
	if (!MCPNiagara::CollectStackContexts(Data, StackContext, Scripts, ContextError)) return MCPError(ContextError);

	TArray<TSharedPtr<FJsonValue>> ModulesArr;
	for (const MCPNiagara::FStackSlot& Slot : Scripts)
	{
		// Only the modules wired into this context's output node (#1552).
		TArray<UNiagaraNodeFunctionCall*> Modules;
		MCPNiagara::OrderedModulesOfSlot(Slot, Modules);
		for (int32 StackIndex = 0; StackIndex < Modules.Num(); ++StackIndex)
		{
			UNiagaraNodeFunctionCall* FC = Modules[StackIndex];
			const FString ModName = FC->GetFunctionName();
			if (!ModuleFilter.IsEmpty() && !ModName.Equals(ModuleFilter, ESearchCase::IgnoreCase)) continue;

			TSharedPtr<FJsonObject> ModObj = MakeShared<FJsonObject>();
			ModObj->SetStringField(TEXT("stackContext"), Slot.Context);
			ModObj->SetNumberField(TEXT("stackIndex"), StackIndex);
			ModObj->SetStringField(TEXT("moduleName"), ModName);
			ModObj->SetStringField(TEXT("scriptAsset"), FC->FunctionScript ? FC->FunctionScript->GetPathName() : FString());
			ModObj->SetBoolField(TEXT("enabled"), FC->GetDesiredEnabledState() != ENodeEnabledState::Disabled);

			// #784: the function-call node's PINS are only the compile-time
			// switches and enums. The values an author actually sets - Spawn
			// Rate, Lifetime, Colour, Sprite Size - are module-script inputs
			// held in the override / rapid-iteration map, so enumerating pins
			// listed everything except the things worth setting. Use the same
			// enumeration set_module_input writes through, and read each value
			// back so the list is discoverable AND verifiable.
			TArray<TSharedPtr<FJsonValue>> Inputs;
			{
				FCompileConstantResolver Resolver(
					FVersionedNiagaraEmitter(Emitter, Version), Slot.Usage);
				TArray<FNiagaraVariable> InputVars;
				FNiagaraStackGraphUtilities::GetStackFunctionInputs(
					*FC, InputVars, Resolver,
					FNiagaraStackGraphUtilities::ENiagaraGetStackFunctionInputPinsOptions::ModuleInputsOnly, false);

				TArray<UNiagaraScript*> Dependents;
				for (const MCPNiagara::FStackSlot& Dep : Scripts)
				{
					if (Dep.Script) Dependents.Add(Dep.Script);
				}

				for (const FNiagaraVariable& Var : InputVars)
				{
					const FString FullName = Var.GetName().ToString();
					FString Head, Leaf;
					const FString ShortName = FullName.Split(TEXT("."), &Head, &Leaf,
						ESearchCase::IgnoreCase, ESearchDir::FromEnd) ? Leaf : FullName;

					TSharedPtr<FJsonObject> InObj = MakeShared<FJsonObject>();
					InObj->SetStringField(TEXT("name"), ShortName);
					InObj->SetStringField(TEXT("qualifiedName"), FullName);
					// Two inputs can share a leaf name (Module.Position.X and
					// Module.Velocity.X both shorten to "X"), and the leaf is
					// what set_module_input matches on - so flag when the short
					// name is not uniquely addressable.
					{
						int32 SameLeaf = 0;
						for (const FNiagaraVariable& Other : InputVars)
						{
							const FString OtherFull = Other.GetName().ToString();
							FString OH, OL;
							const FString OtherShort = OtherFull.Split(TEXT("."), &OH, &OL,
								ESearchCase::IgnoreCase, ESearchDir::FromEnd) ? OL : OtherFull;
							if (OtherShort == ShortName) ++SameLeaf;
						}
						if (SameLeaf > 1)
						{
							InObj->SetBoolField(TEXT("ambiguousShortName"), true);
							InObj->SetStringField(TEXT("addressAs"), FullName);
						}
					}
					InObj->SetStringField(TEXT("type"), Var.GetType().GetName());

					// The current value and where it comes from (#1552).
					const TSharedPtr<FJsonObject> ValueObj = MCPNiagara::ReadModuleInputValue(
						Slot, Emitter ? Emitter->GetUniqueEmitterName() : FString(), *FC, Var);
					for (const auto& Field : ValueObj->Values) InObj->SetField(Field.Key, Field.Value);

					// Whether set_module_input can bind this input through the
					// override map; the name is what set_module_input takes.
					FNiagaraStackFunctionInputBinder Binder;
					FText BindErr;
					const bool bBound = Emitter && Binder.TryBind(
						Slot.Script, Dependents, Resolver,
						Emitter->GetUniqueEmitterName(), FC, FName(*ShortName),
						TOptional<FNiagaraTypeDefinition>(Var.GetType()), true, BindErr);
					InObj->SetBoolField(TEXT("settable"), bBound);
					if (!bBound && !BindErr.IsEmpty())
					{
						InObj->SetStringField(TEXT("note"), BindErr.ToString());
					}
					Inputs.Add(MakeShared<FJsonValueObject>(InObj));
				}
			}

			// Compile-time switch/enum pins, kept separate so the two kinds of
			// "input" are not conflated the way they used to be.
			TArray<TSharedPtr<FJsonValue>> SwitchPins;
			TArray<TSharedPtr<FJsonValue>> Outputs;
			for (UEdGraphPin* Pin : FC->Pins)
			{
				if (!Pin) continue;
				if (Pin->Direction == EGPD_Input)  SwitchPins.Add(MakeShared<FJsonValueObject>(NiagaraPinToJson(Pin)));
				if (Pin->Direction == EGPD_Output) Outputs.Add(MakeShared<FJsonValueObject>(NiagaraPinToJson(Pin)));
			}
			ModObj->SetArrayField(TEXT("inputs"), Inputs);
			ModObj->SetNumberField(TEXT("inputCount"), Inputs.Num());
			ModObj->SetArrayField(TEXT("switchPins"), SwitchPins);
			ModObj->SetArrayField(TEXT("outputs"), Outputs);
			ModulesArr.Add(MakeShared<FJsonValueObject>(ModObj));
		}
	}

	TSharedPtr<FJsonObject> Res = MCPSuccess();
	Res->SetStringField(TEXT("systemPath"), SystemPath);
	Res->SetStringField(TEXT("emitter"), Emitter ? Emitter->GetName() : TEXT(""));
	Res->SetArrayField(TEXT("modules"), ModulesArr);
	Res->SetNumberField(TEXT("moduleCount"), ModulesArr.Num());
	return MCPResult(Res);
#endif
}

/**
 * set_niagara_module_input's value as the text its parsers read: a scalar as
 * written, [x,y,z] and {x,y,z[,w]} / {r,g,b[,a]} as comma-separated components
 * ({r,g,b} gains an opaque alpha). A shape an input cannot parse is refused here
 * rather than stringified, since an unparsable value used to fall through to a
 * raw pin-default write that reported success.
 */
static TSharedPtr<FJsonValue> NiagaraModuleInputValueText(const TSharedPtr<FJsonObject>& Params, FString& OutText)
{
	const TSharedPtr<FJsonValue> Raw = TryGetParam(Params, TEXT("value"));
	if (!Raw.IsValid() || Raw->Type == EJson::None || Raw->Type == EJson::Null)
	{
		return MCPError(TEXT("Missing required parameter 'value'"));
	}

	auto NumberText = [](double D)
	{
		FString Text = FString::Printf(TEXT("%.15g"), D);
		if (FCString::Atod(*Text) != D) Text = FString::Printf(TEXT("%.17g"), D);
		return Text;
	};
	// One scalar component. False for a non-scalar; a non-finite number is refused.
	auto Scalar = [&NumberText](const TSharedPtr<FJsonValue>& V, FString& Out, TSharedPtr<FJsonValue>& OutError) -> bool
	{
		switch (V.IsValid() ? V->Type : EJson::None)
		{
		case EJson::Number:
		{
			const double D = V->AsNumber();
			if (!FMath::IsFinite(D))
			{
				OutError = MCPError(TEXT("value must be a finite number"));
				return false;
			}
			Out = NumberText(D);
			return true;
		}
		case EJson::Boolean:
			Out = V->AsBool() ? TEXT("true") : TEXT("false");
			return true;
		case EJson::String:
			Out = V->AsString();
			return true;
		default:
			return false;
		}
	};

	TSharedPtr<FJsonValue> Error;
	if (Raw->Type == EJson::Array)
	{
		const TArray<TSharedPtr<FJsonValue>>& Items = Raw->AsArray();
		if (Items.Num() == 0)
		{
			return MCPError(TEXT("value must not be an empty array"));
		}
		TArray<FString> Parts;
		for (const TSharedPtr<FJsonValue>& Item : Items)
		{
			FString Part;
			if (!Scalar(Item, Part, Error))
			{
				return Error.IsValid() ? Error : MCPError(TEXT("array values must contain only numbers, booleans or strings"));
			}
			Parts.Add(Part);
		}
		OutText = FString::Join(Parts, TEXT(","));
		return nullptr;
	}

	if (Raw->Type == EJson::Object)
	{
		const TSharedPtr<FJsonObject> Obj = Raw->AsObject();
		static const TCHAR* const Orders[2][4] = { { TEXT("x"), TEXT("y"), TEXT("z"), TEXT("w") }, { TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a") } };
		for (int32 OrderIndex = 0; OrderIndex < 2; ++OrderIndex)
		{
			TArray<FString> Numeric;
			for (const TCHAR* Key : Orders[OrderIndex])
			{
				const TSharedPtr<FJsonValue> Field = Obj.IsValid() ? Obj->TryGetField(Key) : nullptr;
				if (Field.IsValid() && Field->Type == EJson::Number) Numeric.Add(Key);
			}
			if (Numeric.Num() < 2 || !Obj.IsValid() || Numeric.Num() != Obj->Values.Num()) continue;
			// The present keys must be a prefix of the canonical order: {x,y,w}
			// would otherwise write w into z.
			for (int32 i = 0; i < Numeric.Num(); ++i)
			{
				if (Numeric[i] != Orders[OrderIndex][i])
				{
					return MCPError(FString::Printf(
						TEXT("object value has a gap (%s); components must be contiguous from %s"),
						*FString::Join(Numeric, TEXT(",")), Orders[OrderIndex][0]));
				}
			}
			TArray<FString> Parts;
			for (const FString& Key : Numeric)
			{
				FString Part;
				if (!Scalar(Obj->TryGetField(Key), Part, Error)) return Error;
				Parts.Add(Part);
			}
			// Colour and Vec4 inputs need four components; {r,g,b} is the shape callers type.
			if (OrderIndex == 1 && Parts.Num() == 3) Parts.Add(TEXT("1"));
			OutText = FString::Join(Parts, TEXT(","));
			return nullptr;
		}
		return MCPError(TEXT("object values are only accepted as {x,y,z[,w]} or {r,g,b[,a]}; pass other types as a string the input's type can parse"));
	}

	if (!Scalar(Raw, OutText, Error))
	{
		return Error.IsValid() ? Error : MCPError(TEXT("value must be a scalar, an array of scalars, {x,y,z[,w]} or {r,g,b[,a]}"));
	}
	if (OutText.IsEmpty())
	{
		return MCPError(TEXT("Missing required parameter 'value'"));
	}
	return nullptr;
}

TSharedPtr<FJsonValue> FNiagaraHandlers::SetModuleInput(const TSharedPtr<FJsonObject>& Params)
{
	FString SystemPath;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;
	FString ModuleName;
	if (auto Err = RequireString(Params, TEXT("moduleName"), ModuleName)) return Err;
	FString InputName;
	if (auto Err = RequireString(Params, TEXT("inputName"), InputName)) return Err;
	FString EmitterName = OptionalString(Params, TEXT("emitterName"), TEXT(""));
	int32 EmitterIndex = OptionalInt(Params, TEXT("emitterIndex"), 0);
	FString StackContext = OptionalString(Params, TEXT("stackContext"), TEXT("all"));
	FString Value;
	if (auto Err = NiagaraModuleInputValueText(Params, Value)) return Err;

#if !UE_MCP_HAS_5_5_API
	(void)EmitterIndex;
	// FNiagaraStackGraphUtilities::GetStackFunctionInputs and
	// FNiagaraStackFunctionInputBinder are declared but not exported in 5.4, and no reflected API stands in for them.
	return MCPUnsupportedEngineError(TEXT("Niagara module input editing"), TEXT("5.5"),
		TEXT("The NiagaraEditor stack API it reads and writes through is not exported in 5.4. On 5.4, set module inputs in the Niagara editor."));
#else

	REQUIRE_ASSET(UNiagaraSystem, System, SystemPath);

	UNiagaraEmitter* Emitter = nullptr;
	FGuid Version;
	FString ResolveError;
	FVersionedNiagaraEmitterData* Data = MCPNiagara::ResolveEmitter(System, EmitterName, EmitterIndex, Emitter, Version, ResolveError);
	if (!Data) return MCPError(ResolveError);

	TArray<MCPNiagara::FStackSlot> Scripts;
	FString ContextError;
	if (!MCPNiagara::CollectStackContexts(Data, StackContext, Scripts, ContextError)) return MCPError(ContextError);

	int32 SetCount = 0;
	FString PrevValue;
	bool bPrevValuesDiffered = false;
	FString WritePath;
	FString MatchedContext;
	TArray<FString> SeenModules;
	for (const MCPNiagara::FStackSlot& Slot : Scripts)
	{
		UNiagaraGraph* Graph = MCPNiagara::GraphOfScript(Slot.Script);
		if (!Graph) continue;
		for (UEdGraphNode* N : Graph->Nodes)
		{
			UNiagaraNodeFunctionCall* FC = Cast<UNiagaraNodeFunctionCall>(N);
			if (!FC) continue;
			SeenModules.AddUnique(FC->GetFunctionName());
			if (!FC->GetFunctionName().Equals(ModuleName, ESearchCase::IgnoreCase)) continue;

			// Primary path: the real settable module inputs (SpawnRate, Lifetime,
			// sprite size, colour, ...) come from the module SCRIPT, not the
			// function-call node's pins, and their values live in the override /
			// rapid-iteration map. Enumerate the module's inputs, match by name,
			// then set the value through the stack input binder. Falls through to
			// the pin-default path only when this can't bind.
			{
				FCompileConstantResolver Resolver(FVersionedNiagaraEmitter(Emitter, Version), Slot.Usage);
				TArray<FNiagaraVariable> InputVars;
				FNiagaraStackGraphUtilities::GetStackFunctionInputs(
					*FC, InputVars, Resolver,
					FNiagaraStackGraphUtilities::ENiagaraGetStackFunctionInputPinsOptions::ModuleInputsOnly, false);

				auto LeafOf = [](const FString& N)
				{
					FString Head, Leaf;
					return N.Split(TEXT("."), &Head, &Leaf, ESearchCase::IgnoreCase, ESearchDir::FromEnd) ? Leaf : N;
				};
				const FNiagaraVariable* Found = InputVars.FindByPredicate([&](const FNiagaraVariable& V)
				{
					const FString N = V.GetName().ToString();
					return N.Equals(InputName, ESearchCase::IgnoreCase) || LeafOf(N).Equals(InputName, ESearchCase::IgnoreCase);
				});

				if (Found)
				{
					const FString Leaf = LeafOf(Found->GetName().ToString());
					FNiagaraStackFunctionInputBinder Binder;
					TArray<UNiagaraScript*> Dependents;
					for (const MCPNiagara::FStackSlot& Dep : Scripts)
					{
						if (Dep.Script) Dependents.Add(Dep.Script);
					}
					FText BindErr;
					if (Binder.TryBind(Slot.Script, Dependents, Resolver, Emitter->GetUniqueEmitterName(), FC,
							FName(*Leaf), TOptional<FNiagaraTypeDefinition>(Found->GetType()), true, BindErr))
					{
						TArray<uint8> Bytes;
						FString VErr;
						if (!FillNiagaraValueBytes(Found->GetType(), Value, Bytes, VErr))
						{
							// The input WAS found; only the value failed to parse.
							// Falling through to the pin-default loop below wrote
							// the unparsed string straight into the pin and still
							// reported success, and reaching the end reported
							// "input not found", which sends the caller after the
							// wrong problem entirely.
							//
							// With stackContext=all an earlier context may already
							// have been written, so returning a bare error here
							// would report failure for a call that did mutate.
							// Say so instead of implying nothing happened.
							return MCPError(FString::Printf(
								TEXT("Cannot use value '%s' for input '%s' (type %s): %s%s"),
								*Value, *InputName, *Found->GetType().GetName(), *VErr,
								SetCount > 0
									? TEXT(" NOTE: this input was already written in an earlier stack context before the failure - the asset is modified and unsaved; re-set it explicitly or discard the change.")
									: TEXT("")));
						}
						{
							FC->Modify();
							Graph->Modify();
							Binder.SetData(Bytes.GetData(), Bytes.Num());
							if (SetCount == 0)
							{
								// The binder's value reader is not exported from
								// NiagaraEditor, so the prior override value cannot be
								// captured here; say so rather than reporting a
								// placeholder that looks like a real value (#769).
								PrevValue = TEXT("(unread: override map)");
								WritePath = TEXT("overrideMap");
							}
							MatchedContext = Slot.Context;
							++SetCount;
							FC->MarkNodeRequiresSynchronization(TEXT("MCP_SetModuleInput"), true);
							Graph->NotifyGraphChanged();
							continue;
						}
					}
				}
			}

			for (UEdGraphPin* Pin : FC->Pins)
			{
				if (!Pin || Pin->Direction != EGPD_Input) continue;
				if (Pin->PinName.ToString().Equals(InputName, ESearchCase::IgnoreCase))
				{
					if (SetCount == 0)
					{
						PrevValue = Pin->DefaultValue;
						WritePath = TEXT("pinDefault");
					}
					// With stackContext "all" the same module can appear in
					// several stacks and their pin defaults need not agree. One
					// rollback value would write the first over all of them.
					else if (WritePath == TEXT("pinDefault") && Pin->DefaultValue != PrevValue)
					{
						bPrevValuesDiffered = true;
					}
					FC->Modify();
					Graph->Modify();
					Pin->Modify();
					Pin->DefaultValue = Value;
					MatchedContext = Slot.Context;
					++SetCount;
				}
			}
			if (SetCount > 0) FC->MarkNodeRequiresSynchronization(TEXT("MCP_SetModuleInput"), true);
		}
		if (SetCount > 0) Graph->NotifyGraphChanged();
	}

	if (SetCount == 0)
	{
		return MCPError(FString::Printf(TEXT("Module '%s' or input '%s' not found. Modules seen: [%s]"),
			*ModuleName, *InputName, *FString::Join(SeenModules, TEXT(", "))));
	}

	Emitter->PostEditChange();
	System->RequestCompile(false);
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(System, SaveError);

	TSharedPtr<FJsonObject> Res = MCPSuccess();
	MCPNoteSaveOutcome(Res, SystemPath, bSaved, SaveError);
	// Whether anything actually moved is only answerable on the pin-default
	// path: there PrevValue was read off the very pin this call then wrote. On
	// the override-map path PrevValue is a placeholder and says nothing, so that
	// path keeps reporting an update rather than claiming a comparison it
	// cannot make.
	const bool bPinDefaultPath = WritePath == TEXT("pinDefault");
	if (bPinDefaultPath && PrevValue == Value) Res->SetBoolField(TEXT("unchanged"), true);
	else MCPSetUpdated(Res);
	Res->SetStringField(TEXT("moduleName"), ModuleName);
	Res->SetStringField(TEXT("inputName"), InputName);
	Res->SetStringField(TEXT("value"), Value);
	Res->SetStringField(TEXT("previousValue"), PrevValue);
	Res->SetStringField(TEXT("stackContext"), MatchedContext);
	Res->SetNumberField(TEXT("pinsUpdated"), SetCount);
	Res->SetStringField(TEXT("writePath"), WritePath);
	// #769: this note used to claim override-map inputs would not observe the
	// change, which stopped being true once the binder path landed and led a
	// caller to conclude a write that HAD applied had silently failed.
	Res->SetStringField(TEXT("note"), WritePath == TEXT("overrideMap")
		? TEXT("Written through the stack override map - the same path the Niagara stack editor uses, so the value applies. Reopen the system in the Niagara editor to confirm.")
		: TEXT("Written as a pin default on the function-call node (this input is not override-map bound). Reopen the system in the Niagara editor to confirm."));

	// Rollback: only meaningful when we captured a REAL previous value. On the
	// override-map path previousValue is a placeholder, and emitting a rollback
	// for it would write the literal text "(unread: override map)" into a
	// numeric or colour input.
	if (!bPinDefaultPath)
	{
		Res->SetBoolField(TEXT("rollbackPossible"), false);
		Res->SetStringField(TEXT("rollbackNote"),
			TEXT("This input was written through the stack override map, where the previous value is not read back before the write - previousValue is a placeholder, not a value. Replaying set_niagara_module_input with it would push that placeholder text into the input, so no inverse is offered. Read the input first with niagara(list_dynamic_inputs) if the old value has to be restored."));
		return MCPResult(Res);
	}
	if (PrevValue.IsEmpty())
	{
		// An unset pin default is the empty string, and set_niagara_module_input
		// takes its value through a required-string check that rejects one, so a
		// rollback carrying it would fail with "Missing required parameter
		// 'value'" instead of restoring anything.
		Res->SetBoolField(TEXT("rollbackPossible"), false);
		Res->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("Input '%s' had no pin default before this call (the empty string). set_niagara_module_input rejects an empty value, so no inverse is offered rather than one that would fail on replay. Clear the pin in the Niagara editor if the change has to be undone."),
			*InputName));
		return MCPResult(Res);
	}
	TSharedPtr<FJsonObject> RbPayload = MakeShared<FJsonObject>();
	RbPayload->SetStringField(TEXT("systemPath"), SystemPath);
	RbPayload->SetStringField(TEXT("moduleName"), ModuleName);
	RbPayload->SetStringField(TEXT("inputName"), InputName);
	RbPayload->SetStringField(TEXT("value"), PrevValue);
	RbPayload->SetStringField(TEXT("emitterName"), EmitterName);
	RbPayload->SetNumberField(TEXT("emitterIndex"), EmitterIndex);
	// The CALLER's stackContext, not MatchedContext. MatchedContext is the last
	// stack a pin was found in, so replaying with it would restore one stack out
	// of however many this call wrote. The caller's own string already resolved
	// to exactly this pin set, so the replay covers the same ground.
	RbPayload->SetStringField(TEXT("stackContext"), StackContext);
	MCPSetRollback(Res, TEXT("set_niagara_module_input"), RbPayload);
	Res->SetBoolField(TEXT("rollbackLossy"), bPrevValuesDiffered);
	if (bPrevValuesDiffered)
	{
		Res->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("This call wrote '%s' on %d pins across more than one stack, and those pins did NOT all hold the same value before it. The rollback carries one value ('%s', the first pin's) and writes it to all of them, so the pins that differed come back wrong. Undo it per stack instead: call set_niagara_module_input once with each stackContext, using the value list_module_inputs reports for that stack."),
			*InputName, SetCount, *PrevValue));
	}
	return MCPResult(Res);
#endif
}

namespace
{
	// Normalise a module-script reference to a full object path. Accepts a bare
	// package path ("/Niagara/Modules/Emitter/SpawnRate") and appends the
	// ".AssetName" object suffix Niagara scripts require to load.
	FString NormaliseModulePath(const FString& In)
	{
		if (In.Contains(TEXT("."))) return In;
		FString Left, AssetName;
		if (In.Split(TEXT("/"), &Left, &AssetName, ESearchCase::IgnoreCase, ESearchDir::FromEnd) && !AssetName.IsEmpty())
		{
			return In + TEXT(".") + AssetName;
		}
		return In;
	}
}

TSharedPtr<FJsonValue> FNiagaraHandlers::AddModule(const TSharedPtr<FJsonObject>& Params)
{
	FString SystemPath;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;
	FString ModuleScriptRef;
	if (auto Err = RequireString(Params, TEXT("moduleScript"), ModuleScriptRef)) return Err;
	FString StackContext;
	if (auto Err = RequireString(Params, TEXT("stackContext"), StackContext)) return Err;
	FString EmitterName = OptionalString(Params, TEXT("emitterName"), TEXT(""));
	int32 EmitterIndex = OptionalInt(Params, TEXT("emitterIndex"), 0);
	// -1 (default) appends to the end of the stack; >=0 inserts at that index.
	int32 TargetIndex = OptionalInt(Params, TEXT("targetIndex"), -1);

	REQUIRE_ASSET(UNiagaraSystem, System, SystemPath);

	UNiagaraEmitter* Emitter = nullptr;
	FGuid Version;
	FString ResolveError;
	FVersionedNiagaraEmitterData* Data = MCPNiagara::ResolveEmitter(System, EmitterName, EmitterIndex, Emitter, Version, ResolveError);
	if (!Data) return MCPError(ResolveError);

	MCPNiagara::FStackSlot Slot;
	if (!MCPNiagara::ResolveStackContext(Data, StackContext, Slot) || !Slot.Script)
	{
		return MCPError(FString::Printf(TEXT("Invalid stackContext '%s'. Use ParticleSpawn|ParticleUpdate|EmitterSpawn|EmitterUpdate."), *StackContext));
	}

	UNiagaraGraph* Graph = MCPNiagara::GraphOfScript(Slot.Script);
	if (!Graph) return MCPError(TEXT("Emitter script has no source graph"));

	// FindEquivalentOutputNode is the NIAGARAEDITOR_API-exported variant
	// (plain FindOutputNode is not exported and won't link).
	UNiagaraNodeOutput* OutputNode = Graph->FindEquivalentOutputNode(Slot.Usage);
	if (!OutputNode) return MCPError(FString::Printf(TEXT("No output node for usage in context '%s'"), *StackContext));

	const FString ModulePath = NormaliseModulePath(ModuleScriptRef);
	UNiagaraScript* ModuleScript = LoadAssetByPath<UNiagaraScript>(ModulePath);
	if (!ModuleScript)
	{
		return MCPError(FString::Printf(TEXT("Module script not found: %s (try a /Niagara/Modules/... path)"), *ModulePath));
	}

	Graph->Modify();
	UNiagaraNodeFunctionCall* NewModule =
		FNiagaraStackGraphUtilities::AddScriptModuleToStack(ModuleScript, *OutputNode, TargetIndex);
	if (!NewModule)
	{
		return MCPError(FString::Printf(TEXT("Failed to add module '%s' to %s stack"), *ModulePath, *StackContext));
	}

	Graph->NotifyGraphChanged();
	if (Emitter) Emitter->PostEditChange();
	System->PostEditChange();
	// Force a compile so the emitter is immediately usable (e.g. a verify step
	// that spawns it and reads particle count).
	System->RequestCompile(false);
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(System, SaveError);

	TSharedPtr<FJsonObject> Res = MCPSuccess();
	MCPSetCreated(Res);
	MCPNoteSaveOutcome(Res, SystemPath, bSaved, SaveError);
	Res->SetStringField(TEXT("systemPath"), SystemPath);
	Res->SetStringField(TEXT("emitter"), Emitter ? Emitter->GetName() : TEXT(""));
	Res->SetStringField(TEXT("stackContext"), StackContext);
	Res->SetStringField(TEXT("moduleScript"), ModulePath);
	Res->SetStringField(TEXT("moduleName"), NewModule->GetFunctionName());
	Res->SetNumberField(TEXT("targetIndex"), TargetIndex);
	Res->SetStringField(TEXT("note"), TEXT("Module node added and wired into the parameter map. Set its inputs with set_niagara_module_input."));

	// Rollback: take the module back out. remove_niagara_module unwires the node
	// group and closes the parameter-map chain over the gap, which is exactly
	// what AddScriptModuleToStack opened. It matches on the function name, which
	// is the name reported above. The emitter and stack are addressed with the
	// caller's own keys, which already resolved once through the same resolver.
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("systemPath"), SystemPath);
	Payload->SetStringField(TEXT("stackContext"), StackContext);
	Payload->SetStringField(TEXT("moduleName"), NewModule->GetFunctionName());
	Payload->SetStringField(TEXT("emitterName"), EmitterName);
	Payload->SetNumberField(TEXT("emitterIndex"), EmitterIndex);
	MCPSetRollback(Res, TEXT("remove_niagara_module"), Payload);
	Res->SetBoolField(TEXT("rollbackLossy"), false);
	return MCPResult(Res);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::RemoveEmitterFromSystem(const TSharedPtr<FJsonObject>& Params)
{
	FString SystemPath;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;
	FString EmitterName = OptionalString(Params, TEXT("emitterName"), TEXT(""));
	int32 EmitterIndex = OptionalInt(Params, TEXT("emitterIndex"), -1);

	REQUIRE_ASSET(UNiagaraSystem, System, SystemPath);

	FString ResolveError;
	const int32 TargetIdx = MCPNiagara::ResolveEmitterHandleIndex(System, EmitterName, EmitterIndex, ResolveError);
	if (TargetIdx == INDEX_NONE) return MCPError(ResolveError);
	const TArray<FNiagaraEmitterHandle>& Handles = System->GetEmitterHandles();

	const FString RemovedName = Handles[TargetIdx].GetName().ToString();
	const FGuid RemovedId = Handles[TargetIdx].GetId();

	// A handle owns a system-local COPY of the emitter, so its own path points
	// inside this system's package and re-adding it is not possible. The source
	// asset it was created from is the emitter's parent, and only when the
	// handle was made by inheriting one - a standalone copy has none.
	// GetParent lives on FVersionedNiagaraEmitterData, not on UNiagaraEmitter,
	// so the version has to be resolved first - the same GetEmitterData() hop
	// set_emitter_property makes.
	const FVersionedNiagaraEmitter RemovedInstance = Handles[TargetIdx].GetInstance();
	const FVersionedNiagaraEmitterData* RemovedData = RemovedInstance.GetEmitterData();
	UNiagaraEmitter* SourceEmitter = RemovedData ? RemovedData->GetParent().Emitter : nullptr;
	const bool bSourceIsSeparateAsset =
		SourceEmitter != nullptr && SourceEmitter->GetOutermost() != System->GetOutermost();

	System->Modify();
	System->RemoveEmitterHandlesById({ RemovedId });
	System->RequestCompile(false);
	System->PostEditChange();
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(System, SaveError);

	TSharedPtr<FJsonObject> Res = MCPSuccess();
	MCPSetUpdated(Res);
	MCPNoteSaveOutcome(Res, SystemPath, bSaved, SaveError);
	Res->SetStringField(TEXT("systemPath"), SystemPath);
	Res->SetStringField(TEXT("removedEmitter"), RemovedName);
	Res->SetNumberField(TEXT("remainingEmitters"), System->GetEmitterHandles().Num());

	if (bSourceIsSeparateAsset)
	{
		Res->SetStringField(TEXT("removedEmitterSourcePath"), SourceEmitter->GetPathName());

		// Rollback: add the source emitter back. What comes back is a fresh copy
		// of that asset, not the handle that was removed.
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("systemPath"), SystemPath);
		Payload->SetStringField(TEXT("emitterPath"), SourceEmitter->GetPathName());
		MCPSetRollback(Res, TEXT("add_emitter_to_system"), Payload);
		Res->SetBoolField(TEXT("rollbackLossy"), true);
		Res->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("The rollback re-adds '%s' as a new copy of the source asset. Every edit the removed handle carried is gone: module inputs, renderer settings, static switches and its enabled state were held on the system's own copy and were not snapshotted. The new handle also gets its own name, so '%s' is not guaranteed to come back and anything addressing that name has to be re-pointed."),
			*SourceEmitter->GetPathName(), *RemovedName));
	}
	else
	{
		Res->SetBoolField(TEXT("rollbackPossible"), false);
		Res->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("The removed handle owned a copy of the emitter stored inside this system's own package, with no separate source asset to re-add: it has no parent emitter, or its parent lives in the same package. add_emitter_to_system needs a standalone emitter asset, so there is no call that puts '%s' back."),
			*RemovedName));
	}
	return MCPResult(Res);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::ValidateSystem(const TSharedPtr<FJsonObject>& Params)
{
	FString SystemPath;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;

	REQUIRE_ASSET(UNiagaraSystem, System, SystemPath);

	TArray<TSharedPtr<FJsonValue>> EArr;
	int32 ValidEmitters = 0;
	const TArray<FNiagaraEmitterHandle>& Handles = System->GetEmitterHandles();
	for (const FNiagaraEmitterHandle& H : Handles)
	{
		const bool Enabled = H.GetIsEnabled();
		FVersionedNiagaraEmitter VE = H.GetInstance();
		FVersionedNiagaraEmitterData* Data = VE.GetEmitterData();

		int32 RendererCount = 0;
		if (Data)
		{
			for (UNiagaraRendererProperties* R : Data->GetRenderers())
			{
				if (R && R->GetIsEnabled()) ++RendererCount;
			}
		}

		// A spawn module (SpawnRate / SpawnBurst / SpawnPerUnit) in EmitterUpdate
		// is what makes an emitter emit anything at all.
		bool HasSpawn = false;
		if (Data)
		{
			TArray<MCPNiagara::FStackSlot> Scripts;
			FString ContextError;
			MCPNiagara::CollectStackContexts(Data, TEXT("EmitterUpdate"), Scripts, ContextError);
			for (const MCPNiagara::FStackSlot& S : Scripts)
			{
				UNiagaraGraph* G = MCPNiagara::GraphOfScript(S.Script);
				if (!G) continue;
				for (UEdGraphNode* Nn : G->Nodes)
				{
					UNiagaraNodeFunctionCall* FC = Cast<UNiagaraNodeFunctionCall>(Nn);
					if (FC && FC->GetFunctionName().Contains(TEXT("Spawn"))) { HasSpawn = true; break; }
				}
				if (HasSpawn) break;
			}
		}

		const bool EValid = Enabled && HasSpawn && RendererCount > 0;
		if (EValid) ++ValidEmitters;

		TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("name"), H.GetName().ToString());
		O->SetBoolField(TEXT("enabled"), Enabled);
		O->SetBoolField(TEXT("hasSpawnModule"), HasSpawn);
		O->SetNumberField(TEXT("enabledRenderers"), RendererCount);
		O->SetBoolField(TEXT("valid"), EValid);
		EArr.Add(MakeShared<FJsonValueObject>(O));
	}

	const bool Valid = ValidEmitters > 0;
	TSharedPtr<FJsonObject> Res = MCPSuccess();
	Res->SetStringField(TEXT("systemPath"), SystemPath);
	Res->SetBoolField(TEXT("valid"), Valid);
	Res->SetNumberField(TEXT("emitterCount"), Handles.Num());
	Res->SetNumberField(TEXT("validEmitters"), ValidEmitters);
	Res->SetArrayField(TEXT("emitters"), EArr);
	if (!Valid)
	{
		Res->SetStringField(TEXT("reason"), TEXT("No enabled emitter has both a spawn module and an enabled renderer - this system will emit nothing."));
	}
	return MCPResult(Res);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::ListStaticSwitches(const TSharedPtr<FJsonObject>& Params)
{
	FString SystemPath;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;
	FString ModuleFilter = OptionalString(Params, TEXT("moduleName"), TEXT(""));
	FString EmitterName = OptionalString(Params, TEXT("emitterName"), TEXT(""));
	int32 EmitterIndex = OptionalInt(Params, TEXT("emitterIndex"), 0);
	FString StackContext = OptionalString(Params, TEXT("stackContext"), TEXT("all"));

	REQUIRE_ASSET(UNiagaraSystem, System, SystemPath);

	UNiagaraEmitter* Emitter = nullptr;
	FGuid Version;
	FString ResolveError;
	FVersionedNiagaraEmitterData* Data = MCPNiagara::ResolveEmitter(System, EmitterName, EmitterIndex, Emitter, Version, ResolveError);
	if (!Data) return MCPError(ResolveError);

	TArray<MCPNiagara::FStackSlot> Scripts;
	FString ContextError;
	if (!MCPNiagara::CollectStackContexts(Data, StackContext, Scripts, ContextError)) return MCPError(ContextError);

	TArray<TSharedPtr<FJsonValue>> ModulesArr;
	for (const MCPNiagara::FStackSlot& Slot : Scripts)
	{
		UNiagaraGraph* Graph = MCPNiagara::GraphOfScript(Slot.Script);
		if (!Graph) continue;
		for (UEdGraphNode* N : Graph->Nodes)
		{
			UNiagaraNodeFunctionCall* FC = Cast<UNiagaraNodeFunctionCall>(N);
			if (!FC) continue;
			const FString ModName = FC->GetFunctionName();
			if (!ModuleFilter.IsEmpty() && !ModName.Equals(ModuleFilter, ESearchCase::IgnoreCase)) continue;

			TArray<TSharedPtr<FJsonValue>> Switches;
			UNiagaraGraph* FuncGraph = FC->GetCalledGraph();
			if (FuncGraph)
			{
				const TArray<FNiagaraVariable> SwitchVars = FuncGraph->FindStaticSwitchInputs(false);
				for (const FNiagaraVariable& Var : SwitchVars)
				{
					const FName VarName = Var.GetName();
					UEdGraphPin* SwitchPin = nullptr;
					for (UEdGraphPin* Pin : FC->Pins)
					{
						if (Pin && Pin->Direction == EGPD_Input && Pin->PinName == VarName) { SwitchPin = Pin; break; }
					}
					TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
					O->SetStringField(TEXT("name"), VarName.ToString());
					O->SetStringField(TEXT("type"), Var.GetType().GetName());
					O->SetStringField(TEXT("defaultValue"), SwitchPin ? SwitchPin->DefaultValue : FString());
					O->SetBoolField(TEXT("boundToPin"), SwitchPin != nullptr);
					Switches.Add(MakeShared<FJsonValueObject>(O));
				}
			}
			if (Switches.Num() == 0) continue;
			TSharedPtr<FJsonObject> ModObj = MakeShared<FJsonObject>();
			ModObj->SetStringField(TEXT("stackContext"), Slot.Context);
			ModObj->SetStringField(TEXT("moduleName"), ModName);
			ModObj->SetArrayField(TEXT("staticSwitches"), Switches);
			ModulesArr.Add(MakeShared<FJsonValueObject>(ModObj));
		}
	}

	TSharedPtr<FJsonObject> Res = MCPSuccess();
	Res->SetStringField(TEXT("systemPath"), SystemPath);
	Res->SetStringField(TEXT("emitter"), Emitter ? Emitter->GetName() : TEXT(""));
	Res->SetArrayField(TEXT("modules"), ModulesArr);
	Res->SetNumberField(TEXT("moduleCount"), ModulesArr.Num());
	return MCPResult(Res);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::SetStaticSwitch(const TSharedPtr<FJsonObject>& Params)
{
	FString SystemPath;
	if (auto Err = RequireString(Params, TEXT("systemPath"), SystemPath)) return Err;
	FString ModuleName;
	if (auto Err = RequireString(Params, TEXT("moduleName"), ModuleName)) return Err;
	FString SwitchName;
	if (auto Err = RequireString(Params, TEXT("switchName"), SwitchName)) return Err;
	FString EmitterName = OptionalString(Params, TEXT("emitterName"), TEXT(""));
	int32 EmitterIndex = OptionalInt(Params, TEXT("emitterIndex"), 0);
	FString StackContext = OptionalString(Params, TEXT("stackContext"), TEXT("all"));
	// Last, so the optional reads above happen even when it is missing (#1057).
	FString Value;
	if (auto Err = RequireString(Params, TEXT("value"), Value)) return Err;

	REQUIRE_ASSET(UNiagaraSystem, System, SystemPath);

	UNiagaraEmitter* Emitter = nullptr;
	FGuid Version;
	FString ResolveError;
	FVersionedNiagaraEmitterData* Data = MCPNiagara::ResolveEmitter(System, EmitterName, EmitterIndex, Emitter, Version, ResolveError);
	if (!Data) return MCPError(ResolveError);

	TArray<MCPNiagara::FStackSlot> Scripts;
	FString ContextError;
	if (!MCPNiagara::CollectStackContexts(Data, StackContext, Scripts, ContextError)) return MCPError(ContextError);

	int32 SetCount = 0;
	FString PrevValue;
	bool bPrevValuesDiffered = false;
	FString MatchedContext;
	for (const MCPNiagara::FStackSlot& Slot : Scripts)
	{
		UNiagaraGraph* Graph = MCPNiagara::GraphOfScript(Slot.Script);
		if (!Graph) continue;
		for (UEdGraphNode* N : Graph->Nodes)
		{
			UNiagaraNodeFunctionCall* FC = Cast<UNiagaraNodeFunctionCall>(N);
			if (!FC) continue;
			if (!FC->GetFunctionName().Equals(ModuleName, ESearchCase::IgnoreCase)) continue;
			// Find the static switch pin by name (FindStaticSwitchInputPin isn't exported, so walk pins).
			UEdGraphPin* SwitchPin = nullptr;
			const FName Needle(*SwitchName);
			for (UEdGraphPin* Pin : FC->Pins)
			{
				if (Pin && Pin->Direction == EGPD_Input && Pin->PinName == Needle) { SwitchPin = Pin; break; }
			}
			if (!SwitchPin) continue;
			// PrevValue is the FIRST matching pin's default. When stackContext
			// is "all" the same module can appear in several stacks, and their
			// defaults need not agree - a single rollback value would then write
			// the first one over all of them, so note the disagreement.
			if (SetCount == 0) PrevValue = SwitchPin->DefaultValue;
			else if (SwitchPin->DefaultValue != PrevValue) bPrevValuesDiffered = true;
			FC->Modify();
			Graph->Modify();
			SwitchPin->Modify();
			SwitchPin->DefaultValue = Value;
			FC->MarkNodeRequiresSynchronization(TEXT("MCP_SetStaticSwitch"), true);
			MatchedContext = Slot.Context;
			++SetCount;
		}
		if (SetCount > 0) Graph->NotifyGraphChanged();
	}

	if (SetCount == 0)
	{
		return MCPError(FString::Printf(TEXT("Static switch '%s' on module '%s' not found"), *SwitchName, *ModuleName));
	}

	Emitter->PostEditChange();
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(System, SaveError);

	TSharedPtr<FJsonObject> Res = MCPSuccess();
	// PrevValue was read off the first matching switch pin immediately before it
	// was written, so comparing the two is the honest answer to "did anything
	// change" rather than reporting an update for a value that was already set.
	if (PrevValue == Value) Res->SetBoolField(TEXT("unchanged"), true);
	else MCPSetUpdated(Res);
	MCPNoteSaveOutcome(Res, SystemPath, bSaved, SaveError);
	Res->SetStringField(TEXT("moduleName"), ModuleName);
	Res->SetStringField(TEXT("switchName"), SwitchName);
	Res->SetStringField(TEXT("value"), Value);
	Res->SetStringField(TEXT("previousValue"), PrevValue);
	Res->SetStringField(TEXT("stackContext"), MatchedContext);
	Res->SetNumberField(TEXT("pinsUpdated"), SetCount);

	if (PrevValue.IsEmpty())
	{
		// An unset switch pin default is the empty string, and
		// set_niagara_static_switch takes its value through a required-string
		// check that rejects one, so a rollback carrying it would fail with
		// "Missing required parameter 'value'" instead of restoring anything.
		Res->SetBoolField(TEXT("rollbackPossible"), false);
		Res->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("Static switch '%s' had no pin default before this call (the empty string). set_niagara_static_switch rejects an empty value, so no inverse is offered rather than one that would fail on replay. niagara(list_static_switches) reports the switch's current defaultValue."),
			*SwitchName));
		return MCPResult(Res);
	}

	TSharedPtr<FJsonObject> RbPayload = MakeShared<FJsonObject>();
	RbPayload->SetStringField(TEXT("systemPath"), SystemPath);
	RbPayload->SetStringField(TEXT("moduleName"), ModuleName);
	RbPayload->SetStringField(TEXT("switchName"), SwitchName);
	RbPayload->SetStringField(TEXT("value"), PrevValue);
	RbPayload->SetStringField(TEXT("emitterName"), EmitterName);
	RbPayload->SetNumberField(TEXT("emitterIndex"), EmitterIndex);
	// The CALLER's stackContext, not MatchedContext. MatchedContext is the last
	// stack a pin was found in, so replaying with it would restore one stack out
	// of however many this call wrote. The caller's own string already resolved
	// to exactly this pin set, so the replay covers the same ground.
	RbPayload->SetStringField(TEXT("stackContext"), StackContext);
	MCPSetRollback(Res, TEXT("set_niagara_static_switch"), RbPayload);
	Res->SetBoolField(TEXT("rollbackLossy"), bPrevValuesDiffered);
	if (bPrevValuesDiffered)
	{
		Res->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("This call wrote '%s' on %d pins across more than one stack, and those pins did NOT all hold the same value before it. The rollback carries one value ('%s', the first pin's) and writes it to all of them, so the pins that differed come back wrong. Undo it per stack instead: call set_niagara_static_switch once with each stackContext, using the value list_static_switches reports for that stack."),
			*SwitchName, SetCount, *PrevValue));
	}
	return MCPResult(Res);
}

TSharedPtr<FJsonValue> FNiagaraHandlers::CreateModuleFromHlsl(const TSharedPtr<FJsonObject>& Params)
{
	FString Name;
	if (auto Err = RequireString(Params, TEXT("name"), Name)) return Err;
	FString Hlsl;
	if (auto Err = RequireString(Params, TEXT("hlsl"), Hlsl)) return Err;
	FString PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game/VFX/Modules"));

	// Use the stock module factory to create a baseline module with Param-map get/set scaffolding,
	// then add a CustomHLSL node that carries the user's HLSL body.
	UFactory* Factory = CreateNiagaraEditorFactoryByClassPath(TEXT("/Script/NiagaraEditor.NiagaraModuleScriptFactory"));
	if (!Factory) return MCPError(TEXT("Failed to create Niagara module factory. Ensure Niagara editor module is available."));
	auto Created = MCPCreateAssetIdempotent<UNiagaraScript>(Name, PackagePath, OptionalString(Params, TEXT("onConflict"), TEXT("skip")), TEXT("NiagaraScript"), Factory);
	if (Created.EarlyReturn) return Created.EarlyReturn;
	UNiagaraScript* Script = Created.Asset;

	UNiagaraScriptSource* Source = Cast<UNiagaraScriptSource>(Script->GetLatestSource());
	UNiagaraGraph* Graph = Source ? Source->NodeGraph : nullptr;
	if (!Graph) return MCPError(TEXT("New module has no graph"));

	// Inject a CustomHLSL node next to the existing Output node.
	FGraphNodeCreator<UNiagaraNodeCustomHlsl> Creator(*Graph);
	UNiagaraNodeCustomHlsl* Custom = Creator.CreateNode();
	Creator.Finalize();
	// SetCustomHlsl / RebuildSignatureFromPins aren't exported from NiagaraEditor.
	// Write the CustomHlsl UPROPERTY directly; Niagara's PostEditChange + ReconstructNode
	// re-parses the HLSL body and regenerates pins.
	if (FProperty* HlslProp = Custom->GetClass()->FindPropertyByName(TEXT("CustomHlsl")))
	{
		if (FStrProperty* SP = CastField<FStrProperty>(HlslProp))
		{
			Custom->Modify();
			SP->SetPropertyValue(SP->ContainerPtrToValuePtr<void>(Custom), Hlsl);
		}
	}
	Custom->ReconstructNode();
	Custom->PostEditChange();

	// Touch inputs/outputs array for informational echo (the CustomHLSL node manages its own pins via HLSL parsing)
	const TArray<TSharedPtr<FJsonValue>>* InputsArr = nullptr;
	TryGetArrayParam(Params, TEXT("inputs"), InputsArr);
	const TArray<TSharedPtr<FJsonValue>>* OutputsArr = nullptr;
	TryGetArrayParam(Params, TEXT("outputs"), OutputsArr);

	Graph->NotifyGraphChanged();
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Script, SaveError);

	TSharedPtr<FJsonObject> Res = MCPSuccess();
	MCPSetCreated(Res);
	MCPNoteSaveOutcome(Res, Script->GetPathName(), bSaved, SaveError);
	Res->SetStringField(TEXT("path"), Script->GetPathName());
	Res->SetStringField(TEXT("name"), Name);
	Res->SetNumberField(TEXT("hlslLength"), Hlsl.Len());
	Res->SetNumberField(TEXT("requestedInputs"), InputsArr ? InputsArr->Num() : 0);
	Res->SetNumberField(TEXT("requestedOutputs"), OutputsArr ? OutputsArr->Num() : 0);
	Res->SetStringField(TEXT("note"), TEXT("Module scaffold created with embedded CustomHLSL node. Pins are auto-derived from the HLSL body - open the asset to confirm signatures."));
	MCPSetDeleteAssetRollback(Res, Script->GetPathName());
	return MCPResult(Res);
}

// ===========================================================================
// #185 - Create an empty scratch-pad-style Niagara module (NiagaraScript asset)
// ===========================================================================
TSharedPtr<FJsonValue> FNiagaraHandlers::CreateScratchModule(const TSharedPtr<FJsonObject>& Params)
{
	FString Name;
	if (auto Err = RequireString(Params, TEXT("name"), Name)) return Err;
	FString PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game/VFX"));

	// Use the stock Niagara module factory to create a baseline module script
	UFactory* Factory = CreateNiagaraEditorFactoryByClassPath(TEXT("/Script/NiagaraEditor.NiagaraModuleScriptFactory"));
	if (!Factory) return MCPError(TEXT("Failed to create Niagara module factory. Ensure Niagara editor module is available."));
	auto Created = MCPCreateAssetIdempotent<UNiagaraScript>(Name, PackagePath, OptionalString(Params, TEXT("onConflict"), TEXT("skip")), TEXT("NiagaraScript"), Factory);
	if (Created.EarlyReturn) return Created.EarlyReturn;
	UNiagaraScript* Script = Created.Asset;

	UNiagaraScriptSource* Source = Cast<UNiagaraScriptSource>(Script->GetLatestSource());
	UNiagaraGraph* Graph = Source ? Source->NodeGraph : nullptr;

	// Optionally add input/output pins on a CustomHLSL node stub so the module has declared parameters
	const TArray<TSharedPtr<FJsonValue>>* InputsArr = nullptr;
	TryGetArrayParam(Params, TEXT("inputs"), InputsArr);
	const TArray<TSharedPtr<FJsonValue>>* OutputsArr = nullptr;
	TryGetArrayParam(Params, TEXT("outputs"), OutputsArr);

	int32 InputCount = InputsArr ? InputsArr->Num() : 0;
	int32 OutputCount = OutputsArr ? OutputsArr->Num() : 0;

	// If inputs/outputs were requested, inject a CustomHLSL node with a trivial pass-through body
	// that declares the requested parameters so they appear in the module's stack overview.
	if (Graph && (InputCount > 0 || OutputCount > 0))
	{
		// Build a simple HLSL body that declares inputs and maps them to outputs
		FString HlslBody;
		if (InputsArr)
		{
			for (const TSharedPtr<FJsonValue>& V : *InputsArr)
			{
				const TSharedPtr<FJsonObject>* Obj = nullptr;
				if (!V->TryGetObject(Obj)) continue;
				FString PinName, PinType;
				(*Obj)->TryGetStringField(TEXT("name"), PinName);
				(*Obj)->TryGetStringField(TEXT("type"), PinType);
				if (PinType.IsEmpty()) PinType = TEXT("float");
				// Declare as HLSL input: e.g. "float MyInput;"
				HlslBody += FString::Printf(TEXT("%s %s;\n"), *PinType, *PinName);
			}
		}
		if (OutputsArr)
		{
			for (const TSharedPtr<FJsonValue>& V : *OutputsArr)
			{
				const TSharedPtr<FJsonObject>* Obj = nullptr;
				if (!V->TryGetObject(Obj)) continue;
				FString PinName, PinType;
				(*Obj)->TryGetStringField(TEXT("name"), PinName);
				(*Obj)->TryGetStringField(TEXT("type"), PinType);
				if (PinType.IsEmpty()) PinType = TEXT("float");
				HlslBody += FString::Printf(TEXT("out %s %s;\n"), *PinType, *PinName);
			}
		}
		if (HlslBody.IsEmpty())
		{
			HlslBody = TEXT("// Empty scratch module\n");
		}

		FGraphNodeCreator<UNiagaraNodeCustomHlsl> Creator(*Graph);
		UNiagaraNodeCustomHlsl* Custom = Creator.CreateNode();
		Creator.Finalize();

		if (FProperty* HlslProp = Custom->GetClass()->FindPropertyByName(TEXT("CustomHlsl")))
		{
			if (FStrProperty* SP = CastField<FStrProperty>(HlslProp))
			{
				Custom->Modify();
				SP->SetPropertyValue(SP->ContainerPtrToValuePtr<void>(Custom), HlslBody);
			}
		}
		Custom->ReconstructNode();
		Custom->PostEditChange();
		Graph->NotifyGraphChanged();
	}

	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Script, SaveError);

	TSharedPtr<FJsonObject> Res = MCPSuccess();
	MCPSetCreated(Res);
	MCPNoteSaveOutcome(Res, Script->GetPathName(), bSaved, SaveError);
	Res->SetStringField(TEXT("path"), Script->GetPathName());
	Res->SetStringField(TEXT("name"), Name);
	Res->SetNumberField(TEXT("requestedInputs"), InputCount);
	Res->SetNumberField(TEXT("requestedOutputs"), OutputCount);
	Res->SetStringField(TEXT("note"), TEXT("Empty scratch module created. Open in Niagara editor to add logic, or use set_niagara_module_input to configure."));
	MCPSetDeleteAssetRollback(Res, Script->GetPathName());
	return MCPResult(Res);
}
