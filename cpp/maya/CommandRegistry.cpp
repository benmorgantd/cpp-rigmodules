// This is the only file that includes every command header
#include "maya/CommandRegistry.h"
#include "maya/commands/ConstraintCmds.h"
#include "maya/commands/CreateRigCmd.h"
#include "maya/commands/GuideCmds.h"
#include "maya/commands/JointMarkupCmd.h"
#include "maya/commands/MarkerCmds.h"
#include "maya/commands/PoseSolverCmds.h"
#include "maya/commands/PoseSolverEditCmds.h"
#include "maya/commands/PushOutCmds.h"
#include "maya/commands/RemapCmds.h"
#include "maya/commands/RenameRigNodesCmd.h"
#include "maya/commands/RigControlCmds.h"
#include "maya/commands/RigDataFileCmds.h"
#include "maya/commands/RigInfoCmd.h"
#include "maya/commands/RigInverseCmds.h"
#include "maya/commands/RigKeyCmds.h"
#include "maya/commands/RigLookCmd.h"
#include "maya/commands/RigPoseCmds.h"
#include "maya/commands/SkeletonCmds.h"
#include "maya/commands/SkinWeightCmds.h"
#include "maya/commands/TemplateSchemaCmds.h"
#include "maya/commands/TwoBoneIkCmds.h"
#include "maya/contexts/SkinBrushContext.h"

const std::vector<CommandDescriptor>& CommandRegistry::all()
{
	// Function-local static: built on first call (during initializePlugin).
	static const std::vector<CommandDescriptor> descriptors =
	{
		{ CreateRigCmd::aCommandString, CreateRigCmd::creator, CreateRigCmd::newSyntax },
		{ CreateRigConstraintCmd::aCommandString, CreateRigConstraintCmd::creator, CreateRigConstraintCmd::newSyntax },
		{ SetConstraintWeightsCmd::aCommandString, SetConstraintWeightsCmd::creator, SetConstraintWeightsCmd::newSyntax },
		{ AddConstraintDriverCmd::aCommandString, AddConstraintDriverCmd::creator, AddConstraintDriverCmd::newSyntax },
		{ RemoveConstraintDriverCmd::aCommandString, RemoveConstraintDriverCmd::creator, RemoveConstraintDriverCmd::newSyntax },
		{ GetRigConstraintsCmd::aCommandString, GetRigConstraintsCmd::creator, GetRigConstraintsCmd::newSyntax },
		{ GetRigConstraintCandidatesCmd::aCommandString, GetRigConstraintCandidatesCmd::creator, GetRigConstraintCandidatesCmd::newSyntax },
		{ JointMarkupCmd::aCommandString, JointMarkupCmd::creator, JointMarkupCmd::newSyntax },
		{ GetRigControlsCmd::aCommandString, GetRigControlsCmd::creator, GetRigControlsCmd::newSyntax },
		{ SaveRigControlShapesCmd::aCommandString, SaveRigControlShapesCmd::creator, SaveRigControlShapesCmd::newSyntax },
		{ LoadRigControlShapesCmd::aCommandString, LoadRigControlShapesCmd::creator, LoadRigControlShapesCmd::newSyntax },
		{ GetRigMirrorControlCmd::aCommandString, GetRigMirrorControlCmd::creator, GetRigMirrorControlCmd::newSyntax },
		{ GetRigControlChannelsCmd::aCommandString, GetRigControlChannelsCmd::creator, GetRigControlChannelsCmd::newSyntax },
		{ GetRigControlInfoCmd::aCommandString, GetRigControlInfoCmd::creator, GetRigControlInfoCmd::newSyntax },
		{ GetRigControlSpaceCmd::aCommandString, GetRigControlSpaceCmd::creator, GetRigControlSpaceCmd::newSyntax },
		{ SetRigControlSpaceCmd::aCommandString, SetRigControlSpaceCmd::creator, SetRigControlSpaceCmd::newSyntax },
		{ MirrorRigControlShapesCmd::aCommandString, MirrorRigControlShapesCmd::creator, MirrorRigControlShapesCmd::newSyntax },
		{ ZeroRigControlsCmd::aCommandString, ZeroRigControlsCmd::creator, ZeroRigControlsCmd::newSyntax },
		{ MirrorRigPoseCmd::aCommandString, MirrorRigPoseCmd::creator, MirrorRigPoseCmd::newSyntax },
		{ FlipRigPoseCmd::aCommandString, FlipRigPoseCmd::creator, FlipRigPoseCmd::newSyntax },
		{ SaveRigPoseCmd::aCommandString, SaveRigPoseCmd::creator, SaveRigPoseCmd::newSyntax },
		{ LoadRigPoseCmd::aCommandString, LoadRigPoseCmd::creator, LoadRigPoseCmd::newSyntax },
		{ GetRigInfoCmd::aCommandString, GetRigInfoCmd::creator, GetRigInfoCmd::newSyntax },
		{ SetRigLookCmd::aCommandString, SetRigLookCmd::creator, SetRigLookCmd::newSyntax },
		{ GetRigDataFileInfoCmd::aCommandString, GetRigDataFileInfoCmd::creator, GetRigDataFileInfoCmd::newSyntax },
		{ SetRigDataFileMetaCmd::aCommandString, SetRigDataFileMetaCmd::creator, SetRigDataFileMetaCmd::newSyntax },
		{ SetRigMeshIdCmd::aCommandString, SetRigMeshIdCmd::creator, SetRigMeshIdCmd::newSyntax },
		{ SaveRigSkinWeightsCmd::aCommandString, SaveRigSkinWeightsCmd::creator, SaveRigSkinWeightsCmd::newSyntax },
		{ LoadRigSkinWeightsCmd::aCommandString, LoadRigSkinWeightsCmd::creator, LoadRigSkinWeightsCmd::newSyntax },
		{ PruneToMaxInfluencesCmd::aCommandString, PruneToMaxInfluencesCmd::creator, PruneToMaxInfluencesCmd::newSyntax },
		{ SmoothSkinWeightsCmd::aCommandString, SmoothSkinWeightsCmd::creator, SmoothSkinWeightsCmd::newSyntax },
		{ BakeDeltaMushToSkinClusterCmd::aCommandString, BakeDeltaMushToSkinClusterCmd::creator, BakeDeltaMushToSkinClusterCmd::newSyntax },
		{ SaveRigSkeletonCmd::aCommandString, SaveRigSkeletonCmd::creator, SaveRigSkeletonCmd::newSyntax },
		{ LoadRigSkeletonCmd::aCommandString, LoadRigSkeletonCmd::creator, LoadRigSkeletonCmd::newSyntax },
		{ PoseRigFromJointPoseCmd::aCommandString, PoseRigFromJointPoseCmd::creator, PoseRigFromJointPoseCmd::newSyntax },
		{ AnimateRigFromJointClipCmd::aCommandString, AnimateRigFromJointClipCmd::creator, AnimateRigFromJointClipCmd::newSyntax },
		{ GetRigKeysCmd::aCommandString, GetRigKeysCmd::creator, GetRigKeysCmd::newSyntax },
		{ SetRigKeysCmd::aCommandString, SetRigKeysCmd::creator, SetRigKeysCmd::newSyntax },
		{ SaveRigAnimationCmd::aCommandString, SaveRigAnimationCmd::creator, SaveRigAnimationCmd::newSyntax },
		{ LoadRigAnimationCmd::aCommandString, LoadRigAnimationCmd::creator, LoadRigAnimationCmd::newSyntax },
		{ SetRigIkFkBlendCmd::aCommandString, SetRigIkFkBlendCmd::creator, SetRigIkFkBlendCmd::newSyntax },
		{ RenameRigNodesCmd::aCommandString, RenameRigNodesCmd::creator, RenameRigNodesCmd::newSyntax },
		{ MarkerMarkupCmd::aCommandString, MarkerMarkupCmd::creator, MarkerMarkupCmd::newSyntax },
		{ SaveRigMarkersCmd::aCommandString, SaveRigMarkersCmd::creator, SaveRigMarkersCmd::newSyntax },
		{ LoadRigMarkersCmd::aCommandString, LoadRigMarkersCmd::creator, LoadRigMarkersCmd::newSyntax },
		{ MirrorRigMarkersCmd::aCommandString, MirrorRigMarkersCmd::creator, MirrorRigMarkersCmd::newSyntax },
		{ GetRigMarkersCmd::aCommandString, GetRigMarkersCmd::creator, GetRigMarkersCmd::newSyntax },
		{ ShowRigPushOutsCmd::aCommandString, ShowRigPushOutsCmd::creator, ShowRigPushOutsCmd::newSyntax },
		{ HideRigPushOutsCmd::aCommandString, HideRigPushOutsCmd::creator, HideRigPushOutsCmd::newSyntax },
		{ GetRigPushOutCapsuleCmd::aCommandString, GetRigPushOutCapsuleCmd::creator, GetRigPushOutCapsuleCmd::newSyntax },
		{ SetRigPoseCmd::aCommandString, SetRigPoseCmd::creator, SetRigPoseCmd::newSyntax },
		{ RemoveRigPoseCmd::aCommandString, RemoveRigPoseCmd::creator, RemoveRigPoseCmd::newSyntax },
		{ RenameRigPoseCmd::aCommandString, RenameRigPoseCmd::creator, RenameRigPoseCmd::newSyntax },
		{ MirrorRigSolverPoseCmd::aCommandString, MirrorRigSolverPoseCmd::creator, MirrorRigSolverPoseCmd::newSyntax },
		{ SaveRigSolverPosesCmd::aCommandString, SaveRigSolverPosesCmd::creator, SaveRigSolverPosesCmd::newSyntax },
		{ LoadRigSolverPosesCmd::aCommandString, LoadRigSolverPosesCmd::creator, LoadRigSolverPosesCmd::newSyntax },
		{ GetRigPoseSolverCmd::aCommandString, GetRigPoseSolverCmd::creator, GetRigPoseSolverCmd::newSyntax },
		{ GetRigPoseSolverCandidatesCmd::aCommandString, GetRigPoseSolverCandidatesCmd::creator, GetRigPoseSolverCandidatesCmd::newSyntax },
		{ CreateRigPoseSolversCmd::aCommandString, CreateRigPoseSolversCmd::creator, CreateRigPoseSolversCmd::newSyntax },
		{ DeleteRigPoseSolverCmd::aCommandString, DeleteRigPoseSolverCmd::creator, DeleteRigPoseSolverCmd::newSyntax },
		{ EditRigPoseSolverCmd::aCommandString, EditRigPoseSolverCmd::creator, EditRigPoseSolverCmd::newSyntax },
		{ ShowRigPoseSolversCmd::aCommandString, ShowRigPoseSolversCmd::creator, ShowRigPoseSolversCmd::newSyntax },
		{ HideRigPoseSolversCmd::aCommandString, HideRigPoseSolversCmd::creator, HideRigPoseSolversCmd::newSyntax },
		{ GetRigRemapCmd::aCommandString, GetRigRemapCmd::creator, GetRigRemapCmd::newSyntax },
		{ CreateRigGuideCmd::aCommandString, CreateRigGuideCmd::creator, CreateRigGuideCmd::newSyntax },
		{ SetRigGuideJointCountCmd::aCommandString, SetRigGuideJointCountCmd::creator, SetRigGuideJointCountCmd::newSyntax },
		{ InsertRigGuidePinCmd::aCommandString, InsertRigGuidePinCmd::creator, InsertRigGuidePinCmd::newSyntax },
		{ RemoveRigGuidePinCmd::aCommandString, RemoveRigGuidePinCmd::creator, RemoveRigGuidePinCmd::newSyntax },
		{ SetRigGuideMirrorCmd::aCommandString, SetRigGuideMirrorCmd::creator, SetRigGuideMirrorCmd::newSyntax },
		{ DuplicateRigGuideCmd::aCommandString, DuplicateRigGuideCmd::creator, DuplicateRigGuideCmd::newSyntax },
		{ RenameRigGuideCmd::aCommandString, RenameRigGuideCmd::creator, RenameRigGuideCmd::newSyntax },
		{ DeleteRigGuideCmd::aCommandString, DeleteRigGuideCmd::creator, DeleteRigGuideCmd::newSyntax },
		{ FitRigGuideLengthsCmd::aCommandString, FitRigGuideLengthsCmd::creator, FitRigGuideLengthsCmd::newSyntax },
		{ SetRigGuideJointFlagsCmd::aCommandString, SetRigGuideJointFlagsCmd::creator, SetRigGuideJointFlagsCmd::newSyntax },
		{ SetRigGuideDisplaySizeCmd::aCommandString,SetRigGuideDisplaySizeCmd::creator, SetRigGuideDisplaySizeCmd::newSyntax },
		{ SaveRigGuidesCmd::aCommandString, SaveRigGuidesCmd::creator, SaveRigGuidesCmd::newSyntax },
		{ LoadRigGuidesCmd::aCommandString, LoadRigGuidesCmd::creator, LoadRigGuidesCmd::newSyntax },
		{ GetRigGuidesCmd::aCommandString, GetRigGuidesCmd::creator, GetRigGuidesCmd::newSyntax },
		{ CreateRigSkeletonFromGuidesCmd::aCommandString, CreateRigSkeletonFromGuidesCmd::creator, CreateRigSkeletonFromGuidesCmd::newSyntax },
		{ CreateRigMarkersFromGuidesCmd::aCommandString, CreateRigMarkersFromGuidesCmd::creator, CreateRigMarkersFromGuidesCmd::newSyntax },
		{ GetRigJointPlanarityCmd::aCommandString, GetRigJointPlanarityCmd::creator, GetRigJointPlanarityCmd::newSyntax },
		{ GetRigTemplateSchemaCmd::aCommandString, GetRigTemplateSchemaCmd::creator, GetRigTemplateSchemaCmd::newSyntax },
		{ ValidateRigTemplateCmd::aCommandString, ValidateRigTemplateCmd::creator, ValidateRigTemplateCmd::newSyntax }
	};
	return descriptors;
}

const std::vector<ContextDescriptor>& CommandRegistry::contexts()
{
	static const std::vector<ContextDescriptor> descriptors =
	{
		{ SkinBrushCtxCmd::aCommandString, SkinBrushCtxCmd::creator, SkinBrushStrokeCmd::aCommandString, SkinBrushStrokeCmd::creator, SkinBrushStrokeCmd::newSyntax }
	};
	return descriptors;
}
