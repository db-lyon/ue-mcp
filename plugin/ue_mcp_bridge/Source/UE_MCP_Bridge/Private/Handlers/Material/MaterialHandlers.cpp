#include "MaterialHandlers.h"
#include "HandlerEngineVersion.h"
#include "UE_MCP_BridgeModule.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "HandlerPagination.h"
#include "HandlerAssetCreate.h"
#include "HandlerMaterialCompile.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "MaterialDomain.h"
#include "MaterialShared.h"
#include "UObject/UObjectIterator.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialFunctionInterface.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Materials/MaterialExpressionCollectionParameter.h"
#include "Components/PrimitiveComponent.h"
#include "Materials/MaterialExpressionFunctionInput.h"
#include "Materials/MaterialExpressionFunctionOutput.h"
#include "StaticParameterSet.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant2Vector.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionConstant4Vector.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionParameter.h"
#include "Materials/MaterialExpressionTextureSampleParameter.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionPower.h"
#include "Materials/MaterialExpressionClamp.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionFresnel.h"
#include "Factories/MaterialInstanceConstantFactoryNew.h"
#include "Factories/MaterialFactoryNew.h"
#include "MaterialEditingLibrary.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "EditorScriptingUtilities/Public/EditorAssetLibrary.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/Package.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"
#include "Editor.h"
#include "Engine/TextureRenderTarget2D.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"

void FMaterialHandlers::RegisterHandlers(FMCPHandlerRegistry& Registry)
{
	// Reports parameters its handlers never read (#1057).
	FMCPHandlerRegistry::FCategoryScope CategoryScope(Registry, TEXT("material"));

	// #1057: a handler registered with a spec declares its parameters here and
	// nowhere else; the TS surface is generated from a recording of these.
	// Contract-exempt: the create actions whose values would create an asset
	// before anything failed, duplicate_material (it makes the destination
	// folder first) and the transaction pair.
	using EType = EMCPParamType;
	Registry.RegisterHandler(TEXT("insert_expression_between"), &InsertExpressionBetween, {
		MCPParam::Required(TEXT("materialPath"), EType::String, TEXT("Material asset path")),
		MCPParam::Optional(TEXT("targetExpression"), EType::String, TEXT("Target expression name; pass this or property")),
		MCPParam::Optional(TEXT("property"), EType::String, TEXT("Target material property, including MaterialAttributes")),
		MCPParam::Optional(TEXT("targetInput"), EType::String, TEXT("Target input name or index; default first input")),
		MCPParam::Required(TEXT("expressionType"), EType::String, TEXT("New material expression class or short name")),
		MCPParam::Optional(TEXT("inputForUpstream"), EType::String, TEXT("New node input for the previous source; default first input")),
		MCPParam::Optional(TEXT("properties"), EType::Object, TEXT("Editable reflected properties on the new expression")),
	}, MCPSpec::ExactlyOne({ { TEXT("targetExpression") }, { TEXT("property") } }));
	Registry.RegisterHandler(TEXT("restore_expression_insertion"), &RestoreExpressionInsertion, {
		MCPParam::Required(TEXT("materialPath"), EType::String, TEXT("Material asset path")),
		MCPParam::Required(TEXT("expressionName"), EType::String, TEXT("Inserted node name from the rollback record")),
		MCPParam::Required(TEXT("insertion"), EType::Object, TEXT("Original insertion parameters from the rollback record")),
		MCPParam::Required(TEXT("previousSource"), EType::Object, TEXT("Original source and channel masks from the rollback record")),
	});
	Registry.RegisterHandler(TEXT("read_material_summary"), &ReadMaterialSummary, {
		MCPParam::Required(TEXT("materialPath"), EType::String, TEXT("Material asset path")),
		MCPParam::Optional(TEXT("classes"), EType::Array, TEXT("Expression classes to include, full or short names")).Items(EType::String),
		MCPParam::Optional(TEXT("parameterNames"), EType::Array, TEXT("Parameter names to include; intersects classes when both are supplied")).Items(EType::String),
		MCPParam::Optional(TEXT("propertyChain"), EType::Object, TEXT("One property or named expression input and upstream depth limit")).WithFields({
			MCPParam::OptionalField(TEXT("property"), EType::String, TEXT("Root material property")),
			MCPParam::OptionalField(TEXT("targetExpression"), EType::String, TEXT("Root expression instead of property")),
			MCPParam::OptionalField(TEXT("targetInput"), EType::String, TEXT("Root expression input name or index")),
			MCPParam::OptionalField(TEXT("depthLimit"), EType::Integer, TEXT("Maximum upstream depth from 0 to 64; default 8")),
		}),
	});
	auto SpecAssetPath = [](const TCHAR* Description)
	{
		return MCPParam::Required(TEXT("assetPath"), EType::String, Description).Alias(TEXT("path"));
	};
	// Actions whose TS surface also took materialPath for the asset.
	auto SpecAnyAssetPath = [](const TCHAR* Description)
	{
		return MCPParam::Required(TEXT("assetPath"), EType::String, Description).Alias(TEXT("path")).Alias(TEXT("materialPath"));
	};
	auto SpecGraphAssetPath = []()
	{
		return MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("Material asset path")).Alias(TEXT("materialPath"));
	};
	auto SpecMaterialPath = []()
	{
		return MCPParam::Required(TEXT("materialPath"), EType::String, TEXT("Material asset path")).Alias(TEXT("path")).Alias(TEXT("assetPath"));
	};
	auto SpecFunctionPath = []()
	{
		return MCPParam::Required(TEXT("functionPath"), EType::String, TEXT("MaterialFunction asset path (#463)")).Alias(TEXT("materialFunctionPath"));
	};
	auto SpecRvtPath = []()
	{
		return MCPParam::Required(TEXT("rvtPath"), EType::String, TEXT("RuntimeVirtualTexture asset path")).Alias(TEXT("assetPath"));
	};
	auto SpecCursor = []()
	{
		return MCPParam::Optional(TEXT("cursor"), EType::String, TEXT("Resume a paged read: pass back the 'nextCursor' from the previous page, unmodified"));
	};
	auto SpecLimit = []()
	{
		return MCPParam::Optional(TEXT("limit"), EType::Integer, TEXT("Rows to return on this page"));
	};
	auto SpecParameterName = []()
	{
		return MCPParam::Required(TEXT("parameterName"), EType::String, TEXT("Material parameter name"));
	};
	auto SpecRecompile = []()
	{
		return MCPParam::Optional(TEXT("recompile"), EType::Boolean, TEXT("Recompile the material after the graph edit (default true)"));
	};
	auto SpecPositionX = []()
	{
		return MCPParam::Optional(TEXT("positionX"), EType::Number, TEXT("Graph editor X position for a new node"));
	};
	auto SpecPositionY = []()
	{
		return MCPParam::Optional(TEXT("positionY"), EType::Number, TEXT("Graph editor Y position for a new node"));
	};
	auto SpecExpressionName = []()
	{
		return MCPParam::Optional(TEXT("expressionName"), EType::String, TEXT("Node name; an existing node of that name is reused"));
	};
	// #1403: the whole graph spec is declared here, so the schema documents it.
	auto SpecGraphNodes = []()
	{
		return MCPParam::Required(TEXT("nodes"), EType::Array, TEXT("Nodes to create. Every node is created or none is")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("name"), EType::String, TEXT("Your name for the node; connections refer to it, and it becomes the node description")),
			MCPParam::RequiredField(TEXT("class"), EType::String, TEXT("Expression class: Multiply, LinearInterpolate, ScalarParameter, TextureSampleParameter2D, MaterialExpressionSine and so on")),
			MCPParam::OptionalField(TEXT("posX"), EType::Number, TEXT("Graph X position")),
			MCPParam::OptionalField(TEXT("posY"), EType::Number, TEXT("Graph Y position")),
			MCPParam::OptionalField(TEXT("parameterName"), EType::String, TEXT("Parameter name on a parameter node")),
			MCPParam::OptionalField(TEXT("group"), EType::String, TEXT("Parameter group")),
			MCPParam::OptionalField(TEXT("sortPriority"), EType::Number, TEXT("Sort priority within the group")),
			MCPParam::OptionalField(TEXT("defaultValue"), EType::Any, TEXT("ScalarParameter number, or VectorParameter colour {r,g,b,a} or [r,g,b,a]")),
			MCPParam::OptionalField(TEXT("value"), EType::Any, TEXT("Constant number, Constant2Vector {x,y}, Constant3Vector/Constant4Vector colour")),
			MCPParam::OptionalField(TEXT("channels"), EType::Object, TEXT("ComponentMask channels {r,g,b,a} as booleans")),
			MCPParam::OptionalField(TEXT("texturePath"), EType::String, TEXT("Texture on a TextureSample, TextureSampleParameter2D or TextureObject node")),
			MCPParam::OptionalField(TEXT("properties"), EType::Object, TEXT("Any other UPROPERTY on the node by name, e.g. {SamplerType: 'Masks', ConstA: 1}")),
			// #1948: a Custom node whole in one call, applied before the connections.
			MCPParam::OptionalField(TEXT("code"), EType::String, TEXT("Custom node HLSL body")),
			MCPParam::OptionalField(TEXT("inputs"), EType::Array, TEXT("Custom node input names, which connections can name as toInput")),
			MCPParam::OptionalField(TEXT("outputType"), EType::String, TEXT("Custom node return type: float1 | float2 | float3 | float4 | materialAttributes")),
			MCPParam::OptionalField(TEXT("description"), EType::String, TEXT("Custom node title")),
			MCPParam::OptionalField(TEXT("additionalOutputs"), EType::Array, TEXT("Custom node extra outputs: names, or {name, type}; connections can name them as fromOutput")),
			MCPParam::OptionalField(TEXT("additionalDefines"), EType::Array, TEXT("Custom node defines: {name, value} or 'NAME=VALUE'")),
			MCPParam::OptionalField(TEXT("includeFilePaths"), EType::Array, TEXT("Custom node include files, as virtual shader paths")),
		});
	};
	auto SpecGraphConnections = []()
	{
		return MCPParam::Optional(TEXT("connections"), EType::Array, TEXT("Node-to-node wires")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("from"), EType::String, TEXT("Source node: a name from nodes, or an expression already in the material")),
			MCPParam::OptionalField(TEXT("fromOutput"), EType::Any, TEXT("Source output by name (RGB, R, G) or index (default 0)")),
			MCPParam::RequiredField(TEXT("to"), EType::String, TEXT("Target node, named the same way")),
			MCPParam::OptionalField(TEXT("toInput"), EType::Any, TEXT("Target input by name (A, B, Alpha, UVs) or index (default 0). A single-input node such as Sine or ComponentMask takes Input or 0")),
		});
	};
	auto SpecPropertyConnections = []()
	{
		return MCPParam::Optional(TEXT("propertyConnections"), EType::Array, TEXT("Wires into the material's outputs")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("property"), EType::String, TEXT("BaseColor, Metallic, Specular, Roughness, Normal, EmissiveColor, Opacity, OpacityMask, AmbientOcclusion and the rest")),
			MCPParam::RequiredField(TEXT("from"), EType::String, TEXT("Source node, named as in connections")),
			MCPParam::OptionalField(TEXT("output"), EType::Any, TEXT("Source output by name or index (default 0)")),
			MCPParam::OptionalField(TEXT("outputIndex"), EType::Integer, TEXT("Source output index, instead of output")),
		});
	};
	auto SpecRemoveExpressions = []()
	{
		return MCPParam::Optional(TEXT("removeExpressions"), EType::Array, TEXT("Existing expressions to delete once the new nodes are wired, named as delete_expression takes them (description, class, parameter name, index or engine name). Resolved before anything changes; a connection may not use one (#1461)")).Items(EType::String);
	};
	auto SpecSourceExpression = []()
	{
		return MCPParam::Required(TEXT("sourceExpression"), EType::String, TEXT("Expression the wire leaves (name, or index inside a MaterialFunction)"));
	};
	auto SpecSourceOutput = []()
	{
		return MCPParam::Optional(TEXT("sourceOutput"), EType::String, TEXT("Output of the source expression, by name or index (default: its first output)"));
	};
	auto SpecTargetExpression = []()
	{
		return MCPParam::Required(TEXT("targetExpression"), EType::String, TEXT("Expression the wire enters (name, or index inside a MaterialFunction)"));
	};
	auto SpecTargetInput = []()
	{
		return MCPParam::Optional(TEXT("targetInput"), EType::String, TEXT("Input of the target expression, by name or index (default: its first input)"));
	};
	auto SpecProperty = [](const TCHAR* Description)
	{
		return MCPParam::Required(TEXT("property"), EType::String, Description);
	};
	auto SpecName = [](const TCHAR* Description)
	{
		return MCPParam::Required(TEXT("name"), EType::String, Description);
	};
	auto SpecPackagePath = [](const TCHAR* Description)
	{
		return MCPParam::Optional(TEXT("packagePath"), EType::String, Description);
	};
	auto SpecOnConflict = []()
	{
		return MCPSharedParam::OnConflict();
	};
	// A material graph or a MaterialFunction graph (#1138): one or the other.
	const FMCPParamSpec SpecGraphMaterialPath = MCPParam::Optional(TEXT("materialPath"), EType::String, TEXT("Material asset path")).Alias(TEXT("path")).Alias(TEXT("assetPath"));
	const FMCPParamSpec SpecGraphFunctionPath = MCPParam::Optional(TEXT("functionPath"), EType::String, TEXT("MaterialFunction asset path, instead of materialPath (#1138)")).Alias(TEXT("materialFunctionPath"));
	const FMCPSpecRules GraphChoice = MCPSpec::ExactlyOne({ { TEXT("materialPath") }, { TEXT("functionPath") } });
	const FMCPParamSpec SpecExpressionIndex = MCPParam::Required(TEXT("expressionIndex"), EType::Number, TEXT("Node position in the graph's expression list, as list_expressions reports it"));
	// #952: a colour arrives as value or color, shaped {r,g,b,a}, [r,g,b,a] or UE struct text.
	const FMCPParamSpec SpecColorValue = MCPParam::Optional(TEXT("color"), EType::Color, TEXT("A colour or vector value, instead of value")).Alias(TEXT("colour"));
	// A placed component's material (#1114, #1131): the asset, or the actor holding it.
	const FMCPParamSpec SpecActorLabel = MCPSharedParam::ActorLabel().Describe(TEXT("Label of the actor whose component material to read; a label naming several actors is refused"));
	const FMCPParamSpec SpecActorPath = MCPSharedParam::ActorPath().Describe(TEXT("Full object path of that actor; the unambiguous selector"));
	const FMCPParamSpec SpecComponentName = MCPParam::Optional(TEXT("componentName"), EType::String, TEXT("Primitive component whose material slot to read (default: the first with material slots)"));
	const FMCPParamSpec SpecSlotIndex = MCPParam::Optional(TEXT("slotIndex"), EType::Integer, TEXT("Material slot index on the component (default 0)"));
	const FMCPParamSpec SpecSlotName = MCPParam::Optional(TEXT("slotName"), EType::String, TEXT("Material slot name, instead of slotIndex"));
	const FMCPParamSpec SpecPieInstance = MCPSharedParam::PieInstance();
	auto SpecWorld = [](const TCHAR* Description)
	{
		return MCPSharedParam::World().Describe(Description);
	};
	const FMCPSpecRules ActorChoice = MCPSpec::ExactlyOne({ { TEXT("actorLabel") }, { TEXT("actorPath") } });
	const FMCPSpecRules AssetOrActorChoice = MCPSpec::ExactlyOne({ { TEXT("assetPath") }, { TEXT("actorLabel") }, { TEXT("actorPath") } });
	const FMCPSpecRules InstanceReadChoice = MCPSpec::ExactlyOne({ { TEXT("assetPath") }, { TEXT("assetPaths") }, { TEXT("actorLabel") }, { TEXT("actorPath") } });
	// #1131 Material Designer selectors.
	const FMCPParamSpec SpecDesignerAssetPath = MCPParam::Optional(TEXT("assetPath"), EType::String, TEXT("A DynamicMaterialInstance, a DynamicMaterialModel, or an object path inside one"));
	const FMCPParamSpec SpecDesignerSlot = MCPParam::Optional(TEXT("designerSlot"), EType::Number, TEXT("Material Designer slot: index, or the material property it serves (BaseColor, or its short name Base)")).Or(EType::String);
	const FMCPParamSpec SpecLayerIndex = MCPParam::Optional(TEXT("layerIndex"), EType::Integer, TEXT("Material Designer layer index within the slot"));
	const FMCPParamSpec SpecLayerName = MCPParam::Optional(TEXT("layerName"), EType::String, TEXT("Material Designer layer name"));

	Registry.RegisterHandler(TEXT("list_expression_types"), &ListExpressionTypes, {
		SpecCursor(),
		SpecLimit(),
	});
	Registry.RegisterHandler(TEXT("create_material"), &CreateMaterial, {
		SpecName(TEXT("Material asset name")),
		SpecPackagePath(TEXT("Folder for the new material (default /Game/Materials)")),
		SpecOnConflict(),
	}, MCPSpec::ContractExempt(TEXT("Creates and saves a material under the contract values; nothing it reads fails first")));
	Registry.RegisterHandler(TEXT("read_material"), &ReadMaterial, {
		SpecAnyAssetPath(TEXT("Material or MaterialInstance asset path")),
	});
	Registry.RegisterHandler(TEXT("set_material_shading_model"), &SetMaterialShadingModel, {
		SpecAssetPath(TEXT("Material asset path")),
		MCPParam::Required(TEXT("shadingModel"), EType::String, TEXT("Shading model, e.g. DefaultLit, Unlit, Subsurface, ClearCoat")),
	});
	Registry.RegisterHandler(TEXT("set_material_blend_mode"), &SetMaterialBlendMode, {
		SpecAssetPath(TEXT("Material asset path")),
		MCPParam::Required(TEXT("blendMode"), EType::String, TEXT("Blend mode: Opaque, Masked, Translucent, Additive, Modulate, AlphaComposite, AlphaHoldout")),
	});
	Registry.RegisterHandler(TEXT("set_material_domain"), &SetMaterialDomain, {
		SpecAssetPath(TEXT("Material asset path")),
		MCPParam::Optional(TEXT("materialDomain"), EType::String, TEXT("Material domain: Surface, DeferredDecal, LightFunction, Volume, PostProcess, UI, RuntimeVirtualTexture. Required unless a post-process setting is given")).Alias(TEXT("domain")),
		MCPParam::Optional(TEXT("blendableLocation"), EType::String, TEXT("Post-process: where the material applies, e.g. SceneColorBeforeDOF, SceneColorAfterTonemapping (BL_ prefix optional)")),
		MCPParam::Optional(TEXT("blendablePriority"), EType::Integer, TEXT("Post-process: order among materials at the same location")),
		MCPParam::Optional(TEXT("isBlendable"), EType::Boolean, TEXT("Post-process: blend with other post-process volumes")),
		MCPParam::Optional(TEXT("blendableOutputAlpha"), EType::Boolean, TEXT("Post-process: output alpha")),
		MCPParam::Optional(TEXT("enableStencilTest"), EType::Boolean, TEXT("Post-process: run only where the custom stencil passes")),
		MCPParam::Optional(TEXT("stencilCompare"), EType::String, TEXT("Post-process stencil compare, e.g. Equal, Less, GreaterEqual (MSC_ prefix optional)")),
		MCPParam::Optional(TEXT("stencilRefValue"), EType::Integer, TEXT("Post-process stencil reference value, 0-255")),
	});
	Registry.RegisterHandler(TEXT("set_material_base_color"), &SetMaterialBaseColor, {
		SpecAssetPath(TEXT("Material asset path")),
		MCPParam::Required(TEXT("color"), EType::Color, TEXT("Base colour {r, g, b, a?}; a channel left out is 1")),
	});
	Registry.RegisterHandler(TEXT("add_material_expression"), &AddMaterialExpression, {
		SpecMaterialPath(),
		MCPParam::Required(TEXT("expressionType"), EType::String, TEXT("Expression type: Constant, TextureSample, Multiply, Lerp, ScalarParameter, etc.")),
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("Node description")).Alias(TEXT("expressionName")),
		MCPParam::Optional(TEXT("parameterName"), EType::String, TEXT("Parameter name, on a parameter node")),
		MCPParam::Optional(TEXT("group"), EType::String, TEXT("Parameter Group, on a parameter node (#318)")),
		MCPParam::Optional(TEXT("sortPriority"), EType::Number, TEXT("SortPriority within the parameter Group")),
		MCPParam::Optional(TEXT("defaultValue"), EType::Number, TEXT("ScalarParameter default (a number) or VectorParameter default ({r,g,b,a})")).Or(EType::Object),
		MCPParam::Optional(TEXT("value"), EType::Any, TEXT("A number for Constant, {r,g,b} for Constant3Vector, {x,y} for Constant2Vector")),
		MCPParam::Optional(TEXT("channels"), EType::Object, TEXT("ComponentMask channels {r,g,b,a} as bools")),
		MCPParam::Optional(TEXT("properties"), EType::Object, TEXT("Any other UPROPERTY on the node by name, e.g. {ConstB: 12.92} on Divide, {ConstY: 0.04} on Step, {ConstExponent: 2.4} on Power. A bad name or value adds nothing")),
		SpecPositionX(),
		SpecPositionY(),
	});
	Registry.RegisterHandler(TEXT("list_material_expressions"), &ListMaterialExpressions, {
		SpecMaterialPath(),
		MCPParam::Optional(TEXT("includeInputs"), EType::Boolean, TEXT("Include each node's input pin wiring (default false)")),
		SpecCursor(),
		SpecLimit(),
	});
	Registry.RegisterHandler(TEXT("read_material_graph"), &ReadMaterialGraph, {
		SpecMaterialPath(),
		MCPParam::Optional(TEXT("expressionIndex"), EType::Number, TEXT("Read just this node (a nodeId) and the source expressions its inputs link to, unpaged")),
		SpecCursor(),
		SpecLimit(),
	});
	Registry.RegisterHandler(TEXT("list_material_parameters"), &ListMaterialParameters, {
		SpecAnyAssetPath(TEXT("Material or MaterialInstance asset path")),
	});
	Registry.RegisterHandler(TEXT("recompile_material"), &RecompileMaterial, {
		SpecMaterialPath(),
		MCPParam::Optional(TEXT("recompileChildren"), EType::Boolean, TEXT("Cascade to every MaterialInstanceConstant whose parent chain reaches this material (#421)")),
	});
	// The contract values' parentPath fails to load before anything is created.
	Registry.RegisterHandler(TEXT("create_material_instance"), &CreateMaterialInstance, {
		MCPParam::Required(TEXT("parentPath"), EType::String, TEXT("Parent material or material instance")),
		SpecName(TEXT("Material instance asset name")),
		SpecPackagePath(TEXT("Folder for the new instance (default /Game/Materials)")),
		SpecOnConflict(),
	});
	// value wins over color, and a texture's value over texturePath.
	Registry.RegisterHandler(TEXT("set_material_parameter"), &SetMaterialParameter, {
		SpecAssetPath(TEXT("MaterialInstanceConstant asset path")),
		SpecParameterName(),
		MCPParam::Optional(TEXT("parameterType"), EType::String, TEXT("scalar | vector (alias color) | texture; detected from the instance when omitted")),
		MCPParam::Optional(TEXT("value"), EType::Any, TEXT("A number (scalar), a colour {r,g,b,a}, [r,g,b,a] or '(R=..,G=..,B=..,A=..)' (vector), or a texture asset path (texture)")),
		SpecColorValue,
		MCPParam::Optional(TEXT("texturePath"), EType::String, TEXT("Texture asset path, instead of value, for a texture parameter")),
		MCPParam::Optional(TEXT("association"), EType::String, TEXT("Material parameter association: Global (default), Layer, or Blend")),
	}, MCPSpec::AtLeastOne({ { TEXT("value") }, { TEXT("color") }, { TEXT("texturePath") } }));
	// #1114: an instance asset, or the material on a placed component,
	// including a transient MaterialInstanceDynamic in PIE.
	Registry.RegisterHandler(TEXT("read_material_instance"), &ReadMaterialInstance, {
		MCPParam::Optional(TEXT("assetPath"), EType::String, TEXT("MaterialInstance asset path")).Alias(TEXT("path")).Alias(TEXT("materialPath")),
		MCPParam::Optional(TEXT("assetPaths"), EType::Array, TEXT("Several MaterialInstance asset paths, read in one call into instances[] (#1183)")).Items(EType::String),
		MCPParam::Optional(TEXT("overridesOnly"), EType::Boolean, TEXT("Return the parent chain, overrides and static switches without the effective value of every parameter (default false)")),
		SpecActorLabel, SpecActorPath,
		SpecComponentName,
		SpecSlotIndex,
		SpecSlotName,
		SpecWorld(TEXT("World holding the actor: editor | pie | auto (default auto: PIE when running, else editor)")),
		SpecPieInstance,
	}, InstanceReadChoice);
	Registry.RegisterHandler(TEXT("read_material_parameter_collection"), &ReadMaterialParameterCollection, {
		SpecAssetPath(TEXT("MaterialParameterCollection asset path")),
		MCPSharedParam::World().Describe(TEXT("World whose live collection instance to read: editor, pie or auto. Omit for the stored defaults only")),
		MCPSharedParam::PieInstance(),
	});
	// #1950: by name, never by index, so each parameter keeps the Id its readers bind to.
	Registry.RegisterHandler(TEXT("set_collection_parameter"), &SetCollectionParameter, {
		SpecAssetPath(TEXT("MaterialParameterCollection asset path")),
		MCPParam::Required(TEXT("parameterName"), EType::String, TEXT("Parameter to add or edit; added when the collection has no parameter of that name")),
		MCPParam::Optional(TEXT("newName"), EType::String, TEXT("Rename the parameter; its id is kept, so CollectionParameter nodes stay bound")),
		MCPParam::Optional(TEXT("type"), EType::String, TEXT("scalar | vector, for a new parameter; inferred from defaultValue when omitted")),
		MCPParam::Optional(TEXT("defaultValue"), EType::Number, TEXT("A number (scalar) or a colour {r,g,b,a} (vector)")).Or(EType::Object),
		MCPParam::Optional(TEXT("id"), EType::String, TEXT("Re-add a removed parameter under its old id, as remove_collection_parameter's rollback does")),
	});
	Registry.RegisterHandler(TEXT("remove_collection_parameter"), &RemoveCollectionParameter, {
		SpecAssetPath(TEXT("MaterialParameterCollection asset path")),
		MCPParam::Required(TEXT("parameterName"), EType::String, TEXT("Scalar or vector parameter to remove")),
	});
	Registry.RegisterHandler(TEXT("set_material_instance_parent"), &SetMaterialInstanceParent, {
		SpecAnyAssetPath(TEXT("MaterialInstanceConstant asset path")),
		MCPParam::Required(TEXT("newParentPath"), EType::String, TEXT("New parent material or material instance path")).Alias(TEXT("parentPath")),
	});
	Registry.RegisterHandler(TEXT("batch_set_material_instances"), &BatchSetInstances, {
		MCPParam::Required(TEXT("instances"), EType::Array, TEXT("[{assetPath, parentPath?, parameters?:[{name, type (scalar|vector|texture), value}]}]. value: number (scalar), {r,g,b,a} (vector), or texture path (texture) (#594)")).Items(EType::Object),
	});
	Registry.RegisterHandler(TEXT("clear_material_instance_parameters"), &ClearMaterialInstanceParameters, {
		SpecAnyAssetPath(TEXT("MaterialInstanceConstant asset path")),
	});
	Registry.RegisterHandler(TEXT("list_material_static_switches"), &ListMaterialStaticSwitches, {
		SpecAnyAssetPath(TEXT("Material or MaterialInstance asset path")),
	});
	Registry.RegisterHandler(TEXT("set_material_static_switch"), &SetMaterialStaticSwitch, {
		SpecAnyAssetPath(TEXT("MaterialInstanceConstant asset path")),
		SpecParameterName(),
		MCPParam::Required(TEXT("value"), EType::Any, TEXT("Static switch value, a boolean")),
		MCPParam::Optional(TEXT("association"), EType::String, TEXT("Material parameter association: Global, Layer, or Blend")),
		MCPParam::Optional(TEXT("parameterIndex"), EType::Number, TEXT("Material layer/blend parameter index")),
	});
	// Called once per branch by the contract test; the graph load fails first.
	Registry.RegisterHandler(TEXT("set_expression_value"), &SetExpressionValue, {
		SpecGraphMaterialPath, SpecGraphFunctionPath,
		SpecExpressionIndex,
		MCPParam::Optional(TEXT("value"), EType::Any, TEXT("Constant or parameter default: a number, or a colour/vector {r,g,b,a}, {x,y,z,w}, [r,g,b,a] or '(R=..,G=..)'; with propertyName, the property's value")),
		SpecColorValue,
		MCPParam::Optional(TEXT("x"), EType::Number, TEXT("A vector component passed at the top level instead of inside value (#979)")),
		MCPParam::Optional(TEXT("y"), EType::Number, TEXT("A vector component passed at the top level instead of inside value (#979)")),
		MCPParam::Optional(TEXT("parameterName"), EType::String, TEXT("Rename a scalar or vector parameter node")),
		MCPParam::Optional(TEXT("texturePath"), EType::String, TEXT("Default texture of a TextureSample node")),
		MCPParam::Optional(TEXT("uTiling"), EType::Number, TEXT("U tiling multiplier of a TextureCoordinate node")),
		MCPParam::Optional(TEXT("vTiling"), EType::Number, TEXT("V tiling multiplier of a TextureCoordinate node")),
		MCPParam::Optional(TEXT("coordinateIndex"), EType::Integer, TEXT("UV channel a TextureCoordinate node reads")),
		MCPParam::Optional(TEXT("propertyName"), EType::String, TEXT("Any other UPROPERTY on the node, set from value by reflection, e.g. SamplerType (#663)")),
	}, GraphChoice);
	Registry.RegisterHandler(TEXT("set_custom_expression"), &SetCustomExpression, {
		SpecGraphMaterialPath, SpecGraphFunctionPath,
		MCPParam::Optional(TEXT("expressionIndex"), EType::Number, TEXT("Node position in the graph's expression list, as list_expressions reports it")),
		MCPParam::Optional(TEXT("nodeDescription"), EType::String, TEXT("Find the Custom node by its Description instead of expressionIndex; must match exactly one Custom node (#2150)")),
		MCPParam::Optional(TEXT("code"), EType::String, TEXT("HLSL code body (#617)")),
		MCPParam::Optional(TEXT("codeFile"), EType::String, TEXT("Read the HLSL code from this file instead of code: an absolute path or one relative to the project folder (#2150)")),
		MCPParam::Optional(TEXT("stripLeadingCommentLines"), EType::Boolean, TEXT("With codeFile, drop the file's leading // comment lines (default false)")),
		MCPParam::Optional(TEXT("headerLine"), EType::String, TEXT("With codeFile, a line written above the file's code, such as // Source: M_Sky.hlsl")),
		MCPParam::Optional(TEXT("inputs"), EType::Array, TEXT("Named input pins; rebuilds the node's inputs, and an input that keeps its name keeps its wire (#617, #1907)")).Items(EType::String),
		MCPParam::Optional(TEXT("preserveConnections"), EType::Boolean, TEXT("Carry each wire to the new input of the same name (default true); false disconnects every input")),
		MCPParam::Optional(TEXT("outputType"), EType::String, TEXT("float1 | float2 | float3 | float4 | materialAttributes (#617)")),
		MCPParam::Optional(TEXT("description"), EType::String, TEXT("Node description")),
		MCPParam::Optional(TEXT("additionalOutputs"), EType::Array, TEXT("Extra outputs: names, or {name, type}; replaces the list (#1948)")),
		MCPParam::Optional(TEXT("additionalDefines"), EType::Array, TEXT("Defines: {name, value} or 'NAME=VALUE'; replaces the list (#1948)")),
		MCPParam::Optional(TEXT("includeFilePaths"), EType::Array, TEXT("Include files as virtual shader paths; replaces the list (#1948)")).Items(EType::String),
	}, GraphChoice.ExactlyOne({ { TEXT("expressionIndex") }, { TEXT("nodeDescription") } }));

	// Expression graph operations
	Registry.RegisterHandler(TEXT("connect_texture_to_material"), &ConnectTextureToMaterial, {
		SpecMaterialPath(),
		MCPParam::Required(TEXT("texturePath"), EType::String, TEXT("Texture asset path")),
		MCPParam::Optional(TEXT("property"), EType::String, TEXT("Material property: BaseColor, Normal, Roughness, Metallic, EmissiveColor, etc. (default BaseColor)")).Alias(TEXT("materialProperty")),
	});
	Registry.RegisterHandler(TEXT("connect_material_expressions"), &ConnectMaterialExpressions, {
		SpecMaterialPath(),
		SpecSourceExpression(),
		SpecSourceOutput(),
		SpecTargetExpression(),
		SpecTargetInput(),
	});
	Registry.RegisterHandler(TEXT("connect_to_material_property"), &ConnectToMaterialProperty, {
		SpecMaterialPath(),
		MCPParam::Required(TEXT("expressionName"), EType::String, TEXT("Expression to wire")),
		MCPParam::Optional(TEXT("outputName"), EType::String, TEXT("Output of the expression, by name or index (default: its first output)")),
		SpecProperty(TEXT("Material property: BaseColor, Normal, Roughness, Metallic, EmissiveColor, etc.")),
	});
	Registry.RegisterHandler(TEXT("delete_material_expression"), &DeleteMaterialExpression, {
		SpecGraphMaterialPath, SpecGraphFunctionPath,
		MCPParam::Required(TEXT("expressionName"), EType::String, TEXT("A description, class, parameter name, FunctionInput/FunctionOutput name, index or engine name")),
	}, GraphChoice);
	Registry.RegisterHandler(TEXT("disconnect_material_property"), &DisconnectMaterialProperty, {
		MCPParam::Required(TEXT("materialPath"), EType::String, TEXT("Material asset path")).Alias(TEXT("assetPath")),
		SpecProperty(TEXT("Material property: BaseColor, Normal, Roughness, Metallic, EmissiveColor, etc.")),
	});

	// v0.7.9 - depth
	Registry.RegisterHandler(TEXT("duplicate_material"), &DuplicateMaterial, {
		MCPParam::Required(TEXT("sourcePath"), EType::String, TEXT("Material asset to copy")),
		MCPParam::Required(TEXT("destinationPath"), EType::String, TEXT("Package path of the copy, including its name; a missing folder is created")),
	}, MCPSpec::ContractExempt(TEXT("Makes the destination folder under the contract values before the copy can fail")));
	Registry.RegisterHandler(TEXT("validate_material"), &ValidateMaterial, {
		SpecGraphAssetPath(),
	});
	Registry.RegisterHandler(TEXT("get_material_shader_stats"), &GetMaterialShaderStats, {
		SpecGraphAssetPath(),
	});
	Registry.RegisterHandler(TEXT("export_material_graph"), &ExportMaterialGraph, {
		SpecGraphAssetPath(),
	});
	auto SpecMaterialSettings = []()
	{
		return MCPParam::Optional(TEXT("materialSettings"), EType::Object, TEXT("Material-level properties by name, as export_material_graph writes them: MaterialDomain, BlendMode, ShadingModel, TwoSided, BlendableLocation, bUsedWith* and the rest (#1951)"));
	};
	Registry.RegisterHandler(TEXT("import_material_graph"), &ImportMaterialGraph, {
		SpecGraphAssetPath(),
		SpecGraphNodes(),
		SpecGraphConnections(),
		SpecPropertyConnections(),
		SpecRemoveExpressions(),
		SpecMaterialSettings(),
		MCPParam::Optional(TEXT("replace"), EType::Boolean, TEXT("Replace every expression with the spec instead of adding to the graph, saving only when the result compiles; otherwise nothing changes and compileErrors lists why (#1951)")),
	});
	Registry.RegisterHandler(TEXT("build_material_graph"), &BuildMaterialGraph, {
		SpecGraphAssetPath(),
		SpecGraphNodes(),
		SpecGraphConnections(),
		SpecPropertyConnections(),
		SpecRemoveExpressions(),
		SpecMaterialSettings(),
	});
	Registry.RegisterHandler(TEXT("delete_orphan_expressions"), &DeleteOrphanExpressions, {
		SpecGraphAssetPath(),
		MCPSharedParam::DryRun().Describe(TEXT("List the orphans without deleting them (default false)")),
	});
	Registry.RegisterHandler(TEXT("render_material_preview"), &RenderMaterialPreview, {
		SpecGraphAssetPath(),
		MCPParam::Required(TEXT("outputPath"), EType::String, TEXT("Absolute file path for the PNG output")),
		MCPParam::Optional(TEXT("width"), EType::Number, TEXT("Image width in pixels (default 256)")),
		MCPParam::Optional(TEXT("height"), EType::Number, TEXT("Image height in pixels (default 256)")),
	});
	Registry.RegisterHandler(TEXT("begin_material_transaction"), &BeginMaterialTransaction, {
		MCPParam::Optional(TEXT("label"), EType::String, TEXT("Transaction label (default MCP Material Edit)")),
	}, MCPSpec::ContractExempt(TEXT("Opens an editor transaction; nothing it reads fails first")));
	Registry.RegisterHandler(TEXT("end_material_transaction"), &EndMaterialTransaction, TArray<FMCPParamSpec>(),
		MCPSpec::ContractExempt(TEXT("Commits whatever editor transaction is open")));

	// #946: texture-set build with automatic virtual/UDIM sampler selection.
	// #1229: parameters, a node graph and per-piece instances in the same call.
	// The contract values' empty textures, parameters and nodes are refused before anything is built.
	FMCPParamSpec BuildNodes = SpecGraphNodes();
	BuildNodes.bRequired = false;
	Registry.RegisterHandler(TEXT("build_material"), &BuildMaterial, {
		MCPParam::Optional(TEXT("materialPath"), EType::String, TEXT("Existing material to build into")).Alias(TEXT("assetPath")),
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("Name of a new material to create and build")),
		SpecPackagePath(TEXT("Folder for a new material (default /Game/Materials)")),
		MCPParam::Optional(TEXT("textures"), EType::Object, TEXT("{materialProperty: textureAssetPath}: baseColor, normal, roughness, metallic, specular, emissive, opacity, opacityMask, ambientOcclusion, plus packed orm (R=AO,G=Roughness,B=Metallic) and rma (#946). Each sample's description is its key, so connections can name it")),
		MCPParam::Optional(TEXT("textureParameters"), EType::Boolean, TEXT("true makes every sample a TextureSampleParameter2D named after its key; an object {key: parameterName} names them")).Or(EType::Object),
		MCPParam::Optional(TEXT("parameters"), EType::Array, TEXT("Parameter nodes to create, reused by name when present")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("name"), EType::String, TEXT("Parameter name; connections can name it too")),
			MCPParam::RequiredField(TEXT("type"), EType::String, TEXT("scalar | vector | texture")),
			MCPParam::OptionalField(TEXT("default"), EType::Any, TEXT("A number (scalar), a colour {r,g,b,a} or [r,g,b,a] (vector), or a texture asset path (texture)")),
			MCPParam::OptionalField(TEXT("group"), EType::String, TEXT("Parameter group")),
		}),
		BuildNodes,
		SpecGraphConnections(),
		SpecPropertyConnections(),
		// One category key has one type, and batch_set_instances already declares instances as plain objects.
		MCPParam::Optional(TEXT("instances"), EType::Array, TEXT("MaterialInstanceConstants to create under the built material, one per piece: [{name, packagePath?, parameters?: {parameterName: number | colour | texturePath}, assignToMesh?, slotName? or meshSlots?}]. An existing instance at that path is reparented and updated")).Items(EType::Object),
		MCPParam::Optional(TEXT("samplerTypes"), EType::Object, TEXT("Per-texture EMaterialSamplerType override, e.g. {normal: 'VirtualNormal'}; omit to let the texture decide (#946)")),
		MCPParam::Optional(TEXT("clearExisting"), EType::Boolean, TEXT("Delete every existing expression before building (#946)")),
		MCPParam::Optional(TEXT("assignToMesh"), EType::String, TEXT("StaticMesh or SkeletalMesh asset to put the finished material on (#946)")).Alias(TEXT("meshPath")),
		MCPParam::Optional(TEXT("meshSlots"), EType::Array, TEXT("Mesh material slot names or indices to assign (default every slot) (#946)")),
	}, MCPSpec::ExactlyOne({ { TEXT("materialPath") }, { TEXT("name") } }));

	Registry.RegisterHandler(TEXT("create_material_simple"), &CreateMaterialSimple, {
		SpecName(TEXT("Material asset name")),
		SpecPackagePath(TEXT("Folder for the new material (default /Game/Materials)")),
		SpecOnConflict(),
		MCPParam::Optional(TEXT("baseColor"), EType::Color, TEXT("Base colour {r,g,b}")),
		MCPParam::Optional(TEXT("metallic"), EType::Number, TEXT("Metallic constant")),
		MCPParam::Optional(TEXT("specular"), EType::Number, TEXT("Specular constant")),
		MCPParam::Optional(TEXT("roughness"), EType::Number, TEXT("Roughness constant")),
		MCPParam::Optional(TEXT("emissive"), EType::Any, TEXT("Emission: a colour {r,g,b} or [r,g,b] (HDR values above 1 allowed), or a number. A number alone is white emission of that strength; with emissiveColor it scales that colour")),
		MCPParam::Optional(TEXT("emissiveColor"), EType::Color, TEXT("Emission colour {r,g,b}, scaled by a numeric emissive (default strength 1)")),
		MCPParam::Optional(TEXT("usages"), EType::Array, TEXT("MATUSAGE flag names to turn on, e.g. InstancedStaticMeshes, Nanite, NiagaraSprites")).Items(EType::String),
	}, MCPSpec::ContractExempt(TEXT("Creates and saves a material under the contract values; nothing it reads fails first")));
	// Both spellings combine: usage adds one more flag to usages.
	Registry.RegisterHandler(TEXT("set_material_usage"), &SetMaterialUsage, {
		SpecAnyAssetPath(TEXT("Material asset path")),
		MCPParam::Optional(TEXT("usages"), EType::Array, TEXT("MATUSAGE flag names (InstancedStaticMeshes, Nanite, VolumetricCloud, ...); get_usage lists every name this engine accepts")).Items(EType::String),
		MCPParam::Optional(TEXT("usage"), EType::String, TEXT("One MATUSAGE flag name")),
	}, MCPSpec::AtLeastOne({ { TEXT("usages") }, { TEXT("usage") } }));
	Registry.RegisterHandler(TEXT("get_material_usage"), &GetMaterialUsage, {
		SpecAssetPath(TEXT("Material or MaterialInstance asset path")),
	});

	// #463: MaterialFunction authoring.
	Registry.RegisterHandler(TEXT("create_material_function"), &CreateMaterialFunction, {
		SpecName(TEXT("MaterialFunction asset name")),
		SpecPackagePath(TEXT("Folder for the new function (default /Game/Materials/Functions)")),
		SpecOnConflict(),
		MCPParam::Optional(TEXT("description"), EType::String, TEXT("MaterialFunction description (#463)")),
	}, MCPSpec::ContractExempt(TEXT("Creates and saves a MaterialFunction under the contract values; nothing it reads fails first")));
	Registry.RegisterHandler(TEXT("add_expression_in_function"), &AddMaterialFunctionExpression, {
		SpecFunctionPath(),
		MCPParam::Required(TEXT("expressionType"), EType::String, TEXT("Expression type, e.g. Constant3Vector, FunctionInput, FunctionOutput, If")),
		SpecPositionX(),
		SpecPositionY(),
		MCPParam::Optional(TEXT("inputName"), EType::String, TEXT("FunctionInput name (#463)")),
		MCPParam::Optional(TEXT("inputType"), EType::String, TEXT("FunctionInput type: Scalar|Vector2|Vector3|Vector4|Texture2D|TextureCube|StaticBool|MaterialAttributes (#463)")),
		MCPParam::Optional(TEXT("outputName"), EType::String, TEXT("FunctionOutput name")),
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("Node name: inputName on a FunctionInput, outputName on a FunctionOutput, the node description otherwise. connect_expressions_in_function accepts it as a reference")),
	});
	Registry.RegisterHandler(TEXT("connect_expressions_in_function"), &ConnectMaterialFunctionExpressions, {
		SpecFunctionPath(),
		SpecSourceExpression(),
		SpecSourceOutput(),
		SpecTargetExpression(),
		SpecTargetInput(),
	});
	Registry.RegisterHandler(TEXT("list_expressions_in_function"), &ListMaterialFunctionExpressions, {
		SpecFunctionPath(),
	});

	// Runtime Virtual Textures, in MaterialHandlers_RVT.cpp.
	// The contract values' name holds a '/', which is refused before anything is created.
	Registry.RegisterHandler(TEXT("create_runtime_virtual_texture"), &CreateRuntimeVirtualTexture, {
		SpecName(TEXT("RuntimeVirtualTexture asset name, with no '/' or '.'")),
		SpecPackagePath(TEXT("Folder for the new RVT (default /Game/Textures/RVT)")),
		MCPParam::Optional(TEXT("materialType"), EType::String, TEXT("RVT content layout: BaseColor | BaseColor_Normal_Roughness | BaseColor_Normal_Specular | BaseColor_Normal_Specular_YCoCg | BaseColor_Normal_Specular_Mask_YCoCg | Mask4 | WorldHeight | Displacement; one this project disables is refused")),
		SpecOnConflict(),
	});
	Registry.RegisterHandler(TEXT("read_runtime_virtual_texture"), &ReadRuntimeVirtualTexture, {
		SpecRvtPath(),
	});
	Registry.RegisterHandler(TEXT("add_rvt_volume"), &AddRvtVolume, {
		SpecRvtPath(),
		MCPSharedParam::ActorLabel().Describe(TEXT("Editor label for the new volume (default RVTVolume_<rvt name>)")),
		MCPParam::Optional(TEXT("boundsMode"), EType::String, TEXT("writers (cover every primitive writing into this RVT) | alignActor (match one actor's box and rotation)")),
		MCPParam::Optional(TEXT("boundsAlignActor"), EType::String, TEXT("Actor label or object path whose rotation and bounds the volume aligns to, typically the landscape")),
	});
	// The volume by name, or found from the RVT it is bound to.
	Registry.RegisterHandler(TEXT("set_rvt_volume_bounds"), &SetRvtVolumeBounds, {
		MCPParam::Optional(TEXT("rvtPath"), EType::String, TEXT("RuntimeVirtualTexture whose one bound volume to refit")).Alias(TEXT("assetPath")),
		MCPSharedParam::ActorLabel().Describe(TEXT("Label of the RuntimeVirtualTextureVolume")),
		MCPSharedParam::ActorPath().Describe(TEXT("Full object path of the RuntimeVirtualTextureVolume")),
		MCPParam::Optional(TEXT("boundsMode"), EType::String, TEXT("writers (default: cover every primitive writing into this RVT) | alignActor (match one actor's box and rotation)")),
		MCPParam::Optional(TEXT("boundsAlignActor"), EType::String, TEXT("Actor label or object path whose rotation and bounds the volume aligns to, typically the landscape")),
	}, MCPSpec::ExactlyOne({ { TEXT("rvtPath") }, { TEXT("actorLabel") }, { TEXT("actorPath") } }));
	Registry.RegisterHandler(TEXT("add_rvt_sampler"), &AddRvtSampler, {
		MCPParam::Required(TEXT("materialPath"), EType::String, TEXT("Material asset path")).Alias(TEXT("assetPath")),
		MCPParam::Required(TEXT("rvtPath"), EType::String, TEXT("RuntimeVirtualTexture asset path")),
		SpecExpressionName(),
		MCPParam::Optional(TEXT("connectOutputs"), EType::Boolean, TEXT("Connect each sample output to the material property of the same name (default true)")),
		SpecPositionX(),
		SpecPositionY(),
		SpecRecompile(),
	});
	Registry.RegisterHandler(TEXT("add_rvt_output"), &AddRvtOutput, {
		MCPParam::Required(TEXT("materialPath"), EType::String, TEXT("Material asset path")).Alias(TEXT("assetPath")),
		SpecExpressionName(),
		MCPParam::Optional(TEXT("mirrorProperties"), EType::Boolean, TEXT("Mirror the material's own property connections into the RVT output node (default true)")),
		SpecPositionX(),
		SpecPositionY(),
		SpecRecompile(),
	});
	// rvtPaths wins over rvtPath; assignMode=set with neither clears the list.
	Registry.RegisterHandler(TEXT("assign_rvt_to_landscape"), &AssignRvtToLandscape, {
		MCPSharedParam::ActorLabel().Describe(TEXT("Label of the landscape")),
		MCPSharedParam::ActorPath().Describe(TEXT("Full object path of the landscape")),
		MCPParam::Optional(TEXT("rvtPaths"), EType::Array, TEXT("RuntimeVirtualTexture asset paths")).Items(EType::String),
		MCPParam::Optional(TEXT("rvtPath"), EType::String, TEXT("One RuntimeVirtualTexture asset path, instead of rvtPaths")),
		MCPParam::Optional(TEXT("assignMode"), EType::String, TEXT("set (default: replace the list) | add | remove")),
	}, ActorChoice);

	// Material Designer layer stacks (#1131), in MaterialHandlers_Designer.cpp.
	Registry.RegisterHandler(TEXT("read_material_designer"), &ReadMaterialDesigner, {
		SpecDesignerAssetPath,
		SpecActorLabel, SpecActorPath,
		SpecComponentName,
		SpecSlotIndex,
		SpecSlotName,
		SpecWorld(TEXT("World holding the actor: editor (default) | pie | auto")),
		SpecPieInstance,
		SpecDesignerSlot,
		MCPParam::Optional(TEXT("layerIndex"), EType::Integer, TEXT("Only this layer of the slot")),
		MCPParam::Optional(TEXT("maxDepth"), EType::Integer, TEXT("How deep to describe nested stages and values (default 10)")),
	}, AssetOrActorChoice);
	// The component by objectPath or componentPath, or a layer (+ stage) of a
	// target's slot. componentPath and the layer forms also need the target.
	Registry.RegisterHandler(TEXT("set_material_designer_value"), &SetMaterialDesignerValue, {
		MCPParam::Required(TEXT("propertyName"), EType::String, TEXT("Component property to write, e.g. Value, Offset, Tiling, Rotation, Text, bEnabled, LayerName")),
		MCPParam::Required(TEXT("value"), EType::Any, TEXT("The value to write")),
		MCPParam::Optional(TEXT("objectPath"), EType::String, TEXT("Full object path of the component, as read_material_designer reports it")),
		MCPParam::Optional(TEXT("componentPath"), EType::String, TEXT("Component path inside the target's model, as read_material_designer reports it")),
		SpecLayerIndex,
		SpecLayerName,
		MCPParam::Optional(TEXT("stage"), EType::String, TEXT("Stage of the addressed layer: base | mask | index")),
		SpecDesignerAssetPath,
		SpecActorLabel, SpecActorPath,
		SpecComponentName,
		SpecSlotIndex,
		SpecSlotName,
		SpecWorld(TEXT("World holding the actor: editor (default) | pie | auto")),
		SpecPieInstance,
		SpecDesignerSlot,
		MCPParam::Optional(TEXT("rebuild"), EType::Boolean, TEXT("Request a material build after the write (default true when no setter ran)")),
	}, MCPSpec::ExactlyOne({ { TEXT("objectPath") }, { TEXT("componentPath") }, { TEXT("layerIndex") }, { TEXT("layerName") } }));
	Registry.RegisterHandler(TEXT("add_material_designer_layer"), &AddMaterialDesignerLayer, {
		SpecDesignerAssetPath,
		SpecActorLabel, SpecActorPath,
		SpecComponentName,
		SpecSlotIndex,
		SpecSlotName,
		SpecWorld(TEXT("World holding the actor: editor (default) | pie | auto")),
		SpecPieInstance,
		SpecDesignerSlot,
		MCPParam::Optional(TEXT("materialProperty"), EType::String, TEXT("EDMMaterialPropertyType of the new layer, and the slot when designerSlot is omitted (default BaseColor)")),
		MCPParam::Optional(TEXT("layerName"), EType::String, TEXT("Name for the new layer")),
	}, AssetOrActorChoice);
	// A layer by objectPath, or by layerIndex / layerName in a target's slot.
	Registry.RegisterHandler(TEXT("remove_material_designer_layer"), &RemoveMaterialDesignerLayer, {
		MCPParam::Optional(TEXT("objectPath"), EType::String, TEXT("Full object path of the layer, as read_material_designer reports it")),
		SpecDesignerAssetPath,
		SpecActorLabel, SpecActorPath,
		SpecComponentName,
		SpecSlotIndex,
		SpecSlotName,
		SpecWorld(TEXT("World holding the actor: editor (default) | pie | auto")),
		SpecPieInstance,
		SpecDesignerSlot,
		SpecLayerIndex,
		SpecLayerName,
	}, MCPSpec::ExactlyOne({ { TEXT("objectPath") }, { TEXT("assetPath") }, { TEXT("actorLabel") }, { TEXT("actorPath") } }));
	Registry.RegisterHandler(TEXT("create_material_designer"), &CreateMaterialDesigner, {
		SpecName(TEXT("Material asset name")),
		SpecPackagePath(TEXT("Folder for the new material (default /Game/Materials)")),
		SpecOnConflict(),
	}, MCPSpec::ContractExempt(TEXT("Creates and saves a Material Designer material under the contract values; nothing it reads fails first")));
}

UMaterial* FMaterialHandlers::LoadMaterialFromPath(const FString& AssetPath)
{
	return LoadAssetByPath<UMaterial>(AssetPath);
}

UMaterialInstanceConstant* FMaterialHandlers::LoadMaterialInstanceFromPath(const FString& AssetPath)
{
	return LoadAssetByPath<UMaterialInstanceConstant>(AssetPath);
}

UObject* FMaterialGraphTarget::GetAsset() const
{
	if (Material) return Material;
	return Function;
}

FString FMaterialGraphTarget::GetPathName() const
{
	const UObject* Asset = GetAsset();
	return Asset ? Asset->GetPathName() : FString();
}

const TCHAR* FMaterialGraphTarget::GetPathKey() const
{
	return Function ? TEXT("functionPath") : TEXT("materialPath");
}

TConstArrayView<TObjectPtr<UMaterialExpression>> FMaterialGraphTarget::GetExpressions() const
{
	if (Material) return Material->GetExpressions();
	if (Function) return Function->GetExpressions();
	return TConstArrayView<TObjectPtr<UMaterialExpression>>();
}

void FMaterialGraphTarget::PreEdit() const
{
	if (Material) Material->PreEditChange(nullptr);
	else if (Function) Function->Modify();
}

void FMaterialGraphTarget::PostEdit() const
{
	if (Material)
	{
		Material->PostEditChange();
	}
	else if (Function)
	{
		Function->MarkPackageDirty();
		UMaterialEditingLibrary::UpdateMaterialFunction(Function, nullptr);
	}
}

void FMaterialGraphTarget::CancelEdit() const
{
	// Balances Material->PreEditChange; a function's PreEdit only called Modify.
	if (Material) Material->PostEditChange();
}

TSharedPtr<FJsonValue> FMaterialHandlers::ResolveMaterialGraphTarget(const TSharedPtr<FJsonObject>& Params, FMaterialGraphTarget& OutTarget)
{
	OutTarget = FMaterialGraphTarget();

	// Every caller is spec'd: materialFunctionPath, path and assetPath are
	// aliases, renamed to these two before the handler runs.
	const FString FunctionPath = OptionalString(Params, TEXT("functionPath"));
	const FString MaterialPath = OptionalString(Params, TEXT("materialPath"));
	if (!FunctionPath.IsEmpty())
	{
		OutTarget.Function = LoadAssetByPath<UMaterialFunction>(FunctionPath);
		if (!OutTarget.Function) return MCPAssetLoadError(FunctionPath, TEXT("MaterialFunction"));
		return nullptr;
	}

	if (MaterialPath.IsEmpty())
	{
		return MCPError(TEXT("Missing required parameter 'materialPath' (or 'path'), or 'functionPath' for a MaterialFunction"));
	}

	UObject* Asset = MCPLoadAssetObject(MaterialPath);
	OutTarget.Material = Cast<UMaterial>(Asset);
	if (!OutTarget.Material) OutTarget.Function = Cast<UMaterialFunction>(Asset);
	if (!OutTarget.Material && !OutTarget.Function)
	{
		return Asset
			? MCPAssetWrongTypeError(MaterialPath, Asset, TEXT("Material or MaterialFunction"))
			: MCPAssetNotFoundError(MaterialPath, TEXT("Material"));
	}
	return nullptr;
}

UClass* FMaterialHandlers::ResolveExpressionClass(const FString& ExpressionType)
{
	FString Type = ExpressionType;
	Type.TrimStartAndEndInline();
	if (Type.IsEmpty()) return nullptr;

	auto Accept = [](UClass* Cls) -> UClass*
	{
		return (Cls && Cls->IsChildOf(UMaterialExpression::StaticClass())) ? Cls : nullptr;
	};

	// A full object path names the class directly.
	if (Type.Contains(TEXT(".")) || Type.StartsWith(TEXT("/")))
	{
		return Accept(FindObject<UClass>(nullptr, *Type));
	}

	// UClass objects are named without the U prefix: MaterialExpressionMultiply.
	FString ClassName = Type;
	if (ClassName.StartsWith(TEXT("UMaterialExpression"))) ClassName.RightChopInline(1);
	if (!ClassName.StartsWith(TEXT("MaterialExpression"))) ClassName = TEXT("MaterialExpression") + ClassName;

	if (UClass* Engine = Accept(FindObject<UClass>(nullptr, *(TEXT("/Script/Engine.") + ClassName)))) return Engine;
	// Expressions from other modules (Landscape, plugins) are found by name.
	if (UClass* Anywhere = Accept(FindFirstObject<UClass>(*ClassName, EFindFirstObjectOptions::ExactClass))) return Anywhere;
	return Accept(FindFirstObject<UClass>(*Type, EFindFirstObjectOptions::ExactClass));
}

namespace
{
	/** Each expression's slot in GetExpressions(), which nodeId and expressionIndex name. */
	TMap<UMaterialExpression*, int32> MaterialExpressionIndexMap(TConstArrayView<TObjectPtr<UMaterialExpression>> Expressions)
	{
		TMap<UMaterialExpression*, int32> IndexByExpression;
		IndexByExpression.Reserve(Expressions.Num());
		for (int32 i = 0; i < Expressions.Num(); ++i)
		{
			UMaterialExpression* Expression = Expressions[i];
			if (Expression && !IndexByExpression.Contains(Expression))
			{
				IndexByExpression.Add(Expression, i);
			}
		}
		return IndexByExpression;
	}

	/** One expression's input pins and their sources. Shared by read, read_graph and list_expressions. */
	TArray<TSharedPtr<FJsonValue>> MaterialExpressionInputsJson(
		UMaterialExpression* Expression, const TMap<UMaterialExpression*, int32>& IndexByExpression)
	{
		TArray<TSharedPtr<FJsonValue>> InputsArray;
		for (int32 InputIdx = 0; ; ++InputIdx)
		{
			FExpressionInput* Input = Expression->GetInput(InputIdx);
			if (!Input) break;

			TSharedPtr<FJsonObject> InputObj = MakeShared<FJsonObject>();
			InputObj->SetNumberField(TEXT("inputIndex"), InputIdx);
			InputObj->SetStringField(TEXT("inputName"), Expression->GetInputName(InputIdx).ToString());
			if (Input->Expression)
			{
				InputObj->SetStringField(TEXT("connectedExpressionClass"), Input->Expression->GetClass()->GetName());
				InputObj->SetStringField(TEXT("connectedExpressionDescription"), Input->Expression->GetDescription());
				InputObj->SetNumberField(TEXT("connectedOutputIndex"), Input->OutputIndex);
				if (const int32* ConnIdx = IndexByExpression.Find(Input->Expression))
				{
					InputObj->SetNumberField(TEXT("connectedExpressionIndex"), *ConnIdx);
				}
			}
			InputsArray.Add(MakeShared<FJsonValueObject>(InputObj));
		}
		return InputsArray;
	}

	/** A material root input: its source expression, or null when disconnected. */
	TSharedPtr<FJsonValue> MaterialRootConnectionJson(
		const FExpressionInput& Input, const TMap<UMaterialExpression*, int32>& IndexByExpression)
	{
		if (!Input.Expression)
		{
			return MakeShared<FJsonValueNull>();
		}
		TSharedPtr<FJsonObject> ConnObj = MakeShared<FJsonObject>();
		ConnObj->SetStringField(TEXT("expressionClass"), Input.Expression->GetClass()->GetName());
		ConnObj->SetStringField(TEXT("expressionDescription"), Input.Expression->GetDescription());
		ConnObj->SetNumberField(TEXT("outputIndex"), Input.OutputIndex);
		if (const int32* ConnIdx = IndexByExpression.Find(Input.Expression))
		{
			ConnObj->SetNumberField(TEXT("expressionIndex"), *ConnIdx);
		}
		return MakeShared<FJsonValueObject>(ConnObj);
	}

	/** Every root input the material exposes, keyed by property name without the MP_ prefix. */
	TSharedPtr<FJsonObject> MaterialRootConnectionsJson(
		UMaterial* Material, const TMap<UMaterialExpression*, int32>& IndexByExpression)
	{
		TSharedPtr<FJsonObject> ConnectionsObj = MakeShared<FJsonObject>();
		const UEnum* PropertyEnum = StaticEnum<EMaterialProperty>();
		for (int32 PropIdx = 0; PropIdx < MP_MAX; ++PropIdx)
		{
			const EMaterialProperty Property = static_cast<EMaterialProperty>(PropIdx);
			// The compiler reads MaterialAttributes only when the material opts in.
			if (Property == MP_MaterialAttributes && !Material->bUseMaterialAttributes) continue;
			FExpressionInput* Input = Material->GetExpressionInputForProperty(Property);
			if (!Input) continue;

			FString PropertyName;
			if (PropertyEnum)
			{
				PropertyName = PropertyEnum->GetNameStringByValue(static_cast<int64>(Property));
				PropertyName.RemoveFromStart(TEXT("MP_"));
			}
			if (PropertyName.IsEmpty())
			{
				PropertyName = FString::FromInt(PropIdx);
			}
			ConnectionsObj->SetField(PropertyName, MaterialRootConnectionJson(*Input, IndexByExpression));
		}
		return ConnectionsObj;
	}

	FString MaterialCustomOutputTypeName(ECustomMaterialOutputType Type)
	{
		switch (Type)
		{
		case CMOT_Float1: return TEXT("float1");
		case CMOT_Float2: return TEXT("float2");
		case CMOT_Float3: return TEXT("float3");
		case CMOT_Float4: return TEXT("float4");
		case CMOT_MaterialAttributes: return TEXT("materialattributes");
		default: return FString::FromInt(static_cast<int32>(Type));
		}
	}

	/** A Custom node's HLSL and declarations, so a graph read can be checked against source in one call (#1645). */
	TSharedPtr<FJsonObject> MaterialCustomExpressionJson(const UMaterialExpressionCustom* Custom)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("code"), Custom->Code);
		Obj->SetStringField(TEXT("description"), Custom->Description);
		Obj->SetStringField(TEXT("outputType"), MaterialCustomOutputTypeName(Custom->OutputType));

		TArray<TSharedPtr<FJsonValue>> Inputs;
		for (const FCustomInput& Input : Custom->Inputs)
		{
			Inputs.Add(MakeShared<FJsonValueString>(Input.InputName.ToString()));
		}
		Obj->SetArrayField(TEXT("inputNames"), Inputs);

		TArray<TSharedPtr<FJsonValue>> Outputs;
		for (const FCustomOutput& Output : Custom->AdditionalOutputs)
		{
			TSharedPtr<FJsonObject> OutputObj = MakeShared<FJsonObject>();
			OutputObj->SetStringField(TEXT("name"), Output.OutputName.ToString());
			OutputObj->SetStringField(TEXT("outputType"), MaterialCustomOutputTypeName(Output.OutputType));
			Outputs.Add(MakeShared<FJsonValueObject>(OutputObj));
		}
		Obj->SetArrayField(TEXT("additionalOutputs"), Outputs);

		TArray<TSharedPtr<FJsonValue>> Defines;
		for (const FCustomDefine& Define : Custom->AdditionalDefines)
		{
			TSharedPtr<FJsonObject> DefineObj = MakeShared<FJsonObject>();
			DefineObj->SetStringField(TEXT("name"), Define.DefineName);
			DefineObj->SetStringField(TEXT("value"), Define.DefineValue);
			Defines.Add(MakeShared<FJsonValueObject>(DefineObj));
		}
		Obj->SetArrayField(TEXT("additionalDefines"), Defines);

		TArray<TSharedPtr<FJsonValue>> Includes;
		for (const FString& Include : Custom->IncludeFilePaths)
		{
			Includes.Add(MakeShared<FJsonValueString>(Include));
		}
		Obj->SetArrayField(TEXT("includeFilePaths"), Includes);
		return Obj;
	}

	/** One list_expressions / read_graph row. */
	TSharedPtr<FJsonObject> MaterialExpressionRowJson(
		UMaterialExpression* Expression, int32 Index, bool bIncludeInputs,
		const TMap<UMaterialExpression*, int32>& IndexByExpression)
	{
		TSharedPtr<FJsonObject> ExprObj = MakeShared<FJsonObject>();
		ExprObj->SetStringField(TEXT("nodeId"), FString::FromInt(Index));
		ExprObj->SetStringField(TEXT("class"), Expression->GetClass()->GetName());
		ExprObj->SetStringField(TEXT("description"), Expression->GetDescription());
		ExprObj->SetStringField(TEXT("name"), Expression->Desc);
		ExprObj->SetNumberField(TEXT("positionX"), Expression->MaterialExpressionEditorX);
		ExprObj->SetNumberField(TEXT("positionY"), Expression->MaterialExpressionEditorY);

		if (UMaterialExpressionScalarParameter* SP = Cast<UMaterialExpressionScalarParameter>(Expression))
		{
			ExprObj->SetStringField(TEXT("parameterName"), SP->ParameterName.ToString());
		}
		else if (UMaterialExpressionVectorParameter* VP = Cast<UMaterialExpressionVectorParameter>(Expression))
		{
			ExprObj->SetStringField(TEXT("parameterName"), VP->ParameterName.ToString());
		}

		if (bIncludeInputs)
		{
			ExprObj->SetArrayField(TEXT("inputs"), MaterialExpressionInputsJson(Expression, IndexByExpression));
			if (const UMaterialExpressionCustom* Custom = Cast<UMaterialExpressionCustom>(Expression))
			{
				ExprObj->SetObjectField(TEXT("custom"), MaterialCustomExpressionJson(Custom));
			}
		}
		return ExprObj;
	}

	FString MaterialParameterAssociationToString(EMaterialParameterAssociation Association)
	{
		switch (Association)
		{
		case EMaterialParameterAssociation::LayerParameter: return TEXT("Layer");
		case EMaterialParameterAssociation::BlendParameter: return TEXT("Blend");
		case EMaterialParameterAssociation::GlobalParameter:
		default: return TEXT("Global");
		}
	}

	EMaterialParameterAssociation ParseMaterialParameterAssociation(const FString& Association)
	{
		const FString Lower = Association.ToLower();
		if (Lower == TEXT("layer") || Lower == TEXT("layerparameter")) return EMaterialParameterAssociation::LayerParameter;
		if (Lower == TEXT("blend") || Lower == TEXT("blendparameter")) return EMaterialParameterAssociation::BlendParameter;
		return EMaterialParameterAssociation::GlobalParameter;
	}

	FMaterialParameterInfo MakeMaterialParameterInfoFromParams(
		const TSharedPtr<FJsonObject>& Params,
		const FString& ParameterName)
	{
		const EMaterialParameterAssociation Association = ParseMaterialParameterAssociation(
			OptionalString(Params, TEXT("association"), TEXT("Global")));
		const int32 DefaultIndex = Association == EMaterialParameterAssociation::GlobalParameter ? INDEX_NONE : 0;
		const int32 Index = OptionalInt(Params, TEXT("parameterIndex"), DefaultIndex);
		return FMaterialParameterInfo(FName(*ParameterName), Association, Index);
	}

	TSharedPtr<FJsonObject> MaterialParameterInfoToJson(const FMaterialParameterInfo& Info)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("name"), Info.Name.ToString());
		Obj->SetStringField(TEXT("association"), MaterialParameterAssociationToString(Info.Association));
		Obj->SetNumberField(TEXT("index"), Info.Index);
		Obj->SetStringField(TEXT("fullName"), Info.ToString());
		return Obj;
	}

	// A colour object, in any of the spellings a client might use: {r,g,b,a},
	// {R,G,B,A} or {x,y,z,w}. Missing components fall back to 0, with alpha 1.
	bool TryReadMaterialColorObject(const TSharedPtr<FJsonObject>& Obj, FLinearColor& OutColor)
	{
		if (!Obj.IsValid()) return false;
		double R = 0.0, G = 0.0, B = 0.0, A = 1.0;
		bool bAny = false;
		auto Pick = [&Obj, &bAny](const TCHAR* Lower, const TCHAR* Upper, const TCHAR* Alt, double& Slot)
		{
			double V = 0.0;
			if (Obj->TryGetNumberField(Lower, V) || Obj->TryGetNumberField(Upper, V) || Obj->TryGetNumberField(Alt, V))
			{
				Slot = V;
				bAny = true;
			}
		};
		Pick(TEXT("r"), TEXT("R"), TEXT("x"), R);
		Pick(TEXT("g"), TEXT("G"), TEXT("y"), G);
		Pick(TEXT("b"), TEXT("B"), TEXT("z"), B);
		Pick(TEXT("a"), TEXT("A"), TEXT("w"), A);
		if (!bAny) return false;
		OutColor = FLinearColor((float)R, (float)G, (float)B, (float)A);
		return true;
	}

	// #952: a colour arrives in whatever shape the calling client serialised it
	// in - an object {r,g,b,a}, an array [r,g,b,a], a re-encoded JSON string, or
	// UE struct text "(R=..,G=..,B=..,A=..)". Accept every one of them under a
	// single named field so no caller has to guess the wire format.
	bool TryParseMaterialColorField(
		const TSharedPtr<FJsonObject>& Params,
		const TCHAR* FieldName,
		FLinearColor& OutColor)
	{
		if (!Params.IsValid()) return false;

		const TSharedPtr<FJsonObject>* AsObject = nullptr;
		if (TryGetObjectParam(Params, FieldName, AsObject) && AsObject)
		{
			return TryReadMaterialColorObject(*AsObject, OutColor);
		}

		const TArray<TSharedPtr<FJsonValue>>* AsArray = nullptr;
		if (TryGetArrayParam(Params, FieldName, AsArray) && AsArray && AsArray->Num() > 0)
		{
			double Components[4] = { 0.0, 0.0, 0.0, 1.0 };
			for (int32 Index = 0; Index < AsArray->Num() && Index < 4; ++Index)
			{
				(*AsArray)[Index]->TryGetNumber(Components[Index]);
			}
			OutColor = FLinearColor((float)Components[0], (float)Components[1], (float)Components[2], (float)Components[3]);
			return true;
		}

		FString AsString;
		if (TryGetStringParam(Params, FieldName, AsString) && !AsString.IsEmpty())
		{
			TSharedPtr<FJsonObject> Reparsed;
			TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(AsString);
			if (FJsonSerializer::Deserialize(Reader, Reparsed) && TryReadMaterialColorObject(Reparsed, OutColor))
			{
				return true;
			}
			FLinearColor Parsed;
			if (Parsed.InitFromString(AsString))
			{
				OutColor = Parsed;
				return true;
			}
		}

		return false;
	}

	// #952: agents reach for `color` as readily as `value` when the parameter is
	// a colour, and rejecting the synonym is indistinguishable from the whole
	// action being unsupported. Try both, and report which one was honoured.
	// A spec'd handler passes bColourSpelling false: its spec folds `colour`
	// into `color` before it runs.
	bool TryParseMaterialColorParam(
		const TSharedPtr<FJsonObject>& Params,
		FLinearColor& OutColor,
		FString& OutSourceField,
		bool bAllowTopLevelComponents = false,
		bool bColourSpelling = true)
	{
		static const TCHAR* Candidates[] = { TEXT("value"), TEXT("color"), TEXT("colour") };
		for (const TCHAR* Candidate : Candidates)
		{
			if (!bColourSpelling && FCString::Strcmp(Candidate, TEXT("colour")) == 0) continue;
			if (TryParseMaterialColorField(Params, Candidate, OutColor))
			{
				OutSourceField = Candidate;
				return true;
			}
		}
		// Raw bridge callers reach the handler without the tool schema in front
		// of them and have historically passed the components at the top level.
		if (bAllowTopLevelComponents && TryReadMaterialColorObject(Params, OutColor))
		{
			OutSourceField = TEXT("(top-level components)");
			return true;
		}
		return false;
	}

	TSharedPtr<FJsonObject> MaterialInstanceOverrideCounts(UMaterialInstanceConstant* Instance)
	{
		TSharedPtr<FJsonObject> Counts = MakeShared<FJsonObject>();
		if (!Instance)
		{
			return Counts;
		}

		FStaticParameterSet StaticParameters;
		Instance->GetStaticParameterValues(StaticParameters);
		int32 StaticSwitchOverrideCount = 0;
		for (const FStaticSwitchParameter& Parameter : StaticParameters.StaticSwitchParameters)
		{
			if (Parameter.bOverride) ++StaticSwitchOverrideCount;
		}

		Counts->SetNumberField(TEXT("scalar"), Instance->ScalarParameterValues.Num());
		Counts->SetNumberField(TEXT("vector"), Instance->VectorParameterValues.Num());
		Counts->SetNumberField(TEXT("doubleVector"), Instance->DoubleVectorParameterValues.Num());
		Counts->SetNumberField(TEXT("texture"), Instance->TextureParameterValues.Num());
		Counts->SetNumberField(TEXT("runtimeVirtualTexture"), Instance->RuntimeVirtualTextureParameterValues.Num());
		Counts->SetNumberField(TEXT("sparseVolumeTexture"), Instance->SparseVolumeTextureParameterValues.Num());
		Counts->SetNumberField(TEXT("font"), Instance->FontParameterValues.Num());
		Counts->SetNumberField(TEXT("staticSwitch"), StaticSwitchOverrideCount);
		return Counts;
	}

	int32 CountTotalMaterialInstanceOverrides(UMaterialInstanceConstant* Instance)
	{
		if (!Instance)
		{
			return 0;
		}

		FStaticParameterSet StaticParameters;
		Instance->GetStaticParameterValues(StaticParameters);
		int32 StaticSwitchOverrideCount = 0;
		for (const FStaticSwitchParameter& Parameter : StaticParameters.StaticSwitchParameters)
		{
			if (Parameter.bOverride) ++StaticSwitchOverrideCount;
		}

		return Instance->ScalarParameterValues.Num()
			+ Instance->VectorParameterValues.Num()
			+ Instance->DoubleVectorParameterValues.Num()
			+ Instance->TextureParameterValues.Num()
			+ Instance->RuntimeVirtualTextureParameterValues.Num()
			+ Instance->SparseVolumeTextureParameterValues.Num()
			+ Instance->FontParameterValues.Num()
			+ StaticSwitchOverrideCount;
	}

	TArray<TSharedPtr<FJsonValue>> MaterialStaticSwitchesToJson(UMaterialInterface* Material)
	{
		TArray<TSharedPtr<FJsonValue>> Switches;
		if (!Material)
		{
			return Switches;
		}

		FStaticParameterSet StaticParameters;
		Material->GetStaticParameterValues(StaticParameters);
		for (const FStaticSwitchParameter& Parameter : StaticParameters.StaticSwitchParameters)
		{
			TSharedPtr<FJsonObject> Obj = MaterialParameterInfoToJson(Parameter.ParameterInfo);
			Obj->SetBoolField(TEXT("value"), Parameter.Value);
			Obj->SetBoolField(TEXT("override"), Parameter.bOverride);
			Obj->SetStringField(TEXT("expressionGuid"), Parameter.ExpressionGUID.ToString(EGuidFormats::DigitsWithHyphens));
			Switches.Add(MakeShared<FJsonValueObject>(Obj));
		}
		return Switches;
	}

	void SetMaterialInstanceSummaryFields(TSharedPtr<FJsonObject> Result, UMaterialInstanceConstant* Instance)
	{
		if (!Result.IsValid() || !Instance)
		{
			return;
		}

		Result->SetStringField(TEXT("name"), Instance->GetName());
		Result->SetStringField(TEXT("path"), Instance->GetPathName());
		Result->SetStringField(TEXT("parentPath"), Instance->Parent ? Instance->Parent->GetPathName() : FString());
		Result->SetObjectField(TEXT("overrideCounts"), MaterialInstanceOverrideCounts(Instance));
		Result->SetNumberField(TEXT("overrideCount"), CountTotalMaterialInstanceOverrides(Instance));
	}

	// #952: `read` and `list_parameters` used to insist on a base UMaterial, so
	// the asset an agent actually edits - the instance - could be written to and
	// never read back, and verifying a write meant dropping to python. Report
	// what the instance resolves to now, what its parent would give it, and
	// which of the two the instance is actually overriding.
	void AddMaterialInterfaceParameters(TSharedPtr<FJsonObject> Result, UMaterialInterface* Material)
	{
		if (!Result.IsValid() || !Material)
		{
			return;
		}

		UMaterialInstance* Instance = Cast<UMaterialInstance>(Material);
		UMaterialInterface* Parent = nullptr;
		if (Instance)
		{
			Parent = Instance->Parent;
		}

		{
			TArray<FMaterialParameterInfo> Infos;
			TArray<FGuid> Guids;
			Material->GetAllScalarParameterInfo(Infos, Guids);
			TArray<TSharedPtr<FJsonValue>> Entries;
			for (int32 Index = 0; Index < Infos.Num(); ++Index)
			{
				const FMaterialParameterInfo& Info = Infos[Index];
				TSharedPtr<FJsonObject> Obj = MaterialParameterInfoToJson(Info);

				float Value = 0.0f;
				if (Material->GetScalarParameterValue(Info, Value))
				{
					Obj->SetNumberField(TEXT("value"), Value);
				}
				float Default = 0.0f;
				if (Parent && Parent->GetScalarParameterValue(Info, Default))
				{
					Obj->SetNumberField(TEXT("defaultValue"), Default);
				}

				bool bOverridden = false;
				if (Instance)
				{
					for (const FScalarParameterValue& Override : Instance->ScalarParameterValues)
					{
						if (Override.ParameterInfo == Info) { bOverridden = true; break; }
					}
				}
				Obj->SetBoolField(TEXT("overridden"), bOverridden);
				if (Guids.IsValidIndex(Index))
				{
					Obj->SetStringField(TEXT("expressionGuid"), Guids[Index].ToString(EGuidFormats::DigitsWithHyphens));
				}
				Entries.Add(MakeShared<FJsonValueObject>(Obj));
			}
			Result->SetArrayField(TEXT("scalarParameters"), Entries);
		}

		{
			TArray<FMaterialParameterInfo> Infos;
			TArray<FGuid> Guids;
			Material->GetAllVectorParameterInfo(Infos, Guids);
			TArray<TSharedPtr<FJsonValue>> Entries;
			for (int32 Index = 0; Index < Infos.Num(); ++Index)
			{
				const FMaterialParameterInfo& Info = Infos[Index];
				TSharedPtr<FJsonObject> Obj = MaterialParameterInfoToJson(Info);

				FLinearColor Value;
				if (Material->GetVectorParameterValue(Info, Value))
				{
					Obj->SetObjectField(TEXT("value"), MCPLinearColorToJsonObject(Value));
				}
				FLinearColor Default;
				if (Parent && Parent->GetVectorParameterValue(Info, Default))
				{
					Obj->SetObjectField(TEXT("defaultValue"), MCPLinearColorToJsonObject(Default));
				}

				bool bOverridden = false;
				if (Instance)
				{
					for (const FVectorParameterValue& Override : Instance->VectorParameterValues)
					{
						if (Override.ParameterInfo == Info) { bOverridden = true; break; }
					}
				}
				Obj->SetBoolField(TEXT("overridden"), bOverridden);
				if (Guids.IsValidIndex(Index))
				{
					Obj->SetStringField(TEXT("expressionGuid"), Guids[Index].ToString(EGuidFormats::DigitsWithHyphens));
				}
				Entries.Add(MakeShared<FJsonValueObject>(Obj));
			}
			Result->SetArrayField(TEXT("vectorParameters"), Entries);
		}

		{
			TArray<FMaterialParameterInfo> Infos;
			TArray<FGuid> Guids;
			Material->GetAllTextureParameterInfo(Infos, Guids);
			TArray<TSharedPtr<FJsonValue>> Entries;
			for (int32 Index = 0; Index < Infos.Num(); ++Index)
			{
				const FMaterialParameterInfo& Info = Infos[Index];
				TSharedPtr<FJsonObject> Obj = MaterialParameterInfoToJson(Info);

				UTexture* Value = nullptr;
				if (Material->GetTextureParameterValue(Info, Value) && Value)
				{
					Obj->SetStringField(TEXT("value"), Value->GetPathName());
				}
				UTexture* Default = nullptr;
				if (Parent && Parent->GetTextureParameterValue(Info, Default) && Default)
				{
					Obj->SetStringField(TEXT("defaultValue"), Default->GetPathName());
				}

				bool bOverridden = false;
				if (Instance)
				{
					for (const FTextureParameterValue& Override : Instance->TextureParameterValues)
					{
						if (Override.ParameterInfo == Info) { bOverridden = true; break; }
					}
				}
				Obj->SetBoolField(TEXT("overridden"), bOverridden);
				if (Guids.IsValidIndex(Index))
				{
					Obj->SetStringField(TEXT("expressionGuid"), Guids[Index].ToString(EGuidFormats::DigitsWithHyphens));
				}
				Entries.Add(MakeShared<FJsonValueObject>(Obj));
			}
			Result->SetArrayField(TEXT("textureParameters"), Entries);
		}
	}

	// Identity + shading summary shared by `read` and `list_parameters` when the
	// asset is not a base UMaterial.
	void SetMaterialInterfaceIdentityFields(TSharedPtr<FJsonObject> Result, UMaterialInterface* Material)
	{
		if (!Result.IsValid() || !Material)
		{
			return;
		}

		Result->SetStringField(TEXT("name"), Material->GetName());
		Result->SetStringField(TEXT("path"), Material->GetPathName());
		Result->SetStringField(TEXT("assetType"), Material->GetClass()->GetName());
		if (UMaterialInstance* Instance = Cast<UMaterialInstance>(Material))
		{
			Result->SetStringField(TEXT("parentPath"), Instance->Parent ? Instance->Parent->GetPathName() : FString());
		}
		if (UMaterial* Base = Material->GetMaterial())
		{
			Result->SetStringField(TEXT("baseMaterialPath"), Base->GetPathName());
		}
		if (UMaterialInstanceConstant* Constant = Cast<UMaterialInstanceConstant>(Material))
		{
			Result->SetObjectField(TEXT("overrideCounts"), MaterialInstanceOverrideCounts(Constant));
			Result->SetNumberField(TEXT("overrideCount"), CountTotalMaterialInstanceOverrides(Constant));
		}
	}

	/** Material, then each parent up to the base UMaterial. */
	TArray<TSharedPtr<FJsonValue>> MaterialParentChainToJson(UMaterialInterface* Material)
	{
		TArray<TSharedPtr<FJsonValue>> Chain;
		TSet<UMaterialInterface*> Seen;
		for (UMaterialInterface* Link = Material; Link && !Seen.Contains(Link); )
		{
			Seen.Add(Link);
			TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
			Obj->SetStringField(TEXT("name"), Link->GetName());
			Obj->SetStringField(TEXT("path"), Link->GetPathName());
			Obj->SetStringField(TEXT("class"), Link->GetClass()->GetName());
			Chain.Add(MakeShared<FJsonValueObject>(Obj));
			UMaterialInstance* AsInstance = Cast<UMaterialInstance>(Link);
			Link = AsInstance ? AsInstance->Parent.Get() : nullptr;
		}
		return Chain;
	}

	/** Everything read_material_instance reports about one material, asset or runtime. */
	void WriteMaterialInstanceRead(TSharedPtr<FJsonObject> Result, UMaterialInterface* Material, bool bEffectiveValues = true)
	{
		UMaterialInstance* Instance = Cast<UMaterialInstance>(Material);
		if (UMaterialInstanceConstant* Constant = Cast<UMaterialInstanceConstant>(Material))
		{
			SetMaterialInstanceSummaryFields(Result, Constant);
			Result->SetStringField(TEXT("assetType"), Constant->GetClass()->GetName());
		}
		else
		{
			SetMaterialInterfaceIdentityFields(Result, Material);
		}
		Result->SetBoolField(TEXT("isInstance"), Instance != nullptr);
		Result->SetBoolField(TEXT("isDynamic"), Material->IsA<UMaterialInstanceDynamic>());
		Result->SetBoolField(TEXT("isTransient"), Material->HasAnyFlags(RF_Transient) || Material->GetOutermost() == GetTransientPackage());
		Result->SetArrayField(TEXT("parentChain"), MaterialParentChainToJson(Material));

		TArray<TSharedPtr<FJsonValue>> ScalarOverrides;
		TArray<TSharedPtr<FJsonValue>> VectorOverrides;
		TArray<TSharedPtr<FJsonValue>> TextureOverrides;
		if (Instance)
		{
			for (const FScalarParameterValue& Parameter : Instance->ScalarParameterValues)
			{
				TSharedPtr<FJsonObject> Obj = MaterialParameterInfoToJson(Parameter.ParameterInfo);
				Obj->SetNumberField(TEXT("value"), Parameter.ParameterValue);
				Obj->SetStringField(TEXT("expressionGuid"), Parameter.ExpressionGUID.ToString(EGuidFormats::DigitsWithHyphens));
				ScalarOverrides.Add(MakeShared<FJsonValueObject>(Obj));
			}
			for (const FVectorParameterValue& Parameter : Instance->VectorParameterValues)
			{
				TSharedPtr<FJsonObject> Obj = MaterialParameterInfoToJson(Parameter.ParameterInfo);
				Obj->SetObjectField(TEXT("value"), MCPLinearColorToJsonObject(Parameter.ParameterValue));
				Obj->SetStringField(TEXT("expressionGuid"), Parameter.ExpressionGUID.ToString(EGuidFormats::DigitsWithHyphens));
				VectorOverrides.Add(MakeShared<FJsonValueObject>(Obj));
			}
			for (const FTextureParameterValue& Parameter : Instance->TextureParameterValues)
			{
				TSharedPtr<FJsonObject> Obj = MaterialParameterInfoToJson(Parameter.ParameterInfo);
				Obj->SetStringField(TEXT("value"), Parameter.ParameterValue ? Parameter.ParameterValue->GetPathName() : FString());
				Obj->SetStringField(TEXT("expressionGuid"), Parameter.ExpressionGUID.ToString(EGuidFormats::DigitsWithHyphens));
				TextureOverrides.Add(MakeShared<FJsonValueObject>(Obj));
			}
		}
		Result->SetArrayField(TEXT("scalarOverrides"), ScalarOverrides);
		Result->SetArrayField(TEXT("vectorOverrides"), VectorOverrides);
		Result->SetArrayField(TEXT("textureOverrides"), TextureOverrides);
		Result->SetArrayField(TEXT("staticSwitches"), MaterialStaticSwitchesToJson(Material));
		// Effective values: what the material renders with, override or inherited.
		if (bEffectiveValues) AddMaterialInterfaceParameters(Result, Material);
	}
}

EMaterialShadingModel FMaterialHandlers::ParseShadingModel(const FString& ShadingModelStr)
{
	FString Lower = ShadingModelStr.ToLower();
	if (Lower == TEXT("unlit"))                return MSM_Unlit;
	if (Lower == TEXT("defaultlit"))           return MSM_DefaultLit;
	if (Lower == TEXT("subsurface"))           return MSM_Subsurface;
	if (Lower == TEXT("subsurfaceprofile"))    return MSM_SubsurfaceProfile;
	if (Lower == TEXT("preintegratedskin"))    return MSM_PreintegratedSkin;
	if (Lower == TEXT("clearcoa") || Lower == TEXT("clearcoat")) return MSM_ClearCoat;
	if (Lower == TEXT("cloth"))                return MSM_Cloth;
	if (Lower == TEXT("eye"))                  return MSM_Eye;
	if (Lower == TEXT("twosidedfoliage"))      return MSM_TwoSidedFoliage;
	return MSM_DefaultLit;
}

FString FMaterialHandlers::ShadingModelToString(EMaterialShadingModel ShadingModel)
{
	switch (ShadingModel)
	{
	case MSM_Unlit:              return TEXT("Unlit");
	case MSM_DefaultLit:         return TEXT("DefaultLit");
	case MSM_Subsurface:         return TEXT("Subsurface");
	case MSM_SubsurfaceProfile:  return TEXT("SubsurfaceProfile");
	case MSM_PreintegratedSkin:  return TEXT("PreintegratedSkin");
	case MSM_ClearCoat:          return TEXT("ClearCoat");
	case MSM_Cloth:              return TEXT("Cloth");
	case MSM_Eye:                return TEXT("Eye");
	case MSM_TwoSidedFoliage:   return TEXT("TwoSidedFoliage");
	default:                     return TEXT("Unknown");
	}
}

bool FMaterialHandlers::ParseMaterialProperty(const FString& PropertyName, EMaterialProperty& OutProperty)
{
	// Static lookup table built once on first call. The lowercased input is
	// looked up directly; aliases ("emissive" -> MP_EmissiveColor, "ao" ->
	// MP_AmbientOcclusion) are separate entries so the reverse direction is
	// unambiguous when we ever need it.
	static const TMap<FString, EMaterialProperty> Table = {
		{ TEXT("basecolor"),           MP_BaseColor           },
		{ TEXT("metallic"),            MP_Metallic            },
		{ TEXT("specular"),            MP_Specular            },
		{ TEXT("roughness"),           MP_Roughness           },
		{ TEXT("anisotropy"),          MP_Anisotropy          },
		{ TEXT("emissivecolor"),       MP_EmissiveColor       },
		{ TEXT("emissive"),            MP_EmissiveColor       },
		{ TEXT("opacity"),             MP_Opacity             },
		{ TEXT("opacitymask"),         MP_OpacityMask         },
		{ TEXT("normal"),              MP_Normal              },
		{ TEXT("tangent"),             MP_Tangent             },
		{ TEXT("worldpositionoffset"), MP_WorldPositionOffset },
		{ TEXT("subsurfacecolor"),     MP_SubsurfaceColor     },
		{ TEXT("ambientocclusion"),    MP_AmbientOcclusion    },
		{ TEXT("ao"),                  MP_AmbientOcclusion    },
		{ TEXT("refraction"),          MP_Refraction          },
		{ TEXT("pixeldepthoffset"),    MP_PixelDepthOffset    },
		{ TEXT("shadingmodel"),        MP_ShadingModel        },
		{ TEXT("customdata0"),         MP_CustomData0         },
		{ TEXT("clearcoat"),           MP_CustomData0         },
		{ TEXT("customdata1"),         MP_CustomData1         },
		{ TEXT("clearcoatroughness"),  MP_CustomData1         },
		{ TEXT("frontmaterial"),       MP_FrontMaterial       },
		{ TEXT("materialattributes"),  MP_MaterialAttributes  },
	};
	if (const EMaterialProperty* Found = Table.Find(PropertyName.ToLower()))
	{
		OutProperty = *Found;
		return true;
	}
	return false;
}

FExpressionInput* FMaterialHandlers::GetMaterialPropertyInput(
	UMaterialEditorOnlyData* EditorOnlyData,
	EMaterialProperty MatProperty)
{
	if (!EditorOnlyData) return nullptr;
	switch (MatProperty)
	{
	case MP_BaseColor:            return &EditorOnlyData->BaseColor;
	case MP_Metallic:             return &EditorOnlyData->Metallic;
	case MP_Specular:             return &EditorOnlyData->Specular;
	case MP_Roughness:            return &EditorOnlyData->Roughness;
	case MP_Anisotropy:           return &EditorOnlyData->Anisotropy;
	case MP_EmissiveColor:        return &EditorOnlyData->EmissiveColor;
	case MP_Opacity:              return &EditorOnlyData->Opacity;
	case MP_OpacityMask:          return &EditorOnlyData->OpacityMask;
	case MP_Normal:               return &EditorOnlyData->Normal;
	case MP_Tangent:              return &EditorOnlyData->Tangent;
	case MP_WorldPositionOffset:  return &EditorOnlyData->WorldPositionOffset;
	case MP_SubsurfaceColor:      return &EditorOnlyData->SubsurfaceColor;
	case MP_AmbientOcclusion:     return &EditorOnlyData->AmbientOcclusion;
	case MP_Refraction:           return &EditorOnlyData->Refraction;
	case MP_PixelDepthOffset:     return &EditorOnlyData->PixelDepthOffset;
	case MP_ShadingModel:         return &EditorOnlyData->ShadingModelFromMaterialExpression;
	default:                      return nullptr;
	}
}

TSharedPtr<FJsonValue> FMaterialHandlers::ListExpressionTypes(const TSharedPtr<FJsonObject>& Params)
{
	// T3: paged.
	MCPPagination::FPageRequest Page;
	if (auto Err = MCPPagination::ReadPageRequest(
			Params, TEXT("list_expression_types"), /*DefaultLimit*/ 100, /*MaxLimit*/ 1000, Page))
	{
		return Err;
	}

	auto Result = MCPSuccess();

	// Common material expression types
	TArray<FString> ExpressionTypes = {
		TEXT("MaterialExpressionConstant"),
		TEXT("MaterialExpressionConstant2Vector"),
		TEXT("MaterialExpressionConstant3Vector"),
		TEXT("MaterialExpressionConstant4Vector"),
		TEXT("MaterialExpressionTextureSample"),
		TEXT("MaterialExpressionTextureCoordinate"),
		TEXT("MaterialExpressionScalarParameter"),
		TEXT("MaterialExpressionVectorParameter"),
		TEXT("MaterialExpressionTextureObjectParameter"),
		TEXT("MaterialExpressionStaticSwitchParameter"),
		TEXT("MaterialExpressionAdd"),
		TEXT("MaterialExpressionMultiply"),
		TEXT("MaterialExpressionSubtract"),
		TEXT("MaterialExpressionDivide"),
		TEXT("MaterialExpressionLinearInterpolate"),
		TEXT("MaterialExpressionPower"),
		TEXT("MaterialExpressionClamp"),
		TEXT("MaterialExpressionAppendVector"),
		TEXT("MaterialExpressionComponentMask"),
		TEXT("MaterialExpressionDotProduct"),
		TEXT("MaterialExpressionCrossProduct"),
		TEXT("MaterialExpressionNormalize"),
		TEXT("MaterialExpressionOneMinus"),
		TEXT("MaterialExpressionAbs"),
		TEXT("MaterialExpressionTime"),
		TEXT("MaterialExpressionWorldPosition"),
		TEXT("MaterialExpressionVertexNormalWS"),
		TEXT("MaterialExpressionCameraPositionWS"),
		TEXT("MaterialExpressionFresnel"),
		TEXT("MaterialExpressionPanner"),
		TEXT("MaterialExpressionRotator"),
		TEXT("MaterialExpressionDesaturation"),
		TEXT("MaterialExpressionNoise"),
		TEXT("MaterialExpressionParticleColor"),
		TEXT("MaterialExpressionObjectPositionWS"),
		TEXT("MaterialExpressionActorPositionWS")
	};

	// Authored order, so this list is deliberately NOT sorted: it is a curated
	// starting point grouped by what the nodes do, and alphabetising it would
	// bury the constants under Abs.
	TArray<MCPPagination::FPageRow> Rows;
	Rows.Reserve(ExpressionTypes.Num());
	for (const FString& TypeName : ExpressionTypes)
	{
		// The class name is the page anchor: it is what add_material_node
		// accepts, and it is unique in this list.
		Rows.Add({ TypeName, MakeShared<FJsonValueString>(TypeName) });
	}

	MCPPagination::EmitPage(Page, Rows, TEXT("expressionTypes"), Result);

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FMaterialHandlers::CreateMaterial(const TSharedPtr<FJsonObject>& Params)
{
	FString Name;
	if (auto Err = RequireString(Params, TEXT("name"), Name)) return Err;

	FString PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game/Materials"));
	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));

	UE_LOG(LogMCPBridge, Log, TEXT("[UE-MCP] CreateMaterial: name=%s packagePath=%s"), *Name, *PackagePath);

	UMaterialFactoryNew* MaterialFactory = NewObject<UMaterialFactoryNew>();
	auto Created = MCPCreateAssetIdempotent<UMaterial>(Name, PackagePath, OnConflict, TEXT("Material"), MaterialFactory);
	if (Created.EarlyReturn) return Created.EarlyReturn;

	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Created.Asset, SaveError);
	const FString AssetPath = Created.Asset->GetPathName();

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("path"), AssetPath);
	Result->SetStringField(TEXT("name"), Name);
	Result->SetStringField(TEXT("packagePath"), PackagePath);
	MCPSetDeleteAssetRollback(Result, AssetPath);
	MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
	return MCPResult(Result);
}

namespace { TSharedPtr<FJsonObject> MCPPostProcessSettingsJson(const UMaterial* Material); }

TSharedPtr<FJsonValue> FMaterialHandlers::ReadMaterial(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	UMaterial* Material = LoadMaterialFromPath(AssetPath);
	if (!Material)
	{
		// #952: a MaterialInstance is a material as far as a caller is concerned.
		// It has no expression graph of its own, so answer with what it does
		// have: its lineage, its shading setup, and every parameter it resolves,
		// with the ones it overrides marked.
		UMaterialInterface* Interface = LoadAssetByPath<UMaterialInterface>(AssetPath);
		if (!Interface)
		{
			return MCPAssetLoadError(AssetPath, TEXT("MaterialInterface"));
		}

		auto InstanceResult = MCPSuccess();
		SetMaterialInterfaceIdentityFields(InstanceResult, Interface);
		InstanceResult->SetStringField(TEXT("shadingModel"), ShadingModelToString(Interface->GetShadingModels().GetFirstShadingModel()));
		InstanceResult->SetStringField(TEXT("blendMode"), StaticEnum<EBlendMode>()->GetNameStringByValue((int64)Interface->GetBlendMode()));
		InstanceResult->SetBoolField(TEXT("twoSided"), Interface->IsTwoSided());
		AddMaterialInterfaceParameters(InstanceResult, Interface);
		InstanceResult->SetArrayField(TEXT("staticSwitches"), MaterialStaticSwitchesToJson(Interface));
		// The graph lives on the base material; say so rather than returning an
		// empty expression list that reads like a material with no nodes.
		InstanceResult->SetStringField(TEXT("expressionsNote"),
			TEXT("A MaterialInstance has no expression graph. Read baseMaterialPath for the graph."));
		return MCPResult(InstanceResult);
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("name"), Material->GetName());
	Result->SetStringField(TEXT("path"), Material->GetPathName());
	Result->SetStringField(TEXT("assetType"), Material->GetClass()->GetName());
	Result->SetStringField(TEXT("shadingModel"), ShadingModelToString(Material->GetShadingModels().GetFirstShadingModel()));
	Result->SetStringField(TEXT("blendMode"), StaticEnum<EBlendMode>()->GetNameStringByValue((int64)Material->BlendMode));
	Result->SetBoolField(TEXT("twoSided"), Material->IsTwoSided());
	Result->SetStringField(TEXT("materialDomain"), StaticEnum<EMaterialDomain>()->GetNameStringByValue(Material->MaterialDomain).Replace(TEXT("MD_"), TEXT("")));
	if (Material->MaterialDomain == MD_PostProcess)
	{
		Result->SetObjectField(TEXT("postProcess"), MCPPostProcessSettingsJson(Material));
	}

	// Expressions list with details
	const TMap<UMaterialExpression*, int32> IndexByExpression = MaterialExpressionIndexMap(Material->GetExpressions());
	TArray<TSharedPtr<FJsonValue>> ExpressionsArray;
	int32 Index = 0;
	for (UMaterialExpression* Expression : Material->GetExpressions())
	{
		if (!Expression) { Index++; continue; }

		TSharedPtr<FJsonObject> ExprObj = MakeShared<FJsonObject>();
		ExprObj->SetNumberField(TEXT("index"), Index);
		ExprObj->SetStringField(TEXT("class"), Expression->GetClass()->GetName());
		ExprObj->SetStringField(TEXT("description"), Expression->GetDescription());
		ExprObj->SetNumberField(TEXT("positionX"), Expression->MaterialExpressionEditorX);
		ExprObj->SetNumberField(TEXT("positionY"), Expression->MaterialExpressionEditorY);

		// Extract parameter names for parameter expressions
		if (UMaterialExpressionScalarParameter* ScalarParam = Cast<UMaterialExpressionScalarParameter>(Expression))
		{
			ExprObj->SetStringField(TEXT("parameterName"), ScalarParam->ParameterName.ToString());
			ExprObj->SetNumberField(TEXT("defaultValue"), ScalarParam->DefaultValue);
		}
		else if (UMaterialExpressionVectorParameter* VectorParam = Cast<UMaterialExpressionVectorParameter>(Expression))
		{
			ExprObj->SetStringField(TEXT("parameterName"), VectorParam->ParameterName.ToString());
			TSharedPtr<FJsonObject> DefColor = MakeShared<FJsonObject>();
			DefColor->SetNumberField(TEXT("r"), VectorParam->DefaultValue.R);
			DefColor->SetNumberField(TEXT("g"), VectorParam->DefaultValue.G);
			DefColor->SetNumberField(TEXT("b"), VectorParam->DefaultValue.B);
			DefColor->SetNumberField(TEXT("a"), VectorParam->DefaultValue.A);
			ExprObj->SetObjectField(TEXT("defaultValue"), DefColor);
		}
		else if (UMaterialExpressionTextureSample* TexSample = Cast<UMaterialExpressionTextureSample>(Expression))
		{
			if (TexSample->Texture)
			{
				ExprObj->SetStringField(TEXT("texturePath"), TexSample->Texture->GetPathName());
			}
		}
		else if (UMaterialExpressionConstant* ConstExpr = Cast<UMaterialExpressionConstant>(Expression))
		{
			ExprObj->SetNumberField(TEXT("value"), ConstExpr->R);
		}
		else if (UMaterialExpressionConstant3Vector* Const3Expr = Cast<UMaterialExpressionConstant3Vector>(Expression))
		{
			TSharedPtr<FJsonObject> ConstColor = MakeShared<FJsonObject>();
			ConstColor->SetNumberField(TEXT("r"), Const3Expr->Constant.R);
			ConstColor->SetNumberField(TEXT("g"), Const3Expr->Constant.G);
			ConstColor->SetNumberField(TEXT("b"), Const3Expr->Constant.B);
			ConstColor->SetNumberField(TEXT("a"), Const3Expr->Constant.A);
			ExprObj->SetObjectField(TEXT("value"), ConstColor);
		}
		else if (UMaterialExpressionConstant4Vector* Const4Expr = Cast<UMaterialExpressionConstant4Vector>(Expression))
		{
			TSharedPtr<FJsonObject> ConstColor = MakeShared<FJsonObject>();
			ConstColor->SetNumberField(TEXT("r"), Const4Expr->Constant.R);
			ConstColor->SetNumberField(TEXT("g"), Const4Expr->Constant.G);
			ConstColor->SetNumberField(TEXT("b"), Const4Expr->Constant.B);
			ConstColor->SetNumberField(TEXT("a"), Const4Expr->Constant.A);
			ExprObj->SetObjectField(TEXT("value"), ConstColor);
		}

		// Expression-to-expression input connections
		const TArray<TSharedPtr<FJsonValue>> InputsArray = MaterialExpressionInputsJson(Expression, IndexByExpression);
		if (InputsArray.Num() > 0)
		{
			ExprObj->SetArrayField(TEXT("inputs"), InputsArray);
		}

		ExpressionsArray.Add(MakeShared<FJsonValueObject>(ExprObj));
		Index++;
	}
	Result->SetArrayField(TEXT("expressions"), ExpressionsArray);
	Result->SetNumberField(TEXT("expressionCount"), ExpressionsArray.Num());

	// Material input connections (which expressions are wired to which material properties)
	UMaterialEditorOnlyData* EditorOnlyData = Material->GetEditorOnlyData();
	if (EditorOnlyData)
	{
		TSharedPtr<FJsonObject> ConnectionsObj = MakeShared<FJsonObject>();

		auto DescribeConnection = [&](const FExpressionInput& Input) -> TSharedPtr<FJsonValue>
		{
			return MaterialRootConnectionJson(Input, IndexByExpression);
		};

		ConnectionsObj->SetField(TEXT("BaseColor"), DescribeConnection(EditorOnlyData->BaseColor));
		ConnectionsObj->SetField(TEXT("Metallic"), DescribeConnection(EditorOnlyData->Metallic));
		ConnectionsObj->SetField(TEXT("Specular"), DescribeConnection(EditorOnlyData->Specular));
		ConnectionsObj->SetField(TEXT("Roughness"), DescribeConnection(EditorOnlyData->Roughness));
		ConnectionsObj->SetField(TEXT("Anisotropy"), DescribeConnection(EditorOnlyData->Anisotropy));
		ConnectionsObj->SetField(TEXT("EmissiveColor"), DescribeConnection(EditorOnlyData->EmissiveColor));
		ConnectionsObj->SetField(TEXT("Opacity"), DescribeConnection(EditorOnlyData->Opacity));
		ConnectionsObj->SetField(TEXT("OpacityMask"), DescribeConnection(EditorOnlyData->OpacityMask));
		ConnectionsObj->SetField(TEXT("Normal"), DescribeConnection(EditorOnlyData->Normal));
		ConnectionsObj->SetField(TEXT("Tangent"), DescribeConnection(EditorOnlyData->Tangent));
		ConnectionsObj->SetField(TEXT("WorldPositionOffset"), DescribeConnection(EditorOnlyData->WorldPositionOffset));
		ConnectionsObj->SetField(TEXT("SubsurfaceColor"), DescribeConnection(EditorOnlyData->SubsurfaceColor));
		ConnectionsObj->SetField(TEXT("AmbientOcclusion"), DescribeConnection(EditorOnlyData->AmbientOcclusion));
		ConnectionsObj->SetField(TEXT("Refraction"), DescribeConnection(EditorOnlyData->Refraction));
		ConnectionsObj->SetField(TEXT("PixelDepthOffset"), DescribeConnection(EditorOnlyData->PixelDepthOffset));

		Result->SetObjectField(TEXT("connections"), ConnectionsObj);
	}

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FMaterialHandlers::SetMaterialShadingModel(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString ShadingModelStr;
	if (auto Err = RequireString(Params, TEXT("shadingModel"), ShadingModelStr)) return Err;

	UMaterial* Material = LoadMaterialFromPath(AssetPath);
	if (!Material)
	{
		return MCPError(FString::Printf(TEXT("Failed to load material at '%s'"), *AssetPath));
	}

	EMaterialShadingModel NewShadingModel = ParseShadingModel(ShadingModelStr);
	const EMaterialShadingModel PrevShadingModel = Material->GetShadingModels().GetFirstShadingModel();

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), Material->GetPathName());
	Result->SetStringField(TEXT("shadingModel"), ShadingModelToString(NewShadingModel));

	if (PrevShadingModel == NewShadingModel)
	{
		MCPSetExisted(Result);
		Result->SetBoolField(TEXT("updated"), false);
		return MCPResult(Result);
	}

	Material->PreEditChange(nullptr);
	Material->SetShadingModel(NewShadingModel);
	Material->PostEditChange();
	Material->MarkPackageDirty();

	MCPSetUpdated(Result);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), Material->GetPathName());
	Payload->SetStringField(TEXT("shadingModel"), ShadingModelToString(PrevShadingModel));
	MCPSetRollback(Result, TEXT("set_material_shading_model"), Payload);

	return MCPResult(Result);
}

// #299/#356: native setter for UMaterial.MaterialDomain. Required to build
// PostProcess / UI / DeferredDecal / Volume / LightFunction materials without
// dropping out to execute_python -> MaterialEditingLibrary.
namespace
{
	/** The post-process settings set_material_domain takes, by parameter and UMaterial property (#1949). */
	struct FMCPPostProcessField { const TCHAR* Param; const TCHAR* Property; };
	const FMCPPostProcessField MCPPostProcessFields[] = {
		{ TEXT("blendableLocation"), TEXT("BlendableLocation") },
		{ TEXT("blendablePriority"), TEXT("BlendablePriority") },
		{ TEXT("isBlendable"), TEXT("bIsBlendable") },
		{ TEXT("blendableOutputAlpha"), TEXT("BlendableOutputAlpha") },
		{ TEXT("enableStencilTest"), TEXT("bEnableStencilTest") },
		{ TEXT("stencilCompare"), TEXT("StencilCompare") },
		{ TEXT("stencilRefValue"), TEXT("StencilRefValue") },
	};

	/** A post-process field's current value as JSON: enums by name, bools, numbers. */
	TSharedPtr<FJsonValue> MCPPostProcessFieldValue(const UMaterial* Material, const FProperty* Prop)
	{
		const void* Value = Prop->ContainerPtrToValuePtr<void>(Material);
		if (const FBoolProperty* Bool = CastField<FBoolProperty>(Prop)) return MakeShared<FJsonValueBoolean>(Bool->GetPropertyValue(Value));
		if (const FByteProperty* Byte = CastField<FByteProperty>(Prop))
		{
			const uint8 Raw = Byte->GetPropertyValue(Value);
			if (Byte->Enum) return MakeShared<FJsonValueString>(Byte->Enum->GetNameStringByValue(Raw));
			return MakeShared<FJsonValueNumber>(Raw);
		}
		if (const FEnumProperty* Enum = CastField<FEnumProperty>(Prop))
		{
			return MakeShared<FJsonValueString>(Enum->GetEnum()->GetNameStringByValue(Enum->GetUnderlyingProperty()->GetSignedIntPropertyValue(Value)));
		}
		if (const FNumericProperty* Num = CastField<FNumericProperty>(Prop)) return MakeShared<FJsonValueNumber>(static_cast<double>(Num->GetSignedIntPropertyValue(Value)));
		FString Text;
		Prop->ExportTextItem_Direct(Text, Value, nullptr, nullptr, PPF_None);
		return MakeShared<FJsonValueString>(Text);
	}

	TSharedPtr<FJsonObject> MCPPostProcessSettingsJson(const UMaterial* Material)
	{
		TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
		for (const FMCPPostProcessField& Field : MCPPostProcessFields)
		{
			if (const FProperty* Prop = UMaterial::StaticClass()->FindPropertyByName(Field.Property))
			{
				Out->SetField(Field.Param, MCPPostProcessFieldValue(Material, Prop));
			}
		}
		return Out;
	}

	/** Write the post-process fields Params names. Enums take the name with or without its prefix. Fails before any write. */
	bool MCPApplyPostProcessFields(UMaterial* Material, const TSharedPtr<FJsonObject>& Params, TArray<FString>& OutChanged, FString& OutError)
	{
		TArray<TPair<FProperty*, FString>> Writes;
		for (const FMCPPostProcessField& Field : MCPPostProcessFields)
		{
			const TSharedPtr<FJsonValue> Raw = TryGetParam(Params, Field.Param);
			if (!Raw.IsValid() || Raw->IsNull()) continue;
			FProperty* Prop = UMaterial::StaticClass()->FindPropertyByName(Field.Property);
			if (!Prop) { OutError = FString::Printf(TEXT("This engine's UMaterial has no %s"), Field.Property); return false; }
			FString Text;
			if (Raw->Type == EJson::Boolean) Text = Raw->AsBool() ? TEXT("True") : TEXT("False");
			else if (Raw->Type == EJson::Number) Text = FString::Printf(TEXT("%d"), static_cast<int32>(Raw->AsNumber()));
			else Text = Raw->AsString();
			UEnum* Enum = nullptr;
			if (const FByteProperty* Byte = CastField<FByteProperty>(Prop)) Enum = Byte->Enum;
			else if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(Prop)) Enum = EnumProp->GetEnum();
			if (Enum)
			{
				int64 Value = Enum->GetValueByNameString(Text);
				if (Value == INDEX_NONE)
				{
					// BL_SceneColorBeforeDOF or SceneColorBeforeDOF; MSC_Less or Less.
					for (int32 i = 0; i < Enum->NumEnums() - 1; ++i)
					{
						const FString Short = Enum->GetNameStringByIndex(i);
						int32 Underscore = INDEX_NONE;
						if (Short.FindChar(TEXT('_'), Underscore) && Short.Mid(Underscore + 1).Equals(Text, ESearchCase::IgnoreCase)) { Value = Enum->GetValueByIndex(i); break; }
					}
				}
				if (Value == INDEX_NONE)
				{
					TArray<FString> Names;
					for (int32 i = 0; i < Enum->NumEnums() - 1; ++i) Names.Add(Enum->GetNameStringByIndex(i));
					OutError = FString::Printf(TEXT("%s '%s' is not one of %s"), Field.Param, *Text, *FString::Join(Names, TEXT(", ")));
					return false;
				}
				Text = Enum->GetNameStringByValue(Value);
			}
			else if (Field.Param == FString(TEXT("stencilRefValue")) && (Raw->Type != EJson::Number || Raw->AsNumber() < 0 || Raw->AsNumber() > 255))
			{
				OutError = TEXT("stencilRefValue must be an integer 0-255");
				return false;
			}
			Writes.Add({ Prop, Text });
			OutChanged.Add(Field.Param);
		}
		for (const TPair<FProperty*, FString>& Write : Writes)
		{
			Write.Key->ImportText_InContainer(*Write.Value, Material, Material, PPF_None);
		}
		return true;
	}
}

TSharedPtr<FJsonValue> FMaterialHandlers::SetMaterialDomain(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	// #1949: the post-process settings ride along; with only those, the domain is left as it is.
	// Read before the load, so a material that does not load still answers for every parameter.
	bool bAnyPostProcess = false;
	for (const FMCPPostProcessField& Field : MCPPostProcessFields) bAnyPostProcess |= HasParam(Params, Field.Param);
	FString DomainStr;
	if (!bAnyPostProcess || HasParam(Params, TEXT("materialDomain")))
	{
		if (auto Err = RequireString(Params, TEXT("materialDomain"), DomainStr)) return Err;
	}

	UMaterial* Material = LoadMaterialFromPath(AssetPath);
	if (!Material)
	{
		return MCPError(FString::Printf(TEXT("Failed to load material at '%s'"), *AssetPath));
	}

	if (bAnyPostProcess)
	{
		const TSharedPtr<FJsonObject> Before = MCPPostProcessSettingsJson(Material);
		const EMaterialDomain BeforeDomain = Material->MaterialDomain;
		TArray<FString> Changed;
		FString Error;
		Material->PreEditChange(nullptr);
		if (!DomainStr.IsEmpty())
		{
			const UEnum* DomainEnum = StaticEnum<EMaterialDomain>();
			int64 Value = DomainEnum->GetValueByNameString(DomainStr);
			if (Value == INDEX_NONE) Value = DomainEnum->GetValueByNameString(TEXT("MD_") + DomainStr);
			if (Value == INDEX_NONE)
			{
				Material->PostEditChange();
				return MCPError(FString::Printf(TEXT("Unknown material domain: '%s'. Use Surface, DeferredDecal, LightFunction, Volume, PostProcess, UI, or RuntimeVirtualTexture."), *DomainStr));
			}
			Material->MaterialDomain = static_cast<EMaterialDomain>(Value);
		}
		const bool bOk = MCPApplyPostProcessFields(Material, Params, Changed, Error);
		Material->PostEditChange();
		if (!bOk)
		{
			Material->MaterialDomain = BeforeDomain;
			return MCPError(Error);
		}
		Material->MarkPackageDirty();
		auto Result = MCPSuccess();
		MCPSetUpdated(Result);
		Result->SetStringField(TEXT("path"), Material->GetPathName());
		Result->SetStringField(TEXT("materialDomain"), StaticEnum<EMaterialDomain>()->GetNameStringByValue(Material->MaterialDomain).Replace(TEXT("MD_"), TEXT("")));
		Result->SetObjectField(TEXT("postProcess"), MCPPostProcessSettingsJson(Material));
		TArray<TSharedPtr<FJsonValue>> ChangedJson;
		for (const FString& C : Changed) ChangedJson.Add(MakeShared<FJsonValueString>(C));
		Result->SetArrayField(TEXT("changed"), ChangedJson);
		if (Material->MaterialDomain != MD_PostProcess)
		{
			Result->SetStringField(TEXT("note"), TEXT("These settings take effect only in the PostProcess domain."));
		}
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), Material->GetPathName());
		Payload->SetStringField(TEXT("materialDomain"), StaticEnum<EMaterialDomain>()->GetNameStringByValue(BeforeDomain).Replace(TEXT("MD_"), TEXT("")));
		for (const auto& Pair : Before->Values) Payload->SetField(Pair.Key, Pair.Value);
		MCPSetRollback(Result, TEXT("set_material_domain"), Payload);
		return MCPResult(Result);
	}

	const FString N = DomainStr;
	EMaterialDomain NewDomain = MD_Surface;
	if      (N.Equals(TEXT("Surface"),           ESearchCase::IgnoreCase) || N.Equals(TEXT("MD_Surface"),           ESearchCase::IgnoreCase)) NewDomain = MD_Surface;
	else if (N.Equals(TEXT("DeferredDecal"),     ESearchCase::IgnoreCase) || N.Equals(TEXT("MD_DeferredDecal"),     ESearchCase::IgnoreCase)) NewDomain = MD_DeferredDecal;
	else if (N.Equals(TEXT("LightFunction"),     ESearchCase::IgnoreCase) || N.Equals(TEXT("MD_LightFunction"),     ESearchCase::IgnoreCase)) NewDomain = MD_LightFunction;
	else if (N.Equals(TEXT("Volume"),            ESearchCase::IgnoreCase) || N.Equals(TEXT("MD_Volume"),            ESearchCase::IgnoreCase)) NewDomain = MD_Volume;
	else if (N.Equals(TEXT("PostProcess"),       ESearchCase::IgnoreCase) || N.Equals(TEXT("MD_PostProcess"),       ESearchCase::IgnoreCase)) NewDomain = MD_PostProcess;
	else if (N.Equals(TEXT("UI"),                ESearchCase::IgnoreCase) || N.Equals(TEXT("MD_UI"),                ESearchCase::IgnoreCase)) NewDomain = MD_UI;
	else if (N.Equals(TEXT("RuntimeVirtualTexture"), ESearchCase::IgnoreCase) || N.Equals(TEXT("MD_RuntimeVirtualTexture"), ESearchCase::IgnoreCase)) NewDomain = MD_RuntimeVirtualTexture;
	else
	{
		return MCPError(FString::Printf(
			TEXT("Unknown material domain: '%s'. Use Surface, DeferredDecal, LightFunction, Volume, PostProcess, UI, or RuntimeVirtualTexture."),
			*DomainStr));
	}

	const EMaterialDomain PrevDomain = Material->MaterialDomain;

	auto DomainName = [](EMaterialDomain D) -> FString
	{
		switch (D)
		{
		case MD_Surface:                return TEXT("Surface");
		case MD_DeferredDecal:          return TEXT("DeferredDecal");
		case MD_LightFunction:          return TEXT("LightFunction");
		case MD_Volume:                 return TEXT("Volume");
		case MD_PostProcess:            return TEXT("PostProcess");
		case MD_UI:                     return TEXT("UI");
		case MD_RuntimeVirtualTexture:  return TEXT("RuntimeVirtualTexture");
		default:                        return TEXT("Surface");
		}
	};

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), Material->GetPathName());
	Result->SetStringField(TEXT("materialDomain"), DomainName(NewDomain));

	if (PrevDomain == NewDomain)
	{
		MCPSetExisted(Result);
		Result->SetBoolField(TEXT("updated"), false);
		return MCPResult(Result);
	}

	Material->PreEditChange(nullptr);
	Material->MaterialDomain = NewDomain;
	Material->PostEditChange();
	Material->MarkPackageDirty();

	MCPSetUpdated(Result);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), Material->GetPathName());
	Payload->SetStringField(TEXT("materialDomain"), DomainName(PrevDomain));
	MCPSetRollback(Result, TEXT("set_material_domain"), Payload);

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FMaterialHandlers::SetMaterialBlendMode(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString BlendModeStr;
	if (auto Err = RequireString(Params, TEXT("blendMode"), BlendModeStr)) return Err;

	UMaterial* Material = LoadMaterialFromPath(AssetPath);
	if (!Material)
	{
		return MCPError(FString::Printf(TEXT("Failed to load material at '%s'"), *AssetPath));
	}

	EBlendMode NewBlendMode = BLEND_Opaque;
	if (BlendModeStr.Equals(TEXT("Opaque"), ESearchCase::IgnoreCase)) NewBlendMode = BLEND_Opaque;
	else if (BlendModeStr.Equals(TEXT("Masked"), ESearchCase::IgnoreCase)) NewBlendMode = BLEND_Masked;
	else if (BlendModeStr.Equals(TEXT("Translucent"), ESearchCase::IgnoreCase)) NewBlendMode = BLEND_Translucent;
	else if (BlendModeStr.Equals(TEXT("Additive"), ESearchCase::IgnoreCase)) NewBlendMode = BLEND_Additive;
	else if (BlendModeStr.Equals(TEXT("Modulate"), ESearchCase::IgnoreCase)) NewBlendMode = BLEND_Modulate;
	else if (BlendModeStr.Equals(TEXT("AlphaComposite"), ESearchCase::IgnoreCase)) NewBlendMode = BLEND_AlphaComposite;
	else if (BlendModeStr.Equals(TEXT("AlphaHoldout"), ESearchCase::IgnoreCase)) NewBlendMode = BLEND_AlphaHoldout;
	else
	{
		return MCPError(FString::Printf(TEXT("Unknown blend mode: '%s'. Use Opaque, Masked, Translucent, Additive, Modulate, AlphaComposite, or AlphaHoldout"), *BlendModeStr));
	}

	const EBlendMode PrevBlendMode = Material->BlendMode;
	FString PrevBlendModeStr;
	switch (PrevBlendMode)
	{
	case BLEND_Opaque: PrevBlendModeStr = TEXT("Opaque"); break;
	case BLEND_Masked: PrevBlendModeStr = TEXT("Masked"); break;
	case BLEND_Translucent: PrevBlendModeStr = TEXT("Translucent"); break;
	case BLEND_Additive: PrevBlendModeStr = TEXT("Additive"); break;
	case BLEND_Modulate: PrevBlendModeStr = TEXT("Modulate"); break;
	case BLEND_AlphaComposite: PrevBlendModeStr = TEXT("AlphaComposite"); break;
	case BLEND_AlphaHoldout: PrevBlendModeStr = TEXT("AlphaHoldout"); break;
	default: PrevBlendModeStr = TEXT("Opaque"); break;
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), Material->GetPathName());
	Result->SetStringField(TEXT("blendMode"), BlendModeStr);

	if (PrevBlendMode == NewBlendMode)
	{
		MCPSetExisted(Result);
		Result->SetBoolField(TEXT("updated"), false);
		return MCPResult(Result);
	}

	Material->PreEditChange(nullptr);
	Material->BlendMode = NewBlendMode;
	Material->PostEditChange();
	Material->MarkPackageDirty();

	MCPSetUpdated(Result);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), Material->GetPathName());
	Payload->SetStringField(TEXT("blendMode"), PrevBlendModeStr);
	MCPSetRollback(Result, TEXT("set_material_blend_mode"), Payload);

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FMaterialHandlers::SetMaterialBaseColor(const TSharedPtr<FJsonObject>& Params)
{
	// 'path' is the spec's alias, renamed to assetPath before this runs.
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	const TSharedPtr<FJsonObject>* ColorObj = nullptr;
	if (!TryGetObjectParam(Params, TEXT("color"), ColorObj))
	{
		return MCPError(TEXT("Missing 'color' parameter (object with r,g,b,a)"));
	}

	double R = 1.0, G = 1.0, B = 1.0, A = 1.0;
	(*ColorObj)->TryGetNumberField(TEXT("r"), R);
	(*ColorObj)->TryGetNumberField(TEXT("g"), G);
	(*ColorObj)->TryGetNumberField(TEXT("b"), B);
	(*ColorObj)->TryGetNumberField(TEXT("a"), A);

	UMaterial* Material = LoadMaterialFromPath(AssetPath);
	if (!Material)
	{
		return MCPError(FString::Printf(TEXT("Failed to load material at '%s'"), *AssetPath));
	}

	// This adds a new Constant3Vector expression each call (not natural-key
	// idempotent). Caller should use set_material_parameter with a named
	// scalar/vector parameter for true idempotency.
	Material->PreEditChange(nullptr);

	// Create a Constant3Vector expression for the base color
	UMaterialExpressionConstant3Vector* ColorExpression = NewObject<UMaterialExpressionConstant3Vector>(Material);
	ColorExpression->Constant = FLinearColor(R, G, B, A);

	// Add expression to material
	Material->GetExpressionCollection().AddExpression(ColorExpression);

	// Connect to base color input (guarded: GetEditorOnlyData can return null
	// on unsupported material domains, which would otherwise null-deref here).
	// Whatever BaseColor carried is overwritten, so read it out first.
	UMaterialExpression* PreviousBaseColor = nullptr;
	int32 PreviousBaseColorOutputIndex = 0;
	if (UMaterialEditorOnlyData* EOD = Material->GetEditorOnlyData())
	{
		PreviousBaseColor = EOD->BaseColor.Expression;
		PreviousBaseColorOutputIndex = EOD->BaseColor.OutputIndex;
		EOD->BaseColor.Connect(0, ColorExpression);
	}

	Material->PostEditChange();
	Material->MarkPackageDirty();

	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	TSharedPtr<FJsonObject> ColorResult = MakeShared<FJsonObject>();
	ColorResult->SetNumberField(TEXT("r"), R);
	ColorResult->SetNumberField(TEXT("g"), G);
	ColorResult->SetNumberField(TEXT("b"), B);
	ColorResult->SetNumberField(TEXT("a"), A);
	Result->SetObjectField(TEXT("color"), ColorResult);
	Result->SetStringField(TEXT("path"), Material->GetPathName());
	Result->SetStringField(TEXT("expressionName"), ColorExpression->GetName());

	// Rollback: delete the Constant3Vector this call created. That handler also
	// clears every input referencing it, so BaseColor goes back to unconnected -
	// the previous state only when BaseColor was unconnected to begin with.
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("materialPath"), Material->GetPathName());
	Payload->SetStringField(TEXT("expressionName"), ColorExpression->GetName());
	MCPSetRollback(Result, TEXT("delete_material_expression"), Payload);
	Result->SetBoolField(TEXT("rollbackLossy"), PreviousBaseColor != nullptr);
	if (PreviousBaseColor)
	{
		Result->SetStringField(TEXT("previousBaseColorExpression"), PreviousBaseColor->GetName());
		Result->SetNumberField(TEXT("previousBaseColorOutputIndex"), PreviousBaseColorOutputIndex);
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("Deleting the constant removes what this call added and leaves BaseColor unconnected. It does NOT restore the connection this call overwrote: '%s' output %d was wired into BaseColor before. Rewire it with connect_to_material_property expressionName='%s' property='BaseColor' outputName='%d'."),
			*PreviousBaseColor->GetName(), PreviousBaseColorOutputIndex,
			*PreviousBaseColor->GetName(), PreviousBaseColorOutputIndex));
	}

	return MCPResult(Result);
}

void FMaterialHandlers::ApplyExpressionSpec(UMaterialExpression* Expression, const TSharedPtr<FJsonObject>& Spec)
{
	if (!Expression || !Spec.IsValid()) return;

	FString ExpressionName;
	if (TryGetStringParam(Spec, TEXT("name"), ExpressionName))
	{
		Expression->Desc = ExpressionName;
	}

	// Set parameter name for parameter expressions (#318 sub-item: previously
	// TextureSampleParameter2D was silently dropped because the cast targeted
	// TextureObjectParameter; route through the common UMaterialExpressionParameter
	// base class so every Parameter subclass is covered uniformly).
	FString ParameterName;
	if (TryGetStringParam(Spec, TEXT("parameterName"), ParameterName))
	{
		if (UMaterialExpressionParameter* AsParameter = Cast<UMaterialExpressionParameter>(Expression))
		{
			AsParameter->ParameterName = FName(*ParameterName);
		}
		else if (UMaterialExpressionTextureSampleParameter* AsTextureSampleParam = Cast<UMaterialExpressionTextureSampleParameter>(Expression))
		{
			AsTextureSampleParam->ParameterName = FName(*ParameterName);
		}
		else if (UMaterialExpressionTextureObjectParameter* TexParam = Cast<UMaterialExpressionTextureObjectParameter>(Expression))
		{
			TexParam->ParameterName = FName(*ParameterName);
		}
		// If name not set via Desc, use parameterName as the description too
		if (Expression->Desc.IsEmpty())
		{
			Expression->Desc = ParameterName;
		}
	}

	// #318: Group/SortPriority on parameter expressions, default value on
	// scalar/vector parameters, Constant on Constant3Vector, and channel
	// flags on ComponentMask. Without these the corresponding parameter
	// authoring workflows had to fall back to MaterialEditingLibrary.
	FString GroupName;
	if (TryGetStringParam(Spec, TEXT("group"), GroupName))
	{
		if (UMaterialExpressionParameter* AsParameter = Cast<UMaterialExpressionParameter>(Expression))
		{
			AsParameter->Group = FName(*GroupName);
		}
		else if (UMaterialExpressionTextureSampleParameter* AsTextureSampleParam = Cast<UMaterialExpressionTextureSampleParameter>(Expression))
		{
			AsTextureSampleParam->Group = FName(*GroupName);
		}
	}
	double SortPriority = 0.0;
	if (TryGetNumberParam(Spec, TEXT("sortPriority"), SortPriority))
	{
		if (UMaterialExpressionParameter* AsParameter = Cast<UMaterialExpressionParameter>(Expression))
		{
			AsParameter->SortPriority = static_cast<int32>(SortPriority);
		}
	}

	if (UMaterialExpressionScalarParameter* ScalarParam = Cast<UMaterialExpressionScalarParameter>(Expression))
	{
		double DefaultValue = 0.0;
		if (TryGetNumberParam(Spec, TEXT("defaultValue"), DefaultValue))
		{
			ScalarParam->DefaultValue = static_cast<float>(DefaultValue);
		}
	}
	else if (UMaterialExpressionVectorParameter* VectorParam = Cast<UMaterialExpressionVectorParameter>(Expression))
	{
		FLinearColor Col = VectorParam->DefaultValue;
		if (TryParseMaterialColorField(Spec, TEXT("defaultValue"), Col))
		{
			VectorParam->DefaultValue = Col;
		}
	}

	// Constant3Vector/Constant4Vector take value, else defaultValue, in any colour
	// shape TryParseMaterialColorField reads (#444, #952).
	if (UMaterialExpressionConstant3Vector* Const3 = Cast<UMaterialExpressionConstant3Vector>(Expression))
	{
		FLinearColor Col = Const3->Constant;
		if (TryParseMaterialColorField(Spec, TEXT("value"), Col))
		{
			Const3->Constant = Col;
		}
		else if (TryParseMaterialColorField(Spec, TEXT("defaultValue"), Col))
		{
			Const3->Constant = Col;
		}
	}
	if (UMaterialExpressionConstant4Vector* Const4 = Cast<UMaterialExpressionConstant4Vector>(Expression))
	{
		FLinearColor Col = Const4->Constant;
		if (TryParseMaterialColorField(Spec, TEXT("value"), Col))
		{
			Const4->Constant = Col;
		}
		else if (TryParseMaterialColorField(Spec, TEXT("defaultValue"), Col))
		{
			Const4->Constant = Col;
		}
	}
	if (UMaterialExpressionConstant* Const1 = Cast<UMaterialExpressionConstant>(Expression))
	{
		double Scalar = 0.0;
		if (TryGetNumberParam(Spec, TEXT("value"), Scalar))
		{
			Const1->R = static_cast<float>(Scalar);
		}
	}
	if (UMaterialExpressionConstant2Vector* Const2 = Cast<UMaterialExpressionConstant2Vector>(Expression))
	{
		const TSharedPtr<FJsonObject>* Vec2 = nullptr;
		if (TryGetObjectParam(Spec, TEXT("value"), Vec2) && Vec2 && (*Vec2).IsValid())
		{
			double X = 0.0, Y = 0.0;
			(*Vec2)->TryGetNumberField(TEXT("r"), X); (*Vec2)->TryGetNumberField(TEXT("x"), X);
			(*Vec2)->TryGetNumberField(TEXT("g"), Y); (*Vec2)->TryGetNumberField(TEXT("y"), Y);
			Const2->R = static_cast<float>(X);
			Const2->G = static_cast<float>(Y);
		}
	}

	// ComponentMask: channels object {r,g,b,a} → bool flags on the node.
	if (UMaterialExpressionComponentMask* Mask = Cast<UMaterialExpressionComponentMask>(Expression))
	{
		const TSharedPtr<FJsonObject>* Channels = nullptr;
		if (TryGetObjectParam(Spec, TEXT("channels"), Channels) && Channels && (*Channels).IsValid())
		{
			bool BR = false, BG = false, BB = false, BA = false;
			(*Channels)->TryGetBoolField(TEXT("r"), BR);
			(*Channels)->TryGetBoolField(TEXT("g"), BG);
			(*Channels)->TryGetBoolField(TEXT("b"), BB);
			(*Channels)->TryGetBoolField(TEXT("a"), BA);
			Mask->R = BR; Mask->G = BG; Mask->B = BB; Mask->A = BA;
		}
	}
}

TSharedPtr<FJsonValue> FMaterialHandlers::AddMaterialExpression(const TSharedPtr<FJsonObject>& Params)
{
	// 'path' and 'assetPath' are the spec's aliases, renamed to materialPath before this runs.
	FString MaterialPath;
	if (auto Err = RequireString(Params, TEXT("materialPath"), MaterialPath)) return Err;

	FString ExpressionType;
	if (auto Err = RequireString(Params, TEXT("expressionType"), ExpressionType)) return Err;
	// Read on the new node, after the load; which ones apply depends on its class.
	MCPReadParamsAhead(Params, { TEXT("name"), TEXT("parameterName"), TEXT("group"), TEXT("sortPriority"),
		TEXT("defaultValue"), TEXT("value"), TEXT("channels"), TEXT("positionX"), TEXT("positionY") });
	const TSharedPtr<FJsonObject>* Properties = nullptr;
	const bool bHasProperties = TryGetObjectParam(Params, TEXT("properties"), Properties) && Properties;

	UMaterial* Material = LoadMaterialFromPath(MaterialPath);
	if (!Material)
	{
		return MCPError(FString::Printf(TEXT("Failed to load material at '%s'"), *MaterialPath));
	}

	UClass* ExpressionClass = ResolveExpressionClass(ExpressionType);
	// #2277: several nodes the palette lists, DitherTemporalAA among them, are
	// engine Material Functions rather than expression classes. An unknown type
	// that names one becomes a Material Function Call to it, as the palette does.
	UMaterialFunctionInterface* PaletteFunction = nullptr;
	if (!ExpressionClass)
	{
		FString FunctionName = ExpressionType.TrimStartAndEnd();
		FunctionName.RemoveFromStart(TEXT("MaterialExpression"));
		if (FunctionName.StartsWith(TEXT("/")))
		{
			PaletteFunction = LoadObject<UMaterialFunctionInterface>(nullptr, *FunctionName);
		}
		else if (!FunctionName.IsEmpty())
		{
			IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
			FARFilter Filter;
			Filter.PackagePaths.Add(FName(TEXT("/Engine/Functions")));
			Filter.bRecursivePaths = true;
			Filter.ClassPaths.Add(UMaterialFunction::StaticClass()->GetClassPathName());
			TArray<FAssetData> Found;
			AssetRegistry.GetAssets(Filter, Found);
			for (const FAssetData& Asset : Found)
			{
				if (Asset.AssetName.ToString().Equals(FunctionName, ESearchCase::IgnoreCase))
				{
					PaletteFunction = Cast<UMaterialFunctionInterface>(Asset.GetAsset());
					break;
				}
			}
		}
		if (!PaletteFunction)
		{
			return MCPError(FString::Printf(TEXT("Unknown expression type: '%s'. It is neither an expression class nor an engine Material Function under /Engine/Functions; list_expression_types lists the classes, and a Material Function asset path is accepted too."), *ExpressionType));
		}
		ExpressionClass = UMaterialExpressionMaterialFunctionCall::StaticClass();
	}

	Material->PreEditChange(nullptr);

	UMaterialExpression* NewExpression = NewObject<UMaterialExpression>(Material, ExpressionClass);
	Material->GetExpressionCollection().AddExpression(NewExpression);
	if (PaletteFunction)
	{
		Cast<UMaterialExpressionMaterialFunctionCall>(NewExpression)->SetMaterialFunction(PaletteFunction);
	}

	ApplyExpressionSpec(NewExpression, Params);

	// #1461: per-node constants in the same call. A bad one removes the node again.
	if (bHasProperties)
	{
		FString PropError;
		if (!ApplyExpressionProperties(NewExpression, *Properties, PropError))
		{
			UMaterialEditingLibrary::DeleteMaterialExpression(Material, NewExpression);
			Material->PostEditChange();
			return MCPError(FString::Printf(TEXT("%s. Nothing was added."), *PropError));
		}
	}

	// Set position
	double PosX = 0, PosY = 0;
	if (TryGetNumberParam(Params, TEXT("positionX"), PosX))
	{
		NewExpression->MaterialExpressionEditorX = static_cast<int32>(PosX);
	}
	if (TryGetNumberParam(Params, TEXT("positionY"), PosY))
	{
		NewExpression->MaterialExpressionEditorY = static_cast<int32>(PosY);
	}

	Material->PostEditChange();

	// Save the package so subsequent list/connect calls see the expression
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Material, SaveError);

	// The node's position, as expressionIndex: the key and type set_expression_value,
	// set_custom_expression and read_graph take it under. nodeId is the same index as text.
	const int32 NodeIndex = Material->GetExpressions().IndexOfByKey(NewExpression);

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("expressionType"), ExpressionType);
	Result->SetStringField(TEXT("expressionClass"), NewExpression->GetClass()->GetName());
	if (PaletteFunction) Result->SetStringField(TEXT("materialFunction"), PaletteFunction->GetPathName());
	Result->SetNumberField(TEXT("expressionIndex"), NodeIndex);
	Result->SetStringField(TEXT("nodeId"), FString::FromInt(NodeIndex));
	Result->SetStringField(TEXT("description"), NewExpression->GetDescription());
	Result->SetStringField(TEXT("materialPath"), Material->GetPathName());
	Result->SetNumberField(TEXT("expressionCount"), Material->GetExpressions().Num());

	// Rollback: remove the expression this call added. delete_material_expression
	// REQUIRES expressionName - a payload carrying only nodeId was rejected with
	// "Missing required parameter 'expressionName'", so every rollback this
	// handler emitted failed on replay. The engine-assigned name is what
	// FindExpressionByName resolves and is unique inside the material, and it
	// is the ONLY key the payload carries: delete_material_expression reads no
	// nodeId, and a key the target ignores reads like an address that works.
	// nodeId stays on the RESULT, where callers do read it back.
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("materialPath"), Material->GetPathName());
	Payload->SetStringField(TEXT("expressionName"), NewExpression->GetName());
	MCPSetRollback(Result, TEXT("delete_material_expression"), Payload);
	Result->SetStringField(TEXT("expressionName"), NewExpression->GetName());
	Result->SetBoolField(TEXT("rollbackLossy"), false);
	MCPNoteSaveOutcome(Result, Material->GetPathName(), bSaved, SaveError);

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FMaterialHandlers::ListMaterialExpressions(const TSharedPtr<FJsonObject>& Params)
{
	return ListMaterialExpressionsInternal(
		Params,
		TEXT("list_material_expressions"),
		OptionalBool(Params, TEXT("includeInputs"), false),
		/*bIncludeRootConnections*/ false);
}

TSharedPtr<FJsonValue> FMaterialHandlers::ReadMaterialGraph(const TSharedPtr<FJsonObject>& Params)
{
	// #1083/#1115: reads stored expressions and root inputs directly.
	// Never creates, rebuilds, Modifies or dirties a UMaterialGraph.
	return ListMaterialExpressionsInternal(
		Params,
		TEXT("read_material_graph"),
		/*bIncludeInputs*/ true,
		/*bIncludeRootConnections*/ true);
}

TSharedPtr<FJsonValue> FMaterialHandlers::ListMaterialExpressionsInternal(
	const TSharedPtr<FJsonObject>& Params,
	const TCHAR* ActionName,
	bool bIncludeInputs,
	bool bIncludeRootConnections)
{
	// The registry resolves the path and assetPath aliases to materialPath.
	FString MaterialPath;
	if (auto Err = RequireString(Params, TEXT("materialPath"), MaterialPath)) return Err;

	// read_graph only: one node and the sources it reads from, no paging.
	int32 SingleIndex = INDEX_NONE;
	const bool bSingle = bIncludeRootConnections && TryGetNumberParam(Params, TEXT("expressionIndex"), SingleIndex);

	// T3: paged. A production master material carries several hundred nodes.
	// ActionName is the cursor identity, so list and read_graph cursors do not
	// cross. includeInputs changes row payload, not rows, so it stays out of the key.
	// The page is read even for a single node, so cursor and limit are always
	// read (#1057); only a paged read can be refused for them.
	MCPPagination::FPageRequest Page;
	TSharedPtr<FJsonValue> PageError = MCPPagination::ReadPageRequest(
		Params,
		FString::Printf(TEXT("%s|materialPath=%s"), ActionName, *MaterialPath),
		/*DefaultLimit*/ 200, /*MaxLimit*/ 2000, Page);
	if (!bSingle && PageError.IsValid())
	{
		return PageError;
	}

	UMaterial* Material = LoadMaterialFromPath(MaterialPath);
	if (!Material)
	{
		if (UMaterialInterface* Interface = LoadAssetByPath<UMaterialInterface>(MaterialPath))
		{
			if (Cast<UMaterialInstance>(Interface))
			{
				return MCPError(TEXT("A MaterialInstance has no expression graph. Read baseMaterialPath for the graph."));
			}
		}
		return MCPError(FString::Printf(TEXT("Failed to load material at '%s'"), *MaterialPath));
	}

	const TConstArrayView<TObjectPtr<UMaterialExpression>> Expressions = Material->GetExpressions();
	TMap<UMaterialExpression*, int32> IndexByExpression;
	if (bIncludeInputs || bIncludeRootConnections)
	{
		IndexByExpression = MaterialExpressionIndexMap(Expressions);
	}

	if (bSingle)
	{
		if (SingleIndex < 0 || SingleIndex >= Expressions.Num())
		{
			return MCPError(FString::Printf(
				TEXT("Expression index %d out of range (0-%d). material(list_expressions) reports each node's index as nodeId."),
				SingleIndex, Expressions.Num() - 1));
		}
		UMaterialExpression* Expression = Expressions[SingleIndex];
		if (!Expression)
		{
			return MCPError(FString::Printf(TEXT("Expression index %d is an empty slot"), SingleIndex));
		}

		// Each distinct source once, in the order its first input names it.
		TArray<TSharedPtr<FJsonValue>> Sources;
		TSet<UMaterialExpression*> Seen;
		for (int32 InputIdx = 0; ; ++InputIdx)
		{
			FExpressionInput* Input = Expression->GetInput(InputIdx);
			if (!Input) break;
			UMaterialExpression* Source = Input->Expression;
			if (!Source || Seen.Contains(Source)) continue;
			Seen.Add(Source);
			const int32* SourceIdx = IndexByExpression.Find(Source);
			if (!SourceIdx) continue;
			Sources.Add(MakeShared<FJsonValueObject>(
				MaterialExpressionRowJson(Source, *SourceIdx, /*bIncludeInputs*/ false, IndexByExpression)));
		}

		auto Result = MCPSuccess();
		Result->SetStringField(TEXT("materialPath"), Material->GetPathName());
		Result->SetNumberField(TEXT("expressionIndex"), SingleIndex);
		Result->SetObjectField(TEXT("expression"),
			MaterialExpressionRowJson(Expression, SingleIndex, /*bIncludeInputs*/ true, IndexByExpression));
		Result->SetArrayField(TEXT("sources"), Sources);
		return MCPResult(Result);
	}

	TArray<MCPPagination::FPageRow> Rows;
	for (int32 i = 0; i < Expressions.Num(); i++)
	{
		UMaterialExpression* Expression = Expressions[i];
		if (!Expression) continue;

		// The expression's OBJECT PATH is the page anchor, not its nodeId:
		// nodeId is the index into GetExpressions(), which every insertion and
		// deletion renumbers, and an index is exactly what a cursor must not
		// resume on. nodeId is still reported, and is still the addressing
		// scheme the other material actions take, because it is computed here
		// over the whole enumeration rather than over the page.
		Rows.Add({ Expression->GetPathName(), MakeShared<FJsonValueObject>(
			MaterialExpressionRowJson(Expression, i, bIncludeInputs, IndexByExpression)) });
	}
	// GetExpressions() is the material's own stored order, which nodeId indexes
	// into, so the rows are deliberately NOT sorted: reordering them would
	// leave the reported nodeIds out of step with the sequence they name.

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("materialPath"), Material->GetPathName());
	MCPPagination::EmitPage(Page, Rows, TEXT("expressions"), Result);

	if (bIncludeRootConnections)
	{
		Result->SetObjectField(TEXT("connections"), MaterialRootConnectionsJson(Material, IndexByExpression));
	}

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FMaterialHandlers::ListMaterialParameters(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	UMaterial* Material = LoadMaterialFromPath(AssetPath);
	if (!Material)
	{
		// #952: on a MaterialInstance report the resolved value of every
		// parameter, the parent's value, and which ones this instance overrides,
		// so a write can be verified without an execute_python round trip.
		UMaterialInterface* Interface = LoadAssetByPath<UMaterialInterface>(AssetPath);
		if (!Interface)
		{
			return MCPAssetLoadError(AssetPath, TEXT("MaterialInterface"));
		}

		auto InstanceResult = MCPSuccess();
		SetMaterialInterfaceIdentityFields(InstanceResult, Interface);
		AddMaterialInterfaceParameters(InstanceResult, Interface);
		InstanceResult->SetArrayField(TEXT("staticSwitches"), MaterialStaticSwitchesToJson(Interface));
		return MCPResult(InstanceResult);
	}

	TArray<TSharedPtr<FJsonValue>> ScalarParams;
	TArray<TSharedPtr<FJsonValue>> VectorParams;
	TArray<TSharedPtr<FJsonValue>> TextureParams;

	for (UMaterialExpression* Expression : Material->GetExpressions())
	{
		if (!Expression) continue;

		if (UMaterialExpressionScalarParameter* ScalarParam = Cast<UMaterialExpressionScalarParameter>(Expression))
		{
			TSharedPtr<FJsonObject> ParamObj = MakeShared<FJsonObject>();
			ParamObj->SetStringField(TEXT("name"), ScalarParam->ParameterName.ToString());
			ParamObj->SetNumberField(TEXT("defaultValue"), ScalarParam->DefaultValue);
			ScalarParams.Add(MakeShared<FJsonValueObject>(ParamObj));
		}
		else if (UMaterialExpressionVectorParameter* VectorParam = Cast<UMaterialExpressionVectorParameter>(Expression))
		{
			TSharedPtr<FJsonObject> ParamObj = MakeShared<FJsonObject>();
			ParamObj->SetStringField(TEXT("name"), VectorParam->ParameterName.ToString());

			TSharedPtr<FJsonObject> DefaultColor = MakeShared<FJsonObject>();
			DefaultColor->SetNumberField(TEXT("r"), VectorParam->DefaultValue.R);
			DefaultColor->SetNumberField(TEXT("g"), VectorParam->DefaultValue.G);
			DefaultColor->SetNumberField(TEXT("b"), VectorParam->DefaultValue.B);
			DefaultColor->SetNumberField(TEXT("a"), VectorParam->DefaultValue.A);
			ParamObj->SetObjectField(TEXT("defaultValue"), DefaultColor);

			VectorParams.Add(MakeShared<FJsonValueObject>(ParamObj));
		}
		else if (UMaterialExpressionTextureSample* TextureParam = Cast<UMaterialExpressionTextureSample>(Expression))
		{
			TSharedPtr<FJsonObject> ParamObj = MakeShared<FJsonObject>();
			ParamObj->SetStringField(TEXT("class"), TEXT("TextureSample"));
			if (TextureParam->Texture)
			{
				ParamObj->SetStringField(TEXT("texture"), TextureParam->Texture->GetPathName());
			}
			TextureParams.Add(MakeShared<FJsonValueObject>(ParamObj));
		}
	}

	auto Result = MCPSuccess();
	Result->SetArrayField(TEXT("scalarParameters"), ScalarParams);
	Result->SetArrayField(TEXT("vectorParameters"), VectorParams);
	Result->SetArrayField(TEXT("textureParameters"), TextureParams);
	Result->SetStringField(TEXT("path"), Material->GetPathName());
	Result->SetStringField(TEXT("assetType"), Material->GetClass()->GetName());

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FMaterialHandlers::RecompileMaterial(const TSharedPtr<FJsonObject>& Params)
{
	FString MaterialPath;
	if (auto Err = RequireString(Params, TEXT("materialPath"), MaterialPath)) return Err;
	// Read before anything can fail (#1057).
	bool bRecompileChildren = false;
	TryGetBoolParam(Params, TEXT("recompileChildren"), bRecompileChildren);

	UMaterial* Material = LoadMaterialFromPath(MaterialPath);
	if (!Material)
	{
		return MCPError(FString::Printf(TEXT("Failed to load material at '%s'"), *MaterialPath));
	}

	UE_LOG(LogMCPBridge, Log, TEXT("[UE-MCP] Recompiling material: %s"), *MaterialPath);

	// The editor's recompile, which re-caches the static-permutation instances
	// too, finished and read before the call answers (#1947).
	const MCPMaterialCompile::FOutcome Compile = MCPMaterialCompile::Recompile(Material);

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), Material->GetPathName());

	// #421 gap 8: cascade to MaterialInstances so existing instance instances
	// pick up shader changes without the caller re-saving each one manually.
	if (bRecompileChildren)
	{
		FAssetRegistryModule& ARM = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
		IAssetRegistry& Reg = ARM.Get();
		TArray<FAssetData> AllInstances;
		FARFilter Filter;
		Filter.ClassPaths.Add(FTopLevelAssetPath(TEXT("/Script/Engine"), TEXT("MaterialInstanceConstant")));
		Filter.bRecursivePaths = true;
		Filter.PackagePaths.Add(FName(TEXT("/Game")));
		Reg.GetAssets(Filter, AllInstances);

		TArray<TSharedPtr<FJsonValue>> RecompiledPaths;
		const FString ParentPath = Material->GetPathName();
		for (const FAssetData& Data : AllInstances)
		{
			UMaterialInstanceConstant* MIC = Cast<UMaterialInstanceConstant>(Data.GetAsset());
			if (!MIC) continue;
			UMaterialInterface* Walk = MIC->Parent;
			bool bDescends = false;
			while (Walk)
			{
				if (Walk->GetPathName() == ParentPath) { bDescends = true; break; }
				UMaterialInstance* ParentMI = Cast<UMaterialInstance>(Walk);
				Walk = ParentMI ? ParentMI->Parent : nullptr;
			}
			if (!bDescends) continue;
			MIC->PreEditChange(nullptr);
			MIC->PostEditChange();
			MIC->MarkPackageDirty();
			RecompiledPaths.Add(MakeShared<FJsonValueString>(MIC->GetPathName()));
		}
		Result->SetArrayField(TEXT("recompiledChildren"), RecompiledPaths);
		Result->SetNumberField(TEXT("childCount"), RecompiledPaths.Num());
	}

	// No inverse. A recompile rebuilds shader maps from the graph as it stands;
	// there is no action that rebuilds them from the graph as it stood, and the
	// shader maps this replaced are gone. Replay is safe rather than reversible:
	// running it again on an unchanged graph lands on the same shaders.
	Result->SetBoolField(TEXT("rollbackPossible"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("Compiling shaders has no inverse. Recompiling again does not restore the previous shader maps, it produces the current graph's shaders a second time. Nothing in the material's authored state changed, so there is nothing to undo."));
	Result->SetStringField(TEXT("idempotencyNote"),
		TEXT("Recompiling an unchanged graph reaches the same end state every time, so a replayed or retried call cannot double-apply. It always does the work rather than reporting a no-op, because whether the existing shader maps are current is not something this handler can read back."));

	MCPMaterialCompile::Report(Result, Material, Compile, MCPMaterialCompile::EOnError::Fail);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FMaterialHandlers::CreateMaterialInstance(const TSharedPtr<FJsonObject>& Params)
{
	FString ParentPath;
	if (auto Err = RequireString(Params, TEXT("parentPath"), ParentPath)) return Err;

	FString Name;
	if (auto Err = RequireString(Params, TEXT("name"), Name)) return Err;

	FString PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game/Materials"));
	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));

	UMaterialInterface* ParentMaterial = Cast<UMaterialInterface>(
		StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, *ParentPath));
	if (!ParentMaterial)
	{
		// Try with class prefix
		ParentMaterial = Cast<UMaterialInterface>(
			StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, *(TEXT("Material'") + ParentPath + TEXT("'"))));
	}
	if (!ParentMaterial)
	{
		return MCPError(FString::Printf(TEXT("Failed to load parent material at '%s'"), *ParentPath));
	}

	UE_LOG(LogMCPBridge, Log, TEXT("[UE-MCP] CreateMaterialInstance: name=%s parent=%s packagePath=%s"), *Name, *ParentPath, *PackagePath);

	UMaterialInstanceConstantFactoryNew* Factory = NewObject<UMaterialInstanceConstantFactoryNew>();
	Factory->InitialParent = ParentMaterial;

	auto Created = MCPCreateAssetIdempotent<UMaterialInstanceConstant>(Name, PackagePath, OnConflict, TEXT("Material instance"), Factory);
	if (Created.EarlyReturn) return Created.EarlyReturn;

	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Created.Asset, SaveError);

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("path"), Created.Asset->GetPathName());
	Result->SetStringField(TEXT("name"), Name);
	Result->SetStringField(TEXT("parentPath"), ParentMaterial->GetPathName());
	Result->SetStringField(TEXT("packagePath"), PackagePath);
	MCPSetDeleteAssetRollback(Result, Created.Asset->GetPathName());
	MCPNoteSaveOutcome(Result, Created.Asset->GetPathName(), bSaved, SaveError);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FMaterialHandlers::SetMaterialParameter(const TSharedPtr<FJsonObject>& Params)
{
	// 'path' is the spec's alias, renamed to assetPath before this runs.
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString ParameterName;
	if (auto Err = RequireString(Params, TEXT("parameterName"), ParameterName)) return Err;

	// parameterType is optional -- auto-detect if not provided (#71, #72)
	FString ParameterType = OptionalString(Params, TEXT("parameterType"));
	// Read by the branch the parameter's type selects, after the load.
	MCPReadParamsAhead(Params, { TEXT("association"), TEXT("value"), TEXT("color"), TEXT("texturePath") });

	UMaterialInstanceConstant* MaterialInstance = LoadMaterialInstanceFromPath(AssetPath);
	if (!MaterialInstance)
	{
		// Not a MaterialInstance -- might be a base Material with expression nodes (#71)
		// Redirect to set_expression_value logic
		UMaterial* BaseMaterial = LoadMaterialFromPath(AssetPath);
		if (BaseMaterial)
		{
			// Find the expression by parameter name
			UMaterialExpression* Expr = FindExpressionByName(BaseMaterial, ParameterName);
			if (Expr)
			{
				return MCPError(FString::Printf(
					TEXT("'%s' is a base Material, not a MaterialInstance. Use set_expression_value with expressionIndex to set values on expression nodes directly."),
					*AssetPath));
			}
			else
			{
				return MCPError(FString::Printf(
					TEXT("'%s' is a base Material, not a MaterialInstance. Cannot set parameters. Create a MaterialInstance first."),
					*AssetPath));
			}
		}
		else
		{
			return MCPAssetLoadError(AssetPath, TEXT("MaterialInterface"));
		}
	}

	// The association decides which parameter a name refers to once material
	// layers are in play, and it has to be identical on the write and on the
	// read-back or the verify step reads a different parameter than it wrote.
	const EMaterialParameterAssociation Association = ParseMaterialParameterAssociation(
		OptionalString(Params, TEXT("association"), TEXT("Global")));
	const FMaterialParameterInfo ParameterInfo(FName(*ParameterName), Association);
	const FString AssociationName = MaterialParameterAssociationToString(Association);

	// Auto-detect parameter type if not provided
	if (ParameterType.IsEmpty())
	{
		// Check which parameter collections contain this name
		float ScalarVal;
		FLinearColor VectorVal;
		UTexture* TextureVal;
		if (MaterialInstance->GetScalarParameterValue(ParameterInfo, ScalarVal))
			ParameterType = TEXT("scalar");
		else if (MaterialInstance->GetVectorParameterValue(ParameterInfo, VectorVal))
			ParameterType = TEXT("vector");
		else if (MaterialInstance->GetTextureParameterValue(ParameterInfo, TextureVal))
			ParameterType = TEXT("texture");
		else
		{
			// The parent does not declare the name, so nothing can be looked
			// up. Fall back on the shape of the payload: a colour is only ever
			// meant for a vector parameter, and guessing scalar there produced
			// the "missing value" rejection reported in #952.
			FLinearColor Probe;
			FString ProbeField;
			ParameterType = TryParseMaterialColorParam(Params, Probe, ProbeField, false, false)
				? TEXT("vector")
				: TEXT("scalar");
		}
	}

	FString TypeLower = ParameterType.ToLower();

	if (TypeLower == TEXT("scalar"))
	{
		double ScalarValue = 0.0;
		if (!TryGetNumberParam(Params, TEXT("value"), ScalarValue))
		{
			return MCPError(TEXT("Missing 'value' number field for scalar parameter"));
		}

		float PrevScalar = 0.0f;
		const bool bHadPrev = MaterialInstance->GetScalarParameterValue(ParameterInfo, PrevScalar);

		auto Result = MCPSuccess();
		Result->SetStringField(TEXT("parameterName"), ParameterName);
		Result->SetStringField(TEXT("parameterType"), TEXT("scalar"));
		Result->SetStringField(TEXT("association"), AssociationName);
		Result->SetNumberField(TEXT("value"), ScalarValue);
		Result->SetStringField(TEXT("path"), MaterialInstance->GetPathName());

		if (bHadPrev && FMath::IsNearlyEqual(PrevScalar, (float)ScalarValue))
		{
			MCPSetExisted(Result);
			Result->SetBoolField(TEXT("updated"), false);
			Result->SetNumberField(TEXT("readBack"), PrevScalar);
			return MCPResult(Result);
		}

		MaterialInstance->Modify(true);
		const bool bApplied = UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(
			MaterialInstance, FName(*ParameterName), static_cast<float>(ScalarValue), Association);
		if (!bApplied)
		{
			// The library declines a name the parent does not declare. Writing
			// the override anyway is what this handler has always done, and a
			// parameter added to the parent later then picks it up.
			MaterialInstance->SetScalarParameterValueEditorOnly(ParameterInfo, static_cast<float>(ScalarValue));
			UMaterialEditingLibrary::UpdateMaterialInstance(MaterialInstance);
		}
		Result->SetBoolField(TEXT("declaredByParent"), bApplied);

		// Persist, then read the value straight back off the instance so the
		// caller never has to take "success" on trust (#952).
		{
			FString SaveError;
			const bool bSaved = SaveAssetPackageChecked(MaterialInstance, SaveError);
			MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
		}
		float ReadBack = 0.0f;
		if (MaterialInstance->GetScalarParameterValue(ParameterInfo, ReadBack))
		{
			Result->SetNumberField(TEXT("readBack"), ReadBack);
		}

		MCPSetUpdated(Result);
		if (bHadPrev)
		{
			TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
			Payload->SetStringField(TEXT("path"), MaterialInstance->GetPathName());
			Payload->SetStringField(TEXT("parameterName"), ParameterName);
			Payload->SetStringField(TEXT("parameterType"), TEXT("scalar"));
			Payload->SetNumberField(TEXT("value"), PrevScalar);
			MCPSetRollback(Result, TEXT("set_material_parameter"), Payload);
		}

		return MCPResult(Result);
	}
	else if (TypeLower == TEXT("vector") || TypeLower == TEXT("color") || TypeLower == TEXT("colour"))
	{
		// #670/#952: the payload may be an object {r,g,b,a}, an array [r,g,b,a],
		// a re-encoded JSON string or UE struct text, and it may arrive under
		// `value` or under `color`. Every one of those is a colour a caller
		// meant to set, so accept them all rather than making the caller guess.
		FLinearColor ColorValue = FLinearColor::White;
		FString SourceField;
		if (!TryParseMaterialColorParam(Params, ColorValue, SourceField, false, false))
		{
			return MCPError(TEXT("Missing/unparseable colour for vector parameter - pass it as 'value' or 'color', shaped {r,g,b,a}, [r,g,b,a], or '(R=..,G=..,B=..,A=..)'"));
		}

		FLinearColor PrevColor;
		const bool bHadPrev = MaterialInstance->GetVectorParameterValue(ParameterInfo, PrevColor);

		auto Result = MCPSuccess();
		Result->SetStringField(TEXT("parameterName"), ParameterName);
		Result->SetStringField(TEXT("parameterType"), TEXT("vector"));
		Result->SetStringField(TEXT("association"), AssociationName);
		Result->SetStringField(TEXT("valueField"), SourceField);
		Result->SetObjectField(TEXT("value"), MCPLinearColorToJsonObject(ColorValue));
		Result->SetStringField(TEXT("path"), MaterialInstance->GetPathName());

		if (bHadPrev && PrevColor.Equals(ColorValue))
		{
			MCPSetExisted(Result);
			Result->SetBoolField(TEXT("updated"), false);
			Result->SetObjectField(TEXT("readBack"), MCPLinearColorToJsonObject(PrevColor));
			return MCPResult(Result);
		}

		MaterialInstance->Modify(true);
		const bool bApplied = UMaterialEditingLibrary::SetMaterialInstanceVectorParameterValue(
			MaterialInstance, FName(*ParameterName), ColorValue, Association);
		if (!bApplied)
		{
			MaterialInstance->SetVectorParameterValueEditorOnly(ParameterInfo, ColorValue);
			UMaterialEditingLibrary::UpdateMaterialInstance(MaterialInstance);
		}
		Result->SetBoolField(TEXT("declaredByParent"), bApplied);

		{
			FString SaveError;
			const bool bSaved = SaveAssetPackageChecked(MaterialInstance, SaveError);
			MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
		}
		FLinearColor ReadBack;
		if (MaterialInstance->GetVectorParameterValue(ParameterInfo, ReadBack))
		{
			Result->SetObjectField(TEXT("readBack"), MCPLinearColorToJsonObject(ReadBack));
		}

		MCPSetUpdated(Result);
		if (bHadPrev)
		{
			TSharedPtr<FJsonObject> PrevValueObj = MCPLinearColorToJsonObject(PrevColor);
			TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
			Payload->SetStringField(TEXT("path"), MaterialInstance->GetPathName());
			Payload->SetStringField(TEXT("parameterName"), ParameterName);
			Payload->SetStringField(TEXT("parameterType"), TEXT("vector"));
			Payload->SetObjectField(TEXT("value"), PrevValueObj);
			MCPSetRollback(Result, TEXT("set_material_parameter"), Payload);
		}

		return MCPResult(Result);
	}
	else if (TypeLower == TEXT("texture"))
	{
		FString TexturePath;
		if (!TryGetStringParam(Params, TEXT("value"), TexturePath) || TexturePath.IsEmpty())
		{
			TryGetStringParam(Params, TEXT("texturePath"), TexturePath);
		}
		if (TexturePath.IsEmpty())
		{
			return MCPError(TEXT("Missing 'value' string field (texture asset path) for texture parameter"));
		}

		UTexture* Texture = Cast<UTexture>(StaticLoadObject(UTexture::StaticClass(), nullptr, *TexturePath));
		if (!Texture)
		{
			Texture = Cast<UTexture>(StaticLoadObject(UTexture::StaticClass(), nullptr,
				*(TEXT("Texture2D'") + TexturePath + TEXT("'"))));
		}
		if (!Texture)
		{
			return MCPError(FString::Printf(TEXT("Failed to load texture at '%s'"), *TexturePath));
		}

		UTexture* PrevTexture = nullptr;
		const bool bHadPrev = MaterialInstance->GetTextureParameterValue(ParameterInfo, PrevTexture);

		auto Result = MCPSuccess();
		Result->SetStringField(TEXT("parameterName"), ParameterName);
		Result->SetStringField(TEXT("parameterType"), TEXT("texture"));
		Result->SetStringField(TEXT("association"), AssociationName);
		Result->SetStringField(TEXT("value"), Texture->GetPathName());
		Result->SetStringField(TEXT("path"), MaterialInstance->GetPathName());

		if (bHadPrev && PrevTexture == Texture)
		{
			MCPSetExisted(Result);
			Result->SetBoolField(TEXT("updated"), false);
			Result->SetStringField(TEXT("readBack"), PrevTexture->GetPathName());
			return MCPResult(Result);
		}

		MaterialInstance->Modify(true);
		const bool bApplied = UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(
			MaterialInstance, FName(*ParameterName), Texture, Association);
		if (!bApplied)
		{
			MaterialInstance->SetTextureParameterValueEditorOnly(ParameterInfo, Texture);
			UMaterialEditingLibrary::UpdateMaterialInstance(MaterialInstance);
		}
		Result->SetBoolField(TEXT("declaredByParent"), bApplied);

		{
			FString SaveError;
			const bool bSaved = SaveAssetPackageChecked(MaterialInstance, SaveError);
			MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
		}
		UTexture* ReadBack = nullptr;
		if (MaterialInstance->GetTextureParameterValue(ParameterInfo, ReadBack) && ReadBack)
		{
			Result->SetStringField(TEXT("readBack"), ReadBack->GetPathName());
		}

		MCPSetUpdated(Result);
		if (bHadPrev && PrevTexture)
		{
			TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
			Payload->SetStringField(TEXT("path"), MaterialInstance->GetPathName());
			Payload->SetStringField(TEXT("parameterName"), ParameterName);
			Payload->SetStringField(TEXT("parameterType"), TEXT("texture"));
			Payload->SetStringField(TEXT("value"), PrevTexture->GetPathName());
			MCPSetRollback(Result, TEXT("set_material_parameter"), Payload);
		}

		return MCPResult(Result);
	}
	else
	{
		return MCPError(FString::Printf(TEXT("Unknown parameterType '%s'. Use 'scalar', 'vector' (alias 'color'), or 'texture'."), *ParameterType));
	}
}

TSharedPtr<FJsonObject> FMaterialHandlers::DescribeMaterialInstance(UMaterialInterface* Material)
{
	auto Result = MCPSuccess();
	WriteMaterialInstanceRead(Result, Material);
	return Result;
}

TSharedPtr<FJsonValue> FMaterialHandlers::ReadMaterialInstance(const TSharedPtr<FJsonObject>& Params)
{
	// 'path' and 'materialPath' are the spec's aliases, renamed to assetPath before this runs.
	const FString AssetPath = OptionalString(Params, TEXT("assetPath"));
	const bool bOverridesOnly = OptionalBool(Params, TEXT("overridesOnly"), false);
	// Read by the component path, after the actor lookup.
	MCPReadParamsAhead(Params, { TEXT("actorLabel"), TEXT("actorPath"), TEXT("world"), TEXT("pieInstance"),
		TEXT("componentName"), TEXT("slotIndex"), TEXT("slotName") });

	// #1183: several instances in one call, each with its parent chain and overrides.
	const TArray<TSharedPtr<FJsonValue>>* AssetPaths = nullptr;
	if (TryGetArrayParam(Params, TEXT("assetPaths"), AssetPaths) && AssetPaths)
	{
		if (AssetPaths->Num() == 0) return MCPError(TEXT("assetPaths is empty"));
		TArray<TSharedPtr<FJsonValue>> Rows;
		TArray<FString> Failed;
		for (const TSharedPtr<FJsonValue>& PathValue : *AssetPaths)
		{
			FString Path;
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			if (!PathValue.IsValid() || !PathValue->TryGetString(Path) || Path.IsEmpty())
			{
				Row->SetBoolField(TEXT("success"), false);
				Row->SetStringField(TEXT("error"), TEXT("assetPaths entries must be asset path strings"));
				Failed.Add(TEXT("(not a string)"));
				Rows.Add(MakeShared<FJsonValueObject>(Row));
				continue;
			}
			UMaterialInterface* Material = LoadAssetByPath<UMaterialInterface>(Path);
			if (!Cast<UMaterialInstance>(Material))
			{
				Row->SetStringField(TEXT("requestedPath"), Path);
				Row->SetBoolField(TEXT("success"), false);
				Row->SetStringField(TEXT("error"), Material
					? FString::Printf(TEXT("'%s' is a %s, not a MaterialInstance"), *Path, *Material->GetClass()->GetName())
					: FString::Printf(TEXT("No MaterialInstance at '%s'"), *Path));
				Failed.Add(Path);
				Rows.Add(MakeShared<FJsonValueObject>(Row));
				continue;
			}
			Row->SetStringField(TEXT("requestedPath"), Path);
			Row->SetBoolField(TEXT("success"), true);
			WriteMaterialInstanceRead(Row, Material, !bOverridesOnly);
			Rows.Add(MakeShared<FJsonValueObject>(Row));
		}
		auto Result = MCPSuccess();
		Result->SetArrayField(TEXT("instances"), Rows);
		Result->SetNumberField(TEXT("count"), Rows.Num());
		Result->SetNumberField(TEXT("failedCount"), Failed.Num());
		if (Failed.Num() > 0)
		{
			Result->SetBoolField(TEXT("success"), false);
			Result->SetStringField(TEXT("error"), FString::Printf(TEXT("%d of %d path(s) did not load as a MaterialInstance: %s. The rest are read under instances."),
				Failed.Num(), Rows.Num(), *FString::Join(Failed, TEXT(", "))));
		}
		return MCPResult(Result);
	}

	// #1114: a material on a placed component, including a transient
	// MaterialInstanceDynamic created at runtime in PIE.
	if (AssetPath.IsEmpty() && (HasParam(Params, TEXT("actorLabel")) || HasParam(Params, TEXT("actorPath"))))
	{
		return ReadComponentMaterial(Params);
	}
	if (AssetPath.IsEmpty())
	{
		return MCPError(TEXT("Missing required parameter 'assetPath' (or 'path'). To read a material on a placed component, pass actorLabel or actorPath with componentName?, slotIndex? or slotName?, and world? (editor|pie|auto)."));
	}

	UMaterialInterface* Material = LoadAssetByPath<UMaterialInterface>(AssetPath);
	if (!Cast<UMaterialInstance>(Material))
	{
		return MCPAssetLoadError(AssetPath, TEXT("MaterialInstance"));
	}

	auto Result = MCPSuccess();
	WriteMaterialInstanceRead(Result, Material, !bOverridesOnly);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FMaterialHandlers::ReadComponentMaterial(const TSharedPtr<FJsonObject>& Params)
{
	const FString Scope = OptionalString(Params, TEXT("world"), TEXT("auto"));
	UWorld* World = ResolveWorldFromParams(Params, TEXT("auto"));
	if (!World)
	{
		return MCPError(FString::Printf(TEXT("No %s world is available. Start PIE first, or pass world=editor."), *Scope));
	}
	const bool bIsPlayWorld = World->WorldType == EWorldType::PIE || World->WorldType == EWorldType::Game;

	FMCPActorSelector Selector;
	Selector.Match = EMCPActorMatch::LabelOrName;
	Selector.WorldLabel = bIsPlayWorld ? TEXT("PIE") : TEXT("editor");
	TSharedPtr<FJsonValue> ActorError;
	AActor* Actor = MCPResolveActor(World, Params, ActorError, Selector);
	if (!Actor) return ActorError;

	const FString ComponentName = OptionalString(Params, TEXT("componentName"));
	TArray<UPrimitiveComponent*> Components;
	Actor->GetComponents<UPrimitiveComponent>(Components);
	UPrimitiveComponent* Component = nullptr;
	TArray<FString> Candidates;
	for (UPrimitiveComponent* Candidate : Components)
	{
		if (!Candidate || Candidate->GetNumMaterials() == 0) continue;
		Candidates.Add(Candidate->GetName());
		if (!Component && (ComponentName.IsEmpty() || Candidate->GetName() == ComponentName)) Component = Candidate;
	}
	if (!Component)
	{
		return MCPError(FString::Printf(TEXT("%s on actor '%s'. Components with material slots: [%s]"),
			ComponentName.IsEmpty() ? TEXT("No component with material slots") : *FString::Printf(TEXT("No component named '%s' with material slots"), *ComponentName),
			*Actor->GetActorLabel(), *FString::Join(Candidates, TEXT(", "))));
	}

	const TArray<FName> SlotNames = Component->GetMaterialSlotNames();
	int32 SlotIndex = OptionalInt(Params, TEXT("slotIndex"), 0);
	const FString SlotName = OptionalString(Params, TEXT("slotName"));
	if (!SlotName.IsEmpty())
	{
		SlotIndex = Component->GetMaterialIndex(FName(*SlotName));
		if (SlotIndex == INDEX_NONE)
		{
			TArray<FString> Names;
			for (const FName& Name : SlotNames) Names.Add(Name.ToString());
			return MCPError(FString::Printf(TEXT("No material slot '%s' on %s. Slots: [%s]"), *SlotName, *Component->GetName(), *FString::Join(Names, TEXT(", "))));
		}
	}
	const int32 NumMaterials = Component->GetNumMaterials();
	if (SlotIndex < 0 || SlotIndex >= NumMaterials)
	{
		return MCPError(FString::Printf(TEXT("slotIndex %d out of range for %s (0-%d)"), SlotIndex, *Component->GetName(), NumMaterials - 1));
	}

	UMaterialInterface* Material = Component->GetMaterial(SlotIndex);
	if (!Material)
	{
		return MCPError(FString::Printf(TEXT("Slot %d of %s holds no material"), SlotIndex, *Component->GetName()));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("world"), bIsPlayWorld ? TEXT("pie") : TEXT("editor"));
	Result->SetStringField(TEXT("actorLabel"), Actor->GetActorLabel());
	Result->SetStringField(TEXT("actorPath"), Actor->GetPathName());
	Result->SetStringField(TEXT("componentName"), Component->GetName());
	Result->SetStringField(TEXT("componentClass"), Component->GetClass()->GetName());
	Result->SetNumberField(TEXT("slotIndex"), SlotIndex);
	if (SlotNames.IsValidIndex(SlotIndex)) Result->SetStringField(TEXT("slotName"), SlotNames[SlotIndex].ToString());
	WriteMaterialInstanceRead(Result, Material);
	return MCPResult(Result);
}

// #1116: a MaterialParameterCollection's stored defaults and, for a world,
// the live values the materials in that world actually sample.
TSharedPtr<FJsonValue> FMaterialHandlers::ReadMaterialParameterCollection(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	// Read before anything can fail (#1057).
	const FString Scope = OptionalString(Params, TEXT("world"));
	int32 PIEInstance = INDEX_NONE;
	double RawPIEInstance = 0.0;
	if (TryGetNumberParam(Params, TEXT("pieInstance"), RawPIEInstance))
	{
		PIEInstance = FMath::RoundToInt(RawPIEInstance);
	}

	UMaterialParameterCollection* Collection = LoadAssetByPath<UMaterialParameterCollection>(AssetPath);
	if (!Collection) return MCPAssetLoadError(AssetPath, TEXT("MaterialParameterCollection"));

	UWorld* World = nullptr;
	if (!Scope.IsEmpty())
	{
		World = ResolveWorldScope(Scope, PIEInstance);
		if (!World)
		{
			return MCPError(FString::Printf(TEXT("No %s world is available. Start PIE first, or pass world=editor."), *Scope));
		}
	}
	UMaterialParameterCollectionInstance* Live = World ? World->GetParameterCollectionInstance(Collection) : nullptr;

	TArray<TSharedPtr<FJsonValue>> Scalars;
	for (const FCollectionScalarParameter& Parameter : Collection->ScalarParameters)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("name"), Parameter.ParameterName.ToString());
		Obj->SetStringField(TEXT("id"), Parameter.Id.ToString(EGuidFormats::DigitsWithHyphens));
		Obj->SetNumberField(TEXT("defaultValue"), Parameter.DefaultValue);
		float Value = 0.0f;
		if (Live && Live->GetScalarParameterValue(Parameter.ParameterName, Value))
		{
			Obj->SetNumberField(TEXT("liveValue"), Value);
			Obj->SetBoolField(TEXT("differsFromDefault"), Value != Parameter.DefaultValue);
		}
		Scalars.Add(MakeShared<FJsonValueObject>(Obj));
	}

	TArray<TSharedPtr<FJsonValue>> Vectors;
	for (const FCollectionVectorParameter& Parameter : Collection->VectorParameters)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("name"), Parameter.ParameterName.ToString());
		Obj->SetStringField(TEXT("id"), Parameter.Id.ToString(EGuidFormats::DigitsWithHyphens));
		Obj->SetObjectField(TEXT("defaultValue"), MCPLinearColorToJsonObject(Parameter.DefaultValue));
		FLinearColor Value;
		if (Live && Live->GetVectorParameterValue(Parameter.ParameterName, Value))
		{
			Obj->SetObjectField(TEXT("liveValue"), MCPLinearColorToJsonObject(Value));
			Obj->SetBoolField(TEXT("differsFromDefault"), !Value.Equals(Parameter.DefaultValue, 0.0f));
		}
		Vectors.Add(MakeShared<FJsonValueObject>(Obj));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("name"), Collection->GetName());
	Result->SetStringField(TEXT("path"), Collection->GetPathName());
	Result->SetArrayField(TEXT("scalarParameters"), Scalars);
	Result->SetArrayField(TEXT("vectorParameters"), Vectors);
	if (World)
	{
		const bool bIsPlayWorld = World->WorldType == EWorldType::PIE || World->WorldType == EWorldType::Game;
		Result->SetStringField(TEXT("world"), bIsPlayWorld ? TEXT("pie") : TEXT("editor"));
		Result->SetBoolField(TEXT("liveInstanceFound"), Live != nullptr);
	}
	return MCPResult(Result);
}

namespace
{
	// #1950: one collection parameter, addressed by name across both arrays.
	struct FCollectionParameterRef
	{
		bool bVector = false;
		int32 Index = INDEX_NONE;
		bool IsValid() const { return Index != INDEX_NONE; }
	};

	FCollectionParameterRef FindCollectionParameter(const UMaterialParameterCollection* Collection, FName Name)
	{
		FCollectionParameterRef Ref;
		for (int32 i = 0; i < Collection->ScalarParameters.Num(); ++i)
		{
			if (Collection->ScalarParameters[i].ParameterName == Name) { Ref.Index = i; return Ref; }
		}
		for (int32 i = 0; i < Collection->VectorParameters.Num(); ++i)
		{
			if (Collection->VectorParameters[i].ParameterName == Name) { Ref.bVector = true; Ref.Index = i; return Ref; }
		}
		return Ref;
	}

	bool CollectionHasParameterId(const UMaterialParameterCollection* Collection, const FGuid& Id)
	{
		for (const FCollectionScalarParameter& P : Collection->ScalarParameters) if (P.Id == Id) return true;
		for (const FCollectionVectorParameter& P : Collection->VectorParameters) if (P.Id == Id) return true;
		return false;
	}

	// Materials and material functions on disk whose CollectionParameter nodes
	// read this parameter. A node resolves its parameter by Id, so these are
	// the graphs a removal breaks and a rename leaves bound.
	TArray<TSharedPtr<FJsonValue>> FindCollectionParameterReaders(UMaterialParameterCollection* Collection, const FGuid& Id)
	{
		TArray<TSharedPtr<FJsonValue>> Readers;
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		TArray<FName> Referencers;
		Registry.GetReferencers(Collection->GetOutermost()->GetFName(), Referencers);
		for (const FName& PackageName : Referencers)
		{
			TArray<FAssetData> Assets;
			Registry.GetAssetsByPackageName(PackageName, Assets);
			for (const FAssetData& Data : Assets)
			{
				UObject* Asset = Data.GetAsset();
				TArray<UMaterialExpression*> Expressions;
				if (UMaterial* Material = Cast<UMaterial>(Asset))
				{
					for (UMaterialExpression* E : Material->GetExpressions()) Expressions.Add(E);
				}
				else if (UMaterialFunction* Function = Cast<UMaterialFunction>(Asset))
				{
					for (UMaterialExpression* E : Function->GetExpressions()) Expressions.Add(E);
				}
				for (UMaterialExpression* E : Expressions)
				{
					const UMaterialExpressionCollectionParameter* Node = Cast<UMaterialExpressionCollectionParameter>(E);
					if (Node && Node->Collection == Collection && Node->ParameterId == Id)
					{
						TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
						Row->SetStringField(TEXT("assetPath"), Asset->GetPathName());
						Row->SetStringField(TEXT("expressionName"), Node->GetName());
						Readers.Add(MakeShared<FJsonValueObject>(Row));
					}
				}
			}
		}
		return Readers;
	}

	TSharedPtr<FJsonObject> DescribeCollectionParameter(const UMaterialParameterCollection* Collection, const FCollectionParameterRef& Ref)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		if (Ref.bVector)
		{
			const FCollectionVectorParameter& P = Collection->VectorParameters[Ref.Index];
			Obj->SetStringField(TEXT("name"), P.ParameterName.ToString());
			Obj->SetStringField(TEXT("type"), TEXT("vector"));
			Obj->SetStringField(TEXT("id"), P.Id.ToString(EGuidFormats::DigitsWithHyphens));
			Obj->SetObjectField(TEXT("defaultValue"), MCPLinearColorToJsonObject(P.DefaultValue));
		}
		else
		{
			const FCollectionScalarParameter& P = Collection->ScalarParameters[Ref.Index];
			Obj->SetStringField(TEXT("name"), P.ParameterName.ToString());
			Obj->SetStringField(TEXT("type"), TEXT("scalar"));
			Obj->SetStringField(TEXT("id"), P.Id.ToString(EGuidFormats::DigitsWithHyphens));
			Obj->SetNumberField(TEXT("defaultValue"), P.DefaultValue);
		}
		return Obj;
	}

	FProperty* CollectionArrayProperty(bool bVector)
	{
		return UMaterialParameterCollection::StaticClass()->FindPropertyByName(bVector ? TEXT("VectorParameters") : TEXT("ScalarParameters"));
	}
}

// #1950: add, rename or set the default of one collection parameter by name.
// The parameter keeps its Id, which is what a CollectionParameter node binds to.
TSharedPtr<FJsonValue> FMaterialHandlers::SetCollectionParameter(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	FString ParameterName;
	if (auto Err = RequireString(Params, TEXT("parameterName"), ParameterName)) return Err;
	const FString NewName = OptionalString(Params, TEXT("newName"));
	const FString TypeName = OptionalString(Params, TEXT("type")).ToLower();
	const FString IdText = OptionalString(Params, TEXT("id"));
	double ScalarDefault = 0.0;
	const bool bHasScalarDefault = TryGetNumberParam(Params, TEXT("defaultValue"), ScalarDefault);
	FLinearColor VectorDefault(ForceInitToZero);
	const bool bHasVectorDefault = !bHasScalarDefault && TryParseMaterialColorField(Params, TEXT("defaultValue"), VectorDefault);
	if (TryGetParam(Params, TEXT("defaultValue")).IsValid() && !bHasScalarDefault && !bHasVectorDefault)
	{
		return MCPError(TEXT("defaultValue must be a number (scalar) or a colour {r,g,b,a} / [r,g,b,a] (vector)"));
	}
	if (!TypeName.IsEmpty() && TypeName != TEXT("scalar") && TypeName != TEXT("vector"))
	{
		return MCPError(FString::Printf(TEXT("type must be scalar or vector, not '%s'"), *TypeName));
	}

	UMaterialParameterCollection* Collection = LoadAssetByPath<UMaterialParameterCollection>(AssetPath);
	if (!Collection) return MCPAssetLoadError(AssetPath, TEXT("MaterialParameterCollection"));

	FCollectionParameterRef Ref = FindCollectionParameter(Collection, FName(*ParameterName));
	const bool bAdding = !Ref.IsValid();
	bool bVector = Ref.IsValid() ? Ref.bVector : (TypeName == TEXT("vector") || (TypeName.IsEmpty() && bHasVectorDefault));
	if (bAdding && TypeName.IsEmpty() && !bHasScalarDefault && !bHasVectorDefault)
	{
		return MCPError(FString::Printf(TEXT("'%s' is not in %s yet, so adding it needs type (scalar or vector) or a defaultValue to infer it from. read_mpc lists the parameters it has."), *ParameterName, *AssetPath));
	}
	if (!bAdding && !TypeName.IsEmpty() && (TypeName == TEXT("vector")) != Ref.bVector)
	{
		return MCPError(FString::Printf(TEXT("'%s' is a %s parameter, not %s. Remove it with remove_collection_parameter first to change its type."), *ParameterName, Ref.bVector ? TEXT("vector") : TEXT("scalar"), *TypeName));
	}
	if ((bVector && bHasScalarDefault) || (!bVector && bHasVectorDefault))
	{
		return MCPError(FString::Printf(TEXT("'%s' is a %s parameter: defaultValue must be %s."), *ParameterName, bVector ? TEXT("vector") : TEXT("scalar"), bVector ? TEXT("a colour {r,g,b,a}") : TEXT("a number")));
	}
	if (bAdding && !NewName.IsEmpty())
	{
		return MCPError(FString::Printf(TEXT("newName renames an existing parameter, and %s has no '%s'. Pass the name to add as parameterName."), *AssetPath, *ParameterName));
	}
	const bool bRenaming = !NewName.IsEmpty() && NewName != ParameterName;
	if (bRenaming && FindCollectionParameter(Collection, FName(*NewName)).IsValid())
	{
		return MCPError(FString::Printf(TEXT("%s already has a parameter named '%s'. Names are unique across scalar and vector parameters."), *AssetPath, *NewName));
	}
	FGuid RestoreId;
	if (!IdText.IsEmpty())
	{
		if (!bAdding) return MCPError(TEXT("id restores a removed parameter under its old Id, so it only applies when parameterName is not in the collection."));
		if (!FGuid::Parse(IdText, RestoreId) || !RestoreId.IsValid()) return MCPError(FString::Printf(TEXT("id '%s' is not a GUID"), *IdText));
		if (CollectionHasParameterId(Collection, RestoreId)) return MCPError(FString::Printf(TEXT("Another parameter in %s already has id %s."), *AssetPath, *IdText));
	}

	// The state a rollback writes back.
	TSharedPtr<FJsonObject> Previous = bAdding ? nullptr : DescribeCollectionParameter(Collection, Ref);
	if (!bAdding)
	{
		const bool bDefaultChanges = bVector
			? (bHasVectorDefault && !Collection->VectorParameters[Ref.Index].DefaultValue.Equals(VectorDefault, 0.0f))
			: (bHasScalarDefault && Collection->ScalarParameters[Ref.Index].DefaultValue != (float)ScalarDefault);
		if (!bRenaming && !bDefaultChanges)
		{
			TSharedPtr<FJsonObject> Unchanged = MCPSuccess();
			Unchanged->SetBoolField(TEXT("unchanged"), true);
			Unchanged->SetStringField(TEXT("assetPath"), Collection->GetPathName());
			Unchanged->SetObjectField(TEXT("parameter"), Previous);
			MCPSetNoRollback(Unchanged, TEXT("Nothing changed: the parameter already had this name and default."));
			return MCPResult(Unchanged);
		}
	}

	FProperty* ArrayProp = CollectionArrayProperty(bVector);
	Collection->PreEditChange(ArrayProp);
	if (bAdding)
	{
		if (bVector)
		{
			FCollectionVectorParameter& P = Collection->VectorParameters.AddDefaulted_GetRef();
			P.ParameterName = FName(*ParameterName);
			if (bHasVectorDefault) P.DefaultValue = VectorDefault;
			if (RestoreId.IsValid()) P.Id = RestoreId;
			Ref.Index = Collection->VectorParameters.Num() - 1;
		}
		else
		{
			FCollectionScalarParameter& P = Collection->ScalarParameters.AddDefaulted_GetRef();
			P.ParameterName = FName(*ParameterName);
			if (bHasScalarDefault) P.DefaultValue = (float)ScalarDefault;
			if (RestoreId.IsValid()) P.Id = RestoreId;
			Ref.Index = Collection->ScalarParameters.Num() - 1;
		}
		Ref.bVector = bVector;
	}
	else
	{
		FCollectionParameterBase& Base = bVector
			? static_cast<FCollectionParameterBase&>(Collection->VectorParameters[Ref.Index])
			: static_cast<FCollectionParameterBase&>(Collection->ScalarParameters[Ref.Index]);
		if (bRenaming) Base.ParameterName = FName(*NewName);
		if (bVector && bHasVectorDefault) Collection->VectorParameters[Ref.Index].DefaultValue = VectorDefault;
		if (!bVector && bHasScalarDefault) Collection->ScalarParameters[Ref.Index].DefaultValue = (float)ScalarDefault;
	}
	// The collection's own notification sanitises names, updates its uniform
	// buffer and recompiles the materials that read it.
	FPropertyChangedEvent Changed(ArrayProp, bAdding ? EPropertyChangeType::ArrayAdd : EPropertyChangeType::ValueSet);
	Collection->PostEditChangeProperty(Changed);
	Collection->MarkPackageDirty();
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Collection, SaveError);

	// SanitizeParameters may have adjusted the name; read back what is stored.
	const TSharedPtr<FJsonObject> Stored = DescribeCollectionParameter(Collection, Ref);
	TSharedPtr<FJsonObject> Result = MCPSuccess();
	if (bAdding) MCPSetCreated(Result); else MCPSetUpdated(Result);
	MCPNoteSaveOutcome(Result, Collection->GetPathName(), bSaved, SaveError);
	Result->SetStringField(TEXT("assetPath"), Collection->GetPathName());
	Result->SetObjectField(TEXT("parameter"), Stored);
	if (Previous.IsValid()) Result->SetObjectField(TEXT("previous"), Previous);
	if (bRenaming)
	{
		FGuid Id;
		FGuid::Parse(Stored->GetStringField(TEXT("id")), Id);
		Result->SetArrayField(TEXT("readers"), FindCollectionParameterReaders(Collection, Id));
		Result->SetStringField(TEXT("readersNote"), TEXT("A CollectionParameter node binds to the parameter's id, which a rename keeps, so these materials still read it."));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), Collection->GetPathName());
	if (bAdding)
	{
		Payload->SetStringField(TEXT("parameterName"), Stored->GetStringField(TEXT("name")));
		MCPSetRollback(Result, TEXT("remove_collection_parameter"), Payload);
	}
	else
	{
		Payload->SetStringField(TEXT("parameterName"), Stored->GetStringField(TEXT("name")));
		if (bRenaming) Payload->SetStringField(TEXT("newName"), Previous->GetStringField(TEXT("name")));
		Payload->SetField(TEXT("defaultValue"), Previous->TryGetField(TEXT("defaultValue")));
		MCPSetRollback(Result, TEXT("set_collection_parameter"), Payload);
	}
	return MCPResult(Result);
}

// #1950: remove one collection parameter by name, reporting the graphs that read it.
TSharedPtr<FJsonValue> FMaterialHandlers::RemoveCollectionParameter(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	FString ParameterName;
	if (auto Err = RequireString(Params, TEXT("parameterName"), ParameterName)) return Err;

	UMaterialParameterCollection* Collection = LoadAssetByPath<UMaterialParameterCollection>(AssetPath);
	if (!Collection) return MCPAssetLoadError(AssetPath, TEXT("MaterialParameterCollection"));

	const FCollectionParameterRef Ref = FindCollectionParameter(Collection, FName(*ParameterName));
	if (!Ref.IsValid())
	{
		TSharedPtr<FJsonObject> Unchanged = MCPSuccess();
		Unchanged->SetBoolField(TEXT("unchanged"), true);
		Unchanged->SetStringField(TEXT("assetPath"), Collection->GetPathName());
		Unchanged->SetStringField(TEXT("note"), FString::Printf(TEXT("%s has no parameter '%s', so there was nothing to remove."), *Collection->GetPathName(), *ParameterName));
		MCPSetNoRollback(Unchanged, TEXT("Nothing was removed."));
		return MCPResult(Unchanged);
	}

	const TSharedPtr<FJsonObject> Removed = DescribeCollectionParameter(Collection, Ref);
	const FGuid Id = Ref.bVector ? Collection->VectorParameters[Ref.Index].Id : Collection->ScalarParameters[Ref.Index].Id;
	const TArray<TSharedPtr<FJsonValue>> Readers = FindCollectionParameterReaders(Collection, Id);

	FProperty* ArrayProp = CollectionArrayProperty(Ref.bVector);
	Collection->PreEditChange(ArrayProp);
	if (Ref.bVector) Collection->VectorParameters.RemoveAt(Ref.Index);
	else Collection->ScalarParameters.RemoveAt(Ref.Index);
	FPropertyChangedEvent Changed(ArrayProp, EPropertyChangeType::ArrayRemove);
	Collection->PostEditChangeProperty(Changed);
	Collection->MarkPackageDirty();
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Collection, SaveError);

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	MCPSetUpdated(Result);
	MCPNoteSaveOutcome(Result, Collection->GetPathName(), bSaved, SaveError);
	Result->SetStringField(TEXT("assetPath"), Collection->GetPathName());
	Result->SetObjectField(TEXT("removed"), Removed);
	Result->SetArrayField(TEXT("readers"), Readers);
	if (Readers.Num() > 0)
	{
		Result->SetStringField(TEXT("readersNote"), TEXT("These CollectionParameter nodes read the removed parameter and no longer compile. The rollback restores it under the same id, which binds them again."));
	}

	// The id goes back with it, so the nodes listed in readers bind again.
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), Collection->GetPathName());
	Payload->SetStringField(TEXT("parameterName"), Removed->GetStringField(TEXT("name")));
	Payload->SetStringField(TEXT("type"), Removed->GetStringField(TEXT("type")));
	Payload->SetField(TEXT("defaultValue"), Removed->TryGetField(TEXT("defaultValue")));
	Payload->SetStringField(TEXT("id"), Removed->GetStringField(TEXT("id")));
	MCPSetRollback(Result, TEXT("set_collection_parameter"), Payload);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FMaterialHandlers::SetMaterialInstanceParent(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString NewParentPath;
	if (auto Err = RequireString(Params, TEXT("newParentPath"), NewParentPath)) return Err;

	UMaterialInstanceConstant* Instance = LoadMaterialInstanceFromPath(AssetPath);
	if (!Instance)
	{
		return MCPError(FString::Printf(TEXT("Failed to load MaterialInstanceConstant at '%s'"), *AssetPath));
	}

	UMaterialInterface* NewParent = LoadAssetByPath<UMaterialInterface>(NewParentPath);
	if (!NewParent)
	{
		return MCPError(FString::Printf(TEXT("Failed to load material parent at '%s'"), *NewParentPath));
	}
	if (NewParent == Instance)
	{
		return MCPError(TEXT("A MaterialInstance cannot be its own parent"));
	}

	const FString OldParentPath = Instance->Parent ? Instance->Parent->GetPathName() : FString();
	if (Instance->Parent == NewParent)
	{
		auto Noop = MCPSuccess();
		MCPSetExisted(Noop);
		SetMaterialInstanceSummaryFields(Noop, Instance);
		return MCPResult(Noop);
	}

	Instance->Modify(true);
	Instance->SetParentEditorOnly(NewParent, true);
	Instance->PostEditChange();
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Instance, SaveError);

	auto Result = MCPSuccess();
	MCPSetUpdated(Result);
	SetMaterialInstanceSummaryFields(Result, Instance);
	Result->SetStringField(TEXT("oldParentPath"), OldParentPath);
	Result->SetStringField(TEXT("newParentPath"), NewParent->GetPathName());

	if (!OldParentPath.IsEmpty())
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), Instance->GetPathName());
		Payload->SetStringField(TEXT("newParentPath"), OldParentPath);
		MCPSetRollback(Result, TEXT("set_material_instance_parent"), Payload);
	}
	MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);

	return MCPResult(Result);
}

// #594 batch reparent + reassign parameters across many Material Instances in
// one call. Each entry: {assetPath, parentPath?, parameters?:[{name,type,value}]}
// where type is scalar | vector | texture. Loops the proven per-instance ops.
TSharedPtr<FJsonValue> FMaterialHandlers::BatchSetInstances(const TSharedPtr<FJsonObject>& Params)
{
	const TArray<TSharedPtr<FJsonValue>>* Instances = nullptr;
	if (!TryGetArrayParam(Params, TEXT("instances"), Instances) || !Instances)
	{
		return MCPError(TEXT("Missing 'instances' array of {assetPath, parentPath?, parameters?}"));
	}

	TArray<TSharedPtr<FJsonValue>> Results;
	// The inverse call, built as the batch runs: one entry per instance carrying
	// the parent it had and the value each written parameter held. Anything the
	// instance did not override before is unrestorable (this action has no way
	// to say "remove the override"), which is what bLossy tracks.
	TArray<TSharedPtr<FJsonValue>> InverseInstances;
	bool bLossy = false;
	// A parent written onto an instance that had none is a real change with no
	// expressible inverse, and it reaches the same "nothing to write back"
	// branch as a batch that changed nothing. The two must not share a note.
	bool bParentSetFromNull = false;
	int32 Updated = 0, Failed = 0, Changed = 0, SaveFailed = 0;
	for (const TSharedPtr<FJsonValue>& Entry : *Instances)
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		if (!Entry.IsValid() || !Entry->TryGetObject(Obj) || !Obj) continue;

		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		FString AssetPath = (*Obj)->GetStringField(TEXT("assetPath"));
		Row->SetStringField(TEXT("assetPath"), AssetPath);

		UMaterialInstanceConstant* MIC = LoadMaterialInstanceFromPath(AssetPath);
		if (!MIC)
		{
			Row->SetBoolField(TEXT("ok"), false);
			Row->SetStringField(TEXT("error"), TEXT("not a MaterialInstanceConstant or not found"));
			Results.Add(MakeShared<FJsonValueObject>(Row)); ++Failed; continue;
		}

		TSharedPtr<FJsonObject> InverseEntry = MakeShared<FJsonObject>();
		InverseEntry->SetStringField(TEXT("assetPath"), MIC->GetPathName());
		TArray<TSharedPtr<FJsonValue>> InverseParameters;
		bool bRowChanged = false;

		// An override is explicit only when it sits in the instance's own value
		// array; GetScalarParameterValue answers with the parent's value too,
		// and writing that back would turn an inherited value into an override.
		auto HasExplicitOverride = [MIC](const FName& Name, const FString& Type) -> bool
		{
			if (Type == TEXT("scalar"))
			{
				for (const FScalarParameterValue& P : MIC->ScalarParameterValues) { if (P.ParameterInfo.Name == Name) return true; }
			}
			else if (Type == TEXT("texture"))
			{
				for (const FTextureParameterValue& P : MIC->TextureParameterValues) { if (P.ParameterInfo.Name == Name) return true; }
			}
			else
			{
				for (const FVectorParameterValue& P : MIC->VectorParameterValues) { if (P.ParameterInfo.Name == Name) return true; }
			}
			return false;
		};

		MIC->Modify(true);
		FString ParentPath;
		if ((*Obj)->TryGetStringField(TEXT("parentPath"), ParentPath) && !ParentPath.IsEmpty())
		{
			if (UMaterialInterface* NewParent = LoadAssetByPath<UMaterialInterface>(ParentPath))
			{
				UMaterialInterface* PreviousParent = MIC->Parent;
				if (NewParent != MIC && NewParent != PreviousParent)
				{
					MIC->SetParentEditorOnly(NewParent, true);
					Row->SetStringField(TEXT("parent"), NewParent->GetPathName());
					bRowChanged = true;
					if (PreviousParent)
					{
						InverseEntry->SetStringField(TEXT("parentPath"), PreviousParent->GetPathName());
					}
					else
					{
						// Nothing to reparent back to, and this action cannot
						// clear a parent.
						bLossy = true;
						bParentSetFromNull = true;
						Row->SetBoolField(TEXT("previousParentWasNull"), true);
					}
				}
				else
				{
					Row->SetBoolField(TEXT("parentUnchanged"), true);
				}
			}
			else { Row->SetStringField(TEXT("parentError"), FString::Printf(TEXT("parent not found: %s"), *ParentPath)); }
		}

		int32 ParamsSet = 0;
		const TArray<TSharedPtr<FJsonValue>>* ParamArr = nullptr;
		if ((*Obj)->TryGetArrayField(TEXT("parameters"), ParamArr) && ParamArr)
		{
			for (const TSharedPtr<FJsonValue>& PV : *ParamArr)
			{
				const TSharedPtr<FJsonObject>* PObj = nullptr;
				if (!PV.IsValid() || !PV->TryGetObject(PObj) || !PObj) continue;
				const FString PName = (*PObj)->GetStringField(TEXT("name"));
				const FString PType = (*PObj)->GetStringField(TEXT("type")).ToLower();
				if (PName.IsEmpty()) continue;
				const FMaterialParameterInfo PInfo{ FName(*PName) };
				if (PType == TEXT("scalar"))
				{
					double V = 0; (*PObj)->TryGetNumberField(TEXT("value"), V);
					float PrevScalar = 0.0f;
					const bool bHadValue = MIC->GetScalarParameterValue(PInfo, PrevScalar);
					if (bHadValue && HasExplicitOverride(FName(*PName), TEXT("scalar")))
					{
						TSharedPtr<FJsonObject> Inv = MakeShared<FJsonObject>();
						Inv->SetStringField(TEXT("name"), PName);
						Inv->SetStringField(TEXT("type"), TEXT("scalar"));
						Inv->SetNumberField(TEXT("value"), PrevScalar);
						InverseParameters.Add(MakeShared<FJsonValueObject>(Inv));
					}
					else { bLossy = true; }
					if (!bHadValue || !FMath::IsNearlyEqual(PrevScalar, (float)V)) bRowChanged = true;
					MIC->SetScalarParameterValueEditorOnly(FName(*PName), (float)V); ++ParamsSet;
				}
				else if (PType == TEXT("vector") || PType == TEXT("color") || PType == TEXT("colour"))
				{
					// Same colour shapes the single-instance path accepts (#952),
					// so a batch is never fussier about the payload than one call.
					FLinearColor Color;
					FString SourceField;
					if (TryParseMaterialColorParam(*PObj, Color, SourceField))
					{
						FLinearColor PrevColor;
						const bool bHadValue = MIC->GetVectorParameterValue(PInfo, PrevColor);
						if (bHadValue && HasExplicitOverride(FName(*PName), TEXT("vector")))
						{
							TSharedPtr<FJsonObject> Inv = MakeShared<FJsonObject>();
							Inv->SetStringField(TEXT("name"), PName);
							Inv->SetStringField(TEXT("type"), TEXT("vector"));
							Inv->SetObjectField(TEXT("value"), MCPLinearColorToJsonObject(PrevColor));
							InverseParameters.Add(MakeShared<FJsonValueObject>(Inv));
						}
						else { bLossy = true; }
						if (!bHadValue || !PrevColor.Equals(Color)) bRowChanged = true;
						MIC->SetVectorParameterValueEditorOnly(FName(*PName), Color); ++ParamsSet;
					}
				}
				else if (PType == TEXT("texture"))
				{
					FString TexPath; (*PObj)->TryGetStringField(TEXT("value"), TexPath);
					if (UTexture* Tex = LoadAssetByPath<UTexture>(TexPath))
					{
						UTexture* PrevTexture = nullptr;
						const bool bHadValue = MIC->GetTextureParameterValue(PInfo, PrevTexture);
						if (bHadValue && PrevTexture && HasExplicitOverride(FName(*PName), TEXT("texture")))
						{
							TSharedPtr<FJsonObject> Inv = MakeShared<FJsonObject>();
							Inv->SetStringField(TEXT("name"), PName);
							Inv->SetStringField(TEXT("type"), TEXT("texture"));
							Inv->SetStringField(TEXT("value"), PrevTexture->GetPathName());
							InverseParameters.Add(MakeShared<FJsonValueObject>(Inv));
						}
						else { bLossy = true; }
						if (PrevTexture != Tex) bRowChanged = true;
						MIC->SetTextureParameterValueEditorOnly(FName(*PName), Tex); ++ParamsSet;
					}
				}
			}
		}

		MIC->PostEditChange();
		FString RowSaveError;
		const bool bRowSaved = SaveAssetPackageChecked(MIC, RowSaveError);
		Row->SetBoolField(TEXT("saved"), bRowSaved);
		if (!bRowSaved)
		{
			Row->SetStringField(TEXT("saveError"), RowSaveError);
			++SaveFailed;
		}
		Row->SetBoolField(TEXT("ok"), true);
		Row->SetNumberField(TEXT("parametersSet"), ParamsSet);
		Row->SetBoolField(TEXT("changed"), bRowChanged);
		if (bRowChanged) ++Changed;
		if (InverseParameters.Num() > 0)
		{
			InverseEntry->SetArrayField(TEXT("parameters"), InverseParameters);
		}
		if (InverseParameters.Num() > 0 || InverseEntry->HasField(TEXT("parentPath")))
		{
			InverseInstances.Add(MakeShared<FJsonValueObject>(InverseEntry));
		}
		Results.Add(MakeShared<FJsonValueObject>(Row)); ++Updated;
	}

	auto Result = MCPSuccess();
	Result->SetArrayField(TEXT("results"), Results);
	Result->SetNumberField(TEXT("updated"), Updated);
	Result->SetNumberField(TEXT("failed"), Failed);
	Result->SetNumberField(TEXT("changed"), Changed);
	Result->SetNumberField(TEXT("total"), Instances->Num());
	if (Changed == 0) Result->SetBoolField(TEXT("unchanged"), true);
	if (SaveFailed > 0)
	{
		// A write that stayed in memory is lost on restart, so the batch fails (#931).
		Result->SetBoolField(TEXT("success"), false);
		Result->SetNumberField(TEXT("saveFailed"), SaveFailed);
		Result->SetStringField(TEXT("error"), FString::Printf(
			TEXT("%d instance(s) were changed in memory but not written to disk; each such row carries saveError."), SaveFailed));
	}

	if (InverseInstances.Num() > 0)
	{
		// Rollback: the same batch call, aimed back at the values that were read
		// out of each instance immediately before it was written.
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetArrayField(TEXT("instances"), InverseInstances);
		MCPSetRollback(Result, TEXT("batch_set_material_instances"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), bLossy);
		if (bLossy)
		{
			FString Note = TEXT("The rollback restores every parameter that each instance already overrode explicitly, and every parent that was not null. Parameters an instance did NOT override before are left as overrides at the value this call wrote, because batch_set_material_instances can set an override but cannot remove one - use clear_instance_parameters if an instance has to go back to inheriting everything. Overrides on a Layer or Blend association are restored as Global.");
			if (bParentSetFromNull)
			{
				Note += TEXT(" At least one instance was given a parent where it had none, and that does not come back: this action requires a parentPath to set and cannot clear one. Rows carrying previousParentWasNull name them; clear a parent with editor(set_property) on the instance.");
			}
			Result->SetStringField(TEXT("rollbackNote"), Note);
		}
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), bParentSetFromNull
			? TEXT("Nothing in this batch can be written back. Every parameter written was new to its instance, and at least one instance was given a parent where it had none - batch_set_material_instances requires a parentPath to set and cannot clear one, so that change has no inverse either. Rows carrying previousParentWasNull name the instances affected. Clear a parent with editor(set_property) on the instance if this has to be undone.")
			: TEXT("Nothing in this batch had a previous value that could be written back: every parameter written was new to its instance and every parent was already the one asked for. batch_set_material_instances can add an override but cannot remove one, so there is no call that undoes this."));
	}
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FMaterialHandlers::ClearMaterialInstanceParameters(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	UMaterialInstanceConstant* Instance = LoadMaterialInstanceFromPath(AssetPath);
	if (!Instance)
	{
		return MCPError(FString::Printf(TEXT("Failed to load MaterialInstanceConstant at '%s'"), *AssetPath));
	}

	const int32 BeforeCount = CountTotalMaterialInstanceOverrides(Instance);
	if (BeforeCount == 0)
	{
		auto Noop = MCPSuccess();
		MCPSetExisted(Noop);
		SetMaterialInstanceSummaryFields(Noop, Instance);
		Noop->SetNumberField(TEXT("clearedOverrideCount"), 0);
		return MCPResult(Noop);
	}

	// Snapshot the overrides batch_set_material_instances can write back before
	// they are dropped. Everything else it cannot express is counted so the
	// note can name what will not come back rather than implying a clean undo.
	TArray<TSharedPtr<FJsonValue>> RestorableParameters;
	int32 NonGlobalAssociationCount = 0;
	for (const FScalarParameterValue& Param : Instance->ScalarParameterValues)
	{
		if (Param.ParameterInfo.Association != EMaterialParameterAssociation::GlobalParameter) ++NonGlobalAssociationCount;
		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("name"), Param.ParameterInfo.Name.ToString());
		Entry->SetStringField(TEXT("type"), TEXT("scalar"));
		Entry->SetNumberField(TEXT("value"), Param.ParameterValue);
		RestorableParameters.Add(MakeShared<FJsonValueObject>(Entry));
	}
	for (const FVectorParameterValue& Param : Instance->VectorParameterValues)
	{
		if (Param.ParameterInfo.Association != EMaterialParameterAssociation::GlobalParameter) ++NonGlobalAssociationCount;
		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("name"), Param.ParameterInfo.Name.ToString());
		Entry->SetStringField(TEXT("type"), TEXT("vector"));
		Entry->SetObjectField(TEXT("value"), MCPLinearColorToJsonObject(Param.ParameterValue));
		RestorableParameters.Add(MakeShared<FJsonValueObject>(Entry));
	}
	for (const FTextureParameterValue& Param : Instance->TextureParameterValues)
	{
		if (!Param.ParameterValue) continue;
		if (Param.ParameterInfo.Association != EMaterialParameterAssociation::GlobalParameter) ++NonGlobalAssociationCount;
		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("name"), Param.ParameterInfo.Name.ToString());
		Entry->SetStringField(TEXT("type"), TEXT("texture"));
		Entry->SetStringField(TEXT("value"), Param.ParameterValue->GetPathName());
		RestorableParameters.Add(MakeShared<FJsonValueObject>(Entry));
	}
	const int32 UnrestorableCount = BeforeCount - RestorableParameters.Num();
	const FString InstancePath = Instance->GetPathName();

	Instance->Modify(true);
	Instance->ClearParameterValuesEditorOnly();
	// ClearParameterValuesEditorOnly leaves static switch overrides; an empty static
	// parameter set drops them too, so "every override" includes switches.
	{
		FStaticParameterSet CurrentStatic;
		Instance->GetStaticParameterValues(CurrentStatic);
		bool bHasStaticOverride = false;
		for (const FStaticSwitchParameter& Parameter : CurrentStatic.StaticSwitchParameters) bHasStaticOverride |= Parameter.bOverride;
		if (bHasStaticOverride) Instance->UpdateStaticPermutation(FStaticParameterSet());
	}
	Instance->PostEditChange();
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Instance, SaveError);

	auto Result = MCPSuccess();
	MCPNoteSaveOutcome(Result, InstancePath, bSaved, SaveError);
	MCPSetUpdated(Result);
	SetMaterialInstanceSummaryFields(Result, Instance);
	Result->SetNumberField(TEXT("clearedOverrideCount"), BeforeCount);
	Result->SetArrayField(TEXT("clearedRestorableParameters"), RestorableParameters);
	Result->SetNumberField(TEXT("clearedUnrestorableCount"), UnrestorableCount);

	// Rollback: batch_set_material_instances is the only action that writes many
	// overrides onto one instance in a single call, and its {name, type, value}
	// shape is exactly what was snapshotted above.
	TSharedPtr<FJsonObject> InstanceEntry = MakeShared<FJsonObject>();
	InstanceEntry->SetStringField(TEXT("assetPath"), InstancePath);
	InstanceEntry->SetArrayField(TEXT("parameters"), RestorableParameters);
	TArray<TSharedPtr<FJsonValue>> InstancesArray;
	InstancesArray.Add(MakeShared<FJsonValueObject>(InstanceEntry));
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("instances"), InstancesArray);
	MCPSetRollback(Result, TEXT("batch_set_material_instances"), Payload);

	const bool bLossy = UnrestorableCount > 0 || NonGlobalAssociationCount > 0;
	Result->SetBoolField(TEXT("rollbackLossy"), bLossy);
	if (bLossy)
	{
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("The rollback restores %d scalar/vector/texture override(s). %d cleared override(s) have no shape in batch_set_material_instances (static switches, double-vector, runtime virtual texture, sparse volume texture and font overrides) and do not come back. %d of the restored overrides were on a Layer or Blend association, which the batch writer cannot express, so they return as Global overrides."),
			RestorableParameters.Num(), UnrestorableCount, NonGlobalAssociationCount));
	}
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FMaterialHandlers::ListMaterialStaticSwitches(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	UMaterialInterface* Material = LoadAssetByPath<UMaterialInterface>(AssetPath);
	if (!Material)
	{
		return MCPAssetLoadError(AssetPath, TEXT("MaterialInterface"));
	}

	TArray<TSharedPtr<FJsonValue>> Switches = MaterialStaticSwitchesToJson(Material);
	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("path"), Material->GetPathName());
	Result->SetArrayField(TEXT("staticSwitches"), Switches);
	Result->SetNumberField(TEXT("count"), Switches.Num());
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FMaterialHandlers::SetMaterialStaticSwitch(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString ParameterName;
	if (auto Err = RequireString(Params, TEXT("parameterName"), ParameterName)) return Err;

	// Read before anything can fail (#1057).
	const FMaterialParameterInfo ParameterInfo = MakeMaterialParameterInfoFromParams(Params, ParameterName);

	bool bValue = false;
	if (!TryGetBoolParam(Params, TEXT("value"), bValue))
	{
		return MCPError(TEXT("Missing 'value' bool field for static switch parameter"));
	}

	UMaterialInstanceConstant* Instance = LoadMaterialInstanceFromPath(AssetPath);
	if (!Instance)
	{
		return MCPError(FString::Printf(TEXT("Failed to load MaterialInstanceConstant at '%s'"), *AssetPath));
	}

	bool bPreviousValue = false;
	FGuid PreviousGuid;
	const bool bHadPrevious = Instance->GetStaticSwitchParameterValue(
		FHashedMaterialParameterInfo(ParameterInfo),
		bPreviousValue,
		PreviousGuid);
	if (bHadPrevious && bPreviousValue == bValue)
	{
		auto Noop = MCPSuccess();
		MCPSetExisted(Noop);
		SetMaterialInstanceSummaryFields(Noop, Instance);
		Noop->SetStringField(TEXT("parameterName"), ParameterName);
		Noop->SetBoolField(TEXT("value"), bValue);
		return MCPResult(Noop);
	}

	Instance->Modify(true);
	Instance->SetStaticSwitchParameterValueEditorOnly(ParameterInfo, bValue);
	Instance->PostEditChange();
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Instance, SaveError);

	auto Result = MCPSuccess();
	MCPNoteSaveOutcome(Result, Instance->GetPathName(), bSaved, SaveError);
	MCPSetUpdated(Result);
	SetMaterialInstanceSummaryFields(Result, Instance);
	Result->SetStringField(TEXT("parameterName"), ParameterName);
	Result->SetObjectField(TEXT("parameterInfo"), MaterialParameterInfoToJson(ParameterInfo));
	Result->SetBoolField(TEXT("value"), bValue);
	Result->SetBoolField(TEXT("hadPreviousValue"), bHadPrevious);
	if (bHadPrevious)
	{
		Result->SetBoolField(TEXT("previousValue"), bPreviousValue);

		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), Instance->GetPathName());
		Payload->SetStringField(TEXT("parameterName"), ParameterName);
		Payload->SetStringField(TEXT("association"), MaterialParameterAssociationToString(ParameterInfo.Association));
		Payload->SetNumberField(TEXT("parameterIndex"), ParameterInfo.Index);
		Payload->SetBoolField(TEXT("value"), bPreviousValue);
		MCPSetRollback(Result, TEXT("set_material_static_switch"), Payload);
	}

	// A switch override gives the instance a shader permutation of its own,
	// which compiles here and can fail where the parent does not (#1947).
	MCPMaterialCompile::Report(Result, Instance, MCPMaterialCompile::Finish(Instance), MCPMaterialCompile::EOnError::Warn);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FMaterialHandlers::SetExpressionValue(const TSharedPtr<FJsonObject>& Params)
{
	// Read by the branch the node's class selects, after the graph load. x and y
	// are read with the other top-level components by the colour reader.
	MCPReadParamsAhead(Params, { TEXT("value"), TEXT("color"), TEXT("x"), TEXT("y"), TEXT("parameterName"),
		TEXT("texturePath"), TEXT("uTiling"), TEXT("vTiling"), TEXT("coordinateIndex"), TEXT("propertyName") });
	int32 ExpressionIndex = -1;
	if (!TryGetNumberParam(Params, TEXT("expressionIndex"), ExpressionIndex))
	{
		// Name the call that produces the index rather than only the key that is
		// missing: this action has no name-based address, so a caller who does
		// not already hold an index has nowhere to go from "missing parameter".
		return MCPError(TEXT("Missing required parameter 'expressionIndex'. This action addresses nodes by POSITION in the material's expression list and has no name form; material(list_expressions) reports that list in the same order (list_function_expressions for a MaterialFunction), and add_expression returns the new node's index as expressionIndex."));
	}

	// #1138: a MaterialFunction graph (functionPath) is edited the same way.
	FMaterialGraphTarget Target;
	if (auto Err = ResolveMaterialGraphTarget(Params, Target)) return Err;

	auto Expressions = Target.GetExpressions();

	if (ExpressionIndex < 0 || ExpressionIndex >= Expressions.Num())
	{
		return MCPError(FString::Printf(TEXT("Expression index %d out of range (0-%d)"), ExpressionIndex, Expressions.Num() - 1));
	}

	UMaterialExpression* Expression = Expressions[ExpressionIndex];
	if (!Expression)
	{
		return MCPError(TEXT("Expression at given index is null"));
	}

	Target.PreEdit();

	FString ExpressionClass = Expression->GetClass()->GetName();
	bool bValueSet = false;
	bool bTextureChanged = false;

	auto Result = MCPSuccess();

	// The inverse of a value write is the value that was there. Each branch below
	// reads its own field before overwriting it and fills this payload in the
	// same shape this handler accepts, so the rollback replays through the very
	// branch that made the change. A branch that cannot express its previous
	// state (a TextureSample that had no texture) says so instead.
	TSharedPtr<FJsonObject> RollbackPayload = MakeShared<FJsonObject>();
	bool bRollbackExpressible = false;
	FString RollbackBlockedReason;

	// Handle UMaterialExpressionConstant - has a single float "R" value
	if (UMaterialExpressionConstant* ConstExpr = Cast<UMaterialExpressionConstant>(Expression))
	{
		double Value = 0.0;
		if (TryGetNumberParam(Params, TEXT("value"), Value))
		{
			RollbackPayload->SetNumberField(TEXT("value"), ConstExpr->R);
			bRollbackExpressible = true;
			ConstExpr->R = static_cast<float>(Value);
			bValueSet = true;
			Result->SetNumberField(TEXT("value"), Value);
		}
	}
	// Handle UMaterialExpressionConstant2Vector
	else if (UMaterialExpressionConstant2Vector* Const2Expr = Cast<UMaterialExpressionConstant2Vector>(Expression))
	{
		// #979: this branch used to read only top-level lowercase `r`/`g`, which
		// the tool schema does not declare, so a Constant2Vector had no reachable
		// write path at all while its 3- and 4-component siblings took a `value`
		// object. All three now share one reader, and `{x,y}` works as documented.
		FLinearColor Components;
		FString SourceField;
		if (TryParseMaterialColorParam(Params, Components, SourceField, /*bAllowTopLevelComponents*/ true, /*bColourSpelling*/ false))
		{
			TSharedPtr<FJsonObject> PreviousValue = MakeShared<FJsonObject>();
			PreviousValue->SetNumberField(TEXT("r"), Const2Expr->R);
			PreviousValue->SetNumberField(TEXT("g"), Const2Expr->G);
			RollbackPayload->SetObjectField(TEXT("value"), PreviousValue);
			bRollbackExpressible = true;

			Const2Expr->R = Components.R;
			Const2Expr->G = Components.G;
			bValueSet = true;

			TSharedPtr<FJsonObject> ValueResult = MakeShared<FJsonObject>();
			ValueResult->SetNumberField(TEXT("r"), Const2Expr->R);
			ValueResult->SetNumberField(TEXT("g"), Const2Expr->G);
			Result->SetObjectField(TEXT("value"), ValueResult);
			Result->SetNumberField(TEXT("r"), Const2Expr->R);
			Result->SetNumberField(TEXT("g"), Const2Expr->G);
		}
	}
	// Handle UMaterialExpressionConstant3Vector - has FLinearColor Constant
	else if (UMaterialExpressionConstant3Vector* Const3Expr = Cast<UMaterialExpressionConstant3Vector>(Expression))
	{
		// #444/#979: accept {r,g,b,a}, {R,G,B,A} or {x,y,z,w} under `value` or
		// `color`, an array, UE struct text, or the components at the top level.
		FLinearColor Color;
		FString SourceField;
		if (TryParseMaterialColorParam(Params, Color, SourceField, /*bAllowTopLevelComponents*/ true, /*bColourSpelling*/ false))
		{
			RollbackPayload->SetObjectField(TEXT("value"), MCPLinearColorToJsonObject(Const3Expr->Constant));
			bRollbackExpressible = true;
			Const3Expr->Constant = Color;
			bValueSet = true;
			Result->SetObjectField(TEXT("value"), MCPLinearColorToJsonObject(Const3Expr->Constant));
		}
	}
	// Handle UMaterialExpressionConstant4Vector
	else if (UMaterialExpressionConstant4Vector* Const4Expr = Cast<UMaterialExpressionConstant4Vector>(Expression))
	{
		FLinearColor Color;
		FString SourceField;
		if (TryParseMaterialColorParam(Params, Color, SourceField, /*bAllowTopLevelComponents*/ true, /*bColourSpelling*/ false))
		{
			RollbackPayload->SetObjectField(TEXT("value"), MCPLinearColorToJsonObject(Const4Expr->Constant));
			bRollbackExpressible = true;
			Const4Expr->Constant = Color;
			bValueSet = true;
			Result->SetObjectField(TEXT("value"), MCPLinearColorToJsonObject(Const4Expr->Constant));
		}
	}
	// Handle UMaterialExpressionScalarParameter - has float DefaultValue
	else if (UMaterialExpressionScalarParameter* ScalarParamExpr = Cast<UMaterialExpressionScalarParameter>(Expression))
	{
		double Value = 0.0;
		if (TryGetNumberParam(Params, TEXT("value"), Value))
		{
			RollbackPayload->SetNumberField(TEXT("value"), ScalarParamExpr->DefaultValue);
			bRollbackExpressible = true;
			ScalarParamExpr->DefaultValue = static_cast<float>(Value);
			bValueSet = true;
			Result->SetNumberField(TEXT("value"), Value);
		}

		FString ParamName;
		if (TryGetStringParam(Params, TEXT("parameterName"), ParamName))
		{
			RollbackPayload->SetStringField(TEXT("parameterName"), ScalarParamExpr->ParameterName.ToString());
			bRollbackExpressible = true;
			ScalarParamExpr->ParameterName = FName(*ParamName);
			bValueSet = true;
			Result->SetStringField(TEXT("parameterName"), ParamName);
		}
	}
	// Handle UMaterialExpressionVectorParameter - has FLinearColor DefaultValue
	else if (UMaterialExpressionVectorParameter* VectorParamExpr = Cast<UMaterialExpressionVectorParameter>(Expression))
	{
		FLinearColor Color;
		FString SourceField;
		if (TryParseMaterialColorParam(Params, Color, SourceField, /*bAllowTopLevelComponents*/ false, /*bColourSpelling*/ false))
		{
			RollbackPayload->SetObjectField(TEXT("value"), MCPLinearColorToJsonObject(VectorParamExpr->DefaultValue));
			bRollbackExpressible = true;
			VectorParamExpr->DefaultValue = Color;
			bValueSet = true;
			Result->SetObjectField(TEXT("value"), MCPLinearColorToJsonObject(VectorParamExpr->DefaultValue));
		}

		FString ParamName;
		if (TryGetStringParam(Params, TEXT("parameterName"), ParamName))
		{
			RollbackPayload->SetStringField(TEXT("parameterName"), VectorParamExpr->ParameterName.ToString());
			bRollbackExpressible = true;
			VectorParamExpr->ParameterName = FName(*ParamName);
			bValueSet = true;
			Result->SetStringField(TEXT("parameterName"), ParamName);
		}
	}
	// Handle UMaterialExpressionTextureSample - has UTexture* Texture
	else if (UMaterialExpressionTextureSample* TexSampleExpr = Cast<UMaterialExpressionTextureSample>(Expression))
	{
		FString TexturePath;
		if (TryGetStringParam(Params, TEXT("texturePath"), TexturePath))
		{
			UTexture* Texture = Cast<UTexture>(StaticLoadObject(UTexture::StaticClass(), nullptr, *TexturePath));
			if (!Texture)
			{
				Texture = Cast<UTexture>(StaticLoadObject(UTexture::StaticClass(), nullptr,
					*(TEXT("Texture2D'") + TexturePath + TEXT("'"))));
			}
			if (Texture)
			{
				if (TexSampleExpr->Texture)
				{
					RollbackPayload->SetStringField(TEXT("texturePath"), TexSampleExpr->Texture->GetPathName());
					bRollbackExpressible = true;
				}
				else
				{
					RollbackBlockedReason = TEXT("The TextureSample had no texture before this call, and set_expression_value cannot clear one: an empty texturePath is rejected as an unloadable asset.");
				}
				// #1441: the property-edit path a native texture swap takes. The
				// node's PostEditChangeProperty re-derives the sampler type and
				// texture-reference state that a bare field write leaves stale.
				FProperty* TextureProp = TexSampleExpr->GetClass()->FindPropertyByName(TEXT("Texture"));
				TexSampleExpr->Modify();
				TexSampleExpr->PreEditChange(TextureProp);
				TexSampleExpr->Texture = Texture;
				FPropertyChangedEvent TextureChanged(TextureProp, EPropertyChangeType::ValueSet);
				TexSampleExpr->PostEditChangeProperty(TextureChanged);
				bValueSet = true;
				bTextureChanged = true;
				Result->SetStringField(TEXT("texturePath"), Texture->GetPathName());
				if (const UEnum* SamplerEnum = StaticEnum<EMaterialSamplerType>())
				{
					Result->SetStringField(TEXT("samplerType"), SamplerEnum->GetNameStringByValue(static_cast<int64>(TexSampleExpr->SamplerType.GetValue())));
				}
			}
			else
			{
				Target.CancelEdit();
				return MCPError(FString::Printf(TEXT("Failed to load texture at '%s'"), *TexturePath));
			}
		}
	}
	// Handle UMaterialExpressionTextureCoordinate
	else if (UMaterialExpressionTextureCoordinate* TexCoordExpr = Cast<UMaterialExpressionTextureCoordinate>(Expression))
	{
		double UTiling = 1.0, VTiling = 1.0;
		if (TryGetNumberParam(Params, TEXT("uTiling"), UTiling))
		{
			RollbackPayload->SetNumberField(TEXT("uTiling"), TexCoordExpr->UTiling);
			bRollbackExpressible = true;
			TexCoordExpr->UTiling = static_cast<float>(UTiling);
			bValueSet = true;
		}
		if (TryGetNumberParam(Params, TEXT("vTiling"), VTiling))
		{
			RollbackPayload->SetNumberField(TEXT("vTiling"), TexCoordExpr->VTiling);
			bRollbackExpressible = true;
			TexCoordExpr->VTiling = static_cast<float>(VTiling);
			bValueSet = true;
		}

		int32 CoordinateIndex = 0;
		if (TryGetNumberParam(Params, TEXT("coordinateIndex"), CoordinateIndex))
		{
			RollbackPayload->SetNumberField(TEXT("coordinateIndex"), TexCoordExpr->CoordinateIndex);
			bRollbackExpressible = true;
			TexCoordExpr->CoordinateIndex = CoordinateIndex;
			bValueSet = true;
		}

		if (bValueSet)
		{
			Result->SetNumberField(TEXT("uTiling"), TexCoordExpr->UTiling);
			Result->SetNumberField(TEXT("vTiling"), TexCoordExpr->VTiling);
			Result->SetNumberField(TEXT("coordinateIndex"), TexCoordExpr->CoordinateIndex);
		}
	}

	// #185: Generic UPROPERTY fallback - set arbitrary properties on any expression node
	// by property name (e.g. Noise node Levels, Quality, NoiseFunction, etc.)
	if (!bValueSet)
	{
		FString PropertyName;
		if (TryGetStringParam(Params, TEXT("propertyName"), PropertyName))
		{
			FProperty* Prop = Expression->GetClass()->FindPropertyByName(FName(*PropertyName));
			if (Prop)
			{
				void* ValuePtr = Prop->ContainerPtrToValuePtr<void>(Expression);

				// Determine the string value to import
				FString ValueStr;
				TSharedPtr<FJsonValue> ValueJsonRef = TryGetParam(Params, TEXT("value"));
				if (ValueJsonRef.IsValid())
				{
					if (ValueJsonRef->Type == EJson::String)
					{
						ValueStr = ValueJsonRef->AsString();
					}
					else if (ValueJsonRef->Type == EJson::Boolean)
					{
						ValueStr = ValueJsonRef->AsBool() ? TEXT("True") : TEXT("False");
					}
					else if (ValueJsonRef->Type == EJson::Number)
					{
						ValueStr = FString::SanitizeFloat(ValueJsonRef->AsNumber());
					}
					else
					{
						ValueStr = FString::SanitizeFloat(0.0);
					}
				}
				else
				{
					// Try direct number/bool/string params as fallback
					double NumVal = 0.0;
					bool BoolVal = false;
					if (TryGetNumberParam(Params, TEXT("value"), NumVal))
					{
						ValueStr = FString::SanitizeFloat(NumVal);
					}
					else if (TryGetBoolParam(Params, TEXT("value"), BoolVal))
					{
						ValueStr = BoolVal ? TEXT("True") : TEXT("False");
					}
					else if (!TryGetStringParam(Params, TEXT("value"), ValueStr))
					{
						Target.CancelEdit();
						return MCPError(FString::Printf(TEXT("Found property '%s' on expression '%s' but no 'value' parameter provided"), *PropertyName, *ExpressionClass));
					}
				}

				// Export before import: the same property, read through the same
				// reflection path, produces text this handler will import back.
				FString PreviousValueText;
				Prop->ExportText_Direct(PreviousValueText, ValuePtr, ValuePtr, Expression, PPF_None);

				// Wrapped in the node's own edit notifications, as a details-panel
				// edit is, so nodes that derive state from a property (a texture
				// node's sampler type, a Noise node's outputs) rebuild it.
				Expression->Modify();
				Expression->PreEditChange(Prop);
				const TCHAR* ImportResult = Prop->ImportText_Direct(*ValueStr, ValuePtr, Expression, PPF_None);
				FPropertyChangedEvent PropertyChanged(Prop, EPropertyChangeType::ValueSet);
				Expression->PostEditChangeProperty(PropertyChanged);
				if (ImportResult && CastField<FObjectPropertyBase>(Prop) && Cast<UTexture>(CastField<FObjectPropertyBase>(Prop)->GetObjectPropertyValue(ValuePtr)))
				{
					bTextureChanged = true;
				}
				if (ImportResult)
				{
					bValueSet = true;
					Result->SetStringField(TEXT("propertyName"), PropertyName);
					Result->SetStringField(TEXT("importedValue"), ValueStr);
					Result->SetStringField(TEXT("previousValue"), PreviousValueText);
					// An empty export is not a value that can be handed back:
					// ImportText on an empty string fails for most property
					// types, so the replay would error rather than restore.
					if (!PreviousValueText.IsEmpty())
					{
						RollbackPayload->SetStringField(TEXT("propertyName"), PropertyName);
						RollbackPayload->SetStringField(TEXT("value"), PreviousValueText);
						bRollbackExpressible = true;
					}
					else
					{
						RollbackBlockedReason = FString::Printf(
							TEXT("'%s' exported to an empty string before this call (an empty FString, a None FName or an empty container). Replaying set_expression_value with an empty value would fail its ImportText rather than restore anything, so no inverse is offered."),
							*PropertyName);
					}
				}
				else
				{
					Target.CancelEdit();
					return MCPError(FString::Printf(TEXT("ImportText failed for property '%s' on expression '%s' with value '%s'"), *PropertyName, *ExpressionClass, *ValueStr));
				}
			}
			else
			{
				// List available properties on this expression for discoverability
				TArray<FString> PropNames;
				for (TFieldIterator<FProperty> PropIt(Expression->GetClass()); PropIt; ++PropIt)
				{
					if (PropIt->HasAnyPropertyFlags(CPF_Edit | CPF_BlueprintVisible))
					{
						PropNames.Add(PropIt->GetName());
					}
				}
				Target.CancelEdit();
				return MCPError(FString::Printf(TEXT("Property '%s' not found on expression '%s'. Editable properties: [%s]"),
					*PropertyName, *ExpressionClass, *FString::Join(PropNames, TEXT(", "))));
			}
		}
	}

	if (!bValueSet)
	{
		Target.CancelEdit();
		return MCPError(FString::Printf(TEXT("Could not set value on expression of type '%s'. For known types provide standard value params; for arbitrary expressions pass 'propertyName' + 'value'."), *ExpressionClass));
	}

	// #1441: a texture write recompiles through the editor's RecompileMaterial,
	// which also re-caches child instances with static permutations. Any other
	// write recompiles through PostEdit. Either way the compile is finished and
	// read before the call answers (#1947).
	MCPMaterialCompile::FOutcome Compile;
	if (bTextureChanged && Target.Material)
	{
		Compile = MCPMaterialCompile::Recompile(Target.Material);
	}
	else
	{
		Target.PostEdit();
		if (Target.Material) Compile = MCPMaterialCompile::Finish(Target.Material);
	}

	// #979: the value was written in memory and the package only marked dirty,
	// so a caller who then asked something else to save it could be told the
	// save failed while the write had in fact landed - two answers, neither of
	// them the whole truth. Persist here; a write that did not reach disk fails
	// the call (#931) and still reports the value that was written.
	MCPSetUpdated(Result);
	{
		FString SaveError;
		const bool bSaved = SaveAssetPackageChecked(Target.GetAsset(), SaveError);
		MCPNoteSaveOutcome(Result, Target.GetPathName(), bSaved, SaveError);
	}
	Result->SetStringField(Target.GetPathKey(), Target.GetPathName());
	Result->SetNumberField(TEXT("expressionIndex"), ExpressionIndex);
	Result->SetStringField(TEXT("expressionClass"), ExpressionClass);

	if (bRollbackExpressible)
	{
		// Rollback: the same call with the values read off the node a moment ago.
		// Addressed by expressionIndex, the same key this call was given, so the
		// replay lands on the same node as long as the expression list is intact.
		RollbackPayload->SetStringField(Target.GetPathKey(), Target.GetPathName());
		RollbackPayload->SetNumberField(TEXT("expressionIndex"), ExpressionIndex);
		MCPSetRollback(Result, TEXT("set_expression_value"), RollbackPayload);
		// Not lossy: the value written back is the one read off this node a
		// moment ago. The caveat is a PRECONDITION rather than a loss, because
		// expressionIndex is a position in the material's expression list.
		Result->SetBoolField(TEXT("rollbackLossy"), false);
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("Exact while the expression list is unchanged: the rollback writes the previous value back to index %d, which is the node this call was given. set_expression_value addresses nodes by position, so adding or deleting an expression on this material first shifts what that index names. Re-read list_expressions before rolling back out of order."),
			ExpressionIndex));
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), RollbackBlockedReason.IsEmpty()
			? TEXT("The previous value of this field could not be put into a form set_expression_value accepts, so no inverse call is offered rather than one that would write something else.")
			: RollbackBlockedReason);
	}

	if (Target.Material) MCPMaterialCompile::Report(Result, Target.Material, Compile, MCPMaterialCompile::EOnError::Warn);
	return MCPResult(Result);
}
UMaterialExpression* FMaterialHandlers::FindExpressionByName(UMaterial* Material, const FString& ExpressionName)
{
	if (!Material) return nullptr;
	return FindExpressionInList(Material->GetExpressions(), ExpressionName);
}

UMaterialExpression* FMaterialHandlers::FindExpressionInList(TConstArrayView<TObjectPtr<UMaterialExpression>> Expressions, const FString& ExpressionName)
{
	if (ExpressionName.IsEmpty()) return nullptr;

	// Try matching by description or by Desc first (most specific). Desc is the
	// name add_expression stores and list_expressions reports as `name`; a
	// Constant's GetDescription is its value ("Constant (1)"), never that name.
	for (UMaterialExpression* Expression : Expressions)
	{
		if (Expression && (Expression->GetDescription() == ExpressionName || Expression->Desc == ExpressionName))
		{
			return Expression;
		}
	}

	// Try matching by class name (with or without prefix)
	FString NameWithPrefix = ExpressionName;
	if (!NameWithPrefix.StartsWith(TEXT("MaterialExpression")))
	{
		NameWithPrefix = TEXT("MaterialExpression") + ExpressionName;
	}

	for (UMaterialExpression* Expression : Expressions)
	{
		if (!Expression) continue;
		FString ClassName = Expression->GetClass()->GetName();
		if (ClassName == ExpressionName || ClassName == NameWithPrefix)
		{
			return Expression;
		}
	}

	// Try matching by parameter name for parameter expressions, then by a
	// function input or output name
	for (UMaterialExpression* Expression : Expressions)
	{
		if (!Expression) continue;
		if (const UMaterialExpressionFunctionInput* In = Cast<UMaterialExpressionFunctionInput>(Expression))
		{
			if (In->InputName.ToString() == ExpressionName) return Expression;
			continue;
		}
		if (const UMaterialExpressionFunctionOutput* Out = Cast<UMaterialExpressionFunctionOutput>(Expression))
		{
			if (Out->OutputName.ToString() == ExpressionName) return Expression;
			continue;
		}
		if (UMaterialExpressionScalarParameter* ScalarParam = Cast<UMaterialExpressionScalarParameter>(Expression))
		{
			if (ScalarParam->ParameterName.ToString() == ExpressionName)
			{
				return Expression;
			}
		}
		else if (UMaterialExpressionVectorParameter* VectorParam = Cast<UMaterialExpressionVectorParameter>(Expression))
		{
			if (VectorParam->ParameterName.ToString() == ExpressionName)
			{
				return Expression;
			}
		}
	}

	// Try matching as an index string (e.g. "0", "1", "2")
	if (ExpressionName.IsNumeric())
	{
		int32 Idx = FCString::Atoi(*ExpressionName);
		if (Idx >= 0 && Idx < Expressions.Num())
		{
			return Expressions[Idx];
		}
	}

	// #307: fall back to the engine-assigned UObject name. The MaterialEditor
	// surfaces names like "MaterialExpressionConstant_0" and callers often
	// read those back via read_material_graph then pass them to delete; the
	// previous code only matched class names or descriptions so the lookup
	// failed and delete_expression cheerfully reported alreadyDeleted=true.
	for (UMaterialExpression* Expression : Expressions)
	{
		if (Expression && Expression->GetName() == ExpressionName)
		{
			return Expression;
		}
	}

	return nullptr;
}

// #225, #1004: every usage flag this handler knows comes from the engine own
// reflection rather than from a list written out here. EMaterialUsage is a
// UENUM, so StaticEnum names each enumerator that exists on the engine being
// built against, and the flag is backed by a bUsedWith* UPROPERTY on UMaterial
// whose name follows from the enumerator name.
//
// Two hand-written tables used to do this, one for the names the parser
// accepted and one for the property that clears a flag, and both stopped at the
// twenty enumerators somebody had typed out. VolumetricCloud, Voxels,
// HeterogeneousVolumes, MeshDeformer, Curves and every enumerator a later
// engine adds were reported back as unknown (#1004), and writing them in was
// not open either: naming a 5.8-only enumerator here stops the plugin compiling
// against 5.4.
//
// UMaterial::GetUsageName would have given the same mapping in one call, but it
// is not reachable the same way on every supported engine (a const member on
// UMaterial through 5.7, a static on UMaterialInterface from 5.8) and its
// unhandled arm is UE_LOG(Fatal), which takes the editor down rather than
// returning an error. So do the engine accessors for reading and writing a
// flag. That is what MaterialUsageProperty guards below: an enumerator is only
// admitted once the property behind it resolves on this build, because that
// property IS the member those switches read, and an enumerator without one
// would end the session instead of answering.
namespace
{
	/**
	 * Fold a usage name to the form matching compares on. Case, separators, the
	 * MATUSAGE_ enumerator prefix, the bUsedWith property prefix and a trailing
	 * plural all carry no meaning here: MATUSAGE_SplineMesh is backed by
	 * bUsedWithSplineMeshes, so the plural has to go for the two to meet.
	 */
	static FString MaterialUsageKey(const FString& In)
	{
		FString S = In.ToLower();
		S.ReplaceInline(TEXT("_"), TEXT(""));
		S.ReplaceInline(TEXT(" "), TEXT(""));
		S.RemoveFromStart(TEXT("matusage"));
		S.RemoveFromStart(TEXT("busedwith"));
		S.RemoveFromEnd(TEXT("s"));
		return S;
	}

	/** The enumerator spelling with the MATUSAGE_ prefix off: VolumetricCloud. */
	static FString MaterialUsageShortName(const FString& EnumeratorName)
	{
		FString S = EnumeratorName;
		S.RemoveFromStart(TEXT("MATUSAGE_"));
		return S;
	}

	/**
	 * The bUsedWith* UPROPERTY backing a usage, or empty when this build has
	 * none. The name is resolved against the class rather than assembled and
	 * trusted, so an enumerator the engine spells differently degrades to "no
	 * reflected property" instead of handing the caller a set_property call that
	 * would fail. Both plural forms are tried because the engine uses both:
	 * MATUSAGE_SplineMesh is bUsedWithSplineMeshes while MATUSAGE_StaticMesh is
	 * bUsedWithStaticMesh.
	 */
	static FString MaterialUsageProperty(const FString& EnumeratorName)
	{
		const FString Short = MaterialUsageShortName(EnumeratorName);
		if (Short.IsEmpty()) return FString();
		UClass* const Cls = UMaterial::StaticClass();
		const FString Candidates[] = {
			FString(TEXT("bUsedWith")) + Short,
			FString(TEXT("bUsedWith")) + Short + TEXT("s"),
			FString(TEXT("bUsedWith")) + Short + TEXT("es"),
		};
		for (const FString& Candidate : Candidates)
		{
			if (Cls->FindPropertyByName(FName(*Candidate))) return Candidate;
		}
		return FString();
	}

	/** One usage flag this engine build can actually be asked about. */
	struct FMaterialUsageFlag
	{
		EMaterialUsage Usage;
		FString Name;      // VolumetricCloud
		FString Key;       // volumetriccloud, the form matching compares on
		FString Property;  // bUsedWithVolumetricCloud
	};

	/**
	 * Every EMaterialUsage this build reflects that also has a property behind
	 * it. Built once: the enum and the class are both fixed for the process.
	 */
	static const TArray<FMaterialUsageFlag>& MaterialUsageFlags()
	{
		static const TArray<FMaterialUsageFlag> Flags = []
		{
			TArray<FMaterialUsageFlag> Out;
			const UEnum* const Enum = StaticEnum<EMaterialUsage>();
			if (!Enum) return Out;
			for (int32 Index = 0; Index < Enum->NumEnums(); ++Index)
			{
				// NumEnums counts the generated _MAX sentinel, which is not a flag.
				const FString EnumeratorName = Enum->GetNameStringByIndex(Index);
				if (EnumeratorName.EndsWith(TEXT("_MAX"))) continue;
				const int64 Value = Enum->GetValueByIndex(Index);
				if (Value < 0 || Value >= static_cast<int64>(MATUSAGE_MAX)) continue;
				const FString Property = MaterialUsageProperty(EnumeratorName);
				if (Property.IsEmpty()) continue;
				FMaterialUsageFlag Flag;
				Flag.Usage = static_cast<EMaterialUsage>(Value);
				Flag.Name = MaterialUsageShortName(EnumeratorName);
				Flag.Key = MaterialUsageKey(EnumeratorName);
				Flag.Property = Property;
				Out.Add(MoveTemp(Flag));
			}
			return Out;
		}();
		return Flags;
	}

	/**
	 * Read a usage flag off a material through its reflected property rather than
	 * through UMaterial::GetUsageByFlag, which is a switch whose unhandled arm is
	 * UE_LOG(Fatal). The property is the same member that accessor would read.
	 */
	static bool MaterialUsageIsSet(const UMaterial* Material, const FMaterialUsageFlag& Flag)
	{
		if (!Material) return false;
		const FBoolProperty* const Prop = CastField<FBoolProperty>(
			UMaterial::StaticClass()->FindPropertyByName(FName(*Flag.Property)));
		return Prop ? Prop->GetPropertyValue_InContainer(Material) : false;
	}

	/**
	 * Short forms the surface accepted before the names were derived from the
	 * engine. None can be reached by folding: two are initialisms and
	 * MATUSAGE_Water was spelled watersurface. So they stay written down, and
	 * they stay at all because callers already send them.
	 */
	static FString MaterialUsageAlias(const FString& Key)
	{
		if (Key == TEXT("ism"))          return MaterialUsageKey(TEXT("InstancedStaticMeshes"));
		if (Key == TEXT("vhfm"))         return MaterialUsageKey(TEXT("VirtualHeightfieldMesh"));
		if (Key == TEXT("lidar"))        return MaterialUsageKey(TEXT("LidarPointCloud"));
		if (Key == TEXT("watersurface")) return MaterialUsageKey(TEXT("Water"));
		return FString();
	}

	static const FMaterialUsageFlag* ParseMaterialUsage(const FString& In)
	{
		FString Key = MaterialUsageKey(In);
		if (Key.IsEmpty()) return nullptr;
		const FString Aliased = MaterialUsageAlias(Key);
		if (!Aliased.IsEmpty()) Key = Aliased;

		const TArray<FMaterialUsageFlag>& Flags = MaterialUsageFlags();
		for (const FMaterialUsageFlag& Flag : Flags)
		{
			if (Flag.Key == Key) return &Flag;
		}
		// The names used to be matched with Contains, so "Nanite meshes" landed on
		// Nanite. That leniency is kept for callers already relying on it, but only
		// where it picks exactly one flag: under Contains a string naming two of
		// them silently took whichever the list happened to spell first.
		const FMaterialUsageFlag* Loose = nullptr;
		int32 LooseCount = 0;
		for (const FMaterialUsageFlag& Flag : Flags)
		{
			if (Flag.Key.Contains(Key) || Key.Contains(Flag.Key))
			{
				Loose = &Flag;
				++LooseCount;
			}
		}
		return LooseCount == 1 ? Loose : nullptr;
	}

	// UMaterial::SetMaterialUsage became a one-argument virtual in UE 5.8. The
	// only form before that takes a bNeedsRecompile out param, and the 5.8
	// build keeps it as a deprecated inline shim that forwards and ignores the
	// param. Calling the one-argument form on 5.7 is a hard compile error
	// (C2660), so pick the form the engine in hand actually declares.
	static bool ApplyMaterialUsage(UMaterial* Material, EMaterialUsage Usage)
	{
#if UE_MCP_HAS_5_8_API
		return Material->SetMaterialUsage(Usage);
#else
		bool bNeedsRecompile = false;
		return Material->SetMaterialUsage(bNeedsRecompile, Usage);
#endif
	}
}

// #617 read/write a MaterialExpressionCustom's HLSL Code, named inputs, and
// output type. Omit 'code' (and 'inputs') to read the current node state.
TSharedPtr<FJsonValue> FMaterialHandlers::SetCustomExpression(const TSharedPtr<FJsonObject>& Params)
{
	// Read after the graph load and the node lookup.
	MCPReadParamsAhead(Params, { TEXT("expressionIndex"), TEXT("code"), TEXT("description"), TEXT("outputType"), TEXT("inputs"), TEXT("preserveConnections"),
		TEXT("additionalOutputs"), TEXT("additionalDefines"), TEXT("includeFilePaths") });
	// #2150: the node by description, and its code from a file.
	const FString NodeDescription = OptionalString(Params, TEXT("nodeDescription"));
	const FString CodeFile = OptionalString(Params, TEXT("codeFile"));
	const bool bStripLeadingComments = OptionalBool(Params, TEXT("stripLeadingCommentLines"), false);
	const FString HeaderLine = OptionalString(Params, TEXT("headerLine"));
	// #1138: functionPath targets a Custom node inside a MaterialFunction.
	FMaterialGraphTarget Target;
	if (auto Err = ResolveMaterialGraphTarget(Params, Target)) return Err;
	const FString MaterialPath = Target.GetPathName();

	FString FileCode;
	FString CodeFileFullPath;
	if (!CodeFile.IsEmpty())
	{
		if (HasParam(Params, TEXT("code")))
		{
			return MCPError(TEXT("Pass code or codeFile, not both."));
		}
		CodeFileFullPath = FPaths::IsRelative(CodeFile)
			? FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), CodeFile)
			: FPaths::ConvertRelativePathToFull(CodeFile);
		FPaths::NormalizeFilename(CodeFileFullPath);
		if (!FFileHelper::LoadFileToString(FileCode, *CodeFileFullPath))
		{
			return MCPError(FString::Printf(TEXT("Could not read codeFile '%s' (resolved to %s)."), *CodeFile, *CodeFileFullPath));
		}
		FileCode.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
		TArray<FString> Lines;
		FileCode.ParseIntoArray(Lines, TEXT("\n"), false);
		int32 First = 0;
		if (bStripLeadingComments)
		{
			while (First < Lines.Num() && Lines[First].TrimStart().StartsWith(TEXT("//"))) ++First;
		}
		TArray<FString> Kept;
		if (!HeaderLine.IsEmpty()) Kept.Add(HeaderLine);
		for (int32 i = First; i < Lines.Num(); ++i) Kept.Add(Lines[i]);
		FileCode = FString::Join(Kept, TEXT("\n"));
		while (FileCode.EndsWith(TEXT("\n"))) FileCode.LeftChopInline(1);
	}
	else if (bStripLeadingComments || !HeaderLine.IsEmpty())
	{
		return MCPError(TEXT("stripLeadingCommentLines and headerLine apply to codeFile; pass codeFile."));
	}

	auto Expressions = Target.GetExpressions();
	int32 ExpressionIndex = -1;
	if (!NodeDescription.IsEmpty())
	{
		TArray<int32> Matches;
		TArray<FString> Descriptions;
		for (int32 i = 0; i < Expressions.Num(); ++i)
		{
			const UMaterialExpressionCustom* C = Cast<UMaterialExpressionCustom>(Expressions[i]);
			if (!C) continue;
			Descriptions.Add(FString::Printf(TEXT("%d: '%s'"), i, *C->Description));
			if (C->Description == NodeDescription) Matches.Add(i);
		}
		if (Matches.Num() != 1)
		{
			return MCPError(FString::Printf(TEXT("%d Custom nodes have the description '%s'; it must match exactly one. Custom nodes: [%s]. Pass expressionIndex to pick one."),
				Matches.Num(), *NodeDescription, *FString::Join(Descriptions, TEXT(", "))));
		}
		ExpressionIndex = Matches[0];
	}
	else if (!TryGetNumberParam(Params, TEXT("expressionIndex"), ExpressionIndex))
	{
		return MCPError(TEXT("Pass expressionIndex (index from list_expressions, or list_function_expressions for a MaterialFunction) or nodeDescription"));
	}

	if (ExpressionIndex < 0 || ExpressionIndex >= Expressions.Num())
	{
		return MCPError(FString::Printf(TEXT("Expression index %d out of range (0-%d)"), ExpressionIndex, Expressions.Num() - 1));
	}

	UMaterialExpressionCustom* Custom = Cast<UMaterialExpressionCustom>(Expressions[ExpressionIndex]);
	if (!Custom)
	{
		return MCPError(FString::Printf(TEXT("Expression %d is %s, not a Custom node. Add one with add_expression expressionType=Custom."),
			ExpressionIndex, *Expressions[ExpressionIndex]->GetClass()->GetName()));
	}

	// Everything this call can write, read out first. It is what the rollback
	// replays, and it is also what decides whether anything changed at all -
	// the previous code reported "updated" for a write that set a field to the
	// value it already held.
	const FString PreviousCode = Custom->Code;
	const FString PreviousDescription = Custom->Description;
	const ECustomMaterialOutputType PreviousOutputType = Custom->OutputType;
	TArray<TSharedPtr<FJsonValue>> PreviousInputNames;
	bool bPreviousInputWasWired = false;
	for (const FCustomInput& CI : Custom->Inputs)
	{
		PreviousInputNames.Add(MakeShared<FJsonValueString>(CI.InputName.ToString()));
		if (CI.Input.Expression) bPreviousInputWasWired = true;
	}

	// An output type only round-trips through the rollback if it can be named
	// in the vocabulary the parser below accepts.
	auto OutputTypeToString = [](ECustomMaterialOutputType Type) -> FString
	{
		switch (Type)
		{
		case CMOT_Float1: return TEXT("float1");
		case CMOT_Float2: return TEXT("float2");
		case CMOT_Float3: return TEXT("float3");
		case CMOT_Float4: return TEXT("float4");
		case CMOT_MaterialAttributes: return TEXT("materialattributes");
		default: return FString();
		}
	};

	bool bChanged = false;
	bool bInputsRebuilt = false;

	FString Code;
	const bool bHasCode = CodeFile.IsEmpty() ? TryGetStringParam(Params, TEXT("code"), Code) : (Code = FileCode, true);
	if (bHasCode && Code != PreviousCode)
	{
		Custom->Code = Code;
		bChanged = true;
	}

	FString Description;
	if (TryGetStringParam(Params, TEXT("description"), Description) && Description != PreviousDescription)
	{
		Custom->Description = Description;
		bChanged = true;
	}

	// Output type: CMOT_Float1..4 / CMOT_MaterialAttributes (accept "float3" etc.)
	FString OutputTypeStr;
	if (TryGetStringParam(Params, TEXT("outputType"), OutputTypeStr))
	{
		const FString L = OutputTypeStr.ToLower();
		ECustomMaterialOutputType Requested = PreviousOutputType;
		if (L == TEXT("float1") || L == TEXT("cmot_float1")) Requested = CMOT_Float1;
		else if (L == TEXT("float2") || L == TEXT("cmot_float2")) Requested = CMOT_Float2;
		else if (L == TEXT("float3") || L == TEXT("cmot_float3")) Requested = CMOT_Float3;
		else if (L == TEXT("float4") || L == TEXT("cmot_float4")) Requested = CMOT_Float4;
		else if (L.Contains(TEXT("materialattributes"))) Requested = CMOT_MaterialAttributes;
		if (Requested != PreviousOutputType)
		{
			Custom->OutputType = Requested;
			bChanged = true;
		}
	}

	// Inputs: array of input names (rebuilds the input pin list). #1907: an
	// input that keeps its name keeps its wire, unless preserveConnections is
	// false; the wires that had nowhere to go are reported.
	const bool bPreserveConnections = OptionalBool(Params, TEXT("preserveConnections"), true);
	TArray<TSharedPtr<FJsonValue>> KeptConnections;
	TArray<TSharedPtr<FJsonValue>> DisconnectedInputs;
	const TArray<TSharedPtr<FJsonValue>>* InputsArr = nullptr;
	if (TryGetArrayParam(Params, TEXT("inputs"), InputsArr) && InputsArr)
	{
		TArray<FCustomInput> NewInputs;
		for (const TSharedPtr<FJsonValue>& V : *InputsArr)
		{
			FString InName;
			if (V.IsValid() && V->TryGetString(InName) && !InName.IsEmpty())
			{
				FCustomInput CI;
				CI.InputName = FName(*InName);
				NewInputs.Add(CI);
			}
		}
		TSet<FName> Carried;
		for (FCustomInput& NewInput : NewInputs)
		{
			const FCustomInput* Old = Custom->Inputs.FindByPredicate([&NewInput](const FCustomInput& CI) { return CI.InputName == NewInput.InputName; });
			if (bPreserveConnections && Old && Old->Input.Expression && !Carried.Contains(NewInput.InputName))
			{
				NewInput.Input = Old->Input;
				Carried.Add(NewInput.InputName);
				KeptConnections.Add(MakeShared<FJsonValueString>(NewInput.InputName.ToString()));
			}
		}
		for (const FCustomInput& Old : Custom->Inputs)
		{
			if (!Old.Input.Expression || Carried.Contains(Old.InputName)) continue;
			TSharedPtr<FJsonObject> Lost = MakeShared<FJsonObject>();
			Lost->SetStringField(TEXT("input"), Old.InputName.ToString());
			Lost->SetStringField(TEXT("from"), Old.Input.Expression->GetName());
			Lost->SetNumberField(TEXT("fromOutput"), Old.Input.OutputIndex);
			DisconnectedInputs.Add(MakeShared<FJsonValueObject>(Lost));
		}

		// Same names in the same order, every wire carried: nothing to rebuild.
		bool bSameInputs = NewInputs.Num() == Custom->Inputs.Num() && DisconnectedInputs.Num() == 0;
		for (int32 i = 0; bSameInputs && i < NewInputs.Num(); ++i)
		{
			bSameInputs = NewInputs[i].InputName == Custom->Inputs[i].InputName;
		}
		if (!bSameInputs)
		{
			Custom->Modify();
			Custom->Inputs = MoveTemp(NewInputs);
			bChanged = true;
			bInputsRebuilt = true;
		}
	}

	// #1948: the rest of a Custom node's spec, written the way a node spec in
	// build_material_graph writes it. Each one's previous value goes into the rollback.
	auto DescribeOutputs = [](const UMaterialExpressionCustom* Node)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		for (const FCustomOutput& O : Node->AdditionalOutputs)
		{
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("name"), O.OutputName.ToString());
			Row->SetStringField(TEXT("type"), CustomOutputTypeName((int32)O.OutputType));
			Out.Add(MakeShared<FJsonValueObject>(Row));
		}
		return Out;
	};
	auto DescribeDefines = [](const UMaterialExpressionCustom* Node)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		for (const FCustomDefine& D : Node->AdditionalDefines)
		{
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("name"), D.DefineName);
			Row->SetStringField(TEXT("value"), D.DefineValue);
			Out.Add(MakeShared<FJsonValueObject>(Row));
		}
		return Out;
	};
	auto DescribeIncludes = [](const UMaterialExpressionCustom* Node)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		for (const FString& P : Node->IncludeFilePaths) Out.Add(MakeShared<FJsonValueString>(P));
		return Out;
	};
	auto SameJson = [](const TArray<TSharedPtr<FJsonValue>>& A, const TArray<TSharedPtr<FJsonValue>>& B)
	{
		FString SA, SB;
		auto WA = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&SA);
		FJsonSerializer::Serialize(A, WA);
		auto WB = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&SB);
		FJsonSerializer::Serialize(B, WB);
		return SA == SB;
	};
	const TArray<TSharedPtr<FJsonValue>> PreviousOutputs = DescribeOutputs(Custom);
	const TArray<TSharedPtr<FJsonValue>> PreviousDefines = DescribeDefines(Custom);
	const TArray<TSharedPtr<FJsonValue>> PreviousIncludes = DescribeIncludes(Custom);
	TSharedPtr<FJsonObject> ExtraSpec = MakeShared<FJsonObject>();
	for (const TCHAR* Key : { TEXT("additionalOutputs"), TEXT("additionalDefines"), TEXT("includeFilePaths") })
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (TryGetArrayParam(Params, Key, Arr) && Arr) ExtraSpec->SetArrayField(Key, *Arr);
	}
	bool bOutputsChanged = false, bDefinesChanged = false, bIncludesChanged = false;
	if (ExtraSpec->Values.Num() > 0)
	{
		const TArray<FCustomOutput> SavedOutputs = Custom->AdditionalOutputs;
		const TArray<FCustomDefine> SavedDefines = Custom->AdditionalDefines;
		const TArray<FString> SavedIncludes = Custom->IncludeFilePaths;
		FString SpecError;
		if (!ApplyCustomNodeSpec(Custom, ExtraSpec, SpecError))
		{
			Custom->AdditionalOutputs = SavedOutputs;
			Custom->AdditionalDefines = SavedDefines;
			Custom->IncludeFilePaths = SavedIncludes;
#if UE_MCP_HAS_CUSTOM_EXPRESSION_REBUILD_OUTPUTS
			Custom->RebuildOutputs();
#else
			// Before the export, RebuildOutputs cannot be linked; its PostEditChangeProperty rebuilds the outputs when AdditionalOutputs changes.
			{
				FProperty* OutputsProp = UMaterialExpressionCustom::StaticClass()->FindPropertyByName(TEXT("AdditionalOutputs"));
				FPropertyChangedEvent OutputsChanged(OutputsProp, EPropertyChangeType::ValueSet);
				Custom->PostEditChangeProperty(OutputsChanged);
			}
#endif
			return MCPError(FString::Printf(TEXT("%s. The node's additional outputs, defines and includes are as they were."), *SpecError));
		}
		bOutputsChanged = !SameJson(PreviousOutputs, DescribeOutputs(Custom));
		bDefinesChanged = !SameJson(PreviousDefines, DescribeDefines(Custom));
		bIncludesChanged = !SameJson(PreviousIncludes, DescribeIncludes(Custom));
		bChanged |= bOutputsChanged || bDefinesChanged || bIncludesChanged;
	}

	bool bSaved = true;
	FString SaveError;
	if (bChanged)
	{
		// Named after Inputs when they changed, so an open material editor
		// reconstructs the node's pins.
		FProperty* InputsProp = bInputsRebuilt ? UMaterialExpressionCustom::StaticClass()->FindPropertyByName(TEXT("Inputs")) : nullptr;
		FPropertyChangedEvent CustomChanged(InputsProp, EPropertyChangeType::ValueSet);
		Custom->PostEditChangeProperty(CustomChanged);
		Target.PostEdit();
		Target.GetAsset()->MarkPackageDirty();
		bSaved = SaveAssetPackageChecked(Target.GetAsset(), SaveError);
	}

	auto Result = MCPSuccess();
	if (bChanged)
	{
		MCPSetUpdated(Result);
		MCPNoteSaveOutcome(Result, MaterialPath, bSaved, SaveError);
	}
	else Result->SetBoolField(TEXT("unchanged"), true);
	Result->SetStringField(Target.GetPathKey(), MaterialPath);
	Result->SetNumberField(TEXT("expressionIndex"), ExpressionIndex);
	Result->SetStringField(TEXT("code"), Custom->Code);
	if (!CodeFileFullPath.IsEmpty()) Result->SetStringField(TEXT("codeFile"), CodeFileFullPath);
	Result->SetStringField(TEXT("description"), Custom->Description);
	Result->SetNumberField(TEXT("outputType"), (int32)Custom->OutputType);
	TArray<TSharedPtr<FJsonValue>> InNames;
	for (const FCustomInput& CI : Custom->Inputs)
	{
		InNames.Add(MakeShared<FJsonValueString>(CI.InputName.ToString()));
	}
	Result->SetArrayField(TEXT("inputs"), InNames);
	Result->SetArrayField(TEXT("additionalOutputs"), DescribeOutputs(Custom));
	Result->SetArrayField(TEXT("additionalDefines"), DescribeDefines(Custom));
	Result->SetArrayField(TEXT("includeFilePaths"), DescribeIncludes(Custom));
	if (InputsArr)
	{
		Result->SetArrayField(TEXT("keptConnections"), KeptConnections);
		Result->SetArrayField(TEXT("disconnectedInputs"), DisconnectedInputs);
	}

	if (bChanged)
	{
		// Rollback: write the node back the way it was found. Every field this
		// handler can set is a plain value it read before overwriting.
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(Target.GetPathKey(), MaterialPath);
		Payload->SetNumberField(TEXT("expressionIndex"), ExpressionIndex);
		Payload->SetStringField(TEXT("code"), PreviousCode);
		Payload->SetStringField(TEXT("description"), PreviousDescription);
		const FString PreviousOutputTypeName = OutputTypeToString(PreviousOutputType);
		if (!PreviousOutputTypeName.IsEmpty())
		{
			Payload->SetStringField(TEXT("outputType"), PreviousOutputTypeName);
		}
		if (bInputsRebuilt)
		{
			Payload->SetArrayField(TEXT("inputs"), PreviousInputNames);
		}
		if (bOutputsChanged) Payload->SetArrayField(TEXT("additionalOutputs"), PreviousOutputs);
		if (bDefinesChanged) Payload->SetArrayField(TEXT("additionalDefines"), PreviousDefines);
		if (bIncludesChanged) Payload->SetArrayField(TEXT("includeFilePaths"), PreviousIncludes);
		MCPSetRollback(Result, TEXT("set_custom_expression"), Payload);

		// A wire that survived under its name comes back with the rollback,
		// which carries it by name too. One listed in disconnectedInputs does not.
		const bool bLossy = bInputsRebuilt && bPreviousInputWasWired && DisconnectedInputs.Num() > 0;
		Result->SetBoolField(TEXT("rollbackLossy"), bLossy);
		if (bLossy)
		{
			Result->SetStringField(TEXT("rollbackNote"),
				TEXT("The rollback restores code, description, output type and the input pin names, and the wires listed in keptConnections. The wires in disconnectedInputs had no input of the same name to move to and are not restored. Rewire them with connect_material_expressions targetInput=<name>."));
		}
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("Nothing changed: every field supplied already held the value asked for (or none was supplied, which is the read form of this action). There is nothing to undo."));
	}
	// An edit that leaves the material not compiling says so in a warning: a node whose
	// new inputs are wired by the next call is not compilable in between (#1947).
	if (Target.Material)
	{
		MCPMaterialCompile::Report(Result, Target.Material, MCPMaterialCompile::Finish(Target.Material),
			bChanged ? MCPMaterialCompile::EOnError::Warn : MCPMaterialCompile::EOnError::Report);
	}
	return MCPResult(Result);
}

// #1004: read the usage flags. set_material_usage could turn one on and
// nothing in the surface could say whether it was on, so confirming a flag
// meant execute_python, and on a material instance even that failed:
// get_editor_property finds no bUsedWith* property on a UMaterialInstance,
// because the flags live on the base material an instance resolves to.
//
// Answering for an instance by walking to that base is not a convenience, it
// is the actual semantics - an instance renders through its parent shader map,
// so the parent flags ARE the instance flags - and the response names the
// material they were read from so the answer is not mistaken for one about the
// asset that was asked for.
TSharedPtr<FJsonValue> FMaterialHandlers::GetMaterialUsage(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	UMaterialInterface* const Asset = LoadAssetByPath<UMaterialInterface>(AssetPath);
	if (!Asset) return MCPError(FString::Printf(TEXT("Material not found: %s"), *AssetPath));
	UMaterial* const Material = Asset->GetMaterial();
	if (!Material) return MCPError(FString::Printf(
		TEXT("%s resolves to no base material, so it has no usage flags"), *Asset->GetPathName()));

	const bool bInherited = Material != Asset;

	TArray<TSharedPtr<FJsonValue>> All;
	TArray<TSharedPtr<FJsonValue>> Enabled;
	for (const FMaterialUsageFlag& Flag : MaterialUsageFlags())
	{
		const bool bSet = MaterialUsageIsSet(Material, Flag);
		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("usage"), Flag.Name);
		Entry->SetStringField(TEXT("propertyName"), Flag.Property);
		Entry->SetBoolField(TEXT("enabled"), bSet);
		All.Add(MakeShared<FJsonValueObject>(Entry));
		if (bSet) Enabled.Add(MakeShared<FJsonValueString>(Flag.Name));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), Asset->GetPathName());
	Result->SetStringField(TEXT("materialPath"), Material->GetPathName());
	Result->SetBoolField(TEXT("inherited"), bInherited);
	Result->SetArrayField(TEXT("usages"), All);
	Result->SetArrayField(TEXT("enabled"), Enabled);
	if (bInherited)
	{
		Result->SetStringField(TEXT("inheritedNote"), FString::Printf(
			TEXT("%s is a material instance and carries no usage flags of its own. These were read from the base material %s, which is the shader map the instance renders through, so turning one on means calling set_usage on that material."),
			*Asset->GetPathName(), *Material->GetPathName()));
	}
	Result->SetStringField(TEXT("flagSourceNote"),
		TEXT("The set of flags comes from this engine EMaterialUsage reflection, so it is exactly what this build supports rather than a list the bridge carries. Each entry names the bUsedWith* property behind it, which is what editor(set_property) writes to clear a flag."));
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FMaterialHandlers::SetMaterialUsage(const TSharedPtr<FJsonObject>& Params)
{
	// 'path' is the spec's alias, renamed to assetPath before this runs.
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	TArray<FString> UsagesIn;
	const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
	if (TryGetArrayParam(Params, TEXT("usages"), Arr) && Arr)
	{
		for (const auto& V : *Arr)
		{
			FString S; if (V.IsValid() && V->TryGetString(S)) UsagesIn.Add(S);
		}
	}
	FString Single;
	if (TryGetStringParam(Params, TEXT("usage"), Single)) UsagesIn.Add(Single);

	UMaterial* Material = LoadMaterialFromPath(AssetPath);
	if (!Material) return MCPError(FString::Printf(TEXT("Material not found: %s"), *AssetPath));
	if (UsagesIn.Num() == 0) return MCPError(TEXT("Missing 'usage' or 'usages' array"));

	// No 'enabled' parameter. This action turns flags on and nothing else; the
	// schema used to declare one and this handler never gated on it, so the
	// surface advertised a disable that silently did nothing. Clearing a flag
	// goes through editor(set_property) on the reflected bUsedWith* property,
	// and the exact calls are returned below under clearCalls.

	TArray<FString> Applied, Unknown, AlreadySet;
	TArray<TSharedPtr<FJsonValue>> ClearCalls;
	FString SingleClearProperty;
	for (const FString& U : UsagesIn)
	{
		const FMaterialUsageFlag* const Flag = ParseMaterialUsage(U);
		if (!Flag)
		{
			Unknown.Add(U);
			continue;
		}
		// Read the flag first so the response can say which usages this call
		// actually turned on and which were already on, rather than reporting
		// every requested flag as applied on every replay. The write itself is
		// NOT skipped when the bit is already set: SetMaterialUsage is an ensure
		// that also drives the shader-map recompile, so a material whose bit is
		// set but whose shaders were never compiled is still repaired by a
		// replay. Skipping it would have quietly removed that repair.
		const bool bWasSet = MaterialUsageIsSet(Material, *Flag);
		// The bNeedsRecompile out param is gone in the virtual implementation;
		// the shim that kept it always ignored the value anyway.
		ApplyMaterialUsage(Material, Flag->Usage);
		if (bWasSet)
		{
			AlreadySet.Add(U);
			continue;
		}
		Applied.Add(U);

		// A flag is only admitted once the bUsedWith* property behind it resolves
		// on this build, so every applied flag has one and clearCalls matches
		// applied one for one.
		SingleClearProperty = Flag->Property;
		TSharedPtr<FJsonObject> Call = MakeShared<FJsonObject>();
		Call->SetStringField(TEXT("usage"), U);
		Call->SetStringField(TEXT("objectPath"), Material->GetPathName());
		Call->SetStringField(TEXT("propertyName"), Flag->Property);
		Call->SetBoolField(TEXT("value"), false);
		ClearCalls.Add(MakeShared<FJsonValueObject>(Call));
	}

	Material->PreEditChange(nullptr);
	Material->PostEditChange();
	Material->MarkPackageDirty();
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Material, SaveError);

	auto Result = MCPSuccess();
	MCPNoteSaveOutcome(Result, Material->GetPathName(), bSaved, SaveError);
	if (Applied.Num() > 0) MCPSetUpdated(Result);
	Result->SetStringField(TEXT("assetPath"), Material->GetPathName());
	TArray<TSharedPtr<FJsonValue>> AppliedJ, UnknownJ, AlreadyJ;
	for (const FString& S : Applied)     AppliedJ.Add(MakeShared<FJsonValueString>(S));
	for (const FString& S : Unknown)     UnknownJ.Add(MakeShared<FJsonValueString>(S));
	for (const FString& S : AlreadySet)  AlreadyJ.Add(MakeShared<FJsonValueString>(S));
	Result->SetArrayField(TEXT("applied"), AppliedJ);
	Result->SetArrayField(TEXT("alreadySet"), AlreadyJ);
	if (Unknown.Num() > 0) Result->SetArrayField(TEXT("unknown"), UnknownJ);
	Result->SetArrayField(TEXT("clearCalls"), ClearCalls);
	Result->SetStringField(TEXT("idempotencyNote"),
		TEXT("'applied' lists the flags this call turned on and 'alreadySet' those that were on already. Both are still pushed through SetMaterialUsage, which is an ensure rather than a write: it also drives the shader-map recompile, so a replay repairs a material whose bit is set but whose shaders were never built. That is why a call with an empty 'applied' still recompiles and saves."));

	// set_material_usage itself has no inverse: it only ever turns flags on, and
	// its 'enabled' parameter is echoed back without gating the write, so a
	// rollback naming this action with enabled=false would report success and
	// change nothing. The flags ARE reachable another way - most are backed by a
	// bUsedWith* UPROPERTY on UMaterial, which editor(set_property) can write -
	// so the exact calls are handed back in clearCalls, and a single-flag change
	// gets that call as its rollback outright.
	if (Applied.Num() == 0)
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), AlreadySet.Num() > 0
			? TEXT("No flag was turned on by this call: every usage it recognised was already set. The recompile and save still ran, but there is no flag change to undo.")
			: TEXT("No flag was turned on by this call: none of the usages given was recognised, and they are listed under 'unknown'. Nothing changed, so there is nothing to undo."));
	}
	else if (ClearCalls.Num() == 1 && Applied.Num() == 1)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("objectPath"), Material->GetPathName());
		Payload->SetStringField(TEXT("propertyName"), SingleClearProperty);
		Payload->SetBoolField(TEXT("value"), false);
		MCPSetRollback(Result, TEXT("set_property"), Payload);
		Result->SetBoolField(TEXT("rollbackLossy"), true);
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("set_material_usage cannot clear a flag, so the inverse goes through the reflected property instead: editor(set_property) writes %s=false on the material. That clears the flag but does NOT discard the shader permutations this call had compiled, which stay in the derived data until the next full recompile."),
			*SingleClearProperty));
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("This call turned on %d flag(s) and a rollback record carries one call, so no single inverse is offered. Each one is listed in clearCalls with the exact editor(set_property) arguments that clear it; run them in any order."),
			Applied.Num()));
	}
	return MCPResult(Result);
}

// #225: single-call simple material authoring. Creates the asset, wires
// constant base color / metallic / specular / roughness / emissive, sets
// any requested usage flags, recompiles, and saves - replaces the
// 5+ round-trip create/add_expression/connect/recompile sequence that
// drove repeated 30s timeouts.
TSharedPtr<FJsonValue> FMaterialHandlers::CreateMaterialSimple(const TSharedPtr<FJsonObject>& Params)
{
	FString Name;
	if (auto Err = RequireString(Params, TEXT("name"), Name)) return Err;
	const FString PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game/Materials"));
	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));

	// #2008: a numeric emissive alone wrote (N,N,N), so the glow was always white.
	// The emission now takes a colour, either as emissive itself or as emissiveColor
	// scaled by a numeric emissive. Read before the asset exists, so a bad value
	// refuses the call without leaving a material behind.
	bool bWriteEmission = false;
	FLinearColor Emission(1.f, 1.f, 1.f, 1.f);
	{
		auto ReadColor = [](const TSharedPtr<FJsonValue>& V, FLinearColor& Out) -> bool
		{
			if (!V.IsValid()) return false;
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			if (V->TryGetObject(Obj) && Obj && Obj->IsValid())
			{
				double R = 0, G = 0, B = 0;
				const bool bR = (*Obj)->TryGetNumberField(TEXT("r"), R);
				const bool bG = (*Obj)->TryGetNumberField(TEXT("g"), G);
				const bool bB = (*Obj)->TryGetNumberField(TEXT("b"), B);
				Out = FLinearColor((float)R, (float)G, (float)B, 1.0f);
				return bR || bG || bB;
			}
			const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
			if (V->TryGetArray(Arr) && Arr && Arr->Num() >= 3)
			{
				double C[3] = { 0, 0, 0 };
				for (int32 i = 0; i < 3; ++i) if (!(*Arr)[i].IsValid() || !(*Arr)[i]->TryGetNumber(C[i])) return false;
				Out = FLinearColor((float)C[0], (float)C[1], (float)C[2], 1.0f);
				return true;
			}
			return false;
		};
		const TSharedPtr<FJsonValue> EmissiveValue = TryGetParam(Params, TEXT("emissive"));
		const TSharedPtr<FJsonValue> EmissiveColorValue = TryGetParam(Params, TEXT("emissiveColor"));
		const bool bHasEmissive = EmissiveValue.IsValid() && !EmissiveValue->IsNull();
		const bool bHasEmissiveColor = EmissiveColorValue.IsValid() && !EmissiveColorValue->IsNull();
		if (bHasEmissive || bHasEmissiveColor)
		{
			double Strength = 1.0;
			bool bEmissiveIsColor = false;
			if (bHasEmissive && !EmissiveValue->TryGetNumber(Strength))
			{
				if (!ReadColor(EmissiveValue, Emission))
				{
					return MCPError(TEXT("emissive must be a number or a colour {r,g,b} / [r,g,b]."));
				}
				bEmissiveIsColor = true;
			}
			if (bHasEmissiveColor)
			{
				if (bEmissiveIsColor)
				{
					return MCPError(TEXT("Pass the emission colour once: emissive as a colour, or emissiveColor with an optional numeric emissive to scale it."));
				}
				if (!ReadColor(EmissiveColorValue, Emission))
				{
					return MCPError(TEXT("emissiveColor must be a colour {r,g,b} or [r,g,b]."));
				}
			}
			if (!bEmissiveIsColor)
			{
				Emission = FLinearColor((float)(Emission.R * Strength), (float)(Emission.G * Strength), (float)(Emission.B * Strength), 1.0f);
			}
			bWriteEmission = true;
		}
	}

	UMaterialFactoryNew* Factory = NewObject<UMaterialFactoryNew>();
	auto CreatedRes = MCPCreateAssetIdempotent<UMaterial>(Name, PackagePath, OnConflict, TEXT("Material"), Factory);
	if (CreatedRes.EarlyReturn) return CreatedRes.EarlyReturn;
	UMaterial* Material = CreatedRes.Asset;

	auto AddConstant3 = [Material](double R, double G, double B) -> UMaterialExpressionConstant3Vector*
	{
		UMaterialExpressionConstant3Vector* Expr = NewObject<UMaterialExpressionConstant3Vector>(Material);
		Expr->Constant = FLinearColor((float)R, (float)G, (float)B, 1.0f);
		Material->GetExpressionCollection().AddExpression(Expr);
		return Expr;
	};
	auto AddConstant = [Material](double V) -> UMaterialExpressionConstant*
	{
		UMaterialExpressionConstant* Expr = NewObject<UMaterialExpressionConstant>(Material);
		Expr->R = (float)V;
		Material->GetExpressionCollection().AddExpression(Expr);
		return Expr;
	};

	UMaterialEditorOnlyData* EOD = Material->GetEditorOnlyData();

	const TSharedPtr<FJsonObject>* ColorObj = nullptr;
	if (TryGetObjectParam(Params, TEXT("baseColor"), ColorObj))
	{
		double R = 0.5, G = 0.5, B = 0.5;
		(*ColorObj)->TryGetNumberField(TEXT("r"), R);
		(*ColorObj)->TryGetNumberField(TEXT("g"), G);
		(*ColorObj)->TryGetNumberField(TEXT("b"), B);
		UMaterialExpressionConstant3Vector* C = AddConstant3(R, G, B);
		if (EOD) EOD->BaseColor.Connect(0, C);
	}
	double Roughness = -1, Metallic = -1, Specular = -1;
	if (TryGetNumberParam(Params, TEXT("roughness"), Roughness))
	{
		UMaterialExpressionConstant* Expr = AddConstant(Roughness);
		if (EOD) EOD->Roughness.Connect(0, Expr);
	}
	if (TryGetNumberParam(Params, TEXT("metallic"), Metallic))
	{
		UMaterialExpressionConstant* Expr = AddConstant(Metallic);
		if (EOD) EOD->Metallic.Connect(0, Expr);
	}
	if (TryGetNumberParam(Params, TEXT("specular"), Specular))
	{
		UMaterialExpressionConstant* Expr = AddConstant(Specular);
		if (EOD) EOD->Specular.Connect(0, Expr);
	}
	if (bWriteEmission)
	{
		UMaterialExpressionConstant3Vector* Expr = AddConstant3(Emission.R, Emission.G, Emission.B);
		if (EOD) EOD->EmissiveColor.Connect(0, Expr);
	}

	// Usage flags
	const TArray<TSharedPtr<FJsonValue>>* UsagesArr = nullptr;
	if (TryGetArrayParam(Params, TEXT("usages"), UsagesArr) && UsagesArr)
	{
		for (const auto& V : *UsagesArr)
		{
			FString S; if (V.IsValid() && V->TryGetString(S))
			{
				if (const FMaterialUsageFlag* const Flag = ParseMaterialUsage(S))
				{
					ApplyMaterialUsage(Material, Flag->Usage);
				}
			}
		}
	}

	Material->PreEditChange(nullptr);
	Material->PostEditChange();
	Material->MarkPackageDirty();
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Material, SaveError);

	auto Result = MCPSuccess();
	MCPNoteSaveOutcome(Result, Material->GetPathName(), bSaved, SaveError);
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("assetPath"), Material->GetPathName());
	Result->SetStringField(TEXT("name"), Name);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), Material->GetPathName());
	MCPSetRollback(Result, TEXT("delete_asset"), Payload);
	return MCPResult(Result);
}
