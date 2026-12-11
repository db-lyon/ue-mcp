#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonValue.h"
#include "Dom/JsonObject.h"
#include "HandlerUtils.h"

/** Save Asset's package and record saved/saveError on Result. A save that did
 *  not reach disk fails the result (#931). Returns whether it saved. */
inline bool MCPAnimSaveOutcome(const TSharedPtr<FJsonObject>& Result, UObject* Asset, const FString& AssetPath)
{
	FString SaveError;
	const bool bSaved = SaveAssetPackageChecked(Asset, SaveError);
	MCPNoteSaveOutcome(Result, AssetPath, bSaved, SaveError);
	return bSaved;
}

class FAnimationHandlers
{
public:
	static void RegisterHandlers(class FMCPHandlerRegistry& Registry);

private:
	// Existing read-only queries
	static TSharedPtr<FJsonValue> ListAnimAssets(const TSharedPtr<FJsonObject>& Params);

	// #1917: Animation Layer Interfaces, their layers and input poses. AnimationHandlers_Layers.cpp.
	static TSharedPtr<FJsonValue> CreateAnimLayerInterface(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> AddAnimLayer(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> AddLayerInputPose(const TSharedPtr<FJsonObject>& Params);

	// Real-bone skeleton editing, in AnimationHandlers_Skeleton.cpp. Before
	// this the bridge could list bones and add virtual ones, and could not
	// touch a real bone at all. USkeletonModifier batches every hierarchy
	// change and writes only on commit, so the lifecycle is explicit the way
	// begin/apply/bake_control_rig_edit already is.
	static TSharedPtr<FJsonValue> BeginSkeletonEdit(const TSharedPtr<FJsonObject>& Params);
	// Creates a real USkeleton through USkeletonFactory and therefore assigns it
	// to the source mesh as the engine's Create Skeleton asset flow does.
	static TSharedPtr<FJsonValue> CreateSkeleton(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> EditSkeletonBones(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> CommitSkeletonEdit(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> CancelSkeletonEdit(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetBoneRetargeting(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> AuthorBlendProfile(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> EditCurveMetadata(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RegisterCompatibleSkeleton(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ListSkeletalMeshes(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetSkeletonInfo(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ListSockets(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetPhysicsAssetInfo(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetPhysicsAssetConstraints(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetPhysicsAssetConstraintLimits(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetPhysicsAssetBodyMaterial(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetPhysicsAssetBodies(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetPhysicsAssetBodyShapes(const TSharedPtr<FJsonObject>& Params);
	// A body for a bone that has none, and its removal, the rollback of the add (#2177).
	static TSharedPtr<FJsonValue> AddPhysicsAssetBody(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RemovePhysicsAssetBody(const TSharedPtr<FJsonObject>& Params);
	// Bodies against the skin they cover, and drawn over the mesh, in AnimationHandlers_PhysicsFit.cpp (#2177).
	static TSharedPtr<FJsonValue> CheckPhysicsAssetFit(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> CapturePhysicsAssetBodies(const TSharedPtr<FJsonObject>& Params);

	// Read handlers for animation asset types
	static TSharedPtr<FJsonValue> ReadAnimBlueprint(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ReadAnimMontage(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ReadAnimSequence(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ScanAnimationTracks(const TSharedPtr<FJsonObject>& Params);

	// Read handlers for blendspace
	static TSharedPtr<FJsonValue> ReadBlendspace(const TSharedPtr<FJsonObject>& Params);

	// Create handlers for animation asset types
	static TSharedPtr<FJsonValue> CreateAnimBlueprint(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> CreateMontage(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> AuthorMontagesBatch(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> CreateBlendspace(const TSharedPtr<FJsonObject>& Params);
	// #248: add a sample to a BlendSpace.
	static TSharedPtr<FJsonValue> AddBlendSample(const TSharedPtr<FJsonObject>& Params);
	// #272: move an existing sample to new coordinates / swap its animation.
	static TSharedPtr<FJsonValue> SetBlendSample(const TSharedPtr<FJsonObject>& Params);
	// #459: one-call axis-params + samples authoring for BlendSpace1D/2D.
	static TSharedPtr<FJsonValue> PopulateBlendspace(const TSharedPtr<FJsonObject>& Params);
	// #459 partner: explicit BlendSpace1D creation (defaults grid for 1D).
	static TSharedPtr<FJsonValue> CreateBlendspace1D(const TSharedPtr<FJsonObject>& Params);

	// Notify handlers
	static TSharedPtr<FJsonValue> AddAnimNotify(const TSharedPtr<FJsonObject>& Params);
	// #471: per-name removal so migration scripts can prune obsolete notifies
	// without scanning through Python's AnimationLibrary.
	static TSharedPtr<FJsonValue> RemoveAnimNotify(const TSharedPtr<FJsonObject>& Params);

	// Animation sequence authoring
	static TSharedPtr<FJsonValue> CreateSequence(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetBoneKeyframes(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> BakeKeyframesBatch(const TSharedPtr<FJsonObject>& Params);
	// #1162: time-reversed copy of an AnimSequence, or the sequence reversed in
	// place. Lives in AnimationHandlers_Reverse.cpp.
	static TSharedPtr<FJsonValue> ReverseSequence(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> GetBoneTransforms(const TSharedPtr<FJsonObject>& Params);
	// #656: compare an animation/pose asset's curve names against a skeletal
	// mesh's morph target names and report matches/mismatches.
	static TSharedPtr<FJsonValue> CompareCurvesToMorphTargets(const TSharedPtr<FJsonObject>& Params);

	// Montage editing
	static TSharedPtr<FJsonValue> SetMontageSequence(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetMontageProperties(const TSharedPtr<FJsonObject>& Params);

	// State machine authoring
	static TSharedPtr<FJsonValue> CreateStateMachine(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> AddState(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> AddTransition(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetStateAnimation(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetTransitionBlend(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetTransitionCondition(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ReadStateMachine(const TSharedPtr<FJsonObject>& Params);

	// AnimGraph inspection (#23 / #91)
	static TSharedPtr<FJsonValue> ReadAnimGraph(const TSharedPtr<FJsonObject>& Params);
	// #657: deep-dump the FAnimNode_* struct of anim graph nodes (PoseDriver
	// PoseTargets/PoseAsset/RBF params, etc.) that read_anim_graph omits.
	static TSharedPtr<FJsonValue> InspectAnimNodes(const TSharedPtr<FJsonObject>& Params);

	// Float curve authoring (#79 / #24)
	static TSharedPtr<FJsonValue> AddCurve(const TSharedPtr<FJsonObject>& Params);
	// #712: set float-curve key VALUES directly (add_curve only names an empty curve).
	static TSharedPtr<FJsonValue> SetAnimCurveKeys(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ReadAnimCurveKeys(const TSharedPtr<FJsonObject>& Params);
	// #712: instantiate + run a UAnimationModifier subclass on an AnimSequence
	// (e.g. DistanceCurveModifier to bake a Distance curve from root motion).
	static TSharedPtr<FJsonValue> ApplyAnimationModifier(const TSharedPtr<FJsonObject>& Params);

	// Montage slot & section editing (#78, #27)
	static TSharedPtr<FJsonValue> SetMontageSlot(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> AddMontageSection(const TSharedPtr<FJsonObject>& Params);

	// #826: multi-segment montage authoring. UAnimMontage::SlotAnimTracks is not
	// reachable from script, so appending a second animation to a slot has to
	// happen here.
	static TSharedPtr<FJsonValue> AddMontageSegment(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RemoveMontageSegment(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ListMontageSegments(const TSharedPtr<FJsonObject>& Params);

	// IK Rig (#93)
	static TSharedPtr<FJsonValue> CreateIKRig(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ReadIKRig(const TSharedPtr<FJsonObject>& Params);
	// UE 5.8 full-body IK definition authoring over an existing IK Rig.
	static TSharedPtr<FJsonValue> ConfigureIKRig(const TSharedPtr<FJsonObject>& Params);

	// Control Rig (#11)
	static TSharedPtr<FJsonValue> ListControlRigVariables(const TSharedPtr<FJsonObject>& Params);
	// #774: full RigVM model inspection - nodes, pins, links, variable metadata.
	static TSharedPtr<FJsonValue> ReadControlRigGraph(const TSharedPtr<FJsonObject>& Params);
	// #619 per-element Control Rig hierarchy metadata (name, type, index, parent)
	static TSharedPtr<FJsonValue> ReadControlRigHierarchy(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetControlRigHierarchyFromAsset(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetControlRigPinDefault(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> AddControlRigNode(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> DumpBonePoses(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> MeasurePose(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> LinkControlRigPins(const TSharedPtr<FJsonObject>& Params);
	// #1133 Control Rig Blueprint from a skeletal mesh or skeleton, via the engine factory.
	static TSharedPtr<FJsonValue> CreateControlRig(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetControlRigPreviewMesh(const TSharedPtr<FJsonObject>& Params);

	// UE 5.8 Control Rig editing in Sequencer. Source AnimSequences are read-only;
	// edits live in a LevelSequence until explicitly baked to a new AnimSequence.
	static TSharedPtr<FJsonValue> BeginControlRigEdit(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ReadControlRigEdit(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> CaptureControlRigPose(const TSharedPtr<FJsonObject>& Params);
	// #1821/#2212 render skeletal meshes posed at animation times or bone rotations, in a preview world
	static TSharedPtr<FJsonValue> RenderPose(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ApplyControlRigEdits(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> BakeControlRigEdit(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> BakeSequenceAnimation(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> AnalyzeAnimation(const TSharedPtr<FJsonObject>& Params);

	// v0.7.11 - depth
	static TSharedPtr<FJsonValue> SetRootMotionSettings(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> AddVirtualBone(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RemoveVirtualBone(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> CreateAnimComposite(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ListAnimModifiers(const TSharedPtr<FJsonObject>& Params);

	// v0.7.11 - issue fixes
	static TSharedPtr<FJsonValue> CreateIKRetargeter(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ReadIKRetargeter(const TSharedPtr<FJsonObject>& Params);
	// UE 5.8 retarget op, chain-map, preview-mesh and retarget-pose authoring.
	static TSharedPtr<FJsonValue> ConfigureIKRetargeter(const TSharedPtr<FJsonObject>& Params);
	// #701/#703: IK rig/retargeter authoring tail + batch retarget bake.
	static TSharedPtr<FJsonValue> SetIKRigMesh(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetIKRetargeterRig(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> AutoAlignRetargetPose(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ResetRetargetPose(const TSharedPtr<FJsonObject>& Params);
	// Retarget pose cleanup through UIKRetargeterController, UE 5.7+ (#1288).
	static TSharedPtr<FJsonValue> RemoveRetargetPose(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RenameRetargetPose(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> BatchRetargetAnimations(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetAnimBlueprintSkeleton(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ReadBoneTrack(const TSharedPtr<FJsonObject>& Params);
	// Read-modify-write of raw bone tracks across sequences, in AnimationHandlers_BoneTracks.cpp (#1227).
	static TSharedPtr<FJsonValue> TransformBoneTracks(const TSharedPtr<FJsonObject>& Params);
	// A new sequence blended per bone from other sequences' poses, in AnimationHandlers_Compose.cpp (#1230).
	static TSharedPtr<FJsonValue> ComposePoseSequence(const TSharedPtr<FJsonObject>& Params);

	// v1.0.0-rc.2 - animation authoring gaps (#153, #154)
	static TSharedPtr<FJsonValue> SetSequenceProperties(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> BakeRootMotionFromBone(const TSharedPtr<FJsonObject>& Params);

	// v0.7.15 - PoseSearch (motion matching)
	static TSharedPtr<FJsonValue> CreatePoseSearchDatabase(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetPoseSearchSchema(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> AddPoseSearchSequence(const TSharedPtr<FJsonObject>& Params);
	// #684: bulk clip-list authoring with per-entry flags (mirror/reselection/sampling).
	static TSharedPtr<FJsonValue> SetPoseSearchClips(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> BuildPoseSearchIndex(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ReadPoseSearchDatabase(const TSharedPtr<FJsonObject>& Params);

	// Motion Matching content pipeline: schema, mirror table, normalization set,
	// database tuning (AnimationHandlers_MotionMatching.cpp).
	static TSharedPtr<FJsonValue> CreatePoseSearchSchema(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> AddPoseSearchSchemaPoseChannel(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> AddPoseSearchSchemaTrajectoryChannel(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ReadPoseSearchSchema(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> CreateMirrorDataTable(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ReadMirrorDataTable(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> CreatePoseSearchNormalizationSet(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> SetPoseSearchDatabaseSettings(const TSharedPtr<FJsonObject>& Params);
	// Motion Matching runtime AnimGraph nodes.
	static TSharedPtr<FJsonValue> AddMotionMatchingNode(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> AddPoseHistoryNode(const TSharedPtr<FJsonObject>& Params);
	// Drive the MM node's Database from a ChooserTable (runtime database selection).
	static TSharedPtr<FJsonValue> SetMotionMatchingChooser(const TSharedPtr<FJsonObject>& Params);

	// #713 - distance-matching graph authoring
	// Add a Sequence Evaluator node (explicit-time player distance matching drives).
	static TSharedPtr<FJsonValue> AddSequenceEvaluator(const TSharedPtr<FJsonObject>& Params);
	// Bind a thread-safe anim-node function to a node's OnUpdate/OnBecomeRelevant/
	// OnInitialUpdate (the mechanism distance matching uses to advance the evaluator).
	static TSharedPtr<FJsonValue> BindAnimNodeFunction(const TSharedPtr<FJsonObject>& Params);

	// #419/#420 - live-actor skeletal reads + rebind + preview (moved from Level)
	static TSharedPtr<FJsonValue> GetBoneTransform(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> ListBones(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RebindLeaderPose(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> PreviewAnimation(const TSharedPtr<FJsonObject>& Params);
	// Live-only post-process AnimBP override. This deliberately targets a
	// spawned/placed component, never a mesh or component-template asset.
	static TSharedPtr<FJsonValue> SetLivePostProcessAnimBlueprint(const TSharedPtr<FJsonObject>& Params);

	// Animation authoring depth, in AnimationHandlers_RemovalAndNotifies.cpp. The removal
	// half of the surface plus the two things that could not be authored at
	// all. Five adds already documented their own missing inverse in a source
	// comment ("No rollback: no paired remove_* handler"); those are the five
	// removals here. set_state_machine_entry is the one that made state
	// machines work: nothing ever wired the entry node, so a machine authored
	// through the bridge had no initial state and output the reference pose.
	static TSharedPtr<FJsonValue> SetStateMachineEntry(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RemoveState(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RemoveTransition(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RemoveStateMachine(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RemoveMontageSection(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RemoveAnimCurve(const TSharedPtr<FJsonObject>& Params);
	// Windowed notifies. add_anim_notify only ever writes FAnimNotifyEvent::Notify,
	// so a notify STATE (NotifyStateClass + Duration + EndLink) had no route in,
	// and remove_anim_notify's class filter cannot see one either.
	static TSharedPtr<FJsonValue> AddNotifyState(const TSharedPtr<FJsonObject>& Params);
	static TSharedPtr<FJsonValue> RemoveNotifyState(const TSharedPtr<FJsonObject>& Params);
	// Sync markers: apply, refresh, register on the skeleton, read back. A raw
	// property write reaches AuthoredSyncMarkers and leaves it inert.
	static TSharedPtr<FJsonValue> SetSyncMarkers(const TSharedPtr<FJsonObject>& Params);

	// #922/#926 - the evaluated pose off a live SkeletalMeshComponent, for a set
	// of bones at once. Lives in AnimationHandlers_SkeletalLive.cpp.
	static TSharedPtr<FJsonValue> GetLiveBoneTransforms(const TSharedPtr<FJsonObject>& Params);

	// #923/#926/#922 - evaluated pose reads off an asset. Live in
	// AnimationHandlers_Pose.cpp.
	// Evaluate an AnimSequence (or a BlendSpace at a blend position) at given
	// frames or times and return composed transforms.
	static TSharedPtr<FJsonValue> SamplePose(const TSharedPtr<FJsonObject>& Params);
	// Planted-foot speed of a clip, which every retarget changes by the target
	// skeleton's leg-length ratio and so has to be re-measured per clip.
	static TSharedPtr<FJsonValue> MeasureNaturalSpeed(const TSharedPtr<FJsonObject>& Params);

	// #2190 - height, axes and per-bone frame differences between two rigs.
	// Lives in AnimationHandlers_CompareRigs.cpp.
	static TSharedPtr<FJsonValue> CompareRigs(const TSharedPtr<FJsonObject>& Params);
};
