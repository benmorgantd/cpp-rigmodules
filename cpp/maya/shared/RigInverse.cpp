#include "maya/shared/RigInverse.h"
#include "core/Constants.h"
#include "core/ControlMarkup.h"
#include "core/JointMarkup.h"
#include "core/PoseFixups.h"
#include "core/PoseSolverConfig.h"
#include "maya/ModuleRegistry.h"
#include "maya/nodes/Constraints.h"
#include "maya/nodes/Fixup.h"
#include "maya/nodes/PoseSolver.h"
#include "maya/nodes/PushOut.h"
#include "maya/shared/JointMarkupScene.h"
#include "maya/shared/ModuleInverse.h"
#include "maya/shared/PoseSolverScene.h"
#include "maya/shared/RigModule.h"
#include "maya/shared/RigPoseScene.h"
#include "maya/shared/RigTraversal.h"
#include "maya/shared/TwoBoneIkSolve.h"
#include "maya/shared/Utilities.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <maya/MEulerRotation.h>
#include <maya/MFnAttribute.h>
#include <maya/MFnDependencyNode.h>
#include <maya/MFnMatrixData.h>
#include <maya/MGlobal.h>
#include <maya/MMatrix.h>
#include <maya/MObjectArray.h>
#include <maya/MPlug.h>
#include <maya/MPlugArray.h>
#include <maya/MTransformationMatrix.h>
#include <maya/MUuid.h>
#include <maya/MVector.h>

namespace
{
	// A rig joint and its source joint that sit further apart than this at rest (centimeters) make the source a
	// different skeleton, and `match` can't reproduce its pose (inverse-solve.md section 5).
	constexpr double kRestTolerance{ 1e-2 };

	// kDefaultTransformValues order: translate 0-2, rotate 3-5, scale 6-8.
	constexpr int kTransformChannelCount{ 9 };
	constexpr double kTransformRest[kTransformChannelCount] = { 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0, 1.0, 1.0 };

	// One socket of one module in the sweep, by index into the solver's modules. module -1 is "nothing".
	struct SocketRef
	{
		int module = -1;
		unsigned int socket = 0;
	};

	struct ConstraintDriverState
	{
		SocketRef socket;   // module -1 for a control driver, which the inverse does not follow (its motion reads as none)
		MMatrix mRest;
		double weight = 0.0;      // the driver's weight in the scene now, used when the sidecar has no value for its channel
		int hostControl = -1;     // the control whose channel carries the weight, -1 for a weight on the node
		int weightChannel = -1;   // index into that control's channels
	};

	// One driver given to a control with no child plug, read from its module's slotDrivers.
	struct SlotDriverState
	{
		unsigned int slot = 0;
		int type = 0;
		int internal = -1;   // the entry of the module's own catalog it follows, -1 for another module's (driver.socket)
		ConstraintDriverState driver;
	};

	struct ConstraintState
	{
		int type = 0;
		MMatrix mChildRest;
		MMatrix mParentRest;
		SocketRef parent;
		std::map<int, ConstraintDriverState> drivers;   // by the constraint's logical driver index
	};

	// A push out on a child plug. It is not inverted: a push saturates, so many poses give one result. The sweep runs it
	// forward on the plug's delta, with the capsule where the source's joint is, or the solved controls would absorb the push
	// and the rig would apply it a second time.
	struct PushOutState
	{
		bool present = false;
		PushOutSolve::Capsule capsule;
		PushOutSolve::Settings settings;
		MMatrix mOffset;
		MMatrix mChildRest;
		int clipJoint = -1;   // the clip joint the capsule follows, -1 when the source lacks it (the push out is then skipped)
	};

	// A pose solver's solve, read once and shared by the fixups it feeds. A driver's motion is read through its module's socket, as a
	// constraint driver's is.
	struct PoseSolverState
	{
		mutable RbfSolve::Solver solver;   // evaluate keeps scratch in it, so a const read of the state can still solve
		std::size_t poseCount = 0;
		std::vector<FixupBlend::Vector9> fixupVectors;   // [target * poseCount + pose]
		std::vector<SocketRef> driver;
		std::vector<MMatrix> driverRest;
		std::vector<SocketRef> space;
		std::vector<MMatrix> spaceRest;
	};

	// A fixup on a child plug, run forward after what feeds the plug: the solver's matrix for its target corrects the plug's delta. A
	// fixup that cannot be run (a float solver, a solver with no solve) is left out, which is the identity the node outputs then too.
	struct FixupState
	{
		int solver = -1;   // index into the solver's pose solvers, -1 when there is no fixup to run
		unsigned int target = 0;
		MMatrix mChildRest;
	};

	// What feeds one child plug: nothing, a socket, or a space-switch constraint. A fixup and then a push out may sit after either.
	struct PlugState
	{
		enum class Kind
		{
			kNone,
			kSocket,
			kConstraint
		};

		Kind kind = Kind::kNone;
		SocketRef socket;
		MMatrix mParentRest;   // kSocket: the socket's rest, stored on the plug
		ConstraintState constraint;
		FixupState fixup;
		PushOutState pushOut;
	};

	struct ControlState
	{
		MObject oControl;
		ControlMarkup markup;
		std::vector<RigPoseScene::Channel> channels;
		std::vector<double> current;   // each channel's value in the scene when the solve started, internal units
		MEulerRotation::RotationOrder rotateOrder = MEulerRotation::kXYZ;
		MEulerRotation previousRotation;
		std::string label;
	};

	struct ModuleState
	{
		MObject oModule;
		std::string name;
		ModuleInverseFn inverse = nullptr;
		ModuleInverseContext context;
		std::vector<ModuleInverseChannel> inverseChannels;   // the scalar channels the inverse reads
		std::vector<std::pair<int, int>> channelAt;           // by inverseChannels: the solver's control and its channel, -1 for a control without it
		std::vector<int> controlOfSlot;                       // index into the solver's controls, -1 for none
		std::vector<int> clipJointOfSlot;                     // index into the clip's joints, -1 when the slot has no rig joint or the source lacks it
		std::vector<std::string> missingJoints;               // the rig's joints the source lacks, as "[side, usage]"
		std::vector<PlugState> plugs;                         // by slot
		std::vector<SlotDriverState> slotDrivers;             // every driver of every control with no child plug, in element order
		std::vector<MMatrix> socketWorld;                     // this frame's result
		// A module that feeds a TwoBoneIk's ikTarget (a foot): that TwoBoneIk's index. The pre-pass runs this module first for its motion F
		// (design/reverse-foot.md section 10).
		int ikTargetOf = -1;
		// A Ribbon's endFollow: the socket that feeds it (module -1 when none) and the socket's rest, stored on the module. Like ikTarget it is
		// two input attributes, found from the connection, so it makes no ordering between the Ribbon and the module that feeds it.
		SocketRef endFollowSource;
		MMatrix endFollowRest;
		// A Ribbon's ikStart, found the same way.
		SocketRef ikStartSource;
		MMatrix ikStartRest;
	};

	// A unique, stable key for a node: names can repeat across namespaces.
	std::string nodeKey(const MObject& oNode)
	{
		return MFnDependencyNode(oNode).uuid().asString().asChar();
	}

	// The logical indices of an array attribute's elements, in order.
	std::vector<unsigned int> elementIndices(const MPlug& pArray)
	{
		std::vector<unsigned int> indices;
		for (unsigned int e = 0; e < pArray.numElements(); ++e)
		{
			indices.push_back(pArray.elementByPhysicalIndex(e).logicalIndex());
		}
		return indices;
	}

	MMatrix matrixFromTransform(const JointTransform& transform)
	{
		MTransformationMatrix t;
		t.setTranslation(MVector(transform.translate[0], transform.translate[1], transform.translate[2]), MSpace::kTransform);
		t.setRotationQuaternion(transform.rotate[0], transform.rotate[1], transform.rotate[2], transform.rotate[3]);
		t.setScale(transform.scale.data(), MSpace::kTransform);
		return t.asMatrix();
	}

	// Each joint's world matrix through the clip's hierarchy: a joint's parent is the path above it, and comes first.
	std::vector<MMatrix> composeWorlds(const std::vector<int>& parents, const JointPose& pose)
	{
		std::vector<MMatrix> worlds(pose.size());
		for (std::size_t j = 0; j < pose.size(); ++j)
		{
			const MMatrix mLocal = matrixFromTransform(pose[j]);
			worlds[j] = parents[j] < 0 ? mLocal : mLocal * worlds[parents[j]];
		}
		return worlds;
	}

	std::vector<int> findParents(const JointClip& clip)
	{
		std::map<std::string, int> indexByPath;
		std::vector<int> parents;
		for (std::size_t j = 0; j < clip.joints.size(); ++j)
		{
			const std::string& path = clip.joints[j].path;
			const std::size_t slash = path.rfind('/');
			const auto it = slash == std::string::npos ? indexByPath.end() : indexByPath.find(path.substr(0, slash));
			parents.push_back(it == indexByPath.end() ? -1 : it->second);
			indexByPath[path] = static_cast<int>(j);
		}
		return parents;
	}

	// A control's local matrix from its channel values (internal units). A transform channel the control doesn't have
	// (locked or driven) is at rest.
	MMatrix localFromValues(const ControlState& control, const std::vector<double>& values)
	{
		double t[kTransformChannelCount];
		std::copy(std::begin(kTransformRest), std::end(kTransformRest), t);
		for (std::size_t i = 0; i < control.channels.size(); ++i)
		{
			if (control.channels[i].transformIndex >= 0)
			{
				t[control.channels[i].transformIndex] = values[i];
			}
		}

		MTransformationMatrix matrix;
		matrix.setTranslation(MVector(t[0], t[1], t[2]), MSpace::kTransform);
		matrix.rotateTo(MEulerRotation(t[3], t[4], t[5], control.rotateOrder));
		matrix.setScale(t + 6, MSpace::kTransform);
		return matrix.asMatrix();
	}

	// Writes a derived local matrix into the control's transform channels, with the euler nearest the previous frame's
	// so a curve doesn't flip. Warns about what the channels can't hold.
	void applyLocal(
		ControlState& control,
		const MMatrix& mLocal,
		std::vector<double>& values,
		std::vector<char>& written,
		std::vector<char>& isDerived,
		std::set<std::string>& warnings)
	{
		const RigPoseScene::LocalFit fit = RigPoseScene::fitLocalToChannels(control.oControl, control.channels, mLocal, control.previousRotation, values);
		for (const std::size_t i : fit.written)
		{
			written[i] = 1;
			isDerived[i] = 1;
		}
		if (fit.hasShear)
		{
			warnings.insert(control.label + ": the source joint has shear, which the control's channels can't hold. Position and rotation match, the shape may not.");
		}
		if (fit.leavesChannels)
		{
			warnings.insert(control.label + ": locked or driven channels kept their values, so the control may not match its joint.");
		}
	}

	const PoseChannels* findSidecar(const PoseMap& sidecar, const ControlMarkup& markup)
	{
		const auto itSide = sidecar.find(markup.side);
		if (itSide == sidecar.end())
		{
			return nullptr;
		}
		const auto itUsage = itSide->second.find(markup.usage);
		return itUsage == itSide->second.end() ? nullptr : &itUsage->second;
	}

	// The whole rig, read once: modules in sweep order, their controls, rests and what feeds each child plug.
	class Solver
	{
	public:
		MStatus read(const MObject& oRigRoot, const JointClip& clip);
		MStatus solveFrame(const JointPose& pose, const PoseMap& sidecar, PoseMap& outPose);
		void showWarnings() const;

		// The channels every frame solved so far gave, by where they came from.
		RigInverse::ChannelOrigins getOrigins() const;

	private:
		MStatus readControls(ModuleState& module, std::map<std::string, int>& controlByKey);
		MStatus readJoints(ModuleState& module, std::size_t slotCount, const std::map<std::pair<std::string, std::string>, int>& clipJointByMarkup);
		SocketRef readSocketSource(const MPlug& pDestination, const std::map<std::string, int>& moduleByKey) const;
		void readPlugs(ModuleState& module, std::size_t slotCount, const std::map<std::string, int>& moduleByKey, const std::map<std::string, int>& controlByKey,
			const std::map<std::pair<std::string, std::string>, int>& clipJointByMarkup);
		void readPushOut(const MObject& oPushOut, const std::map<std::pair<std::string, std::string>, int>& clipJointByMarkup, PushOutState& outPushOut) const;
		// Reads the pose solver behind a fixup (once per solver) and the fixup's target in it. Leaves outFixup with no solver when it cannot be run.
		void readFixup(const MObject& oFixup, const std::map<std::string, int>& moduleByKey, FixupState& outFixup);
		// The fixup's matrix this frame, from the solver's drivers where their modules have been solved.
		MMatrix fixupMatrix(const FixupState& fixup) const;
		void readSlotDrivers(ModuleState& module, const std::map<std::string, int>& moduleByKey, const std::map<std::string, int>& controlByKey);
		// The weight in the scene, and the control channel that carries it when it is on one: a weight on a control's channel is the
		// sidecar's to give. The channel is found by the attribute's name.
		void readDriverWeight(const MPlug& pWeight, const std::map<std::string, int>& controlByKey, ConstraintDriverState& driver) const;
		// A driver's weight this frame: the sidecar's value for its channel when it has one, the scene's otherwise (as for a constraint).
		static double weightOf(const ConstraintDriverState& driver, const std::vector<std::vector<char>>& written, const std::vector<std::vector<double>>& values);
		std::vector<SlotDriverInput> slotDriverInputs(const ModuleState& module, const std::vector<std::vector<char>>& written,
			const std::vector<std::vector<double>>& values) const;
		MStatus sortModules();
		MMatrix socketMotion(const SocketRef& socket, const MMatrix& mRest) const;
		MMatrix constraintDelta(const ConstraintState& constraint, const std::vector<std::vector<char>>& written, const std::vector<std::vector<double>>& values) const;
		MMatrix plugDelta(const PlugState& plug, const std::vector<MMatrix>& clipWorlds, const std::vector<std::vector<char>>& written, const std::vector<std::vector<double>>& values) const;
		std::optional<MMatrix> targetJointWorld(int limb, const std::vector<MMatrix>& clipWorlds) const;
		// One module's input for this frame. withParents false leaves parentDelta at the identity: the pre-pass runs before the parents.
		ModuleInverseInput makeInput(const ModuleState& module, const std::vector<MMatrix>& clipWorlds, const std::vector<std::vector<char>>& written,
			const std::vector<std::vector<double>>& values, const std::vector<std::vector<char>>& isSupplied, bool withParents) const;

		std::vector<ModuleState> fModules;
		std::vector<int> fOrder;   // fModules indices, parents first
		std::vector<ControlState> fControls;
		std::vector<PoseSolverState> fPoseSolvers;
		std::map<std::string, int> fPoseSolverByName;
		std::vector<int> fClipParents;
		std::vector<MMatrix> fClipRestWorld;
		mutable std::set<std::string> fWarnings;
		mutable std::vector<double> fFixupInputs;    // scratch for fixupMatrix, which runs per fixup per frame
		mutable std::vector<double> fFixupWeights;
		RigInverse::ChannelNames fDerived;
		RigInverse::ChannelNames fSupplied;
	};

	// The first and last ik entries of a plain or fkStyle ribbon: their sockets follow the first and last bind joint, so the entry (the
	// control's own world) is not the socket of the same index. An anchored ribbon has no end controls, and its entries are its sockets.
	bool isPlainRibbonEndEntry(const MPlug& pSource)
	{
		if (MFnAttribute(pSource.attribute()).name() != RigAttr::DriverWorld)
		{
			return false;
		}
		const MFnDependencyNode fnModule(pSource.node());
		if (!fnModule.hasAttribute(RigAttr::IkControlCount))
		{
			return false;
		}
		MStatus status;
		const MPlug pAnchorRest = fnModule.findPlug(RigAttr::AnchorRest, false, &status);
		if (!status || pAnchorRest.numElements() > 0)
		{
			return false;
		}
		const MPlug pIkControlCount = fnModule.findPlug(RigAttr::IkControlCount, false, &status);
		if (!status)
		{
			return false;
		}
		const int index = static_cast<int>(pSource.logicalIndex());
		return index == 0 || index == pIkControlCount.asInt() - 1;
	}

	SocketRef Solver::readSocketSource(const MPlug& pDestination, const std::map<std::string, int>& moduleByKey) const
	{
		SocketRef ref;
		const MPlug pSource = pDestination.source();
		if (pSource.isNull())
		{
			return ref;
		}
		const auto it = moduleByKey.find(nodeKey(pSource.node()));
		if (it != moduleByKey.end())
		{
			// A catalog entry (driverWorld[i]) is read as socket i: entry i is slot i's control world, which is socket i's world on every
			// module but the TwoBoneIk's limb slots, where the socket is the blended joint and the entry is the FK control (hidden in IK).
			// That entry's motion is not the joint's, so it reads as no motion and the solve warns.
			const bool isLimbFkEntry = MFnAttribute(pSource.attribute()).name() == RigAttr::DriverWorld
				&& pSource.logicalIndex() < TwoBoneIkSlot::LimbCount
				&& MFnDependencyNode(pSource.node()).hasAttribute(RigAttr::HandleSocketMatrix);   // the TwoBoneIk's alone: the ReverseFoot has an ikFkBlend too
			if (isLimbFkEntry || isPlainRibbonEndEntry(pSource))
			{
				return ref;
			}
			ref.module = it->second;
			ref.socket = pSource.logicalIndex();
			// A foot's one entry is its toe FK control, which is the toeFk socket and not socket 0 (the ankle).
			if (MFnAttribute(pSource.attribute()).name() == RigAttr::DriverWorld && MFnDependencyNode(pSource.node()).hasAttribute(RigAttr::AnkleRestWorld))
			{
				ref.socket = ReverseFootSlot::ToeFkSocket;
			}
		}
		return ref;
	}

	MStatus Solver::readControls(ModuleState& module, std::map<std::string, int>& controlByKey)
	{
		MStatus status;
		const MFnDependencyNode fnModule(module.oModule);
		const MPlug pControlMessage = fnModule.findPlug(RigAttr::ControlMessage, false, &status);
		if (!status)
		{
			return MStatus::kSuccess;   // a module type without controls
		}

		for (unsigned int e = 0; e < pControlMessage.numElements(); ++e)
		{
			const MPlug pElement = pControlMessage.elementByPhysicalIndex(e);
			MPlugArray pDestinations;
			pElement.connectedTo(pDestinations, false, true);
			if (pDestinations.length() == 0)
			{
				continue;
			}

			ControlState control;
			control.oControl = pDestinations[0].node();
			status = RigTraversal::getControlMarkup(control.oControl, control.markup);
			if (status)
			{
				status = RigPoseScene::getControlChannels(control.oControl, control.channels);
			}
			if (!status)
			{
				return status;
			}

			control.label = DagUtils::getPartialPathName(control.oControl).asChar();
			for (const RigPoseScene::Channel& channel : control.channels)
			{
				control.current.push_back(RigPoseScene::getChannelValue(channel));
			}
			control.previousRotation = RigPoseScene::getControlRotation(control.oControl);
			control.rotateOrder = control.previousRotation.order;

			const unsigned int slot = pElement.logicalIndex();
			if (module.controlOfSlot.size() <= slot)
			{
				module.controlOfSlot.resize(slot + 1, -1);
			}
			module.controlOfSlot[slot] = static_cast<int>(fControls.size());
			controlByKey[nodeKey(control.oControl)] = static_cast<int>(fControls.size());
			fControls.push_back(std::move(control));
		}
		return MStatus::kSuccess;
	}

	// Maps each of the module's rig joints to the source's joint with the same markup.
	MStatus Solver::readJoints(ModuleState& module, std::size_t slotCount, const std::map<std::pair<std::string, std::string>, int>& clipJointByMarkup)
	{
		module.clipJointOfSlot.assign(slotCount, -1);

		MStatus status;
		const MFnDependencyNode fnModule(module.oModule);
		const MPlug pJointOPM = fnModule.findPlug(RigAttr::JointOPM, false, &status);
		if (!status)
		{
			return MStatus::kSuccess;   // Layout has no joints
		}
		const MPlug pJointRest = fnModule.findPlug(RigAttr::JointRestWorld, false, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);

		for (unsigned int e = 0; e < pJointOPM.numElements(); ++e)
		{
			const MPlug pElement = pJointOPM.elementByPhysicalIndex(e);
			MPlugArray pDestinations;
			pElement.connectedTo(pDestinations, false, true);
			if (pDestinations.length() == 0)
			{
				continue;
			}

			bool hasMarkup = false;
			JointMarkup markup;
			status = JointMarkupScene::readMarkup(pDestinations[0].node(), hasMarkup, markup);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			if (!hasMarkup)
			{
				continue;
			}

			const unsigned int slot = pElement.logicalIndex();
			const std::string label = formatJointSelector({ markup.side, markup.usage });
			const auto it = clipJointByMarkup.find({ markup.side, markup.usage });
			if (it == clipJointByMarkup.end())
			{
				module.missingJoints.push_back(label);
				continue;
			}
			module.clipJointOfSlot[slot] = it->second;

			// The source check: the same joint should be at the same place at rest.
			const MMatrix mRigRest = DagUtils::getMatrixFromPlug(pJointRest.elementByLogicalIndex(slot));
			const MMatrix& mSourceRest = fClipRestWorld[it->second];
			const MVector difference(
				mRigRest[3][0] - mSourceRest[3][0], mRigRest[3][1] - mSourceRest[3][1], mRigRest[3][2] - mSourceRest[3][2]);
			if (difference.length() > kRestTolerance)
			{
				fWarnings.insert("The source's rest pose differs from the rig's at " + label + " by " + std::to_string(difference.length())
					+ " cm, so its bone lengths differ and the result will not reproduce the source's pose. That needs a retarget.");
			}
		}
		return MStatus::kSuccess;
	}

	// The push out node's own values. The capsule's joint is found through the world matrix it is wired from.
	void Solver::readPushOut(const MObject& oPushOut, const std::map<std::pair<std::string, std::string>, int>& clipJointByMarkup, PushOutState& outPushOut) const
	{
		outPushOut.present = true;
		outPushOut.capsule = { MPlug(oPushOut, RigPushOutNode::aRadius).asDouble(), MPlug(oPushOut, RigPushOutNode::aHalfLength).asDouble() };
		outPushOut.settings = { MPlug(oPushOut, RigPushOutNode::aMargin).asDouble(), MPlug(oPushOut, RigPushOutNode::aMaxPush).asDouble(),
			MPlug(oPushOut, RigPushOutNode::aWeight).asDouble() };
		outPushOut.mOffset = DagUtils::getMatrixFromPlug(MPlug(oPushOut, RigPushOutNode::aCapsuleOffset));
		outPushOut.mChildRest = DagUtils::getMatrixFromPlug(MPlug(oPushOut, RigPushOutNode::aChildRest));

		const MPlug pJointWorld = MPlug(oPushOut, RigPushOutNode::aCapsuleMatrix).source();
		bool hasMarkup = false;
		JointMarkup markup;
		if (!pJointWorld.isNull() && JointMarkupScene::readMarkup(pJointWorld.node(), hasMarkup, markup) && hasMarkup)
		{
			const auto it = clipJointByMarkup.find({ markup.side, markup.usage });
			outPushOut.clipJoint = it == clipJointByMarkup.end() ? -1 : it->second;
		}
	}

	void Solver::readDriverWeight(const MPlug& pWeight, const std::map<std::string, int>& controlByKey, ConstraintDriverState& driver) const
	{
		driver.weight = pWeight.asDouble();
		const MPlug pChannel = pWeight.source();
		if (pChannel.isNull())
		{
			return;
		}
		const auto itControl = controlByKey.find(nodeKey(pChannel.node()));
		if (itControl == controlByKey.end())
		{
			return;
		}
		driver.hostControl = itControl->second;
		const std::string channelName = MFnAttribute(pChannel.attribute()).name().asChar();
		const std::vector<RigPoseScene::Channel>& channels = fControls[driver.hostControl].channels;
		for (std::size_t c = 0; c < channels.size(); ++c)
		{
			if (channels[c].info.name == channelName)
			{
				driver.weightChannel = static_cast<int>(c);
			}
		}
	}

	// The drivers of the controls with no child plug. Like a constraint's, a driver is read through its module's socket, and a control
	// driver reads as no motion.
	void Solver::readSlotDrivers(ModuleState& module, const std::map<std::string, int>& moduleByKey, const std::map<std::string, int>& controlByKey)
	{
		const MFnDependencyNode fnModule(module.oModule);
		MStatus status;
		const MPlug pDrivers = fnModule.findPlug(RigAttr::SlotDrivers, false, &status);
		if (!status)
		{
			return;
		}
		MObject oSlot = fnModule.attribute(SlotDriverAttr::Slot);
		MObject oType = fnModule.attribute(SlotDriverAttr::Type);
		MObject oMatrix = fnModule.attribute(SlotDriverAttr::Matrix);
		MObject oRest = fnModule.attribute(SlotDriverAttr::Rest);
		MObject oWeight = fnModule.attribute(SlotDriverAttr::Weight);
		MObject oInternal = fnModule.attribute(SlotDriverAttr::Internal);
		for (unsigned int e = 0; e < pDrivers.numElements(); ++e)
		{
			const MPlug pElement = pDrivers.elementByPhysicalIndex(e);
			SlotDriverState state;
			state.slot = static_cast<unsigned int>(std::max(0, pElement.child(oSlot).asInt()));
			state.type = pElement.child(oType).asShort();
			state.internal = pElement.child(oInternal).asInt();
			state.driver.socket = readSocketSource(pElement.child(oMatrix), moduleByKey);
			state.driver.mRest = DagUtils::getMatrixFromPlug(pElement.child(oRest));
			readDriverWeight(pElement.child(oWeight), controlByKey, state.driver);
			// An own-module driver has no connection: solveChain fills its motion from the controls it has solved.
			if (state.internal < 0 && state.driver.socket.module < 0 && state.driver.weight > 0.0)
			{
				fWarnings.insert("The control at slot " + std::to_string(state.slot) + " of " + module.name
					+ " has a control as a driver, which the inverse does not follow: that part of the pose may not be reproduced.");
			}
			module.slotDrivers.push_back(state);
		}
	}

	double Solver::weightOf(const ConstraintDriverState& driver, const std::vector<std::vector<char>>& written, const std::vector<std::vector<double>>& values)
	{
		double weight = driver.weight;
		if (driver.hostControl >= 0 && driver.weightChannel >= 0 && written[driver.hostControl][driver.weightChannel])
		{
			weight = values[driver.hostControl][driver.weightChannel];
		}
		return std::clamp(weight, 0.0, 1.0);
	}

	std::vector<SlotDriverInput> Solver::slotDriverInputs(const ModuleState& module, const std::vector<std::vector<char>>& written,
		const std::vector<std::vector<double>>& values) const
	{
		std::vector<SlotDriverInput> inputs;
		for (const SlotDriverState& state : module.slotDrivers)
		{
			SlotDriverInput input;
			input.slot = state.slot;
			input.type = state.type;
			input.internal = state.internal;
			input.weight = weightOf(state.driver, written, values);
			input.mMotion = input.weight > 0.0 && state.internal < 0 ? socketMotion(state.driver.socket, state.driver.mRest) : MMatrix::identity;
			inputs.push_back(input);
		}
		return inputs;
	}

	void Solver::readPlugs(ModuleState& module, std::size_t slotCount, const std::map<std::string, int>& moduleByKey, const std::map<std::string, int>& controlByKey,
		const std::map<std::pair<std::string, std::string>, int>& clipJointByMarkup)
	{
		module.plugs.assign(slotCount, PlugState());

		MStatus status;
		const MFnDependencyNode fnModule(module.oModule);
		const MPlug pChildPlugs = fnModule.findPlug(RigAttr::ChildPlugs, false, &status);
		if (!status)
		{
			return;
		}
		MObject oParentMatrix = fnModule.attribute(RigAttr::ChildPlugParentMatrix);
		MObject oParentRest = fnModule.attribute(RigAttr::ChildPlugParentRestMatrix);

		for (unsigned int e = 0; e < pChildPlugs.numElements(); ++e)
		{
			const MPlug pElement = pChildPlugs.elementByPhysicalIndex(e);
			const unsigned int slot = pElement.logicalIndex();
			PlugState& plug = module.plugs[slot];
			MPlug pParentMatrix = pElement.child(oParentMatrix);
			plug.mParentRest = DagUtils::getMatrixFromPlug(pElement.child(oParentRest));

			MPlug pSource = pParentMatrix.source();
			if (pSource.isNull())
			{
				continue;
			}

			// A push out sits last: read it, then read what feeds it the way the plug's own source is read, with the rest
			// the push out holds for it (the plug's own rest is identity after a push out, as after a constraint).
			if (MFnDependencyNode(pSource.node()).typeId() == RigPushOutNode::id)
			{
				const MObject oPushOut = pSource.node();
				readPushOut(oPushOut, clipJointByMarkup, plug.pushOut);
				plug.mParentRest = DagUtils::getMatrixFromPlug(MPlug(oPushOut, RigPushOutNode::aParentRest));
				pParentMatrix = MPlug(oPushOut, RigPushOutNode::aParentMatrix);
				pSource = pParentMatrix.source();
				if (pSource.isNull())
				{
					continue;
				}
			}

			// A fixup sits between the constraint and the push out. What feeds it is read as usual, with the rest the fixup holds, and
			// the fixup is run forward on that plug's delta: its solver's drivers are read through their modules' sockets, so their
			// modules are solved before this one (sortModules).
			if (MFnDependencyNode(pSource.node()).typeId() == RigFixupNode::id)
			{
				const MObject oFixup = pSource.node();
				plug.mParentRest = DagUtils::getMatrixFromPlug(MPlug(oFixup, RigFixupNode::aParentRest));
				pParentMatrix = MPlug(oFixup, RigFixupNode::aParentMatrix);
				plug.fixup.mChildRest = DagUtils::getMatrixFromPlug(MPlug(oFixup, RigFixupNode::aChildRest));
				readFixup(oFixup, moduleByKey, plug.fixup);
				pSource = pParentMatrix.source();
				if (pSource.isNull())
				{
					continue;
				}
			}

			if (MFnDependencyNode(pSource.node()).typeId() != RigConstraintNode::id)
			{
				plug.kind = PlugState::Kind::kSocket;
				plug.socket = readSocketSource(pParentMatrix, moduleByKey);
				continue;
			}

			// A constraint: its output is already the delta, so the plug's own rest is identity (createConstraint).
			const MObject oConstraint = pSource.node();
			plug.kind = PlugState::Kind::kConstraint;
			ConstraintState& constraint = plug.constraint;
			constraint.type = MPlug(oConstraint, RigConstraintNode::aConstraintType).asShort();
			constraint.mChildRest = DagUtils::getMatrixFromPlug(MPlug(oConstraint, RigConstraintNode::aChildRest));
			constraint.mParentRest = DagUtils::getMatrixFromPlug(MPlug(oConstraint, RigConstraintNode::aParentRest));
			constraint.parent = readSocketSource(MPlug(oConstraint, RigConstraintNode::aParentMatrix), moduleByKey);

			const MPlug pDrivers(oConstraint, RigConstraintNode::aDrivers);
			for (unsigned int d = 0; d < pDrivers.numElements(); ++d)
			{
				const MPlug pDriver = pDrivers.elementByPhysicalIndex(d);
				ConstraintDriverState driver;
				driver.socket = readSocketSource(pDriver.child(RigConstraintNode::aDriverMatrix), moduleByKey);
				driver.mRest = DagUtils::getMatrixFromPlug(pDriver.child(RigConstraintNode::aDriverRest));

				readDriverWeight(pDriver.child(RigConstraintNode::aDriverWeight), controlByKey, driver);

				// The inverse reads a driver through its module's socket. A control's motion is not known until its own module is
				// solved, so a control driver with weight reads as no motion, and the solve says so.
				if (driver.socket.module < 0 && driver.weight > 0.0)
				{
					fWarnings.insert("The constraint " + std::string(MFnDependencyNode(oConstraint).name().asChar())
						+ " has a control as a driver, which the inverse does not follow: that part of the pose may not be reproduced.");
				}
				constraint.drivers[static_cast<int>(pDriver.logicalIndex())] = driver;
			}
		}
	}

	void Solver::readFixup(const MObject& oFixup, const std::map<std::string, int>& moduleByKey, FixupState& outFixup)
	{
		const MPlug pMatrix = MPlug(oFixup, RigFixupNode::aFixupMatrix).source();
		if (pMatrix.isNull() || MFnDependencyNode(pMatrix.node()).typeId() != RigPoseSolverNode::id)
		{
			return;
		}
		const MObject oSolver = pMatrix.node();
		const std::string solverName = MFnDependencyNode(oSolver).name().asChar();

		auto found = fPoseSolverByName.find(solverName);
		if (found == fPoseSolverByName.end())
		{
			// The solver is read once, whatever number of fixups it feeds. -1 marks one that cannot be run.
			int index = -1;
			PoseSolverInfo info;
			if (PoseSolverScene::readSolver(oSolver, info) && info.status.empty() && !info.poses.poses.empty())
			{
				if (info.isFloat)
				{
					fWarnings.insert("The pose solver " + solverName + " is driven by control channels, which the inverse does not follow: "
						"the pose its fixups correct may not be reproduced.");
				}
				else
				{
					PoseSolverState state;
					std::string error;
					if (state.solver.configure(info.poses, info.driverIds, info.driverWeights, info.settings, error))
					{
						state.poseCount = info.poses.poses.size();
						state.fixupVectors = PoseFixups::fixupVectors(info.poses, info.targetIds);
						const MPlug pDrivers(oSolver, RigPoseSolverNode::aDrivers);
						for (unsigned int d = 0; d < pDrivers.numElements(); ++d)
						{
							const MPlug pDriver = pDrivers.elementByPhysicalIndex(d);
							const SocketRef driverSocket = readSocketSource(pDriver.child(RigPoseSolverNode::aDriverMatrix), moduleByKey);
							if (driverSocket.module < 0)
							{
								fWarnings.insert("The pose solver " + solverName + " has a control as a driver, which the inverse does not follow: "
									"the pose its fixups correct may not be reproduced.");
							}
							state.driver.push_back(driverSocket);
							state.driverRest.push_back(DagUtils::getMatrixFromPlug(pDriver.child(RigPoseSolverNode::aDriverRest)));
							state.space.push_back(readSocketSource(pDriver.child(RigPoseSolverNode::aDriverSpaceMatrix), moduleByKey));
							state.spaceRest.push_back(DagUtils::getMatrixFromPlug(pDriver.child(RigPoseSolverNode::aDriverSpaceRest)));
						}
						fPoseSolvers.push_back(std::move(state));
						index = static_cast<int>(fPoseSolvers.size()) - 1;
					}
				}
			}
			found = fPoseSolverByName.emplace(solverName, index).first;
		}
		outFixup.solver = found->second;
		outFixup.target = pMatrix.logicalIndex();
	}

	MMatrix Solver::fixupMatrix(const FixupState& fixup) const
	{
		const PoseSolverState& state = fPoseSolvers[static_cast<std::size_t>(fixup.solver)];
		std::vector<double>& inputs = fFixupInputs;
		inputs.assign(state.driver.size() * 16, 0.0);
		for (std::size_t d = 0; d < state.driver.size(); ++d)
		{
			// A driver the inverse cannot follow is at rest, so its motion is the identity.
			const SocketRef& driver = state.driver[d];
			const bool hasWorld = driver.module >= 0 && driver.socket < fModules[driver.module].socketWorld.size();
			const MMatrix mWorld = hasWorld ? fModules[driver.module].socketWorld[driver.socket] : state.driverRest[d];
			const SocketRef& space = state.space[d];
			const bool hasSpace = space.module >= 0 && space.socket < fModules[space.module].socketWorld.size();
			const MMatrix mSpaceWorld = hasSpace ? fModules[space.module].socketWorld[space.socket] : state.spaceRest[d];

			const MMatrix mMotion = RigPoseSolverNode::driverMotion(mWorld, state.driverRest[d], mSpaceWorld, state.spaceRest[d]);
			for (int r = 0; r < 4; ++r)
			{
				for (int c = 0; c < 4; ++c)
				{
					inputs[d * 16 + static_cast<std::size_t>(4 * r + c)] = mMotion[r][c];
				}
			}
		}

		std::vector<double>& weights = fFixupWeights;
		weights.assign(state.poseCount, 0.0);
		state.solver.evaluate(inputs.data(), weights.data());
		const FixupBlend::Vector9 blended = FixupBlend::blend(weights.data(), state.fixupVectors.data() + fixup.target * state.poseCount, state.poseCount);
		return MMatrix(FixupBlend::toMatrix(blended).m);
	}

	// Parents first: a module comes after every module that feeds one of its child plugs.
	MStatus Solver::sortModules()
	{
		const std::size_t count = fModules.size();
		std::vector<std::set<int>> dependencies(count);

		// The module that drives each clip joint, for the push outs: a capsule's module comes before the pushed one.
		std::map<int, int> moduleOfClipJoint;
		for (std::size_t m = 0; m < count; ++m)
		{
			for (const int clipJoint : fModules[m].clipJointOfSlot)
			{
				if (clipJoint >= 0)
				{
					moduleOfClipJoint[clipJoint] = static_cast<int>(m);
				}
			}
		}

		for (std::size_t m = 0; m < count; ++m)
		{
			for (const PlugState& plug : fModules[m].plugs)
			{
				const auto owner = moduleOfClipJoint.find(plug.pushOut.clipJoint);
				if (plug.pushOut.present && owner != moduleOfClipJoint.end())
				{
					dependencies[m].insert(owner->second);
				}

				if (plug.kind == PlugState::Kind::kSocket)
				{
					dependencies[m].insert(plug.socket.module);
				}
				else if (plug.kind == PlugState::Kind::kConstraint)
				{
					dependencies[m].insert(plug.constraint.parent.module);
					for (const auto& driver : plug.constraint.drivers)
					{
						dependencies[m].insert(driver.second.socket.module);
					}
				}

				// A fixup reads its solver's drivers, so their modules come first.
				if (plug.fixup.solver >= 0)
				{
					const PoseSolverState& solverState = fPoseSolvers[static_cast<std::size_t>(plug.fixup.solver)];
					for (const SocketRef& driver : solverState.driver)
					{
						dependencies[m].insert(driver.module);
					}
					for (const SocketRef& space : solverState.space)
					{
						dependencies[m].insert(space.module);
					}
				}
			}
			for (const SlotDriverState& state : fModules[m].slotDrivers)
			{
				dependencies[m].insert(state.driver.socket.module);
			}
			dependencies[m].erase(-1);
			dependencies[m].erase(static_cast<int>(m));
		}

		std::vector<char> placed(count, 0);
		while (fOrder.size() < count)
		{
			bool progressed = false;
			for (std::size_t m = 0; m < count; ++m)
			{
				if (placed[m])
				{
					continue;
				}
				const bool ready = std::all_of(dependencies[m].begin(), dependencies[m].end(), [&placed](int dependency)
				{
					return placed[dependency] != 0;
				});
				if (ready)
				{
					placed[m] = 1;
					fOrder.push_back(static_cast<int>(m));
					progressed = true;
				}
			}
			if (!progressed)
			{
				MGlobal::displayError("The rig's modules feed each other in a cycle, so there is no order to solve them in.");
				return MStatus::kFailure;
			}
		}
		return MStatus::kSuccess;
	}

	MStatus Solver::read(const MObject& oRigRoot, const JointClip& clip)
	{
		// The source: world matrices of its rest pose, and its joints by markup.
		fClipParents = findParents(clip);
		JointPose restPose;
		std::map<std::pair<std::string, std::string>, int> clipJointByMarkup;
		for (std::size_t j = 0; j < clip.joints.size(); ++j)
		{
			restPose.push_back(clip.joints[j].rest);
			JointMarkup markup;
			std::string error;
			if (!clip.joints[j].markup.empty() && parseJointMarkup(clip.joints[j].markup, markup, error))
			{
				clipJointByMarkup[{ markup.side, markup.usage }] = static_cast<int>(j);
			}
		}
		fClipRestWorld = composeWorlds(fClipParents, restPose);

		MObjectArray oModules;
		MStatus status = RigTraversal::getRigModules(oRigRoot, oModules);
		if (!status)
		{
			return status;
		}

		std::map<std::string, int> moduleByKey;
		std::map<std::string, int> controlByKey;
		fModules.resize(oModules.length());
		for (unsigned int m = 0; m < oModules.length(); ++m)
		{
			ModuleState& module = fModules[m];
			module.oModule = oModules[m];
			module.name = MFnDependencyNode(oModules[m]).name().asChar();
			moduleByKey[nodeKey(oModules[m])] = static_cast<int>(m);

			const ModuleDescriptor* pDescriptor = ModuleRegistry::find(RigTraversal::getModuleType(oModules[m]));
			if (pDescriptor == nullptr || pDescriptor->inverse == nullptr)
			{
				MGlobal::displayError(MString(module.name.c_str()) + " has no inverse, so the rig can't be restored from joints.");
				return MStatus::kFailure;
			}
			module.inverse = pDescriptor->inverse;
			module.inverseChannels = pDescriptor->inverseChannels;
			if (pDescriptor->readInverseRest != nullptr && !pDescriptor->readInverseRest(module.oModule, module.context.moduleRest))
			{
				fWarnings.insert(module.name + ": its stored rests could not be read, so its channels come from the sidecar or the rig.");
				module.context.moduleRest.clear();
			}

			status = readControls(module, controlByKey);
			if (!status)
			{
				return status;
			}
		}

		// After every module's controls are read, because a channel can be hosted on another module's control.
		for (ModuleState& module : fModules)
		{
			const MFnDependencyNode fnInverseModule(module.oModule);
			for (const ModuleInverseChannel& wanted : module.inverseChannels)
			{
				std::pair<int, int> at{ -1, -1 };
				int control = wanted.slot < module.controlOfSlot.size() ? module.controlOfSlot[wanted.slot] : -1;
				// A channel another module's control hosts (the anchored Ribbon's on its limb's settings control, D80) is wired from that
				// control to the module's attribute of the same name, so the connection finds it when the slot's control lacks it.
				const auto hasChannel = [this](int c, const char* name)
				{
					return c >= 0 && std::any_of(fControls[c].channels.begin(), fControls[c].channels.end(), [name](const RigPoseScene::Channel& channel)
					{
						return channel.info.name == name;
					});
				};
				if (!hasChannel(control, wanted.name))
				{
					const MPlug pModuleChannel = fnInverseModule.findPlug(wanted.name, false, &status);
					const MPlug pHost = status ? pModuleChannel.source() : MPlug();
					const auto it = pHost.isNull() ? controlByKey.end() : controlByKey.find(nodeKey(pHost.node()));
					if (it != controlByKey.end())
					{
						control = it->second;
					}
				}
				if (control >= 0)
				{
					const std::vector<RigPoseScene::Channel>& channels = fControls[control].channels;
					const auto it = std::find_if(channels.begin(), channels.end(), [&wanted](const RigPoseScene::Channel& channel)
					{
						return channel.info.name == wanted.name;
					});
					if (it != channels.end())
					{
						at = { control, static_cast<int>(it - channels.begin()) };
					}
				}
				module.channelAt.push_back(at);
			}
		}

		for (ModuleState& module : fModules)
		{
			// Every array a module's slots share holds its rest or its name, which a build always stores.
			std::size_t slotCount = module.controlOfSlot.size();
			const MFnDependencyNode fnModule(module.oModule);
			for (const char* name : { RigAttr::ControlInputData, RigAttr::JointRestWorld, RigAttr::ChildPlugs, RigAttr::SocketNames })
			{
				MPlug pArray = fnModule.findPlug(name, false, &status);
				if (status)
				{
					for (const unsigned int index : elementIndices(pArray))
					{
						slotCount = std::max<std::size_t>(slotCount, index + 1);
					}
				}
			}
			module.controlOfSlot.resize(slotCount, -1);

			MPlug pControlData = fnModule.findPlug(RigAttr::ControlInputData, false, &status);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			module.context.controlRestWorld.assign(slotCount, MMatrix::identity);
			MObject oRestWorld = fnModule.attribute(RigAttr::ControlRestWorld);
			for (const unsigned int slot : elementIndices(pControlData))
			{
				module.context.controlRestWorld[slot] = DagUtils::getMatrixFromPlug(pControlData.elementByLogicalIndex(slot).child(oRestWorld));
			}
			const MPlug pIkControlCount = fnModule.findPlug(RigAttr::IkControlCount, false, &status);
			if (status)
			{
				module.context.ikControlCount = static_cast<unsigned int>(pIkControlCount.asInt());
			}
			const MPlug pFkControlCount = fnModule.findPlug(RigAttr::FkControlCount, false, &status);
			if (status)
			{
				module.context.fkControlCount = static_cast<unsigned int>(pFkControlCount.asInt());
			}
			MPlug pFkRollShare = fnModule.findPlug(RigAttr::FkRollShare, false, &status);
			if (status)
			{
				// An unset element is the default, 1: the scene file keeps only the shares a twistRamp changed.
				module.context.fkRollShare.assign(module.context.ikControlCount, 1.0);
				for (const unsigned int index : elementIndices(pFkRollShare))
				{
					if (index < module.context.ikControlCount)
					{
						module.context.fkRollShare[index] = pFkRollShare.elementByLogicalIndex(index).asDouble();
					}
				}
			}
			MPlug pAnchorRest = fnModule.findPlug(RigAttr::AnchorRest, false, &status);
			if (status)
			{
				for (const unsigned int index : elementIndices(pAnchorRest))
				{
					if (module.context.anchorRest.size() <= index)
					{
						module.context.anchorRest.resize(index + 1, MMatrix::identity);
					}
					module.context.anchorRest[index] = DagUtils::getMatrixFromPlug(pAnchorRest.elementByLogicalIndex(index));
				}
				module.context.startAnchorRotation = fnModule.findPlug(RigAttr::StartAnchorRotation, false).asShort();
				module.context.endAnchorRotation = fnModule.findPlug(RigAttr::EndAnchorRotation, false).asShort();
			}
			MPlug pParentIndex = fnModule.findPlug(RigAttr::ControlParentIndex, false, &status);
			if (status)
			{
				// An unset element is a root: a build writes every one.
				module.context.parentIndex.assign(slotCount, -1);
				for (const unsigned int slot : elementIndices(pParentIndex))
				{
					if (slot < slotCount)
					{
						module.context.parentIndex[slot] = pParentIndex.elementByLogicalIndex(slot).asInt();
					}
				}
			}

			status = readJoints(module, slotCount, clipJointByMarkup);
			CHECK_MSTATUS_AND_RETURN_IT(status);
			readPlugs(module, slotCount, moduleByKey, controlByKey, clipJointByMarkup);
			readSlotDrivers(module, moduleByKey, controlByKey);
			module.socketWorld.assign(slotCount, MMatrix::identity);

			if (!module.missingJoints.empty())
			{
				fWarnings.insert(module.name + ": the source lacks " + StringUtils::joinNames(module.missingJoints)
					+ ", so those controls come from the sidecar, or stay at rest.");
			}
		}

		// A TwoBoneIk's ikTarget is two input attributes, not a child plug slot, so the module that feeds it is found from the connection.
		for (std::size_t m = 0; m < fModules.size(); ++m)
		{
			const MPlug pTarget = MFnDependencyNode(fModules[m].oModule).findPlug(RigAttr::IkTargetMatrix, false, &status);
			const MPlug pSource = status ? pTarget.source() : MPlug();
			if (!pSource.isNull())
			{
				const auto it = moduleByKey.find(nodeKey(pSource.node()));
				if (it != moduleByKey.end())
				{
					fModules[it->second].ikTargetOf = static_cast<int>(m);
				}
			}

			// A Ribbon's endFollow is found the same way, from its own input.
			const MFnDependencyNode fnModule(fModules[m].oModule);
			const MPlug pFollow = fnModule.findPlug(RigAttr::EndFollowMatrix, false, &status);
			if (status)
			{
				fModules[m].endFollowSource = readSocketSource(pFollow, moduleByKey);
				const MPlug pFollowRest = fnModule.findPlug(RigAttr::EndFollowRestMatrix, false, &status);
				if (status && fModules[m].endFollowSource.module >= 0)
				{
					fModules[m].endFollowRest = MFnMatrixData(pFollowRest.asMObject()).matrix();
				}
			}
			const MPlug pIkStart = fnModule.findPlug(RigAttr::IkStartMatrix, false, &status);
			if (status)
			{
				fModules[m].ikStartSource = readSocketSource(pIkStart, moduleByKey);
				const MPlug pIkStartRest = fnModule.findPlug(RigAttr::IkStartRestMatrix, false, &status);
				if (status && fModules[m].ikStartSource.module >= 0)
				{
					fModules[m].ikStartRest = MFnMatrixData(pIkStartRest.asMObject()).matrix();
				}
			}
		}

		return sortModules();
	}

	// The joint a TwoBoneIk's ikTarget moves: its end joint, from the source (TwoBoneIkSlot::End), else empty.
	std::optional<MMatrix> Solver::targetJointWorld(int limb, const std::vector<MMatrix>& clipWorlds) const
	{
		const std::vector<int>& joints = fModules[limb].clipJointOfSlot;
		if (TwoBoneIkSlot::End >= joints.size() || joints[TwoBoneIkSlot::End] < 0)
		{
			return std::nullopt;
		}
		return clipWorlds[joints[TwoBoneIkSlot::End]];
	}

	ModuleInverseInput Solver::makeInput(const ModuleState& module, const std::vector<MMatrix>& clipWorlds, const std::vector<std::vector<char>>& written,
		const std::vector<std::vector<double>>& values, const std::vector<std::vector<char>>& isSupplied, bool withParents) const
	{
		const std::size_t slotCount = module.context.controlRestWorld.size();
		ModuleInverseInput input;
		input.jointWorld.resize(slotCount);
		input.parentDelta.assign(slotCount, MMatrix::identity);
		input.fallbackLocal.assign(slotCount, MMatrix::identity);
		if (withParents)
		{
			input.slotDrivers = slotDriverInputs(module, written, values);
		}
		for (std::size_t slot = 0; slot < slotCount; ++slot)
		{
			if (module.clipJointOfSlot[slot] >= 0)
			{
				input.jointWorld[slot] = clipWorlds[module.clipJointOfSlot[slot]];
			}
			if (withParents)
			{
				input.parentDelta[slot] = plugDelta(module.plugs[slot], clipWorlds, written, values);
			}
			const int control = module.controlOfSlot[slot];
			if (control >= 0)
			{
				input.fallbackLocal[slot] = localFromValues(fControls[control], values[control]);
			}
		}

		// The scalar channels the joints can't give: the sidecar's value, else the one in the scene, which is what the
		// forward solve will read once the controls are written.
		for (std::size_t k = 0; k < module.inverseChannels.size(); ++k)
		{
			const auto [control, channel] = module.channelAt[k];
			if (control < 0)
			{
				input.channels.push_back(module.inverseChannels[k].defaultValue);
			}
			else
			{
				input.channels.push_back(isSupplied[control][channel] ? values[control][channel] : fControls[control].current[channel]);
			}
		}
		if (module.ikTargetOf >= 0)
		{
			input.ikTargetJointWorld = targetJointWorld(module.ikTargetOf, clipWorlds);
			const std::vector<PlugState>& limbPlugs = fModules[module.ikTargetOf].plugs;
			input.ikHandleParentDelta = TwoBoneIkSlot::Ik < limbPlugs.size() ? plugDelta(limbPlugs[TwoBoneIkSlot::Ik], clipWorlds, written, values) : MMatrix::identity;
		}
		if (module.endFollowSource.module >= 0)
		{
			// The joint of the slot the follow's socket names: the head's start socket is its first control's joint.
			const ModuleState& source = fModules[module.endFollowSource.module];
			const unsigned int slot = module.endFollowSource.socket;
			if (slot < source.clipJointOfSlot.size() && source.clipJointOfSlot[slot] >= 0)
			{
				input.endFollowJointWorld = clipWorlds[source.clipJointOfSlot[slot]];
				input.endFollowRestWorld = module.endFollowRest;
			}
		}
		if (module.ikStartSource.module >= 0)
		{
			const ModuleState& source = fModules[module.ikStartSource.module];
			const unsigned int slot = module.ikStartSource.socket;
			if (slot < source.clipJointOfSlot.size() && source.clipJointOfSlot[slot] >= 0)
			{
				input.ikStartJointWorld = clipWorlds[source.clipJointOfSlot[slot]];
				input.ikStartRestWorld = module.ikStartRest;
			}
		}
		return input;
	}

	MMatrix Solver::socketMotion(const SocketRef& socket, const MMatrix& mRest) const
	{
		if (socket.module < 0 || socket.socket >= fModules[socket.module].socketWorld.size())
		{
			return MMatrix::identity;
		}
		return MathUtils::computeDeltaFromRest(mRest, fModules[socket.module].socketWorld[socket.socket]);
	}

	// The motion a child plug's module receives: its parent socket's, or what its space switch makes of it.
	MMatrix Solver::plugDelta(const PlugState& plug, const std::vector<MMatrix>& clipWorlds, const std::vector<std::vector<char>>& written, const std::vector<std::vector<double>>& values) const
	{
		MMatrix mDelta = MMatrix::identity;
		if (plug.kind == PlugState::Kind::kSocket)
		{
			mDelta = socketMotion(plug.socket, plug.mParentRest);
		}
		else if (plug.kind == PlugState::Kind::kConstraint)
		{
			mDelta = constraintDelta(plug.constraint, written, values);
		}

		// The fixup runs forward too, between the constraint and the push out, as the chain does.
		if (plug.fixup.solver >= 0)
		{
			mDelta = RigFixupNode::computeDelta(fixupMatrix(plug.fixup), plug.fixup.mChildRest, mDelta);
		}

		// The push out runs forward, after the constraint, with the capsule where the source's joint is.
		const PushOutState& pushOut = plug.pushOut;
		if (!pushOut.present || pushOut.clipJoint < 0)
		{
			return mDelta;
		}
		return RigPushOutNode::computeDelta(pushOut.capsule, pushOut.mOffset * clipWorlds[static_cast<std::size_t>(pushOut.clipJoint)],
			pushOut.settings, pushOut.mChildRest, mDelta);
	}

	// What a space-switch constraint makes of its drivers' motion this frame.
	MMatrix Solver::constraintDelta(const ConstraintState& constraint, const std::vector<std::vector<char>>& written, const std::vector<std::vector<double>>& values) const
	{
		// Each weight is the sidecar's value for its channel when the sidecar has one, and what the scene holds otherwise, so a
		// channel the sidecar leaves out keeps the weight the rig is at.
		std::vector<double> weights;
		double weightSum = 0.0;
		for (const auto& [index, driver] : constraint.drivers)
		{
			double weight = driver.weight;
			if (driver.hostControl >= 0 && driver.weightChannel >= 0 && written[driver.hostControl][driver.weightChannel])
			{
				weight = values[driver.hostControl][driver.weightChannel];
			}
			weight = std::clamp(weight, 0.0, 1.0);
			weights.push_back(weight);
			weightSum += weight;
		}

		ConstraintBlend blend(constraint.type, constraint.mChildRest, socketMotion(constraint.parent, constraint.mParentRest), weightSum);
		std::size_t position = 0;
		for (const auto& [index, driver] : constraint.drivers)
		{
			if (weights[position] > 0.0)
			{
				blend.add(socketMotion(driver.socket, driver.mRest), weights[position]);
			}
			++position;
		}
		return blend.result();
	}

	MStatus Solver::solveFrame(const JointPose& pose, const PoseMap& sidecar, PoseMap& outPose)
	{
		const std::vector<MMatrix> clipWorlds = composeWorlds(fClipParents, pose);

		// Every control starts at rest for its transform and keeps nothing else, then the sidecar overlays it.
		std::vector<std::vector<double>> values(fControls.size());
		std::vector<std::vector<char>> written(fControls.size());
		std::vector<std::vector<char>> isDerived(fControls.size());
		std::vector<std::vector<char>> isSupplied(fControls.size());
		for (std::size_t c = 0; c < fControls.size(); ++c)
		{
			const ControlState& control = fControls[c];
			values[c].resize(control.channels.size());
			written[c].assign(control.channels.size(), 0);
			isDerived[c].assign(control.channels.size(), 0);
			isSupplied[c].assign(control.channels.size(), 0);
			for (std::size_t i = 0; i < control.channels.size(); ++i)
			{
				values[c][i] = control.channels[i].rest;
				written[c][i] = control.channels[i].transformIndex >= 0 ? 1 : 0;
			}

			const PoseChannels* pChannels = findSidecar(sidecar, control.markup);
			if (pChannels == nullptr)
			{
				continue;
			}
			for (const auto& [name, value] : *pChannels)
			{
				const auto it = std::find_if(control.channels.begin(), control.channels.end(), [&name](const RigPoseScene::Channel& channel)
				{
					return channel.info.name == name;
				});
				if (it == control.channels.end())
				{
					fWarnings.insert(control.label + " has no writable channel " + name + ", so the sidecar's value is skipped.");
					continue;
				}
				const std::size_t i = static_cast<std::size_t>(it - control.channels.begin());
				values[c][i] = RigPoseScene::fromUiUnits(*it, value);
				written[c][i] = 1;
				isSupplied[c][i] = 1;
			}
		}

		// The module that feeds each TwoBoneIk's ikTarget (a foot), by the TwoBoneIk's index.
		std::vector<int> ikTargetFeeder(fModules.size(), -1);
		for (std::size_t f = 0; f < fModules.size(); ++f)
		{
			if (fModules[f].ikTargetOf >= 0)
			{
				ikTargetFeeder[fModules[f].ikTargetOf] = static_cast<int>(f);
			}
		}

		for (const int m : fOrder)
		{
			ModuleState& module = fModules[m];
			const std::size_t slotCount = module.context.controlRestWorld.size();
			ModuleInverseInput input = makeInput(module, clipWorlds, written, values, isSupplied, true);
			// The pre-pass: the module that feeds this TwoBoneIk's ikTarget is solved first, from the joints, the channels and the space the
			// TwoBoneIk's handle hangs in (solved by now: it is the TwoBoneIk's parent's), for the motion F the handle must undo. Its parents are not
			// solved yet, and it reads none. The sweep runs it again in its own place, after the TwoBoneIk, and it gives the same answer.
			if (ikTargetFeeder[m] >= 0)
			{
				const ModuleState& feeder = fModules[ikTargetFeeder[m]];
				input.ikTargetMotion = feeder.inverse(feeder.context, makeInput(feeder, clipWorlds, written, values, isSupplied, false)).ikTargetMotion;
			}

			if (module.endFollowSource.module >= 0 && !input.endFollowJointWorld.has_value())
			{
				fWarnings.insert(module.name + ": the source lacks the joint of its end follow, so the end takes no follow and its control holds the twist.");
			}
			if (module.ikStartSource.module >= 0 && !input.ikStartJointWorld.has_value())
			{
				fWarnings.insert(module.name + ": the source lacks the joint of its ik start, so the first ik control follows the start's parent.");
			}
			const ModuleInverseResult result = module.inverse(module.context, input);
			for (const std::string& warning : result.warnings)
			{
				fWarnings.insert(module.name + ": " + warning);
			}
			if (!result.solved && module.missingJoints.empty())
			{
				fWarnings.insert(module.name + ": " + result.reason);
			}

			module.socketWorld = result.socketWorld;
			for (std::size_t slot = 0; slot < slotCount && slot < result.controlLocal.size(); ++slot)
			{
				const int control = module.controlOfSlot[slot];
				if (control >= 0 && result.controlLocal[slot].has_value())
				{
					applyLocal(fControls[control], *result.controlLocal[slot], values[control], written[control], isDerived[control], fWarnings);
				}
			}
			// The scalar channels the joints gave (a foot's footRoll, bank and toeTap).
			for (std::size_t k = 0; k < result.channels.size() && k < module.channelAt.size(); ++k)
			{
				const auto [control, channel] = module.channelAt[k];
				if (control >= 0 && result.channels[k].has_value())
				{
					values[control][channel] = *result.channels[k];
					written[control][channel] = 1;
					isDerived[control][channel] = 1;
				}
			}
		}

		for (std::size_t c = 0; c < fControls.size(); ++c)
		{
			const ControlState& control = fControls[c];
			PoseChannels channels;
			for (std::size_t i = 0; i < control.channels.size(); ++i)
			{
				if (isDerived[c][i])
				{
					fDerived[control.markup.side][control.markup.usage].insert(control.channels[i].info.name);
				}
				else if (isSupplied[c][i])
				{
					fSupplied[control.markup.side][control.markup.usage].insert(control.channels[i].info.name);
				}
				if (written[c][i])
				{
					channels.emplace_back(control.channels[i].info.name, RigPoseScene::toUiUnits(control.channels[i], values[c][i]));
				}
			}
			outPose[control.markup.side][control.markup.usage] = channels;
		}
		return MStatus::kSuccess;
	}

	RigInverse::ChannelOrigins Solver::getOrigins() const
	{
		// A channel is supplied only when the joints gave it on no frame.
		RigInverse::ChannelOrigins origins;
		origins.derived = fDerived;
		for (const auto& [side, usages] : fSupplied)
		{
			for (const auto& [usage, channels] : usages)
			{
				for (const std::string& channel : channels)
				{
					const auto itSide = fDerived.find(side);
					bool isDerived = false;
					if (itSide != fDerived.end())
					{
						const auto itUsage = itSide->second.find(usage);
						isDerived = itUsage != itSide->second.end() && itUsage->second.count(channel) > 0;
					}
					if (!isDerived)
					{
						origins.supplied[side][usage].insert(channel);
					}
				}
			}
		}
		return origins;
	}

	void Solver::showWarnings() const
	{
		for (const std::string& warning : fWarnings)
		{
			MGlobal::displayWarning(warning.c_str());
		}
		fWarnings.clear();
	}
}

MStatus RigInverse::solve(
	const MObject& oRigRoot,
	const JointClip& clip,
	const std::vector<PoseMap>& sidecars,
	std::vector<PoseMap>& outPoses,
	ChannelOrigins* pOutOrigins)
{
	outPoses.clear();
	if (sidecars.size() != clip.poses.size())
	{
		MGlobal::displayError("The solve needs one sidecar entry for every JointPose.");
		return MStatus::kFailure;
	}

	Solver solver;
	MStatus status = solver.read(oRigRoot, clip);
	if (!status)
	{
		return status;
	}

	std::vector<PoseMap> poses(clip.poses.size());
	for (std::size_t p = 0; p < clip.poses.size(); ++p)
	{
		status = solver.solveFrame(clip.poses[p], sidecars[p], poses[p]);
		if (!status)
		{
			return status;
		}
	}

	solver.showWarnings();
	outPoses = std::move(poses);
	if (pOutOrigins != nullptr)
	{
		*pOutOrigins = solver.getOrigins();
	}
	return MStatus::kSuccess;
}
