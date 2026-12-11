#include "AnimationHandlers.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"
#include "HandlerPagination.h"
#include "HandlerAssetCreate.h"
#include "HandlerJsonProperty.h"
#include "HandlerAnimNotify.h"
#include "HandlerPhysicsAsset.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/Skeleton.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/BlendSpace.h"
#include "Animation/BlendSpace1D.h"
#include "Factories/BlendSpaceFactory1D.h"
#include "Animation/AnimComposite.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "PoseSearch/PoseSearchSchema.h"
#include "PoseSearch/PoseSearchDerivedData.h"
#include "Animation/AnimBlueprintGeneratedClass.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "PhysicsEngine/PhysicsAsset.h"
// The constraint templates get_physics_asset_constraints reads: PhysicsAsset.h
// only forward-declares UPhysicsConstraintTemplate.
#include "PhysicsEngine/PhysicsConstraintTemplate.h"
#include "PhysicsEngine/ConstraintInstance.h"
// UPhysicalMaterial, which set_physics_asset_body_material assigns to each body.
#include "PhysicalMaterials/PhysicalMaterial.h"
// FScopedTransaction around set_physics_asset_body_shapes, so the edit is one undo step.
#include "ScopedTransaction.h"
// The condensed writer set_physics_asset_body_shapes compares shape lists with.
#include "Serialization/JsonSerializer.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Engine/SkeletalMeshSocket.h"
// PhysicsEngine/SkeletalBodySetup.h is unavailable as a public include on
// UE 5.4. USkeletalBodySetup is still defined transitively via PhysicsAsset.h.
#if __has_include("PhysicsEngine/SkeletalBodySetup.h")
#include "PhysicsEngine/SkeletalBodySetup.h"
#endif
#include "EditorScriptingUtilities/Public/EditorAssetLibrary.h"
#include "Factories/AnimBlueprintFactory.h"
#include "Factories/AnimMontageFactory.h"
#include "Factories/BlendSpaceFactoryNew.h"
#include "Factories/SkeletonFactory.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/Package.h"
// FArrayProperty / FScriptArrayHelper: the #880 readback of the montage's
// private BranchingPointMarkers cache goes through its UPROPERTY.
#include "UObject/UnrealType.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/AnimDataModel.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Editor.h"

// State machine authoring
#include "AnimGraphNode_StateMachine.h"
#include "AnimStateNode.h"
#include "AnimStateTransitionNode.h"
#include "AnimStateEntryNode.h"
#include "AnimationStateMachineGraph.h"
#include "AnimGraphNode_AssetPlayerBase.h"
#include "AnimGraphNode_SequencePlayer.h"
#include "AnimGraphNode_BlendSpacePlayer.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"

// IK Rig (#93) - use subdirectory path for UE 5.7
#include "Rig/IKRigDefinition.h"
#include "RigEditor/IKRigController.h"

// Control Rig (#11) - ControlRigBlueprint removed in UE 5.7, use reflection
#include "ControlRig.h"
#include "Rigs/RigHierarchy.h"

// Curve identifiers for UE5 animation data controller
#include "Animation/AnimCurveTypes.h"
#include "Animation/Skeleton.h"
#include "ReferenceSkeleton.h"

void FAnimationHandlers::RegisterHandlers(FMCPHandlerRegistry& Registry)
{
	// Reports parameters its handlers never read (#1057 pilot).
	FMCPHandlerRegistry::FCategoryScope CategoryScope(Registry, TEXT("animation"));

	// #1057: a handler registered with a spec declares its parameters here and
	// nowhere else. The TS surface for it is generated from a recording of these
	// (npm run specs:record, then npm run specs:generate), and `path` is resolved
	// to `assetPath` by the registry before the handler runs.
	using EType = EMCPParamType;
	auto AssetPath = [](const TCHAR* Description)
	{
		return MCPParam::Required(TEXT("assetPath"), EType::String, Description).Alias(TEXT("path"));
	};
	auto Cursor = []()
	{
		return MCPParam::Optional(TEXT("cursor"), EType::String, TEXT("Resume a paged read: the nextCursor the previous page returned, unmodified"));
	};
	auto Limit = [](const TCHAR* Description)
	{
		return MCPParam::Optional(TEXT("limit"), EType::Integer, Description);
	};
	Registry.RegisterHandler(TEXT("list_anim_assets"), &ListAnimAssets, {
		MCPParam::Optional(TEXT("directory"), EType::String, TEXT("Folder to scope the read to")),
		MCPParam::Optional(TEXT("recursive"), EType::Boolean, TEXT("Include subfolders (default true)")),
		Cursor(),
		Limit(TEXT("Rows per page (default 200, max 5000)")),
	});
	Registry.RegisterHandler(TEXT("create_skeleton"), &CreateSkeleton, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("Skeleton asset name")),
		MCPParam::Required(TEXT("skeletalMeshPath"), EType::String, TEXT("SkeletalMesh to build the skeleton from; the factory assigns the new skeleton to it")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game)")),
		MCPSharedParam::OnConflict(),
	});
	auto SessionTag = []()
	{
		return MCPParam::Optional(TEXT("sessionTag"), EType::String, TEXT("The open skeleton edit session to address; wins over skeletalMeshPath"));
	};
	auto SessionMesh = []()
	{
		return MCPParam::Optional(TEXT("skeletalMeshPath"), EType::String, TEXT("The skeletal mesh whose one open session to address, when sessionTag is omitted"));
	};
	Registry.RegisterHandler(TEXT("begin_skeleton_edit"), &BeginSkeletonEdit, {
		MCPParam::Required(TEXT("skeletalMeshPath"), EType::String, TEXT("SkeletalMesh whose reference skeleton to edit")),
		MCPParam::Optional(TEXT("sessionTag"), EType::String, TEXT("Stable key every later call addresses (default Skel_<MeshName>)")),
	});
	Registry.RegisterHandler(TEXT("edit_skeleton_bones"), &EditSkeletonBones, {
		SessionTag(),
		SessionMesh(),
		MCPParam::Required(TEXT("edits"), EType::Array, TEXT("Hierarchy edits, each one of {op:'add',bone,parent,transform?} | {op:'remove',bone,removeChildren?} | {op:'rename',bone,newName} | {op:'reparent',bone,parent} | {op:'set_transform',bone,transform,moveChildren?} | {op:'normalize_scale',bone}, which sets scale 1 on the bone and every descendant while keeping each one's component-space location and rotation")).Items(EType::Object),
		MCPParam::Optional(TEXT("force"), EType::Boolean, TEXT("Remove a bone despite dependents, which are listed in the refusal")),
	});
	Registry.RegisterHandler(TEXT("commit_skeleton_edit"), &CommitSkeletonEdit, {
		SessionTag(),
		SessionMesh(),
	});
	Registry.RegisterHandler(TEXT("cancel_skeleton_edit"), &CancelSkeletonEdit, {
		SessionTag(),
		SessionMesh(),
	});
	// `bones` elements are untyped because the PoseSearch pose channel shares the
	// key with entries that are strings or objects, and one key has one type.
	Registry.RegisterHandler(TEXT("set_bone_retargeting"), &SetBoneRetargeting, {
		MCPParam::Required(TEXT("skeletonPath"), EType::String, TEXT("USkeleton whose bone tree to edit")),
		MCPParam::Optional(TEXT("mode"), EType::String, TEXT("Animation | Skeleton | AnimationScaled | AnimationRelative | OrientAndScale")),
		MCPParam::Optional(TEXT("bones"), EType::Array, TEXT("Bone names to set (default every bone)")),
		MCPParam::Optional(TEXT("bone"), EType::String, TEXT("A single bone, when bones is omitted")),
		MCPParam::Optional(TEXT("includeChildren"), EType::Boolean, TEXT("Apply recursively down the bone tree (default false)")),
		MCPParam::Optional(TEXT("restore"), EType::Array, TEXT("Per-bone modes to put back, which is how this action's rollback replays; wins over mode")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("bone"), EType::String, TEXT("Bone to restore")),
			MCPParam::RequiredField(TEXT("mode"), EType::String, TEXT("Mode to restore it to")),
		}),
	}, MCPSpec::AtLeastOne({ { TEXT("mode") }, { TEXT("restore") } }));
	Registry.RegisterHandler(TEXT("author_blend_profile"), &AuthorBlendProfile, {
		MCPParam::Required(TEXT("skeletonPath"), EType::String, TEXT("USkeleton that owns the blend profile")),
		MCPParam::Required(TEXT("profileName"), EType::String, TEXT("Blend profile to create or edit")),
		MCPParam::Optional(TEXT("operation"), EType::String, TEXT("upsert (default) | remove | rename")),
		MCPParam::Optional(TEXT("newProfileName"), EType::String, TEXT("New name when operation=rename")),
		MCPParam::Optional(TEXT("mode"), EType::String, TEXT("TimeFactor | WeightFactor | BlendMask")),
		MCPParam::Optional(TEXT("entries"), EType::Array, TEXT("Per-bone scales as [{bone, scale, recursive?}]")).Items(EType::Object),
		MCPParam::Optional(TEXT("removeEntries"), EType::Array, TEXT("Bone names to drop from the profile")).Items(EType::String),
	});
	// `remove` is a list of curve names on edit_curve_metadata and a flag on
	// register_compatible_skeleton; one key has one type, so both declare the union.
	auto RemoveListOrFlag = [](const TCHAR* Description)
	{
		return MCPParam::Optional(TEXT("remove"), EType::Array, Description).Items(EType::String).Or(EType::Boolean);
	};
	Registry.RegisterHandler(TEXT("edit_curve_metadata"), &EditCurveMetadata, {
		MCPParam::Required(TEXT("skeletonPath"), EType::String, TEXT("USkeleton whose curve metadata to edit")),
		MCPParam::Optional(TEXT("add"), EType::Array, TEXT("Curve names to add")).Items(EType::String),
		RemoveListOrFlag(TEXT("Curve names to remove")),
		MCPParam::Optional(TEXT("rename"), EType::Array, TEXT("Curve renames")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("from"), EType::String, TEXT("Current curve name")),
			MCPParam::RequiredField(TEXT("to"), EType::String, TEXT("New curve name")),
		}),
		MCPParam::Optional(TEXT("flags"), EType::Array, TEXT("Flag writes; each sets material, morphTarget or both")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("curve"), EType::String, TEXT("Curve to flag")),
			MCPParam::OptionalField(TEXT("material"), EType::Boolean, TEXT("Drive a material parameter")),
			MCPParam::OptionalField(TEXT("morphTarget"), EType::Boolean, TEXT("Drive a morph target")),
		}),
	}, MCPSpec::AtLeastOne({ { TEXT("add") }, { TEXT("remove") }, { TEXT("rename") }, { TEXT("flags") } }));
	Registry.RegisterHandler(TEXT("register_compatible_skeleton"), &RegisterCompatibleSkeleton, {
		MCPParam::Required(TEXT("skeletonPath"), EType::String, TEXT("USkeleton that gains or loses the compatible entries")),
		MCPParam::Optional(TEXT("compatibleSkeletonPath"), EType::String, TEXT("Skeleton to mark compatible")),
		MCPParam::Optional(TEXT("compatibleSkeletonPaths"), EType::Array, TEXT("Several skeletons at once; wins over compatibleSkeletonPath")).Items(EType::String),
		RemoveListOrFlag(TEXT("true to unregister instead of register (default false)")),
	}, MCPSpec::AtLeastOne({ { TEXT("compatibleSkeletonPath") }, { TEXT("compatibleSkeletonPaths") } }));
	Registry.RegisterHandler(TEXT("list_skeletal_meshes"), &ListSkeletalMeshes, {
		MCPParam::Optional(TEXT("directory"), EType::String, TEXT("Folder to scope the read to")),
		MCPParam::Optional(TEXT("recursive"), EType::Boolean, TEXT("Include subfolders (default true)")),
		Cursor(),
		Limit(TEXT("Rows per page (default 200, max 5000)")),
	});
	Registry.RegisterHandler(TEXT("get_skeleton_info"), &GetSkeletonInfo, {
		AssetPath(TEXT("SkeletalMesh, or a Skeleton, asset path")),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("compare_rigs"), &CompareRigs, 300.0f, {
		MCPParam::Required(TEXT("a"), EType::String, TEXT("First rig: a SkeletalMesh or Skeleton asset path, or a .glb, .gltf or .fbx file, read without leaving assets behind; usually the project skeleton")),
		MCPParam::Required(TEXT("b"), EType::String, TEXT("Second rig, in the same forms; it is turned, scaled and placed onto a before bones are compared")),
		MCPParam::Optional(TEXT("angleToleranceDegrees"), EType::Number, TEXT("Largest bone frame difference that still counts as the same frame, 0 to 180 (default 5)")),
		MCPParam::Optional(TEXT("distanceToleranceCm"), EType::Number, TEXT("Largest joint distance after matching height and facing that still counts as the same proportions (default 2)")),
	});
	Registry.RegisterHandler(TEXT("list_animation_sockets"), &ListSockets, {
		AssetPath(TEXT("SkeletalMesh asset path")),
	});
	Registry.RegisterHandler(TEXT("get_physics_asset_info"), &GetPhysicsAssetInfo, {
		AssetPath(TEXT("SkeletalMesh asset path")),
	});
	Registry.RegisterHandler(TEXT("get_physics_asset_constraints"), &GetPhysicsAssetConstraints, {
		AssetPath(TEXT("PhysicsAsset asset path, or a SkeletalMesh whose assigned PhysicsAsset to read")),
		MCPParam::Optional(TEXT("boneName"), EType::String, TEXT("Only constraints that touch this bone, as child (bone1) or parent (bone2)")),
		Limit(TEXT("Cap on the constraints returned (default all); total still counts every match")),
	});
	Registry.RegisterHandler(TEXT("set_physics_asset_constraint_limits"), &SetPhysicsAssetConstraintLimits, {
		AssetPath(TEXT("PhysicsAsset asset path, or a SkeletalMesh whose assigned PhysicsAsset to edit")),
		MCPParam::Optional(TEXT("constraintNames"), EType::Array, TEXT("Constraints the shared values apply to, by constraint (joint) name; omit for every constraint")).Items(EType::String),
		MCPParam::Optional(TEXT("swing1Motion"), EType::String, TEXT("Free | Limited | Locked")),
		MCPParam::Optional(TEXT("swing2Motion"), EType::String, TEXT("Free | Limited | Locked")),
		MCPParam::Optional(TEXT("twistMotion"), EType::String, TEXT("Free | Limited | Locked")),
		MCPParam::Optional(TEXT("swing1LimitDegrees"), EType::Number, TEXT("Swing1 range, 0 to 180; written only where swing1 is Limited")),
		MCPParam::Optional(TEXT("swing2LimitDegrees"), EType::Number, TEXT("Swing2 range, 0 to 180; written only where swing2 is Limited")),
		MCPParam::Optional(TEXT("twistLimitDegrees"), EType::Number, TEXT("Twist range, 0 to 180; written only where twist is Limited")),
		MCPParam::Optional(TEXT("swingSoft"), EType::Boolean, TEXT("Soft (true) or hard (false) cone limit")),
		MCPParam::Optional(TEXT("twistSoft"), EType::Boolean, TEXT("Soft (true) or hard (false) twist limit")),
		MCPParam::Optional(TEXT("constraints"), EType::Array, TEXT("Per-constraint values, applied after the shared ones; this is how the rollback replays")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("constraintName"), EType::String, TEXT("Constraint (joint) name")),
			MCPParam::OptionalField(TEXT("swing1Motion"), EType::String, TEXT("Free | Limited | Locked")),
			MCPParam::OptionalField(TEXT("swing2Motion"), EType::String, TEXT("Free | Limited | Locked")),
			MCPParam::OptionalField(TEXT("twistMotion"), EType::String, TEXT("Free | Limited | Locked")),
			MCPParam::OptionalField(TEXT("swing1LimitDegrees"), EType::Number, TEXT("Swing1 range, 0 to 180")),
			MCPParam::OptionalField(TEXT("swing2LimitDegrees"), EType::Number, TEXT("Swing2 range, 0 to 180")),
			MCPParam::OptionalField(TEXT("twistLimitDegrees"), EType::Number, TEXT("Twist range, 0 to 180")),
			MCPParam::OptionalField(TEXT("swingSoft"), EType::Boolean, TEXT("Soft or hard cone limit")),
			MCPParam::OptionalField(TEXT("twistSoft"), EType::Boolean, TEXT("Soft or hard twist limit")),
		}),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the asset after the edit (default true)")).Default(true),
	});
	Registry.RegisterHandler(TEXT("set_physics_asset_body_material"), &SetPhysicsAssetBodyMaterial, {
		AssetPath(TEXT("PhysicsAsset asset path, or a SkeletalMesh whose assigned PhysicsAsset to edit")),
		MCPParam::Optional(TEXT("physicalMaterialPath"), EType::String, TEXT("PhysicalMaterial to assign; an empty string clears the override")),
		MCPParam::Optional(TEXT("boneNames"), EType::Array, TEXT("Bodies physicalMaterialPath applies to, by bone name; omit for every body")).Items(EType::String),
		MCPParam::Optional(TEXT("bodies"), EType::Array, TEXT("Per-body materials, applied after physicalMaterialPath; this is how the rollback replays")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("boneName"), EType::String, TEXT("Bone whose body to edit")),
			MCPParam::RequiredField(TEXT("physicalMaterialPath"), EType::String, TEXT("PhysicalMaterial to assign; an empty string clears the override")),
		}),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the asset after the edit (default true)")).Default(true),
	}, MCPSpec::AtLeastOne({ { TEXT("physicalMaterialPath") }, { TEXT("bodies") } }));
	Registry.RegisterHandler(TEXT("get_physics_asset_bodies"), &GetPhysicsAssetBodies, {
		AssetPath(TEXT("PhysicsAsset asset path, or a SkeletalMesh whose assigned PhysicsAsset to read")),
		MCPParam::Optional(TEXT("boneNames"), EType::Array, TEXT("Only these bodies, by bone name (default every body); an unknown bone is refused")).Items(EType::String),
		MCPParam::Optional(TEXT("skeletalMeshPath"), EType::String, TEXT("Mesh whose reference pose places the shapes in component space (default the SkeletalMesh passed, else the asset's preview mesh)")),
	});
	Registry.RegisterHandler(TEXT("set_physics_asset_body_shapes"), &SetPhysicsAssetBodyShapes, {
		AssetPath(TEXT("PhysicsAsset asset path, or a SkeletalMesh whose assigned PhysicsAsset to edit")),
		MCPParam::Required(TEXT("bodyShapes"), EType::Array, TEXT("Bodies to edit, at most 256, one entry per bone; this is how the rollback replays")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("boneName"), EType::String, TEXT("Bone whose body to edit")),
			MCPParam::OptionalField(TEXT("mode"), EType::String, TEXT("replace (default): each shape list given replaces that kind on the body and kinds not given are kept; append: the shapes are added after the existing ones")).Enum({ TEXT("replace"), TEXT("append") }),
			MCPParam::OptionalField(TEXT("sphyls"), EType::Array, TEXT("Capsules, at most 64, in bone space; length is the cylinder between the two hemispheres")).Items(EType::Object).WithFields({
				MCPParam::OptionalField(TEXT("center"), EType::Vec3, TEXT("Centre in bone space, default zero")),
				MCPParam::OptionalField(TEXT("rotation"), EType::Rotator, TEXT("Rotation in bone space, default zero (the capsule axis is Z)")),
				MCPParam::RequiredField(TEXT("radius"), EType::Number, TEXT("Radius, greater than 0")).Min(0),
				MCPParam::RequiredField(TEXT("length"), EType::Number, TEXT("Cylinder length, 0 or more")).Min(0),
				MCPParam::OptionalField(TEXT("name"), EType::String, TEXT("Shape name, default none")),
				MCPParam::OptionalField(TEXT("collisionEnabled"), EType::String, TEXT("Per-shape collision, default QueryAndPhysics")).Enum({ TEXT("NoCollision"), TEXT("QueryOnly"), TEXT("PhysicsOnly"), TEXT("QueryAndPhysics"), TEXT("ProbeOnly"), TEXT("QueryAndProbe") }),
				MCPParam::OptionalField(TEXT("contributeToMass"), EType::Boolean, TEXT("Whether the shape counts toward the body's mass, default true")),
				MCPParam::OptionalField(TEXT("restOffset"), EType::Number, TEXT("Contact rest offset, default 0")),
			}),
			MCPParam::OptionalField(TEXT("spheres"), EType::Array, TEXT("Spheres, at most 64, in bone space")).Items(EType::Object).WithFields({
				MCPParam::OptionalField(TEXT("center"), EType::Vec3, TEXT("Centre in bone space, default zero")),
				MCPParam::RequiredField(TEXT("radius"), EType::Number, TEXT("Radius, greater than 0")).Min(0),
				MCPParam::OptionalField(TEXT("name"), EType::String, TEXT("Shape name, default none")),
				MCPParam::OptionalField(TEXT("collisionEnabled"), EType::String, TEXT("Per-shape collision, default QueryAndPhysics")).Enum({ TEXT("NoCollision"), TEXT("QueryOnly"), TEXT("PhysicsOnly"), TEXT("QueryAndPhysics"), TEXT("ProbeOnly"), TEXT("QueryAndProbe") }),
				MCPParam::OptionalField(TEXT("contributeToMass"), EType::Boolean, TEXT("Whether the shape counts toward the body's mass, default true")),
				MCPParam::OptionalField(TEXT("restOffset"), EType::Number, TEXT("Contact rest offset, default 0")),
			}),
			MCPParam::OptionalField(TEXT("boxes"), EType::Array, TEXT("Boxes, at most 64, in bone space; x, y and z are full extents")).Items(EType::Object).WithFields({
				MCPParam::OptionalField(TEXT("center"), EType::Vec3, TEXT("Centre in bone space, default zero")),
				MCPParam::OptionalField(TEXT("rotation"), EType::Rotator, TEXT("Rotation in bone space, default zero")),
				MCPParam::RequiredField(TEXT("x"), EType::Number, TEXT("Full extent along X, greater than 0")).Min(0),
				MCPParam::RequiredField(TEXT("y"), EType::Number, TEXT("Full extent along Y, greater than 0")).Min(0),
				MCPParam::RequiredField(TEXT("z"), EType::Number, TEXT("Full extent along Z, greater than 0")).Min(0),
				MCPParam::OptionalField(TEXT("name"), EType::String, TEXT("Shape name, default none")),
				MCPParam::OptionalField(TEXT("collisionEnabled"), EType::String, TEXT("Per-shape collision, default QueryAndPhysics")).Enum({ TEXT("NoCollision"), TEXT("QueryOnly"), TEXT("PhysicsOnly"), TEXT("QueryAndPhysics"), TEXT("ProbeOnly"), TEXT("QueryAndProbe") }),
				MCPParam::OptionalField(TEXT("contributeToMass"), EType::Boolean, TEXT("Whether the shape counts toward the body's mass, default true")),
				MCPParam::OptionalField(TEXT("restOffset"), EType::Number, TEXT("Contact rest offset, default 0")),
			}),
		}),
		MCPParam::Optional(TEXT("dryRun"), EType::Boolean, TEXT("Validate and report the shapes each body would get without changing anything (default false)")).Default(false),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the asset after the edit (default true)")).Default(true),
	});
	// Physics asset fit against the skin it covers, for cloth collision (#2177).
	const FMCPParamSpec SpecFitMesh = MCPParam::Optional(TEXT("skeletalMeshPath"), EType::String, TEXT("Mesh whose skin to measure against (default the SkeletalMesh passed, else the asset's preview mesh)"));
	const FMCPParamSpec SpecFitLod = MCPParam::Optional(TEXT("lodIndex"), EType::Integer, TEXT("Source LOD of the mesh to read vertices from (default 0)"));
	const TArray<FMCPParamField> ShapeCommonFields = {
		MCPParam::OptionalField(TEXT("name"), EType::String, TEXT("Shape name, default none")),
		MCPParam::OptionalField(TEXT("collisionEnabled"), EType::String, TEXT("Per-shape collision, default QueryAndPhysics")).Enum({ TEXT("NoCollision"), TEXT("QueryOnly"), TEXT("PhysicsOnly"), TEXT("QueryAndPhysics"), TEXT("ProbeOnly"), TEXT("QueryAndProbe") }),
		MCPParam::OptionalField(TEXT("contributeToMass"), EType::Boolean, TEXT("Whether the shape counts toward the body's mass, default true")),
		MCPParam::OptionalField(TEXT("restOffset"), EType::Number, TEXT("Contact rest offset, default 0")),
	};
	auto WithCommon = [&ShapeCommonFields](TArray<FMCPParamField> Fields) { Fields.Append(ShapeCommonFields); return Fields; };
	Registry.RegisterHandler(TEXT("add_physics_asset_body"), &AddPhysicsAssetBody, {
		AssetPath(TEXT("PhysicsAsset asset path, or a SkeletalMesh whose assigned PhysicsAsset to edit")),
		MCPParam::Required(TEXT("boneName"), EType::String, TEXT("Bone to give a body; it must not have one")),
		MCPParam::Optional(TEXT("sphyls"), EType::Array, TEXT("Capsules in bone space; omit every shape list to fit a capsule to the skin")).Items(EType::Object).WithFields(WithCommon({
			MCPParam::OptionalField(TEXT("center"), EType::Vec3, TEXT("Centre in bone space, default zero")),
			MCPParam::OptionalField(TEXT("rotation"), EType::Rotator, TEXT("Rotation in bone space, default zero (the capsule axis is Z)")),
			MCPParam::RequiredField(TEXT("radius"), EType::Number, TEXT("Radius, greater than 0")).Min(0),
			MCPParam::RequiredField(TEXT("length"), EType::Number, TEXT("Cylinder length, 0 or more")).Min(0),
		})),
		MCPParam::Optional(TEXT("spheres"), EType::Array, TEXT("Spheres in bone space")).Items(EType::Object).WithFields(WithCommon({
			MCPParam::OptionalField(TEXT("center"), EType::Vec3, TEXT("Centre in bone space, default zero")),
			MCPParam::RequiredField(TEXT("radius"), EType::Number, TEXT("Radius, greater than 0")).Min(0),
		})),
		MCPParam::Optional(TEXT("boxes"), EType::Array, TEXT("Boxes in bone space; x, y and z are full extents")).Items(EType::Object).WithFields(WithCommon({
			MCPParam::OptionalField(TEXT("center"), EType::Vec3, TEXT("Centre in bone space, default zero")),
			MCPParam::OptionalField(TEXT("rotation"), EType::Rotator, TEXT("Rotation in bone space, default zero")),
			MCPParam::RequiredField(TEXT("x"), EType::Number, TEXT("Full extent along X, greater than 0")).Min(0),
			MCPParam::RequiredField(TEXT("y"), EType::Number, TEXT("Full extent along Y, greater than 0")).Min(0),
			MCPParam::RequiredField(TEXT("z"), EType::Number, TEXT("Full extent along Z, greater than 0")).Min(0),
		})),
		MCPParam::Optional(TEXT("fitMinWeight"), EType::Number, TEXT("When fitting, use vertices weighing at least this much on the bone, above 0 and at most 1 (default 0.25)")),
		MCPParam::Optional(TEXT("parentBoneName"), EType::String, TEXT("Body to constrain the new one to (default the nearest ancestor with a body)")),
		MCPParam::Optional(TEXT("createConstraint"), EType::Boolean, TEXT("Join the new body to its parent body with a limited constraint (default true)")),
		SpecFitMesh, SpecFitLod,
		MCPSharedParam::DryRun().Describe(TEXT("Report the body and constraint that would be added without changing anything")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the asset after the edit (default true)")).Default(true),
	});
	Registry.RegisterHandler(TEXT("remove_physics_asset_body"), &RemovePhysicsAssetBody, {
		AssetPath(TEXT("PhysicsAsset asset path, or a SkeletalMesh whose assigned PhysicsAsset to edit")),
		MCPParam::Required(TEXT("boneName"), EType::String, TEXT("Bone whose body to remove, with the constraints that use it")),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the asset after the edit (default true)")).Default(true),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("check_physics_asset_fit"), &CheckPhysicsAssetFit, 300.0f, {
		AssetPath(TEXT("PhysicsAsset asset path, or a SkeletalMesh whose assigned PhysicsAsset to check")),
		SpecFitMesh, SpecFitLod,
		MCPParam::Optional(TEXT("garmentSection"), EType::Integer, TEXT("Render section of a garment; the bones carrying its weight are checked for bodies")),
		MCPParam::Optional(TEXT("toleranceCm"), EType::Number, TEXT("Gap or overflow beyond which a body is flagged, in cm, above 0 (default 2)")),
		MCPParam::Optional(TEXT("minVertexCount"), EType::Integer, TEXT("Bones dominating fewer vertices than this are not listed as missing a body (default 8)")),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("capture_physics_asset_bodies"), &CapturePhysicsAssetBodies, 300.0f, {
		AssetPath(TEXT("PhysicsAsset asset path, or a SkeletalMesh whose assigned PhysicsAsset to draw")),
		SpecFitMesh,
		MCPParam::Required(TEXT("outputPath"), EType::String, TEXT("PNG to write: absolute, or relative to Saved/; .png is appended when missing")),
		MCPParam::Optional(TEXT("width"), EType::Integer, TEXT("Image width in pixels, 64 to 4096 (default 1024)")),
		MCPParam::Optional(TEXT("height"), EType::Integer, TEXT("Image height in pixels, 64 to 4096 (default 1024)")),
		MCPParam::Optional(TEXT("viewDirection"), EType::Vec3, TEXT("Direction from the mesh toward the camera (default 0,1,0.25, the front of a character facing +Y)")),
	}, MCPSpec::ContractExempt(TEXT("renders an offscreen preview world and writes an image file")));
	Registry.RegisterHandler(TEXT("read_anim_blueprint"), &ReadAnimBlueprint, {
		AssetPath(TEXT("AnimBlueprint asset path")),
	});
	Registry.RegisterHandler(TEXT("read_anim_montage"), &ReadAnimMontage, {
		AssetPath(TEXT("AnimMontage asset path")),
	});
	Registry.RegisterHandler(TEXT("read_anim_sequence"), &ReadAnimSequence, {
		MCPParam::Optional(TEXT("assetPath"), EType::String, TEXT("AnimSequence to read; omit when reading a batch")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("assetPaths"), EType::Array, TEXT("Batch: up to 1000 AnimSequence paths, one row each")).Items(EType::String),
		MCPParam::Optional(TEXT("directory"), EType::String, TEXT("Batch: every AnimSequence in this folder")),
		MCPParam::Optional(TEXT("recursive"), EType::Boolean, TEXT("With directory: include subfolders (default true)")),
		MCPParam::Optional(TEXT("nameFilter"), EType::String, TEXT("With directory: case-insensitive substring, or * ? wildcard, the asset name must match")),
		MCPParam::Optional(TEXT("fields"), EType::Array, TEXT("Result keys to return; assetPath is always kept and an unknown name is refused with the valid list")).Items(EType::String),
		Cursor(),
		Limit(TEXT("Batch rows per page (default 50, max 200)")),
	});
	Registry.RegisterHandler(TEXT("scan_animation_tracks"), &ScanAnimationTracks, {
		MCPParam::Optional(TEXT("directory"), EType::String, TEXT("Content root to scan (default every root)")),
		MCPParam::Optional(TEXT("recursive"), EType::Boolean, TEXT("Include subfolders (default true)")),
		MCPParam::Optional(TEXT("assetPaths"), EType::Array, TEXT("Scan exactly these AnimSequences instead of a directory")).Items(EType::String),
		MCPParam::Optional(TEXT("skeletonPath"), EType::String, TEXT("Only sequences on this skeleton; a path that names no skeleton is refused")),
		MCPParam::Optional(TEXT("targetTrackCount"), EType::Number, TEXT("Flag sequences with more than this many bone tracks")),
		MCPParam::Optional(TEXT("includeTrackNames"), EType::Boolean, TEXT("Include each sequence's bone track names")),
	});
	auto OnConflict = [](const TCHAR* Description)
	{
		return MCPSharedParam::OnConflict().Describe(Description);
	};
	Registry.RegisterHandler(TEXT("create_anim_blueprint"), &CreateAnimBlueprint, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("AnimBlueprint asset name")),
		MCPParam::Required(TEXT("skeletonPath"), EType::String, TEXT("USkeleton the AnimBlueprint targets")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game/Animations)")),
		MCPParam::Optional(TEXT("parentClass"), EType::String, TEXT("Parent AnimInstance class name")),
		OnConflict(TEXT("skip (default) returns an existing asset untouched, error refuses")),
	});
	// #1917: Animation Layer Interfaces.
	Registry.RegisterHandler(TEXT("create_anim_layer_interface"), &CreateAnimLayerInterface, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("Animation Layer Interface asset name")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game/Animations)")),
		OnConflict(TEXT("skip (default) returns an existing asset untouched, error refuses")),
	});
	Registry.RegisterHandler(TEXT("add_anim_layer"), &AddAnimLayer, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("Animation Layer Interface, or an Anim Blueprint that declares its own layers")),
		MCPParam::Required(TEXT("layerName"), EType::String, TEXT("Name of the new layer")),
		MCPParam::Optional(TEXT("inputPoses"), EType::Array, TEXT("Input pose names to add to the layer, in order")).Items(EType::String),
	});
	Registry.RegisterHandler(TEXT("add_layer_input_pose"), &AddLayerInputPose, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("Animation Layer Interface or Anim Blueprint")),
		MCPParam::Required(TEXT("layerName"), EType::String, TEXT("Layer to add the input pose to")),
		MCPParam::Required(TEXT("poseName"), EType::String, TEXT("Name of the input pose")),
	});
	Registry.RegisterHandler(TEXT("create_anim_montage"), &CreateMontage, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("AnimMontage asset name")),
		MCPParam::Required(TEXT("animSequencePath"), EType::String, TEXT("AnimSequence the montage plays")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game/Animations)")),
		OnConflict(TEXT("skip (default) returns an existing asset untouched, error refuses")),
	});
	Registry.RegisterHandler(TEXT("author_montages_batch"), &AuthorMontagesBatch, {
		MCPParam::Required(TEXT("items"), EType::Array, TEXT("Montages to author, each reported on its own")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("name"), EType::String, TEXT("AnimMontage asset name")),
			MCPParam::RequiredField(TEXT("animSequencePath"), EType::String, TEXT("AnimSequence the montage plays")),
			MCPParam::OptionalField(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game/Animations)")),
			MCPParam::OptionalField(TEXT("onConflict"), EType::String, TEXT("skip (default) | error; any other value fails the item")),
			MCPParam::OptionalField(TEXT("slotName"), EType::String, TEXT("Slot name to write onto the track")),
			MCPParam::OptionalField(TEXT("trackIndex"), EType::Integer, TEXT("Slot track index (default 0)")),
			MCPParam::OptionalField(TEXT("rateScale"), EType::Number, TEXT("Playback rate scale")),
			MCPParam::OptionalField(TEXT("blendIn"), EType::Number, TEXT("Blend-in time in seconds")),
			MCPParam::OptionalField(TEXT("blendOut"), EType::Number, TEXT("Blend-out time in seconds")),
			MCPParam::OptionalField(TEXT("sequenceLength"), EType::Number, TEXT("Montage length in seconds")),
			MCPParam::OptionalField(TEXT("sections"), EType::Array, TEXT("Sections as [{sectionName, startTime?, linkedSection?}]")).Items(EType::Object),
			MCPParam::OptionalField(TEXT("notifies"), EType::Array, TEXT("Notifies as [{notifyName, triggerTime, notifyClass?, properties?}]")).Items(EType::Object),
		}),
	});
	Registry.RegisterHandler(TEXT("create_blendspace"), &CreateBlendspace, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("BlendSpace asset name")),
		MCPParam::Required(TEXT("skeletonPath"), EType::String, TEXT("USkeleton the blendspace targets")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game/Animations)")),
		MCPParam::Optional(TEXT("axisHorizontal"), EType::String, TEXT("Horizontal axis name (default Speed)")),
		MCPParam::Optional(TEXT("axisVertical"), EType::String, TEXT("Vertical axis name (default Direction)")),
		MCPParam::Optional(TEXT("horizontalMin"), EType::Number, TEXT("Horizontal axis minimum (default 0)")),
		MCPParam::Optional(TEXT("horizontalMax"), EType::Number, TEXT("Horizontal axis maximum (default 500)")),
		MCPParam::Optional(TEXT("verticalMin"), EType::Number, TEXT("Vertical axis minimum (default -180)")),
		MCPParam::Optional(TEXT("verticalMax"), EType::Number, TEXT("Vertical axis maximum (default 180)")),
		OnConflict(TEXT("skip (default) returns an existing asset untouched, error refuses")),
	});
	Registry.RegisterHandler(TEXT("create_blendspace_1d"), &CreateBlendspace1D, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("BlendSpace1D asset name")),
		MCPParam::Required(TEXT("skeletonPath"), EType::String, TEXT("USkeleton the blendspace targets")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game/Animations)")),
		MCPParam::Optional(TEXT("axisName"), EType::String, TEXT("Axis display name (default Speed)")),
		MCPParam::Optional(TEXT("axisMin"), EType::Number, TEXT("Axis minimum (default 0)")),
		MCPParam::Optional(TEXT("axisMax"), EType::Number, TEXT("Axis maximum (default 500)")),
		MCPParam::Optional(TEXT("gridNum"), EType::Number, TEXT("Grid divisions (default 4)")),
		OnConflict(TEXT("skip (default) returns an existing asset untouched, error refuses")),
	});
	auto BlendSamplePosition = [](const TCHAR* Description)
	{
		return MCPParam::Optional(TEXT("position"), EType::Object, Description).WithFields({
			MCPParam::OptionalField(TEXT("x"), EType::Number, TEXT("Horizontal axis value")),
			MCPParam::OptionalField(TEXT("y"), EType::Number, TEXT("Vertical axis value")),
		});
	};
	Registry.RegisterHandler(TEXT("add_blend_sample"), &AddBlendSample, {
		AssetPath(TEXT("BlendSpace or BlendSpace1D asset path")),
		MCPParam::Required(TEXT("animation"), EType::String, TEXT("AnimSequence to add as a sample")),
		BlendSamplePosition(TEXT("Sample position on the blendspace axes; wins over flat x and y")),
		MCPParam::Optional(TEXT("x"), EType::Number, TEXT("Horizontal axis value when position is omitted (default 0)")),
		MCPParam::Optional(TEXT("y"), EType::Number, TEXT("Vertical axis value when position is omitted (default 0)")),
	});
	Registry.RegisterHandler(TEXT("set_blend_sample"), &SetBlendSample, {
		AssetPath(TEXT("BlendSpace or BlendSpace1D asset path")),
		MCPParam::Required(TEXT("sampleIndex"), EType::Integer, TEXT("Sample to edit, as read_blendspace lists it")),
		BlendSamplePosition(TEXT("New sample position; wins over flat x and y, and an omitted axis keeps its value")),
		MCPParam::Optional(TEXT("x"), EType::Number, TEXT("New horizontal axis value when position is omitted")),
		MCPParam::Optional(TEXT("y"), EType::Number, TEXT("New vertical axis value when position is omitted")),
		MCPParam::Optional(TEXT("animation"), EType::String, TEXT("AnimSequence to swap into the sample")),
		MCPParam::Optional(TEXT("rateScale"), EType::Number, TEXT("Per-sample playback rate, 0.01 to 64 (FBlendSample::RateScale)")),
	}, MCPSpec::AtLeastOne({ { TEXT("position") }, { TEXT("x") }, { TEXT("y") }, { TEXT("animation") }, { TEXT("rateScale") } }));
	Registry.RegisterHandler(TEXT("read_blendspace"), &ReadBlendspace, {
		AssetPath(TEXT("BlendSpace or BlendSpace1D asset path")),
	});
	// #459: configure axis params + bulk-add samples in one call. The per-axis
	// list is `blendspaceAxes`, because bake_root_motion_from_bone's `axes` is a
	// string list and one key has one type.
	const TArray<FMCPParamField> BlendAxisFields = {
		MCPParam::OptionalField(TEXT("name"), EType::String, TEXT("Axis display name")),
		MCPParam::OptionalField(TEXT("min"), EType::Number, TEXT("Axis minimum")),
		MCPParam::OptionalField(TEXT("max"), EType::Number, TEXT("Axis maximum")),
		MCPParam::OptionalField(TEXT("gridNum"), EType::Integer, TEXT("Grid divisions")),
	};
	const TArray<FMCPParamSpec> PopulateBlendspaceSpec = {
		AssetPath(TEXT("BlendSpace or BlendSpace1D asset path")),
		MCPParam::Optional(TEXT("axis"), EType::Object, TEXT("Axis params for axisIndex (default axis 0)")).WithFields(BlendAxisFields),
		MCPParam::Optional(TEXT("axisIndex"), EType::Integer, TEXT("Axis the axis object applies to (default 0)")),
		MCPParam::Optional(TEXT("blendspaceAxes"), EType::Array, TEXT("Per-axis params, in axis order")).Items(EType::Object).WithFields(BlendAxisFields),
		MCPParam::Optional(TEXT("axisHorizontal"), EType::String, TEXT("Horizontal axis name")),
		MCPParam::Optional(TEXT("horizontalMin"), EType::Number, TEXT("Horizontal axis minimum")),
		MCPParam::Optional(TEXT("horizontalMax"), EType::Number, TEXT("Horizontal axis maximum")),
		MCPParam::Optional(TEXT("gridNumHorizontal"), EType::Integer, TEXT("Horizontal axis grid divisions")),
		MCPParam::Optional(TEXT("axisVertical"), EType::String, TEXT("Vertical axis name; ignored on a BlendSpace1D")),
		MCPParam::Optional(TEXT("verticalMin"), EType::Number, TEXT("Vertical axis minimum; ignored on a BlendSpace1D")),
		MCPParam::Optional(TEXT("verticalMax"), EType::Number, TEXT("Vertical axis maximum; ignored on a BlendSpace1D")),
		MCPParam::Optional(TEXT("gridNumVertical"), EType::Integer, TEXT("Vertical axis grid divisions; ignored on a BlendSpace1D")),
		MCPParam::Optional(TEXT("samples"), EType::Array, TEXT("Samples to add as [{animationPath, x, y?}]; an unloadable animation is reported under failed")).Items(EType::Object),
		MCPParam::Optional(TEXT("clearExisting"), EType::Boolean, TEXT("Clear the existing samples first (default true)")),
	};
	Registry.RegisterHandler(TEXT("populate_blendspace"), &PopulateBlendspace, PopulateBlendspaceSpec);
	Registry.RegisterHandler(TEXT("add_anim_notify"), &AddAnimNotify, {
		AssetPath(TEXT("AnimSequence or AnimMontage asset path")),
		MCPParam::Required(TEXT("notifyName"), EType::String, TEXT("Notify name")),
		MCPParam::Required(TEXT("triggerTime"), EType::Number, TEXT("Trigger time in seconds, clamped to the asset length")),
		MCPParam::Optional(TEXT("notifyClass"), EType::String, TEXT("UAnimNotify class to spawn: a class name, a name without the AnimNotify_ prefix, or a path")),
		MCPParam::Optional(TEXT("notifyProperties"), EType::Object, TEXT("EditAnywhere fields to set on the spawned notify object; requires a notifyClass that resolves")),
		MCPParam::Optional(TEXT("branchingPoint"), EType::Boolean, TEXT("Force the montage notify's tick type. The PlayMontageNotify classes default to true on a montage, everything else to the engine's queued tick (#880)")),
	});
	Registry.RegisterHandler(TEXT("remove_anim_notify"), &RemoveAnimNotify, {
		AssetPath(TEXT("AnimSequence or AnimMontage asset path")),
		MCPParam::Optional(TEXT("notifyName"), EType::String, TEXT("Notify name to match")),
		MCPParam::Optional(TEXT("notifyClass"), EType::String, TEXT("Notify class to match. Pass at least one of notifyName and notifyClass; both filters apply together")),
	});
	Registry.RegisterHandler(TEXT("create_sequence"), &CreateSequence, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("AnimSequence asset name")),
		MCPParam::Required(TEXT("skeletonPath"), EType::String, TEXT("USkeleton, or a SkeletalMesh whose skeleton to use")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game/Animations)")),
		MCPParam::Optional(TEXT("numFrames"), EType::Number, TEXT("Frame count (default 30)")),
		MCPParam::Optional(TEXT("frameRate"), EType::Number, TEXT("Frames per second (default 30)")),
		OnConflict(TEXT("skip (default) returns an existing asset untouched, error refuses")),
	});
	Registry.RegisterHandler(TEXT("set_bone_keyframes"), &SetBoneKeyframes, {
		AssetPath(TEXT("AnimSequence asset path")),
		MCPParam::Required(TEXT("boneName"), EType::String, TEXT("Bone whose track to replace; a missing track is created")),
		MCPParam::Required(TEXT("keyframes"), EType::Array, TEXT("One key per frame, in order; an omitted channel keeps the reference pose")).Items(EType::Object).WithFields({
			MCPParam::OptionalField(TEXT("location"), EType::Vec3, TEXT("Bone-local translation")),
			MCPParam::OptionalField(TEXT("rotation"), EType::Object, TEXT("Bone-local rotation as a quaternion {x, y, z, w}")),
			MCPParam::OptionalField(TEXT("scale"), EType::Vec3, TEXT("Bone-local scale")),
		}),
	});
	Registry.RegisterHandler(TEXT("bake_keyframes_batch"), &BakeKeyframesBatch, {
		AssetPath(TEXT("AnimSequence asset path")),
		MCPParam::Required(TEXT("tracks"), EType::Array, TEXT("Per-bone key arrays; a missing track is created")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("bone"), EType::String, TEXT("Bone whose track to replace")),
			MCPParam::RequiredField(TEXT("keyframes"), EType::Array, TEXT("One key per frame as {location?, rotation? {x, y, z, w}, scale?}")).Items(EType::Object),
		}),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save the asset after baking (default true)")).Default(true),
	});
	Registry.RegisterHandler(TEXT("reverse_sequence"), &ReverseSequence, {
		MCPParam::Required(TEXT("sourcePath"), EType::String, TEXT("AnimSequence to reverse")),
		MCPParam::Optional(TEXT("destinationPath"), EType::String, TEXT("Asset path for the reversed copy; alternative to name and packagePath")),
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("Name of the reversed copy (default <Source>_Reversed)")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Folder of the reversed copy (default the source's folder)")),
		MCPParam::Optional(TEXT("inPlace"), EType::Boolean, TEXT("Reverse the source itself instead of writing a copy (default false)")),
		MCPParam::Optional(TEXT("cycleOffsetFrames"), EType::Integer, TEXT("Rotate the reversed loop to start this many frames in")),
		MCPParam::Optional(TEXT("cycleOffsetSeconds"), EType::Number, TEXT("Rotate the reversed loop to start this many seconds in, rounded to whole frames")),
		OnConflict(TEXT("skip (default) returns an existing destination untouched, error refuses; it never overwrites")),
	});
	Registry.RegisterHandler(TEXT("get_bone_transforms"), &GetBoneTransforms, {
		MCPParam::Required(TEXT("skeletonPath"), EType::String, TEXT("USkeleton, or a SkeletalMesh whose own bind pose to read")).Alias(TEXT("assetPath")).Alias(TEXT("path")),
		MCPParam::Optional(TEXT("boneNames"), EType::Array, TEXT("Bones to return (default every bone)")).Items(EType::String),
		MCPParam::Optional(TEXT("space"), EType::String, TEXT("local (default) | component, which composes the parent chain")),
	});
	// #656: curve vs morph-target comparison.
	Registry.RegisterHandler(TEXT("compare_curves_to_morph_targets"), &CompareCurvesToMorphTargets, {
		MCPParam::Required(TEXT("animPath"), EType::String, TEXT("AnimSequence or PoseAsset whose curve names to compare")).Alias(TEXT("assetPath")),
		MCPParam::Required(TEXT("skeletalMeshPath"), EType::String, TEXT("SkeletalMesh whose morph targets to compare against")).Alias(TEXT("meshPath")),
	});
	Registry.RegisterHandler(TEXT("set_montage_sequence"), &SetMontageSequence, {
		AssetPath(TEXT("AnimMontage asset path")),
		MCPParam::Required(TEXT("animSequencePath"), EType::String, TEXT("AnimSequence to put in the slot")),
		MCPParam::Optional(TEXT("slotIndex"), EType::Number, TEXT("Slot track index (default 0)")),
		MCPParam::Optional(TEXT("segmentIndex"), EType::Number, TEXT("Replace only this segment; without it every segment in the slot is replaced (#626)")),
	});
	Registry.RegisterHandler(TEXT("set_montage_properties"), &SetMontageProperties, {
		AssetPath(TEXT("AnimMontage asset path")),
		MCPParam::Optional(TEXT("sequenceLength"), EType::Number, TEXT("Montage length in seconds")),
		MCPParam::Optional(TEXT("rateScale"), EType::Number, TEXT("Playback rate scale")),
		MCPParam::Optional(TEXT("blendIn"), EType::Number, TEXT("Blend-in time in seconds")),
		MCPParam::Optional(TEXT("blendOut"), EType::Number, TEXT("Blend-out time in seconds")),
	});

	// State machine authoring
	auto StateMachineName = []()
	{
		return MCPParam::Required(TEXT("stateMachineName"), EType::String, TEXT("State machine to edit"));
	};
	Registry.RegisterHandler(TEXT("create_state_machine"), &CreateStateMachine, {
		AssetPath(TEXT("AnimBlueprint asset path")),
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("State machine name (default NewStateMachine)")),
		MCPParam::Optional(TEXT("graphName"), EType::String, TEXT("Graph to add it to (default AnimGraph)")),
	});
	Registry.RegisterHandler(TEXT("add_state"), &AddState, {
		AssetPath(TEXT("AnimBlueprint asset path")),
		StateMachineName(),
		MCPParam::Required(TEXT("stateName"), EType::String, TEXT("State to add")),
		OnConflict(TEXT("skip (default) returns an existing state untouched, error refuses")),
	});
	Registry.RegisterHandler(TEXT("add_transition"), &AddTransition, {
		AssetPath(TEXT("AnimBlueprint asset path")),
		StateMachineName(),
		MCPParam::Required(TEXT("fromState"), EType::String, TEXT("State the transition leaves")),
		MCPParam::Required(TEXT("toState"), EType::String, TEXT("State the transition enters")),
		MCPParam::Optional(TEXT("blendDuration"), EType::Number, TEXT("Crossfade in seconds (engine default 0.2)")),
		MCPParam::Optional(TEXT("blendLogic"), EType::String, TEXT("Standard | Inertialization")),
	});
	Registry.RegisterHandler(TEXT("set_state_animation"), &SetStateAnimation, {
		AssetPath(TEXT("AnimBlueprint asset path")),
		StateMachineName(),
		MCPParam::Required(TEXT("stateName"), EType::String, TEXT("State whose animation to set")),
		MCPParam::Required(TEXT("animAssetPath"), EType::String, TEXT("AnimSequence or BlendSpace the state plays")),
	});
	Registry.RegisterHandler(TEXT("set_transition_blend"), &SetTransitionBlend, {
		AssetPath(TEXT("AnimBlueprint asset path")),
		StateMachineName(),
		MCPParam::Required(TEXT("fromState"), EType::String, TEXT("State the transition leaves")),
		MCPParam::Required(TEXT("toState"), EType::String, TEXT("State the transition enters")),
		MCPParam::Optional(TEXT("blendDuration"), EType::Number, TEXT("Crossfade in seconds")),
		MCPParam::Optional(TEXT("blendLogic"), EType::String, TEXT("Standard | Inertialization")),
	});
	Registry.RegisterHandler(TEXT("set_transition_condition"), &SetTransitionCondition, {
		AssetPath(TEXT("AnimBlueprint asset path")),
		StateMachineName(),
		MCPParam::Required(TEXT("variableName"), EType::String, TEXT("Existing bool variable the condition reads")),
		MCPParam::Optional(TEXT("transitionGuid"), EType::String, TEXT("Transition to condition, from add_transition or read_state_machine; wins over fromState and toState")),
		MCPParam::Optional(TEXT("fromState"), EType::String, TEXT("With toState, the transition to condition when transitionGuid is omitted")),
		MCPParam::Optional(TEXT("toState"), EType::String, TEXT("With fromState, the transition to condition when transitionGuid is omitted")),
		MCPParam::Optional(TEXT("negate"), EType::Boolean, TEXT("Enter when the variable is false (default false)")),
	});
	Registry.RegisterHandler(TEXT("read_state_machine"), &ReadStateMachine, {
		AssetPath(TEXT("AnimBlueprint asset path")),
		MCPParam::Required(TEXT("stateMachineName"), EType::String, TEXT("State machine to read")),
	});

	// AnimGraph inspection (#23 / #91)
	Registry.RegisterHandler(TEXT("read_anim_graph"), &ReadAnimGraph, {
		AssetPath(TEXT("AnimBlueprint asset path")),
		MCPParam::Optional(TEXT("graphName"), EType::String, TEXT("Graph to read (default AnimGraph)")),
	});
	// #657: deep anim-node struct inspection (PoseDriver, RBF, etc.).
	Registry.RegisterHandler(TEXT("inspect_anim_nodes"), &InspectAnimNodes, {
		AssetPath(TEXT("AnimBlueprint asset path")),
		MCPParam::Optional(TEXT("graphName"), EType::String, TEXT("Graph to inspect (default AnimGraph)")),
		MCPParam::Optional(TEXT("nodeClass"), EType::String, TEXT("Node class substring filter, e.g. PoseDriver")),
	});

	// Float curve authoring (#79 / #24)
	Registry.RegisterHandler(TEXT("add_curve"), &AddCurve, {
		AssetPath(TEXT("AnimSequence asset path")),
		MCPParam::Required(TEXT("curveName"), EType::String, TEXT("Float curve to add")),
	});
	Registry.RegisterHandler(TEXT("set_anim_curve_keys"), &SetAnimCurveKeys, {
		AssetPath(TEXT("AnimSequence asset path")),
		MCPParam::Required(TEXT("curveName"), EType::String, TEXT("Float curve to write; a missing curve is added")),
		MCPParam::Required(TEXT("keys"), EType::Array, TEXT("Keys that replace the curve's own")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("time"), EType::Number, TEXT("Key time in seconds")),
			MCPParam::RequiredField(TEXT("value"), EType::Number, TEXT("Key value")),
			MCPParam::OptionalField(TEXT("interp"), EType::String, TEXT("linear | constant | cubic (default the call's interpolation)")),
		}),
		MCPParam::Optional(TEXT("interpolation"), EType::String, TEXT("Interpolation of keys without their own interp: linear (default) | constant | cubic")),
	});
	Registry.RegisterHandler(TEXT("read_anim_curve_keys"), &ReadAnimCurveKeys, {
		AssetPath(TEXT("AnimSequence asset path")),
		MCPParam::Optional(TEXT("curveName"), EType::String, TEXT("Float curve to read (case-insensitive); omit for every curve")),
	});
	Registry.RegisterHandler(TEXT("apply_animation_modifier"), &ApplyAnimationModifier, {
		AssetPath(TEXT("AnimSequence asset path")),
		MCPParam::Required(TEXT("modifierClass"), EType::String, TEXT("UAnimationModifier subclass: a short name such as DistanceCurveModifier, or a /Script path")).Alias(TEXT("modifier")),
		MCPParam::Optional(TEXT("props"), EType::Object, TEXT("EditAnywhere property values to set on the modifier before it runs")),
	});

	// Montage slot & section editing (#78, #27)
	Registry.RegisterHandler(TEXT("set_montage_slot"), &SetMontageSlot, {
		AssetPath(TEXT("AnimMontage asset path")),
		MCPParam::Required(TEXT("slotName"), EType::String, TEXT("Slot name to write onto the track")),
		MCPParam::Optional(TEXT("trackIndex"), EType::Integer, TEXT("Slot track index (default 0)")),
	});
	Registry.RegisterHandler(TEXT("add_montage_section"), &AddMontageSection, {
		AssetPath(TEXT("AnimMontage asset path")),
		MCPParam::Required(TEXT("sectionName"), EType::String, TEXT("Composite section to add")),
		MCPParam::Optional(TEXT("startTime"), EType::Number, TEXT("Section start in seconds; taken from the segment when segmentIndex is given")),
		MCPParam::Optional(TEXT("linkedSection"), EType::String, TEXT("Next section to link to")),
		MCPParam::Optional(TEXT("segmentIndex"), EType::Number, TEXT("Segment to anchor the section to, so it moves with that segment (#826)")),
		MCPParam::Optional(TEXT("slotName"), EType::String, TEXT("Slot holding the anchor segment; wins over slotIndex")),
		MCPParam::Optional(TEXT("slotIndex"), EType::Number, TEXT("Slot index holding the anchor segment (default 0)")),
		OnConflict(TEXT("skip (default) returns an existing section untouched, error refuses")),
	});

	// Montage segment authoring (#826)
	Registry.RegisterHandler(TEXT("add_montage_segment"), &AddMontageSegment, {
		AssetPath(TEXT("AnimMontage asset path")),
		MCPParam::Required(TEXT("animSequencePath"), EType::String, TEXT("AnimSequence or AnimComposite to append as a segment")),
		MCPParam::Optional(TEXT("slotName"), EType::String, TEXT("Target slot, created when absent")),
		MCPParam::Optional(TEXT("slotIndex"), EType::Number, TEXT("Target slot index when slotName is omitted (default 0)")),
		MCPParam::Optional(TEXT("startPos"), EType::Number, TEXT("Trim start inside the source, in seconds (default 0)")),
		MCPParam::Optional(TEXT("endPos"), EType::Number, TEXT("Trim end inside the source, in seconds (default the source play length)")),
		MCPParam::Optional(TEXT("playRate"), EType::Number, TEXT("Segment play rate; negative plays in reverse (default 1)")),
		MCPParam::Optional(TEXT("loopCount"), EType::Integer, TEXT("How many times the segment repeats (default 1)")),
		MCPParam::Optional(TEXT("insertIndex"), EType::Integer, TEXT("Position in the slot's segment list (default appends)")),
	});
	Registry.RegisterHandler(TEXT("remove_montage_segment"), &RemoveMontageSegment, {
		AssetPath(TEXT("AnimMontage asset path")),
		MCPParam::Required(TEXT("segmentIndex"), EType::Number, TEXT("Segment to remove")),
		MCPParam::Optional(TEXT("slotName"), EType::String, TEXT("Slot holding the segment; wins over slotIndex")),
		MCPParam::Optional(TEXT("slotIndex"), EType::Number, TEXT("Slot index holding the segment (default 0)")),
	});
	Registry.RegisterHandler(TEXT("list_montage_segments"), &ListMontageSegments, {
		AssetPath(TEXT("AnimMontage asset path")),
		MCPParam::Optional(TEXT("slotName"), EType::String, TEXT("List only this slot")),
	});

	// IK Rig (#93)
	// create_ik_rig and configure_ik_rig share `chains`, so its element shape is
	// written once here.
	auto IKRigChains = [](const TCHAR* Description)
	{
		return MCPParam::Optional(TEXT("chains"), EType::Array, Description).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("name"), EType::String, TEXT("Retarget chain name")),
			MCPParam::RequiredField(TEXT("startBone"), EType::String, TEXT("First bone of the chain")),
			MCPParam::RequiredField(TEXT("endBone"), EType::String, TEXT("Last bone of the chain")),
			MCPParam::OptionalField(TEXT("goal"), EType::String, TEXT("IK goal the chain drives")),
		});
	};
	Registry.RegisterHandler(TEXT("create_ik_rig"), &CreateIKRig, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("IKRigDefinition asset name")),
		MCPParam::Required(TEXT("skeletalMeshPath"), EType::String, TEXT("SkeletalMesh the rig is built on")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game)")),
		MCPParam::Optional(TEXT("retargetRoot"), EType::String, TEXT("Retarget root bone")),
		IKRigChains(TEXT("Retarget chains to add")),
		OnConflict(TEXT("skip (default) returns an existing asset untouched, error refuses")),
	});
	Registry.RegisterHandler(TEXT("read_ik_rig"), &ReadIKRig, {
		AssetPath(TEXT("IKRigDefinition asset path")),
	});
	// UE 5.8+; the older-engine stub reads its parameters ahead and refuses.
	Registry.RegisterHandler(TEXT("configure_ik_rig"), &ConfigureIKRig, {
		MCPParam::Required(TEXT("rigPath"), EType::String, TEXT("Existing IKRigDefinition to configure")),
		MCPParam::Optional(TEXT("autoSetup"), EType::String, TEXT("Native setup pass: retarget | full_body, which installs the retarget definition and then Full Body IK")),
		MCPParam::Optional(TEXT("retargetRoot"), EType::String, TEXT("Retarget root bone")),
		MCPParam::Optional(TEXT("rootMotionBone"), EType::String, TEXT("Root-motion bone")),
		IKRigChains(TEXT("Retarget chains to upsert, at most 256")),
		MCPParam::Optional(TEXT("fullBodyIK"), EType::Object, TEXT("Full Body IK solver and its desired goals")).WithFields({
			MCPParam::OptionalField(TEXT("solverIndex"), EType::Integer, TEXT("Full Body IK solver to edit (default the first)")),
			MCPParam::RequiredField(TEXT("rootBone"), EType::String, TEXT("Solver root bone")),
			MCPParam::OptionalField(TEXT("enabled"), EType::Boolean, TEXT("Enable or disable the solver")),
			MCPParam::RequiredField(TEXT("goals"), EType::Array, TEXT("Up to 256 goals as {name, bone, positionAlpha?, rotationAlpha?, chainDepth?, strengthAlpha?, pullChainAlpha?, pinRotation?}; alphas are in [0, 1]")).Items(EType::Object),
		}),
		MCPParam::Optional(TEXT("exclusions"), EType::Array, TEXT("Per-bone solver exclusions, at most 2048")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("bone"), EType::String, TEXT("Bone to exclude or include")),
			MCPParam::RequiredField(TEXT("excluded"), EType::Boolean, TEXT("Whether the solver excludes the bone")),
		}),
	}, MCPSpec::AtLeastOne({ { TEXT("autoSetup") }, { TEXT("retargetRoot") }, { TEXT("rootMotionBone") }, { TEXT("chains") }, { TEXT("fullBodyIK") }, { TEXT("exclusions") } }));
	// #701/#703: IK authoring tail + batch retarget.
	Registry.RegisterHandler(TEXT("set_ik_rig_mesh"), &SetIKRigMesh, {
		MCPParam::Required(TEXT("rigPath"), EType::String, TEXT("Existing IKRigDefinition to edit")).Alias(TEXT("assetPath")),
		MCPParam::Required(TEXT("meshPath"), EType::String, TEXT("SkeletalMesh to set as the rig's preview and source mesh")).Alias(TEXT("skeletalMesh")),
	});
	auto RetargeterPath = []()
	{
		return MCPParam::Required(TEXT("retargeterPath"), EType::String, TEXT("Existing IKRetargeter to edit")).Alias(TEXT("assetPath"));
	};
	auto Side = []()
	{
		return MCPParam::Optional(TEXT("side"), EType::String, TEXT("source | target (default target)"));
	};
	Registry.RegisterHandler(TEXT("set_ik_retargeter_rig"), &SetIKRetargeterRig, {
		RetargeterPath(),
		MCPParam::Required(TEXT("rigPath"), EType::String, TEXT("IKRigDefinition to assign")).Alias(TEXT("ikRig")),
		Side(),
	});
	Registry.RegisterHandler(TEXT("auto_align_retarget_pose"), &AutoAlignRetargetPose, {
		RetargeterPath(),
		Side(),
	});
	Registry.RegisterHandler(TEXT("reset_retarget_pose"), &ResetRetargetPose, {
		RetargeterPath(),
		Side(),
	});
	// UE 5.7+; older engines read their parameters ahead and refuse.
	Registry.RegisterHandler(TEXT("remove_retarget_pose"), &RemoveRetargetPose, {
		RetargeterPath(),
		MCPParam::Required(TEXT("poseName"), EType::String, TEXT("Retarget pose to remove; the default pose is refused")),
		Side(),
	});
	Registry.RegisterHandler(TEXT("rename_retarget_pose"), &RenameRetargetPose, {
		RetargeterPath(),
		MCPParam::Required(TEXT("poseName"), EType::String, TEXT("Retarget pose to rename; the default pose is refused")),
		MCPParam::Required(TEXT("newName"), EType::String, TEXT("New pose name, not already taken on that side")),
		Side(),
	});
	// UE 5.8+; the older-engine stub reads its parameters ahead and refuses.
	Registry.RegisterHandlerWithTimeout(TEXT("batch_retarget_animations"), &BatchRetargetAnimations, 300.0f, {
		MCPParam::Required(TEXT("retargeterPath"), EType::String, TEXT("IKRetargeter to bake through")).Alias(TEXT("assetPath")),
		MCPParam::Required(TEXT("sourceMesh"), EType::String, TEXT("SkeletalMesh the source animations play on")),
		MCPParam::Required(TEXT("targetMesh"), EType::String, TEXT("SkeletalMesh to retarget onto")),
		MCPParam::Required(TEXT("animPaths"), EType::Array, TEXT("AnimSequences to bake, without duplicates")).Items(EType::String),
		MCPParam::Optional(TEXT("outputPath"), EType::String, TEXT("Destination folder (default beside each source)")),
		MCPParam::Optional(TEXT("prefix"), EType::String, TEXT("Output name prefix")),
		MCPParam::Optional(TEXT("suffix"), EType::String, TEXT("Output name suffix (default _Retargeted)")),
		MCPParam::Optional(TEXT("overwrite"), EType::Boolean, TEXT("Overwriting is not supported; omit or pass false")).Literal(false),
		MCPParam::Optional(TEXT("requireCompleteMapping"), EType::Boolean, TEXT("Refuse when any target chain is unmapped (default false)")),
	});

	// Control Rig (#11)
	Registry.RegisterHandler(TEXT("list_control_rig_variables"), &ListControlRigVariables, {
		AssetPath(TEXT("Control Rig Blueprint asset path")),
	});
	Registry.RegisterHandler(TEXT("read_control_rig_graph"), &ReadControlRigGraph, {
		AssetPath(TEXT("Control Rig Blueprint asset path")),
		MCPParam::Optional(TEXT("graphName"), EType::String, TEXT("Substring filter over model names")),
		MCPParam::Optional(TEXT("includePins"), EType::Boolean, TEXT("Include each node's pins (default true)")),
		MCPParam::Optional(TEXT("includeDefaults"), EType::Boolean, TEXT("Include pin default values (default true)")),
		MCPParam::Optional(TEXT("includeLinks"), EType::Boolean, TEXT("Include pin-to-pin links (default true)")),
		Limit(TEXT("Nodes per graph (default 200)")),
	});
	Registry.RegisterHandler(TEXT("read_control_rig_hierarchy"), &ReadControlRigHierarchy, {
		AssetPath(TEXT("Control Rig Blueprint asset path")),
	});
	Registry.RegisterHandler(TEXT("set_control_rig_hierarchy_from_asset"), &SetControlRigHierarchyFromAsset, {
		AssetPath(TEXT("Control Rig Blueprint asset path")),
		MCPParam::Required(TEXT("sourceAsset"), EType::String, TEXT("Skeleton or SkeletalMesh whose bones are imported")),
		MCPParam::Optional(TEXT("replaceExisting"), EType::Boolean, TEXT("Replace bones that already exist with the source's (default true)")),
		MCPParam::Optional(TEXT("removeObsolete"), EType::Boolean, TEXT("Remove bones the source skeleton does not have (default true)")),
		MCPParam::Optional(TEXT("clearBones"), EType::Boolean, TEXT("Remove every bone first, then import (default false)")),
	});
	Registry.RegisterHandler(TEXT("set_control_rig_pin_default"), &SetControlRigPinDefault, {
		AssetPath(TEXT("Control Rig Blueprint asset path")),
		MCPParam::Optional(TEXT("graphName"), EType::String, TEXT("RigVM graph holding the pin (default the main rig graph)")),
		MCPParam::Required(TEXT("pinPath"), EType::String, TEXT("Node.Pin or Node.Pin.SubPin, as read_control_rig_graph reports pinPath")),
		MCPParam::Required(TEXT("value"), EType::Any, TEXT("New default as export text, e.g. '(Type=Bone,Name=\"spine_01\")', or a number or boolean")),
	});
	Registry.RegisterHandler(TEXT("add_control_rig_node"), &AddControlRigNode, {
		AssetPath(TEXT("Control Rig Blueprint asset path")),
		MCPParam::Optional(TEXT("graphName"), EType::String, TEXT("RigVM graph to add to (default the main rig graph)")),
		MCPParam::Required(TEXT("unitStruct"), EType::String, TEXT("RigVM unit struct, by path (/Script/ControlRig.RigUnit_SetBoneTransform) or name")),
		MCPParam::Optional(TEXT("nodeName"), EType::String, TEXT("Name for the new node (default the rig picks one)")),
		BlendSamplePosition(TEXT("Graph position {x, y}")),
	});
	Registry.RegisterHandler(TEXT("measure_pose"), &MeasurePose, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("AnimSequence to measure")),
		MCPParam::Required(TEXT("measures"), EType::Array, TEXT("[{type: distance, bones: [a, b]} | {type: yaw, bones: [a, b], against?: [c, d]} | {type: lateral, bone, right: [a, b], origin?: [bones]}, name?]")).Items(EType::Object),
		MCPParam::Optional(TEXT("times"), EType::Array, TEXT("Times in seconds to sample")).Items(EType::Number),
		MCPParam::Optional(TEXT("sampleCount"), EType::Integer, TEXT("Evenly spaced samples over the clip when times is omitted (default 30)")).Min(1),
		MCPParam::Optional(TEXT("skeletalMeshPath"), EType::String, TEXT("Mesh to retarget the pose onto")),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("dump_bone_poses"), &DumpBonePoses, 600.0f, {
		MCPParam::Required(TEXT("assetPaths"), EType::Array, TEXT("AnimSequences to dump (1 to 2000)")).Items(EType::String),
		MCPParam::Optional(TEXT("bones"), EType::Array, TEXT("Bones to write (default every bone of each clip's skeleton)")),
		MCPParam::Optional(TEXT("frames"), EType::Array, TEXT("Frame indices to sample (default every sampled key)")).Items(EType::Number),
		MCPParam::Optional(TEXT("space"), EType::String, TEXT("local (parent-relative, default) | component")),
		MCPParam::Optional(TEXT("skeletalMeshPath"), EType::String, TEXT("Mesh to retarget the poses onto (default the skeleton's reference pose)")),
		MCPParam::Required(TEXT("outputPath"), EType::String, TEXT("File to write, absolute or project-relative; for float32 a .json manifest is written beside it")),
		MCPParam::Optional(TEXT("format"), EType::String, TEXT("json (default) | float32")).Enum({ TEXT("json"), TEXT("float32") }),
	});
	Registry.RegisterHandler(TEXT("link_control_rig_pins"), &LinkControlRigPins, {
		AssetPath(TEXT("Control Rig Blueprint asset path")),
		MCPParam::Optional(TEXT("graphName"), EType::String, TEXT("RigVM graph holding both pins (default the main rig graph)")),
		MCPParam::Required(TEXT("fromPin"), EType::String, TEXT("Output pin path, e.g. GetTransform.Transform")),
		MCPParam::Required(TEXT("toPin"), EType::String, TEXT("Input pin path, e.g. SetTransform.Value")),
	});
	Registry.RegisterHandler(TEXT("create_control_rig"), &CreateControlRig, {
		MCPParam::Optional(TEXT("skeletalMeshPath"), EType::String, TEXT("SkeletalMesh to import the bone hierarchy from; pass exactly one of this and skeletonPath")),
		MCPParam::Optional(TEXT("skeletonPath"), EType::String, TEXT("Skeleton to import the bone hierarchy from; pass exactly one of this and skeletalMeshPath")),
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("Asset name (default <Source>_CtrlRig)")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default the source's folder)")),
		OnConflict(TEXT("skip (default) returns the existing asset, error refuses; it never overwrites")),
	});
	Registry.RegisterHandler(TEXT("set_control_rig_preview_mesh"), &SetControlRigPreviewMesh, {
		AssetPath(TEXT("Control Rig Blueprint asset path")),
		MCPParam::Required(TEXT("skeletalMeshPath"), EType::String, TEXT("SkeletalMesh to preview the rig on")),
	});
	// The Control Rig edit session is UE 5.8+. The read and capture stubs on
	// older engines read their parameters ahead and refuse.
	auto EditSequencePath = []()
	{
		return MCPParam::Required(TEXT("sequencePath"), EType::String, TEXT("LevelSequence holding the Control Rig edit session"));
	};
	auto EditBindingTag = []()
	{
		return MCPParam::Required(TEXT("bindingTag"), EType::String, TEXT("Edit-session natural key from begin_control_rig_edit"));
	};
	Registry.RegisterHandler(TEXT("begin_control_rig_edit"), &BeginControlRigEdit, {
		MCPParam::Required(TEXT("sequencePath"), EType::String, TEXT("LevelSequence to create, or to reuse with onConflict=skip")),
		MCPParam::Required(TEXT("skeletalMeshPath"), EType::String, TEXT("SkeletalMesh the session binds")),
		MCPParam::Required(TEXT("sourceAnimationPath"), EType::String, TEXT("AnimSequence to bake into the rig")),
		MCPParam::Optional(TEXT("rigMode"), EType::String, TEXT("fk (default) | asset. Use asset with the verified baseline controlRigPath; use fk only when generated raw FK controls are the intended editing surface")),
		MCPParam::Optional(TEXT("controlRigPath"), EType::String, TEXT("The verified baseline ControlRigBlueprint for this character; required when rigMode=asset. Create and validate the rig first when the character has none")),
		MCPParam::Optional(TEXT("layered"), EType::Boolean, TEXT("Keep the source animation track active under the Control Rig layer (default false)")),
		MCPParam::Optional(TEXT("startFrame"), EType::Integer, TEXT("Inclusive edit range start frame (default 0)")),
		MCPParam::Optional(TEXT("endFrame"), EType::Integer, TEXT("Exclusive edit range end frame (default the source length)")),
		MCPParam::Optional(TEXT("displayRate"), EType::Number, TEXT("LevelSequence display rate in frames per second (default the source rate)")),
		MCPParam::Optional(TEXT("bindingTag"), EType::String, TEXT("Stable natural key the later calls address (default derived from the mesh name)")),
		MCPSharedParam::OnConflict().Describe(TEXT("skip returns the existing session, error (default) refuses; an existing session is never modified")),
	}, MCPSpec::ContractExempt(TEXT("UE 5.8+: before 5.8 the handler is a stub that reads nothing, and on 5.8 and later it creates and saves a LevelSequence")));
	Registry.RegisterHandler(TEXT("read_control_rig_edit"), &ReadControlRigEdit, {
		EditSequencePath(),
		EditBindingTag(),
		MCPParam::Optional(TEXT("controlNames"), EType::Array, TEXT("Controls to read (default every readable control)")).Items(EType::String),
		MCPParam::Optional(TEXT("frame"), EType::Number, TEXT("One frame to sample, an integer; combines with frames")),
		MCPParam::Optional(TEXT("frames"), EType::Array, TEXT("Integer frames to sample (default the first and last frame of the range)")).Items(EType::Number),
		MCPParam::Optional(TEXT("space"), EType::String, TEXT("local (default) | component | global, where global is an alias for component")),
	});
	Registry.RegisterHandlerWithTimeout(TEXT("render_pose"), &RenderPose, 300.0f, {
		MCPParam::Required(TEXT("meshes"), EType::Array, TEXT("1-32 skeletal meshes rendered together")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("meshPath"), EType::String, TEXT("SkeletalMesh asset path")),
			MCPParam::OptionalField(TEXT("color"), EType::Object, TEXT("Flat colour {r, g, b}, 0-1 or 0-255 (default a distinct palette colour per mesh)")),
			MCPParam::OptionalField(TEXT("location"), EType::Vec3, TEXT("Offset of this mesh in cm (default zero)")),
			MCPParam::OptionalField(TEXT("rotation"), EType::Rotator, TEXT("Rotation of this mesh (default zero)")),
		}),
		MCPParam::Required(TEXT("outputDir"), EType::String, TEXT("Absolute or project-relative directory for the PNGs")),
		MCPParam::Optional(TEXT("animationPath"), EType::String, TEXT("AnimSequence or montage to pose every mesh from (default the reference pose)")),
		MCPParam::Optional(TEXT("times"), EType::Array, TEXT("Animation times in seconds, one image set each (default 0)")).Items(EType::Number),
		MCPParam::Optional(TEXT("boneRotations"), EType::Object, TEXT("{boneName: {pitch, yaw, roll}}: local rotations added on top of the pose, on every mesh with that bone")),
		MCPParam::Optional(TEXT("views"), EType::Array, TEXT("Named views (front, back, left, right, top, bottom, threeQuarter, threeQuarterRight, threeQuarterBack) or {name, direction} from the subject towards the camera (default front)")),
		MCPParam::Optional(TEXT("projection"), EType::String, TEXT("orthographic (default) | perspective")),
		MCPParam::Optional(TEXT("frameBone"), EType::String, TEXT("Frame a cube around this bone instead of the whole set")),
		MCPParam::Optional(TEXT("frameSizeCm"), EType::Number, TEXT("Edge of the cube framed around frameBone (default 50)")),
		MCPParam::Optional(TEXT("frameZMin"), EType::Number, TEXT("Frame only the set's bounds above this world height in cm")),
		MCPParam::Optional(TEXT("frameZMax"), EType::Number, TEXT("Frame only the set's bounds below this world height in cm")),
		MCPParam::Optional(TEXT("shading"), EType::String, TEXT("lit | flatColor | unlit | wireframe (default flatColor when any mesh has a colour, else lit)")),
		MCPParam::Optional(TEXT("resolution"), EType::Integer, TEXT("Image edge in pixels, 64-4096 (default 768)")),
		MCPParam::Optional(TEXT("filePrefix"), EType::String, TEXT("File name prefix (default pose); files are <prefix>_t<time>_<view>.png")),
		MCPParam::Optional(TEXT("background"), EType::Object, TEXT("Background colour {r, g, b} (default mid grey)")),
	}, MCPSpec::ContractExempt(TEXT("creates a preview world and writes PNG files")));
	Registry.RegisterHandler(TEXT("capture_control_rig_pose"), &CaptureControlRigPose, {
		EditSequencePath(),
		EditBindingTag(),
		MCPParam::Optional(TEXT("controlNames"), EType::Array, TEXT("Live controls to capture (default the current Control Rig selection)")).Items(EType::String),
	});
	{
		// Each operation is one of eight shapes picked by `op`. The spec gives
		// each shape its fields; the rules between fields (exactly one of frame
		// and frames, an end at or after its start, blends that leave a locked
		// frame, normalized quaternions, unique controls) are the handler's.
		auto Control = []()
		{
			return MCPParam::RequiredField(TEXT("control"), EType::String, TEXT("Control name on the session's rig"));
		};
		auto Frame = []()
		{
			return MCPParam::OptionalField(TEXT("frame"), EType::Integer, TEXT("One frame to key; pass exactly one of frame and frames"));
		};
		auto Frames = []()
		{
			return MCPParam::OptionalField(TEXT("frames"), EType::Array, TEXT("Frames to key; pass exactly one of frame and frames")).Items(EType::Integer);
		};
		auto Space = [](const TCHAR* What)
		{
			return MCPParam::OptionalField(TEXT("space"), EType::String, What);
		};
		auto BlendIn = []()
		{
			return MCPParam::OptionalField(TEXT("blendInFrames"), EType::Integer, TEXT("Frames to ease in over, from 0 (default 0)"));
		};
		auto BlendOut = []()
		{
			return MCPParam::OptionalField(TEXT("blendOutFrames"), EType::Integer, TEXT("Frames to ease out over, from 0 (default 0)"));
		};
		Registry.RegisterHandler(TEXT("apply_control_rig_edits"), &ApplyControlRigEdits, {
			EditSequencePath(),
			EditBindingTag(),
			MCPParam::Required(TEXT("operations"), EType::Array, TEXT("Typed edits applied in one transaction, in order")).Items(EType::Object).Tagged(TEXT("op"), {
				MCPParam::Variant(TEXT("set"), TEXT("Write one full absolute transform at frame or frames"), {
					Control(),
					Frame(),
					Frames(),
					MCPParam::RequiredField(TEXT("transform"), EType::Object, TEXT("{translation {x,y,z}, rotationDegrees {pitch,yaw,roll}, scale {x,y,z}}")),
					Space(TEXT("local (default) | component | global, where global is an alias for component")),
				}),
				MCPParam::Variant(TEXT("set_keys"), TEXT("Write strictly ordered full per-frame transforms from normalized quaternions"), {
					Control(),
					MCPParam::RequiredField(TEXT("keys"), EType::Array, TEXT("[{frame, transform {translation {x,y,z}, rotationQuaternion {x,y,z,w}, scale {x,y,z}}}], frames strictly increasing")).Items(EType::Object),
					Space(TEXT("local (default) | component | global, where global is an alias for component")),
				}),
				MCPParam::Variant(TEXT("offset"), TEXT("Apply translation, rotation or scale deltas across an inclusive frame range"), {
					Control(),
					MCPParam::RequiredField(TEXT("startFrame"), EType::Integer, TEXT("First frame of the range")),
					MCPParam::RequiredField(TEXT("endFrame"), EType::Integer, TEXT("Last frame of the range, at or after startFrame")),
					MCPParam::OptionalField(TEXT("translationCm"), EType::Vec3, TEXT("Translation delta in centimetres")),
					MCPParam::OptionalField(TEXT("rotationDegrees"), EType::Rotator, TEXT("Rotation delta in degrees")),
					MCPParam::OptionalField(TEXT("scaleMultiplier"), EType::Vec3, TEXT("Scale multiplier; one of translationCm, rotationDegrees and scaleMultiplier is required")),
					Space(TEXT("local (default) | component | global, where global is an alias for component")),
					BlendIn(),
					BlendOut(),
				}),
				MCPParam::Variant(TEXT("contact_lock"), TEXT("Constrain a translatable driver control, or a driven bone or socket, to a fixed component-space target"), {
					Control(),
					MCPParam::OptionalField(TEXT("drivenReference"), EType::String, TEXT("Bone or socket to constrain instead of the control; bake and analyze before accepting it")),
					MCPParam::RequiredField(TEXT("startFrame"), EType::Integer, TEXT("First frame of the lock")),
					MCPParam::RequiredField(TEXT("endFrame"), EType::Integer, TEXT("Last frame of the lock, at or after startFrame")),
					MCPParam::OptionalField(TEXT("target"), EType::Object, TEXT("{translation {x,y,z}, rotationQuaternion? {x,y,z,w}}: a fixed component-space target, or a transform relative to targetReference when that is set; pass target or targetReference")),
					MCPParam::OptionalField(TEXT("targetReference"), EType::String, TEXT("Source-animation bone or socket to follow. Without target, the first frame's subject-to-reference offset is kept")),
					BlendIn(),
					BlendOut(),
					MCPParam::OptionalField(TEXT("stabilizeControls"), EType::Array, TEXT("Up to 8 pole or stabilizer controls to hold steady; never the locked control itself")).Items(EType::String),
					MCPParam::OptionalField(TEXT("positionToleranceCm"), EType::Number, TEXT("Readback position tolerance, above 0 and up to 100 (default 0.1)")),
					MCPParam::OptionalField(TEXT("rotationToleranceDegrees"), EType::Number, TEXT("Readback rotation tolerance, above 0 and up to 180 (default 0.5)")),
				}),
				MCPParam::Variant(TEXT("set_bool"), TEXT("Key a bool control at frame or frames"), {
					Control(),
					Frame(),
					Frames(),
					MCPParam::RequiredField(TEXT("value"), EType::Boolean, TEXT("Value to key")),
				}),
				MCPParam::Variant(TEXT("set_float"), TEXT("Key a float control at frame or frames"), {
					Control(),
					Frame(),
					Frames(),
					MCPParam::RequiredField(TEXT("value"), EType::Number, TEXT("Finite value to key")),
				}),
				MCPParam::Variant(TEXT("set_int"), TEXT("Key an integer or enum control at frame or frames; an enum takes one of its enumOptions values"), {
					Control(),
					Frame(),
					Frames(),
					MCPParam::RequiredField(TEXT("value"), EType::Integer, TEXT("Value to key")),
				}),
				MCPParam::Variant(TEXT("propagate_pose"), TEXT("Key the controls that changed between two live snapshots across each control's donor frames"), {
					MCPParam::RequiredField(TEXT("baseline"), EType::Object, TEXT("Snapshot from capture_control_rig_pose before the edit")),
					MCPParam::RequiredField(TEXT("accepted"), EType::Object, TEXT("Snapshot from capture_control_rig_pose after the edit, same session, rig instance, frame and control set")),
					MCPParam::RequiredField(TEXT("controls"), EType::Array, TEXT("[{control, mode fixed | local_delta, donorFrames strictly increasing}], each control once; bool, enum and int controls take fixed only")).Items(EType::Object),
				}),
			}),
		});
	}
	// The Sequencer bake options both AnimSequence bakes accept (#1642).
	auto AnimExportOptionParams = [](const TCHAR* InterpolationDefault)
	{
		return TArray<FMCPParamSpec>{
			MCPParam::Optional(TEXT("setRetargetSourceAsset"), EType::Boolean, TEXT("Name the bound mesh as the output's retarget source asset (default true). The bake records that mesh's bone lengths, so leaving it unset retargets them a second time on playback when the mesh differs from the skeleton's reference pose")),
			MCPParam::Optional(TEXT("interpolation"), EType::String, InterpolationDefault).Enum({ TEXT("linear"), TEXT("step") }),
			MCPParam::Optional(TEXT("curveInterpolation"), EType::String, TEXT("Interpolation of baked curves (default linear)")).Enum({ TEXT("linear"), TEXT("constant"), TEXT("cubic") }),
			MCPParam::Optional(TEXT("recordInWorldSpace"), EType::Boolean, TEXT("Record the root in world space (default false)")),
			MCPParam::Optional(TEXT("evaluateAllSkeletalMeshComponents"), EType::Boolean, TEXT("Evaluate every skeletal mesh component on the bound actor, not only the baked one (default true)")),
			MCPParam::Optional(TEXT("exportTransforms"), EType::Boolean, TEXT("Bake bone transforms (default true)")),
			MCPParam::Optional(TEXT("exportMorphTargets"), EType::Boolean, TEXT("Bake morph target curves (default true)")),
			MCPParam::Optional(TEXT("exportAttributeCurves"), EType::Boolean, TEXT("Bake attribute curves (default true)")),
			MCPParam::Optional(TEXT("exportMaterialCurves"), EType::Boolean, TEXT("Bake material curves (default true)")),
			MCPParam::Optional(TEXT("skipCurvesWithZeroValue"), EType::Boolean, TEXT("Leave out curves that stay at zero (default true)")),
			MCPParam::Optional(TEXT("includeAnimationNames"), EType::Array, TEXT("Bake only the bones and curves whose names match these")).Items(EType::String),
			MCPParam::Optional(TEXT("excludeAnimationNames"), EType::Array, TEXT("Leave out the bones and curves whose names match these")).Items(EType::String),
			MCPParam::Optional(TEXT("removeExcludedCurves"), EType::Boolean, TEXT("Remove excluded curves that already exist on the output (default false)")),
			MCPParam::Optional(TEXT("warmUpFrames"), EType::Integer, TEXT("Display-rate frames evaluated before the start, after any delay (default 0)")).Range(0, 100000),
			MCPParam::Optional(TEXT("delayBeforeStart"), EType::Integer, TEXT("Display-rate frames to wait before the bake starts (default 0)")).Range(0, 100000),
			MCPParam::Optional(TEXT("bakeTimecode"), EType::Boolean, TEXT("Bake timecode attributes onto the root (default false)")),
			MCPParam::Optional(TEXT("timecodeRate"), EType::Number, TEXT("Timecode rate in frames per second for bakeTimecode (default the project timecode rate)")),
			MCPParam::Optional(TEXT("startFrame"), EType::Integer, TEXT("Custom range start in display-rate frames; pass with endFrame (default the playback range)")),
			MCPParam::Optional(TEXT("endFrame"), EType::Integer, TEXT("Custom range end in display-rate frames, sampled as the last key; pass with startFrame")),
		};
	};
	TArray<FMCPParamSpec> BakeEditParams = {
		MCPParam::Required(TEXT("sequencePath"), EType::String, TEXT("LevelSequence holding the Control Rig edit session")),
		MCPParam::Required(TEXT("bindingTag"), EType::String, TEXT("Edit-session natural key from begin_control_rig_edit")),
		MCPParam::Required(TEXT("outputAssetPath"), EType::String, TEXT("Destination AnimSequence asset path")),
		MCPParam::Optional(TEXT("frameRate"), EType::Number, TEXT("Frames per second of the bake (default the sequence's display rate)")),
		MCPParam::Optional(TEXT("reduceKeys"), EType::Boolean, TEXT("Key reduction is not supported yet; omit or pass false")).Literal(false),
		MCPParam::Optional(TEXT("tolerance"), EType::Number, TEXT("Key-reduction tolerance (default 0.001)")),
		MCPParam::Optional(TEXT("createLink"), EType::Boolean, TEXT("Sequencer links are not supported yet; omit or pass false")).Literal(false),
		MCPSharedParam::OnConflict().Describe(TEXT("skip returns an existing output, error (default) refuses; it never overwrites")),
	};
	BakeEditParams.Append(AnimExportOptionParams(TEXT("Bone key interpolation of the output (default the interpolation of the clip the session began from)")));
	Registry.RegisterHandler(TEXT("bake_control_rig_edit"), &BakeControlRigEdit, BakeEditParams,
		MCPSpec::ContractExempt(TEXT("UE 5.8+: before 5.8 the handler is a stub that reads nothing, and on 5.8 and later it bakes and saves a new AnimSequence")));
	TArray<FMCPParamSpec> BakeSequenceParams = {
		MCPParam::Required(TEXT("sequencePath"), EType::String, TEXT("LevelSequence to bake from; it is never modified")),
		MCPParam::Optional(TEXT("bindingTag"), EType::String, TEXT("Binding tag naming the skeletal mesh binding to bake")),
		MCPParam::Optional(TEXT("bindingGuid"), EType::String, TEXT("GUID of the skeletal mesh binding to bake")),
		MCPParam::Optional(TEXT("bindingName"), EType::String, TEXT("Display name of the possessable or spawnable binding to bake; must be unique")),
		MCPParam::Required(TEXT("outputAssetPath"), EType::String, TEXT("Destination AnimSequence asset path")),
		MCPParam::Optional(TEXT("frameRate"), EType::Number, TEXT("Frames per second of the bake (default the sequence's display rate)")),
		MCPSharedParam::OnConflict().Describe(TEXT("skip returns an existing output, error (default) refuses; it never overwrites")).Enum({ TEXT("skip"), TEXT("error") }),
	};
	BakeSequenceParams.Append(AnimExportOptionParams(TEXT("Bone key interpolation of the output (default linear)")));
	Registry.RegisterHandler(TEXT("bake_sequence_animation"), &BakeSequenceAnimation, BakeSequenceParams,
		MCPSpec::ExactlyOne({ { TEXT("bindingTag") }, { TEXT("bindingGuid") }, { TEXT("bindingName") } })
			.ContractExempt(TEXT("UE 5.8+: before 5.8 the handler is a stub that reads nothing, and on 5.8 and later it bakes and saves a new AnimSequence")));
	Registry.RegisterHandler(TEXT("analyze_animation"), &AnalyzeAnimation, {
		AssetPath(TEXT("AnimSequence asset path")),
		MCPParam::Optional(TEXT("skeletalMeshPath"), EType::String, TEXT("SkeletalMesh whose proportions to sample with; must be compatible with the sequence's skeleton")),
		MCPParam::Optional(TEXT("boneNames"), EType::Array, TEXT("Bones to sample (default root, pelvis, head, hands and feet when present)")).Items(EType::String),
		MCPParam::Optional(TEXT("frames"), EType::Array, TEXT("Explicit frames to sample, integers in [0, frame count]")).Items(EType::Number),
		MCPParam::Optional(TEXT("sampleRate"), EType::Number, TEXT("Samples per second when frames is omitted, 1 to 240 (default the source rate)")),
		MCPParam::Optional(TEXT("loop"), EType::Boolean, TEXT("Include end-to-start loop continuity metrics")),
		MCPParam::Optional(TEXT("facingBones"), EType::Array, TEXT("[boneA, boneB]: report the yaw of the boneA to boneB vector relative to the root bone's forward, per sample and over the clip")).Items(EType::String),
		MCPParam::Optional(TEXT("outputDirectory"), EType::String, TEXT("Directory under Project/Saved/Codex/AnimationQA for analysis artifacts; must not already contain them")),
	});

	// v0.7.11 - depth
	Registry.RegisterHandler(TEXT("set_root_motion_settings"), &SetRootMotionSettings, {
		AssetPath(TEXT("AnimSequence asset path")),
		MCPParam::Optional(TEXT("enableRootMotion"), EType::Boolean, TEXT("Extract root motion from the root bone")),
		MCPParam::Optional(TEXT("forceRootLock"), EType::Boolean, TEXT("Lock the root bone even without root motion")),
		MCPParam::Optional(TEXT("useNormalizedRootMotionScale"), EType::Boolean, TEXT("Normalize root motion scale")),
		MCPParam::Optional(TEXT("rootMotionRootLock"), EType::String, TEXT("Root lock mode: RefPose | AnimFirstFrame | Zero")),
	});
	Registry.RegisterHandler(TEXT("add_virtual_bone"), &AddVirtualBone, {
		MCPParam::Required(TEXT("skeletonPath"), EType::String, TEXT("USkeleton asset path")),
		MCPParam::Required(TEXT("sourceBone"), EType::String, TEXT("Bone the virtual bone starts from")),
		MCPParam::Required(TEXT("targetBone"), EType::String, TEXT("Bone the virtual bone points at")),
		MCPParam::Optional(TEXT("name"), EType::String, TEXT("Name for the virtual bone; the engine's 'VB ' prefix is added when missing (default the engine-generated name)")),
	});
	Registry.RegisterHandler(TEXT("remove_virtual_bone"), &RemoveVirtualBone, {
		MCPParam::Required(TEXT("skeletonPath"), EType::String, TEXT("USkeleton asset path")),
		MCPParam::Required(TEXT("virtualBoneName"), EType::String, TEXT("Virtual bone to remove")),
	});
	Registry.RegisterHandler(TEXT("create_anim_composite"), &CreateAnimComposite, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("AnimComposite asset name")),
		MCPParam::Required(TEXT("skeletonPath"), EType::String, TEXT("USkeleton the composite targets")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game/Animations)")),
		OnConflict(TEXT("skip (default) returns an existing asset untouched, error refuses")),
	});
	Registry.RegisterHandler(TEXT("list_anim_modifiers"), &ListAnimModifiers, {
		AssetPath(TEXT("AnimSequence asset path")),
	});

	// v0.7.11 - issue fixes
	Registry.RegisterHandler(TEXT("create_ik_retargeter"), &CreateIKRetargeter, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("IKRetargeter asset name")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game)")),
		MCPParam::Optional(TEXT("sourceRig"), EType::String, TEXT("Source IKRigDefinition to assign")),
		MCPParam::Optional(TEXT("targetRig"), EType::String, TEXT("Target IKRigDefinition to assign")),
		MCPParam::Optional(TEXT("autoMapChains"), EType::Boolean, TEXT("Assign the rigs to every op and auto-map chains (default true)")),
		OnConflict(TEXT("skip (default) returns an existing asset untouched, error refuses")),
	}, MCPSpec::ContractExempt(TEXT("It creates the IKRetargeter before any input can fail, and before 5.8 an unresolved rig is only a warning")));
	Registry.RegisterHandler(TEXT("read_ik_retargeter"), &ReadIKRetargeter, {
		AssetPath(TEXT("IKRetargeter asset path")),
	});
	// UE 5.8+; the older-engine stub reads its parameters ahead and refuses.
	Registry.RegisterHandler(TEXT("configure_ik_retargeter"), &ConfigureIKRetargeter, {
		MCPParam::Required(TEXT("retargeterPath"), EType::String, TEXT("Existing IKRetargeter to configure")),
		MCPParam::Optional(TEXT("sourceRig"), EType::String, TEXT("Source IKRigDefinition to assign")),
		MCPParam::Optional(TEXT("targetRig"), EType::String, TEXT("Target IKRigDefinition to assign")),
		MCPParam::Optional(TEXT("sourcePreviewMesh"), EType::String, TEXT("Source preview SkeletalMesh")),
		MCPParam::Optional(TEXT("targetPreviewMesh"), EType::String, TEXT("Target preview SkeletalMesh")),
		MCPParam::Optional(TEXT("ensureDefaultOps"), EType::Boolean, TEXT("Ensure the complete default op stack (default true)")),
		MCPParam::Optional(TEXT("autoMapMode"), EType::String, TEXT("Native chain auto-map: exact | fuzzy | clear")),
		MCPParam::Optional(TEXT("forceRemap"), EType::Boolean, TEXT("Replace existing mappings during auto-map (default false)")),
		MCPParam::Optional(TEXT("chainMappings"), EType::Array, TEXT("Explicit target-to-source chain overrides, at most 10000")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("targetChain"), EType::String, TEXT("Target chain to map")),
			MCPParam::OptionalField(TEXT("sourceChain"), EType::Any, TEXT("Source chain name; null or omitted clears the mapping")),
		}),
		MCPParam::Optional(TEXT("ops"), EType::Array, TEXT("Per-op writes, at most 64. settings writes properties on the op's own settings struct, and chainSettings merges per-chain FK properties into the named chain rather than replacing the list")).Items(EType::Object).WithFields({
			MCPParam::OptionalField(TEXT("name"), EType::String, TEXT("Op to write, by name")),
			MCPParam::OptionalField(TEXT("index"), EType::Integer, TEXT("Op to write, by stack index, when name is omitted")),
			MCPParam::OptionalField(TEXT("enabled"), EType::Boolean, TEXT("Enable or disable the op")),
			MCPParam::OptionalField(TEXT("settings"), EType::Object, TEXT("Properties on the op's settings struct, e.g. RootMotionSource")),
			MCPParam::OptionalField(TEXT("chainSettings"), EType::Array, TEXT("Per-chain properties as [{chain, ...}], e.g. RotationMode")).Items(EType::Object),
		}),
		MCPParam::Optional(TEXT("pose"), EType::Object, TEXT("Named source or target retarget pose to author")).WithFields({
			MCPParam::RequiredField(TEXT("side"), EType::String, TEXT("source | target")),
			MCPParam::RequiredField(TEXT("name"), EType::String, TEXT("Retarget pose name")),
			MCPParam::OptionalField(TEXT("create"), EType::Boolean, TEXT("Create the pose (default false)")),
			MCPParam::OptionalField(TEXT("reset"), EType::Boolean, TEXT("Reset the pose first, which whole-pose auto-align requires on an existing pose")),
			MCPParam::OptionalField(TEXT("autoAlign"), EType::String, TEXT("chain_to_chain | mesh_to_mesh | local_axes | global_axes; needs both preview meshes")),
			MCPParam::OptionalField(TEXT("bones"), EType::Array, TEXT("Bones to auto-align; omitted aligns every bone, which replaces the pose")).Items(EType::String),
			MCPParam::OptionalField(TEXT("rotationOffsets"), EType::Array, TEXT("Offsets as [{bone, rotationQuaternion {x, y, z, w}}], normalized")).Items(EType::Object),
			MCPParam::OptionalField(TEXT("rootOffsetZ"), EType::Number, TEXT("Root height offset; exclusive with snapBoneToGround")),
			MCPParam::OptionalField(TEXT("snapBoneToGround"), EType::String, TEXT("Bone to snap to the ground; exclusive with rootOffsetZ")),
		}),
	});
	Registry.RegisterHandler(TEXT("set_anim_blueprint_skeleton"), &SetAnimBlueprintSkeleton, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("AnimBlueprint asset path")),
		MCPParam::Required(TEXT("skeletonPath"), EType::String, TEXT("USkeleton to target")),
	});
	Registry.RegisterHandler(TEXT("read_bone_track"), &ReadBoneTrack, {
		MCPParam::Required(TEXT("assetPath"), EType::String, TEXT("AnimSequence asset path")),
		MCPParam::Required(TEXT("boneName"), EType::String, TEXT("Bone whose track to sample")),
		MCPParam::Optional(TEXT("frames"), EType::Array, TEXT("Frames to sample (default: first, middle and last)")).Items(EType::Number),
		MCPParam::Optional(TEXT("rotationFormat"), EType::String, TEXT("euler (default) | quaternion, the exact stored rotation | both, which adds rotationQuat")),
		MCPParam::Optional(TEXT("space"), EType::String, TEXT("local (default) | component, which composes the parent chain")),
	});
	Registry.RegisterHandler(TEXT("transform_bone_tracks"), &TransformBoneTracks, {
		MCPParam::Required(TEXT("assetPaths"), EType::Array, TEXT("AnimSequences to rewrite, at most 500")).Items(EType::String),
		MCPParam::Required(TEXT("trackOps"), EType::Array, TEXT("Applied in order to every sequence, at most 256; every bone and donor is validated before anything is written")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("op"), EType::String, TEXT("rotate | offset | copy_from_donor | reference_delta")),
			MCPParam::OptionalField(TEXT("bones"), EType::Array, TEXT("Bones the op writes; required except for reference_delta")).Items(EType::String),
			MCPParam::OptionalField(TEXT("rotation"), EType::Object, TEXT("rotate: {x,y,z,w} or {pitch,yaw,roll}")),
			MCPParam::OptionalField(TEXT("order"), EType::String, TEXT("rotate: pre (default) multiplies in parent space, post in bone space")),
			MCPParam::OptionalField(TEXT("rotateTranslation"), EType::Boolean, TEXT("rotate with order pre: also rotate each key's translation (default false)")),
			MCPParam::OptionalField(TEXT("translation"), EType::Object, TEXT("offset: {x,y,z} added to every key")),
			MCPParam::OptionalField(TEXT("donorPath"), EType::String, TEXT("copy_from_donor (required) and reference_delta: AnimSequence to read the pose from")),
			MCPParam::OptionalField(TEXT("donorFrame"), EType::Integer, TEXT("Donor frame (default 0); exclusive with donorTime")),
			MCPParam::OptionalField(TEXT("donorTime"), EType::Number, TEXT("Donor time in seconds; exclusive with donorFrame")),
			MCPParam::OptionalField(TEXT("keepTranslation"), EType::Boolean, TEXT("copy_from_donor: keep each key's own translation (default true)")),
			MCPParam::OptionalField(TEXT("keepScale"), EType::Boolean, TEXT("copy_from_donor: keep each key's own scale (default true)")),
			MCPParam::OptionalField(TEXT("sourceBone"), EType::String, TEXT("reference_delta: bone whose rotation relative to its reference pose is applied")),
			MCPParam::OptionalField(TEXT("targetBone"), EType::String, TEXT("reference_delta: bone set to its reference pose times that delta")),
		}),
		MCPParam::Optional(TEXT("save"), EType::Boolean, TEXT("Save each sequence (default true)")).Default(true),
	});
	Registry.RegisterHandler(TEXT("compose_pose_sequence"), &ComposePoseSequence, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("New AnimSequence name")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default the first source's folder)")),
		MCPParam::Required(TEXT("sources"), EType::Array, TEXT("Poses to compose, at most 32; sources[0] is the base pose and sets the skeleton")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("assetPath"), EType::String, TEXT("AnimSequence to sample")),
			MCPParam::OptionalField(TEXT("frame"), EType::Integer, TEXT("Frame to sample (default 0); exclusive with time")),
			MCPParam::OptionalField(TEXT("time"), EType::Number, TEXT("Time in seconds to sample; exclusive with frame")),
		}),
		MCPParam::Optional(TEXT("layers"), EType::Array, TEXT("Per-bone blends over the base pose, applied in order, at most 64")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("source"), EType::Integer, TEXT("Index into sources to blend toward")),
			MCPParam::OptionalField(TEXT("weight"), EType::Number, TEXT("0 to 1 (default 1): rotation slerps, translation and scale lerp")),
			MCPParam::OptionalField(TEXT("bones"), EType::Array, TEXT("Bones by exact name")).Items(EType::String),
			MCPParam::OptionalField(TEXT("nameContains"), EType::Array, TEXT("Bones whose name contains any of these, case-insensitive")).Items(EType::String),
			MCPParam::OptionalField(TEXT("excludeContains"), EType::Array, TEXT("Drop matched bones whose name contains any of these")).Items(EType::String),
			MCPParam::OptionalField(TEXT("includeDescendants"), EType::Boolean, TEXT("Also match every descendant of a matched bone (default false)")),
			MCPParam::OptionalField(TEXT("rotationOnly"), EType::Boolean, TEXT("Blend rotation only, keeping translation and scale (default false)")),
		}),
		MCPParam::Optional(TEXT("numFrames"), EType::Number, TEXT("Frame count, 1 to 10000 (default 1); the sequence has numFrames + 1 keys")),
		MCPParam::Optional(TEXT("frameRate"), EType::Number, TEXT("Frames per second (default 30)")),
		MCPParam::Optional(TEXT("easeToSource"), EType::Integer, TEXT("Index into sources: keys ease from the composed pose at frame 0 to this source's pose at the last frame")),
		MCPParam::Optional(TEXT("easeCurve"), EType::String, TEXT("linear (default) | smooth")),
		OnConflict(TEXT("skip (default) returns an existing asset untouched, error refuses; it never overwrites")),
	});

	// v1.0.0-rc.2 - animation authoring gaps (#153, #154)
	Registry.RegisterHandler(TEXT("set_sequence_properties"), &SetSequenceProperties, {
		MCPParam::Required(TEXT("assetPaths"), EType::Array, TEXT("AnimSequences to write, or montages when resolveFromMontages is on")).Items(EType::String),
		MCPParam::Required(TEXT("properties"), EType::Object, TEXT("{loop?, enableRootMotion?, forceRootLock?, useNormalizedRootMotionScale?, rootMotionRootLock?: RefPose|AnimFirstFrame|Zero, additiveAnimType?: None|LocalSpaceBase|RotationOffsetMeshSpace, refPoseType?: None|RefPose|AnimScaled|AnimFrame|LocalAnimFrame, refPoseSeq?, refFrameIndex?}. An unknown key or value refuses the whole call")),
		MCPParam::Optional(TEXT("resolveFromMontages"), EType::Boolean, TEXT("Resolve a montage to its first AnimSequence (default true)")),
	});
	Registry.RegisterHandler(TEXT("bake_root_motion_from_bone"), &BakeRootMotionFromBone, {
		AssetPath(TEXT("AnimSequence asset path")),
		MCPParam::Required(TEXT("sourceBone"), EType::String, TEXT("Bone whose translation moves onto the root, e.g. pelvis")),
		MCPParam::Optional(TEXT("rootBone"), EType::String, TEXT("Root bone name (default root)")),
		MCPParam::Optional(TEXT("axes"), EType::Array, TEXT("Axes to bake: x, y, z (default [x, y])")).Items(EType::String),
		MCPParam::Optional(TEXT("interpolation"), EType::String, TEXT("linear (default) | per_frame")),
	});

	// v0.7.15 - PoseSearch (motion matching)
	Registry.RegisterHandler(TEXT("create_pose_search_database"), &CreatePoseSearchDatabase, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("PoseSearchDatabase asset name")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game/MotionMatching)")),
		MCPParam::Optional(TEXT("schemaPath"), EType::String, TEXT("Existing PoseSearchSchema to use; a schema that cannot index is refused")),
		MCPParam::Optional(TEXT("skeletonPath"), EType::String, TEXT("Author a <name>_Schema with default channels on this skeleton when schemaPath is omitted")),
		OnConflict(TEXT("skip (default) returns an existing asset untouched, error refuses")),
	});
	Registry.RegisterHandler(TEXT("set_pose_search_schema"), &SetPoseSearchSchema, {
		AssetPath(TEXT("PoseSearchDatabase asset path")),
		MCPParam::Required(TEXT("schemaPath"), EType::String, TEXT("PoseSearchSchema to assign; a schema that cannot index is refused")),
	});
	Registry.RegisterHandler(TEXT("add_pose_search_sequence"), &AddPoseSearchSequence, {
		AssetPath(TEXT("PoseSearchDatabase asset path")),
		MCPParam::Required(TEXT("sequencePath"), EType::String, TEXT("AnimSequence, AnimComposite, AnimMontage or BlendSpace to append")),
		MCPParam::Optional(TEXT("mirror"), EType::String, TEXT("original | mirrored | both")),
		MCPParam::Optional(TEXT("disableReselection"), EType::Boolean, TEXT("Disallow reselecting poses from the same asset")),
		MCPParam::Optional(TEXT("sampleStart"), EType::Number, TEXT("Sampling range start in seconds")),
		MCPParam::Optional(TEXT("sampleEnd"), EType::Number, TEXT("Sampling range end in seconds")),
		MCPParam::Optional(TEXT("enabled"), EType::Boolean, TEXT("Include the clip in the database")),
	});
	// A clip is a path string or an object, so the element type is left open and
	// the handler refuses anything else by name.
	Registry.RegisterHandler(TEXT("set_pose_search_clips"), &SetPoseSearchClips, {
		AssetPath(TEXT("PoseSearchDatabase asset path")),
		MCPParam::Required(TEXT("clips"), EType::Array, TEXT("Clips, each an animation asset path or {sequencePath (or asset, assetPath, animationPath), mirror?: original | mirrored | both, disableReselection?, sampleStart?, sampleEnd?, enabled?}")),
		MCPParam::Optional(TEXT("clearExisting"), EType::Boolean, TEXT("Replace the clip list rather than append to it (default true)")),
	});
	Registry.RegisterHandler(TEXT("build_pose_search_index"), &BuildPoseSearchIndex, {
		AssetPath(TEXT("PoseSearchDatabase asset path")),
		MCPParam::Optional(TEXT("wait"), EType::Boolean, TEXT("Block until the build resolves (default true)")),
	});
	Registry.RegisterHandler(TEXT("read_pose_search_database"), &ReadPoseSearchDatabase, {
		AssetPath(TEXT("PoseSearchDatabase asset path")),
	});

	// Motion Matching content pipeline (schema / mirror / normalization / tuning)
	Registry.RegisterHandler(TEXT("create_pose_search_schema"), &CreatePoseSearchSchema, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("PoseSearchSchema asset name")),
		MCPParam::Required(TEXT("skeletonPath"), EType::String, TEXT("USkeleton the schema samples")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game/MotionMatching)")),
		MCPParam::Optional(TEXT("mirrorDataTablePath"), EType::String, TEXT("MirrorDataTable to bind")),
		MCPParam::Optional(TEXT("sampleRate"), EType::Number, TEXT("Schema sample rate (default 30)")),
		MCPParam::Optional(TEXT("addDefaultChannels"), EType::Boolean, TEXT("Add Trajectory and Pose default channels so the schema is buildable (default true)")),
		OnConflict(TEXT("skip (default) returns an existing asset untouched, error refuses")),
	});
	// A bone is a name string or an object, so the element type is left open and
	// the handler refuses anything else by name.
	Registry.RegisterHandler(TEXT("add_pose_search_schema_pose_channel"), &AddPoseSearchSchemaPoseChannel, {
		MCPParam::Required(TEXT("schemaPath"), EType::String, TEXT("PoseSearchSchema to add the channel to")).Alias(TEXT("assetPath")),
		MCPParam::Required(TEXT("bones"), EType::Array, TEXT("Sampled bones, each a bone name (position only) or {bone, flags?: velocity | position | rotation | phase, weight?}")),
		MCPParam::Optional(TEXT("weight"), EType::Number, TEXT("Channel weight")),
	});
	Registry.RegisterHandler(TEXT("add_pose_search_schema_trajectory_channel"), &AddPoseSearchSchemaTrajectoryChannel, {
		MCPParam::Required(TEXT("schemaPath"), EType::String, TEXT("PoseSearchSchema to add the channel to")).Alias(TEXT("assetPath")),
		MCPParam::Required(TEXT("samples"), EType::Array, TEXT("[{offset, flags?, weight?}]: offset in seconds, negative for history and positive for prediction; flags from position, velocity, facingDirection, velocityDirection and their XY variants")).Items(EType::Object),
		MCPParam::Optional(TEXT("weight"), EType::Number, TEXT("Channel weight")),
	});
	Registry.RegisterHandler(TEXT("read_pose_search_schema"), &ReadPoseSearchSchema, {
		MCPParam::Required(TEXT("schemaPath"), EType::String, TEXT("PoseSearchSchema to read")).Alias(TEXT("assetPath")),
	});
	Registry.RegisterHandler(TEXT("create_mirror_data_table"), &CreateMirrorDataTable, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("MirrorDataTable asset name")),
		MCPParam::Required(TEXT("skeletonPath"), EType::String, TEXT("USkeleton the table mirrors")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game/MotionMatching)")),
		MCPParam::Optional(TEXT("expressions"), EType::Array, TEXT("Find/replace rules that derive the bone pairs (default the mannequin _l/_r suffix swap)")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("find"), EType::String, TEXT("Bone-name fragment to match")),
			MCPParam::RequiredField(TEXT("replace"), EType::String, TEXT("Replacement fragment")),
			MCPParam::OptionalField(TEXT("method"), EType::String, TEXT("suffix (default) | prefix | regex")),
		}),
		MCPParam::Optional(TEXT("mirrorAxis"), EType::String, TEXT("X (default) | Y | Z")),
		MCPParam::Optional(TEXT("mirrorRootMotion"), EType::Boolean, TEXT("Mirror root motion (default true)")),
		OnConflict(TEXT("skip (default) returns an existing asset untouched, error refuses")),
	});
	Registry.RegisterHandler(TEXT("read_mirror_data_table"), &ReadMirrorDataTable, {
		AssetPath(TEXT("MirrorDataTable asset path")),
	});
	Registry.RegisterHandler(TEXT("create_pose_search_normalization_set"), &CreatePoseSearchNormalizationSet, {
		MCPParam::Required(TEXT("name"), EType::String, TEXT("PoseSearchNormalizationSet asset name")),
		MCPParam::Optional(TEXT("packagePath"), EType::String, TEXT("Destination folder (default /Game/MotionMatching)")),
		MCPParam::Optional(TEXT("databases"), EType::Array, TEXT("PoseSearchDatabases to normalize together")).Items(EType::String),
		OnConflict(TEXT("skip (default) returns an existing asset untouched, error refuses")),
	}, MCPSpec::ContractExempt(TEXT("Nothing it reads can fail before the asset is created")));
	Registry.RegisterHandler(TEXT("set_pose_search_database_settings"), &SetPoseSearchDatabaseSettings, {
		AssetPath(TEXT("PoseSearchDatabase asset path")),
		MCPParam::Optional(TEXT("continuingPoseCostBias"), EType::Number, TEXT("Bias to keep playing the current clip")),
		MCPParam::Optional(TEXT("baseCostBias"), EType::Number, TEXT("Flat cost added to every pose")),
		MCPParam::Optional(TEXT("loopingCostBias"), EType::Number, TEXT("Bias for looping clips")),
		MCPParam::Optional(TEXT("kdTreeQueryNumNeighbors"), EType::Number, TEXT("KD-tree neighbours to consider")),
		MCPParam::Optional(TEXT("numberOfPrincipalComponents"), EType::Number, TEXT("PCA components for PCAKDTree mode")),
		MCPParam::Optional(TEXT("poseSearchMode"), EType::String, TEXT("bruteforce | pcakdtree | vptree | eventonly")),
		MCPParam::Optional(TEXT("normalizationSetPath"), EType::String, TEXT("PoseSearchNormalizationSet to assign")),
	});
	Registry.RegisterHandler(TEXT("add_motion_matching_node"), &AddMotionMatchingNode, {
		AssetPath(TEXT("AnimBlueprint asset path")),
		MCPParam::Optional(TEXT("databasePath"), EType::String, TEXT("PoseSearchDatabase the node searches")),
		MCPParam::Optional(TEXT("graphName"), EType::String, TEXT("Graph to add the node to (default AnimGraph)")),
		MCPParam::Optional(TEXT("connectToOutput"), EType::Boolean, TEXT("Wire the node to the Output Pose (default true)")),
		MCPParam::Optional(TEXT("blendTime"), EType::Number, TEXT("Inertial blend time")),
	});
	Registry.RegisterHandler(TEXT("add_pose_history_node"), &AddPoseHistoryNode, {
		AssetPath(TEXT("AnimBlueprint asset path")),
		MCPParam::Optional(TEXT("graphName"), EType::String, TEXT("Graph to add the node to (default AnimGraph)")),
		MCPParam::Optional(TEXT("poseCount"), EType::Number, TEXT("History poses to retain")),
		MCPParam::Optional(TEXT("samplingInterval"), EType::Number, TEXT("Seconds between history samples")),
		MCPParam::Optional(TEXT("generateTrajectory"), EType::Boolean, TEXT("Self-generate the trajectory (default true)")),
		MCPParam::Optional(TEXT("trajectoryHistoryCount"), EType::Number, TEXT("Generated trajectory history samples")),
		MCPParam::Optional(TEXT("trajectoryPredictionCount"), EType::Number, TEXT("Generated trajectory prediction samples")),
		MCPParam::Optional(TEXT("insertBeforeOutput"), EType::Boolean, TEXT("Splice into the pose chain feeding the Output Pose (default true)")),
	});
	Registry.RegisterHandler(TEXT("set_motion_matching_chooser"), &SetMotionMatchingChooser, {
		AssetPath(TEXT("AnimBlueprint asset path")),
		MCPParam::Required(TEXT("chooserPath"), EType::String, TEXT("ChooserTable that selects the database")).Alias(TEXT("table")),
		MCPParam::Optional(TEXT("graphName"), EType::String, TEXT("Graph holding the Motion Matching node (default AnimGraph)")),
		MCPParam::Optional(TEXT("contextSource"), EType::String, TEXT("What the chooser reads its columns from: self (default, the anim instance) | pawn (the owning pawn)")),
	});

	// #713 - distance-matching graph authoring
	Registry.RegisterHandler(TEXT("add_sequence_evaluator"), &AddSequenceEvaluator, {
		AssetPath(TEXT("AnimBlueprint asset path")),
		MCPParam::Optional(TEXT("sequencePath"), EType::String, TEXT("AnimSequence to evaluate")),
		MCPParam::Optional(TEXT("graphName"), EType::String, TEXT("AnimGraph (default) or a state's name for its inner graph")),
		MCPParam::Optional(TEXT("explicitTime"), EType::Number, TEXT("Initial ExplicitTime")),
		MCPParam::Optional(TEXT("shouldLoop"), EType::Boolean, TEXT("bShouldLoop")),
		MCPParam::Optional(TEXT("teleportToExplicitTime"), EType::Boolean, TEXT("bTeleportToExplicitTime (default false, so time advances and root motion extracts)")),
		MCPParam::Optional(TEXT("connectToOutput"), EType::Boolean, TEXT("Wire the node to the graph's result pose (default true)")),
	});
	Registry.RegisterHandler(TEXT("bind_anim_node_function"), &BindAnimNodeFunction, {
		AssetPath(TEXT("AnimBlueprint asset path")),
		MCPParam::Required(TEXT("nodeGuid"), EType::String, TEXT("Anim graph node to bind, from add_sequence_evaluator or an add_*_node action")).Alias(TEXT("nodeId")),
		MCPParam::Required(TEXT("functionName"), EType::String, TEXT("Existing thread-safe anim-node function on the AnimBlueprint")).Alias(TEXT("function")),
		MCPParam::Optional(TEXT("graphName"), EType::String, TEXT("Graph holding the node (default AnimGraph)")),
		MCPParam::Optional(TEXT("binding"), EType::String, TEXT("update (default) | becomeRelevant | initialUpdate")),
	});

	// #419/#420 - live-actor skeletal reads + rebind + preview (moved from Level)
	auto ActorLabel = []()
	{
		return MCPSharedParam::ActorLabel();
	};
	auto ActorPath = []()
	{
		return MCPSharedParam::ActorPath();
	};
	auto ComponentName = []()
	{
		return MCPParam::Optional(TEXT("componentName"), EType::String, TEXT("SkeletalMeshComponent to read (default CharacterMesh0, then Mesh, then the first one)"));
	};
	auto WorldScope = []()
	{
		return MCPSharedParam::World().Describe(TEXT("auto (default, prefers PIE) | pie | game | editor"));
	};
	Registry.RegisterHandler(TEXT("get_bone_transform"), &GetBoneTransform, {
		ActorLabel(),
		ActorPath(),
		MCPParam::Required(TEXT("boneName"), EType::String, TEXT("Bone or socket to read")),
		ComponentName(),
		WorldScope(),
		MCPParam::Optional(TEXT("space"), EType::String, TEXT("world (default) | component | local")),
	});
	Registry.RegisterHandler(TEXT("list_bones"), &ListBones, {
		ActorLabel(),
		ActorPath(),
		ComponentName(),
		WorldScope(),
		Cursor(),
		Limit(TEXT("Bones per page (default 200, max 5000)")),
	});
	Registry.RegisterHandler(TEXT("rebind_leader_pose"), &RebindLeaderPose, {
		ActorLabel(),
		ActorPath(),
		MCPParam::Optional(TEXT("bodyComponent"), EType::String, TEXT("Body component every other one follows (default CharacterMesh0, then Mesh)")),
	});
	Registry.RegisterHandler(TEXT("preview_animation"), &PreviewAnimation, {
		ActorLabel(),
		ActorPath(),
		MCPParam::Optional(TEXT("enabled"), EType::Boolean, TEXT("Tick animation in the editor (default true)")),
	});
	Registry.RegisterHandler(TEXT("set_live_post_process_anim_blueprint"), &SetLivePostProcessAnimBlueprint, {
		ActorLabel(),
		ActorPath(),
		MCPParam::Optional(TEXT("animBlueprintClassPath"), EType::String, TEXT("AnimBlueprintGeneratedClass object path, e.g. /Game/Animations/ABP_Name.ABP_Name_C, not the AnimBlueprint asset path")),
		MCPParam::Optional(TEXT("clear"), EType::Boolean, TEXT("Clear the transient override and fall back to the skeletal mesh asset's post-process AnimBP")),
		ComponentName(),
		WorldScope(),
	});

	// #922/#923/#926 - evaluated pose reads (live component, and asset sampling)
	Registry.RegisterHandler(TEXT("get_live_bone_transforms"), &GetLiveBoneTransforms, {
		ActorLabel(),
		ActorPath(),
		ComponentName(),
		MCPParam::Optional(TEXT("boneNames"), EType::Array, TEXT("Bones to read (default every bone, max 1000)")).Items(EType::String),
		MCPParam::Optional(TEXT("space"), EType::String, TEXT("world (default) | component | local")),
		WorldScope(),
	});
	auto BlendPosition = []()
	{
		return MCPParam::Optional(TEXT("blendPosition"), EType::Object, TEXT("BlendSpace blend input, in the blendspace's own axis units (BlendSpace only)")).WithFields({
			MCPParam::OptionalField(TEXT("x"), EType::Number, TEXT("First axis value (default 0)")),
			MCPParam::OptionalField(TEXT("y"), EType::Number, TEXT("Second axis value (default 0)")),
			MCPParam::OptionalField(TEXT("z"), EType::Number, TEXT("Third axis value (default 0)")),
		});
	};
	auto PoseFrames = []()
	{
		return MCPParam::Optional(TEXT("frames"), EType::Array, TEXT("Frames to sample; pass this or times, not both (default every sampled key)")).Items(EType::Number);
	};
	auto PoseTimes = []()
	{
		return MCPParam::Optional(TEXT("times"), EType::Array, TEXT("Sample times in seconds; pass this or frames, not both")).Items(EType::Number);
	};
	auto PoseMesh = []()
	{
		return MCPParam::Optional(TEXT("skeletalMeshPath"), EType::String, TEXT("Evaluate with this SkeletalMesh's proportions"));
	};
	Registry.RegisterHandler(TEXT("sample_pose"), &SamplePose, {
		AssetPath(TEXT("AnimSequence or BlendSpace asset path; a montage is refused")),
		MCPParam::Optional(TEXT("boneNames"), EType::Array, TEXT("Bones to return (default every bone)")).Items(EType::String),
		PoseFrames(),
		PoseTimes(),
		MCPParam::Optional(TEXT("space"), EType::String, TEXT("component (default) | local | world, which resolves to component on an asset")),
		PoseMesh(),
		MCPParam::Optional(TEXT("incorporateRootMotion"), EType::Boolean, TEXT("Fold the clip's root motion into the pose (default true)")),
		BlendPosition(),
		MCPParam::Optional(TEXT("rotationFormat"), EType::String, TEXT("euler (default) | quaternion | both, which adds rotationQuat")),
	});
	Registry.RegisterHandler(TEXT("measure_natural_speed"), &MeasureNaturalSpeed, {
		AssetPath(TEXT("AnimSequence or BlendSpace asset path")),
		MCPParam::Required(TEXT("footBones"), EType::Array, TEXT("Foot bones to track, e.g. [foot_l, foot_r]")).Items(EType::String),
		MCPParam::Optional(TEXT("contactThreshold"), EType::Number, TEXT("Height in cm below which a foot counts as planted (default derived from the clip's lowest foot height)")),
		PoseMesh(),
		PoseFrames(),
		PoseTimes(),
		BlendPosition(),
	});

	// Authoring depth (AnimationHandlers_RemovalAndNotifies.cpp): the entry wiring that made
	// state machines run, the five removals whose adds documented their own
	// missing inverse, windowed notifies, and sync markers.
	Registry.RegisterHandler(TEXT("set_state_machine_entry"), &SetStateMachineEntry, {
		AssetPath(TEXT("AnimBlueprint asset path")),
		StateMachineName(),
		MCPParam::Optional(TEXT("stateName"), EType::String, TEXT("State the entry points at; omitted or empty clears the link")),
	});
	Registry.RegisterHandler(TEXT("remove_state"), &RemoveState, {
		AssetPath(TEXT("AnimBlueprint asset path")),
		StateMachineName(),
		MCPParam::Required(TEXT("stateName"), EType::String, TEXT("State to remove, with every transition that touches it")),
	});
	Registry.RegisterHandler(TEXT("remove_transition"), &RemoveTransition, {
		AssetPath(TEXT("AnimBlueprint asset path")),
		StateMachineName(),
		MCPParam::Optional(TEXT("transitionGuid"), EType::String, TEXT("Transition to remove, from add_transition or read_state_machine")),
		MCPParam::Optional(TEXT("fromState"), EType::String, TEXT("With toState, removes every transition between the two")),
		MCPParam::Optional(TEXT("toState"), EType::String, TEXT("With fromState, removes every transition between the two")),
	});
	Registry.RegisterHandler(TEXT("remove_state_machine"), &RemoveStateMachine, {
		AssetPath(TEXT("AnimBlueprint asset path")),
		StateMachineName(),
	});
	Registry.RegisterHandler(TEXT("remove_montage_section"), &RemoveMontageSection, {
		AssetPath(TEXT("AnimMontage asset path")),
		MCPParam::Required(TEXT("sectionName"), EType::String, TEXT("Composite section to remove")),
	});
	Registry.RegisterHandler(TEXT("remove_anim_curve"), &RemoveAnimCurve, {
		AssetPath(TEXT("AnimSequence asset path")),
		MCPParam::Required(TEXT("curveName"), EType::String, TEXT("Float curve to remove")),
	});
	Registry.RegisterHandler(TEXT("add_anim_notify_state"), &AddNotifyState, {
		AssetPath(TEXT("AnimSequence or AnimMontage asset path")),
		MCPParam::Required(TEXT("notifyName"), EType::String, TEXT("Notify name")),
		MCPParam::Required(TEXT("notifyStateClass"), EType::String, TEXT("UAnimNotifyState subclass: a class name, a bare suffix such as TimedParticleEffect, or a full path")),
		MCPParam::Required(TEXT("triggerTime"), EType::Number, TEXT("Window start in seconds")),
		MCPParam::Required(TEXT("duration"), EType::Number, TEXT("Window length in seconds, greater than 0")),
		MCPParam::Optional(TEXT("notifyProperties"), EType::Object, TEXT("EditAnywhere fields to set on the spawned notify state object, validated against the class first")),
		MCPParam::Optional(TEXT("branchingPoint"), EType::Boolean, TEXT("On a montage, tick the window as a branching point")),
	});
	Registry.RegisterHandler(TEXT("remove_anim_notify_state"), &RemoveNotifyState, {
		AssetPath(TEXT("AnimSequence or AnimMontage asset path")),
		MCPParam::Optional(TEXT("notifyName"), EType::String, TEXT("Notify name to match")),
		MCPParam::Optional(TEXT("notifyStateClass"), EType::String, TEXT("Notify state class to match. Pass at least one of notifyName and notifyStateClass; both filters apply together")),
	});
	Registry.RegisterHandler(TEXT("set_sync_markers"), &SetSyncMarkers, {
		AssetPath(TEXT("AnimSequence asset path")),
		MCPParam::Optional(TEXT("markers"), EType::Array, TEXT("Sync markers to author; with markerMode=replace an empty array clears them")).Items(EType::Object).WithFields({
			MCPParam::RequiredField(TEXT("name"), EType::String, TEXT("Marker name")),
			MCPParam::RequiredField(TEXT("time"), EType::Number, TEXT("Marker time in seconds, within the clip")),
		}),
		MCPParam::Optional(TEXT("removeMarkers"), EType::Array, TEXT("Marker names to drop, applied after markers")).Items(EType::String),
		MCPParam::Optional(TEXT("markerMode"), EType::String, TEXT("replace (default: markers becomes the whole list) | merge (add or move only the named markers)")),
	}, MCPSpec::AtLeastOne({ { TEXT("markers") }, { TEXT("removeMarkers") } }));
}

TSharedPtr<FJsonValue> FAnimationHandlers::ListAnimAssets(const TSharedPtr<FJsonObject>& Params)
{
	auto Result = MCPSuccess();

	bool bRecursive = OptionalBool(Params, TEXT("recursive"), true);
	const FString Directory = OptionalString(Params, TEXT("directory"));

	// T3: paged. Four class queries concatenated is the largest read on this
	// category, and it had no cap at all: a project with a few thousand
	// sequences answered every one of them in a single response.
	MCPPagination::FPageRequest Page;
	if (auto Err = MCPPagination::ReadPageRequest(
			Params,
			FString::Printf(TEXT("list_anim_assets|directory=%s|recursive=%d"), *Directory, bRecursive ? 1 : 0),
			/*DefaultLimit*/ 200, /*MaxLimit*/ 5000, Page))
	{
		return Err;
	}

	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();

	// Asset class names to search for
	TArray<FTopLevelAssetPath> ClassPaths;
	ClassPaths.Add(FTopLevelAssetPath(TEXT("/Script/Engine"), TEXT("AnimSequence")));
	ClassPaths.Add(FTopLevelAssetPath(TEXT("/Script/Engine"), TEXT("AnimMontage")));
	ClassPaths.Add(FTopLevelAssetPath(TEXT("/Script/Engine"), TEXT("AnimBlueprint")));
	ClassPaths.Add(FTopLevelAssetPath(TEXT("/Script/Engine"), TEXT("BlendSpace")));

	TArray<MCPPagination::FPageRow> Rows;

	for (const FTopLevelAssetPath& ClassPath : ClassPaths)
	{
		TArray<FAssetData> AssetDataList;
		AssetRegistry.GetAssetsByClass(ClassPath, AssetDataList, bRecursive);

		for (const FAssetData& AssetData : AssetDataList)
		{
			const FString ObjectPath = AssetData.GetObjectPathString();
			// `directory` has been advertised on this action all along and was
			// never read, so a caller scoping to one folder got the whole
			// project back and no sign that the scope had been dropped.
			if (!Directory.IsEmpty() && !ObjectPath.StartsWith(Directory)) continue;

			TSharedPtr<FJsonObject> AssetObj = MakeShared<FJsonObject>();
			AssetObj->SetStringField(TEXT("name"), AssetData.AssetName.ToString());
			AssetObj->SetStringField(TEXT("path"), ObjectPath);
			AssetObj->SetStringField(TEXT("class"), AssetData.AssetClassPath.GetAssetName().ToString());
			AssetObj->SetStringField(TEXT("packagePath"), AssetData.PackagePath.ToString());
			// The object path is the anchor: unique across the project, and the
			// one string that names this asset on a second enumeration.
			Rows.Add({ ObjectPath, MakeShared<FJsonValueObject>(AssetObj) });
		}
	}

	// Four separate registry queries concatenated, none of which promises an
	// order, so the whole set is sorted before paging. Without it the same page
	// can come back in a different order between two calls and the anchor would
	// report a change that is only the registry reshuffling.
	Rows.Sort([](const MCPPagination::FPageRow& A, const MCPPagination::FPageRow& B)
		{ return A.Id < B.Id; });

	if (!Directory.IsEmpty()) Result->SetStringField(TEXT("directory"), Directory);
	MCPPagination::EmitPage(Page, Rows, TEXT("assets"), Result);

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAnimationHandlers::ListSkeletalMeshes(const TSharedPtr<FJsonObject>& Params)
{
	auto Result = MCPSuccess();

	bool bRecursive = OptionalBool(Params, TEXT("recursive"), true);
	const FString Directory = OptionalString(Params, TEXT("directory"));

	// T3: paged. This is the action every animation workflow starts with, so
	// the uncapped list was answered on a project with a full character library
	// as one response holding every mesh in it.
	MCPPagination::FPageRequest Page;
	if (auto Err = MCPPagination::ReadPageRequest(
			Params,
			FString::Printf(TEXT("list_skeletal_meshes|directory=%s|recursive=%d"), *Directory, bRecursive ? 1 : 0),
			/*DefaultLimit*/ 200, /*MaxLimit*/ 5000, Page))
	{
		return Err;
	}

	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();

	TArray<FAssetData> AssetDataList;
	AssetRegistry.GetAssetsByClass(FTopLevelAssetPath(TEXT("/Script/Engine"), TEXT("SkeletalMesh")), AssetDataList, bRecursive);

	TArray<MCPPagination::FPageRow> Rows;
	for (const FAssetData& AssetData : AssetDataList)
	{
		const FString ObjectPath = AssetData.GetObjectPathString();
		// `directory` has been advertised on this action all along and was
		// never read, so a caller scoping to one folder got the whole project
		// back and no sign that the scope had been dropped.
		if (!Directory.IsEmpty() && !ObjectPath.StartsWith(Directory)) continue;

		TSharedPtr<FJsonObject> AssetObj = MakeShared<FJsonObject>();
		AssetObj->SetStringField(TEXT("name"), AssetData.AssetName.ToString());
		AssetObj->SetStringField(TEXT("path"), ObjectPath);
		AssetObj->SetStringField(TEXT("packagePath"), AssetData.PackagePath.ToString());
		// The object path is the anchor: unique, and the same string on a
		// second enumeration.
		Rows.Add({ ObjectPath, MakeShared<FJsonValueObject>(AssetObj) });
	}

	// The asset registry does not promise an enumeration order, so the rows are
	// sorted before paging. A cursor over an unordered enumeration is not
	// resumable: its anchor would land somewhere different every call.
	Rows.Sort([](const MCPPagination::FPageRow& A, const MCPPagination::FPageRow& B)
		{ return A.Id < B.Id; });

	if (!Directory.IsEmpty()) Result->SetStringField(TEXT("directory"), Directory);
	MCPPagination::EmitPage(Page, Rows, TEXT("assets"), Result);

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAnimationHandlers::GetSkeletonInfo(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	UObject* LoadedAsset = MCPLoadAssetObject(AssetPath);
	USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(LoadedAsset);
	USkeleton* Skeleton = SkeletalMesh ? SkeletalMesh->GetSkeleton() : Cast<USkeleton>(LoadedAsset);
	if (!SkeletalMesh && !Skeleton)
	{
		return LoadedAsset
			? MCPAssetWrongTypeError(AssetPath, LoadedAsset, TEXT("SkeletalMesh or Skeleton"))
			: MCPAssetNotFoundError(AssetPath);
	}
	if (!Skeleton)
	{
		return MCPError(TEXT("SkeletalMesh has no Skeleton"));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("skeletonPath"), Skeleton->GetPathName());
	if (SkeletalMesh) Result->SetStringField(TEXT("skeletalMeshPath"), SkeletalMesh->GetPathName());

	// Virtual bones and slot groups live on the skeleton and are not reachable
	// from Python, so they are read here (#1238).
	TArray<TSharedPtr<FJsonValue>> VirtualBones;
	for (const FVirtualBone& VB : Skeleton->GetVirtualBones())
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("name"), VB.VirtualBoneName.ToString());
		Obj->SetStringField(TEXT("sourceBone"), VB.SourceBoneName.ToString());
		Obj->SetStringField(TEXT("targetBone"), VB.TargetBoneName.ToString());
		VirtualBones.Add(MakeShared<FJsonValueObject>(Obj));
	}
	Result->SetArrayField(TEXT("virtualBones"), VirtualBones);
	TArray<TSharedPtr<FJsonValue>> SlotGroups;
	for (const FAnimSlotGroup& Group : Skeleton->GetSlotGroups())
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("name"), Group.GroupName.ToString());
		TArray<FString> Slots;
		for (const FName& Slot : Group.SlotNames) Slots.Add(Slot.ToString());
		Obj->SetArrayField(TEXT("slots"), MCPStringListToJson(Slots));
		SlotGroups.Add(MakeShared<FJsonValueObject>(Obj));
	}
	Result->SetArrayField(TEXT("slotGroups"), SlotGroups);

	const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
	TArray<TSharedPtr<FJsonValue>> BonesArray;
	for (int32 i = 0; i < RefSkeleton.GetNum(); ++i)
	{
		TSharedPtr<FJsonObject> BoneObj = MakeShared<FJsonObject>();
		BoneObj->SetStringField(TEXT("name"), RefSkeleton.GetBoneName(i).ToString());
		BoneObj->SetNumberField(TEXT("index"), i);
		BoneObj->SetNumberField(TEXT("parentIndex"), RefSkeleton.GetParentIndex(i));
		BonesArray.Add(MakeShared<FJsonValueObject>(BoneObj));
	}

	Result->SetStringField(TEXT("skeletonName"), Skeleton->GetName());
	Result->SetArrayField(TEXT("bones"), BonesArray);
	Result->SetNumberField(TEXT("boneCount"), BonesArray.Num());

	return MCPResult(Result);
}

namespace
{
// Factory idempotency must be stronger than USkeleton::IsCompatibleMesh. That
// API accepts compatible/additive skeletons, whereas replaying this create
// action is safe only when the factory output is exactly the mesh hierarchy.
bool HasExactReferenceSkeletonHierarchy(const USkeleton* Skeleton, const USkeletalMesh* SkeletalMesh)
{
	if (!Skeleton || !SkeletalMesh) return false;

	const FReferenceSkeleton& SkeletonReference = Skeleton->GetReferenceSkeleton();
	const FReferenceSkeleton& MeshReference = SkeletalMesh->GetRefSkeleton();
	if (SkeletonReference.GetNum() != MeshReference.GetNum()) return false;

	for (int32 BoneIndex = 0; BoneIndex < SkeletonReference.GetNum(); ++BoneIndex)
	{
		if (SkeletonReference.GetBoneName(BoneIndex) != MeshReference.GetBoneName(BoneIndex)
			|| SkeletonReference.GetParentIndex(BoneIndex) != MeshReference.GetParentIndex(BoneIndex))
		{
			return false;
		}
	}

	return true;
}
}

// create_skeleton - create an initialized USkeleton from a SkeletalMesh.
// USkeletonFactory is the engine's Create Skeleton asset implementation. Its
// factory path deliberately assigns the new skeleton to its target mesh, so
// this handler saves and reads back both assets rather than pretending this is
// an isolated create.
TSharedPtr<FJsonValue> FAnimationHandlers::CreateSkeleton(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	FString Name;
	TSharedPtr<FJsonValue> NameErr = RequireString(Params, TEXT("name"), Name);
	FString SkeletalMeshPath;
	TSharedPtr<FJsonValue> MeshErr = RequireString(Params, TEXT("skeletalMeshPath"), SkeletalMeshPath);
	FString PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game"));
	FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));
	if (NameErr) return NameErr;
	if (MeshErr) return MeshErr;

	Name.TrimStartAndEndInline();
	FText InvalidNameReason;
	const FName AssetName(*Name);
	if (AssetName.IsNone() || !AssetName.IsValidObjectName(InvalidNameReason))
	{
		return MCPError(FString::Printf(TEXT("Invalid skeleton name '%s': %s"), *Name, *InvalidNameReason.ToString()));
	}

	USkeletalMesh* SkeletalMesh = LoadAssetByPath<USkeletalMesh>(SkeletalMeshPath);
	if (!SkeletalMesh)
	{
		return MCPError(FString::Printf(TEXT("Failed to load SkeletalMesh at '%s'"), *SkeletalMeshPath));
	}

	PackagePath.TrimStartAndEndInline();
	while (PackagePath.EndsWith(TEXT("/"))) PackagePath.LeftChopInline(1);
	FText InvalidPackageReason;
	if (!FPackageName::IsValidLongPackageName(PackagePath, true, &InvalidPackageReason))
	{
		return MCPError(FString::Printf(TEXT("Invalid packagePath '%s': %s"), *PackagePath, *InvalidPackageReason.ToString()));
	}
	if (MCPIsProtectedAssetPath(PackagePath)) return MCPProtectedPathError(PackagePath);
	if (!FPackageName::IsValidLongPackageName(PackagePath + TEXT("/") + Name, true, &InvalidPackageReason))
	{
		return MCPError(FString::Printf(TEXT("Invalid skeleton destination '%s/%s': %s"), *PackagePath, *Name, *InvalidPackageReason.ToString()));
	}

	OnConflict.ToLowerInline();
	if (OnConflict != TEXT("skip") && OnConflict != TEXT("error"))
	{
		return MCPError(TEXT("onConflict must be 'skip' or 'error'"));
	}

	const FString DestinationPath = PackagePath + TEXT("/") + Name + TEXT(".") + Name;
	if (UObject* ExistingObject = LoadObject<UObject>(nullptr, *DestinationPath))
	{
		USkeleton* ExistingSkeleton = Cast<USkeleton>(ExistingObject);
		if (!ExistingSkeleton)
		{
			return MCPError(FString::Printf(TEXT("Skeleton destination '%s' is occupied by %s"), *DestinationPath, *ExistingObject->GetClass()->GetName()));
		}
		if (OnConflict == TEXT("error"))
		{
			return MCPError(FString::Printf(TEXT("Skeleton '%s' already exists"), *DestinationPath));
		}

		const bool bMeshAlreadyAssigned = SkeletalMesh->GetSkeleton() == ExistingSkeleton;
		const bool bExactReferenceHierarchy = HasExactReferenceSkeletonHierarchy(ExistingSkeleton, SkeletalMesh);
		if (!bMeshAlreadyAssigned || !bExactReferenceHierarchy)
		{
			return MCPError(FString::Printf(
				TEXT("Skeleton destination '%s' already exists but is not an idempotent result for mesh '%s' (meshAlreadyAssigned=%s, exactReferenceHierarchy=%s). Choose another destination or resolve the existing asset deliberately."),
				*DestinationPath,
				*SkeletalMesh->GetPathName(),
				bMeshAlreadyAssigned ? TEXT("true") : TEXT("false"),
				bExactReferenceHierarchy ? TEXT("true") : TEXT("false")));
		}

		auto Result = MCPSuccess();
		MCPSetExisted(Result);
		Result->SetStringField(TEXT("path"), ExistingSkeleton->GetPathName());
		Result->SetStringField(TEXT("sourceSkeletalMeshPath"), SkeletalMesh->GetPathName());
		Result->SetBoolField(TEXT("meshAssigned"), true);
		Result->SetBoolField(TEXT("exactReferenceHierarchy"), true);
		Result->SetNumberField(TEXT("boneCount"), ExistingSkeleton->GetReferenceSkeleton().GetNum());
		return MCPResult(Result);
	}

	if (auto Blocked = MCPAssetWriteBlockedError(SkeletalMesh, SkeletalMesh->GetPathName(), TEXT("create a skeleton from this skeletal mesh"))) return Blocked;

	// USkeletonFactory can mutate TargetSkeletalMesh before CreateAsset reports
	// an error, so capture this before constructing or invoking the factory.
	USkeleton* PreviousSkeleton = SkeletalMesh->GetSkeleton();
	auto RestoreMeshAndDeleteCreatedSkeleton = [&](USkeleton* CreatedSkeleton, const FString& FailureMessage) -> TSharedPtr<FJsonValue>
	{
		SkeletalMesh->SetSkeleton(PreviousSkeleton);
		SkeletalMesh->MarkPackageDirty();

		FString RestoreError;
		const bool bSourceRestored = SaveAssetPackageChecked(SkeletalMesh, RestoreError);
		const bool bSkeletonCleanupAttempted = bSourceRestored && CreatedSkeleton != nullptr;
		const bool bSkeletonDeleted = bSkeletonCleanupAttempted
			&& UEditorAssetLibrary::DeleteAsset(CreatedSkeleton->GetPathName());

		if (bSourceRestored && (!CreatedSkeleton || bSkeletonDeleted))
		{
			return MCPError(FString::Printf(
				TEXT("%s The source SkeletalMesh was restored and saved%s."),
				*FailureMessage,
				CreatedSkeleton ? TEXT("; the newly created Skeleton was deleted") : TEXT("")));
		}

		// A failed restore means the created skeleton might still be referenced by
		// the mesh, so never delete it speculatively. Expose enough state for a
		// caller to recover deterministically instead.
		auto Error = MakeShared<FJsonObject>();
		Error->SetBoolField(TEXT("success"), false);
		Error->SetStringField(TEXT("error"), FailureMessage);
		auto Recovery = MakeShared<FJsonObject>();
		Recovery->SetStringField(TEXT("sourceSkeletalMeshPath"), SkeletalMesh->GetPathName());
		if (PreviousSkeleton) Recovery->SetStringField(TEXT("previousSkeletonPath"), PreviousSkeleton->GetPathName());
		else Recovery->SetField(TEXT("previousSkeletonPath"), MakeShared<FJsonValueNull>());
		if (CreatedSkeleton) Recovery->SetStringField(TEXT("createdSkeletonPath"), CreatedSkeleton->GetPathName());
		else Recovery->SetField(TEXT("createdSkeletonPath"), MakeShared<FJsonValueNull>());
		Recovery->SetBoolField(TEXT("sourceSkeletalMeshRestored"), bSourceRestored);
		Recovery->SetStringField(TEXT("sourceSkeletalMeshRestoreError"), RestoreError);
		Recovery->SetBoolField(TEXT("skeletonCleanupAttempted"), bSkeletonCleanupAttempted);
		Recovery->SetBoolField(TEXT("skeletonDeleted"), bSkeletonDeleted);
		Recovery->SetStringField(TEXT("restoreMethod"), TEXT("set_asset_property"));
		Recovery->SetBoolField(TEXT("requiresManualRecovery"), true);
		Error->SetObjectField(TEXT("recovery"), Recovery);
		return MCPResult(Error);
	};

	USkeletonFactory* Factory = NewObject<USkeletonFactory>(GetTransientPackage());
	if (!Factory) return MCPError(TEXT("Failed to create USkeletonFactory"));
	Factory->TargetSkeletalMesh = SkeletalMesh;

	auto Created = MCPCreateAssetIdempotent<USkeleton>(Name, PackagePath, OnConflict, TEXT("USkeleton"), Factory);
	if (Created.EarlyReturn)
	{
		const TSharedPtr<FJsonObject> EarlyResult = Created.EarlyReturn->Type == EJson::Object
			? Created.EarlyReturn->AsObject()
			: nullptr;
		if (EarlyResult.IsValid() && EarlyResult->HasTypedField<EJson::Boolean>(TEXT("success"))
			&& EarlyResult->GetBoolField(TEXT("success")))
		{
			// A late idempotency probe can still race the first probe. AssetTools
			// was not invoked in this branch, so it cannot have changed the mesh.
			return Created.EarlyReturn;
		}

		// FactoryCreateNew may have cleared/changed the target mesh even if the
		// asset-tools wrapper reports a failure. The recovery helper restores the
		// mesh before it attempts to clean up a partial destination asset.
		USkeleton* PartialSkeleton = LoadObject<USkeleton>(nullptr, *DestinationPath);
		return RestoreMeshAndDeleteCreatedSkeleton(PartialSkeleton, TEXT("USkeletonFactory failed to create the Skeleton"));
	}
	USkeleton* Skeleton = Created.Asset;
	if (SkeletalMesh->GetSkeleton() != Skeleton)
	{
		return RestoreMeshAndDeleteCreatedSkeleton(Skeleton, TEXT("USkeletonFactory created a skeleton but did not assign it to the source SkeletalMesh"));
	}

	FString SaveError;
	if (!SaveAssetPackageChecked(Skeleton, SaveError))
	{
		return RestoreMeshAndDeleteCreatedSkeleton(Skeleton,
			FString::Printf(TEXT("Created skeleton '%s' but could not save it: %s."), *Skeleton->GetPathName(), *SaveError));
	}
	if (!SaveAssetPackageChecked(SkeletalMesh, SaveError))
	{
		return RestoreMeshAndDeleteCreatedSkeleton(Skeleton,
			FString::Printf(TEXT("Created skeleton '%s' but could not save source SkeletalMesh '%s': %s."),
				*Skeleton->GetPathName(), *SkeletalMesh->GetPathName(), *SaveError));
	}

	auto Result = MCPSuccess();
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("path"), Skeleton->GetPathName());
	Result->SetStringField(TEXT("sourceSkeletalMeshPath"), SkeletalMesh->GetPathName());
	if (PreviousSkeleton) Result->SetStringField(TEXT("previousSkeletonPath"), PreviousSkeleton->GetPathName());
	else Result->SetField(TEXT("previousSkeletonPath"), MakeShared<FJsonValueNull>());
	Result->SetBoolField(TEXT("meshAssigned"), SkeletalMesh->GetSkeleton() == Skeleton);
	Result->SetBoolField(TEXT("exactReferenceHierarchy"), HasExactReferenceSkeletonHierarchy(Skeleton, SkeletalMesh));
	Result->SetNumberField(TEXT("boneCount"), Skeleton->GetReferenceSkeleton().GetNum());
	Result->SetNumberField(TEXT("sourceMeshBoneCount"), SkeletalMesh->GetRefSkeleton().GetNum());
	Result->SetBoolField(TEXT("skeletonSaved"), true);
	Result->SetBoolField(TEXT("sourceSkeletalMeshSaved"), true);

	TSharedPtr<FJsonObject> Rollback = MakeShared<FJsonObject>();
	Rollback->SetStringField(TEXT("assetPath"), SkeletalMesh->GetPathName());
	Rollback->SetStringField(TEXT("propertyName"), TEXT("Skeleton"));
	if (PreviousSkeleton) Rollback->SetStringField(TEXT("value"), PreviousSkeleton->GetPathName());
	else Rollback->SetField(TEXT("value"), MakeShared<FJsonValueNull>());
	Rollback->SetBoolField(TEXT("save"), true);
	MCPSetRollback(Result, TEXT("set_asset_property"), Rollback);
	Result->SetBoolField(TEXT("rollbackLossy"), true);
	Result->SetStringField(TEXT("rollbackNote"), TEXT("The rollback restores the source mesh's previous Skeleton reference but intentionally does not delete the newly created Skeleton. Delete that asset only after confirming no other asset references it."));
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAnimationHandlers::ListSockets(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	UObject* LoadedAsset = MCPLoadAssetObject(AssetPath);
	USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(LoadedAsset);
	if (!SkeletalMesh)
	{
		return MCPError(FString::Printf(TEXT("Failed to load SkeletalMesh at '%s'"), *AssetPath));
	}

	USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
	if (!Skeleton)
	{
		return MCPError(TEXT("SkeletalMesh has no Skeleton"));
	}

	auto Result = MCPSuccess();

	TArray<TSharedPtr<FJsonValue>> SocketsArray;
	auto AppendSocket = [&SocketsArray](const USkeletalMeshSocket* Socket, const TCHAR* Source)
	{
		if (!Socket) return;

		TSharedPtr<FJsonObject> SocketObj = MakeShared<FJsonObject>();
		SocketObj->SetStringField(TEXT("name"), Socket->SocketName.ToString());
		SocketObj->SetStringField(TEXT("boneName"), Socket->BoneName.ToString());
		SocketObj->SetStringField(TEXT("source"), Source);

		TSharedPtr<FJsonObject> LocationObj = MakeShared<FJsonObject>();
		LocationObj->SetNumberField(TEXT("x"), Socket->RelativeLocation.X);
		LocationObj->SetNumberField(TEXT("y"), Socket->RelativeLocation.Y);
		LocationObj->SetNumberField(TEXT("z"), Socket->RelativeLocation.Z);
		SocketObj->SetObjectField(TEXT("relativeLocation"), LocationObj);

		TSharedPtr<FJsonObject> RotationObj = MakeShared<FJsonObject>();
		RotationObj->SetNumberField(TEXT("pitch"), Socket->RelativeRotation.Pitch);
		RotationObj->SetNumberField(TEXT("yaw"), Socket->RelativeRotation.Yaw);
		RotationObj->SetNumberField(TEXT("roll"), Socket->RelativeRotation.Roll);
		SocketObj->SetObjectField(TEXT("relativeRotation"), RotationObj);

		TSharedPtr<FJsonObject> ScaleObj = MakeShared<FJsonObject>();
		ScaleObj->SetNumberField(TEXT("x"), Socket->RelativeScale.X);
		ScaleObj->SetNumberField(TEXT("y"), Socket->RelativeScale.Y);
		ScaleObj->SetNumberField(TEXT("z"), Socket->RelativeScale.Z);
		SocketObj->SetObjectField(TEXT("relativeScale"), ScaleObj);

		SocketsArray.Add(MakeShared<FJsonValueObject>(SocketObj));
	};

	for (const USkeletalMeshSocket* Socket : SkeletalMesh->GetMeshOnlySocketList())
	{
		AppendSocket(Socket, TEXT("mesh"));
	}

	for (const USkeletalMeshSocket* Socket : Skeleton->Sockets)
	{
		AppendSocket(Socket, TEXT("skeleton"));
	}

	Result->SetArrayField(TEXT("sockets"), SocketsArray);
	Result->SetNumberField(TEXT("count"), SocketsArray.Num());

	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAnimationHandlers::GetPhysicsAssetInfo(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	UObject* LoadedAsset = MCPLoadAssetObject(AssetPath);
	USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(LoadedAsset);
	if (!SkeletalMesh)
	{
		return MCPError(FString::Printf(TEXT("Failed to load SkeletalMesh at '%s'"), *AssetPath));
	}

	UPhysicsAsset* PhysicsAsset = SkeletalMesh->GetPhysicsAsset();
	if (!PhysicsAsset)
	{
		return MCPError(TEXT("SkeletalMesh has no PhysicsAsset"));
	}

	auto Result = MCPSuccess();

	Result->SetStringField(TEXT("physicsAssetName"), PhysicsAsset->GetName());
	Result->SetStringField(TEXT("physicsAssetPath"), PhysicsAsset->GetPathName());
	Result->SetNumberField(TEXT("bodyCount"), PhysicsAsset->SkeletalBodySetups.Num());

	TArray<TSharedPtr<FJsonValue>> BodiesArray;
	for (const TObjectPtr<USkeletalBodySetup>& BodySetup : PhysicsAsset->SkeletalBodySetups)
	{
		if (!BodySetup) continue;

		TSharedPtr<FJsonObject> BodyObj = MakeShared<FJsonObject>();
		BodyObj->SetStringField(TEXT("boneName"), BodySetup->BoneName.ToString());
		BodiesArray.Add(MakeShared<FJsonValueObject>(BodyObj));
	}

	Result->SetArrayField(TEXT("bodies"), BodiesArray);

	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// get_physics_asset_constraints
//
// Diagnosing a contorted ragdoll needs the angular motion types and limit
// degrees of every constraint. get_physics_asset_info lists only body bone
// names and asset(read_properties) shows ConstraintSetup as opaque object
// paths, so this reads each template's default instance in full.
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAnimationHandlers::GetPhysicsAssetConstraints(const TSharedPtr<FJsonObject>& Params)
{
	// Every parameter is read before anything can fail (#1057).
	const FName BoneFilter(*OptionalString(Params, TEXT("boneName")));
	const int32 Limit = OptionalInt(Params, TEXT("limit"), 0);
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	if (Limit < 0)
	{
		return MCPError(TEXT("limit must be 0 (no cap) or a positive integer"));
	}

	// The PhysicsAsset path is the natural key. A SkeletalMesh path is accepted
	// too, because that is what get_physics_asset_info takes and what a caller
	// usually has in hand.
	UObject* LoadedAsset = MCPLoadAssetObject(AssetPath);
	UPhysicsAsset* PhysicsAsset = Cast<UPhysicsAsset>(LoadedAsset);
	FString SkeletalMeshPath;
	if (const USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(LoadedAsset))
	{
		PhysicsAsset = SkeletalMesh->GetPhysicsAsset();
		if (!PhysicsAsset)
		{
			return MCPError(TEXT("SkeletalMesh has no PhysicsAsset"));
		}
		SkeletalMeshPath = SkeletalMesh->GetPathName();
	}
	if (!PhysicsAsset)
	{
		return LoadedAsset
			? MCPAssetWrongTypeError(AssetPath, LoadedAsset, TEXT("PhysicsAsset or SkeletalMesh"))
			: MCPAssetNotFoundError(AssetPath);
	}

	auto AngularMotion = [](EAngularConstraintMotion Motion) -> const TCHAR*
	{
		switch (Motion)
		{
		case EAngularConstraintMotion::ACM_Free: return TEXT("Free");
		case EAngularConstraintMotion::ACM_Limited: return TEXT("Limited");
		default: return TEXT("Locked");
		}
	};
	auto LinearMotion = [](ELinearConstraintMotion Motion) -> const TCHAR*
	{
		switch (Motion)
		{
		case ELinearConstraintMotion::LCM_Free: return TEXT("Free");
		case ELinearConstraintMotion::LCM_Limited: return TEXT("Limited");
		default: return TEXT("Locked");
		}
	};
	// The soft-limit block every one of the three limit structs shares.
	auto LimitObject = [](const FConstraintBaseParams& LimitParams)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetBoolField(TEXT("soft"), LimitParams.bSoftConstraint);
		Obj->SetNumberField(TEXT("stiffness"), LimitParams.Stiffness);
		Obj->SetNumberField(TEXT("damping"), LimitParams.Damping);
		Obj->SetNumberField(TEXT("restitution"), LimitParams.Restitution);
		Obj->SetNumberField(TEXT("contactDistance"), LimitParams.ContactDistance);
		return Obj;
	};
	// Frame1 is expressed in bone1's (the child body's) space, Frame2 in bone2's.
	auto FrameObject = [](const FConstraintInstance& Instance, EConstraintFrame::Type Frame, const FName& Bone)
	{
		const FTransform RefFrame = Instance.GetRefFrame(Frame);
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("bone"), Bone.ToString());
		Obj->SetObjectField(TEXT("position"), MCPVec3ToJsonObject(RefFrame.GetLocation()));
		Obj->SetObjectField(TEXT("rotation"), MCPRotatorToJsonObject(RefFrame.Rotator()));
		return Obj;
	};

	TArray<TSharedPtr<FJsonValue>> ConstraintsArray;
	int32 Matched = 0;
	for (int32 Index = 0; Index < PhysicsAsset->ConstraintSetup.Num(); ++Index)
	{
		const UPhysicsConstraintTemplate* Constraint = PhysicsAsset->ConstraintSetup[Index];
		if (!Constraint) continue;

		const FConstraintInstance& Instance = Constraint->DefaultInstance;
		if (!BoneFilter.IsNone() && Instance.ConstraintBone1 != BoneFilter && Instance.ConstraintBone2 != BoneFilter)
		{
			continue;
		}
		++Matched;
		if (Limit > 0 && ConstraintsArray.Num() >= Limit) continue;

		const FConstraintProfileProperties& Profile = Instance.ProfileInstance;

		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("index"), Index);
		Row->SetStringField(TEXT("constraintName"), Instance.JointName.ToString());
		Row->SetStringField(TEXT("bone1"), Instance.ConstraintBone1.ToString());
		Row->SetStringField(TEXT("bone2"), Instance.ConstraintBone2.ToString());

		TSharedPtr<FJsonObject> Linear = LimitObject(Profile.LinearLimit);
		Linear->SetStringField(TEXT("xMotion"), LinearMotion(Profile.LinearLimit.XMotion));
		Linear->SetStringField(TEXT("yMotion"), LinearMotion(Profile.LinearLimit.YMotion));
		Linear->SetStringField(TEXT("zMotion"), LinearMotion(Profile.LinearLimit.ZMotion));
		Linear->SetNumberField(TEXT("limit"), Profile.LinearLimit.Limit);
		Row->SetObjectField(TEXT("linear"), Linear);

		TSharedPtr<FJsonObject> Swing = LimitObject(Profile.ConeLimit);
		Swing->SetStringField(TEXT("swing1Motion"), AngularMotion(Profile.ConeLimit.Swing1Motion));
		Swing->SetStringField(TEXT("swing2Motion"), AngularMotion(Profile.ConeLimit.Swing2Motion));
		Swing->SetNumberField(TEXT("swing1LimitDegrees"), Profile.ConeLimit.Swing1LimitDegrees);
		Swing->SetNumberField(TEXT("swing2LimitDegrees"), Profile.ConeLimit.Swing2LimitDegrees);
		Row->SetObjectField(TEXT("swing"), Swing);

		TSharedPtr<FJsonObject> Twist = LimitObject(Profile.TwistLimit);
		Twist->SetStringField(TEXT("twistMotion"), AngularMotion(Profile.TwistLimit.TwistMotion));
		Twist->SetNumberField(TEXT("twistLimitDegrees"), Profile.TwistLimit.TwistLimitDegrees);
		Row->SetObjectField(TEXT("twist"), Twist);

		TSharedPtr<FJsonObject> LinearDrive = MakeShared<FJsonObject>();
		LinearDrive->SetBoolField(TEXT("positionDriveEnabled"), Profile.LinearDrive.IsPositionDriveEnabled());
		LinearDrive->SetBoolField(TEXT("velocityDriveEnabled"), Profile.LinearDrive.IsVelocityDriveEnabled());
		Row->SetObjectField(TEXT("linearDrive"), LinearDrive);

		TSharedPtr<FJsonObject> AngularDrive = MakeShared<FJsonObject>();
		AngularDrive->SetBoolField(TEXT("orientationDriveEnabled"), Profile.AngularDrive.IsOrientationDriveEnabled());
		AngularDrive->SetBoolField(TEXT("velocityDriveEnabled"), Profile.AngularDrive.IsVelocityDriveEnabled());
		AngularDrive->SetStringField(TEXT("mode"),
			Profile.AngularDrive.AngularDriveMode == EAngularDriveMode::SLERP ? TEXT("SLERP") : TEXT("TwistAndSwing"));
		Row->SetObjectField(TEXT("angularDrive"), AngularDrive);

		Row->SetBoolField(TEXT("parentDominates"), Profile.bParentDominates);
		Row->SetBoolField(TEXT("disableCollision"), Profile.bDisableCollision);
		Row->SetBoolField(TEXT("enableProjection"), Profile.bEnableProjection);

		Row->SetObjectField(TEXT("frame1"), FrameObject(Instance, EConstraintFrame::Frame1, Instance.ConstraintBone1));
		Row->SetObjectField(TEXT("frame2"), FrameObject(Instance, EConstraintFrame::Frame2, Instance.ConstraintBone2));

		ConstraintsArray.Add(MakeShared<FJsonValueObject>(Row));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("physicsAssetName"), PhysicsAsset->GetName());
	Result->SetStringField(TEXT("physicsAssetPath"), PhysicsAsset->GetPathName());
	if (!SkeletalMeshPath.IsEmpty())
	{
		Result->SetStringField(TEXT("skeletalMeshPath"), SkeletalMeshPath);
	}
	// The soft path, not GetPreviewMesh(): reading a constraint table should not
	// pull a skeletal mesh into memory.
	Result->SetStringField(TEXT("previewSkeletalMeshPath"), PhysicsAsset->PreviewSkeletalMesh.ToSoftObjectPath().ToString());
	Result->SetNumberField(TEXT("bodyCount"), PhysicsAsset->SkeletalBodySetups.Num());
	Result->SetNumberField(TEXT("constraintCount"), PhysicsAsset->ConstraintSetup.Num());
	Result->SetArrayField(TEXT("constraints"), ConstraintsArray);
	Result->SetNumberField(TEXT("count"), ConstraintsArray.Num());
	Result->SetNumberField(TEXT("total"), Matched);
	Result->SetBoolField(TEXT("truncated"), ConstraintsArray.Num() < Matched);

	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// Physics asset writes (#1554)
//
// A constraint template saves its hidden DefaultProfile over the
// ProfileInstance the editor panel shows, so every limit write ends with
// UpdateProfileInstance or it does not survive a save.
// ---------------------------------------------------------------------------
namespace MCPPhysicsAssetEdit
{
	/** The PhysicsAsset at Path, or the one assigned to the SkeletalMesh there. */
	TSharedPtr<FJsonValue> Resolve(const FString& Path, UPhysicsAsset*& OutAsset)
	{
		OutAsset = nullptr;
		UObject* Loaded = MCPLoadAssetObject(Path);
		if (const USkeletalMesh* Mesh = Cast<USkeletalMesh>(Loaded))
		{
			OutAsset = Mesh->GetPhysicsAsset();
			return OutAsset ? nullptr : MCPError(TEXT("SkeletalMesh has no PhysicsAsset"));
		}
		OutAsset = Cast<UPhysicsAsset>(Loaded);
		if (OutAsset) return nullptr;
		return Loaded
			? MCPAssetWrongTypeError(Path, Loaded, TEXT("PhysicsAsset or SkeletalMesh"))
			: MCPAssetNotFoundError(Path);
	}

	bool ParseMotion(const FString& Text, EAngularConstraintMotion& Out)
	{
		if (Text.Equals(TEXT("Free"), ESearchCase::IgnoreCase)) { Out = EAngularConstraintMotion::ACM_Free; return true; }
		if (Text.Equals(TEXT("Limited"), ESearchCase::IgnoreCase)) { Out = EAngularConstraintMotion::ACM_Limited; return true; }
		if (Text.Equals(TEXT("Locked"), ESearchCase::IgnoreCase)) { Out = EAngularConstraintMotion::ACM_Locked; return true; }
		return false;
	}

	const TCHAR* MotionName(EAngularConstraintMotion Motion)
	{
		switch (Motion)
		{
		case EAngularConstraintMotion::ACM_Free: return TEXT("Free");
		case EAngularConstraintMotion::ACM_Limited: return TEXT("Limited");
		default: return TEXT("Locked");
		}
	}

	/** One set of limit values; an unset field leaves the constraint alone. */
	struct FLimitEdit
	{
		TOptional<EAngularConstraintMotion> Swing1Motion, Swing2Motion, TwistMotion;
		TOptional<float> Swing1Degrees, Swing2Degrees, TwistDegrees;
		TOptional<bool> SwingSoft, TwistSoft;

		bool IsEmpty() const
		{
			return !Swing1Motion.IsSet() && !Swing2Motion.IsSet() && !TwistMotion.IsSet()
				&& !Swing1Degrees.IsSet() && !Swing2Degrees.IsSet() && !TwistDegrees.IsSet()
				&& !SwingSoft.IsSet() && !TwistSoft.IsSet();
		}
	};

	/** Reads the limit keys off Obj. Returns an error message, empty on success. */
	FString ParseLimitEdit(const TSharedPtr<FJsonObject>& Obj, const FString& Where, FLimitEdit& Out)
	{
		auto Motion = [&Obj, &Where](const TCHAR* Key, TOptional<EAngularConstraintMotion>& Field) -> FString
		{
			if (!HasParam(Obj, Key)) return FString();
			EAngularConstraintMotion Parsed;
			const FString Text = OptionalString(Obj, Key);
			if (!ParseMotion(Text, Parsed))
			{
				return FString::Printf(TEXT("%s%s is '%s'; use Free, Limited or Locked"), *Where, Key, *Text);
			}
			Field = Parsed;
			return FString();
		};
		auto Degrees = [&Obj, &Where](const TCHAR* Key, TOptional<float>& Field) -> FString
		{
			if (!HasParam(Obj, Key)) return FString();
			const double Value = OptionalNumber(Obj, Key, -1.0);
			if (Value < 0.0 || Value > 180.0)
			{
				return FString::Printf(TEXT("%s%s must be a number from 0 to 180"), *Where, Key);
			}
			Field = static_cast<float>(Value);
			return FString();
		};
		auto Soft = [&Obj](const TCHAR* Key, TOptional<bool>& Field)
		{
			if (HasParam(Obj, Key)) Field = OptionalBool(Obj, Key);
		};

		FString Error = Motion(TEXT("swing1Motion"), Out.Swing1Motion);
		if (Error.IsEmpty()) Error = Motion(TEXT("swing2Motion"), Out.Swing2Motion);
		if (Error.IsEmpty()) Error = Motion(TEXT("twistMotion"), Out.TwistMotion);
		if (Error.IsEmpty()) Error = Degrees(TEXT("swing1LimitDegrees"), Out.Swing1Degrees);
		if (Error.IsEmpty()) Error = Degrees(TEXT("swing2LimitDegrees"), Out.Swing2Degrees);
		if (Error.IsEmpty()) Error = Degrees(TEXT("twistLimitDegrees"), Out.TwistDegrees);
		Soft(TEXT("swingSoft"), Out.SwingSoft);
		Soft(TEXT("twistSoft"), Out.TwistSoft);
		return Error;
	}

	/** The template whose joint name is Name, or null. */
	UPhysicsConstraintTemplate* FindConstraint(UPhysicsAsset* Asset, const FName& Name)
	{
		for (UPhysicsConstraintTemplate* Constraint : Asset->ConstraintSetup)
		{
			if (Constraint && Constraint->DefaultInstance.JointName == Name) return Constraint;
		}
		return nullptr;
	}

	/** The body whose bone is Name, or null. */
	USkeletalBodySetup* FindBody(UPhysicsAsset* Asset, const FName& Name)
	{
		for (USkeletalBodySetup* Body : Asset->SkeletalBodySetups)
		{
			if (Body && Body->BoneName == Name) return Body;
		}
		return nullptr;
	}

	/** Saves when asked and anything changed, and records the outcome on Result. */
	void SaveIfChanged(UPhysicsAsset* Asset, bool bSave, int32 ChangedCount, const TCHAR* What, const TSharedPtr<FJsonObject>& Result)
	{
		if (!bSave || ChangedCount == 0)
		{
			Result->SetBoolField(TEXT("saved"), false);
			return;
		}
		FString SaveError;
		const bool bSaved = SaveAssetPackageChecked(Asset, SaveError);
		Result->SetBoolField(TEXT("saved"), bSaved);
		if (!bSaved)
		{
			Result->SetBoolField(TEXT("success"), false);
			Result->SetStringField(TEXT("error"), FString::Printf(TEXT("The %s were written but the save failed: %s"), What, *SaveError));
		}
	}
}

// ---------------------------------------------------------------------------
// set_physics_asset_constraint_limits
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAnimationHandlers::SetPhysicsAssetConstraintLimits(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPPhysicsAssetEdit;

	// Every parameter is read before anything can fail (#1057).
	const TArray<TSharedPtr<FJsonValue>>* NamesArr = nullptr;
	MCPReadParamsAhead(Params, { TEXT("swing1Motion"), TEXT("swing2Motion"), TEXT("twistMotion"),
		TEXT("swing1LimitDegrees"), TEXT("swing2LimitDegrees"), TEXT("twistLimitDegrees") });
	const bool bHasNames = TryGetArrayParam(Params, TEXT("constraintNames"), NamesArr) && NamesArr;
	const TArray<TSharedPtr<FJsonValue>>* PerArr = nullptr;
	const bool bHasPer = TryGetArrayParam(Params, TEXT("constraints"), PerArr) && PerArr;
	const bool bSave = OptionalBool(Params, TEXT("save"), true);
	FLimitEdit Shared;
	const FString SharedError = ParseLimitEdit(Params, FString(), Shared);
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	if (!SharedError.IsEmpty()) return MCPError(SharedError);
	if (Shared.IsEmpty() && (!bHasPer || PerArr->Num() == 0))
	{
		return MCPError(TEXT("Nothing to write: pass at least one of swing1Motion, swing2Motion, twistMotion, swing1LimitDegrees, swing2LimitDegrees, twistLimitDegrees, swingSoft, twistSoft, or a non-empty constraints array"));
	}
	if (bHasNames && Shared.IsEmpty())
	{
		return MCPError(TEXT("constraintNames selects where the shared values go, but no shared value was given"));
	}

	UPhysicsAsset* PhysicsAsset = nullptr;
	if (auto Err = Resolve(AssetPath, PhysicsAsset)) return Err;

	// Resolve every target before the first write, so a typo changes nothing.
	TArray<TPair<UPhysicsConstraintTemplate*, FLimitEdit>> Edits;
	TArray<FString> Unknown;
	if (!Shared.IsEmpty())
	{
		if (bHasNames)
		{
			for (const FString& Name : JsonArrayToStringList(NamesArr))
			{
				if (UPhysicsConstraintTemplate* Found = FindConstraint(PhysicsAsset, FName(*Name))) Edits.Add({ Found, Shared });
				else Unknown.Add(Name);
			}
		}
		else
		{
			for (UPhysicsConstraintTemplate* Constraint : PhysicsAsset->ConstraintSetup)
			{
				if (Constraint) Edits.Add({ Constraint, Shared });
			}
		}
	}
	if (bHasPer)
	{
		for (int32 Index = 0; Index < PerArr->Num(); ++Index)
		{
			const TSharedPtr<FJsonObject>* EntryObj = nullptr;
			if (!(*PerArr)[Index].IsValid() || !(*PerArr)[Index]->TryGetObject(EntryObj) || !EntryObj)
			{
				return MCPError(FString::Printf(TEXT("constraints[%d] must be an object"), Index));
			}
			const FString Where = FString::Printf(TEXT("constraints[%d]."), Index);
			const FString Name = OptionalString(*EntryObj, TEXT("constraintName"));
			if (Name.IsEmpty())
			{
				return MCPError(FString::Printf(TEXT("%sconstraintName is required"), *Where));
			}
			FLimitEdit Entry;
			const FString Error = ParseLimitEdit(*EntryObj, Where, Entry);
			if (!Error.IsEmpty()) return MCPError(Error);
			if (UPhysicsConstraintTemplate* Found = FindConstraint(PhysicsAsset, FName(*Name))) Edits.Add({ Found, Entry });
			else Unknown.Add(Name);
		}
	}
	if (Unknown.Num() > 0)
	{
		TArray<FString> Known;
		for (const UPhysicsConstraintTemplate* Constraint : PhysicsAsset->ConstraintSetup)
		{
			if (Constraint) Known.Add(Constraint->DefaultInstance.JointName.ToString());
		}
		return MCPError(FString::Printf(TEXT("No constraint named %s on %s. Nothing was changed. Constraints: %s"),
			*FString::Join(Unknown, TEXT(", ")), *PhysicsAsset->GetName(), *FString::Join(Known, TEXT(", "))));
	}
	if (bSave)
	{
		if (auto Blocked = MCPAssetWriteBlockedError(PhysicsAsset, PhysicsAsset->GetPathName(), TEXT("edit this physics asset's constraint limits"))) return Blocked;
	}

	// The state each template was first seen in, for the change test and the rollback.
	TMap<UPhysicsConstraintTemplate*, FConstraintProfileProperties> Before;
	TArray<UPhysicsConstraintTemplate*> Order;
	TMap<UPhysicsConstraintTemplate*, TArray<FString>> Skipped;
	for (const TPair<UPhysicsConstraintTemplate*, FLimitEdit>& Edit : Edits)
	{
		UPhysicsConstraintTemplate* Constraint = Edit.Key;
		if (!Before.Contains(Constraint))
		{
			Before.Add(Constraint, Constraint->DefaultInstance.ProfileInstance);
			Order.Add(Constraint);
			Constraint->Modify();
		}
		FConstraintProfileProperties& Profile = Constraint->DefaultInstance.ProfileInstance;
		const FLimitEdit& Values = Edit.Value;
		if (Values.Swing1Motion.IsSet()) Profile.ConeLimit.Swing1Motion = Values.Swing1Motion.GetValue();
		if (Values.Swing2Motion.IsSet()) Profile.ConeLimit.Swing2Motion = Values.Swing2Motion.GetValue();
		if (Values.TwistMotion.IsSet()) Profile.TwistLimit.TwistMotion = Values.TwistMotion.GetValue();
		if (Values.SwingSoft.IsSet()) Profile.ConeLimit.bSoftConstraint = Values.SwingSoft.GetValue();
		if (Values.TwistSoft.IsSet()) Profile.TwistLimit.bSoftConstraint = Values.TwistSoft.GetValue();

		// A range only applies to a Limited axis. A Free or Locked axis keeps
		// its stored degrees and is reported as skipped.
		auto WriteDegrees = [&Skipped, Constraint](const TOptional<float>& Degrees, EAngularConstraintMotion Motion, float& Target, const TCHAR* Axis)
		{
			if (!Degrees.IsSet()) return;
			if (Motion == EAngularConstraintMotion::ACM_Limited)
			{
				Target = Degrees.GetValue();
			}
			else
			{
				Skipped.FindOrAdd(Constraint).AddUnique(FString::Printf(TEXT("%s is %s"), Axis, MotionName(Motion)));
			}
		};
		WriteDegrees(Values.Swing1Degrees, Profile.ConeLimit.Swing1Motion, Profile.ConeLimit.Swing1LimitDegrees, TEXT("swing1"));
		WriteDegrees(Values.Swing2Degrees, Profile.ConeLimit.Swing2Motion, Profile.ConeLimit.Swing2LimitDegrees, TEXT("swing2"));
		WriteDegrees(Values.TwistDegrees, Profile.TwistLimit.TwistMotion, Profile.TwistLimit.TwistLimitDegrees, TEXT("twist"));
	}

	auto LimitFields = [](const TSharedPtr<FJsonObject>& Obj, const FConstraintProfileProperties& Profile)
	{
		Obj->SetStringField(TEXT("swing1Motion"), MotionName(Profile.ConeLimit.Swing1Motion));
		Obj->SetStringField(TEXT("swing2Motion"), MotionName(Profile.ConeLimit.Swing2Motion));
		Obj->SetStringField(TEXT("twistMotion"), MotionName(Profile.TwistLimit.TwistMotion));
		Obj->SetNumberField(TEXT("swing1LimitDegrees"), Profile.ConeLimit.Swing1LimitDegrees);
		Obj->SetNumberField(TEXT("swing2LimitDegrees"), Profile.ConeLimit.Swing2LimitDegrees);
		Obj->SetNumberField(TEXT("twistLimitDegrees"), Profile.TwistLimit.TwistLimitDegrees);
		Obj->SetBoolField(TEXT("swingSoft"), Profile.ConeLimit.bSoftConstraint);
		Obj->SetBoolField(TEXT("twistSoft"), Profile.TwistLimit.bSoftConstraint);
	};

	TArray<TSharedPtr<FJsonValue>> Rows;
	TArray<TSharedPtr<FJsonValue>> RollbackEntries;
	int32 ChangedCount = 0;
	for (UPhysicsConstraintTemplate* Constraint : Order)
	{
		// Copies ProfileInstance into the profile the template serializes.
		Constraint->UpdateProfileInstance();
		const FConstraintProfileProperties& Old = Before[Constraint];
		const FConstraintProfileProperties& New = Constraint->DefaultInstance.ProfileInstance;
		const bool bChanged =
			Old.ConeLimit.Swing1Motion != New.ConeLimit.Swing1Motion
			|| Old.ConeLimit.Swing2Motion != New.ConeLimit.Swing2Motion
			|| Old.TwistLimit.TwistMotion != New.TwistLimit.TwistMotion
			|| Old.ConeLimit.Swing1LimitDegrees != New.ConeLimit.Swing1LimitDegrees
			|| Old.ConeLimit.Swing2LimitDegrees != New.ConeLimit.Swing2LimitDegrees
			|| Old.TwistLimit.TwistLimitDegrees != New.TwistLimit.TwistLimitDegrees
			|| Old.ConeLimit.bSoftConstraint != New.ConeLimit.bSoftConstraint
			|| Old.TwistLimit.bSoftConstraint != New.TwistLimit.bSoftConstraint;
		if (bChanged) ++ChangedCount;

		const FString Name = Constraint->DefaultInstance.JointName.ToString();
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("constraintName"), Name);
		LimitFields(Row, New);
		Row->SetBoolField(TEXT("changed"), bChanged);
		if (const TArray<FString>* Skips = Skipped.Find(Constraint))
		{
			TArray<TSharedPtr<FJsonValue>> SkipValues;
			for (const FString& Skip : *Skips) SkipValues.Add(MakeShared<FJsonValueString>(Skip));
			Row->SetArrayField(TEXT("skippedLimits"), SkipValues);
		}
		Rows.Add(MakeShared<FJsonValueObject>(Row));

		TSharedPtr<FJsonObject> Restore = MakeShared<FJsonObject>();
		Restore->SetStringField(TEXT("constraintName"), Name);
		LimitFields(Restore, Old);
		RollbackEntries.Add(MakeShared<FJsonValueObject>(Restore));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("physicsAssetPath"), PhysicsAsset->GetPathName());
	Result->SetArrayField(TEXT("constraints"), Rows);
	Result->SetNumberField(TEXT("count"), Rows.Num());
	Result->SetNumberField(TEXT("changedCount"), ChangedCount);
	Result->SetBoolField(TEXT("unchanged"), ChangedCount == 0);
	if (ChangedCount > 0)
	{
		PhysicsAsset->MarkPackageDirty();
		MCPSetUpdated(Result);
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), PhysicsAsset->GetPathName());
		Payload->SetArrayField(TEXT("constraints"), RollbackEntries);
		Payload->SetBoolField(TEXT("save"), bSave);
		MCPSetRollback(Result, TEXT("set_physics_asset_constraint_limits"), Payload);
	}
	SaveIfChanged(PhysicsAsset, bSave, ChangedCount, TEXT("limits"), Result);
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// set_physics_asset_body_material
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAnimationHandlers::SetPhysicsAssetBodyMaterial(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPPhysicsAssetEdit;

	// Every parameter is read before anything can fail (#1057).
	const bool bHasShared = HasParam(Params, TEXT("physicalMaterialPath"));
	const FString SharedPath = OptionalString(Params, TEXT("physicalMaterialPath"));
	const TArray<TSharedPtr<FJsonValue>>* NamesArr = nullptr;
	const bool bHasNames = TryGetArrayParam(Params, TEXT("boneNames"), NamesArr) && NamesArr;
	const TArray<TSharedPtr<FJsonValue>>* PerArr = nullptr;
	const bool bHasPer = TryGetArrayParam(Params, TEXT("bodies"), PerArr) && PerArr;
	const bool bSave = OptionalBool(Params, TEXT("save"), true);
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	if (!bHasShared && (!bHasPer || PerArr->Num() == 0))
	{
		return MCPError(TEXT("Nothing to write: pass physicalMaterialPath or a non-empty bodies array"));
	}
	if (bHasNames && !bHasShared)
	{
		return MCPError(TEXT("boneNames selects where physicalMaterialPath goes, but physicalMaterialPath was not given"));
	}

	UPhysicsAsset* PhysicsAsset = nullptr;
	if (auto Err = Resolve(AssetPath, PhysicsAsset)) return Err;

	// An empty path clears the override; anything else must be a PhysicalMaterial.
	auto LoadMaterial = [](const FString& Path, UPhysicalMaterial*& Out) -> TSharedPtr<FJsonValue>
	{
		Out = nullptr;
		if (Path.IsEmpty() || Path.Equals(TEXT("None"), ESearchCase::IgnoreCase)) return nullptr;
		UObject* Loaded = MCPLoadAssetObject(Path);
		Out = Cast<UPhysicalMaterial>(Loaded);
		if (Out) return nullptr;
		return Loaded ? MCPAssetWrongTypeError(Path, Loaded, TEXT("PhysicalMaterial")) : MCPAssetNotFoundError(Path);
	};

	TArray<TPair<USkeletalBodySetup*, UPhysicalMaterial*>> Edits;
	TArray<FString> Unknown;
	if (bHasShared)
	{
		UPhysicalMaterial* Material = nullptr;
		if (auto Err = LoadMaterial(SharedPath, Material)) return Err;
		if (bHasNames)
		{
			for (const FString& Name : JsonArrayToStringList(NamesArr))
			{
				if (USkeletalBodySetup* Body = FindBody(PhysicsAsset, FName(*Name))) Edits.Add({ Body, Material });
				else Unknown.Add(Name);
			}
		}
		else
		{
			for (USkeletalBodySetup* Body : PhysicsAsset->SkeletalBodySetups)
			{
				if (Body) Edits.Add({ Body, Material });
			}
		}
	}
	if (bHasPer)
	{
		for (int32 Index = 0; Index < PerArr->Num(); ++Index)
		{
			const TSharedPtr<FJsonObject>* EntryObj = nullptr;
			if (!(*PerArr)[Index].IsValid() || !(*PerArr)[Index]->TryGetObject(EntryObj) || !EntryObj)
			{
				return MCPError(FString::Printf(TEXT("bodies[%d] must be an object"), Index));
			}
			const FString Name = OptionalString(*EntryObj, TEXT("boneName"));
			if (Name.IsEmpty() || !HasParam(*EntryObj, TEXT("physicalMaterialPath")))
			{
				return MCPError(FString::Printf(TEXT("bodies[%d] needs boneName and physicalMaterialPath"), Index));
			}
			UPhysicalMaterial* Material = nullptr;
			if (auto Err = LoadMaterial(OptionalString(*EntryObj, TEXT("physicalMaterialPath")), Material)) return Err;
			if (USkeletalBodySetup* Body = FindBody(PhysicsAsset, FName(*Name))) Edits.Add({ Body, Material });
			else Unknown.Add(Name);
		}
	}
	if (Unknown.Num() > 0)
	{
		TArray<FString> Known;
		for (const USkeletalBodySetup* Body : PhysicsAsset->SkeletalBodySetups)
		{
			if (Body) Known.Add(Body->BoneName.ToString());
		}
		return MCPError(FString::Printf(TEXT("No body for bone %s on %s. Nothing was changed. Bodies: %s"),
			*FString::Join(Unknown, TEXT(", ")), *PhysicsAsset->GetName(), *FString::Join(Known, TEXT(", "))));
	}
	if (bSave)
	{
		if (auto Blocked = MCPAssetWriteBlockedError(PhysicsAsset, PhysicsAsset->GetPathName(), TEXT("set this physics asset's body materials"))) return Blocked;
	}

	TMap<USkeletalBodySetup*, UPhysicalMaterial*> Before;
	TArray<USkeletalBodySetup*> Order;
	for (const TPair<USkeletalBodySetup*, UPhysicalMaterial*>& Edit : Edits)
	{
		USkeletalBodySetup* Body = Edit.Key;
		if (!Before.Contains(Body))
		{
			Before.Add(Body, Body->PhysMaterial.Get());
			Order.Add(Body);
			Body->Modify();
		}
		Body->PhysMaterial = Edit.Value;
	}

	TArray<TSharedPtr<FJsonValue>> Rows;
	TArray<TSharedPtr<FJsonValue>> RollbackEntries;
	int32 ChangedCount = 0;
	auto PathOf = [](const UPhysicalMaterial* Material) { return Material ? Material->GetPathName() : FString(); };
	for (USkeletalBodySetup* Body : Order)
	{
		const UPhysicalMaterial* Old = Before[Body];
		const UPhysicalMaterial* New = Body->PhysMaterial.Get();
		const bool bChanged = Old != New;
		if (bChanged) ++ChangedCount;

		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("boneName"), Body->BoneName.ToString());
		Row->SetStringField(TEXT("physicalMaterialPath"), PathOf(New));
		Row->SetStringField(TEXT("previousPhysicalMaterialPath"), PathOf(Old));
		Row->SetBoolField(TEXT("changed"), bChanged);
		Rows.Add(MakeShared<FJsonValueObject>(Row));

		TSharedPtr<FJsonObject> Restore = MakeShared<FJsonObject>();
		Restore->SetStringField(TEXT("boneName"), Body->BoneName.ToString());
		Restore->SetStringField(TEXT("physicalMaterialPath"), PathOf(Old));
		RollbackEntries.Add(MakeShared<FJsonValueObject>(Restore));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("physicsAssetPath"), PhysicsAsset->GetPathName());
	Result->SetArrayField(TEXT("bodies"), Rows);
	Result->SetNumberField(TEXT("count"), Rows.Num());
	Result->SetNumberField(TEXT("changedCount"), ChangedCount);
	Result->SetBoolField(TEXT("unchanged"), ChangedCount == 0);
	if (ChangedCount > 0)
	{
		PhysicsAsset->MarkPackageDirty();
		MCPSetUpdated(Result);
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), PhysicsAsset->GetPathName());
		Payload->SetArrayField(TEXT("bodies"), RollbackEntries);
		Payload->SetBoolField(TEXT("save"), bSave);
		MCPSetRollback(Result, TEXT("set_physics_asset_body_material"), Payload);
	}
	SaveIfChanged(PhysicsAsset, bSave, ChangedCount, TEXT("materials"), Result);
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// Physics asset body collision shapes
//
// get_physics_asset_info lists body bone names only, and editor Python cannot
// reach the shapes: SkeletalBodySetups is not exposed, and the KSphylElem fields
// are not attribute-accessible. These read and write each body's AggGeom
// (spheres, boxes and capsules) in bone space. A write ends with
// InvalidatePhysicsData, CreatePhysicsMeshes and PostEditChangeProperty on
// AggGeom, the same refresh the Physics Asset Editor runs, so components using
// the asset rebuild their physics state.
// ---------------------------------------------------------------------------
namespace MCPPhysicsAssetShapes
{
	constexpr int32 MaxBodies = 256;
	constexpr int32 MaxShapesPerKind = 64;

	FString CollisionName(ECollisionEnabled::Type Value)
	{
		const UEnum* Enum = StaticEnum<ECollisionEnabled::Type>();
		return Enum ? Enum->GetNameStringByValue(static_cast<int64>(Value)) : FString::FromInt(static_cast<int32>(Value));
	}

	bool ParseCollision(const FString& Text, ECollisionEnabled::Type& Out)
	{
		const UEnum* Enum = StaticEnum<ECollisionEnabled::Type>();
		if (!Enum) return false;
		const int64 Value = Enum->GetValueByNameString(Text);
		if (Value == INDEX_NONE) return false;
		Out = static_cast<ECollisionEnabled::Type>(Value);
		return true;
	}

	const TCHAR* PhysicsTypeName(EPhysicsType Type)
	{
		switch (Type)
		{
		case PhysType_Kinematic: return TEXT("Kinematic");
		case PhysType_Simulated: return TEXT("Simulated");
		default: return TEXT("Default");
		}
	}

	/** The fields every shape kind shares. */
	void CommonFields(const TSharedPtr<FJsonObject>& Obj, const FKShapeElem& Elem)
	{
		Obj->SetStringField(TEXT("name"), Elem.GetName().IsNone() ? FString() : Elem.GetName().ToString());
		Obj->SetStringField(TEXT("collisionEnabled"), CollisionName(Elem.GetCollisionEnabled()));
		Obj->SetBoolField(TEXT("contributeToMass"), Elem.GetContributeToMass());
		Obj->SetNumberField(TEXT("restOffset"), Elem.RestOffset);
	}

	TSharedPtr<FJsonObject> SphylJson(const FKSphylElem& Elem)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetObjectField(TEXT("center"), MCPVec3ToJsonObject(Elem.Center));
		Obj->SetObjectField(TEXT("rotation"), MCPRotatorToJsonObject(Elem.Rotation));
		Obj->SetNumberField(TEXT("radius"), Elem.Radius);
		Obj->SetNumberField(TEXT("length"), Elem.Length);
		CommonFields(Obj, Elem);
		return Obj;
	}

	TSharedPtr<FJsonObject> SphereJson(const FKSphereElem& Elem)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetObjectField(TEXT("center"), MCPVec3ToJsonObject(Elem.Center));
		Obj->SetNumberField(TEXT("radius"), Elem.Radius);
		CommonFields(Obj, Elem);
		return Obj;
	}

	TSharedPtr<FJsonObject> BoxJson(const FKBoxElem& Elem)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetObjectField(TEXT("center"), MCPVec3ToJsonObject(Elem.Center));
		Obj->SetObjectField(TEXT("rotation"), MCPRotatorToJsonObject(Elem.Rotation));
		Obj->SetNumberField(TEXT("x"), Elem.X);
		Obj->SetNumberField(TEXT("y"), Elem.Y);
		Obj->SetNumberField(TEXT("z"), Elem.Z);
		CommonFields(Obj, Elem);
		return Obj;
	}

	TSharedPtr<FJsonObject> TaperedCapsuleJson(const FKTaperedCapsuleElem& Elem)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetObjectField(TEXT("center"), MCPVec3ToJsonObject(Elem.Center));
		Obj->SetObjectField(TEXT("rotation"), MCPRotatorToJsonObject(Elem.Rotation));
		Obj->SetNumberField(TEXT("radius0"), Elem.Radius0);
		Obj->SetNumberField(TEXT("radius1"), Elem.Radius1);
		Obj->SetNumberField(TEXT("length"), Elem.Length);
		CommonFields(Obj, Elem);
		return Obj;
	}

	template <typename ElemType>
	TArray<TSharedPtr<FJsonValue>> ListJson(const TArray<ElemType>& Elems, TFunctionRef<TSharedPtr<FJsonObject>(const ElemType&)> ToJson, bool bWithIndex)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		for (int32 Index = 0; Index < Elems.Num(); ++Index)
		{
			TSharedPtr<FJsonObject> Obj = ToJson(Elems[Index]);
			if (bWithIndex) Obj->SetNumberField(TEXT("index"), Index);
			Out.Add(MakeShared<FJsonValueObject>(Obj));
		}
		return Out;
	}

	TArray<TSharedPtr<FJsonValue>> SphylsJson(const FKAggregateGeom& Geom, bool bWithIndex = false)
	{
		return ListJson<FKSphylElem>(Geom.SphylElems, [](const FKSphylElem& E) { return SphylJson(E); }, bWithIndex);
	}

	TArray<TSharedPtr<FJsonValue>> SpheresJson(const FKAggregateGeom& Geom, bool bWithIndex = false)
	{
		return ListJson<FKSphereElem>(Geom.SphereElems, [](const FKSphereElem& E) { return SphereJson(E); }, bWithIndex);
	}

	TArray<TSharedPtr<FJsonValue>> BoxesJson(const FKAggregateGeom& Geom, bool bWithIndex = false)
	{
		return ListJson<FKBoxElem>(Geom.BoxElems, [](const FKBoxElem& E) { return BoxJson(E); }, bWithIndex);
	}

	/** The three editable lists as one comparable string. */
	FString EditableShapesKey(const FKAggregateGeom& Geom)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetArrayField(TEXT("sphyls"), SphylsJson(Geom));
		Obj->SetArrayField(TEXT("spheres"), SpheresJson(Geom));
		Obj->SetArrayField(TEXT("boxes"), BoxesJson(Geom));
		FString Out;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Obj.ToSharedRef(), Writer);
		return Out;
	}

	/** Bounds of every shape on the body, in bone space; null when it has none. */
	TSharedPtr<FJsonValue> BoundsJson(const FKAggregateGeom& Geom)
	{
		if (Geom.GetElementCount() == 0) return MakeShared<FJsonValueNull>();
		const FBox Box = Geom.CalcAABB(FTransform::Identity);
		if (!Box.IsValid) return MakeShared<FJsonValueNull>();
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetObjectField(TEXT("min"), MCPVec3ToJsonObject(Box.Min));
		Obj->SetObjectField(TEXT("max"), MCPVec3ToJsonObject(Box.Max));
		Obj->SetObjectField(TEXT("center"), MCPVec3ToJsonObject(Box.GetCenter()));
		Obj->SetObjectField(TEXT("extent"), MCPVec3ToJsonObject(Box.GetExtent()));
		return MakeShared<FJsonValueObject>(Obj);
	}

	bool IsFiniteVector(const FVector& V) { return FMath::IsFinite(V.X) && FMath::IsFinite(V.Y) && FMath::IsFinite(V.Z); }
	bool IsFiniteRotator(const FRotator& R) { return FMath::IsFinite(R.Pitch) && FMath::IsFinite(R.Yaw) && FMath::IsFinite(R.Roll); }

	/** Reads center, rotation and the shared fields. Returns an error message, empty on success. */
	FString ParseCommon(const TSharedPtr<FJsonObject>& Obj, const FString& Where, FKShapeElem& Elem, FVector& Center, FRotator* Rotation)
	{
		Center = FVector::ZeroVector;
		const TSharedPtr<FJsonObject>* Sub = nullptr;
		if (Obj->HasField(TEXT("center")))
		{
			if (!Obj->TryGetObjectField(TEXT("center"), Sub) || !Sub || !ReadVec3FieldsStrict(*Sub, Center) || !IsFiniteVector(Center))
			{
				return FString::Printf(TEXT("%scenter must be {x, y, z} with finite numbers"), *Where);
			}
		}
		if (Rotation)
		{
			*Rotation = FRotator::ZeroRotator;
			if (Obj->HasField(TEXT("rotation")))
			{
				if (!Obj->TryGetObjectField(TEXT("rotation"), Sub) || !Sub || !ReadRotatorFieldsStrict(*Sub, *Rotation) || !IsFiniteRotator(*Rotation))
				{
					return FString::Printf(TEXT("%srotation must be {pitch, yaw, roll} with finite numbers"), *Where);
				}
			}
		}
		FString Name;
		if (Obj->TryGetStringField(TEXT("name"), Name))
		{
			Elem.SetName(Name.IsEmpty() ? FName(NAME_None) : FName(*Name));
		}
		FString Collision;
		if (Obj->TryGetStringField(TEXT("collisionEnabled"), Collision))
		{
			ECollisionEnabled::Type Parsed;
			if (!ParseCollision(Collision, Parsed))
			{
				return FString::Printf(TEXT("%scollisionEnabled is '%s'; use NoCollision, QueryOnly, PhysicsOnly, QueryAndPhysics, ProbeOnly or QueryAndProbe"), *Where, *Collision);
			}
			Elem.SetCollisionEnabled(Parsed);
		}
		bool bMass = true;
		if (Obj->TryGetBoolField(TEXT("contributeToMass"), bMass))
		{
			Elem.SetContributeToMass(bMass);
		}
		if (Obj->HasField(TEXT("restOffset")))
		{
			double RestOffset = 0.0;
			if (!Obj->TryGetNumberField(TEXT("restOffset"), RestOffset) || !FMath::IsFinite(RestOffset))
			{
				return FString::Printf(TEXT("%srestOffset must be a finite number"), *Where);
			}
			Elem.RestOffset = static_cast<float>(RestOffset);
		}
		return FString();
	}

	/** A required dimension that must be finite and above (or, when bAllowZero, at least) zero. */
	FString ParseDimension(const TSharedPtr<FJsonObject>& Obj, const FString& Where, const TCHAR* Key, bool bAllowZero, float& Out)
	{
		double Value = 0.0;
		if (!Obj->TryGetNumberField(Key, Value))
		{
			return FString::Printf(TEXT("%s%s is required"), *Where, Key);
		}
		if (!FMath::IsFinite(Value) || Value < 0.0 || (!bAllowZero && Value <= 0.0))
		{
			return FString::Printf(TEXT("%s%s must be a finite number %s 0, got %g"), *Where, Key, bAllowZero ? TEXT("of at least") : TEXT("greater than"), Value);
		}
		Out = static_cast<float>(Value);
		return FString();
	}

	/** One parsed body entry: the shape lists it gives, and how they apply. */
	struct FBodyShapesEdit
	{
		FString BoneName;
		bool bAppend = false;
		TOptional<TArray<FKSphylElem>> Sphyls;
		TOptional<TArray<FKSphereElem>> Spheres;
		TOptional<TArray<FKBoxElem>> Boxes;
	};

	/** Reads one shape list off Obj into Out; bPresent says whether the key was given. */
	template <typename ElemType>
	FString ReadShapeList(const TSharedPtr<FJsonObject>& Obj, const FString& Where, const TCHAR* Key,
		TFunctionRef<FString(const TSharedPtr<FJsonObject>&, const FString&, ElemType&)> ReadOne, TOptional<TArray<ElemType>>& Out)
	{
		if (!Obj->HasField(Key)) return FString();
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Obj->TryGetArrayField(Key, Arr) || !Arr)
		{
			return FString::Printf(TEXT("%s%s must be an array"), *Where, Key);
		}
		if (Arr->Num() > MaxShapesPerKind)
		{
			return FString::Printf(TEXT("%s%s has %d shapes; at most %d per body"), *Where, Key, Arr->Num(), MaxShapesPerKind);
		}
		TArray<ElemType> Elems;
		for (int32 Index = 0; Index < Arr->Num(); ++Index)
		{
			const TSharedPtr<FJsonObject>* ShapeObj = nullptr;
			if (!(*Arr)[Index].IsValid() || !(*Arr)[Index]->TryGetObject(ShapeObj) || !ShapeObj || !(*ShapeObj).IsValid())
			{
				return FString::Printf(TEXT("%s%s[%d] must be an object"), *Where, Key, Index);
			}
			ElemType Elem;
			const FString Error = ReadOne(*ShapeObj, FString::Printf(TEXT("%s%s[%d]."), *Where, Key, Index), Elem);
			if (!Error.IsEmpty()) return Error;
			Elems.Add(Elem);
		}
		Out = MoveTemp(Elems);
		return FString();
	}

	FString ParseShapeLists(const TSharedPtr<FJsonObject>& Obj, const FString& Where, FBodyShapesEdit& Out);

	/** Reads one bodyShapes[] entry. Returns an error message, empty on success. */
	FString ParseBodyEdit(const TSharedPtr<FJsonObject>& Obj, int32 BodyIndex, FBodyShapesEdit& Out)
	{
		const FString Where = FString::Printf(TEXT("bodyShapes[%d]."), BodyIndex);
		if (!Obj->TryGetStringField(TEXT("boneName"), Out.BoneName) || Out.BoneName.IsEmpty())
		{
			return FString::Printf(TEXT("%sboneName is required"), *Where);
		}
		FString Mode = TEXT("replace");
		if (Obj->HasField(TEXT("mode")) && !Obj->TryGetStringField(TEXT("mode"), Mode))
		{
			return FString::Printf(TEXT("%smode must be replace or append"), *Where);
		}
		if (Mode.Equals(TEXT("append"), ESearchCase::IgnoreCase))
		{
			Out.bAppend = true;
		}
		else if (!Mode.Equals(TEXT("replace"), ESearchCase::IgnoreCase))
		{
			return FString::Printf(TEXT("%smode is '%s'; use replace or append"), *Where, *Mode);
		}

		const FString Error = ParseShapeLists(Obj, Where, Out);
		if (!Error.IsEmpty()) return Error;

		if (!Out.Sphyls.IsSet() && !Out.Spheres.IsSet() && !Out.Boxes.IsSet())
		{
			return FString::Printf(TEXT("bodyShapes[%d] gives no sphyls, spheres or boxes; pass at least one list (an empty list with mode replace clears that kind)"), BodyIndex);
		}
		return FString();
	}

	/** Reads the sphyls, spheres and boxes lists off Obj, each in full, so a bad shape refuses the call. */
	FString ParseShapeLists(const TSharedPtr<FJsonObject>& Obj, const FString& Where, FBodyShapesEdit& Out)
	{
		FString Error = ReadShapeList<FKSphylElem>(Obj, Where, TEXT("sphyls"),
			[](const TSharedPtr<FJsonObject>& S, const FString& W, FKSphylElem& Elem) -> FString
			{
				FString Err = ParseCommon(S, W, Elem, Elem.Center, &Elem.Rotation);
				if (Err.IsEmpty()) Err = ParseDimension(S, W, TEXT("radius"), false, Elem.Radius);
				if (Err.IsEmpty()) Err = ParseDimension(S, W, TEXT("length"), true, Elem.Length);
				return Err;
			}, Out.Sphyls);
		if (Error.IsEmpty())
		{
			Error = ReadShapeList<FKSphereElem>(Obj, Where, TEXT("spheres"),
				[](const TSharedPtr<FJsonObject>& S, const FString& W, FKSphereElem& Elem) -> FString
				{
					FString Err = ParseCommon(S, W, Elem, Elem.Center, nullptr);
					if (Err.IsEmpty()) Err = ParseDimension(S, W, TEXT("radius"), false, Elem.Radius);
					return Err;
				}, Out.Spheres);
		}
		if (Error.IsEmpty())
		{
			Error = ReadShapeList<FKBoxElem>(Obj, Where, TEXT("boxes"),
				[](const TSharedPtr<FJsonObject>& S, const FString& W, FKBoxElem& Elem) -> FString
				{
					FString Err = ParseCommon(S, W, Elem, Elem.Center, &Elem.Rotation);
					if (Err.IsEmpty()) Err = ParseDimension(S, W, TEXT("x"), false, Elem.X);
					if (Err.IsEmpty()) Err = ParseDimension(S, W, TEXT("y"), false, Elem.Y);
					if (Err.IsEmpty()) Err = ParseDimension(S, W, TEXT("z"), false, Elem.Z);
					return Err;
				}, Out.Boxes);
		}
		return Error;
	}

	/** Applies one edit to a copy of Geom and returns the copy. */
	FKAggregateGeom Apply(const FKAggregateGeom& Geom, const FBodyShapesEdit& Edit)
	{
		FKAggregateGeom Out = Geom;
		if (Edit.Sphyls.IsSet())
		{
			if (!Edit.bAppend) Out.SphylElems.Reset();
			Out.SphylElems.Append(Edit.Sphyls.GetValue());
		}
		if (Edit.Spheres.IsSet())
		{
			if (!Edit.bAppend) Out.SphereElems.Reset();
			Out.SphereElems.Append(Edit.Spheres.GetValue());
		}
		if (Edit.Boxes.IsSet())
		{
			if (!Edit.bAppend) Out.BoxElems.Reset();
			Out.BoxElems.Append(Edit.Boxes.GetValue());
		}
		return Out;
	}

	/** The editable lists of Geom, each with its index. */
	void SetShapeLists(const TSharedPtr<FJsonObject>& Obj, const FKAggregateGeom& Geom, bool bWithIndex)
	{
		Obj->SetArrayField(TEXT("sphyls"), SphylsJson(Geom, bWithIndex));
		Obj->SetArrayField(TEXT("spheres"), SpheresJson(Geom, bWithIndex));
		Obj->SetArrayField(TEXT("boxes"), BoxesJson(Geom, bWithIndex));
	}

	/**
	 * The body's bone and each shape's centre and rotation in component space at the
	 * reference pose (#2177), in the same order as the bone-space lists. Sizes do not
	 * change between the spaces unless the bone is scaled, so only placement is given.
	 */
	TSharedPtr<FJsonObject> ComponentSpaceJson(const FKAggregateGeom& Geom, const FTransform& Bone)
	{
		auto Place = [&Bone](const FTransform& Local, bool bWithRotation) -> TSharedPtr<FJsonValue>
		{
			const FTransform World = Local * Bone;
			TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
			Obj->SetObjectField(TEXT("center"), MCPVec3ToJsonObject(World.GetLocation()));
			if (bWithRotation) Obj->SetObjectField(TEXT("rotation"), MCPRotatorToJsonObject(World.Rotator()));
			return MakeShared<FJsonValueObject>(Obj);
		};
		TArray<TSharedPtr<FJsonValue>> Sphyls, Spheres, Boxes, Tapered;
		for (const FKSphylElem& E : Geom.SphylElems) Sphyls.Add(Place(E.GetTransform(), true));
		for (const FKSphereElem& E : Geom.SphereElems) Spheres.Add(Place(FTransform(E.Center), false));
		for (const FKBoxElem& E : Geom.BoxElems) Boxes.Add(Place(E.GetTransform(), true));
		for (const FKTaperedCapsuleElem& E : Geom.TaperedCapsuleElems) Tapered.Add(Place(E.GetTransform(), true));
		TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>();
		Out->SetObjectField(TEXT("bone"), MCPTransformToJsonObject(Bone));
		Out->SetArrayField(TEXT("sphyls"), Sphyls);
		Out->SetArrayField(TEXT("spheres"), Spheres);
		Out->SetArrayField(TEXT("boxes"), Boxes);
		Out->SetArrayField(TEXT("taperedCapsules"), Tapered);
		if (Geom.GetElementCount() > 0)
		{
			const FBox Box = Geom.CalcAABB(Bone);
			if (Box.IsValid)
			{
				TSharedPtr<FJsonObject> Bounds = MakeShared<FJsonObject>();
				Bounds->SetObjectField(TEXT("min"), MCPVec3ToJsonObject(Box.Min));
				Bounds->SetObjectField(TEXT("max"), MCPVec3ToJsonObject(Box.Max));
				Out->SetObjectField(TEXT("bounds"), Bounds);
			}
		}
		return Out;
	}
}

// ---------------------------------------------------------------------------
// get_physics_asset_bodies
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAnimationHandlers::GetPhysicsAssetBodies(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPPhysicsAssetEdit;
	using namespace MCPPhysicsAssetShapes;

	// Every parameter is read before anything can fail (#1057).
	const TArray<TSharedPtr<FJsonValue>>* NamesArr = nullptr;
	const bool bHasNames = TryGetArrayParam(Params, TEXT("boneNames"), NamesArr) && NamesArr;
	const FString MeshOverride = OptionalString(Params, TEXT("skeletalMeshPath"));
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	UPhysicsAsset* PhysicsAsset = nullptr;
	USkeletalMesh* PoseMesh = nullptr;
	if (auto Err = MCPPhysicsAssetGeometry::ResolveAssetAndMesh(AssetPath, MeshOverride, PhysicsAsset, PoseMesh)) return Err;
	// Component space at the reference pose needs a mesh's reference skeleton (#2177).
	const TArray<FTransform> BindPose = PoseMesh ? MCPSkinSection::BindPose(PoseMesh->GetRefSkeleton()) : TArray<FTransform>();

	TArray<USkeletalBodySetup*> Bodies;
	if (bHasNames)
	{
		TArray<FString> Unknown;
		for (const FString& Name : JsonArrayToStringList(NamesArr))
		{
			if (USkeletalBodySetup* Body = FindBody(PhysicsAsset, FName(*Name))) Bodies.AddUnique(Body);
			else Unknown.Add(Name);
		}
		if (Unknown.Num() > 0)
		{
			TArray<FString> Known;
			for (const USkeletalBodySetup* Body : PhysicsAsset->SkeletalBodySetups)
			{
				if (Body) Known.Add(Body->BoneName.ToString());
			}
			return MCPError(FString::Printf(TEXT("No body for bone %s on %s. Bodies: %s"),
				*FString::Join(Unknown, TEXT(", ")), *PhysicsAsset->GetName(), *FString::Join(Known, TEXT(", "))));
		}
	}
	else
	{
		for (USkeletalBodySetup* Body : PhysicsAsset->SkeletalBodySetups)
		{
			if (Body) Bodies.Add(Body);
		}
	}

	TArray<TSharedPtr<FJsonValue>> Rows;
	for (USkeletalBodySetup* Body : Bodies)
	{
		const FKAggregateGeom& Geom = Body->AggGeom;
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("boneName"), Body->BoneName.ToString());
		Row->SetNumberField(TEXT("bodyIndex"), PhysicsAsset->SkeletalBodySetups.IndexOfByKey(Body));
		Row->SetStringField(TEXT("physicsType"), PhysicsTypeName(Body->PhysicsType));
		Row->SetStringField(TEXT("collisionEnabled"), CollisionName(Body->DefaultInstance.GetCollisionEnabled(false)));
		Row->SetBoolField(TEXT("collisionResponseEnabled"), Body->CollisionReponse != EBodyCollisionResponse::BodyCollision_Disabled);
		Row->SetBoolField(TEXT("considerForBounds"), Body->bConsiderForBounds);
		const UPhysicalMaterial* Material = Body->PhysMaterial.Get();
		Row->SetStringField(TEXT("physicalMaterialPath"), Material ? Material->GetPathName() : FString());
		Row->SetNumberField(TEXT("shapeCount"), Geom.GetElementCount());
		SetShapeLists(Row, Geom, true);
		Row->SetArrayField(TEXT("taperedCapsules"), ListJson<FKTaperedCapsuleElem>(Geom.TaperedCapsuleElems,
			[](const FKTaperedCapsuleElem& E) { return TaperedCapsuleJson(E); }, true));
		Row->SetNumberField(TEXT("convexCount"), Geom.ConvexElems.Num());
		int32 ConvexVertices = 0;
		for (const FKConvexElem& Convex : Geom.ConvexElems) ConvexVertices += Convex.VertexData.Num();
		Row->SetNumberField(TEXT("convexVertexCount"), ConvexVertices);
		Row->SetField(TEXT("bounds"), BoundsJson(Geom));
		const int32 BoneIndex = PoseMesh ? PoseMesh->GetRefSkeleton().FindRawBoneIndex(Body->BoneName) : INDEX_NONE;
		if (BindPose.IsValidIndex(BoneIndex))
		{
			Row->SetObjectField(TEXT("componentSpace"), ComponentSpaceJson(Geom, BindPose[BoneIndex]));
		}
		Rows.Add(MakeShared<FJsonValueObject>(Row));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("physicsAssetName"), PhysicsAsset->GetName());
	Result->SetStringField(TEXT("physicsAssetPath"), PhysicsAsset->GetPathName());
	if (PoseMesh)
	{
		Result->SetStringField(TEXT("skeletalMeshPath"), PoseMesh->GetPathName());
		Result->SetStringField(TEXT("componentSpace"), TEXT("each body's componentSpace places its shapes on the mesh's reference pose"));
	}
	else
	{
		Result->SetStringField(TEXT("componentSpace"), TEXT("omitted: the PhysicsAsset has no preview mesh; pass skeletalMeshPath for component-space shapes"));
	}
	Result->SetStringField(TEXT("space"), TEXT("bone"));
	Result->SetNumberField(TEXT("bodyCount"), PhysicsAsset->SkeletalBodySetups.Num());
	Result->SetArrayField(TEXT("bodies"), Rows);
	Result->SetNumberField(TEXT("count"), Rows.Num());
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// set_physics_asset_body_shapes
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAnimationHandlers::SetPhysicsAssetBodyShapes(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPPhysicsAssetEdit;
	using namespace MCPPhysicsAssetShapes;

	// Every parameter is read before anything can fail (#1057).
	const TArray<TSharedPtr<FJsonValue>>* BodiesArr = nullptr;
	const bool bHasBodies = TryGetArrayParam(Params, TEXT("bodyShapes"), BodiesArr) && BodiesArr;
	const bool bDryRun = OptionalBool(Params, TEXT("dryRun"), false);
	const bool bSave = OptionalBool(Params, TEXT("save"), true);
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	if (!bHasBodies || BodiesArr->Num() == 0)
	{
		return MCPError(TEXT("Nothing to write: pass a non-empty bodyShapes array"));
	}
	if (BodiesArr->Num() > MaxBodies)
	{
		return MCPError(FString::Printf(TEXT("bodyShapes has %d entries; at most %d per call"), BodiesArr->Num(), MaxBodies));
	}

	// Parse and validate every shape before resolving anything, so a bad value changes nothing.
	TArray<FBodyShapesEdit> Edits;
	TSet<FString> SeenBones;
	for (int32 Index = 0; Index < BodiesArr->Num(); ++Index)
	{
		const TSharedPtr<FJsonObject>* EntryObj = nullptr;
		if (!(*BodiesArr)[Index].IsValid() || !(*BodiesArr)[Index]->TryGetObject(EntryObj) || !EntryObj || !(*EntryObj).IsValid())
		{
			return MCPError(FString::Printf(TEXT("bodyShapes[%d] must be an object"), Index));
		}
		FBodyShapesEdit Edit;
		const FString Error = ParseBodyEdit(*EntryObj, Index, Edit);
		if (!Error.IsEmpty()) return MCPError(Error);
		bool bDuplicate = false;
		SeenBones.Add(Edit.BoneName.ToLower(), &bDuplicate);
		if (bDuplicate)
		{
			return MCPError(FString::Printf(TEXT("bodyShapes[%d] repeats bone %s; give each body one entry"), Index, *Edit.BoneName));
		}
		Edits.Add(MoveTemp(Edit));
	}

	UPhysicsAsset* PhysicsAsset = nullptr;
	if (auto Err = Resolve(AssetPath, PhysicsAsset)) return Err;

	// Resolve every bone before the first write, so a typo changes nothing.
	TArray<USkeletalBodySetup*> Targets;
	TArray<FString> Unknown;
	for (const FBodyShapesEdit& Edit : Edits)
	{
		USkeletalBodySetup* Body = FindBody(PhysicsAsset, FName(*Edit.BoneName));
		if (!Body) Unknown.Add(Edit.BoneName);
		Targets.Add(Body);
	}
	if (Unknown.Num() > 0)
	{
		TArray<FString> Known;
		for (const USkeletalBodySetup* Body : PhysicsAsset->SkeletalBodySetups)
		{
			if (Body) Known.Add(Body->BoneName.ToString());
		}
		return MCPError(FString::Printf(TEXT("No body for bone %s on %s. Nothing was changed. Bodies: %s"),
			*FString::Join(Unknown, TEXT(", ")), *PhysicsAsset->GetName(), *FString::Join(Known, TEXT(", "))));
	}
	if (bSave && !bDryRun)
	{
		if (auto Blocked = MCPAssetWriteBlockedError(PhysicsAsset, PhysicsAsset->GetPathName(), TEXT("edit this physics asset's body shapes"))) return Blocked;
	}

	// The geometry each body would end with, computed on copies, and the state before.
	TArray<FKAggregateGeom> Planned;
	TArray<FKAggregateGeom> Before;
	TArray<bool> Changes;
	int32 ChangedCount = 0;
	for (int32 Index = 0; Index < Edits.Num(); ++Index)
	{
		Before.Add(Targets[Index]->AggGeom);
		Planned.Add(Apply(Before[Index], Edits[Index]));
		const bool bChanged = EditableShapesKey(Planned[Index]) != EditableShapesKey(Before[Index]);
		Changes.Add(bChanged);
		if (bChanged) ++ChangedCount;
	}

	if (!bDryRun && ChangedCount > 0)
	{
		const FScopedTransaction Transaction(NSLOCTEXT("UE_MCP", "SetPhysicsAssetBodyShapes", "Set Physics Asset Body Shapes"));
		PhysicsAsset->Modify();
		FProperty* AggGeomProperty = FindFProperty<FProperty>(UBodySetup::StaticClass(), GET_MEMBER_NAME_CHECKED(UBodySetup, AggGeom));
		for (int32 Index = 0; Index < Edits.Num(); ++Index)
		{
			if (!Changes[Index]) continue;
			USkeletalBodySetup* Body = Targets[Index];
			Body->Modify();
			// Only the editable kinds are assigned; tapered capsules, convex hulls and level sets stay as they were.
			Body->AggGeom.SphylElems = Planned[Index].SphylElems;
			Body->AggGeom.SphereElems = Planned[Index].SphereElems;
			Body->AggGeom.BoxElems = Planned[Index].BoxElems;
			Body->InvalidatePhysicsData();
			Body->CreatePhysicsMeshes();
			FPropertyChangedEvent Event(AggGeomProperty, EPropertyChangeType::ValueSet);
			Body->PostEditChangeProperty(Event);
		}
		PhysicsAsset->UpdateBoundsBodiesArray();
		PhysicsAsset->RefreshPhysicsAssetChange();
		PhysicsAsset->MarkPackageDirty();
	}

	// Read back what each body holds now (on a dry run, what it would hold).
	TArray<TSharedPtr<FJsonValue>> Rows;
	TArray<TSharedPtr<FJsonValue>> RollbackEntries;
	TArray<FString> Mismatched;
	for (int32 Index = 0; Index < Edits.Num(); ++Index)
	{
		const FBodyShapesEdit& Edit = Edits[Index];
		const FKAggregateGeom& Now = bDryRun ? Planned[Index] : Targets[Index]->AggGeom;
		const bool bVerified = bDryRun || EditableShapesKey(Now) == EditableShapesKey(Planned[Index]);
		if (!bVerified) Mismatched.Add(Edit.BoneName);

		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("boneName"), Targets[Index]->BoneName.ToString());
		Row->SetStringField(TEXT("mode"), Edit.bAppend ? TEXT("append") : TEXT("replace"));
		Row->SetBoolField(bDryRun ? TEXT("wouldChange") : TEXT("changed"), Changes[Index]);
		if (!bDryRun) Row->SetBoolField(TEXT("verified"), bVerified);
		SetShapeLists(Row, Now, true);
		Row->SetField(TEXT("bounds"), BoundsJson(Now));
		TSharedPtr<FJsonObject> Previous = MakeShared<FJsonObject>();
		SetShapeLists(Previous, Before[Index], true);
		Row->SetObjectField(TEXT("previous"), Previous);
		Rows.Add(MakeShared<FJsonValueObject>(Row));

		// The rollback restores only the kinds this call touched, as they were before it.
		if (Changes[Index])
		{
			TSharedPtr<FJsonObject> Restore = MakeShared<FJsonObject>();
			Restore->SetStringField(TEXT("boneName"), Targets[Index]->BoneName.ToString());
			Restore->SetStringField(TEXT("mode"), TEXT("replace"));
			if (Edit.Sphyls.IsSet()) Restore->SetArrayField(TEXT("sphyls"), SphylsJson(Before[Index]));
			if (Edit.Spheres.IsSet()) Restore->SetArrayField(TEXT("spheres"), SpheresJson(Before[Index]));
			if (Edit.Boxes.IsSet()) Restore->SetArrayField(TEXT("boxes"), BoxesJson(Before[Index]));
			RollbackEntries.Add(MakeShared<FJsonValueObject>(Restore));
		}
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("physicsAssetPath"), PhysicsAsset->GetPathName());
	Result->SetStringField(TEXT("space"), TEXT("bone"));
	Result->SetArrayField(TEXT("bodies"), Rows);
	Result->SetNumberField(TEXT("count"), Rows.Num());
	Result->SetNumberField(TEXT("changedCount"), ChangedCount);
	Result->SetBoolField(TEXT("unchanged"), ChangedCount == 0);
	if (bDryRun)
	{
		Result->SetBoolField(TEXT("dryRun"), true);
		Result->SetBoolField(TEXT("saved"), false);
		return MCPResult(Result);
	}
	if (Mismatched.Num() > 0)
	{
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), FString::Printf(TEXT("The shapes read back differently from what was written on %s"), *FString::Join(Mismatched, TEXT(", "))));
	}
	if (ChangedCount > 0)
	{
		MCPSetUpdated(Result);
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), PhysicsAsset->GetPathName());
		Payload->SetArrayField(TEXT("bodyShapes"), RollbackEntries);
		Payload->SetBoolField(TEXT("save"), bSave);
		MCPSetRollback(Result, TEXT("set_physics_asset_body_shapes"), Payload);
	}
	SaveIfChanged(PhysicsAsset, bSave, ChangedCount, TEXT("shapes"), Result);
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// add_physics_asset_body / remove_physics_asset_body (#2177)
//
// An auto-generated physics asset often has no clavicle, neck or lower-arm
// bodies, and cloth hanging from those bones then has nothing to collide with.
// These add a body to a bone that has none (a capsule fitted to the skin by
// default, joined to its parent body the way the engine's own body creation
// does) and remove one, which is the add's rollback.
// ---------------------------------------------------------------------------
namespace MCPPhysicsAssetBodies
{
	/** The nearest ancestor of Bone that has a body, or NAME_None. */
	FName ParentWithBody(const UPhysicsAsset* Asset, const FReferenceSkeleton& Ref, const FName Bone)
	{
		int32 Index = Ref.FindBoneIndex(Bone);
		if (Index == INDEX_NONE) return NAME_None;
		for (Index = Ref.GetParentIndex(Index); Index != INDEX_NONE; Index = Ref.GetParentIndex(Index))
		{
			const FName Name = Ref.GetBoneName(Index);
			if (Asset->FindBodyIndex(Name) != INDEX_NONE) return Name;
		}
		return NAME_None;
	}

	/**
	 * Removes body BodyIndex as the engine's FPhysicsAssetUtils::DestroyBody does: its
	 * collision pairs and every constraint that names its bone go, and the pairs of
	 * later bodies shift down one index. Returns the removed constraints' joint names.
	 */
	TArray<FString> DestroyBody(UPhysicsAsset* Asset, int32 BodyIndex)
	{
		const FName Bone = Asset->SkeletalBodySetups[BodyIndex]->BoneName;
		TMap<FRigidBodyIndexPair, bool> Table;
		for (const TPair<FRigidBodyIndexPair, bool>& Entry : Asset->CollisionDisableTable)
		{
			int32 A = Entry.Key.Indices[0];
			int32 B = Entry.Key.Indices[1];
			if (A == BodyIndex || B == BodyIndex) continue;
			if (A > BodyIndex) --A;
			if (B > BodyIndex) --B;
			Table.Add(FRigidBodyIndexPair(A, B), Entry.Value);
		}
		Asset->CollisionDisableTable = MoveTemp(Table);
		TArray<FString> Removed;
		for (int32 Index = Asset->ConstraintSetup.Num() - 1; Index >= 0; --Index)
		{
			const UPhysicsConstraintTemplate* Constraint = Asset->ConstraintSetup[Index];
			if (!Constraint) continue;
			if (Constraint->DefaultInstance.ConstraintBone1 == Bone || Constraint->DefaultInstance.ConstraintBone2 == Bone)
			{
				Removed.Add(Constraint->DefaultInstance.JointName.ToString());
				Asset->ConstraintSetup.RemoveAt(Index);
			}
		}
		Asset->SkeletalBodySetups.RemoveAt(BodyIndex);
		Asset->UpdateBodySetupIndexMap();
		Asset->UpdateBoundsBodiesArray();
		return Removed;
	}
}

TSharedPtr<FJsonValue> FAnimationHandlers::AddPhysicsAssetBody(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPPhysicsAssetEdit;
	using namespace MCPPhysicsAssetShapes;
	using namespace MCPPhysicsAssetBodies;

	// Every parameter is read before anything can fail (#1057).
	MCPReadParamsAhead(Params, {
		TEXT("assetPath"), TEXT("boneName"), TEXT("sphyls"), TEXT("spheres"), TEXT("boxes"), TEXT("fitMinWeight"),
		TEXT("parentBoneName"), TEXT("createConstraint"), TEXT("skeletalMeshPath"), TEXT("lodIndex"), TEXT("dryRun"), TEXT("save") });
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	FString BoneString;
	if (auto Err = RequireString(Params, TEXT("boneName"), BoneString)) return Err;
	const FString MeshOverride = OptionalString(Params, TEXT("skeletalMeshPath"));
	const double FitMinWeight = OptionalNumber(Params, TEXT("fitMinWeight"), 0.25);
	if (!FMath::IsFinite(FitMinWeight) || FitMinWeight <= 0.0 || FitMinWeight > 1.0) return MCPError(TEXT("fitMinWeight must be above 0 and at most 1"));
	const FString ParentString = OptionalString(Params, TEXT("parentBoneName"));
	const bool bConstraint = OptionalBool(Params, TEXT("createConstraint"), true);
	const int32 LodIndex = OptionalInt(Params, TEXT("lodIndex"), 0);
	const bool bDryRun = OptionalBool(Params, TEXT("dryRun"), false);
	const bool bSave = OptionalBool(Params, TEXT("save"), true);

	FBodyShapesEdit Shapes;
	const FString ShapeError = ParseShapeLists(Params, FString(), Shapes);
	if (!ShapeError.IsEmpty()) return MCPError(ShapeError);

	UPhysicsAsset* PhysicsAsset = nullptr;
	USkeletalMesh* Mesh = nullptr;
	if (auto Err = MCPPhysicsAssetGeometry::ResolveAssetAndMesh(AssetPath, MeshOverride, PhysicsAsset, Mesh)) return Err;
	if (auto Err = MCPPhysicsAssetGeometry::RequireMesh(PhysicsAsset, Mesh)) return Err;
	const FName Bone(*BoneString);
	if (PhysicsAsset->FindBodyIndex(Bone) != INDEX_NONE)
	{
		return MCPError(FString::Printf(TEXT("%s already has a body for %s; change its shapes with set_physics_asset_body_shapes"), *PhysicsAsset->GetName(), *BoneString));
	}
	const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
	const int32 BoneIndex = Ref.FindRawBoneIndex(Bone);
	if (BoneIndex == INDEX_NONE) return MCPError(FString::Printf(TEXT("'%s' is not a bone of %s"), *BoneString, *Mesh->GetPathName()));
	const TArray<FTransform> BindPose = MCPSkinSection::BindPose(Ref);

	// The shapes given, or one capsule fitted to the vertices weighted to the bone.
	FKAggregateGeom Geom;
	bool bFitted = false;
	int32 FitVertexCount = 0;
	if (Shapes.Sphyls.IsSet() || Shapes.Spheres.IsSet() || Shapes.Boxes.IsSet())
	{
		Geom = Apply(Geom, Shapes);
		if (Geom.GetElementCount() == 0) return MCPError(TEXT("The shape lists are all empty; give at least one shape, or omit them all to fit a capsule"));
	}
	else
	{
		TArray<TArray<FVector>> PerBone;
		if (auto Err = MCPPhysicsAssetGeometry::VerticesPerBone(Mesh, LodIndex, FitMinWeight, PerBone)) return Err;
		TArray<FVector> Local;
		for (const FVector& Point : PerBone[BoneIndex]) Local.Add(BindPose[BoneIndex].InverseTransformPosition(Point));
		FitVertexCount = Local.Num();
		const MCPPhysicsAssetGeometry::FCapsuleFit Fit = MCPPhysicsAssetGeometry::FitCapsule(Local);
		if (!Fit.bValid)
		{
			return MCPError(FString::Printf(TEXT("Only %d vertices weigh at least %g on %s, too few to fit a capsule; lower fitMinWeight or pass sphyls, spheres or boxes"),
				FitVertexCount, FitMinWeight, *BoneString));
		}
		FKSphylElem Capsule(static_cast<float>(Fit.Radius), static_cast<float>(Fit.Length));
		Capsule.Center = Fit.Center;
		Capsule.Rotation = Fit.Rotation;
		Geom.SphylElems.Add(Capsule);
		bFitted = true;
	}

	// The body the new one is constrained to.
	FName Parent = NAME_None;
	if (!ParentString.IsEmpty())
	{
		Parent = FName(*ParentString);
		if (PhysicsAsset->FindBodyIndex(Parent) == INDEX_NONE)
		{
			return MCPError(FString::Printf(TEXT("parentBoneName %s has no body on %s"), *ParentString, *PhysicsAsset->GetName()));
		}
	}
	else
	{
		Parent = ParentWithBody(PhysicsAsset, Ref, Bone);
	}
	const int32 ParentBone = Parent.IsNone() ? INDEX_NONE : Ref.FindRawBoneIndex(Parent);
	const bool bMakeConstraint = bConstraint && ParentBone != INDEX_NONE;

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("physicsAssetPath"), PhysicsAsset->GetPathName());
	Result->SetStringField(TEXT("skeletalMeshPath"), Mesh->GetPathName());
	Result->SetStringField(TEXT("boneName"), BoneString);
	Result->SetStringField(TEXT("space"), TEXT("bone"));
	SetShapeLists(Result, Geom, false);
	Result->SetObjectField(TEXT("componentSpace"), ComponentSpaceJson(Geom, BindPose[BoneIndex]));
	Result->SetBoolField(TEXT("fitted"), bFitted);
	if (bFitted)
	{
		Result->SetNumberField(TEXT("fitVertexCount"), FitVertexCount);
		Result->SetNumberField(TEXT("fitMinWeight"), FitMinWeight);
	}
	TSharedPtr<FJsonObject> ConstraintJson = MakeShared<FJsonObject>();
	ConstraintJson->SetBoolField(TEXT("created"), bMakeConstraint && !bDryRun);
	if (!Parent.IsNone()) ConstraintJson->SetStringField(TEXT("parentBoneName"), Parent.ToString());
	if (!bConstraint) ConstraintJson->SetStringField(TEXT("note"), TEXT("createConstraint=false: the body moves on its own"));
	else if (ParentBone == INDEX_NONE) ConstraintJson->SetStringField(TEXT("note"), TEXT("No ancestor of the bone has a body, so the new body is a root and has no constraint"));
	Result->SetObjectField(TEXT("constraint"), ConstraintJson);

	if (bDryRun)
	{
		Result->SetBoolField(TEXT("dryRun"), true);
		Result->SetBoolField(TEXT("saved"), false);
		MCPSetNoRollback(Result, TEXT("dryRun changed nothing."));
		return MCPResult(Result);
	}
	if (bSave)
	{
		if (auto Blocked = MCPAssetWriteBlockedError(PhysicsAsset, PhysicsAsset->GetPathName(), TEXT("add a body to this physics asset"))) return Blocked;
	}

	int32 BodyIndex = INDEX_NONE;
	{
		const FScopedTransaction Transaction(NSLOCTEXT("UE_MCP", "AddPhysicsAssetBody", "Add Physics Asset Body"));
		PhysicsAsset->Modify();
		// What FPhysicsAssetUtils::CreateNewBody sets on a new body.
		USkeletalBodySetup* Body = NewObject<USkeletalBodySetup>(PhysicsAsset, NAME_None, RF_Transactional);
		Body->CollisionTraceFlag = CTF_UseSimpleAsComplex;
		Body->PhysicsType = PhysType_Default;
		Body->BoneName = Bone;
		Body->AggGeom = Geom;
		BodyIndex = PhysicsAsset->SkeletalBodySetups.Add(Body);
		PhysicsAsset->UpdateBodySetupIndexMap();
		PhysicsAsset->UpdateBoundsBodiesArray();
		Body->InvalidatePhysicsData();
		Body->CreatePhysicsMeshes();
		if (bMakeConstraint)
		{
			// The joint sits at the child bone's origin, limited on every angular axis,
			// as the engine's physics asset generation creates it.
			UPhysicsConstraintTemplate* Constraint = NewObject<UPhysicsConstraintTemplate>(PhysicsAsset, NAME_None, RF_Transactional);
			FConstraintInstance& Instance = Constraint->DefaultInstance;
			Instance.JointName = Bone;
			Instance.ConstraintBone1 = Bone;
			Instance.ConstraintBone2 = Parent;
			Instance.SetAngularSwing1Motion(EAngularConstraintMotion::ACM_Limited);
			Instance.SetAngularSwing2Motion(EAngularConstraintMotion::ACM_Limited);
			Instance.SetAngularTwistMotion(EAngularConstraintMotion::ACM_Limited);
			Instance.SetRefFrame(EConstraintFrame::Frame1, FTransform::Identity);
			Instance.SetRefFrame(EConstraintFrame::Frame2, BindPose[BoneIndex].GetRelativeTransform(BindPose[ParentBone]));
			Constraint->SetDefaultProfile(Instance);
			PhysicsAsset->ConstraintSetup.Add(Constraint);
			PhysicsAsset->DisableCollision(BodyIndex, PhysicsAsset->FindBodyIndex(Parent));
		}
		PhysicsAsset->RefreshPhysicsAssetChange();
		PhysicsAsset->MarkPackageDirty();
	}

	Result->SetNumberField(TEXT("bodyIndex"), BodyIndex);
	Result->SetNumberField(TEXT("bodyCount"), PhysicsAsset->SkeletalBodySetups.Num());
	Result->SetBoolField(TEXT("dryRun"), false);
	MCPSetCreated(Result);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), PhysicsAsset->GetPathName());
	Payload->SetStringField(TEXT("boneName"), BoneString);
	Payload->SetBoolField(TEXT("save"), bSave);
	MCPSetRollback(Result, TEXT("remove_physics_asset_body"), Payload);
	SaveIfChanged(PhysicsAsset, bSave, 1, TEXT("body"), Result);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAnimationHandlers::RemovePhysicsAssetBody(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPPhysicsAssetEdit;
	using namespace MCPPhysicsAssetShapes;
	using namespace MCPPhysicsAssetBodies;

	// Every parameter is read before anything can fail (#1057).
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("boneName"), TEXT("save") });
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	FString BoneString;
	if (auto Err = RequireString(Params, TEXT("boneName"), BoneString)) return Err;
	const bool bSave = OptionalBool(Params, TEXT("save"), true);

	UPhysicsAsset* PhysicsAsset = nullptr;
	if (auto Err = Resolve(AssetPath, PhysicsAsset)) return Err;
	const int32 BodyIndex = PhysicsAsset->FindBodyIndex(FName(*BoneString));
	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("physicsAssetPath"), PhysicsAsset->GetPathName());
	Result->SetStringField(TEXT("boneName"), BoneString);
	if (BodyIndex == INDEX_NONE)
	{
		// Already gone: a replayed removal is a no-op, not a failure.
		Result->SetBoolField(TEXT("alreadyDeleted"), true);
		Result->SetBoolField(TEXT("saved"), false);
		MCPSetNoRollback(Result, TEXT("There was no body for the bone, so nothing was removed."));
		return MCPResult(Result);
	}
	if (bSave)
	{
		if (auto Blocked = MCPAssetWriteBlockedError(PhysicsAsset, PhysicsAsset->GetPathName(), TEXT("remove a body from this physics asset"))) return Blocked;
	}

	USkeletalBodySetup* Body = PhysicsAsset->SkeletalBodySetups[BodyIndex];
	const FKAggregateGeom Geom = Body->AggGeom;
	FName Parent = NAME_None;
	for (const UPhysicsConstraintTemplate* Constraint : PhysicsAsset->ConstraintSetup)
	{
		if (Constraint && Constraint->DefaultInstance.ConstraintBone1 == Body->BoneName) Parent = Constraint->DefaultInstance.ConstraintBone2;
	}
	TArray<FString> RemovedConstraints;
	{
		const FScopedTransaction Transaction(NSLOCTEXT("UE_MCP", "RemovePhysicsAssetBody", "Remove Physics Asset Body"));
		PhysicsAsset->Modify();
		RemovedConstraints = DestroyBody(PhysicsAsset, BodyIndex);
		PhysicsAsset->RefreshPhysicsAssetChange();
		PhysicsAsset->MarkPackageDirty();
	}

	Result->SetBoolField(TEXT("deleted"), true);
	Result->SetNumberField(TEXT("bodyCount"), PhysicsAsset->SkeletalBodySetups.Num());
	Result->SetArrayField(TEXT("removedConstraints"), MCPStringListToJson(RemovedConstraints));
	SetShapeLists(Result, Geom, false);
	// The rollback adds the body back with its sphere, box and capsule shapes and a
	// default limited joint to its old parent; tuned joint limits come back as defaults.
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), PhysicsAsset->GetPathName());
	Payload->SetStringField(TEXT("boneName"), BoneString);
	Payload->SetArrayField(TEXT("sphyls"), SphylsJson(Geom));
	Payload->SetArrayField(TEXT("spheres"), SpheresJson(Geom));
	Payload->SetArrayField(TEXT("boxes"), BoxesJson(Geom));
	if (!Parent.IsNone()) Payload->SetStringField(TEXT("parentBoneName"), Parent.ToString());
	Payload->SetBoolField(TEXT("createConstraint"), !Parent.IsNone());
	Payload->SetBoolField(TEXT("save"), bSave);
	MCPSetRollback(Result, TEXT("add_physics_asset_body"), Payload);
	Result->SetStringField(TEXT("rollbackNote"), TEXT("The rollback restores the body's capsules, spheres and boxes and a limited joint to its old parent; tapered capsules, convex hulls and tuned joint limits are not carried."));
	SaveIfChanged(PhysicsAsset, bSave, 1, TEXT("body removal"), Result);
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// read_anim_blueprint
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAnimationHandlers::ReadAnimBlueprint(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	UObject* LoadedAsset = MCPLoadAssetObject(AssetPath);
	UAnimBlueprint* AnimBP = Cast<UAnimBlueprint>(LoadedAsset);
	if (!AnimBP)
	{
		return LoadedAsset
			? MCPAssetWrongTypeError(AssetPath, LoadedAsset, TEXT("AnimBlueprint"))
			: MCPAssetNotFoundError(AssetPath);
	}

	auto Result = MCPSuccess();

	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("name"), AnimBP->GetName());
	Result->SetStringField(TEXT("class"), AnimBP->GetClass()->GetName());

	// Target skeleton
	USkeleton* TargetSkeleton = AnimBP->TargetSkeleton.Get();
	if (TargetSkeleton)
	{
		Result->SetStringField(TEXT("targetSkeleton"), TargetSkeleton->GetPathName());
	}
	else
	{
		Result->SetField(TEXT("targetSkeleton"), MakeShared<FJsonValueNull>());
	}

	// Parent class
	UClass* ParentClass = AnimBP->ParentClass;
	if (ParentClass)
	{
		Result->SetStringField(TEXT("parentClass"), ParentClass->GetName());
	}
	else
	{
		Result->SetField(TEXT("parentClass"), MakeShared<FJsonValueNull>());
	}

	// Groups
	TArray<TSharedPtr<FJsonValue>> GroupsArray;
	for (const FAnimGroupInfo& Group : AnimBP->Groups)
	{
		GroupsArray.Add(MakeShared<FJsonValueString>(Group.Name.ToString()));
	}
	Result->SetArrayField(TEXT("groups"), GroupsArray);

	// Variables from the generated class
	TArray<TSharedPtr<FJsonValue>> VariablesArray;
	UAnimBlueprintGeneratedClass* GenClass = Cast<UAnimBlueprintGeneratedClass>(AnimBP->GeneratedClass);
	if (GenClass)
	{
		for (TFieldIterator<FProperty> PropIt(GenClass, EFieldIteratorFlags::ExcludeSuper); PropIt; ++PropIt)
		{
			FProperty* Prop = *PropIt;
			if (!Prop) continue;

			TSharedPtr<FJsonObject> VarObj = MakeShared<FJsonObject>();
			VarObj->SetStringField(TEXT("name"), Prop->GetName());
			VarObj->SetStringField(TEXT("type"), Prop->GetCPPType());
			VariablesArray.Add(MakeShared<FJsonValueObject>(VarObj));
		}
	}
	Result->SetArrayField(TEXT("variables"), VariablesArray);

	// State machine names from the anim graph
	TArray<TSharedPtr<FJsonValue>> StateMachinesArray;
	if (GenClass)
	{
		for (const FBakedAnimationStateMachine& SM : GenClass->BakedStateMachines)
		{
			StateMachinesArray.Add(MakeShared<FJsonValueString>(SM.MachineName.ToString()));
		}
	}
	Result->SetArrayField(TEXT("stateMachines"), StateMachinesArray);

	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// read_anim_montage
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAnimationHandlers::ReadAnimMontage(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	UAnimMontage* Montage = LoadAssetByPath<UAnimMontage>(AssetPath);
	if (!Montage)
	{
		return MCPAssetLoadError(AssetPath, TEXT("AnimMontage"));
	}

	auto Result = MCPSuccess();

	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("name"), Montage->GetName());
	Result->SetStringField(TEXT("class"), Montage->GetClass()->GetName());

	// Blend in / blend out times
	Result->SetNumberField(TEXT("blendIn"), Montage->BlendIn.GetBlendTime());
	Result->SetNumberField(TEXT("blendOut"), Montage->BlendOut.GetBlendTime());

	// Sequence length and rate scale
	Result->SetNumberField(TEXT("sequenceLength"), Montage->GetPlayLength());
	Result->SetNumberField(TEXT("rateScale"), Montage->RateScale);

	// Composite sections
	TArray<TSharedPtr<FJsonValue>> SectionsArray;
	for (const FCompositeSection& Section : Montage->CompositeSections)
	{
		TSharedPtr<FJsonObject> SecObj = MakeShared<FJsonObject>();
		SecObj->SetStringField(TEXT("name"), Section.SectionName.ToString());
		SecObj->SetNumberField(TEXT("startTime"), Section.GetTime());
		SecObj->SetStringField(TEXT("nextSection"), Section.NextSectionName.ToString());
		SectionsArray.Add(MakeShared<FJsonValueObject>(SecObj));
	}
	Result->SetArrayField(TEXT("sections"), SectionsArray);

	// Notifies
	TArray<TSharedPtr<FJsonValue>> NotifiesArray;
	for (const FAnimNotifyEvent& NotifyEvent : Montage->Notifies)
	{
		TSharedPtr<FJsonObject> NotifyObj = MakeShared<FJsonObject>();
		NotifyObj->SetStringField(TEXT("name"), NotifyEvent.NotifyName.ToString());
		NotifyObj->SetNumberField(TEXT("triggerTime"), NotifyEvent.GetTriggerTime());
		NotifyObj->SetNumberField(TEXT("duration"), NotifyEvent.GetDuration());
		if (NotifyEvent.Notify)
		{
			NotifyObj->SetStringField(TEXT("class"), NotifyEvent.Notify->GetClass()->GetName());
			NotifyObj->SetStringField(TEXT("objectPath"), NotifyEvent.Notify->GetPathName());
			NotifyObj->SetObjectField(TEXT("properties"), MCPAnimNotify::EditableProperties(NotifyEvent.Notify));
		}
		// objectPath is the placed instance, editable in place with editor(set_property).
		if (NotifyEvent.NotifyStateClass)
		{
			NotifyObj->SetStringField(TEXT("notifyStateClass"), NotifyEvent.NotifyStateClass->GetClass()->GetName());
			NotifyObj->SetStringField(TEXT("objectPath"), NotifyEvent.NotifyStateClass->GetPathName());
			NotifyObj->SetObjectField(TEXT("properties"), MCPAnimNotify::EditableProperties(NotifyEvent.NotifyStateClass));
		}
		NotifiesArray.Add(MakeShared<FJsonValueObject>(NotifyObj));
	}
	Result->SetArrayField(TEXT("notifies"), NotifiesArray);
	Result->SetArrayField(TEXT("notifyStates"), MCPAnimNotify::ListNotifyStates(Montage));

	// Slot anim tracks
	TArray<TSharedPtr<FJsonValue>> SlotTracksArray;
	for (const FSlotAnimationTrack& SlotTrack : Montage->SlotAnimTracks)
	{
		TSharedPtr<FJsonObject> TrackObj = MakeShared<FJsonObject>();
		TrackObj->SetStringField(TEXT("slotName"), SlotTrack.SlotName.ToString());

		TArray<TSharedPtr<FJsonValue>> SegmentsArray;
		for (const FAnimSegment& Segment : SlotTrack.AnimTrack.AnimSegments)
		{
			TSharedPtr<FJsonObject> SegObj = MakeShared<FJsonObject>();
			if (Segment.GetAnimReference())
			{
				SegObj->SetStringField(TEXT("animation"), Segment.GetAnimReference()->GetPathName());
			}
			else
			{
				SegObj->SetField(TEXT("animation"), MakeShared<FJsonValueNull>());
			}
			SegObj->SetNumberField(TEXT("startPos"), Segment.AnimStartTime);
			SegObj->SetNumberField(TEXT("endPos"), Segment.AnimEndTime);
			SegmentsArray.Add(MakeShared<FJsonValueObject>(SegObj));
		}
		TrackObj->SetArrayField(TEXT("segments"), SegmentsArray);
		SlotTracksArray.Add(MakeShared<FJsonValueObject>(TrackObj));
	}
	Result->SetArrayField(TEXT("slotAnimTracks"), SlotTracksArray);

	return MCPResult(Result);
}
TSharedPtr<FJsonValue> FAnimationHandlers::CreateAnimBlueprint(const TSharedPtr<FJsonObject>& Params)
{
	FString Name;
	if (auto Err = RequireString(Params, TEXT("name"), Name)) return Err;

	FString SkeletonPath;
	if (auto Err = RequireString(Params, TEXT("skeletonPath"), SkeletonPath)) return Err;

	FString PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game/Animations"));
	FString ParentClassName = OptionalString(Params, TEXT("parentClass"));
	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));

	UObject* SkeletonAsset = MCPLoadAssetObject(SkeletonPath);
	USkeleton* Skeleton = Cast<USkeleton>(SkeletonAsset);
	if (!Skeleton)
	{
		return MCPError(FString::Printf(TEXT("Failed to load Skeleton at '%s'"), *SkeletonPath));
	}

	UAnimBlueprintFactory* Factory = NewObject<UAnimBlueprintFactory>();
	Factory->TargetSkeleton = Skeleton;

	if (!ParentClassName.IsEmpty())
	{
		UClass* FoundClass = FindFirstObject<UClass>(*ParentClassName);
		if (FoundClass && FoundClass->IsChildOf(UAnimInstance::StaticClass()))
		{
			Factory->ParentClass = FoundClass;
		}
	}

	auto Created = MCPCreateAssetIdempotent<UAnimBlueprint>(Name, PackagePath, OnConflict, TEXT("AnimBlueprint"), Factory);
	if (Created.EarlyReturn) return Created.EarlyReturn;

	auto Result = MCPSuccess();
	MCPAnimSaveOutcome(Result, Created.Asset, Created.Asset->GetPathName());
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("path"), Created.Asset->GetPathName());
	Result->SetStringField(TEXT("name"), Created.Asset->GetName());
	Result->SetStringField(TEXT("class"), Created.Asset->GetClass()->GetName());
	MCPSetDeleteAssetRollback(Result, Created.Asset->GetPathName());

	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// create_montage
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAnimationHandlers::CreateMontage(const TSharedPtr<FJsonObject>& Params)
{
	FString Name;
	if (auto Err = RequireString(Params, TEXT("name"), Name)) return Err;

	FString AnimSequencePath;
	if (auto Err = RequireString(Params, TEXT("animSequencePath"), AnimSequencePath)) return Err;

	FString PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game/Animations"));
	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));

	UAnimSequence* SourceSequence = LoadAssetByPath<UAnimSequence>(AnimSequencePath);
	if (!SourceSequence)
	{
		return MCPError(FString::Printf(TEXT("Failed to load AnimSequence at '%s'"), *AnimSequencePath));
	}

	UAnimMontageFactory* Factory = NewObject<UAnimMontageFactory>();
	Factory->TargetSkeleton = SourceSequence->GetSkeleton();
	Factory->SourceAnimation = SourceSequence;

	auto Created = MCPCreateAssetIdempotent<UAnimMontage>(Name, PackagePath, OnConflict, TEXT("AnimMontage"), Factory);
	if (Created.EarlyReturn) return Created.EarlyReturn;

	auto Result = MCPSuccess();
	MCPAnimSaveOutcome(Result, Created.Asset, Created.Asset->GetPathName());
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("path"), Created.Asset->GetPathName());
	Result->SetStringField(TEXT("name"), Created.Asset->GetName());
	Result->SetStringField(TEXT("class"), Created.Asset->GetClass()->GetName());
	MCPSetDeleteAssetRollback(Result, Created.Asset->GetPathName());

	return MCPResult(Result);
}

namespace
{
	bool MontageBatchCallSucceeded(const TSharedPtr<FJsonValue>& Response, FString& OutError)
	{
		if (!Response.IsValid() || Response->Type != EJson::Object)
		{
			OutError = TEXT("Handler returned an invalid response");
			return false;
		}

		const TSharedPtr<FJsonObject> Object = Response->AsObject();
		bool bSuccess = false;
		if (!Object.IsValid() || !Object->TryGetBoolField(TEXT("success"), bSuccess) || !bSuccess)
		{
			if (!Object.IsValid() || !Object->TryGetStringField(TEXT("error"), OutError))
			{
				OutError = TEXT("Handler reported failure without an error message");
			}
			return false;
		}
		return true;
	}

	void CopyOptionalNumber(
		const TSharedPtr<FJsonObject>& Source,
		const TCHAR* Field,
		const TSharedPtr<FJsonObject>& Destination)
	{
		double Value = 0.0;
		if (Source->TryGetNumberField(Field, Value))
		{
			Destination->SetNumberField(Field, Value);
		}
	}

	bool SaveMontagePackage(const FString& AssetPath, FString& OutError)
	{
		UAnimMontage* Montage = LoadAssetByPath<UAnimMontage>(AssetPath);
		if (!Montage)
		{
			OutError = FString::Printf(TEXT("Failed to reload authored montage '%s' for saving"), *AssetPath);
			return false;
		}

		FString SaveError;
		if (!SaveAssetPackageChecked(Montage, SaveError))
		{
			OutError = FString::Printf(
				TEXT("Failed to save authored montage package '%s': %s"),
				*Montage->GetOutermost()->GetName(), *SaveError);
			return false;
		}
		return true;
	}
}

// Batch-author montages with deterministic per-item results. Existing montages
// are configured in place, while newly-created montages are included in a
// delete_asset_batch rollback descriptor.
TSharedPtr<FJsonValue> FAnimationHandlers::AuthorMontagesBatch(const TSharedPtr<FJsonObject>& Params)
{
	const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
	if (!TryGetArrayParam(Params, TEXT("items"), Items) || !Items)
	{
		return MCPError(TEXT("Missing 'items' array"));
	}

	TArray<TSharedPtr<FJsonValue>> ItemResults;
	TArray<TSharedPtr<FJsonValue>> CreatedPaths;
	int32 Succeeded = 0;
	int32 Failed = 0;

	for (int32 ItemIndex = 0; ItemIndex < Items->Num(); ++ItemIndex)
	{
		const TSharedPtr<FJsonObject> Item = (*Items)[ItemIndex].IsValid()
			? (*Items)[ItemIndex]->AsObject()
			: nullptr;
		TSharedPtr<FJsonObject> ItemResult = MakeShared<FJsonObject>();
		ItemResult->SetNumberField(TEXT("index"), ItemIndex);

		FString Name;
		FString SequencePath;
		if (!Item.IsValid() ||
			!Item->TryGetStringField(TEXT("name"), Name) || Name.IsEmpty() ||
			!Item->TryGetStringField(TEXT("animSequencePath"), SequencePath) || SequencePath.IsEmpty())
		{
			ItemResult->SetBoolField(TEXT("success"), false);
			ItemResult->SetStringField(TEXT("stage"), TEXT("validate"));
			ItemResult->SetStringField(TEXT("error"), TEXT("Each item requires non-empty 'name' and 'animSequencePath'"));
			ItemResults.Add(MakeShared<FJsonValueObject>(ItemResult));
			++Failed;
			continue;
		}

		// create_montage treats every value but "error" as skip, so a typo would
		// silently skip; refuse it here instead.
		const FString ItemOnConflict = OptionalString(Item, TEXT("onConflict"), TEXT("skip"));
		if (ItemOnConflict != TEXT("skip") && ItemOnConflict != TEXT("error"))
		{
			ItemResult->SetBoolField(TEXT("success"), false);
			ItemResult->SetStringField(TEXT("name"), Name);
			ItemResult->SetStringField(TEXT("stage"), TEXT("validate"));
			ItemResult->SetStringField(TEXT("error"), FString::Printf(TEXT("onConflict '%s' is not valid; use skip or error"), *ItemOnConflict));
			ItemResults.Add(MakeShared<FJsonValueObject>(ItemResult));
			++Failed;
			continue;
		}

		const FString PackagePath = OptionalString(Item, TEXT("packagePath"), TEXT("/Game/Animations"));
		const FString MontagePath = PackagePath + TEXT("/") + Name;
		const bool bExistedBefore = UEditorAssetLibrary::DoesAssetExist(MontagePath);

		TSharedPtr<FJsonObject> CreateParams = MakeShared<FJsonObject>();
		CreateParams->SetStringField(TEXT("name"), Name);
		CreateParams->SetStringField(TEXT("animSequencePath"), SequencePath);
		CreateParams->SetStringField(TEXT("packagePath"), PackagePath);
		CreateParams->SetStringField(TEXT("onConflict"), ItemOnConflict);

		FString Error;
		// Which authoring step a failure came from. Every step below writes to
		// the same montage, so the sub-handler's message alone ("Failed to load
		// AnimMontage at ...") does not say what the caller got wrong.
		FString Stage;
		if (!MontageBatchCallSucceeded(FAnimationHandlers::CreateMontage(CreateParams), Error))
		{
			ItemResult->SetBoolField(TEXT("success"), false);
			ItemResult->SetStringField(TEXT("name"), Name);
			ItemResult->SetStringField(TEXT("stage"), TEXT("create"));
			ItemResult->SetStringField(TEXT("error"), Error);
			ItemResults.Add(MakeShared<FJsonValueObject>(ItemResult));
			++Failed;
			continue;
		}

		bool bItemSuccess = true;
		const FString SlotName = OptionalString(Item, TEXT("slotName"));
		if (!SlotName.IsEmpty())
		{
			TSharedPtr<FJsonObject> SlotParams = MakeShared<FJsonObject>();
			SlotParams->SetStringField(TEXT("assetPath"), MontagePath);
			SlotParams->SetStringField(TEXT("slotName"), SlotName);
			double TrackIndex = 0.0;
			if (Item->TryGetNumberField(TEXT("trackIndex"), TrackIndex))
			{
				SlotParams->SetNumberField(TEXT("trackIndex"), TrackIndex);
			}
			bItemSuccess = MontageBatchCallSucceeded(FAnimationHandlers::SetMontageSlot(SlotParams), Error);
			if (!bItemSuccess) Stage = TEXT("slot");
		}

		TSharedPtr<FJsonObject> PropertyParams = MakeShared<FJsonObject>();
		PropertyParams->SetStringField(TEXT("assetPath"), MontagePath);
		CopyOptionalNumber(Item, TEXT("rateScale"), PropertyParams);
		CopyOptionalNumber(Item, TEXT("blendIn"), PropertyParams);
		CopyOptionalNumber(Item, TEXT("blendOut"), PropertyParams);
		CopyOptionalNumber(Item, TEXT("sequenceLength"), PropertyParams);
		if (bItemSuccess && PropertyParams->Values.Num() > 1)
		{
			bItemSuccess = MontageBatchCallSucceeded(FAnimationHandlers::SetMontageProperties(PropertyParams), Error);
			if (!bItemSuccess) Stage = TEXT("properties");
		}

		const TArray<TSharedPtr<FJsonValue>>* Sections = nullptr;
		if (bItemSuccess && Item->TryGetArrayField(TEXT("sections"), Sections) && Sections)
		{
			for (const TSharedPtr<FJsonValue>& SectionValue : *Sections)
			{
				const TSharedPtr<FJsonObject> Section = SectionValue.IsValid() ? SectionValue->AsObject() : nullptr;
				FString SectionName;
				if (!Section.IsValid() || !Section->TryGetStringField(TEXT("sectionName"), SectionName))
				{
					bItemSuccess = false;
					Stage = TEXT("sections");
					Error = TEXT("Each section requires 'sectionName'");
					break;
				}
				TSharedPtr<FJsonObject> SectionParams = MakeShared<FJsonObject>();
				SectionParams->SetStringField(TEXT("assetPath"), MontagePath);
				SectionParams->SetStringField(TEXT("sectionName"), SectionName);
				CopyOptionalNumber(Section, TEXT("startTime"), SectionParams);
				FString LinkedSection;
				if (Section->TryGetStringField(TEXT("linkedSection"), LinkedSection))
				{
					SectionParams->SetStringField(TEXT("linkedSection"), LinkedSection);
				}
				if (!MontageBatchCallSucceeded(FAnimationHandlers::AddMontageSection(SectionParams), Error))
				{
					bItemSuccess = false;
					Stage = TEXT("sections");
					break;
				}
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* Notifies = nullptr;
		if (bItemSuccess && Item->TryGetArrayField(TEXT("notifies"), Notifies) && Notifies)
		{
			for (const TSharedPtr<FJsonValue>& NotifyValue : *Notifies)
			{
				const TSharedPtr<FJsonObject> Notify = NotifyValue.IsValid() ? NotifyValue->AsObject() : nullptr;
				FString NotifyName;
				double TriggerTime = 0.0;
				if (!Notify.IsValid() ||
					!Notify->TryGetStringField(TEXT("notifyName"), NotifyName) ||
					!Notify->TryGetNumberField(TEXT("triggerTime"), TriggerTime))
				{
					bItemSuccess = false;
					Stage = TEXT("notifies");
					Error = TEXT("Each notify requires 'notifyName' and numeric 'triggerTime'");
					break;
				}
				TSharedPtr<FJsonObject> NotifyParams = MakeShared<FJsonObject>();
				NotifyParams->SetStringField(TEXT("assetPath"), MontagePath);
				NotifyParams->SetStringField(TEXT("notifyName"), NotifyName);
				NotifyParams->SetNumberField(TEXT("triggerTime"), TriggerTime);
				FString NotifyClass;
				if (Notify->TryGetStringField(TEXT("notifyClass"), NotifyClass))
				{
					NotifyParams->SetStringField(TEXT("notifyClass"), NotifyClass);
				}
				const TSharedPtr<FJsonObject>* NotifyProperties = nullptr;
				if (Notify->TryGetObjectField(TEXT("properties"), NotifyProperties) && NotifyProperties)
				{
					NotifyParams->SetObjectField(TEXT("notifyProperties"), *NotifyProperties);
				}
				if (!MontageBatchCallSucceeded(FAnimationHandlers::AddAnimNotify(NotifyParams), Error))
				{
					bItemSuccess = false;
					Stage = TEXT("notifies");
					break;
				}
			}
		}

		if (bItemSuccess)
		{
			bItemSuccess = SaveMontagePackage(MontagePath, Error);
			if (!bItemSuccess) Stage = TEXT("save");
		}

		ItemResult->SetBoolField(TEXT("success"), bItemSuccess);
		ItemResult->SetStringField(TEXT("name"), Name);
		ItemResult->SetStringField(TEXT("assetPath"), MontagePath);
		ItemResult->SetBoolField(TEXT("created"), !bExistedBefore);
		ItemResult->SetBoolField(TEXT("existed"), bExistedBefore);
		if (!bItemSuccess)
		{
			ItemResult->SetStringField(TEXT("stage"), Stage);
			ItemResult->SetStringField(TEXT("error"), Error);
			++Failed;
		}
		else
		{
			++Succeeded;
		}
		if (!bExistedBefore)
		{
			CreatedPaths.Add(MakeShared<FJsonValueString>(MontagePath));
		}
		ItemResults.Add(MakeShared<FJsonValueObject>(ItemResult));
	}

	auto Result = MCPSuccess();
	Result->SetNumberField(TEXT("requested"), Items->Num());
	Result->SetNumberField(TEXT("succeeded"), Succeeded);
	Result->SetNumberField(TEXT("failed"), Failed);
	Result->SetArrayField(TEXT("items"), ItemResults);
	if (CreatedPaths.Num() > 0)
	{
		TSharedPtr<FJsonObject> RollbackPayload = MakeShared<FJsonObject>();
		RollbackPayload->SetArrayField(TEXT("assetPaths"), CreatedPaths);
		MCPSetRollback(Result, TEXT("delete_asset_batch"), RollbackPayload);
	}
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// read_blendspace
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAnimationHandlers::ReadBlendspace(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	UObject* LoadedAsset = MCPLoadAssetObject(AssetPath);
	UBlendSpace* BlendSpace = Cast<UBlendSpace>(LoadedAsset);
	if (!BlendSpace)
	{
		return MCPError(FString::Printf(TEXT("Failed to load BlendSpace at '%s'"), *AssetPath));
	}

	auto Result = MCPSuccess();

	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("name"), BlendSpace->GetName());
	Result->SetStringField(TEXT("class"), BlendSpace->GetClass()->GetName());

	// Skeleton
	USkeleton* Skeleton = BlendSpace->GetSkeleton();
	if (Skeleton)
	{
		Result->SetStringField(TEXT("skeleton"), Skeleton->GetPathName());
	}
	else
	{
		Result->SetField(TEXT("skeleton"), MakeShared<FJsonValueNull>());
	}

	// Axis parameters
	TArray<TSharedPtr<FJsonValue>> AxesArray;
	for (int32 i = 0; i < 2; ++i)
	{
		const FBlendParameter& Param = BlendSpace->GetBlendParameter(i);
		TSharedPtr<FJsonObject> AxisObj = MakeShared<FJsonObject>();
		AxisObj->SetStringField(TEXT("displayName"), Param.DisplayName);
		AxisObj->SetNumberField(TEXT("min"), Param.Min);
		AxisObj->SetNumberField(TEXT("max"), Param.Max);
		AxisObj->SetNumberField(TEXT("gridNum"), Param.GridNum);
		AxesArray.Add(MakeShared<FJsonValueObject>(AxisObj));
	}
	Result->SetArrayField(TEXT("axes"), AxesArray);

	// Sample points
	TArray<TSharedPtr<FJsonValue>> SamplesArray;
	const TArray<FBlendSample>& Samples = BlendSpace->GetBlendSamples();
	for (const FBlendSample& Sample : Samples)
	{
		TSharedPtr<FJsonObject> SampleObj = MakeShared<FJsonObject>();
		if (Sample.Animation)
		{
			SampleObj->SetStringField(TEXT("animation"), Sample.Animation->GetPathName());
		}
		else
		{
			SampleObj->SetField(TEXT("animation"), MakeShared<FJsonValueNull>());
		}

		TSharedPtr<FJsonObject> ValueObj = MakeShared<FJsonObject>();
		ValueObj->SetNumberField(TEXT("x"), Sample.SampleValue.X);
		ValueObj->SetNumberField(TEXT("y"), Sample.SampleValue.Y);
		SampleObj->SetObjectField(TEXT("sampleValue"), ValueObj);
		SampleObj->SetNumberField(TEXT("rateScale"), Sample.RateScale);

		SamplesArray.Add(MakeShared<FJsonValueObject>(SampleObj));
	}
	Result->SetArrayField(TEXT("samples"), SamplesArray);
	Result->SetNumberField(TEXT("sampleCount"), SamplesArray.Num());

	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// add_anim_notify
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAnimationHandlers::AddAnimNotify(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString NotifyName;
	if (auto Err = RequireString(Params, TEXT("notifyName"), NotifyName)) return Err;

	// Every parameter is read before anything can fail (#1057).
	double TriggerTime = 0.0;
	const bool bHasTriggerTime = TryGetNumberParam(Params, TEXT("triggerTime"), TriggerTime);
	FString NotifyClassName = OptionalString(Params, TEXT("notifyClass"));
	const TSharedPtr<FJsonObject>* NotifyProperties = nullptr;
	TryGetObjectParam(Params, TEXT("notifyProperties"), NotifyProperties);
	bool bExplicitBranchingPoint = false;
	const bool bHasBranchingPoint = TryGetBoolParam(Params, TEXT("branchingPoint"), bExplicitBranchingPoint);

	if (!bHasTriggerTime)
	{
		return MCPError(TEXT("Missing 'triggerTime' parameter"));
	}

	// Load the animation asset - could be a montage or a sequence
	UAnimSequenceBase* AnimAsset = LoadAssetByPath<UAnimSequenceBase>(AssetPath);
	if (!AnimAsset)
	{
		return MCPError(FString::Printf(TEXT("Failed to load AnimSequenceBase at '%s'"), *AssetPath));
	}

	// Clamp trigger time to valid range
	float PlayLength = AnimAsset->GetPlayLength();
	float ClampedTime = FMath::Clamp(static_cast<float>(TriggerTime), 0.0f, PlayLength);

	// Idempotency: check for existing notify with same name at same trigger time
	const FName NotifyFName(*NotifyName);
	for (const FAnimNotifyEvent& Existing : AnimAsset->Notifies)
	{
		if (Existing.NotifyName == NotifyFName && FMath::IsNearlyEqual(Existing.GetTime(), ClampedTime, 0.001f))
		{
			auto ExistedRes = MCPSuccess();
			MCPSetExisted(ExistedRes);
			ExistedRes->SetStringField(TEXT("assetPath"), AssetPath);
			ExistedRes->SetStringField(TEXT("notifyName"), NotifyName);
			ExistedRes->SetNumberField(TEXT("triggerTime"), ClampedTime);
			return MCPResult(ExistedRes);
		}
	}

	// If a notify class is specified, try to find and instantiate it
	UAnimNotify* NewNotify = nullptr;
	if (!NotifyClassName.IsEmpty())
	{
		UClass* NotifyClass = LoadObject<UClass>(nullptr, *NotifyClassName);
		if (!NotifyClass)
		{
			NotifyClass = FindFirstObject<UClass>(*NotifyClassName);
		}
		if (!NotifyClass)
		{
			// Try with full path prefix
			NotifyClass = FindFirstObject<UClass>(*(TEXT("AnimNotify_") + NotifyClassName));
		}
		if (NotifyClass && NotifyClass->IsChildOf(UAnimNotify::StaticClass()))
		{
			NewNotify = NewObject<UAnimNotify>(AnimAsset, NotifyClass);
		}
	}

	// notifyProperties writes onto the spawned notify OBJECT, so it only has
	// somewhere to land when notifyClass resolved. Reporting success while
	// quietly dropping the requested values is the failure mode this guards.
	if (NotifyProperties && (*NotifyProperties).IsValid() && (*NotifyProperties)->Values.Num() > 0)
	{
		if (!NewNotify)
		{
			if (NotifyClassName.IsEmpty())
			{
				return MCPError(TEXT("'notifyProperties' requires 'notifyClass': a bare notify event has no notify object to write properties onto"));
			}
			return MCPError(FString::Printf(
				TEXT("notifyClass '%s' did not resolve to a UAnimNotify subclass, so 'notifyProperties' could not be applied"),
				*NotifyClassName));
		}

		for (const auto& JsonEntry : (*NotifyProperties)->Values)
		{
			const TPair<FString, TSharedPtr<FJsonValue>> Entry(JsonEntry.Key, JsonEntry.Value);
			FProperty* Property = NewNotify->GetClass()->FindPropertyByName(FName(*Entry.Key));
			if (!Property)
			{
				return MCPError(FString::Printf(
					TEXT("Notify class '%s' has no property '%s'"),
					*NewNotify->GetClass()->GetName(),
					*Entry.Key));
			}
			FString PropertyError;
			if (!MCPJsonProperty::SetJsonOnProperty(
				Property,
				Property->ContainerPtrToValuePtr<void>(NewNotify),
				Entry.Value,
				PropertyError))
			{
				return MCPError(FString::Printf(
					TEXT("Failed to set notify property '%s': %s"),
					*Entry.Key,
					*PropertyError));
			}
		}
	}

	// Create the notify event
	FAnimNotifyEvent& NewEvent = AnimAsset->Notifies.AddDefaulted_GetRef();
	NewEvent.NotifyName = FName(*NotifyName);
	// Persona keys a notify node's identity by Guid. Left at the default zero
	// Guid, every notify added here shares one, so in an editor that already has
	// the asset open, selecting one selects them all and details-panel edits land
	// on the wrong notify. PostSerialize repairs it on the next load, which is
	// why it only shows in the session that added them.
	NewEvent.Guid = FGuid::NewGuid();
	NewEvent.Link(AnimAsset, ClampedTime);
	NewEvent.TriggerTimeOffset = GetTriggerTimeOffsetForType(AnimAsset->CalculateOffsetForNotify(ClampedTime));
	NewEvent.TrackIndex = 0;

	if (NewNotify)
	{
		NewEvent.Notify = NewNotify;
		// What the Persona notify track sets when it places a notify.
		NewEvent.TriggerWeightThreshold = NewNotify->GetDefaultTriggerWeightThreshold();

		// #528: UAnimNotify_PlayMontageNotify::BranchingPointNotify broadcasts the
		// NOTIFY OBJECT's own NotifyName, not the FAnimNotifyEvent's. We only set
		// the event name above, so any name-based routing in user code received
		// 'None'. Mirror the requested name onto the notify object's NotifyName
		// property (present on PlayMontageNotify / PlayMontageNotifyWindow) so
		// OnPlayMontageNotifyBegin broadcasts the correct name.
		if (FNameProperty* NameProp = CastField<FNameProperty>(NewNotify->GetClass()->FindPropertyByName(TEXT("NotifyName"))))
		{
			NameProp->SetPropertyValue_InContainer(NewNotify, NotifyFName);
		}
	}

	// #880: a notify only becomes a branching point when its event says so.
	// FAnimNotifyEvent::MontageTickType defaults to Queued, and
	// UAnimMontage::RefreshBranchingPointMarkers only records the events whose
	// tick type is BranchingPoint - so a PlayMontageNotify added with the
	// default left BranchingPointMarkers empty and
	// UAnimNotify_PlayMontageNotify::BranchingPointNotify, the only thing that
	// broadcasts OnPlayMontageNotifyBegin, was never reached. #528 set the name
	// the delegate carries; this sets the tick type that gets it called.
	//
	// Montage notifies whose class is one of the PlayMontageNotify pair default
	// to BranchingPoint because that is the only tick type at which they do
	// anything. Everything else keeps the engine's Queued default, which is the
	// cheaper tick. `branchingPoint` overrides either way.
	const bool bIsMontage = AnimAsset->IsA<UAnimMontage>();
	bool bWantBranchingPoint = false;
	if (bIsMontage && NewNotify)
	{
		for (const UClass* NotifyClass = NewNotify->GetClass(); NotifyClass; NotifyClass = NotifyClass->GetSuperClass())
		{
			const FString ClassName = NotifyClass->GetName();
			if (ClassName == TEXT("AnimNotify_PlayMontageNotify") ||
				ClassName == TEXT("AnimNotify_PlayMontageNotifyWindow"))
			{
				bWantBranchingPoint = true;
				break;
			}
		}
	}
	if (bHasBranchingPoint)
	{
		bWantBranchingPoint = bExplicitBranchingPoint;
	}
	if (bWantBranchingPoint)
	{
		NewEvent.MontageTickType = EMontageNotifyTickType::BranchingPoint;
	}

	AnimAsset->SortNotifies();

	// RefreshBranchingPointMarkers itself is private; RefreshCacheData is the
	// public entry that calls it, and it also rebuilds the notify tracks and
	// sync markers the editor caches. PostEditChange alone dispatches a
	// property-changed event with no property attached, which is not the path
	// that rebuilds the cache.
	AnimAsset->RefreshCacheData();
	AnimAsset->PostEditChange();
	AnimAsset->MarkPackageDirty();

	auto Result = MCPSuccess();
	MCPAnimSaveOutcome(Result, AnimAsset, AssetPath);
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("notifyName"), NotifyName);
	Result->SetNumberField(TEXT("triggerTime"), ClampedTime);
	if (NewNotify)
	{
		Result->SetStringField(TEXT("notifyClass"), NewNotify->GetClass()->GetName());
	}
	if (bIsMontage)
	{
		// #880 read back what the refresh produced rather than asserting it
		// happened. BranchingPointMarkers is private, so this goes through the
		// UPROPERTY, which is what the runtime reads too.
		Result->SetBoolField(TEXT("branchingPoint"), bWantBranchingPoint);
		int32 MarkerCount = INDEX_NONE;
		if (const FArrayProperty* MarkersProperty =
			CastField<FArrayProperty>(AnimAsset->GetClass()->FindPropertyByName(TEXT("BranchingPointMarkers"))))
		{
			FScriptArrayHelper Helper(MarkersProperty, MarkersProperty->ContainerPtrToValuePtr<void>(AnimAsset));
			MarkerCount = Helper.Num();
		}
		Result->SetNumberField(TEXT("branchingPointMarkerCount"), MarkerCount);
		if (bWantBranchingPoint && MarkerCount == 0)
		{
			Result->SetStringField(TEXT("branchingPointWarning"),
				TEXT("The notify was added as a branching point but the montage's BranchingPointMarkers cache is empty, so OnPlayMontageNotifyBegin will not broadcast until the montage is reloaded."));
		}
	}
	// #471: paired remove handler now exists.
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), AssetPath);
	Payload->SetStringField(TEXT("notifyName"), NotifyName);
	MCPSetRollback(Result, TEXT("remove_anim_notify"), Payload);

	return MCPResult(Result);
}

// #471: remove notifies by name (and optionally by class). Idempotent -
// returns alreadyDeleted=true if no matching notifies exist. Useful for
// ability/montage migration scripts that need to prune obsolete notify
// instances (AuraFireLoopReady, AuraFire, etc.) before adding new ones.
//
// Params: assetPath, notifyName? (string), notifyClass? (string class name
//         or AnimNotify_ prefixed). Pass either or both - both filters
//         apply (AND). Returns the count and timestamps of removed
//         instances.
TSharedPtr<FJsonValue> FAnimationHandlers::RemoveAnimNotify(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString NotifyName = OptionalString(Params, TEXT("notifyName"));
	FString NotifyClassName = OptionalString(Params, TEXT("notifyClass"));
	if (NotifyName.IsEmpty() && NotifyClassName.IsEmpty())
	{
		return MCPError(TEXT("Pass at least one of 'notifyName' or 'notifyClass'"));
	}

	UAnimSequenceBase* AnimAsset = LoadAssetByPath<UAnimSequenceBase>(AssetPath);
	if (!AnimAsset)
	{
		return MCPError(FString::Printf(TEXT("Failed to load AnimSequenceBase at '%s'"), *AssetPath));
	}

	UClass* MatchClass = nullptr;
	if (!NotifyClassName.IsEmpty())
	{
		MatchClass = FindFirstObject<UClass>(*NotifyClassName);
		if (!MatchClass) MatchClass = FindFirstObject<UClass>(*(TEXT("AnimNotify_") + NotifyClassName));
	}

	const FName NotifyFName(*NotifyName);
	TArray<TSharedPtr<FJsonValue>> RemovedTimes;
	// Everything the paired add action needs to put one of these back, recorded
	// as it is removed. The filter keys on the notify NAME, and Notifies holds
	// notify STATES as well as instant notifies, so the two kinds are recorded
	// apart: a state carries its own class and a duration and comes back through
	// add_anim_notify_state, while add_anim_notify would replace it with a
	// zero-length plain notify.
	TArray<TSharedPtr<FJsonValue>> RemovedNotifies;
	int32 RemovedStateCount = 0;
	bool bFirstIsState = false;
	bool bFirstBranchingPoint = false;
	FString FirstName;
	FString FirstNotifyClass;
	FString FirstStateClass;
	double FirstTime = 0.0;
	double FirstDuration = 0.0;
	for (int32 i = AnimAsset->Notifies.Num() - 1; i >= 0; --i)
	{
		const FAnimNotifyEvent& E = AnimAsset->Notifies[i];
		const bool bNameMatches = NotifyName.IsEmpty() || E.NotifyName == NotifyFName;
		const bool bClassMatches = NotifyClassName.IsEmpty() ||
			(E.Notify && MatchClass && E.Notify->GetClass()->IsChildOf(MatchClass));
		if (bNameMatches && bClassMatches)
		{
			RemovedTimes.Add(MakeShared<FJsonValueNumber>(E.GetTime()));

			const bool bIsState = E.NotifyStateClass != nullptr;
			const bool bIsBranchingPoint = E.MontageTickType == EMontageNotifyTickType::BranchingPoint;
			if (bIsState) ++RemovedStateCount;

			TSharedPtr<FJsonObject> Removed = MakeShared<FJsonObject>();
			Removed->SetStringField(TEXT("kind"), bIsState ? TEXT("notifyState") : TEXT("notify"));
			Removed->SetStringField(TEXT("notifyName"), E.NotifyName.ToString());
			Removed->SetNumberField(TEXT("triggerTime"), E.GetTime());
			if (bIsState)
			{
				Removed->SetStringField(TEXT("notifyStateClass"), E.NotifyStateClass->GetClass()->GetName());
				Removed->SetNumberField(TEXT("duration"), E.GetDuration());
			}
			else if (E.Notify)
			{
				Removed->SetStringField(TEXT("notifyClass"), E.Notify->GetClass()->GetName());
			}
			Removed->SetBoolField(TEXT("branchingPoint"), bIsBranchingPoint);

			if (RemovedNotifies.Num() == 0)
			{
				bFirstIsState = bIsState;
				bFirstBranchingPoint = bIsBranchingPoint;
				FirstName = E.NotifyName.ToString();
				FirstTime = E.GetTime();
				if (bIsState)
				{
					FirstStateClass = E.NotifyStateClass->GetClass()->GetName();
					FirstDuration = E.GetDuration();
				}
				else if (E.Notify)
				{
					FirstNotifyClass = E.Notify->GetClass()->GetName();
				}
			}
			RemovedNotifies.Add(MakeShared<FJsonValueObject>(Removed));

			AnimAsset->Notifies.RemoveAt(i);
		}
	}

	if (RemovedTimes.Num() == 0)
	{
		auto Noop = MCPSuccess();
		Noop->SetBoolField(TEXT("alreadyDeleted"), true);
		Noop->SetStringField(TEXT("assetPath"), AssetPath);
		Noop->SetStringField(TEXT("notifyName"), NotifyName);
		Noop->SetStringField(TEXT("notifyClass"), NotifyClassName);
		return MCPResult(Noop);
	}

	AnimAsset->SortNotifies();
	AnimAsset->PostEditChange();
	AnimAsset->MarkPackageDirty();

	auto Result = MCPSuccess();
	MCPAnimSaveOutcome(Result, AnimAsset, AssetPath);
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("notifyName"), NotifyName);
	Result->SetStringField(TEXT("notifyClass"), NotifyClassName);
	Result->SetNumberField(TEXT("removedCount"), RemovedTimes.Num());
	Result->SetArrayField(TEXT("removedTimes"), RemovedTimes);
	Result->SetArrayField(TEXT("removedNotifies"), RemovedNotifies);
	Result->SetNumberField(TEXT("removedNotifyStateCount"), RemovedStateCount);

	// Each add action puts back ONE entry, so the rollback replays the first
	// removed one and removedNotifies carries the rest, each tagged with the kind
	// that says which add action it needs. The kind decides the method here too:
	// replaying a removed notify STATE through add_anim_notify would swap a
	// windowed state for an instantaneous notify.
	if (bFirstIsState && FirstDuration <= 0.0)
	{
		// add_anim_notify_state refuses a duration of zero or less, so naming it
		// would hand the flow engine a step that errors.
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("The first removed entry is a notify state whose duration is not greater than zero, which add_anim_notify_state refuses, so no inverse call can be named for it. ")
			TEXT("removedNotifies lists every removed entry with its kind, class and duration."));
	}
	else
	{
		TSharedPtr<FJsonObject> Rollback = MakeShared<FJsonObject>();
		Rollback->SetStringField(TEXT("assetPath"), AssetPath);
		Rollback->SetStringField(TEXT("notifyName"), FirstName);
		Rollback->SetNumberField(TEXT("triggerTime"), FirstTime);
		Rollback->SetBoolField(TEXT("branchingPoint"), bFirstBranchingPoint);
		if (bFirstIsState)
		{
			Rollback->SetStringField(TEXT("notifyStateClass"), FirstStateClass);
			Rollback->SetNumberField(TEXT("duration"), FirstDuration);
			MCPSetRollback(Result, TEXT("add_anim_notify_state"), Rollback);
		}
		else
		{
			if (!FirstNotifyClass.IsEmpty()) Rollback->SetStringField(TEXT("notifyClass"), FirstNotifyClass);
			MCPSetRollback(Result, TEXT("add_anim_notify"), Rollback);
		}
		Result->SetBoolField(TEXT("rollbackLossy"), true);
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("The add action re-creates the entry of the same class at the same time (and, for a notify state, over the same duration) with DEFAULT property values, ")
			TEXT("so anything configured on the notify or notify-state object itself is not restored. ")
			TEXT("This call removed %d entr(ies), %d of them notify states, and the rollback replays only the first. ")
			TEXT("The rest are listed in removedNotifies, each with a 'kind' saying which action puts it back: animation(add_notify) for 'notify', animation(add_notify_state) for 'notifyState'."),
			RemovedTimes.Num(), RemovedStateCount));
	}
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// create_blendspace
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAnimationHandlers::CreateBlendspace(const TSharedPtr<FJsonObject>& Params)
{
	FString Name;
	if (auto Err = RequireString(Params, TEXT("name"), Name)) return Err;

	FString SkeletonPath;
	if (auto Err = RequireString(Params, TEXT("skeletonPath"), SkeletonPath)) return Err;

	FString PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game/Animations"));
	FString AxisHorizontal = OptionalString(Params, TEXT("axisHorizontal"), TEXT("Speed"));
	FString AxisVertical = OptionalString(Params, TEXT("axisVertical"), TEXT("Direction"));
	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));

	double HorizontalMin = OptionalNumber(Params, TEXT("horizontalMin"), 0.0);
	double HorizontalMax = OptionalNumber(Params, TEXT("horizontalMax"), 500.0);
	double VerticalMin = OptionalNumber(Params, TEXT("verticalMin"), -180.0);
	double VerticalMax = OptionalNumber(Params, TEXT("verticalMax"), 180.0);

	UObject* SkeletonAsset = MCPLoadAssetObject(SkeletonPath);
	USkeleton* Skeleton = Cast<USkeleton>(SkeletonAsset);
	if (!Skeleton)
	{
		return MCPError(FString::Printf(TEXT("Failed to load Skeleton at '%s'"), *SkeletonPath));
	}

	UBlendSpaceFactoryNew* Factory = NewObject<UBlendSpaceFactoryNew>();
	Factory->TargetSkeleton = Skeleton;

	auto Created = MCPCreateAssetIdempotent<UBlendSpace>(Name, PackagePath, OnConflict, TEXT("BlendSpace"), Factory);
	if (Created.EarlyReturn) return Created.EarlyReturn;

	UBlendSpace* BlendSpace = Created.Asset;
	FBlendParameter& BlendParam0 = const_cast<FBlendParameter&>(BlendSpace->GetBlendParameter(0));
	BlendParam0.DisplayName = AxisHorizontal;
	BlendParam0.Min = HorizontalMin;
	BlendParam0.Max = HorizontalMax;

	FBlendParameter& BlendParam1 = const_cast<FBlendParameter&>(BlendSpace->GetBlendParameter(1));
	BlendParam1.DisplayName = AxisVertical;
	BlendParam1.Min = VerticalMin;
	BlendParam1.Max = VerticalMax;

	auto Result = MCPSuccess();
	MCPAnimSaveOutcome(Result, BlendSpace, BlendSpace->GetPathName());
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("path"), BlendSpace->GetPathName());
	Result->SetStringField(TEXT("name"), BlendSpace->GetName());
	Result->SetStringField(TEXT("class"), BlendSpace->GetClass()->GetName());
	Result->SetStringField(TEXT("axisHorizontal"), AxisHorizontal);
	Result->SetStringField(TEXT("axisVertical"), AxisVertical);
	MCPSetDeleteAssetRollback(Result, BlendSpace->GetPathName());

	return MCPResult(Result);
}

// #459: explicit BlendSpace1D creation. Single-axis locomotion blendspaces
// (speed → walk/run) are the most common authoring path; the 2D create
// handler creates a UBlendSpace which won't behave as 1D.
TSharedPtr<FJsonValue> FAnimationHandlers::CreateBlendspace1D(const TSharedPtr<FJsonObject>& Params)
{
	FString Name;
	if (auto Err = RequireString(Params, TEXT("name"), Name)) return Err;
	FString SkeletonPath;
	if (auto Err = RequireString(Params, TEXT("skeletonPath"), SkeletonPath)) return Err;

	FString PackagePath = OptionalString(Params, TEXT("packagePath"), TEXT("/Game/Animations"));
	FString AxisName = OptionalString(Params, TEXT("axisName"), TEXT("Speed"));
	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));

	const double AxisMin = OptionalNumber(Params, TEXT("axisMin"), 0.0);
	const double AxisMax = OptionalNumber(Params, TEXT("axisMax"), 500.0);
	const int32 GridNum = (int32)OptionalNumber(Params, TEXT("gridNum"), 4.0);

	USkeleton* Skeleton = Cast<USkeleton>(MCPLoadAssetObject(SkeletonPath));
	if (!Skeleton) return MCPError(FString::Printf(TEXT("Failed to load Skeleton at '%s'"), *SkeletonPath));

	UBlendSpaceFactory1D* Factory = NewObject<UBlendSpaceFactory1D>();
	Factory->TargetSkeleton = Skeleton;

	auto Created = MCPCreateAssetIdempotent<UBlendSpace1D>(Name, PackagePath, OnConflict, TEXT("BlendSpace1D"), Factory);
	if (Created.EarlyReturn) return Created.EarlyReturn;

	UBlendSpace1D* BS = Created.Asset;
	FBlendParameter& BlendParam0 = const_cast<FBlendParameter&>(BS->GetBlendParameter(0));
	BlendParam0.DisplayName = AxisName;
	BlendParam0.Min = AxisMin;
	BlendParam0.Max = AxisMax;
	BlendParam0.GridNum = GridNum;

	auto Result = MCPSuccess();
	MCPAnimSaveOutcome(Result, BS, BS->GetPathName());
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("path"), BS->GetPathName());
	Result->SetStringField(TEXT("name"), BS->GetName());
	Result->SetStringField(TEXT("class"), BS->GetClass()->GetName());
	Result->SetStringField(TEXT("axisName"), AxisName);
	MCPSetDeleteAssetRollback(Result, BS->GetPathName());
	return MCPResult(Result);
}

// #459: one-call axis-params + samples authoring. Replaces the
// "for each sample, call add_blend_sample" loop and the separate axis
// configuration in CreateBlendspace - the canonical locomotion authoring
// flow is "set axis name/range, plot samples at coordinates, save". Works
// for both UBlendSpace (1D and 2D) and UBlendSpace1D.
//
// Params: assetPath, axis (object: { name?, min?, max?, gridNum? }) OR
//         axisHorizontal/axisVertical with min/max/gridNum (2D-only),
//         samples: [{ animationPath, x, y? }], clearExisting? (default true).
// The blendspace's sample list as it stands, in the shape populate_blendspace
// accepts for `samples`. A sample write is reversible because populate_blendspace
// clears and rebuilds the list, so the inverse is that action replaying what was
// captured here.
static TArray<TSharedPtr<FJsonValue>> CaptureBlendSpaceSamples(const UBlendSpace* BS, int32& OutDroppedSampleCount)
{
	OutDroppedSampleCount = 0;
	TArray<TSharedPtr<FJsonValue>> Samples;
	for (const FBlendSample& S : BS->GetBlendSamples())
	{
		// A sample with no animation cannot be described to populate_blendspace,
		// which needs an animationPath, so it is counted rather than silently lost.
		if (!S.Animation) { ++OutDroppedSampleCount; continue; }
		TSharedPtr<FJsonObject> Sample = MakeShared<FJsonObject>();
		Sample->SetStringField(TEXT("animationPath"), S.Animation->GetPathName());
		Sample->SetNumberField(TEXT("x"), S.SampleValue.X);
		Sample->SetNumberField(TEXT("y"), S.SampleValue.Y);
		Samples.Add(MakeShared<FJsonValueObject>(Sample));
	}
	return Samples;
}

// The blendspace's axis parameters, in the shape populate_blendspace accepts for
// `axes`. A 1D blendspace only has axis 0, and its GetBlendParameter(1) is a stub
// the replay must not write through, so the array is sized to the asset.
static TArray<TSharedPtr<FJsonValue>> CaptureBlendSpaceAxes(const UBlendSpace* BS)
{
	TArray<TSharedPtr<FJsonValue>> Axes;
	const int32 AxisCount = BS->IsA<UBlendSpace1D>() ? 1 : 2;
	for (int32 i = 0; i < AxisCount; ++i)
	{
		const FBlendParameter& BP = BS->GetBlendParameter(i);
		TSharedPtr<FJsonObject> Axis = MakeShared<FJsonObject>();
		Axis->SetStringField(TEXT("name"), BP.DisplayName);
		Axis->SetNumberField(TEXT("min"), BP.Min);
		Axis->SetNumberField(TEXT("max"), BP.Max);
		Axis->SetNumberField(TEXT("gridNum"), BP.GridNum);
		Axes.Add(MakeShared<FJsonValueObject>(Axis));
	}
	return Axes;
}

// The rollback every blendspace sample write shares: populate_blendspace with the
// captured samples and axes and clearExisting, which rebuilds the list exactly.
// What it cannot carry is per-sample RateScale and single-frame blending, which
// populate_blendspace has no parameter for, so the record says so.
static void SetBlendSpaceRestoreRollback(
	TSharedPtr<FJsonObject> Result,
	const FString& AssetPath,
	TArray<TSharedPtr<FJsonValue>> PrevSamples,
	TArray<TSharedPtr<FJsonValue>> PrevAxes,
	int32 DroppedSampleCount)
{
	TSharedPtr<FJsonObject> Rollback = MakeShared<FJsonObject>();
	Rollback->SetStringField(TEXT("assetPath"), AssetPath);
	Rollback->SetArrayField(TEXT("samples"), PrevSamples);
	Rollback->SetArrayField(TEXT("blendspaceAxes"), PrevAxes);
	Rollback->SetBoolField(TEXT("clearExisting"), true);
	MCPSetRollback(Result, TEXT("populate_blendspace"), Rollback);
	Result->SetNumberField(TEXT("rollbackDroppedSampleCount"), DroppedSampleCount);
	Result->SetBoolField(TEXT("rollbackLossy"), true);
	Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
		TEXT("The replay clears the sample list and re-adds every captured sample at its captured position, and restores each axis name, min, max and grid divisions. ")
#if UE_MCP_HAS_5_8_API
		TEXT("Per-sample rateScale, single-frame blending and mirroring are not carried, because populate_blendspace has no parameter for them, so every restored sample comes back with the engine defaults for those. ")
#else
		TEXT("Per-sample rateScale and single-frame blending are not carried, because populate_blendspace has no parameter for them, so every restored sample comes back with the engine defaults for those. ")
#endif
		TEXT("%d sample(s) held no animation and cannot be described to populate_blendspace, so the replay does not bring them back."),
		DroppedSampleCount));
}

TSharedPtr<FJsonValue> FAnimationHandlers::PopulateBlendspace(const TSharedPtr<FJsonObject>& Params)
{
	// Which keys are read depends on the asset and on each other, so every
	// declared key is read ahead (#1057).
	MCPReadParamsAhead(Params, {
		TEXT("assetPath"), TEXT("axis"), TEXT("axisIndex"), TEXT("blendspaceAxes"),
		TEXT("axisHorizontal"), TEXT("horizontalMin"), TEXT("horizontalMax"), TEXT("gridNumHorizontal"),
		TEXT("axisVertical"), TEXT("verticalMin"), TEXT("verticalMax"), TEXT("gridNumVertical"),
		TEXT("samples"), TEXT("clearExisting"),
	});
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	UBlendSpace* BS = LoadAssetByPath<UBlendSpace>(AssetPath);
	if (!BS) return MCPError(FString::Printf(TEXT("BlendSpace not found at '%s'"), *AssetPath));

	// Captured before any axis or sample is touched: this action's inverse is
	// itself, replaying the list and axes that were there.
	int32 DroppedSampleCount = 0;
	TArray<TSharedPtr<FJsonValue>> PrevSamples = CaptureBlendSpaceSamples(BS, DroppedSampleCount);
	TArray<TSharedPtr<FJsonValue>> PrevAxes = CaptureBlendSpaceAxes(BS);

	BS->Modify();

	// Apply axis params. Three accepted shapes:
	// 1. `axis: { name?, min?, max?, gridNum? }` - applies to axis 0 (or pass `axisIndex`).
	// 2. `blendspaceAxes: [ {...}, {...} ]` - per-axis array.
	// 3. Top-level axisHorizontal/axisVertical + horizontalMin/horizontalMax/gridNumHorizontal etc.
	auto ApplyAxis = [&](int32 AxisIdx, const TSharedPtr<FJsonObject>& AxisObj)
	{
		FBlendParameter& BP = const_cast<FBlendParameter&>(BS->GetBlendParameter(AxisIdx));
		FString S; double D = 0; int32 I = 0;
		if (AxisObj->TryGetStringField(TEXT("name"), S)) BP.DisplayName = S;
		if (AxisObj->TryGetNumberField(TEXT("min"), D)) BP.Min = D;
		if (AxisObj->TryGetNumberField(TEXT("max"), D)) BP.Max = D;
		if (AxisObj->TryGetNumberField(TEXT("gridNum"), I)) BP.GridNum = I;
	};

	const TArray<TSharedPtr<FJsonValue>>* AxesArr = nullptr;
	if (TryGetArrayParam(Params, TEXT("blendspaceAxes"), AxesArr) && AxesArr)
	{
		for (int32 i = 0; i < AxesArr->Num(); ++i)
		{
			const TSharedPtr<FJsonObject>* AxisObj = nullptr;
			if ((*AxesArr)[i]->TryGetObject(AxisObj) && *AxisObj) ApplyAxis(i, *AxisObj);
		}
	}
	const TSharedPtr<FJsonObject>* AxisObj = nullptr;
	if (TryGetObjectParam(Params, TEXT("axis"), AxisObj) && *AxisObj)
	{
		int32 AxisIdx = (int32)OptionalNumber(Params, TEXT("axisIndex"), 0.0);
		ApplyAxis(AxisIdx, *AxisObj);
	}

	// Top-level back-compat shape (same keys as create_blendspace).
	{
		FBlendParameter& BP0 = const_cast<FBlendParameter&>(BS->GetBlendParameter(0));
		FString S; double D = 0;
		if (TryGetStringParam(Params, TEXT("axisHorizontal"), S)) BP0.DisplayName = S;
		if (TryGetNumberParam(Params, TEXT("horizontalMin"), D)) BP0.Min = D;
		if (TryGetNumberParam(Params, TEXT("horizontalMax"), D)) BP0.Max = D;
		int32 I = 0;
		if (TryGetNumberParam(Params, TEXT("gridNumHorizontal"), I)) BP0.GridNum = I;

		// Only touch axis 1 if the asset has one (BlendSpace1D returns a stub for index 1 in some versions).
		const bool bIs1D = BS->IsA<UBlendSpace1D>();
		if (!bIs1D)
		{
			FBlendParameter& BP1 = const_cast<FBlendParameter&>(BS->GetBlendParameter(1));
			if (TryGetStringParam(Params, TEXT("axisVertical"), S)) BP1.DisplayName = S;
			if (TryGetNumberParam(Params, TEXT("verticalMin"), D)) BP1.Min = D;
			if (TryGetNumberParam(Params, TEXT("verticalMax"), D)) BP1.Max = D;
			if (TryGetNumberParam(Params, TEXT("gridNumVertical"), I)) BP1.GridNum = I;
		}
	}

	// Clear existing samples (default true) so partial-replace edits don't
	// pile up stale entries. Set clearExisting=false to append-only.
	const bool bClear = OptionalBool(Params, TEXT("clearExisting"), true);
	if (bClear)
	{
		const int32 SampleCount = BS->GetNumberOfBlendSamples();
		for (int32 i = SampleCount - 1; i >= 0; --i)
		{
			BS->DeleteSample(i);
		}
	}

	// Add samples.
	TArray<TSharedPtr<FJsonValue>> AddedIndices;
	TArray<TSharedPtr<FJsonValue>> Failed;
	const TArray<TSharedPtr<FJsonValue>>* SamplesArr = nullptr;
	if (TryGetArrayParam(Params, TEXT("samples"), SamplesArr) && SamplesArr)
	{
		for (const TSharedPtr<FJsonValue>& V : *SamplesArr)
		{
			const TSharedPtr<FJsonObject>* SObj = nullptr;
			if (!V->TryGetObject(SObj) || !*SObj) continue;
			FString AnimPath;
			if (!(*SObj)->TryGetStringField(TEXT("animationPath"), AnimPath))
				if (!(*SObj)->TryGetStringField(TEXT("animation"), AnimPath))
					(*SObj)->TryGetStringField(TEXT("path"), AnimPath);
			if (AnimPath.IsEmpty()) continue;
			UAnimSequence* Anim = LoadAssetByPath<UAnimSequence>(AnimPath);
			if (!Anim)
			{
				Failed.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("anim not found: %s"), *AnimPath)));
				continue;
			}
			// ValidateSampleData below drops a sample whose skeleton the blendspace cannot
			// use, after AddSample has already returned an index for it, so it is refused here.
			const USkeleton* BlendSkeleton = BS->GetSkeleton();
			if (BlendSkeleton && Anim->GetSkeleton() && !BlendSkeleton->IsCompatibleForEditor(Anim->GetSkeleton()))
			{
				Failed.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("skeleton %s of %s is not compatible with the blendspace skeleton %s"),
					*Anim->GetSkeleton()->GetPathName(), *AnimPath, *BlendSkeleton->GetPathName())));
				continue;
			}
			double X = 0, Y = 0;
			(*SObj)->TryGetNumberField(TEXT("x"), X);
			(*SObj)->TryGetNumberField(TEXT("y"), Y);
			const int32 Idx = BS->AddSample(Anim, FVector((float)X, (float)Y, 0.0f));
			if (Idx < 0)
			{
				Failed.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("rejected (%.3f, %.3f) for %s"), X, Y, *AnimPath)));
				continue;
			}
			AddedIndices.Add(MakeShared<FJsonValueNumber>(Idx));
		}
	}

	// #710: rebuild BlendSpaceData (Segments/Triangles). Without this the
	// blendspace is un-triangulated and a BlendSpacePlayer outputs the ref
	// pose at runtime until the asset is opened in the editor (which calls
	// ResampleData itself). Bare PostEditChange does NOT rebuild triangulation.
	BS->ResampleData();
	BS->ValidateSampleData();

	BS->PostEditChange();
	BS->MarkPackageDirty();

	auto Result = MCPSuccess();
	MCPAnimSaveOutcome(Result, BS, BS->GetPathName());
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("assetPath"), BS->GetPathName());
	Result->SetStringField(TEXT("class"), BS->GetClass()->GetName());
	Result->SetArrayField(TEXT("sampleIndices"), AddedIndices);
	Result->SetNumberField(TEXT("sampleCount"), BS->GetNumberOfBlendSamples());
	if (Failed.Num() > 0) Result->SetArrayField(TEXT("failed"), Failed);
	SetBlendSpaceRestoreRollback(Result, BS->GetPathName(), PrevSamples, PrevAxes, DroppedSampleCount);
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// #248: append a sample to a BlendSpace's SampleData. UBlendSpace::AddSample
// is the canonical entry point - it validates the position against axis
// ranges + sets the GridSamples cache so the editor preview matches.
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAnimationHandlers::AddBlendSample(const TSharedPtr<FJsonObject>& Params)
{
	// The flat x and y are read only without position (#1057).
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("animation"), TEXT("position"), TEXT("x"), TEXT("y") });
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	UBlendSpace* BlendSpace = LoadAssetByPath<UBlendSpace>(AssetPath);
	if (!BlendSpace)
	{
		return MCPError(FString::Printf(TEXT("BlendSpace not found at '%s'"), *AssetPath));
	}

	FString AnimationPath;
	if (auto Err = RequireString(Params, TEXT("animation"), AnimationPath)) return Err;
	UAnimSequence* Anim = LoadAssetByPath<UAnimSequence>(AnimationPath);
	if (!Anim)
	{
		return MCPError(FString::Printf(TEXT("AnimSequence not found at '%s'"), *AnimationPath));
	}

	double PosX = 0.0, PosY = 0.0;
	const TSharedPtr<FJsonObject>* PosObj = nullptr;
	if (TryGetObjectParam(Params, TEXT("position"), PosObj) && PosObj && (*PosObj).IsValid())
	{
		(*PosObj)->TryGetNumberField(TEXT("x"), PosX);
		(*PosObj)->TryGetNumberField(TEXT("y"), PosY);
	}
	else
	{
		TryGetNumberParam(Params, TEXT("x"), PosX);
		TryGetNumberParam(Params, TEXT("y"), PosY);
	}

	// Captured before the append. There is no remove-by-index action, so the
	// inverse of "append one sample" is "put the whole list back".
	int32 DroppedSampleCount = 0;
	TArray<TSharedPtr<FJsonValue>> PrevSamples = CaptureBlendSpaceSamples(BlendSpace, DroppedSampleCount);
	TArray<TSharedPtr<FJsonValue>> PrevAxes = CaptureBlendSpaceAxes(BlendSpace);

	BlendSpace->Modify();
	const int32 NewSampleIndex = BlendSpace->AddSample(Anim, FVector(PosX, PosY, 0.0));
	if (NewSampleIndex < 0)
	{
		return MCPError(FString::Printf(
			TEXT("BlendSpace::AddSample rejected position (%.3f, %.3f) - check axis ranges via read_blendspace."),
			PosX, PosY));
	}
	// #710: retriangulate so the sample is usable at runtime without a manual editor open.
	BlendSpace->ResampleData();
	BlendSpace->ValidateSampleData();
	BlendSpace->PostEditChange();

	auto Result = MCPSuccess();
	MCPAnimSaveOutcome(Result, BlendSpace, BlendSpace->GetPathName());
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("assetPath"), BlendSpace->GetPathName());
	Result->SetStringField(TEXT("animation"), Anim->GetPathName());
	Result->SetNumberField(TEXT("sampleIndex"), NewSampleIndex);
	Result->SetNumberField(TEXT("x"), PosX);
	Result->SetNumberField(TEXT("y"), PosY);
	SetBlendSpaceRestoreRollback(Result, BlendSpace->GetPathName(), PrevSamples, PrevAxes, DroppedSampleCount);
	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// #272: relocate an existing BlendSpace sample (and optionally swap its
// AnimSequence). UBlendSpace::EditSampleValue rewrites coordinates + refreshes
// the GridSamples cache; the animation ref is swapped via SampleData direct
// access since there is no first-class setter.
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAnimationHandlers::SetBlendSample(const TSharedPtr<FJsonObject>& Params)
{
	// The flat x and y are read only without position (#1057).
	MCPReadParamsAhead(Params, { TEXT("assetPath"), TEXT("sampleIndex"), TEXT("position"), TEXT("x"), TEXT("y"), TEXT("animation"), TEXT("rateScale") });
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	UBlendSpace* BlendSpace = LoadAssetByPath<UBlendSpace>(AssetPath);
	if (!BlendSpace)
	{
		return MCPError(FString::Printf(TEXT("BlendSpace not found at '%s'"), *AssetPath));
	}

	int32 SampleIndex = -1;
	if (auto Err = RequireNumber(Params, TEXT("sampleIndex"), SampleIndex)) return Err;
	if (SampleIndex < 0 || SampleIndex >= BlendSpace->GetNumberOfBlendSamples())
	{
		return MCPError(FString::Printf(
			TEXT("sampleIndex %d out of range (0..%d)"),
			SampleIndex, BlendSpace->GetNumberOfBlendSamples() - 1));
	}

	const FBlendSample& Existing = BlendSpace->GetBlendSample(SampleIndex);
	FVector NewPos = Existing.SampleValue;
	// Copied by value, not held by reference: EditSampleValue rewrites the array
	// this reference points into. These two are exactly what the inverse call
	// needs, and this action is its own inverse.
	const FVector PrevPos = Existing.SampleValue;
	const FString PrevAnimPath = Existing.Animation ? Existing.Animation->GetPathName() : FString();
	const float PrevRateScale = Existing.RateScale;

	// Validated before anything is written. The range is the property's clamp.
	double NewRateScale = 0.0;
	const bool bHasRateScale = TryGetNumberParam(Params, TEXT("rateScale"), NewRateScale);
	if (bHasRateScale && (!FMath::IsFinite(NewRateScale) || NewRateScale < 0.01 || NewRateScale > 64.0))
	{
		return MCPError(FString::Printf(TEXT("rateScale %g is outside 0.01..64"), NewRateScale));
	}

	const TSharedPtr<FJsonObject>* PosObj = nullptr;
	bool bHasPos = false;
	if (TryGetObjectParam(Params, TEXT("position"), PosObj) && PosObj && (*PosObj).IsValid())
	{
		double PX = NewPos.X, PY = NewPos.Y;
		(*PosObj)->TryGetNumberField(TEXT("x"), PX);
		(*PosObj)->TryGetNumberField(TEXT("y"), PY);
		NewPos = FVector(PX, PY, NewPos.Z);
		bHasPos = true;
	}
	else
	{
		double PX = 0, PY = 0;
		const bool bX = TryGetNumberParam(Params, TEXT("x"), PX);
		const bool bY = TryGetNumberParam(Params, TEXT("y"), PY);
		if (bX || bY)
		{
			NewPos = FVector(bX ? PX : NewPos.X, bY ? PY : NewPos.Y, NewPos.Z);
			bHasPos = true;
		}
	}

	BlendSpace->Modify();
	bool bUpdated = false;
	if (bHasPos)
	{
		BlendSpace->EditSampleValue(SampleIndex, NewPos);
		bUpdated = true;
	}

	FString NewAnimPath;
	if (TryGetStringParam(Params, TEXT("animation"), NewAnimPath) && !NewAnimPath.IsEmpty())
	{
		UAnimSequence* NewAnim = LoadAssetByPath<UAnimSequence>(NewAnimPath);
		if (!NewAnim)
		{
			return MCPError(FString::Printf(TEXT("AnimSequence not found at '%s'"), *NewAnimPath));
		}
		BlendSpace->ReplaceSampleAnimation(SampleIndex, NewAnim);
		bUpdated = true;
	}

	if (bHasRateScale)
	{
		// SampleData is protected and UBlendSpace has no rate setter, so the
		// array is reached through its reflected property (#1663).
		FArrayProperty* SampleDataProp = FindFProperty<FArrayProperty>(UBlendSpace::StaticClass(), TEXT("SampleData"));
		if (!SampleDataProp)
		{
			return MCPError(TEXT("UBlendSpace::SampleData is not reflected in this engine version"));
		}
		TArray<FBlendSample>* SampleData = SampleDataProp->ContainerPtrToValuePtr<TArray<FBlendSample>>(BlendSpace);
		(*SampleData)[SampleIndex].RateScale = static_cast<float>(NewRateScale);
		bUpdated = true;
	}

	if (!bUpdated)
	{
		return MCPError(TEXT("Nothing to update - provide position {x,y}, animation and/or rateScale"));
	}

	// #710: retriangulate so the edited sample interpolates at runtime.
	BlendSpace->ResampleData();
	BlendSpace->ValidateSampleData();
	BlendSpace->PostEditChange();

	const FBlendSample& Updated = BlendSpace->GetBlendSample(SampleIndex);
	auto Result = MCPSuccess();
	MCPAnimSaveOutcome(Result, BlendSpace, BlendSpace->GetPathName());
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("assetPath"), BlendSpace->GetPathName());
	Result->SetNumberField(TEXT("sampleIndex"), SampleIndex);
	Result->SetNumberField(TEXT("x"), Updated.SampleValue.X);
	Result->SetNumberField(TEXT("y"), Updated.SampleValue.Y);
	if (Updated.Animation)
	{
		Result->SetStringField(TEXT("animation"), Updated.Animation->GetPathName());
	}
	Result->SetNumberField(TEXT("previousX"), PrevPos.X);
	Result->SetNumberField(TEXT("previousY"), PrevPos.Y);
	Result->SetStringField(TEXT("previousAnimation"), PrevAnimPath);
	Result->SetNumberField(TEXT("rateScale"), Updated.RateScale);
	Result->SetNumberField(TEXT("previousRateScale"), PrevRateScale);

	// This action is its own inverse: the same sampleIndex with the position and
	// animation it held. The index is stable because nothing here adds or removes
	// a sample.
	TSharedPtr<FJsonObject> Rollback = MakeShared<FJsonObject>();
	Rollback->SetStringField(TEXT("assetPath"), BlendSpace->GetPathName());
	Rollback->SetNumberField(TEXT("sampleIndex"), SampleIndex);
	Rollback->SetNumberField(TEXT("x"), PrevPos.X);
	Rollback->SetNumberField(TEXT("y"), PrevPos.Y);
	// The replay carries rateScale only when this call wrote it, and only when the
	// prior value is one the action accepts.
	const bool bPrevRateReplayable = PrevRateScale >= 0.01f && PrevRateScale <= 64.0f;
	if (bHasRateScale && bPrevRateReplayable)
	{
		Rollback->SetNumberField(TEXT("rateScale"), PrevRateScale);
	}
	if (!PrevAnimPath.IsEmpty())
	{
		Rollback->SetStringField(TEXT("animation"), PrevAnimPath);
	}
	MCPSetRollback(Result, TEXT("set_blend_sample"), Rollback);

	// The one thing the replay cannot express: a sample that held NO animation.
	// set_blend_sample needs an animation path and has no form that clears one,
	// so omitting the field leaves whatever this call assigned in place.
	const bool bAssignedToEmptySample = PrevAnimPath.IsEmpty() && Updated.Animation != nullptr;
	const bool bRateNotReplayable = bHasRateScale && !bPrevRateReplayable;
	Result->SetBoolField(TEXT("rollbackLossy"), bAssignedToEmptySample || bRateNotReplayable);
	if (bAssignedToEmptySample)
	{
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("The sample held no animation before this call. The replay restores its position, but set_blend_sample requires an animation path and cannot clear one, ")
			TEXT("so the animation this call assigned stays on the sample."));
	}
	else if (bRateNotReplayable)
	{
		Result->SetStringField(TEXT("rollbackNote"), FString::Printf(
			TEXT("The sample's previous rateScale %g is outside 0.01..64, which set_blend_sample refuses, so the replay does not restore it."), PrevRateScale));
	}
	return MCPResult(Result);
}
static void SetSegmentLength(FAnimLinkableElement& Element, float NewLength)
{
	FProperty* Prop = FAnimLinkableElement::StaticStruct()->FindPropertyByName(TEXT("SegmentLength"));
	if (!Prop) return;

	if (FFloatProperty* FloatProp = CastField<FFloatProperty>(Prop))
	{
		FloatProp->SetPropertyValue_InContainer(&Element, NewLength);
	}
	else if (FDoubleProperty* DoubleProp = CastField<FDoubleProperty>(Prop))
	{
		DoubleProp->SetPropertyValue_InContainer(&Element, static_cast<double>(NewLength));
	}
}

// ---------------------------------------------------------------------------
// Helper: Set the protected SequenceLength property on a montage via reflection.
// Handles both float (UE 5.3 and earlier) and double (UE 5.4+) property types.
// ---------------------------------------------------------------------------
static void SetMontageSequenceLength(UAnimMontage* Montage, float NewLength)
{
	FProperty* Prop = UAnimSequenceBase::StaticClass()->FindPropertyByName(TEXT("SequenceLength"));
	if (!Prop) return;

	if (FFloatProperty* FloatProp = CastField<FFloatProperty>(Prop))
	{
		FloatProp->SetPropertyValue_InContainer(Montage, NewLength);
	}
	else if (FDoubleProperty* DoubleProp = CastField<FDoubleProperty>(Prop))
	{
		DoubleProp->SetPropertyValue_InContainer(Montage, static_cast<double>(NewLength));
	}
}

// ---------------------------------------------------------------------------
// set_montage_sequence - Replace the animation sequence in a montage's slot track
// Params: assetPath, animSequencePath, slotIndex? (default 0)
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAnimationHandlers::SetMontageSequence(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString AnimSequencePath;
	if (auto Err = RequireString(Params, TEXT("animSequencePath"), AnimSequencePath)) return Err;

	double SlotIndex = OptionalNumber(Params, TEXT("slotIndex"), 0.0);
	// #626: when segmentIndex is given, replace only that one segment's
	// sequence; otherwise replace every segment in the slot (prior behavior).
	// Read before anything can fail (#1057).
	const bool bHasSegmentIndex = HasParam(Params, TEXT("segmentIndex"));
	const int32 SegmentIndex = OptionalInt(Params, TEXT("segmentIndex"), -1);

	// Load the montage
	UAnimMontage* Montage = LoadAssetByPath<UAnimMontage>(AssetPath);
	if (!Montage)
	{
		return MCPAssetLoadError(AssetPath, TEXT("AnimMontage"));
	}

	// Load the new sequence
	UAnimSequence* NewSequence = LoadAssetByPath<UAnimSequence>(AnimSequencePath);
	if (!NewSequence)
	{
		return MCPError(FString::Printf(TEXT("Failed to load AnimSequence at '%s'"), *AnimSequencePath));
	}

	// Access the slot tracks
	int32 TrackIdx = static_cast<int32>(SlotIndex);
	if (TrackIdx < 0 || TrackIdx >= Montage->SlotAnimTracks.Num())
	{
		return MCPError(FString::Printf(TEXT("Slot track index %d out of range (montage has %d tracks)"), TrackIdx, Montage->SlotAnimTracks.Num()));
	}

	FSlotAnimationTrack& SlotTrack = Montage->SlotAnimTracks[TrackIdx];

	if (bHasSegmentIndex)
	{
		if (SegmentIndex < 0 || SegmentIndex >= SlotTrack.AnimTrack.AnimSegments.Num())
		{
			return MCPError(FString::Printf(TEXT("segmentIndex %d out of range (slot has %d segments)"),
				SegmentIndex, SlotTrack.AnimTrack.AnimSegments.Num()));
		}
	}

	// Replace the animation in the target segment(s) of this track
	int32 SegmentsUpdated = 0;
	// What the affected segments held, recorded as each is overwritten. The
	// inverse can only name ONE animSequencePath, so a slot whose segments
	// referenced different sequences has no single call that restores it.
	TArray<TSharedPtr<FJsonValue>> PreviousSegments;
	FString PrevSharedAnimPath;
	bool bPrevPathsAgree = true;
	bool bPrevTrimmed = false;
	bool bChanged = false;
	for (int32 SegIdx = 0; SegIdx < SlotTrack.AnimTrack.AnimSegments.Num(); ++SegIdx)
	{
		if (bHasSegmentIndex && SegIdx != SegmentIndex) continue;
		FAnimSegment& Segment = SlotTrack.AnimTrack.AnimSegments[SegIdx];

		const UAnimSequenceBase* PrevAnim = Segment.GetAnimReference().Get();
		const FString PrevPath = PrevAnim ? PrevAnim->GetPathName() : FString();
		const float PrevStart = Segment.AnimStartTime;
		const float PrevEnd = Segment.AnimEndTime;

		TSharedPtr<FJsonObject> Prev = MakeShared<FJsonObject>();
		Prev->SetNumberField(TEXT("segmentIndex"), SegIdx);
		Prev->SetStringField(TEXT("animSequencePath"), PrevPath);
		Prev->SetNumberField(TEXT("animStartTime"), PrevStart);
		Prev->SetNumberField(TEXT("animEndTime"), PrevEnd);
		PreviousSegments.Add(MakeShared<FJsonValueObject>(Prev));

		if (SegmentsUpdated == 0) PrevSharedAnimPath = PrevPath;
		else if (PrevPath != PrevSharedAnimPath) bPrevPathsAgree = false;
		if (PrevAnim && (!FMath::IsNearlyZero(PrevStart) || !FMath::IsNearlyEqual(PrevEnd, PrevAnim->GetPlayLength())))
		{
			bPrevTrimmed = true;
		}
		if (PrevAnim != NewSequence || !FMath::IsNearlyZero(PrevStart)
			|| !FMath::IsNearlyEqual(PrevEnd, NewSequence->GetPlayLength()))
		{
			bChanged = true;
		}

		Segment.SetAnimReference(NewSequence);
		Segment.AnimStartTime = 0.0f;
		Segment.AnimEndTime = NewSequence->GetPlayLength();
		SegmentsUpdated++;
	}
	// True when the slot had no segments at all and this call authored one, which
	// is the only branch whose inverse is a removal rather than a replacement.
	const bool bCreatedSegment = (SegmentsUpdated == 0 && !bHasSegmentIndex);

	// If no segments exist, add one (only in whole-slot mode).
	if (SegmentsUpdated == 0 && !bHasSegmentIndex)
	{
		FAnimSegment NewSegment;
		NewSegment.SetAnimReference(NewSequence);
		NewSegment.AnimStartTime = 0.0f;
		NewSegment.AnimEndTime = NewSequence->GetPlayLength();
		SlotTrack.AnimTrack.AnimSegments.Add(NewSegment);
		SegmentsUpdated = 1;
	}

	// Recalculate total montage length from all slot tracks
	float NewTotalLength = 0.0f;
	for (const FSlotAnimationTrack& Track : Montage->SlotAnimTracks)
	{
		NewTotalLength = FMath::Max(NewTotalLength, Track.AnimTrack.GetLength());
	}

	// Update SequenceLength (protected on UAnimSequenceBase) via property reflection
	SetMontageSequenceLength(Montage, NewTotalLength);

	// Update composite sections' segment lengths to match new duration
	for (FCompositeSection& Section : Montage->CompositeSections)
	{
		SetSegmentLength(Section, NewTotalLength);
	}

	Montage->PostEditChange();
	Montage->MarkPackageDirty();

	auto Result = MCPSuccess();
	MCPAnimSaveOutcome(Result, Montage, AssetPath);
	MCPSetUpdated(Result);
	Result->SetBoolField(TEXT("unchanged"), !bChanged && !bCreatedSegment);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("animSequencePath"), AnimSequencePath);
	Result->SetStringField(TEXT("slotName"), SlotTrack.SlotName.ToString());
	Result->SetNumberField(TEXT("segmentsUpdated"), SegmentsUpdated);
	if (bHasSegmentIndex) Result->SetNumberField(TEXT("segmentIndex"), SegmentIndex);
	Result->SetNumberField(TEXT("sequenceLength"), NewSequence->GetPlayLength());
	Result->SetNumberField(TEXT("montageLength"), NewTotalLength);
	Result->SetArrayField(TEXT("previousSegments"), PreviousSegments);

	if (bCreatedSegment)
	{
		// The slot was empty, so the inverse is removing the segment this call
		// authored, and it is the only one in the slot. Addressed by slotIndex,
		// because the forward call selected the track by index and slot NAMES are
		// not unique: remove_montage_segment prefers slotName and takes the FIRST
		// track carrying it, which is a different track whenever a montage repeats
		// a slot name.
		TSharedPtr<FJsonObject> Rollback = MakeShared<FJsonObject>();
		Rollback->SetStringField(TEXT("assetPath"), AssetPath);
		Rollback->SetNumberField(TEXT("slotIndex"), TrackIdx);
		Rollback->SetNumberField(TEXT("segmentIndex"), 0);
		MCPSetRollback(Result, TEXT("remove_montage_segment"), Rollback);
		Result->SetBoolField(TEXT("rollbackLossy"), false);
	}
	else if (bPrevPathsAgree && !PrevSharedAnimPath.IsEmpty())
	{
		// This action is its own inverse when every segment it touched held the
		// same sequence: replay it with that path and the same selector.
		TSharedPtr<FJsonObject> Rollback = MakeShared<FJsonObject>();
		Rollback->SetStringField(TEXT("assetPath"), AssetPath);
		Rollback->SetStringField(TEXT("animSequencePath"), PrevSharedAnimPath);
		Rollback->SetNumberField(TEXT("slotIndex"), TrackIdx);
		if (bHasSegmentIndex) Rollback->SetNumberField(TEXT("segmentIndex"), SegmentIndex);
		MCPSetRollback(Result, TEXT("set_montage_sequence"), Rollback);
		Result->SetBoolField(TEXT("rollbackLossy"), bPrevTrimmed);
		if (bPrevTrimmed)
		{
			Result->SetStringField(TEXT("rollbackNote"),
				TEXT("The replay puts the previous sequence back but re-opens each segment to the sequence's full length, because set_montage_sequence always writes animStartTime 0 and animEndTime = play length. ")
				TEXT("The trim points the segments carried are listed in previousSegments; restore them with asset(set_property) on the slot's AnimSegments."));
		}
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"), PrevSharedAnimPath.IsEmpty() && bPrevPathsAgree
			? TEXT("The affected segment carried no animation reference, and set_montage_sequence requires an animSequencePath and cannot clear one, so there is no call that restores an empty segment.")
			: TEXT("The slot's segments referenced different sequences and this whole-slot write pointed them all at one. set_montage_sequence names a single animSequencePath, so no one call restores them; previousSegments lists what each segment held, replayable one at a time with segmentIndex."));
	}

	return MCPResult(Result);
}

// ---------------------------------------------------------------------------
// set_montage_properties - Set montage properties (duration, rate, blending)
// Params: assetPath, sequenceLength?, rateScale?, blendIn?, blendOut?
// ---------------------------------------------------------------------------
TSharedPtr<FJsonValue> FAnimationHandlers::SetMontageProperties(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	// Every parameter is read before anything can fail (#1057).
	double SeqLen = 0.0;
	const bool bHasSeqLen = TryGetNumberParam(Params, TEXT("sequenceLength"), SeqLen);
	double RateScale = 0.0;
	const bool bHasRate = TryGetNumberParam(Params, TEXT("rateScale"), RateScale);
	double BlendIn = 0.0;
	const bool bHasBlendIn = TryGetNumberParam(Params, TEXT("blendIn"), BlendIn);
	double BlendOut = 0.0;
	const bool bHasBlendOut = TryGetNumberParam(Params, TEXT("blendOut"), BlendOut);

	UAnimMontage* Montage = LoadAssetByPath<UAnimMontage>(AssetPath);
	if (!Montage)
	{
		return MCPAssetLoadError(AssetPath, TEXT("AnimMontage"));
	}

	// Capture previous values for rollback
	const float PrevSeqLen = Montage->GetPlayLength();
	const float PrevRateScale = Montage->RateScale;
	const float PrevBlendIn = Montage->BlendIn.GetBlendTime();
	const float PrevBlendOut = Montage->BlendOut.GetBlendTime();

	TArray<FString> Modified;
	bool bAnyChanged = false;

	// sequenceLength - update via property reflection (SequenceLength is protected)
	if (bHasSeqLen)
	{
		float NewLength = static_cast<float>(SeqLen);
		if (!FMath::IsNearlyEqual(NewLength, PrevSeqLen))
		{
			SetMontageSequenceLength(Montage, NewLength);
			for (FCompositeSection& Section : Montage->CompositeSections)
			{
				SetSegmentLength(Section, NewLength);
			}
			Modified.Add(TEXT("sequenceLength"));
			bAnyChanged = true;
		}
	}

	// rateScale
	if (bHasRate)
	{
		float NewRate = static_cast<float>(RateScale);
		if (!FMath::IsNearlyEqual(NewRate, PrevRateScale))
		{
			Montage->RateScale = NewRate;
			Modified.Add(TEXT("rateScale"));
			bAnyChanged = true;
		}
	}

	// blendIn
	if (bHasBlendIn)
	{
		float NewIn = static_cast<float>(BlendIn);
		if (!FMath::IsNearlyEqual(NewIn, PrevBlendIn))
		{
			Montage->BlendIn.SetBlendTime(NewIn);
			Modified.Add(TEXT("blendIn"));
			bAnyChanged = true;
		}
	}

	// blendOut
	if (bHasBlendOut)
	{
		float NewOut = static_cast<float>(BlendOut);
		if (!FMath::IsNearlyEqual(NewOut, PrevBlendOut))
		{
			Montage->BlendOut.SetBlendTime(NewOut);
			Modified.Add(TEXT("blendOut"));
			bAnyChanged = true;
		}
	}

	if (!bHasSeqLen && !bHasRate && !bHasBlendIn && !bHasBlendOut)
	{
		return MCPError(TEXT("No properties to set. Provide at least one of: sequenceLength, rateScale, blendIn, blendOut"));
	}

	// Idempotent: requested values match current state
	if (!bAnyChanged)
	{
		auto Noop = MCPSuccess();
		MCPSetExisted(Noop);
		Noop->SetStringField(TEXT("assetPath"), AssetPath);
		return MCPResult(Noop);
	}

	Montage->PostEditChange();
	Montage->MarkPackageDirty();

	// Return current state
	auto Result = MCPSuccess();
	MCPAnimSaveOutcome(Result, Montage, AssetPath);
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	TArray<TSharedPtr<FJsonValue>> ModifiedArray;
	for (const FString& M : Modified)
	{
		ModifiedArray.Add(MakeShared<FJsonValueString>(M));
	}
	Result->SetArrayField(TEXT("modified"), ModifiedArray);
	Result->SetNumberField(TEXT("sequenceLength"), Montage->GetPlayLength());
	Result->SetNumberField(TEXT("rateScale"), Montage->RateScale);
	Result->SetNumberField(TEXT("blendIn"), Montage->BlendIn.GetBlendTime());
	Result->SetNumberField(TEXT("blendOut"), Montage->BlendOut.GetBlendTime());

	// Rollback: self-inverse with previous values
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), AssetPath);
	if (bHasSeqLen) Payload->SetNumberField(TEXT("sequenceLength"), PrevSeqLen);
	if (bHasRate) Payload->SetNumberField(TEXT("rateScale"), PrevRateScale);
	if (bHasBlendIn) Payload->SetNumberField(TEXT("blendIn"), PrevBlendIn);
	if (bHasBlendOut) Payload->SetNumberField(TEXT("blendOut"), PrevBlendOut);
	MCPSetRollback(Result, TEXT("set_montage_properties"), Payload);

	return MCPResult(Result);
}
TSharedPtr<FJsonValue> FAnimationHandlers::SetMontageSlot(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString SlotName;
	if (auto Err = RequireString(Params, TEXT("slotName"), SlotName)) return Err;

	int32 TrackIndex = OptionalInt(Params, TEXT("trackIndex"), 0);

	UAnimMontage* Montage = LoadAssetByPath<UAnimMontage>(AssetPath);
	if (!Montage)
	{
		return MCPAssetLoadError(AssetPath, TEXT("AnimMontage"));
	}

	if (TrackIndex < 0 || TrackIndex >= Montage->SlotAnimTracks.Num())
	{
		return MCPError(FString::Printf(TEXT("trackIndex %d out of range (0..%d)"), TrackIndex, Montage->SlotAnimTracks.Num() - 1));
	}

	// Capture previous slot name for rollback and idempotency
	const FName PrevSlot = Montage->SlotAnimTracks[TrackIndex].SlotName;
	const FName NewSlotFName(*SlotName);
	if (PrevSlot == NewSlotFName)
	{
		auto Noop = MCPSuccess();
		MCPSetExisted(Noop);
		Noop->SetStringField(TEXT("assetPath"), AssetPath);
		Noop->SetStringField(TEXT("slotName"), SlotName);
		Noop->SetNumberField(TEXT("trackIndex"), TrackIndex);
		return MCPResult(Noop);
	}

	Montage->SlotAnimTracks[TrackIndex].SlotName = NewSlotFName;

	Montage->MarkPackageDirty();

	auto Result = MCPSuccess();
	MCPAnimSaveOutcome(Result, Montage, AssetPath);
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("slotName"), SlotName);
	Result->SetNumberField(TEXT("trackIndex"), TrackIndex);

	// Rollback: self-inverse with previous slot name
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), AssetPath);
	Payload->SetStringField(TEXT("slotName"), PrevSlot.ToString());
	Payload->SetNumberField(TEXT("trackIndex"), TrackIndex);
	MCPSetRollback(Result, TEXT("set_montage_slot"), Payload);

	return MCPResult(Result);
}

// ─── #826  montage segment authoring helpers ────────────────────────
//
// UAnimMontage::SlotAnimTracks carries no script-visible specifier, so the whole
// slot -> FAnimTrack -> FAnimSegment chain is unreachable from Python. Every
// multi-segment montage edit therefore has to be driven from here.

namespace MCPMontageSegments
{
	/** Resolve the slot a call targets. 'slotName' wins over 'slotIndex', and
	 *  omitting both targets slot 0, which is the one create_montage produces.
	 *  Never creates a slot: callers that may create do so after validating, so
	 *  a rejected call cannot leave an empty slot on the asset. */
	static FSlotAnimationTrack* FindSlot(
		UAnimMontage* Montage,
		const FString& SlotName,
		const int32 SlotIndex,
		int32& OutSlotIndex,
		FString& OutError)
	{
		if (!SlotName.IsEmpty())
		{
			const FName Wanted(*SlotName);
			for (int32 Idx = 0; Idx < Montage->SlotAnimTracks.Num(); ++Idx)
			{
				if (Montage->SlotAnimTracks[Idx].SlotName == Wanted)
				{
					OutSlotIndex = Idx;
					return &Montage->SlotAnimTracks[Idx];
				}
			}

			TArray<FString> Known;
			for (const FSlotAnimationTrack& Track : Montage->SlotAnimTracks)
			{
				Known.Add(Track.SlotName.ToString());
			}
			OutError = FString::Printf(
				TEXT("Montage has no slot named '%s' (slots: %s)"),
				*SlotName,
				Known.Num() > 0 ? *FString::Join(Known, TEXT(", ")) : TEXT("none"));
			return nullptr;
		}

		if (!Montage->SlotAnimTracks.IsValidIndex(SlotIndex))
		{
			OutError = FString::Printf(
				TEXT("slotIndex %d out of range (montage has %d slot(s))"),
				SlotIndex, Montage->SlotAnimTracks.Num());
			return nullptr;
		}
		OutSlotIndex = SlotIndex;
		return &Montage->SlotAnimTracks[SlotIndex];
	}

	/** Lay every slot's segments out back to back in array order, refresh the
	 *  sections and notifies that link to them, then write the montage length the
	 *  new layout implies. Without this pass an edited montage keeps its old
	 *  length and its section markers point at times that no longer exist, which
	 *  is what makes the asset unplayable past the first segment. */
	static float Relayout(UAnimMontage* Montage)
	{
		for (FSlotAnimationTrack& Track : Montage->SlotAnimTracks)
		{
			float Cursor = 0.0f;
			for (FAnimSegment& Segment : Track.AnimTrack.AnimSegments)
			{
				Segment.StartPos = Cursor;
				Cursor += Segment.GetLength();
			}
		}

		// Re-resolve section/notify links against the new segment positions.
		Montage->UpdateLinkableElements();

		const float NewLength = Montage->CalculateSequenceLength();

		// Pull anything now past the end back in before the length shrinks.
		for (FCompositeSection& Section : Montage->CompositeSections)
		{
			if (Section.GetTime() > NewLength) Section.SetTime(NewLength);
		}
		for (FAnimNotifyEvent& Notify : Montage->Notifies)
		{
			if (Notify.GetTime() > NewLength) Notify.SetTime(NewLength);
		}

		Montage->SetCompositeLength(NewLength);

		Montage->CompositeSections.Sort([](const FCompositeSection& A, const FCompositeSection& B)
		{
			return A.GetTime() < B.GetTime();
		});
		UAnimMontageFactory::EnsureStartingSection(Montage);

		// Also refreshes the montage's common target frame rate, which follows
		// whatever the segments now reference.
		Montage->PostEditChange();

		// SetCompositeLength quantizes to whole frames, so report what the asset
		// actually ended up with rather than the raw sum.
		return Montage->GetPlayLength();
	}

	/** One segment as JSON. Field names match read_montage's segment shape so a
	 *  caller can read and address segments with the same vocabulary. */
	static TSharedPtr<FJsonObject> DescribeSegment(const FAnimSegment& Segment, int32 SegmentIndex)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("segmentIndex"), SegmentIndex);
		if (const UAnimSequenceBase* Anim = Segment.GetAnimReference().Get())
		{
			Obj->SetStringField(TEXT("animation"), Anim->GetPathName());
			Obj->SetStringField(TEXT("animationName"), Anim->GetName());
		}
		else
		{
			Obj->SetField(TEXT("animation"), MakeShared<FJsonValueNull>());
		}
		Obj->SetNumberField(TEXT("startPos"), Segment.AnimStartTime);
		Obj->SetNumberField(TEXT("endPos"), Segment.AnimEndTime);
		Obj->SetNumberField(TEXT("playRate"), Segment.AnimPlayRate);
		Obj->SetNumberField(TEXT("loopCount"), Segment.LoopingCount);
		Obj->SetNumberField(TEXT("trackStartPos"), Segment.StartPos);
		Obj->SetNumberField(TEXT("trackEndPos"), Segment.GetEndPos());
		Obj->SetNumberField(TEXT("length"), Segment.GetLength());
		return Obj;
	}
}

// ─── #27  add_montage_section ───────────────────────────────────────

TSharedPtr<FJsonValue> FAnimationHandlers::AddMontageSection(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString SectionName;
	if (auto Err = RequireString(Params, TEXT("sectionName"), SectionName)) return Err;

	// Every parameter is read before anything can fail (#1057).
	double StartTime = OptionalNumber(Params, TEXT("startTime"), 0.0);
	FString LinkedSection = OptionalString(Params, TEXT("linkedSection"));
	const bool bHasSegmentIndex = HasParam(Params, TEXT("segmentIndex"));
	const int32 RequestedSegmentIndex = OptionalInt(Params, TEXT("segmentIndex"), 0);
	const FString SlotNameParam = OptionalString(Params, TEXT("slotName"));
	const int32 SlotIndexParam = OptionalInt(Params, TEXT("slotIndex"), 0);
	const FString OnConflict = OptionalString(Params, TEXT("onConflict"), TEXT("skip"));

	UAnimMontage* Montage = LoadAssetByPath<UAnimMontage>(AssetPath);
	if (!Montage)
	{
		return MCPAssetLoadError(AssetPath, TEXT("AnimMontage"));
	}

	// #826: anchor the section to a specific segment. A bare startTime marker
	// drifts the moment a segment is inserted ahead of it; a linked section
	// follows its segment instead. Resolved before the idempotency check so a
	// bad slot or segment index is reported rather than silently skipped.
	int32 SlotIndex = 0;
	int32 SegmentIndex = INDEX_NONE;
	FString SlotNameUsed;
	if (bHasSegmentIndex)
	{
		FString SlotError;
		FSlotAnimationTrack* SlotTrack = MCPMontageSegments::FindSlot(Montage, SlotNameParam, SlotIndexParam, SlotIndex, SlotError);
		if (!SlotTrack) return MCPError(SlotError);

		SegmentIndex = RequestedSegmentIndex;
		if (!SlotTrack->AnimTrack.AnimSegments.IsValidIndex(SegmentIndex))
		{
			return MCPError(FString::Printf(
				TEXT("segmentIndex %d out of range (slot '%s' has %d segment(s))"),
				SegmentIndex,
				*SlotTrack->SlotName.ToString(),
				SlotTrack->AnimTrack.AnimSegments.Num()));
		}

		SlotNameUsed = SlotTrack->SlotName.ToString();
		StartTime = SlotTrack->AnimTrack.AnimSegments[SegmentIndex].StartPos;
	}

	// Idempotency: existing section short-circuits
	int32 ExistingIdx = Montage->GetSectionIndex(FName(*SectionName));
	if (ExistingIdx != INDEX_NONE)
	{
		if (OnConflict == TEXT("error"))
		{
			return MCPError(FString::Printf(TEXT("Section '%s' already exists at index %d"), *SectionName, ExistingIdx));
		}
		auto Existed = MCPSuccess();
		MCPSetExisted(Existed);
		Existed->SetStringField(TEXT("assetPath"), AssetPath);
		Existed->SetStringField(TEXT("sectionName"), SectionName);
		Existed->SetNumberField(TEXT("sectionIndex"), ExistingIdx);
		return MCPResult(Existed);
	}

	// Add the composite section
	FCompositeSection NewSection;
	NewSection.SectionName = FName(*SectionName);
	NewSection.SetTime(static_cast<float>(StartTime));
	if (!LinkedSection.IsEmpty())
	{
		NewSection.NextSectionName = FName(*LinkedSection);
	}
	if (bHasSegmentIndex)
	{
		// Link resolves the segment from the time; pin the index explicitly so a
		// zero-length neighbour cannot claim the shared boundary, then refresh the
		// cached segment begin time and length from that index.
		NewSection.Link(Montage, static_cast<float>(StartTime), SlotIndex);
		NewSection.SetSegmentIndex(SegmentIndex);
		NewSection.Update();
	}

	Montage->CompositeSections.Add(NewSection);

	Montage->MarkPackageDirty();

	auto Result = MCPSuccess();
	MCPAnimSaveOutcome(Result, Montage, AssetPath);
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("sectionName"), SectionName);
	Result->SetNumberField(TEXT("startTime"), StartTime);
	if (!LinkedSection.IsEmpty())
	{
		Result->SetStringField(TEXT("linkedSection"), LinkedSection);
	}
	if (bHasSegmentIndex)
	{
		Result->SetNumberField(TEXT("segmentIndex"), SegmentIndex);
		Result->SetNumberField(TEXT("slotIndex"), SlotIndex);
		Result->SetStringField(TEXT("slotName"), SlotNameUsed);
	}
	Result->SetNumberField(TEXT("totalSections"), Montage->CompositeSections.Num());
	// This branch only runs when the section did not exist, and the section is
	// appended without touching any other section's next-section link, so
	// removing it by name puts the montage back.
	TSharedPtr<FJsonObject> Rollback = MakeShared<FJsonObject>();
	Rollback->SetStringField(TEXT("assetPath"), AssetPath);
	Rollback->SetStringField(TEXT("sectionName"), SectionName);
	MCPSetRollback(Result, TEXT("remove_montage_section"), Rollback);
	Result->SetBoolField(TEXT("rollbackLossy"), false);

	return MCPResult(Result);
}

// ─── #826  add_montage_segment ──────────────────────────────────────

TSharedPtr<FJsonValue> FAnimationHandlers::AddMontageSegment(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	FString AnimSequencePath;
	if (auto Err = RequireString(Params, TEXT("animSequencePath"), AnimSequencePath)) return Err;

	// Every parameter is read before anything can fail (#1057). endPos and
	// insertIndex default to values only the loaded assets know, so their
	// presence is recorded here and the defaults are applied below.
	const float StartPos = static_cast<float>(OptionalNumber(Params, TEXT("startPos"), 0.0));
	double EndPosParam = 0.0;
	const bool bHasEndPos = TryGetNumberParam(Params, TEXT("endPos"), EndPosParam);
	const float PlayRate = static_cast<float>(OptionalNumber(Params, TEXT("playRate"), 1.0));
	const int32 LoopCount = OptionalInt(Params, TEXT("loopCount"), 1);
	const FString SlotNameParam = OptionalString(Params, TEXT("slotName"));
	const int32 SlotIndexParam = OptionalInt(Params, TEXT("slotIndex"), 0);
	int32 InsertIndexParam = 0;
	const bool bHasInsertIndex = TryGetNumberParam(Params, TEXT("insertIndex"), InsertIndexParam);

	UAnimMontage* Montage = LoadAssetByPath<UAnimMontage>(AssetPath);
	if (!Montage)
	{
		return MCPAssetLoadError(AssetPath, TEXT("AnimMontage"));
	}

	UAnimSequenceBase* Source = LoadAssetByPath<UAnimSequenceBase>(AnimSequencePath);
	if (!Source)
	{
		return MCPError(FString::Printf(TEXT("Failed to load AnimSequenceBase at '%s'"), *AnimSequencePath));
	}
	if (Source == Montage)
	{
		return MCPError(TEXT("A montage cannot contain itself as a segment"));
	}
	if (!Source->CanBeUsedInComposition())
	{
		return MCPError(FString::Printf(
			TEXT("'%s' is a %s, which cannot be used as a montage segment (use an AnimSequence or AnimComposite)"),
			*AnimSequencePath, *Source->GetClass()->GetName()));
	}

	// A segment from a foreign skeleton evaluates to garbage at runtime instead
	// of failing loudly, so refuse it up front. Skeletons the montage's skeleton
	// declares compatible are accepted, matching what the editor allows.
	USkeleton* MontageSkeleton = Montage->GetSkeleton();
	USkeleton* SourceSkeleton = Source->GetSkeleton();
	if (MontageSkeleton && SourceSkeleton
		&& MontageSkeleton != SourceSkeleton
		&& !MontageSkeleton->IsCompatibleForEditor(SourceSkeleton))
	{
		return MCPError(FString::Printf(
			TEXT("Skeleton mismatch: montage '%s' uses '%s' but '%s' uses '%s', which is not listed as a compatible skeleton"),
			*Montage->GetName(), *MontageSkeleton->GetPathName(),
			*Source->GetName(), *SourceSkeleton->GetPathName()));
	}

	const float SourceLength = Source->GetPlayLength();
	if (SourceLength <= 0.0f)
	{
		return MCPError(FString::Printf(
			TEXT("Animation '%s' has no playable length"), *AnimSequencePath));
	}

	const float EndPos = bHasEndPos ? static_cast<float>(EndPosParam) : SourceLength;

	if (StartPos < 0.0f || EndPos > SourceLength + UE_KINDA_SMALL_NUMBER || StartPos >= EndPos)
	{
		return MCPError(FString::Printf(
			TEXT("Invalid trim: startPos %.4f and endPos %.4f must satisfy 0 <= startPos < endPos <= %.4f (play length of '%s')"),
			StartPos, EndPos, SourceLength, *Source->GetName()));
	}
	if (FMath::IsNearlyZero(PlayRate))
	{
		return MCPError(TEXT("'playRate' cannot be zero"));
	}
	if (LoopCount < 1)
	{
		return MCPError(TEXT("'loopCount' must be 1 or greater"));
	}

	// Resolve the slot without mutating: a later validation failure must not
	// leave a stray empty slot on the montage.
	int32 SlotIndex = INDEX_NONE;
	if (!SlotNameParam.IsEmpty())
	{
		const FName Wanted(*SlotNameParam);
		for (int32 Idx = 0; Idx < Montage->SlotAnimTracks.Num(); ++Idx)
		{
			if (Montage->SlotAnimTracks[Idx].SlotName == Wanted)
			{
				SlotIndex = Idx;
				break;
			}
		}
	}
	else
	{
		SlotIndex = SlotIndexParam;
		if (!Montage->SlotAnimTracks.IsValidIndex(SlotIndex))
		{
			return MCPError(FString::Printf(
				TEXT("slotIndex %d out of range (montage has %d slot(s)); pass 'slotName' to author a new slot"),
				SlotIndex, Montage->SlotAnimTracks.Num()));
		}
	}

	const bool bCreateSlot = (SlotIndex == INDEX_NONE);
	const int32 SegmentCount = bCreateSlot
		? 0
		: Montage->SlotAnimTracks[SlotIndex].AnimTrack.AnimSegments.Num();

	// Rejects a source whose additive type disagrees with what the track already
	// holds, which would otherwise blend incorrectly at runtime.
	if (!bCreateSlot)
	{
		FText AddReason;
		if (!Montage->SlotAnimTracks[SlotIndex].AnimTrack.IsValidToAdd(Source, &AddReason))
		{
			return MCPError(FString::Printf(
				TEXT("Cannot add '%s' to slot '%s': %s"),
				*AnimSequencePath,
				*Montage->SlotAnimTracks[SlotIndex].SlotName.ToString(),
				*AddReason.ToString()));
		}
	}

	const int32 InsertIndex = bHasInsertIndex ? InsertIndexParam : SegmentCount;
	if (InsertIndex < 0 || InsertIndex > SegmentCount)
	{
		return MCPError(FString::Printf(
			TEXT("insertIndex %d out of range (slot holds %d segment(s); %d appends)"),
			InsertIndex, SegmentCount, SegmentCount));
	}

	// Everything validated: mutate.
	if (bCreateSlot)
	{
		Montage->AddSlot(FName(*SlotNameParam));
		SlotIndex = Montage->SlotAnimTracks.Num() - 1;
	}

	FAnimSegment NewSegment;
	NewSegment.SetAnimReference(Source, /*bInitialize*/ true);
	NewSegment.AnimStartTime = StartPos;
	NewSegment.AnimEndTime = EndPos;
	NewSegment.AnimPlayRate = PlayRate;
	NewSegment.LoopingCount = LoopCount;

	FSlotAnimationTrack& SlotTrack = Montage->SlotAnimTracks[SlotIndex];
	SlotTrack.AnimTrack.AnimSegments.Insert(NewSegment, InsertIndex);

	const float MontageLength = MCPMontageSegments::Relayout(Montage);

	auto Result = MCPSuccess();
	MCPAnimSaveOutcome(Result, Montage, AssetPath);
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("animSequencePath"), AnimSequencePath);
	Result->SetStringField(TEXT("slotName"), SlotTrack.SlotName.ToString());
	Result->SetNumberField(TEXT("slotIndex"), SlotIndex);
	Result->SetBoolField(TEXT("slotCreated"), bCreateSlot);
	Result->SetNumberField(TEXT("segmentIndex"), InsertIndex);
	Result->SetNumberField(TEXT("segmentCount"), SlotTrack.AnimTrack.AnimSegments.Num());
	Result->SetObjectField(
		TEXT("segment"),
		MCPMontageSegments::DescribeSegment(SlotTrack.AnimTrack.AnimSegments[InsertIndex], InsertIndex));
	Result->SetNumberField(TEXT("montageLength"), MontageLength);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("assetPath"), AssetPath);
	Payload->SetNumberField(TEXT("slotIndex"), SlotIndex);
	Payload->SetNumberField(TEXT("segmentIndex"), InsertIndex);
	MCPSetRollback(Result, TEXT("remove_montage_segment"), Payload);

	return MCPResult(Result);
}

// ─── #826  remove_montage_segment ───────────────────────────────────

TSharedPtr<FJsonValue> FAnimationHandlers::RemoveMontageSegment(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	// Every parameter is read before anything can fail (#1057).
	const bool bHasSegmentIndex = HasParam(Params, TEXT("segmentIndex"));
	const int32 SegmentIndex = OptionalInt(Params, TEXT("segmentIndex"), 0);
	const FString SlotNameParam = OptionalString(Params, TEXT("slotName"));
	const int32 SlotIndexParam = OptionalInt(Params, TEXT("slotIndex"), 0);
	if (!bHasSegmentIndex)
	{
		return MCPError(TEXT("Missing required parameter 'segmentIndex'"));
	}

	UAnimMontage* Montage = LoadAssetByPath<UAnimMontage>(AssetPath);
	if (!Montage)
	{
		return MCPAssetLoadError(AssetPath, TEXT("AnimMontage"));
	}

	int32 SlotIndex = 0;
	FString SlotError;
	FSlotAnimationTrack* SlotTrack = MCPMontageSegments::FindSlot(Montage, SlotNameParam, SlotIndexParam, SlotIndex, SlotError);
	if (!SlotTrack) return MCPError(SlotError);

	TArray<FAnimSegment>& Segments = SlotTrack->AnimTrack.AnimSegments;
	if (Segments.Num() == 0)
	{
		// Idempotent replay: an empty slot has nothing left to remove.
		auto Noop = MCPSuccess();
		Noop->SetBoolField(TEXT("alreadyDeleted"), true);
		Noop->SetStringField(TEXT("assetPath"), AssetPath);
		Noop->SetStringField(TEXT("slotName"), SlotTrack->SlotName.ToString());
		Noop->SetNumberField(TEXT("slotIndex"), SlotIndex);
		Noop->SetNumberField(TEXT("segmentCount"), 0);
		return MCPResult(Noop);
	}
	if (!Segments.IsValidIndex(SegmentIndex))
	{
		return MCPError(FString::Printf(
			TEXT("segmentIndex %d out of range (slot '%s' has %d segment(s))"),
			SegmentIndex, *SlotTrack->SlotName.ToString(), Segments.Num()));
	}

	// Copy before removal so the rollback can rebuild the exact segment.
	const FAnimSegment Removed = Segments[SegmentIndex];
	Segments.RemoveAt(SegmentIndex);

	const float MontageLength = MCPMontageSegments::Relayout(Montage);

	auto Result = MCPSuccess();
	MCPAnimSaveOutcome(Result, Montage, AssetPath);
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("slotName"), SlotTrack->SlotName.ToString());
	Result->SetNumberField(TEXT("slotIndex"), SlotIndex);
	Result->SetNumberField(TEXT("segmentIndex"), SegmentIndex);
	Result->SetNumberField(TEXT("segmentCount"), Segments.Num());
	Result->SetObjectField(TEXT("removed"), MCPMontageSegments::DescribeSegment(Removed, SegmentIndex));
	Result->SetNumberField(TEXT("montageLength"), MontageLength);

	if (const UAnimSequenceBase* RemovedAnim = Removed.GetAnimReference().Get())
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("assetPath"), AssetPath);
		Payload->SetStringField(TEXT("animSequencePath"), RemovedAnim->GetPathName());
		Payload->SetStringField(TEXT("slotName"), SlotTrack->SlotName.ToString());
		Payload->SetNumberField(TEXT("insertIndex"), SegmentIndex);
		Payload->SetNumberField(TEXT("startPos"), Removed.AnimStartTime);
		Payload->SetNumberField(TEXT("endPos"), Removed.AnimEndTime);
		Payload->SetNumberField(TEXT("playRate"), Removed.AnimPlayRate);
		Payload->SetNumberField(TEXT("loopCount"), Removed.LoopingCount);
		MCPSetRollback(Result, TEXT("add_montage_segment"), Payload);
	}

	return MCPResult(Result);
}

// ─── #826  list_montage_segments ────────────────────────────────────

TSharedPtr<FJsonValue> FAnimationHandlers::ListMontageSegments(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	const FString SlotFilter = OptionalString(Params, TEXT("slotName"));

	UAnimMontage* Montage = LoadAssetByPath<UAnimMontage>(AssetPath);
	if (!Montage)
	{
		return MCPAssetLoadError(AssetPath, TEXT("AnimMontage"));
	}

	TArray<TSharedPtr<FJsonValue>> SlotsArray;
	int32 TotalSegments = 0;
	for (int32 SlotIdx = 0; SlotIdx < Montage->SlotAnimTracks.Num(); ++SlotIdx)
	{
		const FSlotAnimationTrack& SlotTrack = Montage->SlotAnimTracks[SlotIdx];
		if (!SlotFilter.IsEmpty() && SlotTrack.SlotName != FName(*SlotFilter))
		{
			continue;
		}

		TSharedPtr<FJsonObject> SlotObj = MakeShared<FJsonObject>();
		SlotObj->SetNumberField(TEXT("slotIndex"), SlotIdx);
		SlotObj->SetStringField(TEXT("slotName"), SlotTrack.SlotName.ToString());
		SlotObj->SetNumberField(TEXT("trackLength"), SlotTrack.AnimTrack.GetLength());

		TArray<TSharedPtr<FJsonValue>> SegmentsArray;
		for (int32 SegIdx = 0; SegIdx < SlotTrack.AnimTrack.AnimSegments.Num(); ++SegIdx)
		{
			SegmentsArray.Add(MakeShared<FJsonValueObject>(
				MCPMontageSegments::DescribeSegment(SlotTrack.AnimTrack.AnimSegments[SegIdx], SegIdx)));
		}
		TotalSegments += SegmentsArray.Num();
		SlotObj->SetNumberField(TEXT("segmentCount"), SegmentsArray.Num());
		SlotObj->SetArrayField(TEXT("segments"), SegmentsArray);
		SlotsArray.Add(MakeShared<FJsonValueObject>(SlotObj));
	}

	if (!SlotFilter.IsEmpty() && SlotsArray.Num() == 0)
	{
		TArray<FString> Known;
		for (const FSlotAnimationTrack& Track : Montage->SlotAnimTracks)
		{
			Known.Add(Track.SlotName.ToString());
		}
		return MCPError(FString::Printf(
			TEXT("Montage has no slot named '%s' (slots: %s)"),
			*SlotFilter,
			Known.Num() > 0 ? *FString::Join(Known, TEXT(", ")) : TEXT("none")));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetNumberField(TEXT("montageLength"), Montage->GetPlayLength());
	Result->SetNumberField(TEXT("slotCount"), SlotsArray.Num());
	Result->SetNumberField(TEXT("totalSegments"), TotalSegments);
	Result->SetArrayField(TEXT("slots"), SlotsArray);

	// Sections, so a caller can see which markers already anchor to a segment.
	TArray<TSharedPtr<FJsonValue>> SectionsArray;
	for (int32 SectionIdx = 0; SectionIdx < Montage->CompositeSections.Num(); ++SectionIdx)
	{
		const FCompositeSection& Section = Montage->CompositeSections[SectionIdx];
		TSharedPtr<FJsonObject> SecObj = MakeShared<FJsonObject>();
		SecObj->SetNumberField(TEXT("sectionIndex"), SectionIdx);
		SecObj->SetStringField(TEXT("sectionName"), Section.SectionName.ToString());
		SecObj->SetNumberField(TEXT("startTime"), Section.GetTime());
		SecObj->SetStringField(TEXT("nextSection"), Section.NextSectionName.ToString());
		SecObj->SetNumberField(TEXT("slotIndex"), Section.GetSlotIndex());
		SecObj->SetNumberField(TEXT("segmentIndex"), Section.GetSegmentIndex());
		SectionsArray.Add(MakeShared<FJsonValueObject>(SecObj));
	}
	Result->SetArrayField(TEXT("sections"), SectionsArray);

	return MCPResult(Result);
}
TSharedPtr<FJsonValue> FAnimationHandlers::ListControlRigVariables(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	// In UE 5.7, ControlRigBlueprint was removed - load as a generic UBlueprint
	UObject* LoadedAsset = MCPLoadAssetObject(AssetPath);
	UBlueprint* CRBlueprint = Cast<UBlueprint>(LoadedAsset);
	if (!CRBlueprint)
	{
		return MCPError(FString::Printf(TEXT("Failed to load Blueprint at '%s'"), *AssetPath));
	}

	auto Result = MCPSuccess();

	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("name"), CRBlueprint->GetName());
	Result->SetStringField(TEXT("class"), CRBlueprint->GetClass()->GetName());
	if (CRBlueprint->ParentClass)
	{
		Result->SetStringField(TEXT("parentClass"), CRBlueprint->ParentClass->GetName());
	}

	// Read user-defined variables from the blueprint
	TArray<TSharedPtr<FJsonValue>> VariablesArray;
	for (const FBPVariableDescription& Var : CRBlueprint->NewVariables)
	{
		TSharedPtr<FJsonObject> VarObj = MakeShared<FJsonObject>();
		VarObj->SetStringField(TEXT("name"), Var.VarName.ToString());
		VarObj->SetStringField(TEXT("type"), Var.VarType.PinCategory.ToString());
		if (!Var.DefaultValue.IsEmpty())
		{
			VarObj->SetStringField(TEXT("defaultValue"), Var.DefaultValue);
		}
		VarObj->SetBoolField(TEXT("isPublic"),
			!!(Var.PropertyFlags & CPF_BlueprintVisible));
		VariablesArray.Add(MakeShared<FJsonValueObject>(VarObj));
	}
	Result->SetArrayField(TEXT("variables"), VariablesArray);
	Result->SetNumberField(TEXT("variableCount"), VariablesArray.Num());

	// List all graphs
	TArray<UEdGraph*> AllGraphs;
	CRBlueprint->GetAllGraphs(AllGraphs);
	TArray<TSharedPtr<FJsonValue>> GraphsArray;
	for (UEdGraph* Graph : AllGraphs)
	{
		if (!Graph) continue;
		TSharedPtr<FJsonObject> GraphObj = MakeShared<FJsonObject>();
		GraphObj->SetStringField(TEXT("name"), Graph->GetName());
		GraphObj->SetStringField(TEXT("class"), Graph->GetClass()->GetName());
		GraphObj->SetNumberField(TEXT("nodeCount"), Graph->Nodes.Num());
		GraphsArray.Add(MakeShared<FJsonValueObject>(GraphObj));
	}
	Result->SetArrayField(TEXT("graphs"), GraphsArray);

	return MCPResult(Result);
}

// #619 read_control_rig_hierarchy - per-element hierarchy metadata (name, type,
// index, parent) from a Control Rig asset's URigHierarchy. ControlRigBlueprint
// is gone in 5.7, so reach the 'Hierarchy' UPROPERTY via reflection.
TSharedPtr<FJsonValue> FAnimationHandlers::ReadControlRigHierarchy(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	UObject* LoadedAsset = MCPLoadAssetObject(AssetPath);
	UBlueprint* CRBlueprint = Cast<UBlueprint>(LoadedAsset);
	if (!CRBlueprint) return MCPError(FString::Printf(TEXT("Failed to load Blueprint at '%s'"), *AssetPath));

	FObjectProperty* HierProp = CastField<FObjectProperty>(CRBlueprint->GetClass()->FindPropertyByName(TEXT("Hierarchy")));
	if (!HierProp) return MCPError(TEXT("Asset has no 'Hierarchy' property - is this a Control Rig?"));

	URigHierarchy* Hierarchy = Cast<URigHierarchy>(HierProp->GetObjectPropertyValue_InContainer(CRBlueprint));
	if (!Hierarchy) return MCPError(TEXT("Control Rig Hierarchy is null"));

	const UEnum* TypeEnum = StaticEnum<ERigElementType>();
	TArray<TSharedPtr<FJsonValue>> Elements;
	for (const FRigElementKey& Key : Hierarchy->GetAllKeys(/*bTraverse=*/true))
	{
		TSharedPtr<FJsonObject> E = MakeShared<FJsonObject>();
		E->SetStringField(TEXT("name"), Key.Name.ToString());
		E->SetStringField(TEXT("type"), TypeEnum ? TypeEnum->GetNameStringByValue((int64)Key.Type) : FString::FromInt((int32)Key.Type));
		E->SetNumberField(TEXT("index"), Hierarchy->GetIndex(Key));
		const FRigElementKey Parent = Hierarchy->GetFirstParent(Key);
		if (Parent.IsValid())
		{
			E->SetStringField(TEXT("parent"), Parent.Name.ToString());
			E->SetStringField(TEXT("parentType"), TypeEnum ? TypeEnum->GetNameStringByValue((int64)Parent.Type) : FString());
		}
		Elements.Add(MakeShared<FJsonValueObject>(E));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetNumberField(TEXT("elementCount"), Elements.Num());
	Result->SetArrayField(TEXT("elements"), Elements);
	return MCPResult(Result);
}

// ===========================================================================
// v0.7.11 - Animation depth
// ===========================================================================

TSharedPtr<FJsonValue> FAnimationHandlers::SetRootMotionSettings(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;

	// Every parameter is read before anything can fail, so the spec contract
	// test sees the handler read each one it declares (#1057).
	bool EnableRootMotion = false;
	const bool bHasEnableRootMotion = TryGetBoolParam(Params, TEXT("enableRootMotion"), EnableRootMotion);
	bool ForceRootLock = false;
	const bool bHasForceRootLock = TryGetBoolParam(Params, TEXT("forceRootLock"), ForceRootLock);
	bool UseNormalizedRootMotionScale = false;
	const bool bHasUseNormalizedRootMotionScale = TryGetBoolParam(Params, TEXT("useNormalizedRootMotionScale"), UseNormalizedRootMotionScale);
	FString RootMotionMode;
	const bool bHasRootMotionMode = TryGetStringParam(Params, TEXT("rootMotionRootLock"), RootMotionMode);

	UAnimSequence* Seq = LoadAssetByPath<UAnimSequence>(AssetPath);
	if (!Seq) return MCPError(FString::Printf(TEXT("AnimSequence not found: %s"), *AssetPath));

	// Every field this action can write, read before any of them is touched.
	// The action is its own inverse, so the rollback carries all four whether or
	// not the caller passed them.
	const bool bPrevEnableRootMotion = Seq->bEnableRootMotion;
	const bool bPrevForceRootLock = Seq->bForceRootLock;
	const bool bPrevUseNormalizedRootMotionScale = Seq->bUseNormalizedRootMotionScale;
	const ERootMotionRootLock::Type PrevRootLock = Seq->RootMotionRootLock;
	const FString PrevRootLockName =
		PrevRootLock == ERootMotionRootLock::RefPose ? TEXT("RefPose")
		: (PrevRootLock == ERootMotionRootLock::AnimFirstFrame ? TEXT("AnimFirstFrame") : TEXT("Zero"));

	Seq->Modify();
	if (bHasEnableRootMotion)
	{
		Seq->bEnableRootMotion = EnableRootMotion;
	}
	if (bHasForceRootLock)
	{
		Seq->bForceRootLock = ForceRootLock;
	}
	if (bHasUseNormalizedRootMotionScale)
	{
		Seq->bUseNormalizedRootMotionScale = UseNormalizedRootMotionScale;
	}
	if (bHasRootMotionMode)
	{
		if      (RootMotionMode.Equals(TEXT("RefPose"),       ESearchCase::IgnoreCase)) Seq->RootMotionRootLock = ERootMotionRootLock::RefPose;
		else if (RootMotionMode.Equals(TEXT("AnimFirstFrame"), ESearchCase::IgnoreCase)) Seq->RootMotionRootLock = ERootMotionRootLock::AnimFirstFrame;
		else if (RootMotionMode.Equals(TEXT("Zero"),          ESearchCase::IgnoreCase)) Seq->RootMotionRootLock = ERootMotionRootLock::Zero;
	}

	Seq->PostEditChange();

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	MCPAnimSaveOutcome(Result, Seq, AssetPath);
	MCPSetUpdated(Result);
	Result->SetBoolField(TEXT("unchanged"),
		bPrevEnableRootMotion == Seq->bEnableRootMotion
		&& bPrevForceRootLock == Seq->bForceRootLock
		&& bPrevUseNormalizedRootMotionScale == Seq->bUseNormalizedRootMotionScale
		&& PrevRootLock == Seq->RootMotionRootLock);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetBoolField(TEXT("enableRootMotion"), Seq->bEnableRootMotion);
	Result->SetBoolField(TEXT("forceRootLock"), Seq->bForceRootLock);
	Result->SetBoolField(TEXT("previousEnableRootMotion"), bPrevEnableRootMotion);
	Result->SetBoolField(TEXT("previousForceRootLock"), bPrevForceRootLock);
	Result->SetBoolField(TEXT("previousUseNormalizedRootMotionScale"), bPrevUseNormalizedRootMotionScale);
	Result->SetStringField(TEXT("previousRootMotionRootLock"), PrevRootLockName);

	TSharedPtr<FJsonObject> Rollback = MakeShared<FJsonObject>();
	Rollback->SetStringField(TEXT("assetPath"), AssetPath);
	Rollback->SetBoolField(TEXT("enableRootMotion"), bPrevEnableRootMotion);
	Rollback->SetBoolField(TEXT("forceRootLock"), bPrevForceRootLock);
	Rollback->SetBoolField(TEXT("useNormalizedRootMotionScale"), bPrevUseNormalizedRootMotionScale);
	Rollback->SetStringField(TEXT("rootMotionRootLock"), PrevRootLockName);
	MCPSetRollback(Result, TEXT("set_root_motion_settings"), Rollback);
	Result->SetBoolField(TEXT("rollbackLossy"), false);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAnimationHandlers::AddVirtualBone(const TSharedPtr<FJsonObject>& Params)
{
	FString SkeletonPath;
	if (auto Err = RequireString(Params, TEXT("skeletonPath"), SkeletonPath)) return Err;
	FString SourceBone;
	if (auto Err = RequireString(Params, TEXT("sourceBone"), SourceBone)) return Err;
	FString TargetBone;
	if (auto Err = RequireString(Params, TEXT("targetBone"), TargetBone)) return Err;
	FString RequestedName = OptionalString(Params, TEXT("name")).TrimStartAndEnd();

	USkeleton* Skeleton = LoadAssetByPath<USkeleton>(SkeletonPath);
	if (!Skeleton) return MCPError(FString::Printf(TEXT("Skeleton not found: %s"), *SkeletonPath));

	// Virtual bones carry the engine's 'VB ' prefix, which is how the editor tells them apart.
	static const FString VirtualPrefix = TEXT("VB ");
	if (!RequestedName.IsEmpty() && !RequestedName.StartsWith(VirtualPrefix)) RequestedName = VirtualPrefix + RequestedName;
	if (!RequestedName.IsEmpty())
	{
		const FName Wanted(*RequestedName);
		const bool bTaken = Skeleton->GetReferenceSkeleton().FindBoneIndex(Wanted) != INDEX_NONE
			|| Skeleton->GetVirtualBones().ContainsByPredicate([&Wanted](const FVirtualBone& VB) { return VB.VirtualBoneName == Wanted; });
		if (bTaken)
		{
			return MCPError(FString::Printf(TEXT("'%s' is already a bone or virtual bone on '%s'"), *RequestedName, *SkeletonPath));
		}
	}

	Skeleton->Modify();
	FName NewBoneName;
	const bool bOk = Skeleton->AddNewVirtualBone(FName(*SourceBone), FName(*TargetBone), NewBoneName);
	if (!bOk)
	{
		return MCPError(TEXT("Failed to add virtual bone (source/target invalid or duplicate)"));
	}
	if (!RequestedName.IsEmpty())
	{
		Skeleton->RenameVirtualBone(NewBoneName, FName(*RequestedName));
		NewBoneName = FName(*RequestedName);
	}
	Skeleton->PostEditChange();

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	MCPAnimSaveOutcome(Result, Skeleton, SkeletonPath);
	MCPSetCreated(Result);
	Result->SetStringField(TEXT("skeletonPath"), SkeletonPath);
	Result->SetStringField(TEXT("virtualBoneName"), NewBoneName.ToString());

	TSharedPtr<FJsonObject> Rollback = MakeShared<FJsonObject>();
	Rollback->SetStringField(TEXT("skeletonPath"), SkeletonPath);
	Rollback->SetStringField(TEXT("virtualBoneName"), NewBoneName.ToString());
	MCPSetRollback(Result, TEXT("remove_virtual_bone"), Rollback);
	return MCPResult(Result);
}

TSharedPtr<FJsonValue> FAnimationHandlers::RemoveVirtualBone(const TSharedPtr<FJsonObject>& Params)
{
	FString SkeletonPath;
	if (auto Err = RequireString(Params, TEXT("skeletonPath"), SkeletonPath)) return Err;
	FString BoneName;
	if (auto Err = RequireString(Params, TEXT("virtualBoneName"), BoneName)) return Err;

	USkeleton* Skeleton = LoadAssetByPath<USkeleton>(SkeletonPath);
	if (!Skeleton) return MCPError(FString::Printf(TEXT("Skeleton not found: %s"), *SkeletonPath));

	// Idempotency: check if virtual bone exists
	const FName BoneFName(*BoneName);
	bool bFound = false;
	// The two bones the virtual bone spans. Captured here because the removal
	// destroys them, and they are what add_virtual_bone needs to re-create it.
	FString SourceBone, TargetBone;
	for (const FVirtualBone& VB : Skeleton->GetVirtualBones())
	{
		if (VB.VirtualBoneName == BoneFName)
		{
			bFound = true;
			SourceBone = VB.SourceBoneName.ToString();
			TargetBone = VB.TargetBoneName.ToString();
			break;
		}
	}
	if (!bFound)
	{
		auto Noop = MCPSuccess();
		Noop->SetStringField(TEXT("skeletonPath"), SkeletonPath);
		Noop->SetStringField(TEXT("virtualBoneName"), BoneName);
		Noop->SetBoolField(TEXT("alreadyDeleted"), true);
		return MCPResult(Noop);
	}

	Skeleton->Modify();
	TArray<FName> ToRemove = { BoneFName };
	Skeleton->RemoveVirtualBones(ToRemove);
	Skeleton->PostEditChange();

	TSharedPtr<FJsonObject> Result = MCPSuccess();
	MCPAnimSaveOutcome(Result, Skeleton, SkeletonPath);
	MCPSetUpdated(Result);
	Result->SetStringField(TEXT("skeletonPath"), SkeletonPath);
	Result->SetStringField(TEXT("removed"), BoneName);
	Result->SetBoolField(TEXT("deleted"), true);
	Result->SetBoolField(TEXT("alreadyDeleted"), false);
	Result->SetStringField(TEXT("sourceBone"), SourceBone);
	Result->SetStringField(TEXT("targetBone"), TargetBone);

	TSharedPtr<FJsonObject> Rollback = MakeShared<FJsonObject>();
	Rollback->SetStringField(TEXT("skeletonPath"), SkeletonPath);
	Rollback->SetStringField(TEXT("sourceBone"), SourceBone);
	Rollback->SetStringField(TEXT("targetBone"), TargetBone);
	Rollback->SetStringField(TEXT("name"), BoneName);
	MCPSetRollback(Result, TEXT("add_virtual_bone"), Rollback);
	Result->SetBoolField(TEXT("rollbackLossy"), false);
	Result->SetStringField(TEXT("rollbackNote"),
		TEXT("add_virtual_bone re-creates the bone from its source and target under the same name."));
	return MCPResult(Result);
}
TSharedPtr<FJsonValue> FAnimationHandlers::SetAnimBlueprintSkeleton(const TSharedPtr<FJsonObject>& Params)
{
	FString AssetPath;
	if (auto Err = RequireString(Params, TEXT("assetPath"), AssetPath)) return Err;
	FString SkeletonPath;
	if (auto Err = RequireString(Params, TEXT("skeletonPath"), SkeletonPath)) return Err;

	UAnimBlueprint* AnimBP = LoadAssetByPath<UAnimBlueprint>(AssetPath);
	if (!AnimBP) return MCPError(FString::Printf(TEXT("AnimBlueprint not found: %s"), *AssetPath));
	USkeleton* Skeleton = LoadAssetByPath<USkeleton>(SkeletonPath);
	if (!Skeleton) return MCPError(FString::Printf(TEXT("Skeleton not found: %s"), *SkeletonPath));

	// The skeleton the Blueprint targeted, read before the assignment: it is the
	// one value an inverse call can put back.
	const USkeleton* PrevSkeleton = AnimBP->TargetSkeleton;
	const FString PrevSkeletonPath = PrevSkeleton ? PrevSkeleton->GetPathName() : FString();

	AnimBP->TargetSkeleton = Skeleton;
	AnimBP->MarkPackageDirty();
	FKismetEditorUtilities::CompileBlueprint(AnimBP);

	auto Result = MCPSuccess();
	MCPAnimSaveOutcome(Result, AnimBP, AssetPath);
	MCPSetUpdated(Result);
	Result->SetBoolField(TEXT("unchanged"), PrevSkeleton == Skeleton);
	Result->SetStringField(TEXT("assetPath"), AssetPath);
	Result->SetStringField(TEXT("skeletonPath"), SkeletonPath);
	Result->SetStringField(TEXT("previousSkeletonPath"), PrevSkeletonPath);

	if (!PrevSkeletonPath.IsEmpty())
	{
		TSharedPtr<FJsonObject> Rollback = MakeShared<FJsonObject>();
		Rollback->SetStringField(TEXT("assetPath"), AssetPath);
		Rollback->SetStringField(TEXT("skeletonPath"), PrevSkeletonPath);
		MCPSetRollback(Result, TEXT("set_anim_blueprint_skeleton"), Rollback);
		Result->SetBoolField(TEXT("rollbackLossy"), false);
	}
	else
	{
		Result->SetBoolField(TEXT("rollbackPossible"), false);
		Result->SetStringField(TEXT("rollbackNote"),
			TEXT("The Blueprint had no target skeleton before this call. set_anim_blueprint_skeleton requires a skeletonPath and cannot clear the assignment, so there is no call that returns it to having none."));
	}
	return MCPResult(Result);
}
