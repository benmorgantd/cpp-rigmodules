#pragma once

// No Maya headers here: the Maya-free core (JointMarkup) includes this file.
// Maya-typed constants live in Colors.h.
#include <array>
#include <string_view>

// The plugin version MFnPlugin registers, and the one stamped on every rig root a build creates.
namespace PluginInfo
{
	inline constexpr const char* Vendor{ "Ben Morgan" };
	inline constexpr const char* Version{ "0.1" };
	// Maya Profiler category for the plugin's events (ProfilerUtils).
	inline constexpr const char* ProfilerCategory{ "RigModules" };
}

namespace RigControlNodeAttr
{
	inline constexpr const char* ShapeType{ "shapeType" };
	// Same order as the ShapeType enum in ControlShapes.h, which static_asserts the count.
	// Public API: templates and shape files store these names.
	namespace ShapeTypes
	{
		inline constexpr std::array All =
		{
			"Box",
			"Sphere",
			"Circle",
			"Capsule",
			"Triangle",
			"Cylinder",
			"Square",
			"HalfCircleArrow",
			"ArchedDoubleArrow",
			"PointedCircle",
			"Diamond",
			"CircleArrow",
			"Dome",
			"SingleArrow",
			"FourArrow",
			"CircleStick",
			"Pivot",
			"Axis"
		};
	}
	inline constexpr const char* ShapeTransform{ "shapeTransform" };
	inline constexpr const char* WireframeColor{ "wireframeColor" };
	inline constexpr const char* WireframeAlpha{ "wireframeAlpha" };
	inline constexpr const char* Filled{ "filled" };
	inline constexpr const char* Xray{ "xray" };
	// Whether the control draws. A module drives it from the ik/fk blend instead of the transform's visibility, because visibility
	// inherits through the DAG and would hide every control parented under a hidden one. Not keyable, not a channel.
	inline constexpr const char* Shown{ "shown" };
	inline constexpr const char* RigModule{ "rigModule" };
	// One JSON string per control, see ControlMarkup.h. Its keys reuse JointMarkupKey and RigAttr::Side.
	inline constexpr const char* ControlMarkup{ "controlMarkup" };
}

// Keys in a control shape file, see ControlShapeFile.h. Public API: saved shape files depend on them.
// The per-control keys reuse the RigControlNodeAttr attribute names.
namespace ControlShapeFileKey
{
	inline constexpr const char* FormatVersion{ "formatVersion" };
	inline constexpr const char* Controls{ "controls" };
}

// Keys in a pose file, see PoseFile.h. Public API: saved poses depend on them.
namespace PoseFileKey
{
	inline constexpr const char* FormatVersion{ "formatVersion" };
	inline constexpr const char* Meta{ "meta" };
	inline constexpr const char* Controls{ "controls" };
}

// Keys of the `meta` object in a pose file and a ControlAnim file, see LibraryMeta.h. Public API: saved library
// files and the library browser's search depend on them. The first block is filled from the rig when a file is saved,
// and the rest comes from the caller.
namespace LibraryMetaKey
{
	inline constexpr const char* AssetId{ "assetId" };
	inline constexpr const char* RigName{ "rigName" };
	inline constexpr const char* SkeletonHash{ "skeletonHash" };
	inline constexpr const char* MarkersHash{ "markersHash" };   // An older file has none and reads as unknown
	inline constexpr const char* PluginVersion{ "pluginVersion" };
	inline constexpr const char* Created{ "created" };

	inline constexpr const char* Template{ "template" };
	inline constexpr const char* Skeleton{ "skeleton" };

	// Version 2 names, renamed by the version 3 update step. Read only by that step.
	inline constexpr const char* V2Variant{ "variant" };
	inline constexpr const char* V2SkeletonId{ "skeletonId" };
	inline constexpr const char* Author{ "author" };
	inline constexpr const char* Description{ "description" };
	inline constexpr const char* Category{ "category" };
	inline constexpr const char* Status{ "status" };
	inline constexpr const char* Tags{ "tags" };
	inline constexpr const char* RigRegions{ "rigRegions" };
}

// Keys of one file in getRigDataFileInfo's JSON result, see LibraryFile.h. Public API: the library browser reads them.
namespace DataFileInfoKey
{
	inline constexpr const char* File{ "file" };
	inline constexpr const char* Error{ "error" };
	inline constexpr const char* Kind{ "kind" };
	inline constexpr const char* FormatVersion{ "formatVersion" };
	inline constexpr const char* Meta{ "meta" };
	inline constexpr const char* FrameRate{ "frameRate" };
	inline constexpr const char* StartFrame{ "startFrame" };
	inline constexpr const char* EndFrame{ "endFrame" };
	inline constexpr const char* ControlCount{ "controlCount" };
	inline constexpr const char* ChannelCount{ "channelCount" };
	inline constexpr const char* UnmatchedControls{ "unmatchedControls" };
	inline constexpr const char* KindPose{ "pose" };
	inline constexpr const char* KindAnimation{ "animation" };
}

// Keys in a JointClip file, see JointClipFile.h. Public API: the Python capture writes them.
namespace JointClipFileKey
{
	inline constexpr const char* FormatVersion{ "formatVersion" };
	inline constexpr const char* FrameRate{ "frameRate" };
	inline constexpr const char* StartFrame{ "startFrame" };
	inline constexpr const char* Joints{ "joints" };
	inline constexpr const char* Poses{ "poses" };
	inline constexpr const char* Path{ "path" };
	inline constexpr const char* Markup{ "markup" };
	inline constexpr const char* Rest{ "rest" };
	inline constexpr const char* Translate{ "translate" };
	inline constexpr const char* Rotate{ "rotate" };
	inline constexpr const char* Scale{ "scale" };
}

// Keys in a ControlAnim file and in the keys payload of getRigKeys and setRigKeys, see ControlAnimFile.h and RigKeys.h.
// Public API: saved animation depends on them.
namespace ControlAnimKey
{
	inline constexpr const char* FormatVersion{ "formatVersion" };
	inline constexpr const char* FrameRate{ "frameRate" };
	inline constexpr const char* StartFrame{ "startFrame" };
	inline constexpr const char* EndFrame{ "endFrame" };
	inline constexpr const char* Meta{ "meta" };
	inline constexpr const char* Controls{ "controls" };
	inline constexpr const char* Weighted{ "weighted" };
	inline constexpr const char* PreInfinity{ "preInfinity" };
	inline constexpr const char* PostInfinity{ "postInfinity" };
	inline constexpr const char* Keys{ "keys" };
}

// Keys in a skin weight file, see SkinWeightFile.h. Public API: saved weight files depend on them.
namespace SkinWeightFileKey
{
	inline constexpr const char* FormatVersion{ "formatVersion" };
	inline constexpr const char* MeshId{ "meshId" };
	inline constexpr const char* MeshName{ "meshName" };
	inline constexpr const char* VertexCount{ "vertexCount" };
	inline constexpr const char* FaceCount{ "faceCount" };
	inline constexpr const char* TopologyHash{ "topologyHash" };
	inline constexpr const char* SkeletonHash{ "skeletonHash" };   // version 2
	inline constexpr const char* SkinMethod{ "skinMethod" };
	inline constexpr const char* Influences{ "influences" };
	inline constexpr const char* Weights{ "weights" };
	inline constexpr const char* BlendWeights{ "blendWeights" };   // only for WeightBlended
	inline constexpr const char* Skeleton{ "skeleton" };           // version 3: every marked joint and its parent
}

// Keys of the look report setRigLook returns, see LookReport.h. Public API: mayadev reads them.
namespace LookReportKey
{
	inline constexpr const char* LookRoot{ "lookRoot" };
	inline constexpr const char* SkeletonStale{ "skeletonStale" };
	inline constexpr const char* Meshes{ "meshes" };
	inline constexpr const char* MeshId{ "meshId" };
	inline constexpr const char* MeshName{ "meshName" };
	inline constexpr const char* Result{ "result" };
	inline constexpr const char* Reasons{ "reasons" };
	inline constexpr const char* StaleSkeleton{ "staleSkeleton" };
}

// A mesh's result in the look report: how far down the fallback ladder it went.
namespace LookResult
{
	inline constexpr const char* Loaded{ "loaded" };           // the file's weights as saved
	inline constexpr const char* Folded{ "folded" };           // some influences moved up to the next skin joint
	inline constexpr const char* Transferred{ "transferred" }; // the weights of another surface, by closest vertices
	inline constexpr const char* Rigid{ "rigid" };             // bound whole to the topmost skin joint
}

// skinCluster.skinningMethod, in Maya's enum order. Weight files store the names.
namespace SkinMethods
{
	inline constexpr const char* Linear{ "Linear" };
	inline constexpr const char* DualQuaternion{ "DualQuaternion" };
	inline constexpr const char* WeightBlended{ "WeightBlended" };

	inline constexpr std::array<const char*, 3> All{ Linear, DualQuaternion, WeightBlended };

	// The enum index of a method name, or -1 for an unknown one.
	constexpr int indexOf(std::string_view method)
	{
		for (std::size_t i = 0; i < All.size(); ++i)
		{
			if (method == All[i])
			{
				return static_cast<int>(i);
			}
		}
		return -1;
	}
}

// Keys in a skeleton file, see SkeletonFile.h. Public API: skeleton files and the hashes stamped from them
// depend on them. A joint's markup flags reuse JointMarkupKey::Export and JointMarkupKey::Skin.
namespace SkeletonFileKey
{
	inline constexpr const char* FormatVersion{ "formatVersion" };
	inline constexpr const char* SkeletonHash{ "skeletonHash" };
	inline constexpr const char* Joints{ "joints" };
	inline constexpr const char* Markup{ "markup" };
	inline constexpr const char* Name{ "name" };
	inline constexpr const char* Parent{ "parent" };
	inline constexpr const char* RotateOrder{ "rotateOrder" };
	inline constexpr const char* RestLocal{ "restLocal" };
}

// Keys in a markers file, see MarkerFile.h. Public API: marker files and the hashes stamped from them depend on
// them. A marker's flag reuses JointMarkupKey::Export, its markup and name SkeletonFileKey::Markup and Name.
namespace MarkerFileKey
{
	inline constexpr const char* FormatVersion{ "formatVersion" };
	inline constexpr const char* MarkersHash{ "markersHash" };
	inline constexpr const char* Markers{ "markers" };
	inline constexpr const char* Joint{ "joint" };
	inline constexpr const char* OffsetLocal{ "offsetLocal" };
	inline constexpr const char* World{ "world" };   // in getRigMarkers' result and the rig root's markers, see ResolvedMarker
}

// Keys in a guides file, see GuideFile.h. Public API: guide files and presets depend on them.
namespace GuideFileKey
{
	inline constexpr const char* FormatVersion{ "formatVersion" };
	inline constexpr const char* SkeletonHash{ "skeletonHash" };
	inline constexpr const char* Scale{ "scale" };
	inline constexpr const char* Guides{ "guides" };
	inline constexpr const char* Name{ "name" };
	inline constexpr const char* Kind{ "kind" };
	inline constexpr const char* Side{ "side" };
	inline constexpr const char* Parent{ "parent" };
	inline constexpr const char* Mirror{ "mirror" };
	inline constexpr const char* Export{ "export" };
	inline constexpr const char* Skin{ "skin" };
	inline constexpr const char* Placement{ "placement" };
	inline constexpr const char* JointCount{ "jointCount" };
	inline constexpr const char* Planar{ "planar" };
	inline constexpr const char* StartIndex{ "startIndex" };
	inline constexpr const char* ShapeCount{ "shapeCount" };
	inline constexpr const char* Stretch{ "stretch" };
	inline constexpr const char* Spacing{ "spacing" };
	inline constexpr const char* Fit{ "fit" };
	inline constexpr const char* SegmentLengths{ "segmentLengths" };
	inline constexpr const char* EndOrient{ "endOrient" };
	inline constexpr const char* FootJoints{ "footJoints" };
	inline constexpr const char* JointNames{ "jointNames" };
	inline constexpr const char* JointFlags{ "jointFlags" };
	inline constexpr const char* Joint{ "joint" };   // in a jointFlags entry: the joint's index
	inline constexpr const char* Pins{ "pins" };
}

// Attribute names of the rigGuide node, see RigGuideNode.h. Public API: saved scenes and the guide commands read them.
// A setting a guide file also stores is the file's key, so the two are one name.
namespace GuideNodeAttr
{
	// Settings
	inline constexpr const char* GuideName{ "guideName" };
	inline constexpr const char* Kind{ "guideKind" };
	inline constexpr const char* Side{ "guideSide" };
	inline constexpr const char* Mirror{ GuideFileKey::Mirror };
	inline constexpr const char* Export{ GuideFileKey::Export };
	inline constexpr const char* Skin{ GuideFileKey::Skin };
	inline constexpr const char* Placement{ GuideFileKey::Placement };
	inline constexpr const char* JointCount{ GuideFileKey::JointCount };
	inline constexpr const char* Planar{ GuideFileKey::Planar };
	inline constexpr const char* StartIndex{ GuideFileKey::StartIndex };  // a chain: the number its first joint's name takes
	inline constexpr const char* ShapeCount{ GuideFileKey::ShapeCount };      // a curve chain: how many pins shape the curve
	inline constexpr const char* Stretch{ GuideFileKey::Stretch };
	inline constexpr const char* Spacing{ GuideFileKey::Spacing };
	inline constexpr const char* Fit{ GuideFileKey::Fit };   // a curve chain: through its shape pins, or the pins are cvs
	inline constexpr const char* SegmentLengths{ GuideFileKey::SegmentLengths };  // a JSON array, jointCount - 1 lengths
	inline constexpr const char* EndOrient{ GuideFileKey::EndOrient };
	inline constexpr const char* FootJoints{ GuideFileKey::FootJoints };
	inline constexpr const char* JointNames{ GuideFileKey::JointNames };      // a JSON array of names
	inline constexpr const char* JointFlags{ GuideFileKey::JointFlags };      // a JSON array of per-joint export and skin exceptions
	inline constexpr const char* ParentIsEnd{ "parentIsEnd" };    // the guide hangs from its parent's last joint, whatever the count
	inline constexpr const char* ParentIsSocket{ "parentIsSocket" };  // the first pin hangs under another guide's joint socket, not the set root
	inline constexpr const char* JointHasChild{ "jointHasChild" };  // per joint: another guide hangs under it
	inline constexpr const char* ShowPlane{ "showPlane" };        // draw the limb or planar chain's plane
	// Inputs
	inline constexpr const char* PinMatrix{ "pinMatrix" };        // each pin's world matrix, in guidePinNames order
	inline constexpr const char* ParentMatrix{ "parentMatrix" };  // the world matrix of what the first pin hangs under
	inline constexpr const char* PlaneInput{ "planeInput" };      // a limb's start, end and pole world matrices: not pinMatrix, so the pins in the plane's frame can hang from planeMatrix with no loop
	inline constexpr const char* MirrorInput{ "mirrorInput" };    // a following Right guide: the pin world matrices of the Left guide it mirrors. Connected, the guide has no pins of its own
	// Outputs
	inline constexpr const char* PlaneMatrix{ "planeMatrix" };    // a limb's plane frame (scaled by the guide's scale) relative to the first pin: the parent frame of its mid, ball and toeTip pins
	inline constexpr const char* JointMatrix{ "jointMatrix" };    // each joint's world matrix, orthonormal. A marker's frame at element 0
	inline constexpr const char* LocalMatrix{ "localMatrix" };    // each joint's rest relative to its parent joint. A marker's offset
	inline constexpr const char* SocketMatrix{ "socketMatrix" };  // each joint's place scaled by the guide's scale, relative to the first pin
	inline constexpr const char* GuideScale{ "guideScale" };
	inline constexpr const char* Warnings{ "warnings" };          // the solve's warnings, one per line
	// What the guide draws, for a rigDraw node (DrawNodeAttr): the output of core/GuideDraw, one plug per primitive list
	inline constexpr const char* FrameParent{ "frameParent" };
	inline constexpr const char* FrameAxesOnly{ "frameAxesOnly" };
	inline constexpr const char* LineEnds{ "lineEnds" };
	inline constexpr const char* LineColors{ "lineColors" };
	inline constexpr const char* PlanePoints{ "planePoints" };
	inline constexpr const char* PlaneSizes{ "planeSizes" };
	inline constexpr const char* RingPoints{ "ringPoints" };
	inline constexpr const char* RingColors{ "ringColors" };
}

// The rigDraw node: a locator that draws what its plugs hold, in world space. It knows nothing of guides: a guide's solver
// feeds it, and a rig can feed it for debug drawing. The plugs of the primitives are named as GuideNodeAttr names them, so a
// connection is name to name.
namespace DrawNodeAttr
{
	inline constexpr const char* FrameMatrix{ "frameMatrix" };
	// Optional per frame, by the frame's index: a weight from 0 to 1 that dims a frame (a frame with none is full), and a label drawn at it.
	inline constexpr const char* FrameWeight{ "frameWeight" };
	inline constexpr const char* FrameLabel{ "frameLabel" };
	// The values of the frameAxesOnly plug (GuideNodeAttr::FrameAxesOnly): a joint (axes, sphere, bone), axes only, or a bar (one line
	// along the frame's Y, as long as the node's size)
	inline constexpr int FrameStyleJoint{ 0 };
	inline constexpr int FrameStyleAxes{ 1 };
	inline constexpr int FrameStyleBar{ 2 };
	inline constexpr const char* ShowAxes{ "showAxes" };
	inline constexpr const char* ShowFills{ "showFills" };
	inline constexpr const char* Opacity{ "opacity" };
	inline constexpr const char* Size{ "size" };   // an axis's length: spheres, bone width and rings are fractions of it
}

// A transform's rotateOrder, in Maya's enum order. Skeleton files store the names.
namespace RotateOrders
{
	inline constexpr std::array<const char*, 6> All{ "xyz", "yzx", "zxy", "xzy", "yxz", "zyx" };
}

// Compute stays on the statics. Only construction and tool code uses the name lookups.
// This is used in situations where we are sharing construction code. Within the modules themselves 
// we should continue to reference their static attributes.
namespace RigAttr
{
	// RigRoot layer
	// The asset the rig belongs to. On the rig root, which absorbed the old asset root node.
	inline constexpr const char* AssetId{ "assetId" };
	inline constexpr const char* RigName{ "rigName" };
	// The skeleton's hash: skeletonHash of the build's input joints at rest, as Hash64::format text.
	inline constexpr const char* SkeletonHash{ "skeletonHash" };
	inline constexpr const char* RigVersion{ "rigVersion" };
	// Import stamps: the plugin that built the rig, and the asset publish it came from (0 until published).
	// Tools compare them with the current plugin and the asset registry's latest publish.
	inline constexpr const char* PluginVersion{ "pluginVersion" };
	inline constexpr const char* PublishVersion{ "publishVersion" };

	// RigModuleNode layer
	inline constexpr const char* ModuleData{ "moduleData" };
	inline constexpr const char* RigRoot{ "rigRoot" };
	inline constexpr const char* Side{ "side" };

	// RigModuleWithControlsNode layer
	inline constexpr const char* ControlInputData{ "controlData" };
	inline constexpr const char* ControlLocalMatrix{ "controlLocalMatrix" };
	inline constexpr const char* ControlRestWorld{ "controlRestWorld" };
	inline constexpr const char* ChildPlugs{ "childPlugs" };
	inline constexpr const char* ChildPlugName{ "childPlugName" };
	inline constexpr const char* ChildPlugParentMatrix{ "childPlugParentMatrix" };
	inline constexpr const char* ChildPlugParentRestMatrix{ "childPlugParentRest" };
	inline constexpr const char* ControlOPM{ "controlOPM" };
	inline constexpr const char* ControlMessage{ "controlMessage" };
	inline constexpr const char* OutputSocketMatrix{ "outputSocketMatrix" };
	inline constexpr const char* SocketNames{ "socketNames" };
	// The driver catalog: one entry per control (and per bind joint with no control of its own), by the same index in all three.
	// A constraint follows an entry's world and rest (design/driver-catalog.md).
	inline constexpr const char* DriverName{ "driverName" };
	inline constexpr const char* DriverWorld{ "driverWorld" };
	inline constexpr const char* DriverRest{ "driverRest" };

	// RigModuleWithJointsNode layer
	inline constexpr const char* JointOPM{ "jointOPM" };
	inline constexpr const char* JointRestWorld{ "jointRestWorld" };
	// FkHierarchy: int array, one per control slot: the slot of the control's parent, or -1 for the root. A parent's slot is always lower.
	inline constexpr const char* ControlParentIndex{ "controlParentIndex" };
	// A module whose controls can take a driver of their own (FkChain, FkHierarchy, TwoBoneIk): one element per driver, a compound array. The
	// drivers of one control share its slot, and take the type of the slot's first driver. Names are in SlotDriverAttr.
	inline constexpr const char* SlotDrivers{ "slotDrivers" };

	// Skin weights: a GUID string on a mesh transform, stamped once by setRigMeshId
	inline constexpr const char* MeshId{ "meshId" };

	// Joint markup: one JSON string per joint, see JointMarkup.h
	inline constexpr const char* JointMarkup{ "rigMarkup" };
	// Marker markup: one JSON string per marker locator, see MarkerFile.h. Only editing scenes have them.
	inline constexpr const char* MarkerMarkup{ "rigMarkerMarkup" };
	// The hash of the markers file a rig was built with, as Hash64::format text, "" when the build was given none.
	inline constexpr const char* MarkersHash{ "markersHash" };
	// Every marker the rig was built with and its world at rest, as JSON text. getRigMarkers returns it.
	inline constexpr const char* Markers{ "markers" };

	// RigRootNode
	inline constexpr const char* RigModules{ "rigModules" };
	inline constexpr const char* RigTemplateName{ "rigTemplateName" };
	// Display layers the build creates, one message attribute each, so a tool finds the joint, mesh or
	// control layer without reading names.
	inline constexpr const char* JointDisplayLayer{ "jointDisplayLayer" };
	inline constexpr const char* MeshDisplayLayer{ "meshDisplayLayer" };
	inline constexpr const char* ControlDisplayLayer{ "controlDisplayLayer" };
	// The groups the build creates: rig_all, the parent of the rig's top joints and controls, and mesh_grp under it,
	// which the model import fills. One message attribute each.
	inline constexpr const char* AllGroup{ "allGroup" };
	inline constexpr const char* MeshGroup{ "meshGroup" };
	// Selection sets the build creates: every set, nested module subsets included, on one message array.
	// Each set says what it is in its own SetMarkup attribute.
	inline constexpr const char* SelectionSets{ "selectionSets" };
	inline constexpr const char* SetMarkup{ "setMarkup" };

	// The look a rig wears. The rig root's `look` message connects to the lookRoot node's `rigRoot`. The lookRoot
	// holds the look's asset id (AssetId), its name, its publishVersion (PublishVersion) and one `lookMembers` message per
	// node the look brought in, so a swap deletes exactly those.
	inline constexpr const char* Look{ "look" };

	// The rig an attachment follows: this rig root's `parentRig` message connects from the parent's `attachments` array.
	inline constexpr const char* ParentRig{ "parentRig" };
	inline constexpr const char* Attachments{ "attachments" };
	inline constexpr const char* LookName{ "lookName" };
	inline constexpr const char* LookMembers{ "lookMembers" };

	// Constraints
	inline constexpr const char* Constraints{ "constraints" };      // RigRoot message array
	inline constexpr const char* ControlSpace{ "space" };           // dynamic enum on a constrained control
	inline constexpr const char* Collisions{ "collisions" };        // RigRoot message array, one per rigPushOut node
	// TemplateKey::PoseSolvers and TemplateKey::Remaps take these strings, so the template key and the attribute cannot drift.
	inline constexpr const char* PoseSolvers{ "poseSolvers" };      // RigRoot message array, one per rigPoseSolver node
	inline constexpr const char* Fixups{ "fixups" };                // RigRoot message array, one per rigFixup node
	inline constexpr const char* Remaps{ "remaps" };                // RigRoot message array, one per rigRemap node
	// A temporary capsule display node: a rigControlNode with these attributes. The string holds the JSON of
	// its PushOut: the collision's name and the joint it follows. The doubles are the capsule's size.
	inline constexpr const char* PushOutDisplay{ "rigPushOutDisplay" };
	// The pose solver display (showRigPoseSolvers): a ghost control per fixup target, and a rigDraw per solver. The string is the
	// target id of a ghost, the solver's name for a draw.
	inline constexpr const char* PoseGhost{ "rigPoseGhost" };
	inline constexpr const char* PoseDraw{ "rigPoseDraw" };
	inline constexpr const char* DisplayRadius{ "radius" };
	inline constexpr const char* DisplayHalfLength{ "halfLength" };

	// TwoBoneIk channels. Each is the attribute on its control and the input of the same name on the module.
	// Public API: saved poses and animation key on them.
	inline constexpr const char* IkFkBlend{ "ikFkBlend" };   // settings control: 0 is FK, 1 is IK
	// The outputs that drive visibility, a function of the blend alone (TwoBoneIk and ReverseFoot).
	inline constexpr const char* FkVisible{ "fkVisible" };
	inline constexpr const char* IkVisible{ "ikVisible" };
	inline constexpr const char* Stretch{ "stretch" };       // settings control
	inline constexpr const char* Soft{ "soft" };             // settings control
	inline constexpr const char* Pin{ "pin" };               // pole control
	inline constexpr const char* Roll{ "roll" };             // IK handle control
	inline constexpr const char* PoleSpace{ "poleSpace" };   // module input, fed by the pole control's ControlSpace enum

	// TwoBoneIk match outputs, pulled by setRigIkFkBlend: the control locals that reproduce the current
	// pose on the FK side (slots 0 to 2) and the IK side (slots 3 and 4), and a JSON list of what the match can't do.
	inline constexpr const char* FkMatchLocal{ "fkMatchLocal" };
	inline constexpr const char* IkMatchLocal{ "ikMatchLocal" };
	inline constexpr const char* MatchWarnings{ "matchWarnings" };
	// The ReverseFoot's match outputs reuse FkMatchLocal (its toe FK control's slot) and MatchWarnings (what its IK side can't
	// hold), and add the toeTap that puts the IK toe on the toe as it is.
	inline constexpr const char* IkMatchToeTap{ "ikMatchToeTap" };

	// Ribbon channels, all on the first control. Each is the attribute on that control and the input of the same
	// name on the module. Public API: saved poses and animation key on them.
	inline constexpr const char* StartTwist{ "startTwist" };                   // the additive twist at the ribbon's start and end, ramped along it
	inline constexpr const char* EndTwist{ "endTwist" };
	inline constexpr const char* SineAmplitude{ "sineAmplitude" };
	inline constexpr const char* SineFrequency{ "sineFrequency" };
	inline constexpr const char* SinePhase{ "sinePhase" };
	inline constexpr const char* SineOrient{ "sineOrient" };
	inline constexpr const char* SineStartFalloff{ "sineStartFalloff" };
	inline constexpr const char* SineEndFalloff{ "sineEndFalloff" };
	inline constexpr const char* StartAimBlend{ "startAimBlend" };
	inline constexpr const char* EndAimBlend{ "endAimBlend" };
	inline constexpr const char* BendRoundness{ "bendRoundness" };
	inline constexpr const char* VolumePreserve{ "volumePreserve" };
	inline constexpr const char* ScaleStart{ "scaleStart" };
	inline constexpr const char* ScaleMid{ "scaleMid" };
	inline constexpr const char* ScaleEnd{ "scaleEnd" };
	// Not "stretch": an anchored ribbon's channels go on the TwoBoneIk's settings control, which has a stretch of its own.
	inline constexpr const char* RibbonStretch{ "ribbonStretch" };   // 0 to 1: 1 spreads the joints with the length, 0 keeps their rest spacing

	// Ribbon rest data, stored at build and never changed. The module reads these and the controls' rests: nothing else
	// describes the rest pose.
	inline constexpr const char* IkControlCount{ "ikControlCount" };   // how many of the leading slots are ik controls: the rest are tweakers
	inline constexpr const char* FkControlCount{ "fkControlCount" };   // how many of the trailing slots are fk controls (0 with no fk chain)
	inline constexpr const char* KnotU{ "knotU" };
	inline constexpr const char* BindU{ "bindU" };
	inline constexpr const char* RestLength{ "restLength" };
	inline constexpr const char* RestUp{ "restUp" };
	inline constexpr const char* RestTangent{ "restTangent" };
	inline constexpr const char* ChainSign{ "chainSign" };   // +1 when the controls' X axes run down the chain, -1 when they point back
	inline constexpr const char* IkRestOffset{ "ikRestOffset" };
	inline constexpr const char* BindRestOffset{ "bindRestOffset" };
	inline constexpr const char* BindRestArc{ "bindRestArc" };   // each bind joint's arc length along the rest curve, what ribbonStretch 0 keeps
	// The fk chain's rest roll about the curve, one per fk control, stored so no evaluation rebuilds the rest curve to measure it.
	inline constexpr const char* FkRollRest{ "fkRollRest" };
	inline constexpr const char* FkRollRestIn{ "fkRollRestIn" };
	// How much of the fk roll each ik control takes, one per ik control (the template's twistRamp evaluated at its parameter). 1 is all of it.
	inline constexpr const char* FkRollShare{ "fkRollShare" };
	// The anchored Ribbon's channel, hosted on its settings plug's control: how round the corner at the mid anchor is. 0 is a sharp corner,
	// 1 the smooth curve.
	inline constexpr const char* BendSoftness{ "bendSoftness" };
	// The anchored Ribbon (design/limb-split.md): its three anchors' rests (start, mid, end), stored at build from its anchorJoints,
	// and what the curve takes from the start and end anchors (AnchorRotation).
	inline constexpr const char* AnchorRest{ "anchorRest" };
	inline constexpr const char* StartAnchorRotation{ "startAnchorRotation" };
	inline constexpr const char* EndAnchorRotation{ "endAnchorRotation" };
	// TwoBoneIk: whether the optional ikTarget child plug has a parent, set at build when the template wires it.
	inline constexpr const char* IkTargetConnected{ "ikTargetConnected" };
	// The ikTarget input (a matrix and its rest) and the output array that holds the ik, pole and settings sockets apart from
	// OutputSocketMatrix, so that nothing the target moves is on the same attribute as what the foot hangs from (design/limb-split.md section 4).
	inline constexpr const char* IkTargetMatrix{ "ikTargetMatrix" };
	inline constexpr const char* IkTargetRestMatrix{ "ikTargetRestMatrix" };
	inline constexpr const char* HandleSocketMatrix{ "handleSocketMatrix" };

	// An fkStyle Ribbon's optional endFollow input (design/ribbon-end-follow.md): whether it is wired, the world matrix it follows and its rest,
	// and the output array that holds the sockets the follow cannot move (the ends and the fk chain) apart from OutputSocketMatrix, so a head
	// that hangs from the neck's end and feeds the follow makes no loop.
	inline constexpr const char* EndFollowConnected{ "endFollowConnected" };
	inline constexpr const char* EndFollowMatrix{ "endFollowMatrix" };
	inline constexpr const char* EndFollowRestMatrix{ "endFollowRestMatrix" };
	inline constexpr const char* BlindSocketMatrix{ "blindSocketMatrix" };
	// An fkStyle Ribbon's optional ikStart input (design/ribbon-ik-start.md): whether it is wired, the world matrix the first ik control follows
	// instead of the start's, and its rest.
	inline constexpr const char* IkStartConnected{ "ikStartConnected" };
	inline constexpr const char* IkStartMatrix{ "ikStartMatrix" };
	inline constexpr const char* IkStartRestMatrix{ "ikStartRestMatrix" };

	// ReverseFoot. The ankle socket is on its own output array, apart from OutputSocketMatrix, and the ankle child plug on inputs of
	// its own, apart from ChildPlugs, so the foot's two stages are on separate attributes and Maya sees no loop (design/reverse-foot.md
	// section 6, the same reason as TwoBoneIk's ikTarget above).
	inline constexpr const char* AnkleSocketMatrix{ "ankleSocketMatrix" };
	inline constexpr const char* AnklePlugMatrix{ "anklePlugMatrix" };
	inline constexpr const char* AnklePlugRestMatrix{ "anklePlugRestMatrix" };
	inline constexpr const char* AnklePlugConnected{ "anklePlugConnected" };
	// The module id the foot's blend follows (moduleArgs ikFkDriver), stored for the connection phase 4 makes.
	inline constexpr const char* IkFkDriver{ "ikFkDriver" };
	// The foot's pivots at rest, by chain index: a FootSolve::Role as an int, and the marker's world position.
	inline constexpr const char* PivotRoles{ "pivotRoles" };
	inline constexpr const char* PivotPositions{ "pivotPositions" };
	// The ankle joint's rest world, which the ankle socket carries.
	inline constexpr const char* AnkleRestWorld{ "ankleRestWorld" };

	// ReverseFoot channels on the foot control: the animator's names, public API (saved poses and animation key on them).
	inline constexpr const char* FootRoll{ "footRoll" };
	inline constexpr const char* BreakAngle{ "breakAngle" };
	inline constexpr const char* HeelRaise{ "heelRaise" };
	inline constexpr const char* HeelSwivel{ "heelSwivel" };
	inline constexpr const char* BallRaise{ "ballRaise" };
	inline constexpr const char* BallSwivel{ "ballSwivel" };
	inline constexpr const char* BallRoll{ "ballRoll" };
	inline constexpr const char* FootBank{ "bank" };
	inline constexpr const char* ToeRaise{ "toeRaise" };
	inline constexpr const char* ToeSwivel{ "toeSwivel" };
	inline constexpr const char* ToeTap{ "toeTap" };

	// TwoBoneIk rest data, stored at build. Its ik controls' offsets are IkRestOffset above.
	inline constexpr const char* RestBendNormal{ "restBendNormal" };
	inline constexpr const char* RestPlaneAngle{ "restPlaneAngle" };
	inline constexpr const char* LimbLengths{ "limbLengths" };
	// Where the foot measures its limb's reach from: the limb's start joint at rest, carried by the motion of the socket the limb's start plug
	// hangs from (the hips). The foot reads the hips' socket itself and not the start control, so it never depends on the limb's control outputs.
	inline constexpr const char* LimbHipRest{ "limbHipRest" };
	inline constexpr const char* LimbHipParent{ "limbHipParent" };
	inline constexpr const char* LimbHipParentRest{ "limbHipParentRest" };

	// Aim rest data, stored at build.
	inline constexpr const char* AimRestOffset{ "aimRestOffset" };
}

// Maya's own joint attributes, which the API has no static MObject for. Where the API has one (MPxTransform::translate,
// MPxTransform::offsetParentMatrix, MPxNode::message), use it instead: it needs no name lookup. The attributes of a node
// type that one scene file owns stay file-local constants there (DisplayLayerScene, SelectionSetScene, SkinWeightScene).
namespace MayaAttr
{
	inline constexpr const char* JointOrientX{ "jointOrientX" };
	inline constexpr const char* JointOrientY{ "jointOrientY" };
	inline constexpr const char* JointOrientZ{ "jointOrientZ" };
	inline constexpr const char* SegmentScaleCompensate{ "segmentScaleCompensate" };
	inline constexpr const char* LockInfluenceWeights{ "lockInfluenceWeights" };

	// The plugs of the matrixNodes utility nodes (multMatrix, composeMatrix) that the displays wire.
	inline constexpr const char* MatrixIn{ "matrixIn" };
	inline constexpr const char* MatrixSum{ "matrixSum" };
	inline constexpr const char* InputScaleX{ "inputScaleX" };
	inline constexpr const char* InputScaleY{ "inputScaleY" };
	inline constexpr const char* InputScaleZ{ "inputScaleZ" };
	inline constexpr const char* OutputMatrix{ "outputMatrix" };
}

// Maya's own node types that the build creates by name. This plugin's node types are registered in ModuleRegistry.
namespace MayaNodeType
{
	inline constexpr const char* Transform{ "transform" };
	inline constexpr const char* Joint{ "joint" };
	inline constexpr const char* DisplayLayer{ "displayLayer" };
	inline constexpr const char* ObjectSet{ "objectSet" };
	inline constexpr const char* MultMatrix{ "multMatrix" };
	inline constexpr const char* ComposeMatrix{ "composeMatrix" };
}

// Labels of the pole control's module-owned space enum. Append-only: the index is the value.
namespace PoleSpaceLabels
{
	inline constexpr const char* Parent{ "Parent" };
	inline constexpr const char* Ik{ "Ik" };
	inline constexpr short ParentIndex{ 0 };
	inline constexpr short IkIndex{ 1 };
}

// Keys of the Ribbon's moduleArgs that decide its form, and the values of its anchor rotation keys. The schema, the plan step and the
// docs read them here so a rename cannot leave one behind.
namespace RibbonArg
{
	inline constexpr const char* AnchorJoints{ "anchorJoints" };
	inline constexpr const char* FkStyle{ "fkStyle" };
	inline constexpr const char* FkControlCount{ "fkControlCount" };
	inline constexpr const char* ControlCount{ "controlCount" };
	inline constexpr const char* Full{ "full" };
	inline constexpr const char* Swing{ "swing" };
	inline constexpr const char* Twist{ "twist" };
}

// Values of the TwoBoneIk moduleArgs key "poleParentDefault": the space the pole is built in, which is also its rest.
// A template key, so a leg's pole can follow the foot while an arm's stays with its parent. Left out, it is Parent.
namespace PoleParentDefault
{
	inline constexpr const char* Parent{ "parent" };
	inline constexpr const char* Ik{ "ik" };
}

// Keys of getRigInfo's JSON result. Public API: mayadev reads them through the rigmodules Python package.
// The attribute values reuse their RigAttr names (rigName, assetId, skeletonHash, ...). The rig root's node name
// reuses RigAttr::RigRoot. Only the namespace has no attribute of its own.
namespace RigInfoKey
{
	inline constexpr const char* Namespace{ "namespace" };
	// The look the rig wears: null, or an object with the keys below. The look's own asset id may differ from the rig's.
	inline constexpr const char* Look{ "look" };
	inline constexpr const char* LookAssetId{ "assetId" };
	inline constexpr const char* LookName{ "name" };
	inline constexpr const char* LookPublishVersion{ "publishVersion" };
	// The rig root the rig is attached to: null, or its node name.
	inline constexpr const char* ParentRigRoot{ "parentRigRoot" };
}

// How a control channel's value goes to the other side in a mirror. Public API: the categories are stored
// on every custom channel attribute in built and published rigs, and the names are in getRigControlChannels' result.
namespace ChannelMirror
{
	inline constexpr const char* Copy{ "copy" };
	inline constexpr const char* Negate{ "negate" };
	// Attribute categories (MFnAttribute::addToCategory). Every custom channel has exactly one of them.
	inline constexpr const char* CopyCategory{ "mirrorCopy" };
	inline constexpr const char* NegateCategory{ "mirrorNegate" };
}

// Keys of one channel in getRigControlChannels' JSON result. Public API, read through the rigmodules Python package.
namespace ControlChannelKey
{
	inline constexpr const char* Name{ "name" };
	inline constexpr const char* Type{ "type" };
	inline constexpr const char* Rest{ "rest" };
	inline constexpr const char* Min{ "min" };
	inline constexpr const char* Max{ "max" };
	inline constexpr const char* Mirror{ "mirror" };
}

// Keys of getRigControlSpace's JSON result. Public API, read through the rigmodules Python package.
namespace ControlSpaceKey
{
	inline constexpr const char* Constraint{ "constraint" };
	inline constexpr const char* Module{ "module" };
	inline constexpr const char* Labels{ "labels" };
	inline constexpr const char* Current{ "current" };   // a module-owned space's enum value, -1 for a constraint
	inline constexpr const char* Weights{ "weights" };   // a constraint's driver weights, in the order of labels. Empty for a module-owned space
}

// Keys of getRigConstraints' JSON result: {"constraints": [{constraint, control, type, drivers: [{label, source, weight}]}]}.
// Public API, read through the rigmodules Python package.
namespace ConstraintReportKey
{
	inline constexpr const char* Constraints{ "constraints" };
	inline constexpr const char* Constraint{ "constraint" };   // the rigConstraint node
	inline constexpr const char* Control{ "control" };         // the control it is on
	inline constexpr const char* Type{ "type" };
	inline constexpr const char* Drivers{ "drivers" };         // in order
	inline constexpr const char* Label{ "label" };
	inline constexpr const char* Source{ "source" };           // the driver's id, "module.name"
	inline constexpr const char* Weight{ "weight" };
	inline constexpr const char* Candidates{ "candidates" };   // getRigConstraintCandidates' result: [{id}]
	inline constexpr const char* Id{ "id" };                   // what createRigConstraint and addRigConstraintDriver take as a driver
}

// Keys of one control in getRigControlInfo's JSON result. Public API, read through the rigmodules Python package.
namespace ControlInfoKey
{
	inline constexpr const char* ModuleType{ "moduleType" };
	inline constexpr const char* Module{ "module" };
	inline constexpr const char* Side{ "side" };
	inline constexpr const char* Usage{ "usage" };
	inline constexpr const char* Mirror{ "mirror" };
}

namespace PlugAndSocketNames
{
	inline constexpr const char* Start{ "start" };
	inline constexpr const char* End{ "end" };
	// The anchored Ribbon's middle anchor plug (D80), between its start and end.
	inline constexpr const char* Mid{ "mid" };
	inline constexpr const char* Index{ "index_" };
	inline constexpr const char* Ik{ "ik" };
	inline constexpr const char* Pole{ "pole" };
	inline constexpr const char* Settings{ "settings" };
	// TwoBoneIk's optional child plug: the world matrix the end joint should reach, left unparented for the IK handle's own.
	inline constexpr const char* IkTarget{ "ikTarget" };
	// An fkStyle Ribbon's optional child plug: a world matrix whose twist about the end joins the end's twist (the head's, on a neck).
	inline constexpr const char* EndFollow{ "endFollow" };
	// An fkStyle Ribbon's optional child plug: a world matrix the first ik control follows in place of the start's (a pelvis, on a spine).
	// Also TwoBoneIk's child plug and socket of the IK root control, which takes start's parent unless the template names its own.
	inline constexpr const char* IkStart{ "ikStart" };
	// ReverseFoot: the child plug that takes the ankle as it is (the TwoBoneIk's end socket), and the socket that carries the IK ankle
	// target into the TwoBoneIk's ikTarget. Both are named "ankle", and plugs and sockets are separate lists.
	inline constexpr const char* Ankle{ "ankle" };
	// ReverseFoot's solved bind joints as sockets. A pivot whose role is also one of these (the marker roles toe and toeTip) has
	// its socket named <role>Pivot, so the names stay unique.
	inline constexpr const char* Toe{ "toe" };
	inline constexpr const char* ToeTip{ "toeTip" };
	inline constexpr const char* PivotSuffix{ "Pivot" };
	// A Ribbon's bind joint sockets: bind_0, bind_1, ... in bind joint order, so a child can hang from a twist joint.
	inline constexpr const char* Bind{ "bind_" };
	// A Ribbon's fk control sockets: fk_0, fk_1, ... in chain order.
	inline constexpr const char* Fk{ "fk_" };
	// A ReverseFoot's toe FK control as a socket. The solved toe joint is `toe`.
	inline constexpr const char* ToeFk{ "toeFk" };
}

// A ReverseFoot's slots. The ik child plug is childPlugs[0]. The ankle socket is element 0 of the
// foot's own AnkleSocketMatrix array, which getSocketMatrixPlug finds there, the way a TwoBoneIk's handle sockets are found on HandleSocketMatrix.
namespace ReverseFootSlot
{
	inline constexpr unsigned int IkPlug{ 0 };
	// The ankle plug is not an element of childPlugs, so this only says which plug the pass 2 callback is connecting.
	inline constexpr unsigned int AnklePlug{ 1 };
	inline constexpr unsigned int AnkleSocket{ 0 };
	inline constexpr unsigned int PivotCap{ 5 };   // one pivot per FootSolve::Role
	// The toe FK control is control slot 1. A child plug finds its control at the slot of its own index, so the ik plug's slot 0 holds none
	// (its socket's control holds the channels) and the ankle plug (index 1) finds the toe FK control. ControlCount is how many controls the
	// foot makes, and ToeFkListIndex is the toe FK control's place in the list getModuleControls returns, which has no empty slots.
	inline constexpr unsigned int ToeFk{ 1 };
	inline constexpr unsigned int ControlCount{ 1 };
	inline constexpr unsigned int ToeFkListIndex{ 0 };
	// Stage 2 (phase 4). The toe and toe tip bind joints are joint slots 0 and 1. The sockets other than ankle are on the base
	// outputSocketMatrix from index 1 (index 0 of that array is never used: getSocketMatrixPlug sends index 0 to the ankle array): the toe,
	// the toe tip, then one per pivot in chain order.
	inline constexpr unsigned int ToeJoint{ 0 };
	inline constexpr unsigned int ToeTipJoint{ 1 };
	inline constexpr unsigned int ToeSocket{ 1 };
	inline constexpr unsigned int ToeTipSocket{ 2 };
	inline constexpr unsigned int FirstPivotSocket{ 3 };
	// The toe FK control's socket, after the pivots' whole range so a foot with fewer pivots leaves a gap rather than moving it.
	inline constexpr unsigned int ToeFkSocket{ FirstPivotSocket + PivotCap };
	inline constexpr unsigned int SocketCount{ ToeFkSocket + 1 };
	// The driver catalog's one entry, the toe FK control. Its world is the toeFk socket's, not the socket of the same index (the ankle).
	inline constexpr unsigned int ToeFkEntry{ 0 };
}

// JSON keys in a rig template. Public API: every saved template depends on them.
// RigRootData maps its keys through NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE, which uses the field names,
// so those field names must match the keys listed here.
namespace TemplateKey
{
	inline constexpr const char* FormatVersion{ "formatVersion" };   // optional, 1 when missing
	inline constexpr const char* RigName{ "rigName" };
	inline constexpr const char* RigVersion{ "rigVersion" };
	inline constexpr const char* RigTemplateName{ "rigTemplateName" };
	inline constexpr const char* RigAuthor{ "rigAuthor" };
	inline constexpr const char* RigModules{ "rigModules" };
	inline constexpr const char* Constraints{ "constraints" };

	inline constexpr const char* ModuleType{ "moduleType" };
	inline constexpr const char* Name{ "name" };
	inline constexpr const char* ShapeType{ "shapeType" };
	inline constexpr const char* Side{ "side" };
	inline constexpr const char* ModuleVersion{ "moduleVersion" };
	inline constexpr const char* ParentStructure{ "parentStructure" };   // child plug -> the DAG parent socket, which must have a control
	inline constexpr const char* MatrixParentStructure{ "matrixParentStructure" };   // child plug -> the socket whose matrix it follows, default the DAG parent
	inline constexpr const char* ModuleArgs{ "moduleArgs" };
	inline constexpr const char* Mirror{ "mirror" };   // modules and constraints

	inline constexpr const char* ConstraintType{ "type" };
	inline constexpr const char* ConstraintTarget{ "target" };
	inline constexpr const char* ConstraintTargetControl{ "targetControl" };   // [side, usage] of a control with no child plug, in place of target
	inline constexpr const char* ConstraintDrivers{ "drivers" };
	inline constexpr const char* ConstraintWeight{ "constraintWeight" };   // a collision's weight, 0..1, default 1
	inline constexpr const char* Driver{ "driver" };   // "module.name": an entry of the module's driver catalog, or one of its parent sockets
	inline constexpr const char* DriverLabel{ "label" };
	inline constexpr const char* DriverWeight{ "weight" };   // 0..1, the driver's weight when the rig is built. Unset: 1 for the first driver, 0 for the rest

	// Collisions: the key of the list, then the keys of one entry. The name, type, target, mirror and weight reuse the
	// constraint keys above.
	inline constexpr const char* Collisions{ "collisions" };
	inline constexpr const char* CollisionCapsule{ "capsule" };
	inline constexpr const char* CollisionMargin{ "margin" };
	inline constexpr const char* CollisionMaxPush{ "maxPush" };
	// Inside the capsule object. The offset is the capsule's matrix relative to the joint it follows.
	inline constexpr const char* CapsuleFollow{ "follow" };           // [side, usage] of a joint
	inline constexpr const char* CapsuleRadius{ "radius" };
	inline constexpr const char* CapsuleHalfLength{ "halfLength" };   // of the straight part, along the capsule's X
	inline constexpr const char* CapsuleOffset{ "offset" };
	inline constexpr const char* OffsetTranslate{ "translate" };
	inline constexpr const char* OffsetRotate{ "rotate" };            // degrees, XYZ

	// Pose solvers: the key of the list, then the keys of one entry. The name, drivers, mirror and weight reuse the
	// constraint keys above. The list key is RigAttr::PoseSolvers, and PoseSolverAttr takes mode, kernel, metric and
	// translationScale from the keys here, since a template key is read into the node attribute of the same name.
	inline constexpr const char* PoseSolvers{ RigAttr::PoseSolvers };
	inline constexpr const char* SolverMode{ "mode" };
	inline constexpr const char* SolverTargets{ "targets" };          // "module.childPlug" ids, each given one rigFixup
	inline constexpr const char* SolverKernel{ "kernel" };
	inline constexpr const char* SolverRadius{ "radius" };            // a number above 0, or "auto"
	inline constexpr const char* SolverMetric{ "metric" };
	inline constexpr const char* SolverTranslationScale{ "translationScale" };
	inline constexpr const char* SolverPoseFile{ "poseFile" };
	inline constexpr const char* SolverDriverSource{ "source" };      // inside a solver's driver: "module.name" or "control.channel"
	inline constexpr const char* SolverDriverSpace{ "space" };        // inside a solver's driver: "module.name" whose frame the motion is in
	inline constexpr const char* SolverRadiusAuto{ "auto" };

	// Remaps: the key of the list, then the keys of one entry and of one channel. The remap's and the channel's name reuse Name.
	// The list key is RigAttr::Remaps.
	inline constexpr const char* Remaps{ RigAttr::Remaps };
	inline constexpr const char* RemapChannels{ "channels" };
	inline constexpr const char* RemapSource{ "source" };         // "node.attribute" the channel reads
	inline constexpr const char* RemapConnectTo{ "connectTo" };   // "node.attribute" the channel's output feeds
	inline constexpr const char* RemapInMin{ "inMin" };
	inline constexpr const char* RemapInMax{ "inMax" };
	inline constexpr const char* RemapOutMin{ "outMin" };
	inline constexpr const char* RemapOutMax{ "outMax" };
	inline constexpr const char* RemapClamp{ "clamp" };
	inline constexpr const char* RemapInterp{ "interp" };         // step, linear, smooth or spline
	inline constexpr const char* RemapCurve{ "curve" };           // [[position, value], ...]
}

// The values a pose solver's strict string keys take, in the order of the node's enum attributes (scenes store the index, so
// append new ones) and of RbfSolve::DriverMode, Kernel and Metric.
namespace PoseSolverModes
{
	inline constexpr const char* Matrix{ "matrix" };   // drivers are socket or control world matrices
	inline constexpr const char* Float{ "float" };     // drivers are control channels
	inline constexpr std::array<const char*, 2> All{ Matrix, Float };
	inline constexpr int FloatIndex{ 1 };              // the position of Float in All, which is what the mode attribute stores
	static_assert(All[FloatIndex] == Float, "FloatIndex must be the position of Float in All");
}

// The keys of getRigPoseSolver's JSON report, which tools read.
namespace PoseSolverReport
{
	inline constexpr const char* Name{ "name" };
	inline constexpr const char* Mode{ "mode" };
	inline constexpr const char* Drivers{ "drivers" };
	inline constexpr const char* DriverSpecs{ "driverSpecs" };   // [{source, space, weight}]: the drivers as a template writes them
	inline constexpr const char* Targets{ "targets" };
	inline constexpr const char* Status{ "status" };
	inline constexpr const char* Weights{ "weights" };
	inline constexpr const char* Poses{ "poses" };
}

// The keys of getRigPoseSolverCandidates' JSON result, which tools read.
namespace PoseCandidateReport
{
	inline constexpr const char* Targets{ "targets" };       // [{id, control, solver, loopsWith}]
	inline constexpr const char* Drivers{ "drivers" };       // matrix driver ids that depend on none of the given targets
	inline constexpr const char* Id{ "id" };
	inline constexpr const char* Control{ "control" };
	inline constexpr const char* Solver{ "solver" };         // the solver that already corrects the plug, "" for none
	inline constexpr const char* LoopsWith{ "loopsWith" };   // the given drivers that already depend on the plug
	inline constexpr const char* Reason{ "reason" };         // in words, why a fixup on the plug would loop with them: "" when it would not
	inline constexpr const char* BlockedDrivers{ "blockedDrivers" };   // [{id, target, reason}]: drivers left out of `drivers`, and why
	inline constexpr const char* Target{ "target" };         // inside a blocked driver: the given target whose plug it depends on
}

// The keys of editRigPoseSolver's JSON result, which tools read.
namespace PoseEditReport
{
	inline constexpr const char* Name{ "name" };
	inline constexpr const char* Warnings{ "warnings" };
	inline constexpr const char* Recapture{ "recapture" };               // base poses whose location no longer matches their drivers
	inline constexpr const char* DroppedDrivers{ "droppedDrivers" };     // driver ids no pose names any more
	inline constexpr const char* DroppedTargets{ "droppedTargets" };     // target ids whose fixups are gone from every pose
}

namespace PoseSolverKernels
{
	inline constexpr std::array<const char*, 3> All{ "gaussian", "inverseQuadratic", "linear" };
}

namespace PoseSolverMetrics
{
	inline constexpr std::array<const char*, 3> All{ "rotation", "translation", "full" };
}

// The index of a name in one of the lists above, or -1 for an unknown one.
template <std::size_t N>
constexpr int enumIndexOf(const std::array<const char*, N>& names, std::string_view value)
{
	for (std::size_t i = 0; i < N; ++i)
	{
		if (value == names[i])
		{
			return static_cast<int>(i);
		}
	}
	return -1;
}

// The mode, kernel, metric and translationScale names are TemplateKey's Solver* keys.
namespace PoseSolverAttr
{
	inline constexpr const char* Mode{ TemplateKey::SolverMode };
	inline constexpr const char* Kernel{ TemplateKey::SolverKernel };
	inline constexpr const char* Metric{ TemplateKey::SolverMetric };
	inline constexpr const char* Radius{ "radius" };                       // 0 is automatic
	inline constexpr const char* TranslationScale{ TemplateKey::SolverTranslationScale };
	inline constexpr const char* Drivers{ "drivers" };                     // compound array
	inline constexpr const char* DriverId{ "driverId" };                   //   "module.name" or "control.channel", the id a pose file uses
	inline constexpr const char* DriverMatrix{ "driverMatrix" };           //   live world matrix (matrix mode)
	inline constexpr const char* DriverRest{ "driverRest" };               //   its world matrix at rest
	inline constexpr const char* DriverSpaceMatrix{ "driverSpaceMatrix" }; //   the optional space's live world matrix, identity when unconnected
	inline constexpr const char* DriverSpaceRest{ "driverSpaceRest" };     //   and at rest
	inline constexpr const char* DriverSpaceId{ "driverSpaceId" };         //   the space's "module.name" ("" for none), so an edit can build the driver again
	inline constexpr const char* DriverValue{ "driverValue" };             //   the channel's value (float mode)
	inline constexpr const char* DriverWeight{ "driverWeight" };           //   scales the driver's share of a distance
	inline constexpr const char* TargetIds{ "targetIds" };                 // JSON array of "module.childPlug" ids, the order of fixups
	inline constexpr const char* PoseData{ "poseData" };                   // the pose file's text (PoseSet::toJsonText)
	inline constexpr const char* Weights{ "weights" };                     // one per pose, in the pose file's order
	inline constexpr const char* FixupMatrices{ "fixupMatrices" };         // one per target
	inline constexpr const char* RigRoot{ RigAttr::RigRoot };   // the one name every node that hangs from a rig root uses
}

namespace FixupAttr
{
	inline constexpr const char* Matrix{ "fixupMatrix" };                  // the solver's matrix for this target
	inline constexpr const char* ParentMatrix{ "parentMatrix" };           // what feeds the plug: a socket, or a constraint's delta
	inline constexpr const char* ParentRest{ "parentRest" };
	inline constexpr const char* ChildRest{ "childRest" };
	inline constexpr const char* OutParentMatrix{ "outParentMatrix" };
	inline constexpr const char* RigRoot{ RigAttr::RigRoot };
}

// The types a template's collisions list holds. Strict values, like ConstraintTypes.
namespace CollisionTypes
{
	inline constexpr const char* PushOut{ "PushOut" };   // keeps one control out of one capsule
}

// An attachment's template names sockets of the rig it follows with this prefix, in a parentStructure value or a
// constraint driver: "parent:head.end". Public API: every attachment template depends on it.
namespace ParentRigId
{
	inline constexpr const char* Prefix{ "parent:" };
}

// The driver gives only its own component; the rest comes from the child plug's parentStructure parent.
namespace ConstraintTypes
{
	inline constexpr const char* Parent{ "Parent" };   // translate, rotate and scale from the driver
	inline constexpr const char* Orient{ "Orient" };   // rotate from the driver
	inline constexpr const char* Point{ "Point" };     // translate from the driver
	inline constexpr const char* Swing{ "Swing" };     // translate and the rotation without its twist about X from the driver
	inline constexpr const char* Twist{ "Twist" };     // translate and the twist about X from the driver, the swing from the parent

	// The rigConstraint node's constraintType enum, in this order. Scenes store the index, so append new types.
	inline constexpr std::array<const char*, 5> All{ Parent, Orient, Point, Swing, Twist };

	// The enum index of a type name, or -1 for an unknown one.
	constexpr int indexOf(std::string_view type)
	{
		for (std::size_t i = 0; i < All.size(); ++i)
		{
			if (type == All[i])
			{
				return static_cast<int>(i);
			}
		}
		return -1;
	}
}

// The children of RigAttr::SlotDrivers.
namespace SlotDriverAttr
{
	inline constexpr const char* Slot{ "slotDriverSlot" };       // the control's slot on the module
	inline constexpr const char* Type{ "slotDriverType" };       // index into ConstraintTypes::All
	inline constexpr const char* Matrix{ "slotDriverMatrix" };   // the driver's live world matrix
	inline constexpr const char* Rest{ "slotDriverRest" };       // and its world matrix at rest
	inline constexpr const char* Label{ "slotDriverLabel" };
	inline constexpr const char* Weight{ "slotDriverWeight" };
	// -1 for a driver of another module, whose matrices are connected. 0 or more for a driver on the module's own catalog: the entry's index,
	// read from the worlds the module has just solved, with nothing connected.
	inline constexpr const char* Internal{ "slotDriverInternal" };
}

namespace ConstraintAttr
{
	inline constexpr const char* Drivers{ "drivers" };
	inline constexpr const char* DriverMatrix{ "driverMatrix" };
	inline constexpr const char* DriverRest{ "driverRest" };
	inline constexpr const char* DriverLabel{ "driverLabel" };
	inline constexpr const char* DriverWeight{ "driverWeight" };
	inline constexpr const char* ConstraintType{ "constraintType" };
	inline constexpr const char* ParentMatrix{ "parentMatrix" };
	inline constexpr const char* ParentRest{ "parentRest" };
	inline constexpr const char* ChildRest{ "childRest" };
	inline constexpr const char* OutParentMatrix{ "outParentMatrix" };
	inline constexpr const char* RigRoot{ RigAttr::RigRoot };
}

// The rigPushOut node's attributes (design/push-out.md).
namespace PushOutAttr
{
	inline constexpr const char* CapsuleMatrix{ "capsuleMatrix" };   // the followed joint's live world matrix
	inline constexpr const char* CapsuleOffset{ "capsuleOffset" };   // the capsule's matrix relative to that joint
	inline constexpr const char* Radius{ "radius" };
	inline constexpr const char* HalfLength{ "halfLength" };
	inline constexpr const char* Margin{ "margin" };
	inline constexpr const char* MaxPush{ "maxPush" };
	inline constexpr const char* Weight{ "weight" };
	inline constexpr const char* ParentMatrix{ "parentMatrix" };
	inline constexpr const char* ParentRest{ "parentRest" };
	inline constexpr const char* ChildRest{ "childRest" };
	inline constexpr const char* OutParentMatrix{ "outParentMatrix" };
	inline constexpr const char* RigRoot{ RigAttr::RigRoot };
}

// The rigRemap node's attributes: N channels, each a remap of one input through a curve ramp.
namespace RemapAttr
{
	inline constexpr const char* Channels{ "channels" };       // compound array, one per channel
	inline constexpr const char* ChannelName{ "channelName" }; // child: the name the template gave the channel
	inline constexpr const char* Input{ "input" };
	inline constexpr const char* InMin{ "inMin" };
	inline constexpr const char* InMax{ "inMax" };
	inline constexpr const char* OutMin{ "outMin" };
	inline constexpr const char* OutMax{ "outMax" };
	inline constexpr const char* Clamp{ "clamp" };
	inline constexpr const char* Curve{ "curve" };             // child: a curve ramp
	inline constexpr const char* Outputs{ "outputs" };         // double array, in channel order
	inline constexpr const char* RigRoot{ RigAttr::RigRoot };
}

// Keys inside the RigAttr::JointMarkup JSON. The side key reuses RigAttr::Side.
// These are public API: saved markup on every skeleton depends on them.
namespace JointMarkupKey
{
	inline constexpr const char* MarkupVersion{ "markupVersion" };
	inline constexpr const char* Usage{ "usage" };
	inline constexpr const char* Export{ "export" };
	inline constexpr const char* Skin{ "skin" };
}

// Keys inside the RigAttr::MarkerMarkup JSON, beside JointMarkupKey::Usage, JointMarkupKey::Export and RigAttr::Side.
// Public API: the markup on every marker locator in a saved editing scene depends on them.
namespace MarkerMarkupKey
{
	inline constexpr const char* JointSide{ "jointSide" };
	inline constexpr const char* JointUsage{ "jointUsage" };
}

// Keys and values of a selection set's setMarkup. Public API: tools find sets through them.
namespace SelectionSetKey
{
	inline constexpr const char* Kind{ "kind" };
	inline constexpr const char* Role{ "role" };
	inline constexpr const char* Module{ "module" };
}

// What a set is within its kind: the top set, a side set, the set that holds the module sets, or one module's set.
namespace SelectionSetRole
{
	inline constexpr const char* All{ "all" };
	inline constexpr const char* Side{ "side" };
	inline constexpr const char* Modules{ "modules" };
	inline constexpr const char* Module{ "module" };
}

namespace SelectionSetKind
{
	inline constexpr const char* Controls{ "controls" };
	inline constexpr const char* Joints{ "joints" };   // the skin joints
}

namespace SideNames
{
	inline constexpr const char* Center{ "Center" };
	inline constexpr const char* Left{ "Left" };
	inline constexpr const char* Right{ "Right" };
	inline constexpr std::array<const char*, 3> All{ Center, Left, Right };   // in the order of a guide's side enum
}

namespace RigNaming
{
	// The layout's base name: its controls' usages are "layout_<n>" and its controls are layout_<nn>_M_CTRL.
	inline constexpr const char* LayoutBase{ "layout" };
	// Reserved module name for the implicit layout module. Templates address it as "layout_00_M_MOD.end".
	inline constexpr const char* LayoutModule{ "layout_00_M_MOD" };
	// The lookRoot node of a rig, created in the rig namespace.
	inline constexpr const char* LookRoot{ "lookRoot" };
	// The display layers of a rig, created in the rig namespace.
	inline constexpr const char* JointLayer{ "jointsLayer" };
	inline constexpr const char* MeshLayer{ "meshesLayer" };
	inline constexpr const char* ControlLayer{ "controlsLayer" };
	// The rig's top group and the group of its imported meshes, in the rig namespace.
	inline constexpr const char* AllGroup{ "rig_all" };
	inline constexpr const char* MeshGroup{ "mesh_grp" };
}
