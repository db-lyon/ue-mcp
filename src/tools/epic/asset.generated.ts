// @session independent: Generated declarations of the wrapped Epic tools; data only, with no editor state.
// GENERATED FILE - do not edit.
//
// Written by scripts/generate-epic-actions.mjs from tests/golden/epic-catalog/
// and src/tools/epic/effects.ts. To change what an action DOES, edit the
// effects file and regenerate; to pick up a new engine's toolsets, re-record
// the catalog and regenerate.
//
// These are ordinary actions. They carry a declared effect and real
// parameters, they are in ALL_TOOLS, and they dispatch through the same
// task factory, guards and locks as every hand-written action in this package.
// Each also carries its input schema, which the compact signatures read (#1172).
import { z } from "zod";
import type { ActionSpec } from "../../surface/tool-types.js";
import { bp } from "../../surface/category-tool.js";

const S_epic_add_automatic_layout_blocks = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"nodeNameOrPinPath":{"type":"string"},"layoutIndex":{"type":"integer"},"direction":{"type":"string"}},"required":["objectOrMacro","nodeNameOrPinPath","layoutIndex"]} as const;
const S_epic_add_comment = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"comment":{"type":"string"},"position":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"}}},"size":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"}}},"color":{"type":"object","properties":{"r":{"type":"number"},"g":{"type":"number"},"b":{"type":"number"},"a":{"type":"number"}}}},"required":["objectOrMacro","comment","position","size","color"]} as const;
const S_epic_add_enumerator = {"properties":{"enum":{"type":"object","properties":{"refPath":{}}},"displayName":{"type":"string"}},"required":["enum","displayName"]} as const;
const S_epic_add_gradient = {"properties":{"atlas":{"type":"object","properties":{"refPath":{}}},"gradient":{"type":"object","properties":{"refPath":{}}}},"required":["atlas","gradient"]} as const;
const S_epic_add_input_param = {"properties":{"graph":{"type":"object","properties":{"refPath":{}}},"expressionClass":{"type":"object","properties":{"refPath":{}}},"paramName":{"type":"string"},"posX":{"type":"integer"},"posY":{"type":"integer"}},"required":["graph","expressionClass","paramName"]} as const;
const S_epic_add_key = {"properties":{"curve_table":{"type":"object","properties":{"refPath":{}}},"row_name":{"type":"string"},"key":{"type":"object","properties":{"time":{"type":"number"},"value":{"type":"number"}}}},"required":["curve_table","row_name","key"]} as const;
const S_epic_add_key__1 = {"properties":{"curveTable":{"type":"object","properties":{"refPath":{}}},"rowName":{"type":"string"},"key":{"type":"object","properties":{"time":{"type":"number"},"value":{"type":"number"}}}},"required":["curveTable","rowName","key"]} as const;
const S_epic_add_layout_block = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"nodeNameOrPinPath":{"type":"string"},"layoutIndex":{"type":"integer"},"min":{"type":"object","properties":{"x":{"type":"integer"},"y":{"type":"integer"}}},"max":{"type":"object","properties":{"x":{"type":"integer"},"y":{"type":"integer"}}},"properties":{"type":"object"},"direction":{"type":"string"}},"required":["objectOrMacro","nodeNameOrPinPath","layoutIndex","min","max","properties"]} as const;
const S_epic_add_link = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"outputPinPath":{"type":"string"},"inputPinPath":{"type":"string"}},"required":["objectOrMacro","outputPinPath","inputPinPath"]} as const;
const S_epic_add_macro = {"properties":{"macroLibrary":{"type":"object","properties":{"refPath":{}}},"macroName":{"type":"string"}},"required":["macroLibrary","macroName"]} as const;
const S_epic_add_macro_variable = {"properties":{"macroLibrary":{"type":"object","properties":{"refPath":{}}},"macroName":{"type":"string"},"variableName":{"type":"string"},"direction":{"type":"string"},"pinType":{"type":"string"}},"required":["macroLibrary","macroName","variableName","direction","pinType"]} as const;
const S_epic_add_node = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"nodeType":{"type":"string"},"properties":{"type":"object"},"position":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"}}}},"required":["objectOrMacro","nodeType","properties","position"]} as const;
const S_epic_add_node__texture_graph_tools = {"properties":{"graph":{"type":"object","properties":{"refPath":{}}},"expressionClass":{"type":"object","properties":{"refPath":{}}},"posX":{"type":"integer"},"posY":{"type":"integer"}},"required":["graph","expressionClass"]} as const;
const S_epic_add_object_variable = {"properties":{"struct":{"type":"object","properties":{"refPath":{}}},"objectClass":{"type":"object","properties":{"refPath":{}}},"spec":{"type":"object","properties":{"name":{"type":"string"},"elementType":{"type":"string"},"containerType":{"type":"string","enum":["None","Array","Set","Map"]},"defaultValue":{"type":"string"},"tooltip":{"type":"string"},"bEditableOnInstance":{"type":"boolean"},"bSaveGame":{"type":"boolean"}}}},"required":["struct","objectClass","spec"]} as const;
const S_epic_add_output = {"properties":{"graph":{"type":"object","properties":{"refPath":{}}},"outputName":{"type":"string"},"posX":{"type":"integer"},"posY":{"type":"integer"}},"required":["graph","outputName"]} as const;
const S_epic_add_pin = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"nodeName":{"type":"string"}},"required":["objectOrMacro","nodeName"]} as const;
const S_epic_add_row = {"properties":{"curve_table":{"type":"object","properties":{"refPath":{}}},"row_name":{"type":"string"},"default_value":{"type":"number"}},"required":["curve_table","row_name"]} as const;
const S_epic_add_row__1 = {"properties":{"curveTable":{"type":"object","properties":{"refPath":{}}},"rowName":{"type":"string"},"defaultValue":{"type":"number"}},"required":["curveTable","rowName"]} as const;
const S_epic_add_rows = {"properties":{"data_table":{"type":"object","properties":{"refPath":{}}},"row_names":{"type":"array","items":{"type":"string"}}},"required":["data_table","row_names"]} as const;
const S_epic_add_rows__1 = {"properties":{"dataTable":{"type":"object","properties":{"refPath":{}}},"rowNames":{"type":"array","items":{"type":"string"}}},"required":["dataTable","rowNames"]} as const;
const S_epic_add_struct_variable = {"properties":{"struct":{"type":"object","properties":{"refPath":{}}},"structType":{"type":"object","properties":{"refPath":{}}},"spec":{"type":"object","properties":{"name":{"type":"string"},"elementType":{"type":"string"},"containerType":{"type":"string","enum":["None","Array","Set","Map"]},"defaultValue":{"type":"string"},"tooltip":{"type":"string"},"bEditableOnInstance":{"type":"boolean"},"bSaveGame":{"type":"boolean"}}}},"required":["struct","structType","spec"]} as const;
const S_epic_add_user_asset_tags = {"properties":{"assetPath":{"type":"string"},"tags":{"type":"array","items":{"type":"string"}}},"required":["assetPath","tags"]} as const;
const S_epic_add_variable = {"properties":{"struct":{"type":"object","properties":{"refPath":{}}},"typeName":{"type":"string"},"spec":{"type":"object","properties":{"name":{"type":"string"},"elementType":{"type":"string"},"containerType":{"type":"string","enum":["None","Array","Set","Map"]},"defaultValue":{"type":"string"},"tooltip":{"type":"string"},"bEditableOnInstance":{"type":"boolean"},"bSaveGame":{"type":"boolean"}}}},"required":["struct","typeName","spec"]} as const;
const S_epic_append_box = {"properties":{"component":{"type":"object","properties":{"refPath":{}}},"transform":{"type":"object","properties":{"translation":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"}}},"rotation":{"type":"object","properties":{"pitch":{"type":"number"},"yaw":{"type":"number"},"roll":{"type":"number"}}},"scale3D":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"}}}}},"dimensions":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"}}}},"required":["component","transform","dimensions"]} as const;
const S_epic_append_cone = {"properties":{"component":{"type":"object","properties":{"refPath":{}}},"transform":{"type":"object","properties":{"translation":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"}}},"rotation":{"type":"object","properties":{"pitch":{"type":"number"},"yaw":{"type":"number"},"roll":{"type":"number"}}},"scale3D":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"}}}}},"base_radius":{"type":"number"},"top_radius":{"type":"number"},"height":{"type":"number"}},"required":["component","transform","base_radius","top_radius","height"]} as const;
const S_epic_append_cylinder = {"properties":{"component":{"type":"object","properties":{"refPath":{}}},"transform":{"type":"object","properties":{"translation":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"}}},"rotation":{"type":"object","properties":{"pitch":{"type":"number"},"yaw":{"type":"number"},"roll":{"type":"number"}}},"scale3D":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"}}}}},"radius":{"type":"number"},"height":{"type":"number"}},"required":["component","transform","radius","height"]} as const;
const S_epic_append_disc = {"properties":{"component":{"type":"object","properties":{"refPath":{}}},"transform":{"type":"object","properties":{"translation":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"}}},"rotation":{"type":"object","properties":{"pitch":{"type":"number"},"yaw":{"type":"number"},"roll":{"type":"number"}}},"scale3D":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"}}}}},"radius":{"type":"number"}},"required":["component","transform","radius"]} as const;
const S_epic_append_sphere = {"properties":{"component":{"type":"object","properties":{"refPath":{}}},"transform":{"type":"object","properties":{"translation":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"}}},"rotation":{"type":"object","properties":{"pitch":{"type":"number"},"yaw":{"type":"number"},"roll":{"type":"number"}}},"scale3D":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"}}}}},"radius":{"type":"number"}},"required":["component","transform","radius"]} as const;
const S_epic_append_torus = {"properties":{"component":{"type":"object","properties":{"refPath":{}}},"transform":{"type":"object","properties":{"translation":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"}}},"rotation":{"type":"object","properties":{"pitch":{"type":"number"},"yaw":{"type":"number"},"roll":{"type":"number"}}},"scale3D":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"}}}}},"major_radius":{"type":"number"},"minor_radius":{"type":"number"}},"required":["component","transform","major_radius","minor_radius"]} as const;
const S_epic_apply_instance_to_skeletal_mesh_component = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"componentName":{"type":"string"},"component":{"type":"object","properties":{"refPath":{}}}},"required":["instance","componentName","component"]} as const;
const S_epic_assign_clothing_to_section = {"properties":{"skeletalMeshPath":{"type":"string"},"clothingAssetName":{"type":"string"},"lodIndex":{"type":"integer"},"sectionIndex":{"type":"integer"},"clothingLodIndex":{"type":"integer"}},"required":["skeletalMeshPath","clothingAssetName","lodIndex","sectionIndex","clothingLodIndex"]} as const;
const S_epic_bake_customizable_object_instance = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"outputPath":{"type":"string"},"baseName":{"type":"string"},"bExportAllResources":{"type":"boolean"},"bGenerateConstantMaterialInstances":{"type":"boolean"}},"required":["instance","outputPath"]} as const;
const S_epic_can_edit_asset = {"properties":{"asset_path":{"type":"string"}},"required":["asset_path"]} as const;
const S_epic_compile_customizable_object = {"properties":{"object":{"type":"object","properties":{"refPath":{}}},"bGatherReferences":{"type":"boolean"}},"required":["object"]} as const;
const S_epic_connect_pins = {"properties":{"graph":{"type":"object","properties":{"refPath":{}}},"fromNode":{"type":"object","properties":{"refPath":{}}},"fromPin":{"type":"string"},"toNode":{"type":"object","properties":{"refPath":{}}},"toPin":{"type":"string"}},"required":["graph","fromNode","fromPin","toNode","toPin"]} as const;
const S_epic_convert_clothing_asset_common_to_chaos_cloth_asset = {"properties":{"skeletalMeshPath":{"type":"string"},"clothingAssetName":{"type":"string"},"outputPackagePath":{"type":"string"},"assetName":{"type":"string"}},"required":["skeletalMeshPath","clothingAssetName","outputPackagePath","assetName"]} as const;
const S_epic_create = {"properties":{"folder_path":{"type":"string"},"asset_name":{"type":"string"}},"required":["folder_path","asset_name"]} as const;
const S_epic_create__1 = {"properties":{"folderPath":{"type":"string"},"assetName":{"type":"string"}},"required":["folderPath","assetName"]} as const;
const S_epic_create__data_asset_tools = {"properties":{"folder_path":{"type":"string"},"asset_name":{"type":"string"},"asset_type":{"type":"object","properties":{"refPath":{}}}},"required":["folder_path","asset_name","asset_type"]} as const;
const S_epic_create__data_asset_toolset = {"properties":{"folderPath":{"type":"string"},"assetName":{"type":"string"},"assetType":{"type":"object","properties":{"refPath":{}}}},"required":["folderPath","assetName","assetType"]} as const;
const S_epic_create__data_table_tools = {"properties":{"folder_path":{"type":"string"},"asset_name":{"type":"string"},"schema":{"type":"object","properties":{"refPath":{}}}},"required":["folder_path","asset_name","schema"]} as const;
const S_epic_create__data_table_tools__1 = {"properties":{"folderPath":{"type":"string"},"assetName":{"type":"string"},"schema":{"type":"object","properties":{"refPath":{}}}},"required":["folderPath","assetName","schema"]} as const;
const S_epic_create__string_table_tools = {"properties":{"folder_path":{"type":"string"},"asset_name":{"type":"string"}},"required":["folder_path","asset_name"]} as const;
const S_epic_create__string_table_tools__1 = {"properties":{"folderPath":{"type":"string"},"assetName":{"type":"string"}},"required":["folderPath","assetName"]} as const;
const S_epic_create__user_defined_enum_toolset = {"properties":{"folderPath":{"type":"string"},"assetName":{"type":"string"}},"required":["folderPath","assetName"]} as const;
const S_epic_create__user_defined_struct_toolset = {"properties":{"folderPath":{"type":"string"},"assetName":{"type":"string"}},"required":["folderPath","assetName"]} as const;
const S_epic_create_atlas = {"properties":{"folderPath":{"type":"string"},"assetName":{"type":"string"},"textureSize":{"type":"integer"}},"required":["folderPath","assetName"]} as const;
const S_epic_create_clothing_asset = {"properties":{"skeletalMeshPath":{"type":"string"},"chaosClothAssetPath":{"type":"string"}},"required":["skeletalMeshPath","chaosClothAssetPath"]} as const;
const S_epic_create_customizable_object = {"properties":{"assetPath":{"type":"string"},"parentObject":{"type":"object","properties":{"refPath":{}}},"parentGroupNode":{"type":"string"},"bMakeUniqueName":{"type":"boolean"}},"required":["assetPath"]} as const;
const S_epic_create_customizable_object_instance = {"properties":{"assetPath":{"type":"string"},"object":{"type":"object","properties":{"refPath":{}}},"bMakeUniqueName":{"type":"boolean"}},"required":["assetPath","object"]} as const;
const S_epic_create_folder = {"properties":{"path":{"type":"string"}},"required":["path"]} as const;
const S_epic_create_folder__1 = {"properties":{"path":{"type":"string"}},"required":["path"]} as const;
const S_epic_create_gradient = {"properties":{"folderPath":{"type":"string"},"assetName":{"type":"string"}},"required":["folderPath","assetName"]} as const;
const S_epic_create_macro_library = {"properties":{"assetPath":{"type":"string"},"macroName":{"type":"string"},"bMakeUniqueName":{"type":"boolean"}},"required":["assetPath","macroName"]} as const;
const S_epic_create_texture_graph = {"properties":{"folderPath":{"type":"string"},"assetName":{"type":"string"}},"required":["folderPath","assetName"]} as const;
const S_epic_delete = {"properties":{"path":{"type":"string"}},"required":["path"]} as const;
const S_epic_delete__1 = {"properties":{"path":{"type":"string"}},"required":["path"]} as const;
const S_epic_delete_customizable_object = {"properties":{"assetPath":{"type":"string"}},"required":["assetPath"]} as const;
const S_epic_delete_customizable_object_instance = {"properties":{"assetPath":{"type":"string"}},"required":["assetPath"]} as const;
const S_epic_diff = {"properties":{"oldAssetPath":{"type":"string"},"newAssetPath":{"type":"string"}},"required":["oldAssetPath","newAssetPath"]} as const;
const S_epic_diff__data_asset_toolset = {"properties":{"oldAssetPath":{"type":"string"},"newAssetPath":{"type":"string"}},"required":["oldAssetPath","newAssetPath"]} as const;
const S_epic_diff__data_table_toolset = {"properties":{"oldAssetPath":{"type":"string"},"newAssetPath":{"type":"string"}},"required":["oldAssetPath","newAssetPath"]} as const;
const S_epic_diff__string_table_toolset = {"properties":{"oldAssetPath":{"type":"string"},"newAssetPath":{"type":"string"}},"required":["oldAssetPath","newAssetPath"]} as const;
const S_epic_disconnect_pins = {"properties":{"graph":{"type":"object","properties":{"refPath":{}}},"fromNode":{"type":"object","properties":{"refPath":{}}},"fromPin":{"type":"string"},"toNode":{"type":"object","properties":{"refPath":{}}},"toPin":{"type":"string"}},"required":["graph","fromNode","fromPin","toNode","toPin"]} as const;
const S_epic_duplicate = {"properties":{"path":{"type":"string"},"new_path":{"type":"string"}},"required":["path","new_path"]} as const;
const S_epic_duplicate__1 = {"properties":{"path":{"type":"string"},"newPath":{"type":"string"}},"required":["path","newPath"]} as const;
const S_epic_exists = {"properties":{"path":{"type":"string"}},"required":["path"]} as const;
const S_epic_exists__1 = {"properties":{"path":{"type":"string"}},"required":["path"]} as const;
const S_epic_export_instance_parameters = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}}},"required":["instance"]} as const;
const S_epic_export_png = {"properties":{"texture":{"type":"object","properties":{"refPath":{}}},"filePath":{"type":"string"}},"required":["texture","filePath"]} as const;
const S_epic_export_texture_graph = {"properties":{"graph":{"type":"object","properties":{"refPath":{}}},"outputFolder":{"type":"string"}},"required":["graph","outputFolder"]} as const;
const S_epic_find_assets = {"properties":{"folder_path":{"type":"string"},"name":{"type":"string"},"asset_type":{"type":"object","properties":{"refPath":{}}},"recursive":{"type":"boolean"},"tags":{"type":"object"}},"required":["folder_path","name"]} as const;
const S_epic_find_assets__1 = {"properties":{"filter":{"type":"object","properties":{"folderPath":{"type":"string"},"name":{"type":"string"},"assetType":{"type":"object","properties":{"refPath":{}}},"bRecursive":{"type":"boolean"},"tags":{"type":"array","items":{"type":"object","properties":{"key":{"type":"string"},"value":{"type":"string"}}}},"bEditorOnly":{"type":"boolean"},"maxResults":{"type":"integer"}}}}} as const;
const S_epic_find_similar = {"properties":{"assetPath":{"type":"object","properties":{"refPath":{}}},"classFilter":{"type":"array","items":{"type":"object","properties":{"refPath":{}}}},"pathRegexes":{"type":"array","items":{"type":"string"}},"k":{"type":"integer"}},"required":["assetPath","classFilter","pathRegexes"]} as const;
const S_epic_fix_up_redirectors = {"properties":{"path":{"type":"string"},"bDeleteRedirectors":{"type":"boolean"}},"required":["path"]} as const;
const S_epic_generate_convex_collisions = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}},"hull_count":{"type":"integer"},"max_hull_verts":{"type":"integer"},"hull_precision":{"type":"integer"}},"required":["mesh"]} as const;
const S_epic_generate_convex_collisions__1 = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}},"hullCount":{"type":"integer"},"maxHullVerts":{"type":"integer"},"hullPrecision":{"type":"integer"}},"required":["mesh"]} as const;
const S_epic_generate_lods = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}},"triangle_percents":{"type":"array","items":{"type":"number"}}},"required":["mesh","triangle_percents"]} as const;
const S_epic_generate_lods__1 = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}},"trianglePercents":{"type":"array","items":{"type":"number"}}},"required":["mesh","trianglePercents"]} as const;
const S_epic_get_alpha_stops = {"properties":{"gradient":{"type":"object","properties":{"refPath":{}}}},"required":["gradient"]} as const;
const S_epic_get_anim_class_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"}},"required":["instance","parameterName"]} as const;
const S_epic_get_asset_class = {"properties":{"asset_path":{"type":"string"}},"required":["asset_path"]} as const;
const S_epic_get_asset_class__1 = {"properties":{"assetPath":{"type":"string"}},"required":["assetPath"]} as const;
const S_epic_get_asset_content_roots = {"properties":{"contains":{"type":"string"},"bWritable":{"type":"boolean"}}} as const;
const S_epic_get_asset_tags = {"properties":{"asset_path":{"type":"string"}},"required":["asset_path"]} as const;
const S_epic_get_asset_tags__1 = {"properties":{"assetPath":{"type":"string"}},"required":["assetPath"]} as const;
const S_epic_get_bool_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"}},"required":["instance","parameterName"]} as const;
const S_epic_get_bounds = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}}},"required":["mesh"]} as const;
const S_epic_get_bounds__1 = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}}},"required":["mesh"]} as const;
const S_epic_get_channel_keys = {"properties":{"gradient":{"type":"object","properties":{"refPath":{}}},"channel":{"type":"string","enum":["Red","Green","Blue","Alpha"]}},"required":["gradient","channel"]} as const;
const S_epic_get_collision_complexity = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}}},"required":["mesh"]} as const;
const S_epic_get_color_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"}},"required":["instance","parameterName"]} as const;
const S_epic_get_color_stops = {"properties":{"gradient":{"type":"object","properties":{"refPath":{}}}},"required":["gradient"]} as const;
const S_epic_get_customizable_object_info = {"properties":{"object":{"type":"object","properties":{"refPath":{}}}},"required":["object"]} as const;
const S_epic_get_customizable_object_instance_info = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}}},"required":["instance"]} as const;
const S_epic_get_dependencies = {"properties":{"asset_path":{"type":"string"}},"required":["asset_path"]} as const;
const S_epic_get_dependencies__1 = {"properties":{"assetPath":{"type":"string"}},"required":["assetPath"]} as const;
const S_epic_get_entry = {"properties":{"string_table":{"type":"object","properties":{"refPath":{}}},"key":{"type":"string"}},"required":["string_table","key"]} as const;
const S_epic_get_entry__1 = {"properties":{"stringTable":{"type":"object","properties":{"refPath":{}}},"key":{"type":"string"}},"required":["stringTable","key"]} as const;
const S_epic_get_enum_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"}},"required":["instance","parameterName"]} as const;
const S_epic_get_enumerators = {"properties":{"enum":{"type":"object","properties":{"refPath":{}}}},"required":["enum"]} as const;
const S_epic_get_float_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"}},"required":["instance","parameterName"]} as const;
const S_epic_get_gradients = {"properties":{"atlas":{"type":"object","properties":{"refPath":{}}}},"required":["atlas"]} as const;
const S_epic_get_graph = {"properties":{"graph":{"type":"object","properties":{"refPath":{}}}},"required":["graph"]} as const;
const S_epic_get_graph_info = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}}},"required":["objectOrMacro"]} as const;
const S_epic_get_graph_issues = {"properties":{"graph":{"type":"object","properties":{"refPath":{}}}},"required":["graph"]} as const;
const S_epic_get_instanced_struct_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"}},"required":["instance","parameterName"]} as const;
const S_epic_get_items = {"properties":{"registryName":{"type":"string"},"itemNames":{"type":"array","items":{"type":"string"}}},"required":["registryName","itemNames"]} as const;
const S_epic_get_keys = {"properties":{"curve_table":{"type":"object","properties":{"refPath":{}}},"row_name":{"type":"string"}},"required":["curve_table","row_name"]} as const;
const S_epic_get_keys__1 = {"properties":{"curveTable":{"type":"object","properties":{"refPath":{}}},"rowName":{"type":"string"}},"required":["curveTable","rowName"]} as const;
const S_epic_get_layout_info = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"nodeNameOrPinPath":{"type":"string"},"layoutIndex":{"type":"integer"},"direction":{"type":"string"}},"required":["objectOrMacro","nodeNameOrPinPath","layoutIndex"]} as const;
const S_epic_get_layout_uvinfo = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"nodeNameOrPinPath":{"type":"string"},"layoutIndex":{"type":"integer"},"direction":{"type":"string"}},"required":["objectOrMacro","nodeNameOrPinPath","layoutIndex"]} as const;
const S_epic_get_live_cloth_simulation_stats = {"properties":{}} as const;
const S_epic_get_lod_count = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}}},"required":["mesh"]} as const;
const S_epic_get_lod_count__1 = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}}},"required":["mesh"]} as const;
const S_epic_get_lod_thresholds = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}}},"required":["mesh"]} as const;
const S_epic_get_lod_thresholds__1 = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}}},"required":["mesh"]} as const;
const S_epic_get_macro = {"properties":{"macroLibrary":{"type":"object","properties":{"refPath":{}}},"macroName":{"type":"string"}},"required":["macroLibrary","macroName"]} as const;
const S_epic_get_macro_library_info = {"properties":{"macroLibrary":{"type":"object","properties":{"refPath":{}}}},"required":["macroLibrary"]} as const;
const S_epic_get_material = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}},"slot_name":{"type":"string"}},"required":["mesh","slot_name"]} as const;
const S_epic_get_material__1 = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}},"slotName":{"type":"string"}},"required":["mesh","slotName"]} as const;
const S_epic_get_material_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"}},"required":["instance","parameterName"]} as const;
const S_epic_get_material_slots = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}}},"required":["mesh"]} as const;
const S_epic_get_material_slots__1 = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}}},"required":["mesh"]} as const;
const S_epic_get_metadata_tags = {"properties":{"asset_path":{"type":"string"}},"required":["asset_path"]} as const;
const S_epic_get_metadata_tags__1 = {"properties":{"assetPath":{"type":"string"}},"required":["assetPath"]} as const;
const S_epic_get_namespace = {"properties":{"string_table":{"type":"object","properties":{"refPath":{}}}},"required":["string_table"]} as const;
const S_epic_get_namespace__1 = {"properties":{"stringTable":{"type":"object","properties":{"refPath":{}}}},"required":["stringTable"]} as const;
const S_epic_get_node_info = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"nodeName":{"type":"string"}},"required":["objectOrMacro","nodeName"]} as const;
const S_epic_get_node_type_info = {"properties":{"nodeType":{"type":"string"}},"required":["nodeType"]} as const;
const S_epic_get_plugin_content_paths = {"properties":{"include_engine":{"type":"boolean"}}} as const;
const S_epic_get_primitive_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"}},"required":["instance","parameterName"]} as const;
const S_epic_get_projector_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"}},"required":["instance","parameterName"]} as const;
const S_epic_get_quality_level_min_lod = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}}},"required":["mesh"]} as const;
const S_epic_get_quality_level_min_lod_default = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}}},"required":["mesh"]} as const;
const S_epic_get_referencers = {"properties":{"asset_path":{"type":"string"}},"required":["asset_path"]} as const;
const S_epic_get_referencers__1 = {"properties":{"assetPath":{"type":"string"}},"required":["assetPath"]} as const;
const S_epic_get_registry_info = {"properties":{"registryName":{"type":"string"}},"required":["registryName"]} as const;
const S_epic_get_rows = {"properties":{"data_table":{"type":"object","properties":{"refPath":{}}},"row_names":{"type":"array","items":{"type":"string"}}},"required":["data_table","row_names"]} as const;
const S_epic_get_rows__1 = {"properties":{"dataTable":{"type":"object","properties":{"refPath":{}}},"rowNames":{"type":"array","items":{"type":"string"}}},"required":["dataTable","rowNames"]} as const;
const S_epic_get_schema = {"properties":{"registryName":{"type":"string"}},"required":["registryName"]} as const;
const S_epic_get_schema__data_table_tools = {"properties":{"data_table":{"type":"object","properties":{"refPath":{}}}},"required":["data_table"]} as const;
const S_epic_get_schema__data_table_tools__1 = {"properties":{"dataTable":{"type":"object","properties":{"refPath":{}}}},"required":["dataTable"]} as const;
const S_epic_get_section_clothing = {"properties":{"skeletalMeshPath":{"type":"string"},"lodIndex":{"type":"integer"},"sectionIndex":{"type":"integer"}},"required":["skeletalMeshPath","lodIndex","sectionIndex"]} as const;
const S_epic_get_size = {"properties":{"texture":{"type":"object","properties":{"refPath":{}}}},"required":["texture"]} as const;
const S_epic_get_size__1 = {"properties":{"texture":{"type":"object","properties":{"refPath":{}}}},"required":["texture"]} as const;
const S_epic_get_skeletal_mesh_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"}},"required":["instance","parameterName"]} as const;
const S_epic_get_table_id = {"properties":{"string_table":{"type":"object","properties":{"refPath":{}}}},"required":["string_table"]} as const;
const S_epic_get_table_id__1 = {"properties":{"stringTable":{"type":"object","properties":{"refPath":{}}}},"required":["stringTable"]} as const;
const S_epic_get_texture_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"}},"required":["instance","parameterName"]} as const;
const S_epic_get_tooltip = {"properties":{"struct":{"type":"object","properties":{"refPath":{}}}},"required":["struct"]} as const;
const S_epic_get_transform_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"}},"required":["instance","parameterName"]} as const;
const S_epic_get_triangle_count = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}},"lod_index":{"type":"integer"}},"required":["mesh"]} as const;
const S_epic_get_triangle_count__1 = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}},"lodIndex":{"type":"integer"}},"required":["mesh"]} as const;
const S_epic_get_user_asset_tags = {"properties":{"assetPath":{"type":"string"}},"required":["assetPath"]} as const;
const S_epic_get_vertex_count = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}},"lod_index":{"type":"integer"}},"required":["mesh"]} as const;
const S_epic_get_vertex_count__1 = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}},"lodIndex":{"type":"integer"}},"required":["mesh"]} as const;
const S_epic_get_virtual_paths = {"properties":{"paths":{"type":"array","items":{"type":"string"}}},"required":["paths"]} as const;
const S_epic_import_file = {"properties":{"folder_path":{"type":"string"},"asset_name":{"type":"string"},"source_file":{"type":"string"},"interp_mode":{"type":"string","enum":["RCIM_Linear","RCIM_Constant","RCIM_Cubic","RCIM_None"]}},"required":["folder_path","asset_name","source_file","interp_mode"]} as const;
const S_epic_import_file__1 = {"properties":{"folderPath":{"type":"string"},"assetName":{"type":"string"},"sourceFile":{"type":"string"},"interpMode":{"type":"string","enum":["RCIM_Linear","RCIM_Constant","RCIM_Cubic"]},"bReplaceExisting":{"type":"boolean"},"bSave":{"type":"boolean"}},"required":["folderPath","assetName","sourceFile","interpMode"]} as const;
const S_epic_import_file__data_table_tools = {"properties":{"folder_path":{"type":"string"},"asset_name":{"type":"string"},"source_file":{"type":"string"},"schema":{"type":"object","properties":{"refPath":{}}}},"required":["folder_path","asset_name","source_file","schema"]} as const;
const S_epic_import_file__data_table_tools__1 = {"properties":{"folderPath":{"type":"string"},"assetName":{"type":"string"},"sourceFile":{"type":"string"},"schema":{"type":"object","properties":{"refPath":{}}},"bReplaceExisting":{"type":"boolean"},"bSave":{"type":"boolean"}},"required":["folderPath","assetName","sourceFile","schema"]} as const;
const S_epic_import_file__static_mesh_tools = {"properties":{"folder_path":{"type":"string"},"asset_name":{"type":"string"},"source_file":{"type":"string"},"import_materials":{"type":"boolean"},"import_textures":{"type":"boolean"},"combine_meshes":{"type":"boolean"}},"required":["folder_path","asset_name","source_file"]} as const;
const S_epic_import_file__static_mesh_tools__1 = {"properties":{"folderPath":{"type":"string"},"assetName":{"type":"string"},"sourceFile":{"type":"string"},"bImportMaterials":{"type":"boolean"},"bImportTextures":{"type":"boolean"},"bCombineMeshes":{"type":"boolean"},"bReplaceExisting":{"type":"boolean"},"bSave":{"type":"boolean"},"importUniformScale":{"type":"number"},"bRecomputeNormals":{"type":"boolean"},"bImportCollision":{"type":"boolean"}},"required":["folderPath","assetName","sourceFile"]} as const;
const S_epic_import_file__string_table_tools = {"properties":{"folder_path":{"type":"string"},"asset_name":{"type":"string"},"source_file":{"type":"string"}},"required":["folder_path","asset_name","source_file"]} as const;
const S_epic_import_file__string_table_tools__1 = {"properties":{"folderPath":{"type":"string"},"assetName":{"type":"string"},"sourceFile":{"type":"string"},"bReplaceExisting":{"type":"boolean"},"bSave":{"type":"boolean"}},"required":["folderPath","assetName","sourceFile"]} as const;
const S_epic_import_file__texture_tools = {"properties":{"folder_path":{"type":"string"},"asset_name":{"type":"string"},"source_file":{"type":"string"}},"required":["folder_path","asset_name","source_file"]} as const;
const S_epic_import_file__texture_tools__1 = {"properties":{"folderPath":{"type":"string"},"assetName":{"type":"string"},"sourceFile":{"type":"string"},"bReplaceExisting":{"type":"boolean"},"bSave":{"type":"boolean"}},"required":["folderPath","assetName","sourceFile"]} as const;
const S_epic_import_instance_parameters = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameters":{"type":"string"}},"required":["instance","parameters"]} as const;
const S_epic_is_bitflags = {"properties":{"enum":{"type":"object","properties":{"refPath":{}}}},"required":["enum"]} as const;
const S_epic_is_checked_out = {"properties":{"asset_path":{"type":"string"}},"required":["asset_path"]} as const;
const S_epic_is_dirty = {"properties":{"asset_path":{"type":"string"}},"required":["asset_path"]} as const;
const S_epic_is_dirty__1 = {"properties":{"assetPath":{"type":"string"}},"required":["assetPath"]} as const;
const S_epic_is_nanite_enabled = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}}},"required":["mesh"]} as const;
const S_epic_is_nanite_mesh = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}}},"required":["mesh"]} as const;
const S_epic_list_clothing_assets = {"properties":{"skeletalMeshPath":{"type":"string"}},"required":["skeletalMeshPath"]} as const;
const S_epic_list_data_sources = {"properties":{"registryName":{"type":"string"}},"required":["registryName"]} as const;
const S_epic_list_folders = {"properties":{"root_path":{"type":"string"},"recursive":{"type":"boolean"}},"required":["root_path"]} as const;
const S_epic_list_folders__1 = {"properties":{"rootPath":{"type":"string"},"bRecursive":{"type":"boolean"}},"required":["rootPath"]} as const;
const S_epic_list_input_params = {"properties":{"graph":{"type":"object","properties":{"refPath":{}}}},"required":["graph"]} as const;
const S_epic_list_items = {"properties":{"registryName":{"type":"string"}},"required":["registryName"]} as const;
const S_epic_list_keys = {"properties":{"string_table":{"type":"object","properties":{"refPath":{}}}},"required":["string_table"]} as const;
const S_epic_list_keys__1 = {"properties":{"stringTable":{"type":"object","properties":{"refPath":{}}}},"required":["stringTable"]} as const;
const S_epic_list_node_types = {"properties":{"filter":{"type":"string"},"bOnlyRecommended":{"type":"boolean"}},"required":["filter","bOnlyRecommended"]} as const;
const S_epic_list_node_types__texture_graph_tools = {"properties":{}} as const;
const S_epic_list_outputs = {"properties":{"graph":{"type":"object","properties":{"refPath":{}}}},"required":["graph"]} as const;
const S_epic_list_registries = {"properties":{"structFilter":{"type":"object","properties":{"refPath":{}}}}} as const;
const S_epic_list_rows = {"properties":{"curve_table":{"type":"object","properties":{"refPath":{}}}},"required":["curve_table"]} as const;
const S_epic_list_rows__1 = {"properties":{"curveTable":{"type":"object","properties":{"refPath":{}}}},"required":["curveTable"]} as const;
const S_epic_list_rows__data_table_tools = {"properties":{"data_table":{"type":"object","properties":{"refPath":{}}}},"required":["data_table"]} as const;
const S_epic_list_rows__data_table_tools__1 = {"properties":{"dataTable":{"type":"object","properties":{"refPath":{}}}},"required":["dataTable"]} as const;
const S_epic_list_runtime_sources = {"properties":{"registryName":{"type":"string"}},"required":["registryName"]} as const;
const S_epic_list_variables = {"properties":{"struct":{"type":"object","properties":{"refPath":{}}}},"required":["struct"]} as const;
const S_epic_load_asset = {"properties":{"asset_path":{"type":"string"}},"required":["asset_path"]} as const;
const S_epic_load_asset__1 = {"properties":{"assetPath":{"type":"string"}},"required":["assetPath"]} as const;
const S_epic_move = {"properties":{"path":{"type":"string"},"new_path":{"type":"string"}},"required":["path","new_path"]} as const;
const S_epic_move__1 = {"properties":{"path":{"type":"string"},"newPath":{"type":"string"}},"required":["path","newPath"]} as const;
const S_epic_move_enumerator = {"properties":{"enum":{"type":"object","properties":{"refPath":{}}},"fromIndex":{"type":"integer"},"toIndex":{"type":"integer"}},"required":["enum","fromIndex","toIndex"]} as const;
const S_epic_move_variable = {"properties":{"struct":{"type":"object","properties":{"refPath":{}}},"variableName":{"type":"string"},"relativeToName":{"type":"string"},"bAbove":{"type":"boolean"}},"required":["struct","variableName","relativeToName","bAbove"]} as const;
const S_epic_randomize_instance_parameters = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"seed":{"type":"integer"}},"required":["instance","seed"]} as const;
const S_epic_read_file = {"properties":{"file_path":{"type":"string"}},"required":["file_path"]} as const;
const S_epic_read_texture = {"properties":{"texture":{"type":"object","properties":{"refPath":{}}}},"required":["texture"]} as const;
const S_epic_reload_asset = {"properties":{"assetPath":{"type":"string"}},"required":["assetPath"]} as const;
const S_epic_remove_all_links = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"pinPath":{"type":"string"},"direction":{"type":"string"}},"required":["objectOrMacro","pinPath"]} as const;
const S_epic_remove_clothing_from_section = {"properties":{"skeletalMeshPath":{"type":"string"},"lodIndex":{"type":"integer"},"sectionIndex":{"type":"integer"}},"required":["skeletalMeshPath","lodIndex","sectionIndex"]} as const;
const S_epic_remove_collisions = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}}},"required":["mesh"]} as const;
const S_epic_remove_collisions__1 = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}}},"required":["mesh"]} as const;
const S_epic_remove_entry = {"properties":{"string_table":{"type":"object","properties":{"refPath":{}}},"key":{"type":"string"}},"required":["string_table","key"]} as const;
const S_epic_remove_entry__1 = {"properties":{"stringTable":{"type":"object","properties":{"refPath":{}}},"key":{"type":"string"}},"required":["stringTable","key"]} as const;
const S_epic_remove_enumerator = {"properties":{"enum":{"type":"object","properties":{"refPath":{}}},"index":{"type":"integer"}},"required":["enum","index"]} as const;
const S_epic_remove_gradient = {"properties":{"atlas":{"type":"object","properties":{"refPath":{}}},"gradient":{"type":"object","properties":{"refPath":{}}}},"required":["atlas","gradient"]} as const;
const S_epic_remove_input_param = {"properties":{"graph":{"type":"object","properties":{"refPath":{}}},"paramName":{"type":"string"}},"required":["graph","paramName"]} as const;
const S_epic_remove_layout_blocks = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"nodeNameOrPinPath":{"type":"string"},"layoutIndex":{"type":"integer"},"blockIds":{"type":"array","items":{"type":"string"}},"direction":{"type":"string"}},"required":["objectOrMacro","nodeNameOrPinPath","layoutIndex","blockIds"]} as const;
const S_epic_remove_link = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"outputPinPath":{"type":"string"},"inputPinPath":{"type":"string"}},"required":["objectOrMacro","outputPinPath","inputPinPath"]} as const;
const S_epic_remove_lods = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}}},"required":["mesh"]} as const;
const S_epic_remove_lods__1 = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}}},"required":["mesh"]} as const;
const S_epic_remove_macro = {"properties":{"macroLibrary":{"type":"object","properties":{"refPath":{}}},"macroName":{"type":"string"}},"required":["macroLibrary","macroName"]} as const;
const S_epic_remove_macro_variable = {"properties":{"macroLibrary":{"type":"object","properties":{"refPath":{}}},"macroName":{"type":"string"},"variableName":{"type":"string"},"direction":{"type":"string"}},"required":["macroLibrary","macroName","variableName"]} as const;
const S_epic_remove_node = {"properties":{"graph":{"type":"object","properties":{"refPath":{}}},"node":{"type":"object","properties":{"refPath":{}}}},"required":["graph","node"]} as const;
const S_epic_remove_nodes = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"nodeNames":{"type":"array","items":{"type":"string"}}},"required":["objectOrMacro","nodeNames"]} as const;
const S_epic_remove_output = {"properties":{"graph":{"type":"object","properties":{"refPath":{}}},"outputName":{"type":"string"}},"required":["graph","outputName"]} as const;
const S_epic_remove_pin = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"pinPath":{"type":"string"},"direction":{"type":"string"}},"required":["objectOrMacro","pinPath"]} as const;
const S_epic_remove_row = {"properties":{"curve_table":{"type":"object","properties":{"refPath":{}}},"row_name":{"type":"string"}},"required":["curve_table","row_name"]} as const;
const S_epic_remove_row__1 = {"properties":{"curveTable":{"type":"object","properties":{"refPath":{}}},"rowName":{"type":"string"}},"required":["curveTable","rowName"]} as const;
const S_epic_remove_rows = {"properties":{"data_table":{"type":"object","properties":{"refPath":{}}},"row_names":{"type":"array","items":{"type":"string"}}},"required":["data_table","row_names"]} as const;
const S_epic_remove_rows__1 = {"properties":{"dataTable":{"type":"object","properties":{"refPath":{}}},"rowNames":{"type":"array","items":{"type":"string"}}},"required":["dataTable","rowNames"]} as const;
const S_epic_remove_user_asset_tags = {"properties":{"assetPath":{"type":"string"},"tags":{"type":"array","items":{"type":"string"}}},"required":["assetPath","tags"]} as const;
const S_epic_remove_variable = {"properties":{"struct":{"type":"object","properties":{"refPath":{}}},"variableName":{"type":"string"}},"required":["struct","variableName"]} as const;
const S_epic_rename_row = {"properties":{"curve_table":{"type":"object","properties":{"refPath":{}}},"row_name":{"type":"string"},"new_row_name":{"type":"string"}},"required":["curve_table","row_name","new_row_name"]} as const;
const S_epic_rename_row__1 = {"properties":{"curveTable":{"type":"object","properties":{"refPath":{}}},"rowName":{"type":"string"},"newRowName":{"type":"string"}},"required":["curveTable","rowName","newRowName"]} as const;
const S_epic_rename_rows = {"properties":{"data_table":{"type":"object","properties":{"refPath":{}}},"renames":{"type":"object"}},"required":["data_table","renames"]} as const;
const S_epic_rename_rows__1 = {"properties":{"dataTable":{"type":"object","properties":{"refPath":{}}},"renames":{"type":"object"}},"required":["dataTable","renames"]} as const;
const S_epic_rename_variable = {"properties":{"struct":{"type":"object","properties":{"refPath":{}}},"oldName":{"type":"string"},"newName":{"type":"string"}},"required":["struct","oldName","newName"]} as const;
const S_epic_reset_instance_parameters = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterNames":{"type":"array","items":{"type":"string"}}},"required":["instance","parameterNames"]} as const;
const S_epic_sample_gradient = {"properties":{"gradient":{"type":"object","properties":{"refPath":{}}},"time":{"type":"number"}},"required":["gradient","time"]} as const;
const S_epic_save_asset = {"properties":{"assetPath":{"type":"string"}},"required":["assetPath"]} as const;
const S_epic_save_assets = {"properties":{"asset_paths":{"type":"array","items":{"type":"string"}}},"required":["asset_paths"]} as const;
const S_epic_search = {"properties":{"query":{"type":"string"},"classFilter":{"type":"array","items":{"type":"object","properties":{"refPath":{}}}},"pathRegexes":{"type":"array","items":{"type":"string"}},"k":{"type":"integer"}},"required":["query","classFilter","pathRegexes"]} as const;
const S_epic_search_row_structs = {"properties":{"struct_name":{"type":"string"}}} as const;
const S_epic_search_row_structs__1 = {"properties":{"structName":{"type":"string"}}} as const;
const S_epic_set_alpha_stops = {"properties":{"gradient":{"type":"object","properties":{"refPath":{}}},"stops":{"type":"array","items":{"type":"object","properties":{"time":{"type":"number"},"alpha":{"type":"number"},"interpMode":{"type":"string","enum":["RCIM_Linear","RCIM_Constant","RCIM_Cubic"]}}}}},"required":["gradient","stops"]} as const;
const S_epic_set_anim_class_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"},"value":{"type":"object","properties":{"refPath":{}}}},"required":["instance","parameterName"]} as const;
const S_epic_set_bitflags = {"properties":{"enum":{"type":"object","properties":{"refPath":{}}},"bEnabled":{"type":"boolean"}},"required":["enum","bEnabled"]} as const;
const S_epic_set_bool_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"},"value":{"type":"boolean"}},"required":["instance","parameterName","value"]} as const;
const S_epic_set_channel_keys = {"properties":{"gradient":{"type":"object","properties":{"refPath":{}}},"channel":{"type":"string","enum":["Red","Green","Blue","Alpha"]},"keys":{"type":"array","items":{"type":"object","properties":{"interpMode":{"type":"string","enum":["RCIM_Linear","RCIM_Constant","RCIM_Cubic"]},"tangentMode":{"type":"string","enum":["RCTM_Auto","RCTM_User","RCTM_Break","RCTM_SmartAuto"]},"tangentWeightMode":{"type":"string","enum":["RCTWM_WeightedNone","RCTWM_WeightedArrive","RCTWM_WeightedLeave","RCTWM_WeightedBoth"]},"time":{"type":"number"},"value":{"type":"number"},"arriveTangent":{"type":"number"},"arriveTangentWeight":{"type":"number"},"leaveTangent":{"type":"number"},"leaveTangentWeight":{"type":"number"}}}}},"required":["gradient","channel","keys"]} as const;
const S_epic_set_collision_complexity = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}},"complexity":{"type":"string","enum":["CTF_UseDefault","CTF_UseSimpleAndComplex","CTF_UseSimpleAsComplex","CTF_UseComplexAsSimple"]}},"required":["mesh","complexity"]} as const;
const S_epic_set_color_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"},"value":{"type":"object","properties":{"r":{"type":"number"},"g":{"type":"number"},"b":{"type":"number"},"a":{"type":"number"}}}},"required":["instance","parameterName","value"]} as const;
const S_epic_set_color_stops = {"properties":{"gradient":{"type":"object","properties":{"refPath":{}}},"stops":{"type":"array","items":{"type":"object","properties":{"time":{"type":"number"},"color":{"type":"object","properties":{"r":{"type":"number"},"g":{"type":"number"},"b":{"type":"number"},"a":{"type":"number"}}},"interpMode":{"type":"string","enum":["RCIM_Linear","RCIM_Constant","RCIM_Cubic"]}}}}},"required":["gradient","stops"]} as const;
const S_epic_set_customizable_object_properties = {"properties":{"object":{"type":"object","properties":{"refPath":{}}},"properties":{"type":"object"}},"required":["object","properties"]} as const;
const S_epic_set_display_name = {"properties":{"enum":{"type":"object","properties":{"refPath":{}}},"index":{"type":"integer"},"displayName":{"type":"string"}},"required":["enum","index","displayName"]} as const;
const S_epic_set_entry = {"properties":{"string_table":{"type":"object","properties":{"refPath":{}}},"key":{"type":"string"},"value":{"type":"string"}},"required":["string_table","key","value"]} as const;
const S_epic_set_entry__1 = {"properties":{"stringTable":{"type":"object","properties":{"refPath":{}}},"key":{"type":"string"},"value":{"type":"string"}},"required":["stringTable","key","value"]} as const;
const S_epic_set_enum_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"},"value":{"type":"string"}},"required":["instance","parameterName","value"]} as const;
const S_epic_set_external_pin_source = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"nodeName":{"type":"string"},"sourceObject":{"type":"object","properties":{"refPath":{}}},"exposePinNodeName":{"type":"string"}},"required":["objectOrMacro","nodeName","sourceObject","exposePinNodeName"]} as const;
const S_epic_set_float_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"},"value":{"type":"number"}},"required":["instance","parameterName","value"]} as const;
const S_epic_set_gradients = {"properties":{"atlas":{"type":"object","properties":{"refPath":{}}},"gradients":{"type":"array","items":{"type":"object","properties":{"refPath":{}}}}},"required":["atlas","gradients"]} as const;
const S_epic_set_instance_customizable_object = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"object":{"type":"object","properties":{"refPath":{}}}},"required":["instance","object"]} as const;
const S_epic_set_instance_state = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"state":{"type":"string"}},"required":["instance","state"]} as const;
const S_epic_set_instanced_struct_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"},"value":{"type":"object","properties":{"_structType":{"type":"string"}}}},"required":["instance","parameterName","value"]} as const;
const S_epic_set_keys = {"properties":{"curve_table":{"type":"object","properties":{"refPath":{}}},"row_name":{"type":"string"},"keys":{"type":"array","items":{"type":"object","properties":{"time":{"type":"number"},"value":{"type":"number"}}}}},"required":["curve_table","row_name","keys"]} as const;
const S_epic_set_keys__1 = {"properties":{"curveTable":{"type":"object","properties":{"refPath":{}}},"rowName":{"type":"string"},"keys":{"type":"array","items":{"type":"object","properties":{"time":{"type":"number"},"value":{"type":"number"}}}}},"required":["curveTable","rowName","keys"]} as const;
const S_epic_set_layout_block_properties = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"nodeNameOrPinPath":{"type":"string"},"layoutIndex":{"type":"integer"},"blockIds":{"type":"array","items":{"type":"string"}},"properties":{"type":"object"},"direction":{"type":"string"}},"required":["objectOrMacro","nodeNameOrPinPath","layoutIndex","blockIds","properties"]} as const;
const S_epic_set_layout_properties = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"nodeNameOrPinPath":{"type":"string"},"layoutIndex":{"type":"integer"},"properties":{"type":"object"},"direction":{"type":"string"}},"required":["objectOrMacro","nodeNameOrPinPath","layoutIndex","properties"]} as const;
const S_epic_set_lod_thresholds = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}},"thresholds":{"type":"array","items":{"type":"number"}}},"required":["mesh","thresholds"]} as const;
const S_epic_set_lod_thresholds__1 = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}},"thresholds":{"type":"array","items":{"type":"number"}}},"required":["mesh","thresholds"]} as const;
const S_epic_set_macro_properties = {"properties":{"macroLibrary":{"type":"object","properties":{"refPath":{}}},"macroName":{"type":"string"},"properties":{"type":"object"}},"required":["macroLibrary","macroName","properties"]} as const;
const S_epic_set_macro_variable_properties = {"properties":{"macroLibrary":{"type":"object","properties":{"refPath":{}}},"macroName":{"type":"string"},"variableName":{"type":"string"},"properties":{"type":"object"},"direction":{"type":"string"}},"required":["macroLibrary","macroName","variableName","properties"]} as const;
const S_epic_set_material = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}},"slot_name":{"type":"string"},"material":{"type":"object","properties":{"refPath":{}}}},"required":["mesh","slot_name","material"]} as const;
const S_epic_set_material__1 = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}},"slotName":{"type":"string"},"material":{"type":"object","properties":{"refPath":{}}}},"required":["mesh","slotName","material"]} as const;
const S_epic_set_material_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"},"value":{"type":"object","properties":{"refPath":{}}}},"required":["instance","parameterName"]} as const;
const S_epic_set_nanite_enabled = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}},"enabled":{"type":"boolean"}},"required":["mesh","enabled"]} as const;
const S_epic_set_nanite_enabled__1 = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}},"bEnabled":{"type":"boolean"}},"required":["mesh","bEnabled"]} as const;
const S_epic_set_node_alias = {"properties":{"node":{"type":"object","properties":{"refPath":{}}},"newAlias":{"type":"string"}},"required":["node","newAlias"]} as const;
const S_epic_set_node_comment = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"nodeName":{"type":"string"},"comment":{"type":"string"}},"required":["objectOrMacro","nodeName","comment"]} as const;
const S_epic_set_node_position = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"nodeName":{"type":"string"},"position":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"}}}},"required":["objectOrMacro","nodeName","position"]} as const;
const S_epic_set_node_properties = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"nodeName":{"type":"string"},"properties":{"type":"object"}},"required":["objectOrMacro","nodeName","properties"]} as const;
const S_epic_set_output_settings = {"properties":{"outputNode":{"type":"object","properties":{"refPath":{}}},"baseName":{"type":"string"},"folderPath":{"type":"string"},"presetType":{"type":"string","enum":["None","Diffuse","Emissive","FX","Normal","MaskComp","Specular","Tangent"]}},"required":["outputNode","baseName","folderPath","presetType"]} as const;
const S_epic_set_parent_object = {"properties":{"object":{"type":"object","properties":{"refPath":{}}},"parentObject":{"type":"object","properties":{"refPath":{}}},"parentGroupNode":{"type":"string"}},"required":["object"]} as const;
const S_epic_set_pin_hidden = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"pinPath":{"type":"string"},"bHidden":{"type":"boolean"},"direction":{"type":"string"}},"required":["objectOrMacro","pinPath","bHidden"]} as const;
const S_epic_set_pin_name = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"pinPath":{"type":"string"},"name":{"type":"string"},"direction":{"type":"string"}},"required":["objectOrMacro","pinPath","name"]} as const;
const S_epic_set_pin_properties = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"pinPath":{"type":"string"},"properties":{"type":"object"},"direction":{"type":"string"}},"required":["objectOrMacro","pinPath","properties"]} as const;
const S_epic_set_pin_type = {"properties":{"objectOrMacro":{"type":"object","properties":{"refPath":{}}},"pinPath":{"type":"string"},"pinType":{"type":"string"},"pinSubType":{"type":"string"},"direction":{"type":"string"}},"required":["objectOrMacro","pinPath","pinType"]} as const;
const S_epic_set_pin_value = {"properties":{"node":{"type":"object","properties":{"refPath":{}}},"pinName":{"type":"string"},"value":{"type":"string"}},"required":["node","pinName","value"]} as const;
const S_epic_set_primitive_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"},"value":{"type":"object","properties":{"_structType":{"type":"string"}}}},"required":["instance","parameterName","value"]} as const;
const S_epic_set_projector_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"},"value":{"type":"object","properties":{"position":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"}}},"direction":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"}}},"up":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"}}},"scale":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"}}},"projectionType":{"type":"string","enum":["Planar","Cylindrical","Wrapping"]},"angle":{"type":"number"}}}},"required":["instance","parameterName","value"]} as const;
const S_epic_set_quality_level_min_lod = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}},"overrides":{"type":"object"}},"required":["mesh","overrides"]} as const;
const S_epic_set_quality_level_min_lod_default = {"properties":{"mesh":{"type":"object","properties":{"refPath":{}}},"default":{"type":"integer"}},"required":["mesh","default"]} as const;
const S_epic_set_rows = {"properties":{"data_table":{"type":"object","properties":{"refPath":{}}},"values":{"type":"string"}},"required":["data_table","values"]} as const;
const S_epic_set_rows__1 = {"properties":{"dataTable":{"type":"object","properties":{"refPath":{}}},"values":{"type":"string"}},"required":["dataTable","values"]} as const;
const S_epic_set_skeletal_mesh_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"},"value":{"type":"object","properties":{"refPath":{}}}},"required":["instance","parameterName"]} as const;
const S_epic_set_texture_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"},"value":{"type":"object","properties":{"refPath":{}}}},"required":["instance","parameterName"]} as const;
const S_epic_set_tooltip = {"properties":{"struct":{"type":"object","properties":{"refPath":{}}},"tooltip":{"type":"string"}},"required":["struct","tooltip"]} as const;
const S_epic_set_transform_parameter = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}},"parameterName":{"type":"string"},"value":{"type":"object","properties":{"translation":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"}}},"rotation":{"type":"object","properties":{"pitch":{"type":"number"},"yaw":{"type":"number"},"roll":{"type":"number"}}},"scale3D":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"}}}}}},"required":["instance","parameterName","value"]} as const;
const S_epic_set_variable_default_value = {"properties":{"struct":{"type":"object","properties":{"refPath":{}}},"variableName":{"type":"string"},"defaultValue":{"type":"string"}},"required":["struct","variableName","defaultValue"]} as const;
const S_epic_set_variable_editable_on_instance = {"properties":{"struct":{"type":"object","properties":{"refPath":{}}},"variableName":{"type":"string"},"bEditableOnInstance":{"type":"boolean"}},"required":["struct","variableName","bEditableOnInstance"]} as const;
const S_epic_set_variable_save_game = {"properties":{"struct":{"type":"object","properties":{"refPath":{}}},"variableName":{"type":"string"},"bSaveGame":{"type":"boolean"}},"required":["struct","variableName","bSaveGame"]} as const;
const S_epic_set_variable_tooltip = {"properties":{"struct":{"type":"object","properties":{"refPath":{}}},"variableName":{"type":"string"},"tooltip":{"type":"string"}},"required":["struct","variableName","tooltip"]} as const;
const S_epic_update_customizable_object_instance = {"properties":{"instance":{"type":"object","properties":{"refPath":{}}}},"required":["instance"]} as const;
const S_epic_update_metadata_tags = {"properties":{"asset_path":{"type":"string"},"set_tags":{"type":"object"},"remove_tags":{"type":"array","items":{"type":"string"}}},"required":["asset_path"]} as const;
const S_epic_update_metadata_tags__1 = {"properties":{"assetPath":{"type":"string"},"setTags":{"type":"array","items":{"type":"object","properties":{"key":{"type":"string"},"value":{"type":"string"}}}},"removeTags":{"type":"array","items":{"type":"string"}}},"required":["assetPath"]} as const;
const S_epic_validate_assets = {"properties":{"assetPaths":{"type":"array","items":{"type":"string"}}},"required":["assetPaths"]} as const;
const S_epic_write_file = {"properties":{"file_path":{"type":"string"},"content":{"type":"string"}},"required":["file_path","content"]} as const;

/** 243 wrapped engine tools routed to the `asset` category. */
export const actions: Record<string, ActionSpec> = {
  epic_add_automatic_layout_blocks: {
    epicSchema: S_epic_add_automatic_layout_blocks,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.AddAutomaticLayoutBlocks", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Adds the automatic blocks (GetLayoutUVInfo's AutomaticBlocks) to a UV layout's blocks, as the layout editor's Consolidate Blocks does, as one undo step, so that they can be edited. Compiling makes them anyway. Every block gets a new Id. Needs a mesh (a modifier's layout has none), the Rectangles AutomaticBlocksStrategy and a PackingStrategy other than Overlay. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_add_comment: {
    epicSchema: S_epic_add_comment,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.AddComment", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Adds a comment box: a frame with a title, to group and describe the nodes inside it. It has no pins. Its other settings (font size, bubble, move mode...) start as the graph editor's preferences set them; read them in its Properties and change them, or its size and color, with SetNodeProperties. Move it with SetNodePosition, retitle it with SetNodeComment, remove it with RemoveNodes. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_add_enumerator: {
    epicSchema: S_epic_add_enumerator,
    epicTool: { toolset: "EditorToolset.UserDefinedEnumToolset", name: "EditorToolset.UserDefinedEnumToolset.AddEnumerator", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.UserDefinedEnumToolset] Appends a new enumerator to an enum. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_add_gradient: {
    epicSchema: S_epic_add_gradient,
    epicTool: { toolset: "EditorToolset.CurveAtlasToolset", name: "EditorToolset.CurveAtlasToolset.AddGradient", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.CurveAtlasToolset] Appends a gradient to an atlas as a new final row. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_add_input_param: {
    epicSchema: S_epic_add_input_param,
    epicTool: { toolset: "TextureGraphToolset.TextureGraphTools", name: "TextureGraphToolset.TextureGraphTools.AddInputParam", engines: ["5.9"] },
    ...bp("unknown", "[Epic TextureGraphToolset.TextureGraphTools] Adds an input-parameter node (a graph-level parameter such as Scalar, Color, or Vector) and returns it. The parameter is exposed on the graph automatically. If ParamName is set it becomes the parameter's name, uniquified against the graph's existing parameters. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_add_key: {
    epicSchema: S_epic_add_key,
    epicTool: { toolset: "editor_toolset.toolsets.curve_table.CurveTableTools", name: "editor_toolset.toolsets.curve_table.CurveTableTools.add_key", engines: ["5.8"], successors: [{ toolset: "EditorToolset.CurveTableToolset", name: "EditorToolset.CurveTableToolset.AddKey", engines: ["5.9"], schema: S_epic_add_key__1, rename: {"curve_table":"curveTable","row_name":"rowName"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.curve_table.CurveTableTools] Adds a key to a row. On UE 5.9 it calls EditorToolset.CurveTableToolset.AddKey.", "epic_call_tool"),
  },
  epic_add_layout_block: {
    epicSchema: S_epic_add_layout_block,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.AddLayoutBlock", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Adds a block to a UV layout, with a new Id, as the layout editor's Add Block does, as one undo step. Not for an Overlay layout. Nothing is added if any value cannot be set. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_add_link: {
    epicSchema: S_epic_add_link,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.AddLink", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Links an output pin to an input pin, as the graph editor does. An input pin that is not an array loses its previous link. A hidden pin (e.g. a material parameter of a Mesh Section node, hidden until used) is shown, as a linked pin cannot be hidden. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_add_macro: {
    epicSchema: S_epic_add_macro,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.AddMacro", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Adds a macro to a Macro Library, with an empty graph and no inputs or outputs, as one undo step. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_add_macro_variable: {
    epicSchema: S_epic_add_macro_variable,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.AddMacroVariable", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Adds an input or an output to a macro, as one undo step. Macro Instance nodes get its pin once refreshed: see SetMacroVariableProperties. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_add_node: {
    epicSchema: S_epic_add_node,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.AddNode", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Adds a node. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_add_node__texture_graph_tools: {
    epicSchema: S_epic_add_node__texture_graph_tools,
    epicTool: { toolset: "TextureGraphToolset.TextureGraphTools", name: "TextureGraphToolset.TextureGraphTools.AddNode", engines: ["5.9"] },
    ...bp("unknown", "[Epic TextureGraphToolset.TextureGraphTools] Adds a node of the given expression type to the graph and returns the new node. Input-parameter and Output expression types are not accepted here; they are created with the dedicated input-parameter and output tools. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_add_object_variable: {
    epicSchema: S_epic_add_object_variable,
    epicTool: { toolset: "EditorToolset.UserDefinedStructToolset", name: "EditorToolset.UserDefinedStructToolset.AddObjectVariable", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.UserDefinedStructToolset] Adds a UObject-reference variable, applying all fields of Spec atomically. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_add_output: {
    epicSchema: S_epic_add_output,
    epicTool: { toolset: "TextureGraphToolset.TextureGraphTools", name: "TextureGraphToolset.TextureGraphTools.AddOutput", engines: ["5.9"] },
    ...bp("unknown", "[Epic TextureGraphToolset.TextureGraphTools] Adds an Output node and returns it. The output is exposed on the graph automatically. If OutputName is set it becomes the output's name (and its export filename), uniquified against the graph's existing outputs. Configure the output further with the output-settings tool. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_add_pin: {
    epicSchema: S_epic_add_pin,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.AddPin", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Adds a pin to a node that has an \"Add pin\" button in the graph editor (bCanAddPin), as pressing it does: e.g. a LOD input of a Skeletal Mesh Make node, or a morph input of a Mesh Morph Stack Definition node. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_add_row: {
    epicSchema: S_epic_add_row,
    epicTool: { toolset: "editor_toolset.toolsets.curve_table.CurveTableTools", name: "editor_toolset.toolsets.curve_table.CurveTableTools.add_row", engines: ["5.8"], successors: [{ toolset: "EditorToolset.CurveTableToolset", name: "EditorToolset.CurveTableToolset.AddRow", engines: ["5.9"], schema: S_epic_add_row__1, rename: {"curve_table":"curveTable","row_name":"rowName","default_value":"defaultValue"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.curve_table.CurveTableTools] Adds a new row to the curve table with an optional default value. On UE 5.9 it calls EditorToolset.CurveTableToolset.AddRow.", "epic_call_tool"),
  },
  epic_add_rows: {
    epicSchema: S_epic_add_rows,
    epicTool: { toolset: "editor_toolset.toolsets.data_table.DataTableTools", name: "editor_toolset.toolsets.data_table.DataTableTools.add_rows", engines: ["5.8"], successors: [{ toolset: "EditorToolset.DataTableToolset", name: "EditorToolset.DataTableToolset.AddRows", engines: ["5.9"], schema: S_epic_add_rows__1, rename: {"data_table":"dataTable","row_names":"rowNames"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.data_table.DataTableTools] Adds new rows with default values to the data table. On UE 5.9 it calls EditorToolset.DataTableToolset.AddRows.", "epic_call_tool"),
  },
  epic_add_struct_variable: {
    epicSchema: S_epic_add_struct_variable,
    epicTool: { toolset: "EditorToolset.UserDefinedStructToolset", name: "EditorToolset.UserDefinedStructToolset.AddStructVariable", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.UserDefinedStructToolset] Adds a variable of an arbitrary script-struct type, applying all fields of Spec atomically. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_add_user_asset_tags: {
    epicSchema: S_epic_add_user_asset_tags,
    epicTool: { toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.AddUserAssetTags", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.AssetToolset] Adds the given User Asset Tags to an asset. Pass tag names without the UAT. prefix; the prefix is added internally. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_add_variable: {
    epicSchema: S_epic_add_variable,
    epicTool: { toolset: "EditorToolset.UserDefinedStructToolset", name: "EditorToolset.UserDefinedStructToolset.AddVariable", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.UserDefinedStructToolset] Adds a variable of a primitive or basic struct type, applying all fields of Spec atomically. Supported TypeName values (case-insensitive): bool, int, int64, byte, float, double, name, string, text, Vector, Rotator, Transform, Vector2D, LinearColor. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_append_box: {
    epicSchema: S_epic_append_box,
    epicTool: { toolset: "geometry_toolset.geometry_ops.GeometryTools", name: "geometry_toolset.geometry_ops.GeometryTools.append_box", engines: ["5.9"] },
    ...bp("mutate", "[Epic geometry_toolset.geometry_ops.GeometryTools] Appends a box of the given dimensions to the component's mesh. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_append_cone: {
    epicSchema: S_epic_append_cone,
    epicTool: { toolset: "geometry_toolset.geometry_ops.GeometryTools", name: "geometry_toolset.geometry_ops.GeometryTools.append_cone", engines: ["5.9"] },
    ...bp("mutate", "[Epic geometry_toolset.geometry_ops.GeometryTools] Appends a cone (or truncated cone) to the component's mesh. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_append_cylinder: {
    epicSchema: S_epic_append_cylinder,
    epicTool: { toolset: "geometry_toolset.geometry_ops.GeometryTools", name: "geometry_toolset.geometry_ops.GeometryTools.append_cylinder", engines: ["5.9"] },
    ...bp("mutate", "[Epic geometry_toolset.geometry_ops.GeometryTools] Appends a cylinder of the given radius and height to the component's mesh. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_append_disc: {
    epicSchema: S_epic_append_disc,
    epicTool: { toolset: "geometry_toolset.geometry_ops.GeometryTools", name: "geometry_toolset.geometry_ops.GeometryTools.append_disc", engines: ["5.9"] },
    ...bp("mutate", "[Epic geometry_toolset.geometry_ops.GeometryTools] Appends a flat disc to the component's mesh. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_append_sphere: {
    epicSchema: S_epic_append_sphere,
    epicTool: { toolset: "geometry_toolset.geometry_ops.GeometryTools", name: "geometry_toolset.geometry_ops.GeometryTools.append_sphere", engines: ["5.9"] },
    ...bp("mutate", "[Epic geometry_toolset.geometry_ops.GeometryTools] Appends a sphere of the given radius to the component's mesh. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_append_torus: {
    epicSchema: S_epic_append_torus,
    epicTool: { toolset: "geometry_toolset.geometry_ops.GeometryTools", name: "geometry_toolset.geometry_ops.GeometryTools.append_torus", engines: ["5.9"] },
    ...bp("mutate", "[Epic geometry_toolset.geometry_ops.GeometryTools] Appends a torus to the component's mesh. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_apply_instance_to_skeletal_mesh_component: {
    epicSchema: S_epic_apply_instance_to_skeletal_mesh_component,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.ApplyInstanceToSkeletalMeshComponent", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Applies what an instance generated for one of its components to a skeletal mesh component, as one undo step, as the instance's update does on the components it is used by: the mesh, override materials, overlay materials, and the anim class and physics asset when the object manages them. Each is set to the generated value, or cleared when the instance generated none, overriding what other code set. For a component the instance does not drive itself (e.g. one a script spawned). The instance must have been updated first. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_assign_clothing_to_section: {
    epicSchema: S_epic_assign_clothing_to_section,
    epicTool: { toolset: "ChaosClothAssetToolset.ChaosClothAssetToolset", name: "ChaosClothAssetToolset.ChaosClothAssetToolset.AssignClothingToSection", engines: ["5.9"] },
    ...bp("mutate", "[Epic ChaosClothAssetToolset.ChaosClothAssetToolset] Binds a clothing asset to a specific LOD and section on the skeletal mesh. Mirrors the SkeletalMesh Editor's \"Apply Clothing Data\" action. Any clothing already bound to the section is unbound first. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_bake_customizable_object_instance: {
    epicSchema: S_epic_bake_customizable_object_instance,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.BakeCustomizableObjectInstance", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Bakes an instance into regular assets (skeletal meshes, materials, textures...), as the Customizable Object editor's \"Bake Instance\" does, in the background. The bake compiles the object with high quality textures and updates a copy of the instance first, which can take a while. Not available in a commandlet, where nothing ticks the bake. Unlike other functions, it saves the assets it bakes, without asking, overwriting assets of the same name in OutputPath. The baked assets reference the resources they do not bake (unless bExportAllResources), without the asset reference policy checks that functions setting a reference apply. Only one instance bakes at a time: while another one bakes, this raises, and while the editor's \"Bake Instance\" bakes one, the bake fails (its result's bSucceeded is false). Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_can_edit_asset: {
    epicSchema: S_epic_can_edit_asset,
    epicTool: { toolset: "editor_toolset.toolsets.asset.AssetTools", name: "editor_toolset.toolsets.asset.AssetTools.can_edit_asset", engines: ["5.8"] },
    ...bp("read", "[Epic editor_toolset.toolsets.asset.AssetTools] Checks whether an asset can be edited. Available on UE 5.8; absent from UE 5.9.", "epic_call_tool"),
  },
  epic_compile_customizable_object: {
    epicSchema: S_epic_compile_customizable_object,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.CompileCustomizableObject", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Compiles a Customizable Object in the background, so the editor stays responsive. Compile the root object to validate the whole hierarchy. Edits made while it compiles may not be included in the result. In a commandlet it compiles before returning. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_connect_pins: {
    epicSchema: S_epic_connect_pins,
    epicTool: { toolset: "TextureGraphToolset.TextureGraphTools", name: "TextureGraphToolset.TextureGraphTools.ConnectPins", engines: ["5.9"] },
    ...bp("unknown", "[Epic TextureGraphToolset.TextureGraphTools] Connects an output pin on FromNode to an input pin on ToNode. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_convert_clothing_asset_common_to_chaos_cloth_asset: {
    epicSchema: S_epic_convert_clothing_asset_common_to_chaos_cloth_asset,
    epicTool: { toolset: "ChaosClothAssetToolset.ChaosClothAssetToolset", name: "ChaosClothAssetToolset.ChaosClothAssetToolset.ConvertClothingAssetCommonToChaosClothAsset", engines: ["5.9"] },
    ...bp("mutate", "[Epic ChaosClothAssetToolset.ChaosClothAssetToolset] Converts a legacy UClothingAssetCommon (the cloth asset created via UChaosClothingSimulationFactory) into a new UChaosClothAsset whose embedded Dataflow graph mirrors the legacy UChaosClothConfig and UChaosClothSharedSimConfig values, with one WeightMap node per legacy weight map. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_create: {
    epicSchema: S_epic_create,
    epicTool: { toolset: "editor_toolset.toolsets.curve_table.CurveTableTools", name: "editor_toolset.toolsets.curve_table.CurveTableTools.create", engines: ["5.8"], successors: [{ toolset: "EditorToolset.CurveTableToolset", name: "EditorToolset.CurveTableToolset.Create", engines: ["5.9"], schema: S_epic_create__1, rename: {"folder_path":"folderPath","asset_name":"assetName"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.curve_table.CurveTableTools] Creates a new CurveTable asset. On UE 5.9 it calls EditorToolset.CurveTableToolset.Create.", "epic_call_tool"),
  },
  epic_create__data_asset_tools: {
    epicSchema: S_epic_create__data_asset_tools,
    epicTool: { toolset: "editor_toolset.toolsets.data_asset.DataAssetTools", name: "editor_toolset.toolsets.data_asset.DataAssetTools.create", engines: ["5.8"] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.data_asset.DataAssetTools] Creates a new DataAsset asset in the project. Available on UE 5.8; absent from UE 5.9.", "epic_call_tool"),
  },
  epic_create__data_asset_toolset: {
    epicSchema: S_epic_create__data_asset_toolset,
    epicTool: { toolset: "EditorToolset.DataAssetToolset", name: "EditorToolset.DataAssetToolset.Create", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.DataAssetToolset] Creates a new DataAsset asset in the project. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_create__data_table_tools: {
    epicSchema: S_epic_create__data_table_tools,
    epicTool: { toolset: "editor_toolset.toolsets.data_table.DataTableTools", name: "editor_toolset.toolsets.data_table.DataTableTools.create", engines: ["5.8"], successors: [{ toolset: "EditorToolset.DataTableToolset", name: "EditorToolset.DataTableToolset.Create", engines: ["5.9"], schema: S_epic_create__data_table_tools__1, rename: {"folder_path":"folderPath","asset_name":"assetName"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.data_table.DataTableTools] Creates a new DataTable asset with the specified column schema. On UE 5.9 it calls EditorToolset.DataTableToolset.Create.", "epic_call_tool"),
  },
  epic_create__string_table_tools: {
    epicSchema: S_epic_create__string_table_tools,
    epicTool: { toolset: "editor_toolset.toolsets.string_table.StringTableTools", name: "editor_toolset.toolsets.string_table.StringTableTools.create", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StringTableToolset", name: "EditorToolset.StringTableToolset.Create", engines: ["5.9"], schema: S_epic_create__string_table_tools__1, rename: {"folder_path":"folderPath","asset_name":"assetName"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.string_table.StringTableTools] Creates a new StringTable asset. On UE 5.9 it calls EditorToolset.StringTableToolset.Create.", "epic_call_tool"),
  },
  epic_create__user_defined_enum_toolset: {
    epicSchema: S_epic_create__user_defined_enum_toolset,
    epicTool: { toolset: "EditorToolset.UserDefinedEnumToolset", name: "EditorToolset.UserDefinedEnumToolset.Create", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.UserDefinedEnumToolset] Creates a new user-defined enum asset with no enumerators. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_create__user_defined_struct_toolset: {
    epicSchema: S_epic_create__user_defined_struct_toolset,
    epicTool: { toolset: "EditorToolset.UserDefinedStructToolset", name: "EditorToolset.UserDefinedStructToolset.Create", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.UserDefinedStructToolset] Creates a new user-defined struct asset. The new struct starts with one default bool variable (engine convention). Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_create_atlas: {
    epicSchema: S_epic_create_atlas,
    epicTool: { toolset: "EditorToolset.CurveAtlasToolset", name: "EditorToolset.CurveAtlasToolset.CreateAtlas", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.CurveAtlasToolset] Creates a new curve atlas asset containing no gradients. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_create_clothing_asset: {
    epicSchema: S_epic_create_clothing_asset,
    epicTool: { toolset: "ChaosClothAssetToolset.ChaosClothAssetToolset", name: "ChaosClothAssetToolset.ChaosClothAssetToolset.CreateClothingAsset", engines: ["5.9"] },
    ...bp("mutate", "[Epic ChaosClothAssetToolset.ChaosClothAssetToolset] Creates a UChaosClothAssetSKMClothingAsset from a Chaos Cloth/Outfit Asset and adds it to the skeletal mesh's clothing asset array, making it available to assign to sections. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_create_customizable_object: {
    epicSchema: S_epic_create_customizable_object,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.CreateCustomizableObject", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Creates a Customizable Object asset, with a graph holding its base Object node. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_create_customizable_object_instance: {
    epicSchema: S_epic_create_customizable_object_instance,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.CreateCustomizableObjectInstance", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Creates a Customizable Object instance asset, as the Customizable Object's \"Create New Instance\" menu entry does. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_create_folder: {
    epicSchema: S_epic_create_folder,
    epicTool: { toolset: "editor_toolset.toolsets.asset.AssetTools", name: "editor_toolset.toolsets.asset.AssetTools.create_folder", engines: ["5.8"], successors: [{ toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.CreateFolder", engines: ["5.9"], schema: S_epic_create_folder__1 }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.asset.AssetTools] Creates a folder at the specified path. On UE 5.9 it calls EditorToolset.AssetToolset.CreateFolder.", "epic_call_tool"),
  },
  epic_create_gradient: {
    epicSchema: S_epic_create_gradient,
    epicTool: { toolset: "EditorToolset.CurveAtlasToolset", name: "EditorToolset.CurveAtlasToolset.CreateGradient", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.CurveAtlasToolset] Creates a new linear color gradient asset, seeded with an opaque black-to-white ramp. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_create_macro_library: {
    epicSchema: S_epic_create_macro_library,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.CreateMacroLibrary", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Creates a Macro Library asset holding one macro, with an empty graph and no inputs or outputs. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_create_texture_graph: {
    epicSchema: S_epic_create_texture_graph,
    epicTool: { toolset: "TextureGraphToolset.TextureGraphTools", name: "TextureGraphToolset.TextureGraphTools.CreateTextureGraph", engines: ["5.9"] },
    ...bp("unknown", "[Epic TextureGraphToolset.TextureGraphTools] Creates a new empty TextureGraph asset. This should ONLY be called after getting explicit direction or permission from the user. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_delete: {
    epicSchema: S_epic_delete,
    epicTool: { toolset: "editor_toolset.toolsets.asset.AssetTools", name: "editor_toolset.toolsets.asset.AssetTools.delete", engines: ["5.8"], successors: [{ toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.Delete", engines: ["5.9"], schema: S_epic_delete__1 }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.asset.AssetTools] Deletes an asset or folder. On UE 5.9 it calls EditorToolset.AssetToolset.Delete.", "epic_call_tool"),
  },
  epic_delete_customizable_object: {
    epicSchema: S_epic_delete_customizable_object,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.DeleteCustomizableObject", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Deletes a Customizable Object asset. Refuses, listing them, while other assets reference it (e.g. a child object, an External Pin reading it or an instance), saved or not: unlike the content browser's Force Delete, it never clears them. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_delete_customizable_object_instance: {
    epicSchema: S_epic_delete_customizable_object_instance,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.DeleteCustomizableObjectInstance", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Deletes a Customizable Object instance asset. Refuses, listing them, while other assets reference it, as DeleteCustomizableObject does. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_diff: {
    epicSchema: S_epic_diff,
    epicTool: { toolset: "EditorToolset.CurveTableToolset", name: "EditorToolset.CurveTableToolset.Diff", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.CurveTableToolset] Returns a human-readable text diff between two CurveTable assets. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_diff__data_asset_toolset: {
    epicSchema: S_epic_diff__data_asset_toolset,
    epicTool: { toolset: "EditorToolset.DataAssetToolset", name: "EditorToolset.DataAssetToolset.Diff", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.DataAssetToolset] Returns a human-readable text diff between two DataAsset assets. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_diff__data_table_toolset: {
    epicSchema: S_epic_diff__data_table_toolset,
    epicTool: { toolset: "EditorToolset.DataTableToolset", name: "EditorToolset.DataTableToolset.Diff", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.DataTableToolset] Returns a human-readable text diff between two DataTable assets. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_diff__string_table_toolset: {
    epicSchema: S_epic_diff__string_table_toolset,
    epicTool: { toolset: "EditorToolset.StringTableToolset", name: "EditorToolset.StringTableToolset.Diff", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.StringTableToolset] Returns a human-readable text diff between two StringTable assets. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_disconnect_pins: {
    epicSchema: S_epic_disconnect_pins,
    epicTool: { toolset: "TextureGraphToolset.TextureGraphTools", name: "TextureGraphToolset.TextureGraphTools.DisconnectPins", engines: ["5.9"] },
    ...bp("unknown", "[Epic TextureGraphToolset.TextureGraphTools] Removes the edge between the specified pins. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_duplicate: {
    epicSchema: S_epic_duplicate,
    epicTool: { toolset: "editor_toolset.toolsets.asset.AssetTools", name: "editor_toolset.toolsets.asset.AssetTools.duplicate", engines: ["5.8"], successors: [{ toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.Duplicate", engines: ["5.9"], schema: S_epic_duplicate__1, rename: {"new_path":"newPath"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.asset.AssetTools] Makes a copy of a folder or asset. On UE 5.9 it calls EditorToolset.AssetToolset.Duplicate.", "epic_call_tool"),
  },
  epic_exists: {
    epicSchema: S_epic_exists,
    epicTool: { toolset: "editor_toolset.toolsets.asset.AssetTools", name: "editor_toolset.toolsets.asset.AssetTools.exists", engines: ["5.8"], successors: [{ toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.Exists", engines: ["5.9"], schema: S_epic_exists__1 }] },
    ...bp("read", "[Epic editor_toolset.toolsets.asset.AssetTools] Determines if a folder or asset exists. On UE 5.9 it calls EditorToolset.AssetToolset.Exists.", "epic_call_tool"),
  },
  epic_export_instance_parameters: {
    epicSchema: S_epic_export_instance_parameters,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.ExportInstanceParameters", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns all the parameter values of an instance and its state as text, as the instance editor's \"Copy All Parameters\" copies them but without the instance's object or the parameters' Ids, which belong to one compilation of the object, and with the values in parameter name order: the same values always give the same text. Set them back, or on another instance, with ImportInstanceParameters. Only the values the instance set are listed: \"()\" for an instance at its defaults. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_export_png: {
    epicSchema: S_epic_export_png,
    epicTool: { toolset: "EditorToolset.TextureToolset", name: "EditorToolset.TextureToolset.ExportPng", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.TextureToolset] Exports a Texture to a PNG file on disk. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_export_texture_graph: {
    epicSchema: S_epic_export_texture_graph,
    epicTool: { toolset: "TextureGraphToolset.TextureGraphTools", name: "TextureGraphToolset.TextureGraphTools.ExportTextureGraph", engines: ["5.9"] },
    ...bp("unknown", "[Epic TextureGraphToolset.TextureGraphTools] Exports every texture output node to a Texture2D asset in the given content folder. Triggers a full graph evaluation internally before writing assets. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_find_assets: {
    epicSchema: S_epic_find_assets,
    epicTool: { toolset: "editor_toolset.toolsets.asset.AssetTools", name: "editor_toolset.toolsets.asset.AssetTools.find_assets", engines: ["5.8"], successors: [{ toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.FindAssets", engines: ["5.9"], schema: S_epic_find_assets__1 }] },
    ...bp("read", "[Epic editor_toolset.toolsets.asset.AssetTools] Searches the project for assets that match specific criteria. On UE 5.9 it calls EditorToolset.AssetToolset.FindAssets.", "epic_call_tool"),
  },
  epic_find_similar: {
    epicSchema: S_epic_find_similar,
    epicTool: { toolset: "SemanticSearchToolset.SemanticSearchToolset", name: "SemanticSearchToolset.SemanticSearchToolset.FindSimilar", engines: ["5.8"] },
    ...bp("read", "[Epic SemanticSearchToolset.SemanticSearchToolset] Find assets whose embeddings are semantically similar to the given asset's embedding. Vector-only (no BM25). The source asset must already be indexed by the SemanticSearch plugin. Available on UE 5.8; absent from UE 5.9.", "epic_call_tool"),
  },
  epic_fix_up_redirectors: {
    epicSchema: S_epic_fix_up_redirectors,
    epicTool: { toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.FixUpRedirectors", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.AssetToolset] Fixes up object redirectors at or under a path, rewiring the assets that reference them to point at each redirector's target. A folder also fixes up every other redirector under it, including ones a rename did not create - pass the specific asset path instead when only cleaning up after a move or rename. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_generate_convex_collisions: {
    epicSchema: S_epic_generate_convex_collisions,
    epicTool: { toolset: "editor_toolset.toolsets.static_mesh.StaticMeshTools", name: "editor_toolset.toolsets.static_mesh.StaticMeshTools.generate_convex_collisions", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.GenerateConvexCollisions", engines: ["5.9"], schema: S_epic_generate_convex_collisions__1, rename: {"hull_count":"hullCount","max_hull_verts":"maxHullVerts","hull_precision":"hullPrecision"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.static_mesh.StaticMeshTools] Generates convex hull collision shapes for a static mesh. Convex hulls provide accurate collision for physics simulation. More hulls improve accuracy but increase runtime cost. Replaces any existing collision. On UE 5.9 it calls EditorToolset.StaticMeshToolset.GenerateConvexCollisions.", "epic_call_tool"),
  },
  epic_generate_lods: {
    epicSchema: S_epic_generate_lods,
    epicTool: { toolset: "editor_toolset.toolsets.static_mesh.StaticMeshTools", name: "editor_toolset.toolsets.static_mesh.StaticMeshTools.generate_lods", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.GenerateLods", engines: ["5.9"], schema: S_epic_generate_lods__1, rename: {"triangle_percents":"trianglePercents"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.static_mesh.StaticMeshTools] Auto-generates LODs for a static mesh using triangle reduction. Each entry in triangle_percents creates one additional LOD. The value is the fraction of triangles to keep relative to LOD 0, from just above 0.0 (nearly empty) to 1.0 (full detail). For example, [0.5, 0.25] creates LOD1 with 50% of the original triangles and LOD2 with 25%. On UE 5.9 it calls EditorToolset.StaticMeshToolset.GenerateLods.", "epic_call_tool"),
  },
  epic_get_alpha_stops: {
    epicSchema: S_epic_get_alpha_stops,
    epicTool: { toolset: "EditorToolset.CurveAtlasToolset", name: "EditorToolset.CurveAtlasToolset.GetAlphaStops", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.CurveAtlasToolset] Returns the alpha stops of a gradient in time order. Only keys with derived tangents form stops; GetChannelKeys reads any other gradient. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_anim_class_parameter: {
    epicSchema: S_epic_get_anim_class_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.GetAnimClassParameter", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns the value of a Anim Class parameter of an instance, or no value if it raises. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_asset_class: {
    epicSchema: S_epic_get_asset_class,
    epicTool: { toolset: "editor_toolset.toolsets.asset.AssetTools", name: "editor_toolset.toolsets.asset.AssetTools.get_asset_class", engines: ["5.8"], successors: [{ toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.GetAssetClass", engines: ["5.9"], schema: S_epic_get_asset_class__1, rename: {"asset_path":"assetPath"} }] },
    ...bp("read", "[Epic editor_toolset.toolsets.asset.AssetTools] Gets the class of an asset. On UE 5.9 it calls EditorToolset.AssetToolset.GetAssetClass.", "epic_call_tool"),
  },
  epic_get_asset_content_roots: {
    epicSchema: S_epic_get_asset_content_roots,
    epicTool: { toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.GetAssetContentRoots", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.AssetToolset] Returns the known content-browser roots in the current project. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_asset_tags: {
    epicSchema: S_epic_get_asset_tags,
    epicTool: { toolset: "editor_toolset.toolsets.asset.AssetTools", name: "editor_toolset.toolsets.asset.AssetTools.get_asset_tags", engines: ["5.8"], successors: [{ toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.GetAssetTags", engines: ["5.9"], schema: S_epic_get_asset_tags__1, rename: {"asset_path":"assetPath"} }] },
    ...bp("read", "[Epic editor_toolset.toolsets.asset.AssetTools] Gets the asset registry tags for an asset. On UE 5.9 it calls EditorToolset.AssetToolset.GetAssetTags.", "epic_call_tool"),
  },
  epic_get_bool_parameter: {
    epicSchema: S_epic_get_bool_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.GetBoolParameter", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns the value of a Bool parameter of an instance, or no value if it raises. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_bounds: {
    epicSchema: S_epic_get_bounds,
    epicTool: { toolset: "editor_toolset.toolsets.static_mesh.StaticMeshTools", name: "editor_toolset.toolsets.static_mesh.StaticMeshTools.get_bounds", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.GetBounds", engines: ["5.9"], schema: S_epic_get_bounds__1 }] },
    ...bp("read", "[Epic editor_toolset.toolsets.static_mesh.StaticMeshTools] Returns the local-space bounding box of a static mesh. On UE 5.9 it calls EditorToolset.StaticMeshToolset.GetBounds.", "epic_call_tool"),
  },
  epic_get_channel_keys: {
    epicSchema: S_epic_get_channel_keys,
    epicTool: { toolset: "EditorToolset.CurveAtlasToolset", name: "EditorToolset.CurveAtlasToolset.GetChannelKeys", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.CurveAtlasToolset] Returns the raw keys of one channel of a gradient, including tangents. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_collision_complexity: {
    epicSchema: S_epic_get_collision_complexity,
    epicTool: { toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.GetCollisionComplexity", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.StaticMeshToolset] Returns the collision trace behavior of a static mesh. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_color_parameter: {
    epicSchema: S_epic_get_color_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.GetColorParameter", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns the value of a Color parameter of an instance, or no value if it raises. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_color_stops: {
    epicSchema: S_epic_get_color_stops,
    epicTool: { toolset: "EditorToolset.CurveAtlasToolset", name: "EditorToolset.CurveAtlasToolset.GetColorStops", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.CurveAtlasToolset] Returns the color stops of a gradient in time order. Only gradients whose red, green and blue curves share key times, interpolation modes and derived tangents form stops; GetChannelKeys reads any other gradient. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_customizable_object_info: {
    epicSchema: S_epic_get_customizable_object_info,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.GetCustomizableObjectInfo", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns the parent of a Customizable Object, its own settings (Properties: compile options...) and, once it is compiled, its components, parameters (with their types, values and default values) and states with their runtime parameters and settings (mesh and texture streaming, live update mode, forced parameter values). States are set in the States property of the base Object node; without any, the object has one state, \"Default\". Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_customizable_object_instance_info: {
    epicSchema: S_epic_get_customizable_object_instance_info,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.GetCustomizableObjectInstanceInfo", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns the object of an instance, its current state and its parameters with their values: every parameter of its compiled object, or, before the object is compiled, the values the instance set. Their types, values and defaults are the compiled object's: see GetCustomizableObjectInfo. Which parameters have an effect is known once the instance is updated: see the result of UpdateCustomizableObjectInstance. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_dependencies: {
    epicSchema: S_epic_get_dependencies,
    epicTool: { toolset: "editor_toolset.toolsets.asset.AssetTools", name: "editor_toolset.toolsets.asset.AssetTools.get_dependencies", engines: ["5.8"], successors: [{ toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.GetDependencies", engines: ["5.9"], schema: S_epic_get_dependencies__1, rename: {"asset_path":"assetPath"} }] },
    ...bp("read", "[Epic editor_toolset.toolsets.asset.AssetTools] Lists assets that the specified asset depends on. On UE 5.9 it calls EditorToolset.AssetToolset.GetDependencies.", "epic_call_tool"),
  },
  epic_get_entry: {
    epicSchema: S_epic_get_entry,
    epicTool: { toolset: "editor_toolset.toolsets.string_table.StringTableTools", name: "editor_toolset.toolsets.string_table.StringTableTools.get_entry", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StringTableToolset", name: "EditorToolset.StringTableToolset.GetEntry", engines: ["5.9"], schema: S_epic_get_entry__1, rename: {"string_table":"stringTable"} }] },
    ...bp("read", "[Epic editor_toolset.toolsets.string_table.StringTableTools] Returns the source string for a specific key. On UE 5.9 it calls EditorToolset.StringTableToolset.GetEntry.", "epic_call_tool"),
  },
  epic_get_enum_parameter: {
    epicSchema: S_epic_get_enum_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.GetEnumParameter", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns the value of a Enum parameter of an instance, or no value if it raises. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_enumerators: {
    epicSchema: S_epic_get_enumerators,
    epicTool: { toolset: "EditorToolset.UserDefinedEnumToolset", name: "EditorToolset.UserDefinedEnumToolset.GetEnumerators", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.UserDefinedEnumToolset] Returns the enumerators of an enum in order. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_float_parameter: {
    epicSchema: S_epic_get_float_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.GetFloatParameter", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns the value of a Float parameter of an instance, or no value if it raises. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_gradients: {
    epicSchema: S_epic_get_gradients,
    epicTool: { toolset: "EditorToolset.CurveAtlasToolset", name: "EditorToolset.CurveAtlasToolset.GetGradients", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.CurveAtlasToolset] Returns the gradients of an atlas in row order. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_graph: {
    epicSchema: S_epic_get_graph,
    epicTool: { toolset: "TextureGraphToolset.TextureGraphTools", name: "TextureGraphToolset.TextureGraphTools.GetGraph", engines: ["5.9"] },
    ...bp("unknown", "[Epic TextureGraphToolset.TextureGraphTools] Returns every node in the graph, each with its input and output pins and, for a connected input pin, the node feeding it. Input parameters and outputs are ordinary nodes here, identified by their ExpressionClass. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_graph_info: {
    epicSchema: S_epic_get_graph_info,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.GetGraphInfo", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns the nodes of the graph of a Customizable Object or macro, with their pins, and its links. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_graph_issues: {
    epicSchema: S_epic_get_graph_issues,
    epicTool: { toolset: "TextureGraphToolset.TextureGraphTools", name: "TextureGraphToolset.TextureGraphTools.GetGraphIssues", engines: ["5.9"] },
    ...bp("unknown", "[Epic TextureGraphToolset.TextureGraphTools] Validates the graph and returns every issue it reports: the errors and warnings the engine's validation surfaces (for example missing required inputs, unsupported types, material or subgraph errors, and node warnings). Use it to check a graph's health after editing. Includes evaluate-time diagnostics without scheduling a render. Pin/conversion state and image-input caches are restored afterwards to avoid corrupting the next export. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_instanced_struct_parameter: {
    epicSchema: S_epic_get_instanced_struct_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.GetInstancedStructParameter", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns the value of a InstancedStruct parameter of an instance, or no value if it raises. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_items: {
    epicSchema: S_epic_get_items,
    epicTool: { toolset: "DataRegistryToolset.DataRegistryTools", name: "DataRegistryToolset.DataRegistryTools.GetItems", engines: ["5.8","5.9"] },
    ...bp("read", "[Epic DataRegistryToolset.DataRegistryTools] Returns cached item data. Items must be loaded in the registry cache to be returned.", "epic_call_tool"),
  },
  epic_get_keys: {
    epicSchema: S_epic_get_keys,
    epicTool: { toolset: "editor_toolset.toolsets.curve_table.CurveTableTools", name: "editor_toolset.toolsets.curve_table.CurveTableTools.get_keys", engines: ["5.8"], successors: [{ toolset: "EditorToolset.CurveTableToolset", name: "EditorToolset.CurveTableToolset.GetKeys", engines: ["5.9"], schema: S_epic_get_keys__1, rename: {"curve_table":"curveTable","row_name":"rowName"} }] },
    ...bp("read", "[Epic editor_toolset.toolsets.curve_table.CurveTableTools] Returns all keys for a row. On UE 5.9 it calls EditorToolset.CurveTableToolset.GetKeys.", "epic_call_tool"),
  },
  epic_get_layout_info: {
    epicSchema: S_epic_get_layout_info,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.GetLayoutInfo", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns a UV layout: its settings and its blocks, with the Ids the block functions take. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_layout_uvinfo: {
    epicSchema: S_epic_get_layout_uvinfo,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.GetLayoutUVInfo", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns what a UV layout's layout editor shows of its mesh: the grid cells its UVs fall in, those no block covers, and the automatic blocks. Loads the mesh if needed. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_live_cloth_simulation_stats: {
    epicSchema: S_epic_get_live_cloth_simulation_stats,
    epicTool: { toolset: "ChaosClothAssetToolset.ChaosClothAssetToolset", name: "ChaosClothAssetToolset.ChaosClothAssetToolset.GetLiveClothSimulationStats", engines: ["5.9"] },
    ...bp("read", "[Epic ChaosClothAssetToolset.ChaosClothAssetToolset] Returns the live solver counts for every clothing simulation running in PIE - the figures the cloth debug UI shows, without opening it. A simulation only reports counts once it is actually simulating. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_lod_count: {
    epicSchema: S_epic_get_lod_count,
    epicTool: { toolset: "editor_toolset.toolsets.static_mesh.StaticMeshTools", name: "editor_toolset.toolsets.static_mesh.StaticMeshTools.get_lod_count", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.GetLodCount", engines: ["5.9"], schema: S_epic_get_lod_count__1 }] },
    ...bp("read", "[Epic editor_toolset.toolsets.static_mesh.StaticMeshTools] Returns the number of LODs in a static mesh asset. On UE 5.9 it calls EditorToolset.StaticMeshToolset.GetLodCount.", "epic_call_tool"),
  },
  epic_get_lod_thresholds: {
    epicSchema: S_epic_get_lod_thresholds,
    epicTool: { toolset: "editor_toolset.toolsets.static_mesh.StaticMeshTools", name: "editor_toolset.toolsets.static_mesh.StaticMeshTools.get_lod_thresholds", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.GetLodThresholds", engines: ["5.9"], schema: S_epic_get_lod_thresholds__1 }] },
    ...bp("read", "[Epic editor_toolset.toolsets.static_mesh.StaticMeshTools] Returns the screen-size thresholds at which each LOD becomes active. Screen size is a ratio of the mesh's screen height to the viewport height. A value of 1.0 means the mesh fills the full viewport height; values above 1.0 are valid and mean the mesh must appear larger than the viewport before the next LOD activates. Each LOD activates when the mesh appears smaller than its threshold. On UE 5.9 it calls EditorToolset.StaticMeshToolset.GetLodThresholds.", "epic_call_tool"),
  },
  epic_get_macro: {
    epicSchema: S_epic_get_macro,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.GetMacro", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns a macro of a Macro Library, to pass to the graph functions to edit its graph, as a Customizable Object is passed. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_macro_library_info: {
    epicSchema: S_epic_get_macro_library_info,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.GetMacroLibraryInfo", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns the macros of a Macro Library, with their inputs and outputs. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_material: {
    epicSchema: S_epic_get_material,
    epicTool: { toolset: "editor_toolset.toolsets.static_mesh.StaticMeshTools", name: "editor_toolset.toolsets.static_mesh.StaticMeshTools.get_material", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.GetMaterial", engines: ["5.9"], schema: S_epic_get_material__1, rename: {"slot_name":"slotName"} }] },
    ...bp("read", "[Epic editor_toolset.toolsets.static_mesh.StaticMeshTools] Returns the material assigned to a named slot on a static mesh. On UE 5.9 it calls EditorToolset.StaticMeshToolset.GetMaterial.", "epic_call_tool"),
  },
  epic_get_material_parameter: {
    epicSchema: S_epic_get_material_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.GetMaterialParameter", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns the value of a Material parameter of an instance, or no value if it raises. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_material_slots: {
    epicSchema: S_epic_get_material_slots,
    epicTool: { toolset: "editor_toolset.toolsets.static_mesh.StaticMeshTools", name: "editor_toolset.toolsets.static_mesh.StaticMeshTools.get_material_slots", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.GetMaterialSlots", engines: ["5.9"], schema: S_epic_get_material_slots__1 }] },
    ...bp("read", "[Epic editor_toolset.toolsets.static_mesh.StaticMeshTools] Returns the names of all material slots in a static mesh. Material slot names are used when assigning materials to specific parts of the mesh. Use these names with get_material and set_material. On UE 5.9 it calls EditorToolset.StaticMeshToolset.GetMaterialSlots.", "epic_call_tool"),
  },
  epic_get_metadata_tags: {
    epicSchema: S_epic_get_metadata_tags,
    epicTool: { toolset: "editor_toolset.toolsets.asset.AssetTools", name: "editor_toolset.toolsets.asset.AssetTools.get_metadata_tags", engines: ["5.8"], successors: [{ toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.GetMetadataTags", engines: ["5.9"], schema: S_epic_get_metadata_tags__1, rename: {"asset_path":"assetPath"} }] },
    ...bp("read", "[Epic editor_toolset.toolsets.asset.AssetTools] Gets the metadata tags for an asset. On UE 5.9 it calls EditorToolset.AssetToolset.GetMetadataTags.", "epic_call_tool"),
  },
  epic_get_namespace: {
    epicSchema: S_epic_get_namespace,
    epicTool: { toolset: "editor_toolset.toolsets.string_table.StringTableTools", name: "editor_toolset.toolsets.string_table.StringTableTools.get_namespace", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StringTableToolset", name: "EditorToolset.StringTableToolset.GetNamespace", engines: ["5.9"], schema: S_epic_get_namespace__1, rename: {"string_table":"stringTable"} }] },
    ...bp("read", "[Epic editor_toolset.toolsets.string_table.StringTableTools] Returns the namespace of a StringTable asset. On UE 5.9 it calls EditorToolset.StringTableToolset.GetNamespace.", "epic_call_tool"),
  },
  epic_get_node_info: {
    epicSchema: S_epic_get_node_info,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.GetNodeInfo", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns a node with its pins, their links, and its settable properties. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_node_type_info: {
    epicSchema: S_epic_get_node_type_info,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.GetNodeTypeInfo", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns a node type with the pins and settable properties of a new node of that type. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_plugin_content_paths: {
    epicSchema: S_epic_get_plugin_content_paths,
    epicTool: { toolset: "editor_toolset.toolsets.asset.AssetTools", name: "editor_toolset.toolsets.asset.AssetTools.get_plugin_content_paths", engines: ["5.8"] },
    ...bp("read", "[Epic editor_toolset.toolsets.asset.AssetTools] Returns the root content paths for plugins that have content. Available on UE 5.8; absent from UE 5.9.", "epic_call_tool"),
  },
  epic_get_primitive_parameter: {
    epicSchema: S_epic_get_primitive_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.GetPrimitiveParameter", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns the value of a Primitive parameter of an instance, or no value if it raises. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_projector_parameter: {
    epicSchema: S_epic_get_projector_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.GetProjectorParameter", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns the value of a Projector parameter of an instance, or no value if it raises. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_quality_level_min_lod: {
    epicSchema: S_epic_get_quality_level_min_lod,
    epicTool: { toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.GetQualityLevelMinLod", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.StaticMeshToolset] Returns the per-quality-level Min LOD overrides for a static mesh. Min LOD is the smallest LOD index the mesh may render, forcing lower hardware quality levels to skip its higher-detail, more expensive LODs. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_quality_level_min_lod_default: {
    epicSchema: S_epic_get_quality_level_min_lod_default,
    epicTool: { toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.GetQualityLevelMinLodDefault", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.StaticMeshToolset] Returns the fallback Min LOD for quality levels with no explicit override. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_referencers: {
    epicSchema: S_epic_get_referencers,
    epicTool: { toolset: "editor_toolset.toolsets.asset.AssetTools", name: "editor_toolset.toolsets.asset.AssetTools.get_referencers", engines: ["5.8"], successors: [{ toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.GetReferencers", engines: ["5.9"], schema: S_epic_get_referencers__1, rename: {"asset_path":"assetPath"} }] },
    ...bp("read", "[Epic editor_toolset.toolsets.asset.AssetTools] Lists assets that reference the specified asset. On UE 5.9 it calls EditorToolset.AssetToolset.GetReferencers.", "epic_call_tool"),
  },
  epic_get_registry_info: {
    epicSchema: S_epic_get_registry_info,
    epicTool: { toolset: "DataRegistryToolset.DataRegistryTools", name: "DataRegistryToolset.DataRegistryTools.GetRegistryInfo", engines: ["5.8","5.9"] },
    ...bp("read", "[Epic DataRegistryToolset.DataRegistryTools] Returns detailed information about a specific registry.", "epic_call_tool"),
  },
  epic_get_rows: {
    epicSchema: S_epic_get_rows,
    epicTool: { toolset: "editor_toolset.toolsets.data_table.DataTableTools", name: "editor_toolset.toolsets.data_table.DataTableTools.get_rows", engines: ["5.8"], successors: [{ toolset: "EditorToolset.DataTableToolset", name: "EditorToolset.DataTableToolset.GetRows", engines: ["5.9"], schema: S_epic_get_rows__1, rename: {"data_table":"dataTable","row_names":"rowNames"} }] },
    ...bp("read", "[Epic editor_toolset.toolsets.data_table.DataTableTools] Returns the column values for one or more rows as a JSON string. On UE 5.9 it calls EditorToolset.DataTableToolset.GetRows.", "epic_call_tool"),
  },
  epic_get_schema: {
    epicSchema: S_epic_get_schema,
    epicTool: { toolset: "DataRegistryToolset.DataRegistryTools", name: "DataRegistryToolset.DataRegistryTools.GetSchema", engines: ["5.8","5.9"] },
    ...bp("read", "[Epic DataRegistryToolset.DataRegistryTools] Returns the item struct schema as JSON.", "epic_call_tool"),
  },
  epic_get_schema__data_table_tools: {
    epicSchema: S_epic_get_schema__data_table_tools,
    epicTool: { toolset: "editor_toolset.toolsets.data_table.DataTableTools", name: "editor_toolset.toolsets.data_table.DataTableTools.get_schema", engines: ["5.8"], successors: [{ toolset: "EditorToolset.DataTableToolset", name: "EditorToolset.DataTableToolset.GetSchema", engines: ["5.9"], schema: S_epic_get_schema__data_table_tools__1, rename: {"data_table":"dataTable"} }] },
    ...bp("read", "[Epic editor_toolset.toolsets.data_table.DataTableTools] Returns the column schema of the data table as a JSON string. On UE 5.9 it calls EditorToolset.DataTableToolset.GetSchema.", "epic_call_tool"),
  },
  epic_get_section_clothing: {
    epicSchema: S_epic_get_section_clothing,
    epicTool: { toolset: "ChaosClothAssetToolset.ChaosClothAssetToolset", name: "ChaosClothAssetToolset.ChaosClothAssetToolset.GetSectionClothing", engines: ["5.9"] },
    ...bp("read", "[Epic ChaosClothAssetToolset.ChaosClothAssetToolset] Returns the name of clothing bound for a specific LOD section (if any). Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_size: {
    epicSchema: S_epic_get_size,
    epicTool: { toolset: "editor_toolset.toolsets.texture.TextureTools", name: "editor_toolset.toolsets.texture.TextureTools.get_size", engines: ["5.8"], successors: [{ toolset: "EditorToolset.TextureToolset", name: "EditorToolset.TextureToolset.GetSize", engines: ["5.9"], schema: S_epic_get_size__1 }] },
    ...bp("read", "[Epic editor_toolset.toolsets.texture.TextureTools] Returns the dimensions of a Texture2D in pixels. On UE 5.9 it calls EditorToolset.TextureToolset.GetSize.", "epic_call_tool"),
  },
  epic_get_skeletal_mesh_parameter: {
    epicSchema: S_epic_get_skeletal_mesh_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.GetSkeletalMeshParameter", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns the value of a Skeletal Mesh parameter of an instance, or no value if it raises. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_table_id: {
    epicSchema: S_epic_get_table_id,
    epicTool: { toolset: "editor_toolset.toolsets.string_table.StringTableTools", name: "editor_toolset.toolsets.string_table.StringTableTools.get_table_id", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StringTableToolset", name: "EditorToolset.StringTableToolset.GetTableId", engines: ["5.9"], schema: S_epic_get_table_id__1, rename: {"string_table":"stringTable"} }] },
    ...bp("read", "[Epic editor_toolset.toolsets.string_table.StringTableTools] Returns the table ID for a StringTable asset. The table ID is derived from the asset's package path and is used to reference the string table in text properties and localisation. On UE 5.9 it calls EditorToolset.StringTableToolset.GetTableId.", "epic_call_tool"),
  },
  epic_get_texture_parameter: {
    epicSchema: S_epic_get_texture_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.GetTextureParameter", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns the value of a Texture parameter of an instance, or no value if it raises. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_tooltip: {
    epicSchema: S_epic_get_tooltip,
    epicTool: { toolset: "EditorToolset.UserDefinedStructToolset", name: "EditorToolset.UserDefinedStructToolset.GetTooltip", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.UserDefinedStructToolset] Returns the struct-level developer tooltip. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_transform_parameter: {
    epicSchema: S_epic_get_transform_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.GetTransformParameter", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Returns the value of a Transform parameter of an instance, or no value if it raises. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_triangle_count: {
    epicSchema: S_epic_get_triangle_count,
    epicTool: { toolset: "editor_toolset.toolsets.static_mesh.StaticMeshTools", name: "editor_toolset.toolsets.static_mesh.StaticMeshTools.get_triangle_count", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.GetTriangleCount", engines: ["5.9"], schema: S_epic_get_triangle_count__1, rename: {"lod_index":"lodIndex"} }] },
    ...bp("read", "[Epic editor_toolset.toolsets.static_mesh.StaticMeshTools] Returns the number of triangles in a specific LOD of a static mesh. On UE 5.9 it calls EditorToolset.StaticMeshToolset.GetTriangleCount.", "epic_call_tool"),
  },
  epic_get_user_asset_tags: {
    epicSchema: S_epic_get_user_asset_tags,
    epicTool: { toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.GetUserAssetTags", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.AssetToolset] Gets the User Asset Tags on an asset. User Asset Tags are user-authored labels stored in the asset's package metadata. They are surfaced by the Manage Tags editor and the Tagged Asset Browser, and are distinct from asset registry tags and metadata tags. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_get_vertex_count: {
    epicSchema: S_epic_get_vertex_count,
    epicTool: { toolset: "editor_toolset.toolsets.static_mesh.StaticMeshTools", name: "editor_toolset.toolsets.static_mesh.StaticMeshTools.get_vertex_count", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.GetVertexCount", engines: ["5.9"], schema: S_epic_get_vertex_count__1, rename: {"lod_index":"lodIndex"} }] },
    ...bp("read", "[Epic editor_toolset.toolsets.static_mesh.StaticMeshTools] Returns the number of vertices in a specific LOD of a static mesh. On UE 5.9 it calls EditorToolset.StaticMeshToolset.GetVertexCount.", "epic_call_tool"),
  },
  epic_get_virtual_paths: {
    epicSchema: S_epic_get_virtual_paths,
    epicTool: { toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.GetVirtualPaths", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.AssetToolset] Converts internal asset/folder paths to their Content Browser virtual path. In most projects this is the same as the input. In a UEFN project it can differ (e.g. an engine plugin's content grouped under a friendly display path) -- use this only to present a path to the user in conversation. The result may not be a valid input to other tools; pass the original path (e.g. from FindAssets) to other tools instead. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_import_file: {
    epicSchema: S_epic_import_file,
    epicTool: { toolset: "editor_toolset.toolsets.curve_table.CurveTableTools", name: "editor_toolset.toolsets.curve_table.CurveTableTools.import_file", engines: ["5.8"], successors: [{ toolset: "EditorToolset.CurveTableToolset", name: "EditorToolset.CurveTableToolset.ImportFile", engines: ["5.9"], schema: S_epic_import_file__1, rename: {"folder_path":"folderPath","asset_name":"assetName","source_file":"sourceFile","interp_mode":"interpMode"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.curve_table.CurveTableTools] Imports a file from disk as a CurveTable asset. The file's first column is the row name; subsequent columns are sample times and values. interp_mode controls how the imported keys are interpolated between samples. On UE 5.9 it calls EditorToolset.CurveTableToolset.ImportFile.", "epic_call_tool"),
  },
  epic_import_file__data_table_tools: {
    epicSchema: S_epic_import_file__data_table_tools,
    epicTool: { toolset: "editor_toolset.toolsets.data_table.DataTableTools", name: "editor_toolset.toolsets.data_table.DataTableTools.import_file", engines: ["5.8"], successors: [{ toolset: "EditorToolset.DataTableToolset", name: "EditorToolset.DataTableToolset.ImportFile", engines: ["5.9"], schema: S_epic_import_file__data_table_tools__1, rename: {"folder_path":"folderPath","asset_name":"assetName","source_file":"sourceFile"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.data_table.DataTableTools] Imports a file from disk as a DataTable asset. The file's columns must match the property names in schema. Use search_row_structs to discover usable schema structs. On UE 5.9 it calls EditorToolset.DataTableToolset.ImportFile.", "epic_call_tool"),
  },
  epic_import_file__static_mesh_tools: {
    epicSchema: S_epic_import_file__static_mesh_tools,
    epicTool: { toolset: "editor_toolset.toolsets.static_mesh.StaticMeshTools", name: "editor_toolset.toolsets.static_mesh.StaticMeshTools.import_file", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.ImportFile", engines: ["5.9"], schema: S_epic_import_file__static_mesh_tools__1, rename: {"folder_path":"folderPath","asset_name":"assetName","source_file":"sourceFile","import_materials":"bImportMaterials","import_textures":"bImportTextures","combine_meshes":"bCombineMeshes"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.static_mesh.StaticMeshTools] Imports a mesh file from disk as a StaticMesh asset. On UE 5.9 it calls EditorToolset.StaticMeshToolset.ImportFile.", "epic_call_tool"),
  },
  epic_import_file__string_table_tools: {
    epicSchema: S_epic_import_file__string_table_tools,
    epicTool: { toolset: "editor_toolset.toolsets.string_table.StringTableTools", name: "editor_toolset.toolsets.string_table.StringTableTools.import_file", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StringTableToolset", name: "EditorToolset.StringTableToolset.ImportFile", engines: ["5.9"], schema: S_epic_import_file__string_table_tools__1, rename: {"folder_path":"folderPath","asset_name":"assetName","source_file":"sourceFile"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.string_table.StringTableTools] Imports a file from disk as a StringTable asset. The file must have a header row with at least 'Key' and 'SourceString' columns. Additional meta-data columns are imported but the namespace is not - the StringTable's namespace is derived from its asset path. On UE 5.9 it calls EditorToolset.StringTableToolset.ImportFile.", "epic_call_tool"),
  },
  epic_import_file__texture_tools: {
    epicSchema: S_epic_import_file__texture_tools,
    epicTool: { toolset: "editor_toolset.toolsets.texture.TextureTools", name: "editor_toolset.toolsets.texture.TextureTools.import_file", engines: ["5.8"], successors: [{ toolset: "EditorToolset.TextureToolset", name: "EditorToolset.TextureToolset.ImportFile", engines: ["5.9"], schema: S_epic_import_file__texture_tools__1, rename: {"folder_path":"folderPath","asset_name":"assetName","source_file":"sourceFile"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.texture.TextureTools] Imports an image file from disk as a Texture2D asset. On UE 5.9 it calls EditorToolset.TextureToolset.ImportFile.", "epic_call_tool"),
  },
  epic_import_instance_parameters: {
    epicSchema: S_epic_import_instance_parameters,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.ImportInstanceParameters", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets all the parameter values of an instance from text that ExportInstanceParameters returned, or that the instance editor's \"Copy All Parameters\" copied, as one undo step. The text is all the values: the parameters it does not list are reset to their defaults, as is the state if it names none. Values are set by name, also from an instance of another object; those of parameters the instance's object does not have are dropped. The instance keeps its object, also when the text names one. With a compiled object, an option it does not have becomes the default, as when the editor loads the instance; without one, the values are kept as given until it compiles. Nothing is set if the text cannot be read, or has a value a Set...Parameter function would refuse: an asset the instance could not reference, or a Primitive value that is not a primitive. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_is_bitflags: {
    epicSchema: S_epic_is_bitflags,
    epicTool: { toolset: "EditorToolset.UserDefinedEnumToolset", name: "EditorToolset.UserDefinedEnumToolset.IsBitflags", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.UserDefinedEnumToolset] Returns whether the enum is marked as a bitflags type. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_is_checked_out: {
    epicSchema: S_epic_is_checked_out,
    epicTool: { toolset: "editor_toolset.toolsets.asset.AssetTools", name: "editor_toolset.toolsets.asset.AssetTools.is_checked_out", engines: ["5.8"] },
    ...bp("read", "[Epic editor_toolset.toolsets.asset.AssetTools] Checks whether an asset is checked out by the current user. Available on UE 5.8; absent from UE 5.9.", "epic_call_tool"),
  },
  epic_is_dirty: {
    epicSchema: S_epic_is_dirty,
    epicTool: { toolset: "editor_toolset.toolsets.asset.AssetTools", name: "editor_toolset.toolsets.asset.AssetTools.is_dirty", engines: ["5.8"], successors: [{ toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.IsDirty", engines: ["5.9"], schema: S_epic_is_dirty__1, rename: {"asset_path":"assetPath"} }] },
    ...bp("read", "[Epic editor_toolset.toolsets.asset.AssetTools] Checks whether an asset has unsaved changes. On UE 5.9 it calls EditorToolset.AssetToolset.IsDirty.", "epic_call_tool"),
  },
  epic_is_nanite_enabled: {
    epicSchema: S_epic_is_nanite_enabled,
    epicTool: { toolset: "editor_toolset.toolsets.static_mesh.StaticMeshTools", name: "editor_toolset.toolsets.static_mesh.StaticMeshTools.is_nanite_enabled", engines: ["5.8"] },
    ...bp("read", "[Epic editor_toolset.toolsets.static_mesh.StaticMeshTools] Returns whether Nanite is enabled for a static mesh. Nanite is Unreal's virtualized geometry system that renders highly detailed meshes efficiently. It is most beneficial for meshes with many triangles. Available on UE 5.8; absent from UE 5.9.", "epic_call_tool"),
  },
  epic_is_nanite_mesh: {
    epicSchema: S_epic_is_nanite_mesh,
    epicTool: { toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.IsNaniteMesh", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.StaticMeshToolset] Returns whether this is a Nanite mesh. This reflects the mesh's current state, so it may briefly lag behind a just-changed Nanite setting while a background rebuild finishes. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_list_clothing_assets: {
    epicSchema: S_epic_list_clothing_assets,
    epicTool: { toolset: "ChaosClothAssetToolset.ChaosClothAssetToolset", name: "ChaosClothAssetToolset.ChaosClothAssetToolset.ListClothingAssets", engines: ["5.9"] },
    ...bp("read", "[Epic ChaosClothAssetToolset.ChaosClothAssetToolset] Returns information about all Clothing Assets on a skeletal mesh. Use AssetName with AssignClothingToSection. Check bRequiresMatchingLodIndex to determine how to supply ClothingLodIndex: - true (ChaosClothAsset): pass the same value as LodIndex - false (UClothingAssetCommon): pass any value in [0, NumClothingLods-1] Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_list_data_sources: {
    epicSchema: S_epic_list_data_sources,
    epicTool: { toolset: "DataRegistryToolset.DataRegistryTools", name: "DataRegistryToolset.DataRegistryTools.ListDataSources", engines: ["5.8","5.9"] },
    ...bp("read", "[Epic DataRegistryToolset.DataRegistryTools] Returns the editor-defined sources configured on a Data Registry. These are the sources as authored on the registry asset, before any runtime expansion of meta sources.", "epic_call_tool"),
  },
  epic_list_folders: {
    epicSchema: S_epic_list_folders,
    epicTool: { toolset: "editor_toolset.toolsets.asset.AssetTools", name: "editor_toolset.toolsets.asset.AssetTools.list_folders", engines: ["5.8"], successors: [{ toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.ListFolders", engines: ["5.9"], schema: S_epic_list_folders__1, rename: {"root_path":"rootPath","recursive":"bRecursive"} }] },
    ...bp("read", "[Epic editor_toolset.toolsets.asset.AssetTools] Lists the folders contained within a folder. On UE 5.9 it calls EditorToolset.AssetToolset.ListFolders.", "epic_call_tool"),
  },
  epic_list_input_params: {
    epicSchema: S_epic_list_input_params,
    epicTool: { toolset: "TextureGraphToolset.TextureGraphTools", name: "TextureGraphToolset.TextureGraphTools.ListInputParams", engines: ["5.9"] },
    ...bp("unknown", "[Epic TextureGraphToolset.TextureGraphTools] Returns the graph's input-parameter nodes: the graph-level parameters such as Scalar, Color, or Vector. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_list_items: {
    epicSchema: S_epic_list_items,
    epicTool: { toolset: "DataRegistryToolset.DataRegistryTools", name: "DataRegistryToolset.DataRegistryTools.ListItems", engines: ["5.8","5.9"] },
    ...bp("read", "[Epic DataRegistryToolset.DataRegistryTools] Returns all item names in a Data Registry.", "epic_call_tool"),
  },
  epic_list_keys: {
    epicSchema: S_epic_list_keys,
    epicTool: { toolset: "editor_toolset.toolsets.string_table.StringTableTools", name: "editor_toolset.toolsets.string_table.StringTableTools.list_keys", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StringTableToolset", name: "EditorToolset.StringTableToolset.ListKeys", engines: ["5.9"], schema: S_epic_list_keys__1, rename: {"string_table":"stringTable"} }] },
    ...bp("read", "[Epic editor_toolset.toolsets.string_table.StringTableTools] Lists all keys in the string table. On UE 5.9 it calls EditorToolset.StringTableToolset.ListKeys.", "epic_call_tool"),
  },
  epic_list_node_types: {
    epicSchema: S_epic_list_node_types,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.ListNodeTypes", engines: ["5.9"] },
    ...bp("read", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Lists the node types that can be added, without their pins and properties (see GetNodeTypeInfo). Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_list_node_types__texture_graph_tools: {
    epicSchema: S_epic_list_node_types__texture_graph_tools,
    epicTool: { toolset: "TextureGraphToolset.TextureGraphTools", name: "TextureGraphToolset.TextureGraphTools.ListNodeTypes", engines: ["5.9"] },
    ...bp("unknown", "[Epic TextureGraphToolset.TextureGraphTools] Returns every available TextureGraph expression node type, sorted. A returned class identifies the node type to add. Input-parameter and Output types are included but are rejected by the generic add; create those through the dedicated input-parameter and output tools. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_list_outputs: {
    epicSchema: S_epic_list_outputs,
    epicTool: { toolset: "TextureGraphToolset.TextureGraphTools", name: "TextureGraphToolset.TextureGraphTools.ListOutputs", engines: ["5.9"] },
    ...bp("unknown", "[Epic TextureGraphToolset.TextureGraphTools] Returns the graph's Output nodes. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_list_registries: {
    epicSchema: S_epic_list_registries,
    epicTool: { toolset: "DataRegistryToolset.DataRegistryTools", name: "DataRegistryToolset.DataRegistryTools.ListRegistries", engines: ["5.8","5.9"] },
    ...bp("read", "[Epic DataRegistryToolset.DataRegistryTools] Returns the names of all registered Data Registries.", "epic_call_tool"),
  },
  epic_list_rows: {
    epicSchema: S_epic_list_rows,
    epicTool: { toolset: "editor_toolset.toolsets.curve_table.CurveTableTools", name: "editor_toolset.toolsets.curve_table.CurveTableTools.list_rows", engines: ["5.8"], successors: [{ toolset: "EditorToolset.CurveTableToolset", name: "EditorToolset.CurveTableToolset.ListRows", engines: ["5.9"], schema: S_epic_list_rows__1, rename: {"curve_table":"curveTable"} }] },
    ...bp("read", "[Epic editor_toolset.toolsets.curve_table.CurveTableTools] Lists the names of all rows in the curve table. On UE 5.9 it calls EditorToolset.CurveTableToolset.ListRows.", "epic_call_tool"),
  },
  epic_list_rows__data_table_tools: {
    epicSchema: S_epic_list_rows__data_table_tools,
    epicTool: { toolset: "editor_toolset.toolsets.data_table.DataTableTools", name: "editor_toolset.toolsets.data_table.DataTableTools.list_rows", engines: ["5.8"], successors: [{ toolset: "EditorToolset.DataTableToolset", name: "EditorToolset.DataTableToolset.ListRows", engines: ["5.9"], schema: S_epic_list_rows__data_table_tools__1, rename: {"data_table":"dataTable"} }] },
    ...bp("read", "[Epic editor_toolset.toolsets.data_table.DataTableTools] Lists the names of all rows in the data table. On UE 5.9 it calls EditorToolset.DataTableToolset.ListRows.", "epic_call_tool"),
  },
  epic_list_runtime_sources: {
    epicSchema: S_epic_list_runtime_sources,
    epicTool: { toolset: "DataRegistryToolset.DataRegistryTools", name: "DataRegistryToolset.DataRegistryTools.ListRuntimeSources", engines: ["5.8","5.9"] },
    ...bp("read", "[Epic DataRegistryToolset.DataRegistryTools] Returns the runtime sources for a Data Registry. This is the expanded list including transient child sources generated from meta sources. Will equal ListDataSources when the registry has no meta sources.", "epic_call_tool"),
  },
  epic_list_variables: {
    epicSchema: S_epic_list_variables,
    epicTool: { toolset: "EditorToolset.UserDefinedStructToolset", name: "EditorToolset.UserDefinedStructToolset.ListVariables", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.UserDefinedStructToolset] Returns the variables of a struct in authored order. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_load_asset: {
    epicSchema: S_epic_load_asset,
    epicTool: { toolset: "editor_toolset.toolsets.asset.AssetTools", name: "editor_toolset.toolsets.asset.AssetTools.load_asset", engines: ["5.8"], successors: [{ toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.LoadAsset", engines: ["5.9"], schema: S_epic_load_asset__1, rename: {"asset_path":"assetPath"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.asset.AssetTools] Loads an asset from the project. On UE 5.9 it calls EditorToolset.AssetToolset.LoadAsset.", "epic_call_tool"),
  },
  epic_move: {
    epicSchema: S_epic_move,
    epicTool: { toolset: "editor_toolset.toolsets.asset.AssetTools", name: "editor_toolset.toolsets.asset.AssetTools.move", engines: ["5.8"], successors: [{ toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.Move", engines: ["5.9"], schema: S_epic_move__1, rename: {"new_path":"newPath"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.asset.AssetTools] Moves or renames an asset or folder. On UE 5.9 it calls EditorToolset.AssetToolset.Move.", "epic_call_tool"),
  },
  epic_move_enumerator: {
    epicSchema: S_epic_move_enumerator,
    epicTool: { toolset: "EditorToolset.UserDefinedEnumToolset", name: "EditorToolset.UserDefinedEnumToolset.MoveEnumerator", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.UserDefinedEnumToolset] Moves an enumerator to a new position, shifting the others to accommodate it. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_move_variable: {
    epicSchema: S_epic_move_variable,
    epicTool: { toolset: "EditorToolset.UserDefinedStructToolset", name: "EditorToolset.UserDefinedStructToolset.MoveVariable", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.UserDefinedStructToolset] Moves a variable above or below another variable on the struct. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_randomize_instance_parameters: {
    epicSchema: S_epic_randomize_instance_parameters,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.RandomizeInstanceParameters", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets random values to the Float (between 0 and 1, whatever the parameter's range), Bool, enum and Color parameters of an instance, as one undo step. Others keep their values. Its object must be compiled: the values are drawn for its parameters. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_read_file: {
    epicSchema: S_epic_read_file,
    epicTool: { toolset: "editor_toolset.toolsets.asset.AssetTools", name: "editor_toolset.toolsets.asset.AssetTools.read_file", engines: ["5.8"] },
    ...bp("read", "[Epic editor_toolset.toolsets.asset.AssetTools] Reads a text file from disk and returns its contents. Only files under /Game/, an enabled plugin's Content/ directory, or the project Saved/ directory may be read. Only plain text formats are supported. Available on UE 5.8; absent from UE 5.9.", "epic_call_tool"),
  },
  epic_read_texture: {
    epicSchema: S_epic_read_texture,
    epicTool: { toolset: "EditorToolset.TextureToolset", name: "EditorToolset.TextureToolset.ReadTexture", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.TextureToolset] Reads a Texture and returns it as an image. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_reload_asset: {
    epicSchema: S_epic_reload_asset,
    epicTool: { toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.ReloadAsset", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.AssetToolset] Reloads an asset from disk, discarding any unsaved in-memory changes. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_remove_all_links: {
    epicSchema: S_epic_remove_all_links,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.RemoveAllLinks", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Removes every link of a pin, as the graph editor's \"Break All Pin Links\" menu entry does, also of an orphaned pin (see PinDetails' bIsOrphaned). Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_remove_clothing_from_section: {
    epicSchema: S_epic_remove_clothing_from_section,
    epicTool: { toolset: "ChaosClothAssetToolset.ChaosClothAssetToolset", name: "ChaosClothAssetToolset.ChaosClothAssetToolset.RemoveClothingFromSection", engines: ["5.9"] },
    ...bp("mutate", "[Epic ChaosClothAssetToolset.ChaosClothAssetToolset] Removes the clothing binding from a specific LOD section on the skeletal mesh. Mirrors the SkeletalMesh Editor's \"Remove Clothing Data\" action. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_remove_collisions: {
    epicSchema: S_epic_remove_collisions,
    epicTool: { toolset: "editor_toolset.toolsets.static_mesh.StaticMeshTools", name: "editor_toolset.toolsets.static_mesh.StaticMeshTools.remove_collisions", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.RemoveCollisions", engines: ["5.9"], schema: S_epic_remove_collisions__1 }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.static_mesh.StaticMeshTools] Removes all collision shapes from a static mesh. On UE 5.9 it calls EditorToolset.StaticMeshToolset.RemoveCollisions.", "epic_call_tool"),
  },
  epic_remove_entry: {
    epicSchema: S_epic_remove_entry,
    epicTool: { toolset: "editor_toolset.toolsets.string_table.StringTableTools", name: "editor_toolset.toolsets.string_table.StringTableTools.remove_entry", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StringTableToolset", name: "EditorToolset.StringTableToolset.RemoveEntry", engines: ["5.9"], schema: S_epic_remove_entry__1, rename: {"string_table":"stringTable"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.string_table.StringTableTools] Removes an entry from the string table. On UE 5.9 it calls EditorToolset.StringTableToolset.RemoveEntry.", "epic_call_tool"),
  },
  epic_remove_enumerator: {
    epicSchema: S_epic_remove_enumerator,
    epicTool: { toolset: "EditorToolset.UserDefinedEnumToolset", name: "EditorToolset.UserDefinedEnumToolset.RemoveEnumerator", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.UserDefinedEnumToolset] Removes the enumerator at the given index, shifting later enumerators down to fill the gap. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_remove_gradient: {
    epicSchema: S_epic_remove_gradient,
    epicTool: { toolset: "EditorToolset.CurveAtlasToolset", name: "EditorToolset.CurveAtlasToolset.RemoveGradient", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.CurveAtlasToolset] Removes a gradient from an atlas, shifting later rows up to fill the gap. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_remove_input_param: {
    epicSchema: S_epic_remove_input_param,
    epicTool: { toolset: "TextureGraphToolset.TextureGraphTools", name: "TextureGraphToolset.TextureGraphTools.RemoveInputParam", engines: ["5.9"] },
    ...bp("unknown", "[Epic TextureGraphToolset.TextureGraphTools] Removes the input-parameter node exposing the named parameter. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_remove_layout_blocks: {
    epicSchema: S_epic_remove_layout_blocks,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.RemoveLayoutBlocks", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Removes blocks of a UV layout, as the layout editor's Delete does, as one undo step. Not for an Overlay layout. Nothing is removed if any block is not found. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_remove_link: {
    epicSchema: S_epic_remove_link,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.RemoveLink", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Removes the link between an output pin and an input pin, also of an orphaned pin (see PinDetails' bIsOrphaned). Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_remove_lods: {
    epicSchema: S_epic_remove_lods,
    epicTool: { toolset: "editor_toolset.toolsets.static_mesh.StaticMeshTools", name: "editor_toolset.toolsets.static_mesh.StaticMeshTools.remove_lods", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.RemoveLods", engines: ["5.9"], schema: S_epic_remove_lods__1 }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.static_mesh.StaticMeshTools] Removes all auto-generated LODs from a static mesh, keeping only LOD 0. On UE 5.9 it calls EditorToolset.StaticMeshToolset.RemoveLods.", "epic_call_tool"),
  },
  epic_remove_macro: {
    epicSchema: S_epic_remove_macro,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.RemoveMacro", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Removes a macro from a Macro Library, as one undo step. Closes the library's open editors. Macro Instance nodes using it are left without a macro, as when the Macro Library editor removes it. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_remove_macro_variable: {
    epicSchema: S_epic_remove_macro_variable,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.RemoveMacroVariable", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Removes an input or an output of a macro, as one undo step. The links of its pins in the macro's graph and in its loaded Macro Instance nodes are removed. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_remove_node: {
    epicSchema: S_epic_remove_node,
    epicTool: { toolset: "TextureGraphToolset.TextureGraphTools", name: "TextureGraphToolset.TextureGraphTools.RemoveNode", engines: ["5.9"] },
    ...bp("unknown", "[Epic TextureGraphToolset.TextureGraphTools] Removes a node and all its connected edges from the graph. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_remove_nodes: {
    epicSchema: S_epic_remove_nodes,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.RemoveNodes", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Removes nodes and comment boxes, and their links, as the graph editor's Delete command does, as one undo step. Nothing is removed if any node is not found or cannot be removed (bCanDelete false, e.g. the base Object node). Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_remove_output: {
    epicSchema: S_epic_remove_output,
    epicTool: { toolset: "TextureGraphToolset.TextureGraphTools", name: "TextureGraphToolset.TextureGraphTools.RemoveOutput", engines: ["5.9"] },
    ...bp("unknown", "[Epic TextureGraphToolset.TextureGraphTools] Removes the Output node exposing the named output. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_remove_pin: {
    epicSchema: S_epic_remove_pin,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.RemovePin", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Removes a pin the node allows to remove (bCanRemove), as the graph editor's \"Remove pin\" menu entry does: usually a pin added with AddPin. Some nodes keep at least one such pin, or refuse to remove a linked pin: remove the link first. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_remove_row: {
    epicSchema: S_epic_remove_row,
    epicTool: { toolset: "editor_toolset.toolsets.curve_table.CurveTableTools", name: "editor_toolset.toolsets.curve_table.CurveTableTools.remove_row", engines: ["5.8"], successors: [{ toolset: "EditorToolset.CurveTableToolset", name: "EditorToolset.CurveTableToolset.RemoveRow", engines: ["5.9"], schema: S_epic_remove_row__1, rename: {"curve_table":"curveTable","row_name":"rowName"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.curve_table.CurveTableTools] Removes a row from the curve table. On UE 5.9 it calls EditorToolset.CurveTableToolset.RemoveRow.", "epic_call_tool"),
  },
  epic_remove_rows: {
    epicSchema: S_epic_remove_rows,
    epicTool: { toolset: "editor_toolset.toolsets.data_table.DataTableTools", name: "editor_toolset.toolsets.data_table.DataTableTools.remove_rows", engines: ["5.8"], successors: [{ toolset: "EditorToolset.DataTableToolset", name: "EditorToolset.DataTableToolset.RemoveRows", engines: ["5.9"], schema: S_epic_remove_rows__1, rename: {"data_table":"dataTable","row_names":"rowNames"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.data_table.DataTableTools] Removes rows from the data table. On UE 5.9 it calls EditorToolset.DataTableToolset.RemoveRows.", "epic_call_tool"),
  },
  epic_remove_user_asset_tags: {
    epicSchema: S_epic_remove_user_asset_tags,
    epicTool: { toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.RemoveUserAssetTags", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.AssetToolset] Removes the given User Asset Tags from an asset. Pass tag names without the UAT. prefix. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_remove_variable: {
    epicSchema: S_epic_remove_variable,
    epicTool: { toolset: "EditorToolset.UserDefinedStructToolset", name: "EditorToolset.UserDefinedStructToolset.RemoveVariable", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.UserDefinedStructToolset] Removes a variable from a struct. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_rename_row: {
    epicSchema: S_epic_rename_row,
    epicTool: { toolset: "editor_toolset.toolsets.curve_table.CurveTableTools", name: "editor_toolset.toolsets.curve_table.CurveTableTools.rename_row", engines: ["5.8"], successors: [{ toolset: "EditorToolset.CurveTableToolset", name: "EditorToolset.CurveTableToolset.RenameRow", engines: ["5.9"], schema: S_epic_rename_row__1, rename: {"curve_table":"curveTable","row_name":"rowName","new_row_name":"newRowName"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.curve_table.CurveTableTools] Renames a row in the curve table. On UE 5.9 it calls EditorToolset.CurveTableToolset.RenameRow.", "epic_call_tool"),
  },
  epic_rename_rows: {
    epicSchema: S_epic_rename_rows,
    epicTool: { toolset: "editor_toolset.toolsets.data_table.DataTableTools", name: "editor_toolset.toolsets.data_table.DataTableTools.rename_rows", engines: ["5.8"], successors: [{ toolset: "EditorToolset.DataTableToolset", name: "EditorToolset.DataTableToolset.RenameRows", engines: ["5.9"], schema: S_epic_rename_rows__1, rename: {"data_table":"dataTable"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.data_table.DataTableTools] Renames one or more rows in the data table. On UE 5.9 it calls EditorToolset.DataTableToolset.RenameRows.", "epic_call_tool"),
  },
  epic_rename_variable: {
    epicSchema: S_epic_rename_variable,
    epicTool: { toolset: "EditorToolset.UserDefinedStructToolset", name: "EditorToolset.UserDefinedStructToolset.RenameVariable", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.UserDefinedStructToolset] Renames a variable. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_reset_instance_parameters: {
    epicSchema: S_epic_reset_instance_parameters,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.ResetInstanceParameters", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets parameters of an instance back to their object's defaults, as the instance editor's reset buttons do, as one undo step. A parameter without a value is ignored. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_sample_gradient: {
    epicSchema: S_epic_sample_gradient,
    epicTool: { toolset: "EditorToolset.CurveAtlasToolset", name: "EditorToolset.CurveAtlasToolset.SampleGradient", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.CurveAtlasToolset] Evaluates a gradient with the asset's hue, saturation, brightness, vibrance and alpha-range adjustments applied, so the result can differ from the keyed values. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_save_asset: {
    epicSchema: S_epic_save_asset,
    epicTool: { toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.SaveAsset", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.AssetToolset] Saves an asset to disk. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_save_assets: {
    epicSchema: S_epic_save_assets,
    epicTool: { toolset: "editor_toolset.toolsets.asset.AssetTools", name: "editor_toolset.toolsets.asset.AssetTools.save_assets", engines: ["5.8"] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.asset.AssetTools] Saves assets to disk. Available on UE 5.8; absent from UE 5.9.", "epic_call_tool"),
  },
  epic_search: {
    epicSchema: S_epic_search,
    epicTool: { toolset: "SemanticSearchToolset.SemanticSearchToolset", name: "SemanticSearchToolset.SemanticSearchToolset.Search", engines: ["5.8"] },
    ...bp("read", "[Epic SemanticSearchToolset.SemanticSearchToolset] Run a semantic search over the Content Browser assets indexed by the SemanticSearch plugin. Available on UE 5.8; absent from UE 5.9.", "epic_call_tool"),
  },
  epic_search_row_structs: {
    epicSchema: S_epic_search_row_structs,
    epicTool: { toolset: "editor_toolset.toolsets.data_table.DataTableTools", name: "editor_toolset.toolsets.data_table.DataTableTools.search_row_structs", engines: ["5.8"], successors: [{ toolset: "EditorToolset.DataTableToolset", name: "EditorToolset.DataTableToolset.SearchRowStructs", engines: ["5.9"], schema: S_epic_search_row_structs__1, rename: {"struct_name":"structName"} }] },
    ...bp("read", "[Epic editor_toolset.toolsets.data_table.DataTableTools] Finds structs that can be used as a DataTable schema. On UE 5.9 it calls EditorToolset.DataTableToolset.SearchRowStructs.", "epic_call_tool"),
  },
  epic_set_alpha_stops: {
    epicSchema: S_epic_set_alpha_stops,
    epicTool: { toolset: "EditorToolset.CurveAtlasToolset", name: "EditorToolset.CurveAtlasToolset.SetAlphaStops", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.CurveAtlasToolset] Replaces the alpha stops of a gradient, leaving its color keys untouched. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_anim_class_parameter: {
    epicSchema: S_epic_set_anim_class_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetAnimClassParameter", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets the value of a Anim Class parameter of an instance, as one undo step. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_bitflags: {
    epicSchema: S_epic_set_bitflags,
    epicTool: { toolset: "EditorToolset.UserDefinedEnumToolset", name: "EditorToolset.UserDefinedEnumToolset.SetBitflags", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.UserDefinedEnumToolset] Sets whether the enum is treated as a bitflags type. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_bool_parameter: {
    epicSchema: S_epic_set_bool_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetBoolParameter", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets the value of a Bool parameter of an instance, as one undo step. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_channel_keys: {
    epicSchema: S_epic_set_channel_keys,
    epicTool: { toolset: "EditorToolset.CurveAtlasToolset", name: "EditorToolset.CurveAtlasToolset.SetChannelKeys", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.CurveAtlasToolset] Replaces the raw keys of one channel of a gradient, leaving the other channels untouched. Tangents of keys set to an automatic tangent mode are recomputed; authored tangents are kept. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_collision_complexity: {
    epicSchema: S_epic_set_collision_complexity,
    epicTool: { toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.SetCollisionComplexity", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.StaticMeshToolset] Sets the collision trace behavior of a static mesh. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_color_parameter: {
    epicSchema: S_epic_set_color_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetColorParameter", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets the value of a Color parameter of an instance, as one undo step. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_color_stops: {
    epicSchema: S_epic_set_color_stops,
    epicTool: { toolset: "EditorToolset.CurveAtlasToolset", name: "EditorToolset.CurveAtlasToolset.SetColorStops", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.CurveAtlasToolset] Replaces the color stops of a gradient, leaving its alpha keys untouched. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_customizable_object_properties: {
    epicSchema: S_epic_set_customizable_object_properties,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetCustomizableObjectProperties", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets settings of a Customizable Object itself, as listed in its info's Properties, as the Customizable Object editor's details panel and its Compile Options menu set them, as one undo step: e.g. compile options such as bUseLegacyLayouts, OptimizationLevel or TextureCompression, or MeshCompileType with the WorkingSet it uses. Root-only settings (most compile options) cannot be set on a child object, whose compilation uses its root's. Nothing is set if any setting cannot be. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_display_name: {
    epicSchema: S_epic_set_display_name,
    epicTool: { toolset: "EditorToolset.UserDefinedEnumToolset", name: "EditorToolset.UserDefinedEnumToolset.SetDisplayName", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.UserDefinedEnumToolset] Sets the display name of the enumerator at the given index. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_entry: {
    epicSchema: S_epic_set_entry,
    epicTool: { toolset: "editor_toolset.toolsets.string_table.StringTableTools", name: "editor_toolset.toolsets.string_table.StringTableTools.set_entry", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StringTableToolset", name: "EditorToolset.StringTableToolset.SetEntry", engines: ["5.9"], schema: S_epic_set_entry__1, rename: {"string_table":"stringTable"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.string_table.StringTableTools] Adds or updates an entry in the string table. If the key already exists its value is replaced; otherwise a new entry is created. On UE 5.9 it calls EditorToolset.StringTableToolset.SetEntry.", "epic_call_tool"),
  },
  epic_set_enum_parameter: {
    epicSchema: S_epic_set_enum_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetEnumParameter", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets the value of a Enum parameter of an instance, as one undo step. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_external_pin_source: {
    epicSchema: S_epic_set_external_pin_source,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetExternalPinSource", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets the Expose Pin node an External Pin node takes its value from, as its details panel does: the External Pin's output then carries what is linked to the Expose Pin's input, in the same or another object. Both nodes must have the same PinType. The node info of an External Pin reports its current source. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_float_parameter: {
    epicSchema: S_epic_set_float_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetFloatParameter", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets the value of a Float parameter of an instance, as one undo step. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_gradients: {
    epicSchema: S_epic_set_gradients,
    epicTool: { toolset: "EditorToolset.CurveAtlasToolset", name: "EditorToolset.CurveAtlasToolset.SetGradients", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.CurveAtlasToolset] Replaces the gradients of an atlas, rebuilding its texture once. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_instance_customizable_object: {
    epicSchema: S_epic_set_instance_customizable_object,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetInstanceCustomizableObject", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Makes an instance an instance of another Customizable Object. The values of the parameters the objects share are kept; if the new object is compiled, those of parameters it does not have are dropped, as one undo step. As the instance's own SetObject, an update of the instance already running or queued is not cancelled: what it generates for the previous object is set on the instance when it ends, until the instance is updated again. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_instance_state: {
    epicSchema: S_epic_set_instance_state,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetInstanceState", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets the state of an instance, as the instance editor's state selector does, as one undo step. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_instanced_struct_parameter: {
    epicSchema: S_epic_set_instanced_struct_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetInstancedStructParameter", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets the value of a InstancedStruct parameter of an instance, as one undo step. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_keys: {
    epicSchema: S_epic_set_keys,
    epicTool: { toolset: "editor_toolset.toolsets.curve_table.CurveTableTools", name: "editor_toolset.toolsets.curve_table.CurveTableTools.set_keys", engines: ["5.8"], successors: [{ toolset: "EditorToolset.CurveTableToolset", name: "EditorToolset.CurveTableToolset.SetKeys", engines: ["5.9"], schema: S_epic_set_keys__1, rename: {"curve_table":"curveTable","row_name":"rowName"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.curve_table.CurveTableTools] Replaces all keys in a row with the provided list. On UE 5.9 it calls EditorToolset.CurveTableToolset.SetKeys.", "epic_call_tool"),
  },
  epic_set_layout_block_properties: {
    epicSchema: S_epic_set_layout_block_properties,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetLayoutBlockProperties", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets the same field values on blocks of a UV layout, as the layout editor does on the selected blocks, as one undo step, keeping their Ids. A value can give only some fields: e.g. Max \"(X=2)\" keeps each block's Max.Y. Not for an Overlay layout. Nothing is set if any block is not found or any value cannot be set. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_layout_properties: {
    epicSchema: S_epic_set_layout_properties,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetLayoutProperties", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets settings of a UV layout (its Properties), as its layout editor does, as one undo step: a mesh pin's layout, or a node's own (e.g. the blocks an Edit Mesh Section patches; none on a new node). A new mesh pin layout is 4x4 with one block covering it. Grid sizes are powers of two up to 128; with the Fixed PackingStrategy, GridSize is at most MaxGridSize. A new GridSize scales the blocks to keep covering the same UVs; one that would make two blocks without a mask overlap that did not before is refused, as only the first would get the vertices of the shared cells. Blocks are edited with the block functions. Nothing is set if any setting cannot be. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_lod_thresholds: {
    epicSchema: S_epic_set_lod_thresholds,
    epicTool: { toolset: "editor_toolset.toolsets.static_mesh.StaticMeshTools", name: "editor_toolset.toolsets.static_mesh.StaticMeshTools.set_lod_thresholds", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.SetLodThresholds", engines: ["5.9"], schema: S_epic_set_lod_thresholds__1 }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.static_mesh.StaticMeshTools] Sets the screen-size thresholds at which each LOD becomes active. Screen size is a ratio of the mesh's screen height to the viewport height. A value of 1.0 means the mesh fills the full viewport height; values above 1.0 are valid and mean the mesh must appear larger than the viewport before the next LOD activates. Thresholds must be in strictly descending order (LOD 0 has the largest threshold), and there must be exactly one threshold per LOD. On UE 5.9 it calls EditorToolset.StaticMeshToolset.SetLodThresholds.", "epic_call_tool"),
  },
  epic_set_macro_properties: {
    epicSchema: S_epic_set_macro_properties,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetMacroProperties", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets settings of a macro, as one undo step. Nothing is set if any setting cannot be. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_macro_variable_properties: {
    epicSchema: S_epic_set_macro_variable_properties,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetMacroVariableProperties", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets settings of an input or an output of a macro, as one undo step. Nothing is set if any setting cannot be. Macro Instance nodes keep their pins until refreshed, as with the Macro Library editor: compiling an object reports those it uses, and SetNodeProperties refreshes one (e.g. setting its ParentMacro to the same macro). The pin of a renamed variable keeps its links; that of a retyped one becomes an orphaned pin with them (see FCustomizableObjectScriptingPinDetails::bIsOrphaned). Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_material: {
    epicSchema: S_epic_set_material,
    epicTool: { toolset: "editor_toolset.toolsets.static_mesh.StaticMeshTools", name: "editor_toolset.toolsets.static_mesh.StaticMeshTools.set_material", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.SetMaterial", engines: ["5.9"], schema: S_epic_set_material__1, rename: {"slot_name":"slotName"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.static_mesh.StaticMeshTools] Assigns a material to a named slot on a static mesh asset. This affects all instances of the mesh that do not override the slot material. Use set_component_material_override to change materials on a single instance. On UE 5.9 it calls EditorToolset.StaticMeshToolset.SetMaterial.", "epic_call_tool"),
  },
  epic_set_material_parameter: {
    epicSchema: S_epic_set_material_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetMaterialParameter", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets the value of a Material parameter of an instance, as one undo step. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_nanite_enabled: {
    epicSchema: S_epic_set_nanite_enabled,
    epicTool: { toolset: "editor_toolset.toolsets.static_mesh.StaticMeshTools", name: "editor_toolset.toolsets.static_mesh.StaticMeshTools.set_nanite_enabled", engines: ["5.8"], successors: [{ toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.SetNaniteEnabled", engines: ["5.9"], schema: S_epic_set_nanite_enabled__1, rename: {"enabled":"bEnabled"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.static_mesh.StaticMeshTools] Enables or disables Nanite for a static mesh. Changing this setting triggers a mesh rebuild. Nanite is most beneficial for high-polygon meshes. Low-polygon meshes may not benefit from Nanite. On UE 5.9 it calls EditorToolset.StaticMeshToolset.SetNaniteEnabled.", "epic_call_tool"),
  },
  epic_set_node_alias: {
    epicSchema: S_epic_set_node_alias,
    epicTool: { toolset: "TextureGraphToolset.TextureGraphTools", name: "TextureGraphToolset.TextureGraphTools.SetNodeAlias", engines: ["5.9"] },
    ...bp("unknown", "[Epic TextureGraphToolset.TextureGraphTools] Renames a node by setting its primary pin's alias name. For Output nodes this additionally syncs OutputSettings.OutputName so the bake's export filename matches the new node name. For other node types, sets the alias on the node's first output pin (or first input pin for input-only nodes like Scalar/Color/Texture). Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_node_comment: {
    epicSchema: S_epic_set_node_comment,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetNodeComment", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets the comment of a node: the text of a comment box, or the comment bubble shown above any other node. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_node_position: {
    epicSchema: S_epic_set_node_position,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetNodePosition", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Moves a node in the graph editor. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_node_properties: {
    epicSchema: S_epic_set_node_properties,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetNodeProperties", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets properties of a node, as listed in its Properties, as one undo step. The node updates as when the details panel edits them, then rebuilds its pins from them, keeping its links where the pins remain. Values are set in the order the node type declares its properties, and each one keeps the value given, even if setting a later one changes it (e.g. a projector's ProjectorBone resets its DefaultValue). Nothing is set if any property cannot be. Also sets the settings of a comment box: NodeWidth, NodeHeight (at least 1), CommentColor, FontSize (1 to 1000), bCommentBubbleVisible_InDetailsPanel (\"Show Bubble When Zoomed\"), bColorCommentBubble (\"Color Bubble\"), MoveMode (GroupMovement moves the nodes inside the box with it, NoGroupMovement does not) and NodeDetails (its tooltip). Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_output_settings: {
    epicSchema: S_epic_set_output_settings,
    epicTool: { toolset: "TextureGraphToolset.TextureGraphTools", name: "TextureGraphToolset.TextureGraphTools.SetOutputSettings", engines: ["5.9"] },
    ...bp("unknown", "[Epic TextureGraphToolset.TextureGraphTools] Typed shortcut for the most common Output-node configuration. Sets BaseName, FolderPath, and TexturePresetType (cascading preset defaults for Compression/LODGroup/sRGB), then syncs the node's display name and export name to BaseName. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_parent_object: {
    epicSchema: S_epic_set_parent_object,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetParentObject", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Makes a Customizable Object a child of another one, attached to a Group node of the parent, or a root object again. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_pin_hidden: {
    epicSchema: S_epic_set_pin_hidden,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetPinHidden", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Hides or shows a pin, as the visibility box of the node's Pin Viewer does. Only unlinked pins of nodes with a Pin Viewer can be hidden, and some nodes keep some pins visible; any pin can be shown. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_pin_name: {
    epicSchema: S_epic_set_pin_name,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetPinName", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets the name typed in a pin's name box in the graph editor (EditableName), for pins that have one (bCanRename): e.g. the morph a Mesh Morph Stack Definition input applies. Its pin path does not change. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_pin_properties: {
    epicSchema: S_epic_set_pin_properties,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetPinProperties", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets settings of a pin, as listed in its Properties (in its node's PinDetails), as the node's Pin Viewer edits them, as one undo step: e.g. the PinMode of a Mesh Section's texture pin (\"Mutable\" when Mutable must modify the texture, as images projected or added by modifiers need), its UVLayoutMode or its ReferenceTexture. Some settings cannot change while the pin is linked (e.g. PinMode): set them before linking. The node may rebuild its pins. Nothing is set if any setting cannot be. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_pin_type: {
    epicSchema: S_epic_set_pin_type,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetPinType", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Changes the type or subtype of a pin, as the \"Pin Type\" and \"Pin Subtype\" entries of the pin's context menu in the graph editor do, for pins with AllowedPinTypes or AllowedPinSubTypes: e.g. a parameter pin of a Material Modify node (Float, Color, Texture or Passthrough Texture), a layer pin of a Texture Layer node, or a material slot pin of a Skeletal Mesh Component node (Overlay or Override). As in the graph editor, a linked pin cannot change its type, but can change its subtype. The node rebuilds its pins, as one undo step: the pin may get other settings and another path. Nothing is set if any value cannot be. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_pin_value: {
    epicSchema: S_epic_set_pin_value,
    epicTool: { toolset: "TextureGraphToolset.TextureGraphTools", name: "TextureGraphToolset.TextureGraphTools.SetPinValue", engines: ["5.9"] },
    ...bp("unknown", "[Epic TextureGraphToolset.TextureGraphTools] Sets one input pin's value on a node, resolving the pin by argument name or alias. For a polymorphic Variant pin (which takes its value from a connected node, not a string) this creates an inline constant node matching the value (a scalar, color, or vector inferred from the value string) and connects it to the pin, replacing any existing source. Re-setting an ordinary pin to the value it already holds is an idempotent success. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_primitive_parameter: {
    epicSchema: S_epic_set_primitive_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetPrimitiveParameter", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets the value of a Primitive parameter of an instance, as one undo step. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_projector_parameter: {
    epicSchema: S_epic_set_projector_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetProjectorParameter", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets the value of a Projector parameter of an instance, as one undo step. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_quality_level_min_lod: {
    epicSchema: S_epic_set_quality_level_min_lod,
    epicTool: { toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.SetQualityLevelMinLod", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.StaticMeshToolset] Merges per-quality-level Min LOD overrides into a static mesh. Quality levels not listed in Overrides keep their current value; pass -1 to clear a level's override. Leaves the fallback Min LOD unchanged. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_quality_level_min_lod_default: {
    epicSchema: S_epic_set_quality_level_min_lod_default,
    epicTool: { toolset: "EditorToolset.StaticMeshToolset", name: "EditorToolset.StaticMeshToolset.SetQualityLevelMinLodDefault", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.StaticMeshToolset] Sets the fallback Min LOD for quality levels with no explicit override. Leaves existing per-quality-level overrides unchanged. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_rows: {
    epicSchema: S_epic_set_rows,
    epicTool: { toolset: "editor_toolset.toolsets.data_table.DataTableTools", name: "editor_toolset.toolsets.data_table.DataTableTools.set_rows", engines: ["5.8"], successors: [{ toolset: "EditorToolset.DataTableToolset", name: "EditorToolset.DataTableToolset.SetRows", engines: ["5.9"], schema: S_epic_set_rows__1, rename: {"data_table":"dataTable"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.data_table.DataTableTools] Sets column values for one or more rows. On UE 5.9 it calls EditorToolset.DataTableToolset.SetRows.", "epic_call_tool"),
  },
  epic_set_skeletal_mesh_parameter: {
    epicSchema: S_epic_set_skeletal_mesh_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetSkeletalMeshParameter", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets the value of a Skeletal Mesh parameter of an instance, as one undo step. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_texture_parameter: {
    epicSchema: S_epic_set_texture_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetTextureParameter", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets the value of a Texture parameter of an instance, as one undo step. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_tooltip: {
    epicSchema: S_epic_set_tooltip,
    epicTool: { toolset: "EditorToolset.UserDefinedStructToolset", name: "EditorToolset.UserDefinedStructToolset.SetTooltip", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.UserDefinedStructToolset] Sets the struct-level developer tooltip. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_transform_parameter: {
    epicSchema: S_epic_set_transform_parameter,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.SetTransformParameter", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Sets the value of a Transform parameter of an instance, as one undo step. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_variable_default_value: {
    epicSchema: S_epic_set_variable_default_value,
    epicTool: { toolset: "EditorToolset.UserDefinedStructToolset", name: "EditorToolset.UserDefinedStructToolset.SetVariableDefaultValue", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.UserDefinedStructToolset] Sets a variable's default value. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_variable_editable_on_instance: {
    epicSchema: S_epic_set_variable_editable_on_instance,
    epicTool: { toolset: "EditorToolset.UserDefinedStructToolset", name: "EditorToolset.UserDefinedStructToolset.SetVariableEditableOnInstance", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.UserDefinedStructToolset] Sets whether a variable is editable on instances of the struct. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_variable_save_game: {
    epicSchema: S_epic_set_variable_save_game,
    epicTool: { toolset: "EditorToolset.UserDefinedStructToolset", name: "EditorToolset.UserDefinedStructToolset.SetVariableSaveGame", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.UserDefinedStructToolset] Sets whether a variable participates in SaveGame archives. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_set_variable_tooltip: {
    epicSchema: S_epic_set_variable_tooltip,
    epicTool: { toolset: "EditorToolset.UserDefinedStructToolset", name: "EditorToolset.UserDefinedStructToolset.SetVariableTooltip", engines: ["5.9"] },
    ...bp("mutate", "[Epic EditorToolset.UserDefinedStructToolset] Sets a variable's developer tooltip. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_update_customizable_object_instance: {
    epicSchema: S_epic_update_customizable_object_instance,
    epicTool: { toolset: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem", name: "CustomizableObjectEditor.CustomizableObjectScriptingSubsystem.UpdateCustomizableObjectInstance", engines: ["5.9"] },
    ...bp("mutate", "[Epic CustomizableObjectEditor.CustomizableObjectScriptingSubsystem] Generates the meshes, materials and textures of an instance from its parameters, in the background. If its object is not compiled, the update compiles it first, as any update does (the editor's automatic compilation), unless that is disabled or the object's last compilation failed: the result is then an Error (see CompileCustomizableObject). In a commandlet it compiles and updates before returning. The functions that change an instance (Set...Parameter, SetInstanceState, ResetInstanceParameters...) do not update it: set all the values, then call this once to get what the instance generates. With nothing to regenerate, it completes with what the instance generated, once no other update of it is pending. What is generated is transient: it is not saved with the instance. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_update_metadata_tags: {
    epicSchema: S_epic_update_metadata_tags,
    epicTool: { toolset: "editor_toolset.toolsets.asset.AssetTools", name: "editor_toolset.toolsets.asset.AssetTools.update_metadata_tags", engines: ["5.8"], successors: [{ toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.UpdateMetadataTags", engines: ["5.9"], schema: S_epic_update_metadata_tags__1, rename: {"asset_path":"assetPath","set_tags":"setTags","remove_tags":"removeTags"} }] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.asset.AssetTools] Sets or removes metadata tags on an asset. On UE 5.9 it calls EditorToolset.AssetToolset.UpdateMetadataTags.", "epic_call_tool"),
  },
  epic_validate_assets: {
    epicSchema: S_epic_validate_assets,
    epicTool: { toolset: "EditorToolset.AssetToolset", name: "EditorToolset.AssetToolset.ValidateAssets", engines: ["5.9"] },
    ...bp("read", "[Epic EditorToolset.AssetToolset] Validates the given assets and returns the errors and warnings found. Available on UE 5.9; absent from UE 5.8.", "epic_call_tool"),
  },
  epic_write_file: {
    epicSchema: S_epic_write_file,
    epicTool: { toolset: "editor_toolset.toolsets.asset.AssetTools", name: "editor_toolset.toolsets.asset.AssetTools.write_file", engines: ["5.8"] },
    ...bp("mutate", "[Epic editor_toolset.toolsets.asset.AssetTools] Writes text content to a file on disk. Only files under /Game/, an enabled plugin's Content/ directory, or the project Saved/ directory may be written. Only plain text formats are supported. Overwrites the file if it already exists. Available on UE 5.8; absent from UE 5.9.", "epic_call_tool"),
  },
};

/** The parameters those actions accept, declared so the MCP layer stops stripping them. */
export const schema: Record<string, z.ZodType> = {
  asset_name: z.string().optional(),
  asset_path: z.string().optional(),
  asset_paths: z.array(z.unknown()).optional(),
  asset_type: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("Represents a reference to a UObject or UClass."),
  assetName: z.string().optional().describe("Name of the new asset; empty for default (\"CA_Converted_<source>\")."),
  assetPath: z.unknown().optional().describe("SoftObjectPath of the reference asset."),
  assetPaths: z.array(z.unknown()).optional().describe("The content paths of the assets to validate."),
  assetType: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("The specific kind of DataAsset to make."),
  atlas: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("The atlas to modify."),
  bAbove: z.boolean().optional().describe("True to move above the anchor, false to move below."),
  base_radius: z.number().optional().describe("Radius at the base of the cone in Unreal units."),
  baseName: z.string().optional().describe("Name part of every baked asset, e.g. \"Character\" for \"SK_Character_Body\". Empty for the instance's name. Without characters file names cannot have (e.g. \":\" or…"),
  bCombineMeshes: z.boolean().optional().describe("When true, all meshes in the file merge into a single StaticMesh; when false, each mesh produces its own."),
  bDeleteRedirectors: z.boolean().optional().describe("When true, also deletes each redirector after its references are fixed up."),
  bEditableOnInstance: z.boolean().optional().describe("Whether the variable can be edited on instances."),
  bEnabled: z.boolean().optional().describe("True to enable Nanite, false to disable it."),
  bExportAllResources: z.boolean().optional().describe("Also bake the resources the instance uses unmodified (e.g. a texture Mutable passes through), rather than referencing them."),
  bGatherReferences: z.boolean().optional().describe("Gather the asset references the object uses. Modifies the object. False by default."),
  bGenerateConstantMaterialInstances: z.boolean().optional().describe("Bake Material Instance Constants rather than the instance's material instances."),
  bHidden: z.boolean().optional().describe("True to hide the pin, false to show it."),
  bImportCollision: z.boolean().optional().describe("When true, collision shapes in the file are imported, and a fallback is generated when it has none; when false, the mesh gets no collision."),
  bImportMaterials: z.boolean().optional().describe("When true, create Material assets for materials referenced in the file; when false, meshes import with no materials assigned."),
  bImportTextures: z.boolean().optional().describe("When true, create Texture2D assets for textures referenced by imported materials; only effective when bImportMaterials is true."),
  blockIds: z.array(z.unknown()).optional().describe("The Ids of the blocks."),
  bMakeUniqueName: z.boolean().optional().describe("If an asset exists at AssetPath, create the new one next to it with a free name, as the content browser makes it (e.g. \"CO_Character1\"), rather than fail."),
  bOnlyRecommended: z.boolean().optional().describe("Only list the node types recommended for new graphs: those the graph editor's context menu offers that are neither experimental nor deprecated (the menu shows…"),
  bRecomputeNormals: z.boolean().optional().describe("When true, normals in the file are ignored and recomputed; when false, the file's normals are kept."),
  bRecursive: z.boolean().optional().describe("Subfolders will be searched when this is set to true."),
  bReplaceExisting: z.boolean().optional().describe("Overwrite an existing CurveTable of the same name instead of failing. A file the CSV reader cannot read fails the import and leaves the existing table untouche…"),
  bSave: z.boolean().optional().describe("Save the imported asset; otherwise it is left unsaved."),
  bSaveGame: z.boolean().optional().describe("Whether the variable is included in SaveGame serialization."),
  bWritable: z.boolean().optional().describe("If true, only returns roots you can actually create/write to (e.g. a UEFN project narrows this to plugins it owns) -- use this instead of trying CreateFolder/M…"),
  channel: z.string().optional().describe("The channel to read."),
  chaosClothAssetPath: z.string().optional().describe("Object path to the source UChaosClothAssetBase (cloth or outfit asset)."),
  classFilter: z.array(z.unknown()).optional().describe("Same semantics as Search::ClassFilter. See Search for the list of currently-indexed base classes. Pass an empty array for no class filter."),
  clothingAssetName: z.string().optional().describe("Name of the Clothing Asset on the mesh (e.g., from CreateClothingAsset or ListClothingAssets)."),
  clothingLodIndex: z.number().optional().describe("LOD index within the clothing asset to bind. For ChaosClothAsset-derived types (bRequiresMatchingLodIndex == true in ListClothingAssets), pass the same value a…"),
  color: z.record(z.string(), z.unknown()).optional().describe("The graph editor's default is white: (R=1,G=1,B=1,A=1)."),
  combine_meshes: z.boolean().optional(),
  comment: z.string().optional().describe("Title of the box."),
  complexity: z.string().optional().describe("The collision trace behavior to apply. CTF_UseDefault defers to the project's DefaultShapeComplexity setting. Value display names: CTF_UseDefault = \"Project De…"),
  component: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("The skeletal mesh component to set."),
  componentName: z.string().optional().describe("A component the instance generated, as UpdateCustomizableObjectInstance's result lists them."),
  contains: z.string().optional().describe("If set, only returns roots containing this string (case-insensitive). A project can have well over a hundred roots (one per content plugin), so pass this to lo…"),
  content: z.string().optional(),
  curve_table: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("Represents a reference to a UObject or UClass."),
  curveTable: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("The CurveTable to modify."),
  data_table: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("Represents a reference to a UObject or UClass."),
  dataTable: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("The DataTable to modify."),
  default: z.number().optional().describe("Fallback Min LOD for quality levels with no explicit override."),
  default_value: z.number().optional(),
  defaultValue: z.unknown().optional().describe("The default value returned when sampling outside the key range. If unset, no default value is applied."),
  dimensions: z.record(z.string(), z.unknown()).optional().describe("Box size along x, y, z in Unreal units."),
  direction: z.string().optional().describe("\"Input\" or \"Output\", for a pin path, as for SetPinName."),
  displayName: z.string().optional().describe("The display name for the new enumerator. If empty, a default name is used."),
  enabled: z.boolean().optional(),
  enum: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("The enum to modify."),
  exposePinNodeName: z.string().optional().describe("An Expose Pin node (UCustomizableObjectNodeExposePin) of SourceObject. Empty to only set the object, without an Expose Pin, as choosing the object in the detai…"),
  expressionClass: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("An input-parameter expression type (a UTG_Expression_InputParam subclass)."),
  file_path: z.string().optional(),
  filePath: z.string().optional().describe("The absolute path of the .png file to write."),
  filter: z.unknown().optional().describe("Case-insensitive text matched against the type, display name and category. Empty lists everything."),
  folder_path: z.string().optional(),
  folderPath: z.string().optional().describe("The content-browser folder to create the asset in."),
  fromIndex: z.number().optional().describe("The current index of the enumerator."),
  fromNode: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("Source node (output side)."),
  fromPin: z.string().optional().describe("Name of the output pin on FromNode."),
  gradient: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("The gradient to append. Must not already be in the atlas."),
  gradients: z.array(z.unknown()).optional().describe("The gradients to place in the atlas, in row order. Must not contain nulls or duplicates."),
  graph: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("The TextureGraph to modify."),
  height: z.number().optional().describe("Cone height along the local +Z axis in Unreal units."),
  hull_count: z.number().optional(),
  hull_precision: z.number().optional(),
  hullCount: z.number().optional().describe("The number of convex hulls to generate."),
  hullPrecision: z.number().optional().describe("Controls the voxel precision of the decomposition."),
  import_materials: z.boolean().optional(),
  import_textures: z.boolean().optional(),
  importUniformScale: z.number().optional().describe("Uniform scale applied to the geometry as it is imported, so a file exported in the wrong units is corrected by the one import build rather than by a second bui…"),
  include_engine: z.boolean().optional(),
  index: z.number().optional().describe("The index of the enumerator to remove."),
  inputPinPath: z.string().optional().describe("Path of an input pin of the graph: \"NodeName.PinName\"."),
  instance: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("The instance to read."),
  interp_mode: z.string().optional(),
  interpMode: z.string().optional().describe("Interpolation mode applied to every imported key. Must be RCIM_Linear or RCIM_Constant. Value display names: RCIM_Linear = \"Linear\", RCIM_Constant = \"Constant\"…"),
  itemNames: z.array(z.unknown()).optional().describe("Item names to retrieve."),
  k: z.number().optional().describe("Maximum number of results to return. Must be >= 1. Defaults to 10."),
  key: z.unknown().optional().describe("The key to add, containing the time and value."),
  keys: z.array(z.unknown()).optional().describe("The keys to set, ordered by strictly increasing time."),
  layoutIndex: z.number().optional().describe("From 0 to the node's or the pin's NumLayouts - 1."),
  lod_index: z.number().optional(),
  lodIndex: z.number().optional().describe("Skeletal mesh LOD index to bind to."),
  macroLibrary: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("The Macro Library to edit."),
  macroName: z.string().optional().describe("Name of the new macro, unique as FCustomizableObjectScriptingMacroInfo::Name states."),
  major_radius: z.number().optional().describe("Distance from the torus centre to the centre of the tube, in Unreal units."),
  material: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("Represents a reference to a UObject or UClass."),
  max: z.record(z.string(), z.unknown()).optional().describe("Bottom right corner, excluded: Min (0,0) and Max (2,1) is two cells."),
  max_hull_verts: z.number().optional(),
  maxHullVerts: z.number().optional().describe("The maximum number of vertices per hull."),
  mesh: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("Represents a reference to a UObject or UClass."),
  min: z.record(z.string(), z.unknown()).optional().describe("Top left cell."),
  minor_radius: z.number().optional().describe("Radius of the tube cross-section, in Unreal units."),
  name: z.string().optional().describe("The name to type in the pin's name box."),
  new_path: z.string().optional(),
  new_row_name: z.string().optional(),
  newAlias: z.string().optional().describe("The new display name."),
  newAssetPath: z.string().optional().describe("Content path to the new CurveTable."),
  newName: z.string().optional().describe("New friendly name. Must be non-empty and unique within the struct."),
  newPath: z.string().optional().describe("The location of the copy."),
  newRowName: z.string().optional().describe("The new name for the row."),
  node: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("The node to remove."),
  nodeName: z.string().optional().describe("Name of a node of the graph with bCanAddPin."),
  nodeNameOrPinPath: z.string().optional().describe("The node or the mesh pin, as for SetLayoutProperties."),
  nodeNames: z.array(z.unknown()).optional().describe("Names of nodes or comment boxes of the graph, as GetGraphInfo returns them."),
  nodeType: z.string().optional().describe("Node type from ListNodeTypes, e.g. \"UCustomizableObjectNodeFloatParameter\". A graph has one base Object node (UCustomizableObjectNodeObject): another one is re…"),
  object: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("The Customizable Object to compile."),
  objectClass: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("The class of object this variable will reference."),
  objectOrMacro: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("The Customizable Object, or macro (GetMacro), whose graph to edit."),
  oldAssetPath: z.string().optional().describe("Content path to the old CurveTable."),
  oldName: z.string().optional().describe("Current friendly name of the variable."),
  outputFolder: z.string().optional().describe("Content-browser folder for the baked textures (e.g. \"/Game/Textures/Baked\")."),
  outputName: z.string().optional().describe("Desired output name; None leaves the default name."),
  outputNode: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("Node whose expression is UTG_Expression_Output."),
  outputPackagePath: z.string().optional().describe("Folder where the new asset should be created (e.g. \"/Game/Cloth/\")."),
  outputPath: z.string().optional().describe("Folder of the baked assets, e.g. \"/Game/Baked\". Virtual paths are accepted."),
  outputPinPath: z.string().optional().describe("Path of an output pin of the graph: \"NodeName.PinName\"."),
  overrides: z.record(z.string(), z.unknown()).optional().describe("Mapping of quality level to Min LOD override, or -1 to clear that level's override."),
  parameterName: z.string().optional().describe("An AnimClass parameter."),
  parameterNames: z.array(z.unknown()).optional().describe("Parameters to reset. Empty resets all of them."),
  parameters: z.string().optional().describe("The text."),
  paramName: z.string().optional().describe("Desired parameter name; None leaves the type's default name."),
  parentGroupNode: z.string().optional().describe("Name, or group name, of a Group node of ParentObject's graph. Required if ParentObject is set."),
  parentObject: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("Customizable Object the new one is a child of. Null or left out for a root object."),
  path: z.string().optional().describe("The project relative path at which to create the folder."),
  pathRegexes: z.array(z.unknown()).optional().describe("Same semantics as Search::PathRegexes. Pass an empty array for no path filter."),
  paths: z.array(z.unknown()).optional().describe("The internal asset/folder paths to convert."),
  pinName: z.string().optional().describe("Argument name or alias of the input pin."),
  pinPath: z.string().optional().describe("Path of an input or output pin of the graph: \"NodeName.PinName\"."),
  pinSubType: z.string().optional().describe("One of the pin's AllowedPinSubTypes, or None to keep its subtype. Checked against the pin before its type changes."),
  pinType: z.string().optional().describe("Pin type, e.g. \"mesh\": one of those the Macro Library editor offers for a variable."),
  position: z.record(z.string(), z.unknown()).optional().describe("Graph editor position of its top left corner, layout only. To frame nodes, start about 50 above and to the left of them."),
  posX: z.number().optional().describe("Editor-graph X position for the new node (defaults to 0)."),
  posY: z.number().optional().describe("Editor-graph Y position for the new node (defaults to 0)."),
  presetType: z.string().optional().describe("Which preset's defaults to cascade onto Compression/LODGroup/sRGB. ETG_TexturePresetType::None applies no cascade (leaves those settings untouched)."),
  properties: z.record(z.string(), z.unknown()).optional().describe("Its other fields, as for SetLayoutBlockProperties, e.g. Priority \"1\". Empty for the defaults."),
  query: z.string().optional().describe("Natural-language query. Must be non-empty."),
  radius: z.number().optional().describe("Cylinder radius in Unreal units."),
  recursive: z.boolean().optional(),
  registryName: z.string().optional().describe("The registry name."),
  relativeToName: z.string().optional().describe("Friendly name of the anchor variable."),
  remove_tags: z.array(z.unknown()).optional(),
  removeTags: z.array(z.unknown()).optional().describe("Tag names to remove. Removing a tag that does not exist is a no-op."),
  renames: z.record(z.string(), z.unknown()).optional().describe("A mapping of existing row names to their new names."),
  root_path: z.string().optional(),
  rootPath: z.string().optional().describe("The project relative path to the folder to search from."),
  row_name: z.string().optional(),
  row_names: z.array(z.unknown()).optional(),
  rowName: z.string().optional().describe("The name of the row to modify."),
  rowNames: z.array(z.unknown()).optional().describe("The names for the new rows."),
  schema: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("Represents a reference to a UObject or UClass."),
  sectionIndex: z.number().optional().describe("Section index within the LOD to bind to."),
  seed: z.number().optional().describe("The same seed gives the same values for the same compiled object."),
  set_tags: z.record(z.string(), z.unknown()).optional(),
  setTags: z.array(z.unknown()).optional().describe("Tag key/value pairs to set. Values are overwritten if the key already exists."),
  size: z.record(z.string(), z.unknown()).optional().describe("Width and height, at least 1. The graph editor makes 400 x 100 boxes."),
  skeletalMeshPath: z.string().optional().describe("Object path to the target USkeletalMesh asset."),
  slot_name: z.string().optional(),
  slotName: z.string().optional().describe("The name of the material slot to query."),
  source_file: z.string().optional(),
  sourceFile: z.string().optional().describe("The absolute path to the source file on disk."),
  sourceObject: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("The object of the Expose Pin node; it can be the edited object."),
  spec: z.record(z.string(), z.unknown()).optional().describe("Variable spec. Name must be non-empty and unique. ElementType is ignored."),
  state: z.string().optional().describe("A state of the instance's object, as GetCustomizableObjectInfo lists them. Not checked: an update ignores an unknown one."),
  stops: z.array(z.unknown()).optional().describe("The stops to set, ordered by strictly increasing time. Empty clears all alpha keys, leaving the gradient fully opaque."),
  string_table: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("Represents a reference to a UObject or UClass."),
  stringTable: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("The StringTable asset to query."),
  struct: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("The struct to modify."),
  struct_name: z.string().optional(),
  structFilter: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("If non-null, only registries whose item struct inherits from this struct are returned."),
  structName: z.string().optional().describe("If set, will filter structs by name using wildcard match."),
  structType: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("The script-struct type for the new variable."),
  tags: z.unknown().optional().describe("Tag names to add."),
  texture: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("Represents a reference to a UObject or UClass."),
  textureSize: z.number().optional().describe("Width in pixels that each gradient is baked to. Must be at least 2."),
  thresholds: z.array(z.unknown()).optional().describe("Screen-size threshold values, one per LOD, in descending order."),
  time: z.number().optional().describe("Position along the gradient; atlas rows bake the range 0 to 1."),
  toIndex: z.number().optional().describe("The index to move it to."),
  toNode: z.union([z.string(), z.record(z.string(), z.unknown())]).optional().describe("Destination node (input side)."),
  tooltip: z.string().optional().describe("The new tooltip text."),
  top_radius: z.number().optional().describe("Radius at the top of the cone in Unreal units. Set to 0 for a pointed cone; positive values produce a truncated cone (frustum)."),
  toPin: z.string().optional().describe("Name of the input pin on ToNode."),
  transform: z.record(z.string(), z.unknown()).optional().describe("The primitive transform in the mesh's local space."),
  triangle_percents: z.array(z.unknown()).optional(),
  trianglePercents: z.array(z.unknown()).optional().describe("Triangle retention fraction for each generated LOD."),
  typeName: z.string().optional().describe("One of the supported type names above."),
  value: z.unknown().optional().describe("An Animation Blueprint's generated class, or null for none. For the object's default instead, see ResetInstanceParameters."),
  values: z.string().optional().describe("A JSON object mapping row names to objects of property names and values to update. Only specified properties are updated; others remain unchanged."),
  variableName: z.string().optional().describe("Name of the new variable, unique as FCustomizableObjectScriptingMacroVariableInfo::Name states."),
};
