#include "maya/shared/RibbonSolve.h"
#include "core/Constants.h"
#include "maya/nodes/Constraints.h"
#include "maya/shared/Utilities.h"

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

#include <maya/MAngle.h>
#include <maya/MArrayDataHandle.h>
#include <maya/MFnMatrixAttribute.h>
#include <maya/MFnNumericAttribute.h>
#include <maya/MPlug.h>
#include <maya/MPxNode.h>
#include <maya/MTransformationMatrix.h>
#include <maya/MVector.h>

namespace
{
	// The fk chain's slot overrides. The core composes the chain in the rest world and the start's parent motion carries it afterwards, while
	// a driver's motion is a world motion, so the hook works in world terms and converts at both ends: the chain's own parent motion (the
	// natural one) is taken out to the world with the start's motion, blended with the drivers as an FkChain control's is, and brought back.
	// A control with no driver gets the chain's own matrix back untouched, so an unconstrained fk control computes what it did.
	class FkSlotHook : public RibbonMath::FkParentHook
	{
	public:
		FkSlotHook(const std::vector<SlotDriverInput>& drivers, unsigned int fkFirst, int fkCount, const MMatrix& mStartDelta)
			: m_drivers(drivers)
			, m_fkFirst(fkFirst)
			, m_startDelta(mStartDelta)
			, m_startInverse(mStartDelta.inverse())
			, m_followsOwn(SlotOverrideSolve::usesInternal(drivers))
		{
			m_solvedMotion.assign(fkFirst + static_cast<unsigned int>(fkCount), MMatrix::identity);
		}

		RibbonMath::Mat4 fkOPM(int k, const RibbonMath::Mat4& rest, const RibbonMath::Mat4& natural) override
		{
			const unsigned int slot = m_fkFirst + static_cast<unsigned int>(k);
			if (!hasDriver(slot))
			{
				return natural;
			}
			const MMatrix mRest = MathUtils::toMMatrix(rest);
			const MMatrix mNaturalDelta = mRest.inverse() * MathUtils::toMMatrix(natural) * m_startDelta;
			if (m_followsOwn)
			{
				SlotOverrideSolve::setInternalMotion(m_drivers, slot, m_solvedMotion);
			}
			const MMatrix mDelta = SlotOverrideSolve::apply(m_drivers, slot, mRest, mNaturalDelta);
			return MathUtils::toMat4(mRest * mDelta * m_startInverse);
		}

		void solved(int k, const RibbonMath::Mat4& rest, const RibbonMath::Mat4& world) override
		{
			if (m_followsOwn)
			{
				m_solvedMotion[m_fkFirst + static_cast<unsigned int>(k)] = MathUtils::computeDeltaFromRest(MathUtils::toMMatrix(rest), MathUtils::toMMatrix(world)) * m_startDelta;
			}
		}

	private:
		bool hasDriver(unsigned int slot) const
		{
			return std::any_of(m_drivers.begin(), m_drivers.end(), [slot](const SlotDriverInput& driver)
			{
				return driver.slot == slot && driver.weight > 0.0;
			});
		}

		std::vector<SlotDriverInput> m_drivers;   // a copy: an own-module driver's motion is filled in as the chain is solved
		unsigned int m_fkFirst;
		MMatrix m_startDelta;
		MMatrix m_startInverse;
		bool m_followsOwn;
		std::vector<MMatrix> m_solvedMotion;   // by catalog entry, so entry fkFirst + k is fk control k's
	};

	// The curve is solved in the rest world, where the start and end sit at their rests, and the start's parent motion carries
	// the result. The end follows its own parent's motion, so a socket from another module can drive it (section 3.4).
	RibbonMath::Input makeInput(
		const RibbonMath::Setup& setup,
		const MMatrix* mRest,
		const MMatrix* mLocal,
		const MMatrix& mStartDelta,
		const MMatrix& mEndDelta,
		const MMatrix* pAnchorWorld,
		const RibbonSolve::EndFollow* pFollow,
		const RibbonSolve::IkStart* pIkStart,
		RibbonMath::FkParentHook* pFkHook)
	{
		const int controlCount = setup.controlCount;
		RibbonMath::Input input;
		for (int j = 0; j < controlCount; ++j)
		{
			input.local[j] = MathUtils::toMat4(mLocal[j]);
		}
		input.startOPM = MathUtils::toMat4(mRest[0]);
		// With an fk chain the whole ribbon rides the start's parent and the end rides the chain, so the end has no motion of its own.
		const int fkFirst = controlCount + setup.bindCount;
		for (int k = 0; k < setup.fkCount; ++k)
		{
			if (pAnchorWorld != nullptr)
			{
				input.fkWorld[k] = MathUtils::toMat4(pAnchorWorld[k]);
			}
			else
			{
				input.fkLocal[k] = MathUtils::toMat4(mLocal[fkFirst + k]);
			}
		}
		// The plug deltas are motions in world axes (endOPM = endRest * motion), so the end's twist about its own X is read from the
		// motion in the end control's frame: rest rotation * delta * rest rotation^-1.
		const MMatrix mEndMotion = setup.fkCount > 0 ? MMatrix::identity : mEndDelta * mStartDelta.inverse();
		const MMatrix mEndRestRotation = MTransformationMatrix(mRest[controlCount - 1]).asRotateMatrix();
		input.endDelta = MathUtils::toMat4(mEndRestRotation * mEndMotion * mEndRestRotation.inverse());
		input.endOPM = MathUtils::toMat4(mRest[controlCount - 1] * mEndMotion);
		if (pFollow != nullptr)
		{
			// The ribbon is solved in the space the start's parent motion carries it out of, so the follow comes into that space too.
			input.hasFollow = true;
			input.followWorld = MathUtils::toMat4(pFollow->mWorld * mStartDelta.inverse());
			input.followRestWorld = MathUtils::toMat4(pFollow->mRestWorld);
		}
		if (pIkStart != nullptr)
		{
			// The source's motion since rest, taken out of the start's motion (the solve's last step puts the start's back), so the first ik
			// control ends on its own parent's motion instead. The identity when the source is the start's own parent.
			input.hasIkStart = true;
			input.ikStartMotion = MathUtils::toMat4(pIkStart->mRestWorld.inverse() * pIkStart->mWorld * mStartDelta.inverse());
		}
		input.pFkHook = pFkHook;
		return input;
	}

	// The first and last ik control's socket: its world moved by how far the first and last bind joint sit from where the ribbon puts them
	// at a stretch of 1, so a child hung on it follows the joint. The shift is in the solve's space, before the start's delta.
	void setEndSockets(const RibbonMath::Setup& setup, const RibbonMath::Output& output, const MMatrix* mLocal, const MMatrix& mStartDelta, RibbonSolve::Result& outSolve)
	{
		const int last = setup.controlCount - 1;
		const int controls[2]{ 0, last };
		const VectorMath::Vec3 shifts[2]{ output.startJointShift, output.endJointShift };
		for (int k = 0; k < 2; ++k)
		{
			const int j = controls[k];
			MMatrix mShift = MMatrix::identity;
			mShift[3][0] = shifts[k].x;
			mShift[3][1] = shifts[k].y;
			mShift[3][2] = shifts[k].z;
			outSolve.mSocketWorld[j] = mLocal[j] * MathUtils::toMMatrix(output.controlOPM[j]) * mShift * mStartDelta;
		}
	}
}

bool RibbonSolve::isBlindSlot(unsigned int slot, unsigned int controlCount, unsigned int slotCount, unsigned int fkCount)
{
	return fkCount > 0 && (slot == 0 || slot + 1 == controlCount || (slot >= slotCount - fkCount && slot < slotCount));
}

void RibbonSolve::evaluateEnds(
	const RibbonMath::Setup& setup,
	const RibbonMath::Params& params,
	const MMatrix* mRest,
	const MMatrix* mLocal,
	const MMatrix& mStartDelta,
	Result& outSolve,
	const IkStart* pIkStart,
	const std::vector<SlotDriverInput>* pSlotDrivers)
{
	const bool hasDrivers = pSlotDrivers != nullptr && !pSlotDrivers->empty() && setup.fkCount > 0;
	std::optional<FkSlotHook> hook;   // built only when there are drivers, so the usual evaluation allocates nothing for it
	if (hasDrivers)
	{
		hook.emplace(*pSlotDrivers, static_cast<unsigned int>(setup.controlCount + setup.bindCount), setup.fkCount, mStartDelta);
	}
	const RibbonMath::Input input = makeInput(setup, mRest, mLocal, mStartDelta, MMatrix::identity, nullptr, nullptr, pIkStart, hasDrivers ? &*hook : nullptr);
	RibbonMath::Output output;
	RibbonMath::evaluateEnds(setup, params, input, output);

	const int controlCount = setup.controlCount;
	for (const int j : { 0, controlCount - 1 })
	{
		outSolve.mControlOPM[j] = MathUtils::toMMatrix(output.controlOPM[j]) * mStartDelta;
		outSolve.mWorld[j] = mLocal[j] * outSolve.mControlOPM[j];
	}
	setEndSockets(setup, output, mLocal, mStartDelta, outSolve);
	const int fkFirst = controlCount + setup.bindCount;
	for (int k = 0; k < setup.fkCount; ++k)
	{
		const unsigned int slot = static_cast<unsigned int>(fkFirst + k);
		outSolve.mControlOPM[slot] = MathUtils::toMMatrix(output.fkOPM[k]) * mStartDelta;
		outSolve.mWorld[slot] = mLocal[slot] * outSolve.mControlOPM[slot];
		outSolve.mSocketWorld[slot] = outSolve.mWorld[slot];
	}
}

void RibbonSolve::evaluate(
	const RibbonMath::Setup& setup,
	const RibbonMath::Params& params,
	const MMatrix* mRest,
	const MMatrix* mLocal,
	const MMatrix& mStartDelta,
	const MMatrix& mEndDelta,
	Result& outSolve,
	const MMatrix* pAnchorWorld,
	const EndFollow* pFollow,
	const IkStart* pIkStart,
	const std::vector<SlotDriverInput>* pSlotDrivers)
{
	const int controlCount = setup.controlCount;
	const int fkFirst = controlCount + setup.bindCount;
	const bool hasDrivers = pSlotDrivers != nullptr && !pSlotDrivers->empty() && setup.fkCount > 0 && pAnchorWorld == nullptr;
	std::optional<FkSlotHook> hook;
	if (hasDrivers)
	{
		hook.emplace(*pSlotDrivers, static_cast<unsigned int>(fkFirst), setup.fkCount, mStartDelta);
	}
	const RibbonMath::Input input = makeInput(setup, mRest, mLocal, mStartDelta, mEndDelta, pAnchorWorld, pFollow, pIkStart, hasDrivers ? &*hook : nullptr);

	RibbonMath::Output output;
	RibbonMath::evaluate(setup, params, input, output);

	for (int j = 0; j < controlCount; ++j)
	{
		outSolve.mControlOPM[j] = MathUtils::toMMatrix(output.controlOPM[j]) * mStartDelta;
		outSolve.mWorld[j] = mLocal[j] * outSolve.mControlOPM[j];
	}
	for (int i = 0; i < setup.bindCount; ++i)
	{
		const unsigned int slot = static_cast<unsigned int>(controlCount + i);
		outSolve.mControlOPM[slot] = MathUtils::toMMatrix(output.bindOPM[i]) * mStartDelta;
		outSolve.mWorld[slot] = mLocal[slot] * outSolve.mControlOPM[slot];
		outSolve.mSocketWorld[slot] = outSolve.mWorld[slot];
	}
	for (int j = 0; j < controlCount; ++j)
	{
		outSolve.mSocketWorld[j] = outSolve.mWorld[j];
	}
	if (pAnchorWorld != nullptr)
	{
		return;   // an anchored ribbon's ends are its anchors, so its controls keep their own sockets
	}
	setEndSockets(setup, output, mLocal, mStartDelta, outSolve);
	for (int k = 0; k < setup.fkCount; ++k)
	{
		const unsigned int slot = static_cast<unsigned int>(fkFirst + k);
		outSolve.mControlOPM[slot] = MathUtils::toMMatrix(output.fkOPM[k]) * mStartDelta;
		outSolve.mWorld[slot] = mLocal[slot] * outSolve.mControlOPM[slot];
		outSolve.mSocketWorld[slot] = outSolve.mWorld[slot];
	}
}

const std::array<RibbonSolve::ChannelSpec, RibbonChannel::Count>& RibbonSolve::channelSpecs()
{
	static const std::array<ChannelSpec, RibbonChannel::Count> specs =
	{
		ChannelSpec{ RigAttr::StartTwist, 0.0, 0.0, 0.0, true, true },
		ChannelSpec{ RigAttr::EndTwist, 0.0, 0.0, 0.0, true, true },
		ChannelSpec{ RigAttr::SineAmplitude, 0.0, -5.0, 5.0, false, false },
		ChannelSpec{ RigAttr::SineFrequency, 1.0, 0.0, 20.0, false, false },
		ChannelSpec{ RigAttr::SinePhase, 0.0, -20.0, 20.0, false, false },
		ChannelSpec{ RigAttr::SineOrient, 0.0, 0.0, 0.0, true, true },
		ChannelSpec{ RigAttr::SineStartFalloff, 0.2, 0.0, 1.0, false, false },
		ChannelSpec{ RigAttr::SineEndFalloff, 0.2, 0.0, 1.0, false, false },
		ChannelSpec{ RigAttr::StartAimBlend, 0.0, 0.0, 1.0, false, false },
		ChannelSpec{ RigAttr::EndAimBlend, 0.0, 0.0, 1.0, false, false },
		ChannelSpec{ RigAttr::BendRoundness, 1.0, 0.0, 2.0, false, false },
		ChannelSpec{ RigAttr::VolumePreserve, 0.0, 0.0, 1.0, false, false },
		ChannelSpec{ RigAttr::ScaleStart, 1.0, 0.0, 1.0, false, false },
		ChannelSpec{ RigAttr::ScaleMid, 1.0, 0.0, 1.0, false, false },
		ChannelSpec{ RigAttr::ScaleEnd, 1.0, 0.0, 1.0, false, false },
		ChannelSpec{ RigAttr::BendSoftness, 0.0, 0.0, 1.0, false, false },
		ChannelSpec{ RigAttr::RibbonStretch, 1.0, 0.0, 1.0, false, false }
	};
	return specs;
}

bool RibbonSolve::hasChannel(unsigned int k, bool anchored)
{
	if (anchored)
	{
		return k != RibbonChannel::StartAimBlend && k != RibbonChannel::EndAimBlend && k != RibbonChannel::BendRoundness;
	}
	return k != RibbonChannel::BendSoftness;
}

void RibbonSolve::anchorFrames(const MMatrix* mRest, const MMatrix* mWorld, short startRotation, short endRotation, MMatrix* outFrames)
{
	constexpr int SwingType{ ConstraintTypes::indexOf(ConstraintTypes::Swing) };
	constexpr int TwistType{ ConstraintTypes::indexOf(ConstraintTypes::Twist) };
	if (startRotation == AnchorRotation::Swing)
	{
		const MMatrix mDelta = MathUtils::computeDeltaFromRest(mRest[0], mWorld[0]);
		outFrames[0] = mRest[0] * RigConstraintNode::computeDelta(SwingType, mRest[0], mDelta, mDelta);
	}
	else
	{
		outFrames[0] = mWorld[0];
	}
	outFrames[1] = mWorld[1];
	if (endRotation == AnchorRotation::Twist)
	{
		// The Twist constraint keeps the parent's position, but the curve's end sits on the end anchor, so the position is put back.
		MTransformationMatrix tEnd(mRest[2] * RigConstraintNode::computeDelta(
			TwistType, mRest[2], MathUtils::computeDeltaFromRest(mRest[1], mWorld[1]), MathUtils::computeDeltaFromRest(mRest[2], mWorld[2])));
		tEnd.setTranslation(MTransformationMatrix(mWorld[2]).getTranslation(MSpace::kTransform), MSpace::kTransform);
		outFrames[2] = tEnd.asMatrix();
	}
	else
	{
		outFrames[2] = mWorld[2];
	}
}

void RibbonSolve::scaleAnchoredAxes(const RibbonMath::Setup& setup, const MMatrix* mLocal, double scale, Result& result)
{
	const int slotCount = setup.controlCount + setup.bindCount;
	for (int slot = 0; slot < slotCount; ++slot)
	{
		result.mControlOPM[slot] = MathUtils::scaleAxes(result.mControlOPM[slot], scale);
		result.mWorld[slot] = mLocal[slot] * result.mControlOPM[slot];
		result.mSocketWorld[slot] = result.mWorld[slot];
	}
}

bool RibbonSolve::setAnchors(RibbonMath::Setup& setup, const MMatrix* mAnchorRest)
{
	setup.fkAnchors = true;
	for (unsigned int k = 0; k < AnchorCount; ++k)
	{
		setup.fkRest[k] = MathUtils::toMat4(mAnchorRest[k]);
	}
	if (!RibbonMath::fkKnots(setup.fkRest, static_cast<int>(AnchorCount), setup.fkKnotU))
	{
		return false;
	}
	RibbonMath::markAnchorCorners(setup);
	return true;
}

void RibbonSolve::readChannels(MDataBlock& data, const MObject* attrs, const ChannelSpec* specs, unsigned int count, double* outValues)
{
	for (unsigned int k = 0; k < count; ++k)
	{
		MDataHandle hChannel = data.inputValue(attrs[k]);
		outValues[k] = specs[k].isAngle ? hChannel.asAngle().asRadians() : hChannel.asDouble();
	}
}

RibbonMath::Params RibbonSolve::paramsFromChannels(const double* values)
{
	RibbonMath::Params params;
	params.startTwist = values[RibbonChannel::StartTwist];
	params.endTwist = values[RibbonChannel::EndTwist];
	params.sineAmplitude = values[RibbonChannel::SineAmplitude];
	params.sineFrequency = values[RibbonChannel::SineFrequency];
	params.sinePhase = values[RibbonChannel::SinePhase];
	params.sineOrient = values[RibbonChannel::SineOrient];
	params.sineStartFalloff = values[RibbonChannel::SineStartFalloff];
	params.sineEndFalloff = values[RibbonChannel::SineEndFalloff];
	params.startAimBlend = values[RibbonChannel::StartAimBlend];
	params.endAimBlend = values[RibbonChannel::EndAimBlend];
	params.bendRoundness = values[RibbonChannel::BendRoundness];
	params.volumePreserve = values[RibbonChannel::VolumePreserve];
	params.scaleStart = values[RibbonChannel::ScaleStart];
	params.scaleMid = values[RibbonChannel::ScaleMid];
	params.scaleEnd = values[RibbonChannel::ScaleEnd];
	params.cornerSoftness = values[RibbonChannel::BendSoftness];
	params.stretch = values[RibbonChannel::Stretch];
	return params;
}

MStatus RibbonSolve::createRestAttributes(const RestAttrs& attrs)
{
	MStatus status;
	MFnNumericAttribute nAttr;
	MFnMatrixAttribute mAttr;

	attrs.ikControlCount = nAttr.create(RigAttr::IkControlCount, RigAttr::IkControlCount, MFnNumericData::kInt, 0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(nAttr.setStorable(true));
	CHECK_MSTATUS_AND_RETURN_IT(MPxNode::addAttribute(attrs.ikControlCount));

	for (const auto& [pAttr, name] : { std::pair<MObject*, const char*>{ &attrs.knotU, RigAttr::KnotU }, { &attrs.bindU, RigAttr::BindU },
		{ &attrs.fkRollRest, RigAttr::FkRollRest }, { &attrs.fkRollRestIn, RigAttr::FkRollRestIn }, { &attrs.bindRestArc, RigAttr::BindRestArc } })
	{
		*pAttr = nAttr.create(name, name, MFnNumericData::kDouble, 0.0, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		CHECK_MSTATUS_AND_RETURN_IT(nAttr.setArray(true));
		CHECK_MSTATUS_AND_RETURN_IT(nAttr.setStorable(true));
		CHECK_MSTATUS_AND_RETURN_IT(MPxNode::addAttribute(*pAttr));
	}

	// Its default is 1 (all of the roll), so a scene file keeps only the shares a twistRamp changed.
	attrs.fkRollShare = nAttr.create(RigAttr::FkRollShare, RigAttr::FkRollShare, MFnNumericData::kDouble, 1.0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(nAttr.setArray(true));
	CHECK_MSTATUS_AND_RETURN_IT(nAttr.setStorable(true));
	CHECK_MSTATUS_AND_RETURN_IT(MPxNode::addAttribute(attrs.fkRollShare));

	attrs.restLength = nAttr.create(RigAttr::RestLength, RigAttr::RestLength, MFnNumericData::kDouble, 1.0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(nAttr.setStorable(true));
	CHECK_MSTATUS_AND_RETURN_IT(MPxNode::addAttribute(attrs.restLength));

	attrs.chainSign = nAttr.create(RigAttr::ChainSign, RigAttr::ChainSign, MFnNumericData::kDouble, 1.0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	CHECK_MSTATUS_AND_RETURN_IT(nAttr.setStorable(true));
	CHECK_MSTATUS_AND_RETURN_IT(MPxNode::addAttribute(attrs.chainSign));

	for (const auto& [pAttr, name] : { std::pair<MObject*, const char*>{ &attrs.restUp, RigAttr::RestUp }, { &attrs.restTangent, RigAttr::RestTangent } })
	{
		*pAttr = nAttr.create(name, name, MFnNumericData::k3Double, 0.0, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		CHECK_MSTATUS_AND_RETURN_IT(nAttr.setStorable(true));
		CHECK_MSTATUS_AND_RETURN_IT(MPxNode::addAttribute(*pAttr));
	}

	for (const auto& [pAttr, name] : { std::pair<MObject*, const char*>{ &attrs.ikRestOffset, RigAttr::IkRestOffset }, { &attrs.bindRestOffset, RigAttr::BindRestOffset } })
	{
		*pAttr = mAttr.create(name, name, MFnMatrixAttribute::kDouble, &status);
		CHECK_MSTATUS_AND_RETURN_IT(status);
		CHECK_MSTATUS_AND_RETURN_IT(mAttr.setArray(true));
		CHECK_MSTATUS_AND_RETURN_IT(mAttr.setStorable(true));
		CHECK_MSTATUS_AND_RETURN_IT(MPxNode::addAttribute(*pAttr));
	}
	return MStatus::kSuccess;
}

void RibbonSolve::readSetup(MDataBlock& data, const RestAttrs& attrs, int controlCount, int bindCount, int fkCount, RibbonMath::Setup& setup)
{
	setup.controlCount = controlCount;
	setup.bindCount = bindCount;
	setup.fkCount = fkCount;
	setup.restLength = data.inputValue(attrs.restLength).asDouble();
	setup.chainSign = data.inputValue(attrs.chainSign).asDouble();
	{
		const MVector vUp = data.inputValue(attrs.restUp).asVector();
		const MVector vTangent = data.inputValue(attrs.restTangent).asVector();
		setup.restUp = { vUp.x, vUp.y, vUp.z };
		setup.restTangent = { vTangent.x, vTangent.y, vTangent.z };
	}
	MStatus knotStatus;
	MStatus bindUStatus;
	MStatus ikOffsetStatus;
	MStatus bindOffsetStatus;
	MArrayDataHandle hKnotU = data.inputArrayValue(attrs.knotU, &knotStatus);
	MArrayDataHandle hBindU = data.inputArrayValue(attrs.bindU, &bindUStatus);
	MStatus bindArcStatus;
	MArrayDataHandle hBindArc = data.inputArrayValue(attrs.bindRestArc, &bindArcStatus);
	MArrayDataHandle hIkOffset = data.inputArrayValue(attrs.ikRestOffset, &ikOffsetStatus);
	MArrayDataHandle hBindOffset = data.inputArrayValue(attrs.bindRestOffset, &bindOffsetStatus);
	for (int j = 0; j < controlCount; ++j)
	{
		if (knotStatus && hKnotU.jumpToElement(j))
		{
			setup.knotU[j] = hKnotU.inputValue().asDouble();
		}
		if (ikOffsetStatus && hIkOffset.jumpToElement(j))
		{
			setup.ikOffset[j] = MathUtils::toMat4(hIkOffset.inputValue().asMatrix());
		}
	}
	for (int i = 0; i < bindCount; ++i)
	{
		if (bindUStatus && hBindU.jumpToElement(i))
		{
			setup.bindU[i] = hBindU.inputValue().asDouble();
		}
		if (bindArcStatus && hBindArc.jumpToElement(i))
		{
			setup.bindRestArc[i] = hBindArc.inputValue().asDouble();
		}
		if (bindOffsetStatus && hBindOffset.jumpToElement(i))
		{
			setup.bindOffset[i] = MathUtils::toMat4(hBindOffset.inputValue().asMatrix());
		}
	}
	if (fkCount > 0)
	{
		MStatus shareStatus;
		MArrayDataHandle hShare = data.inputArrayValue(attrs.fkRollShare, &shareStatus);
		for (int j = 0; j < controlCount; ++j)
		{
			if (shareStatus && hShare.jumpToElement(j))
			{
				setup.fkRollShare[j] = hShare.inputValue().asDouble();
			}
		}
		MStatus rollStatus;
		MStatus rollInStatus;
		MArrayDataHandle hRoll = data.inputArrayValue(attrs.fkRollRest, &rollStatus);
		MArrayDataHandle hRollIn = data.inputArrayValue(attrs.fkRollRestIn, &rollInStatus);
		for (int k = 0; k < fkCount; ++k)
		{
			if (rollStatus && hRoll.jumpToElement(k))
			{
				setup.fkRollRest[k] = hRoll.inputValue().asDouble();
			}
			if (rollInStatus && hRollIn.jumpToElement(k))
			{
				setup.fkRollRestIn[k] = hRollIn.inputValue().asDouble();
			}
		}
	}
}

void RibbonSolve::applyStoredShares(const std::vector<double>& shares, RibbonMath::Setup& setup)
{
	const std::size_t count = std::min<std::size_t>(shares.size(), RibbonMath::MaxControls);
	for (std::size_t j = 0; j < count; ++j)
	{
		setup.fkRollShare[j] = shares[j];
	}
}

void RibbonSolve::writeRestData(const MObject& oModule, const RestAttrs& attrs, const RibbonMath::Setup& setup, MDagModifier& dagMod)
{
	dagMod.newPlugValueInt(MPlug(oModule, attrs.ikControlCount), setup.controlCount);
	for (int j = 0; j < setup.controlCount; ++j)
	{
		dagMod.newPlugValueDouble(MPlug(oModule, attrs.knotU).elementByLogicalIndex(j), setup.knotU[j]);
		MPlug pOffset = MPlug(oModule, attrs.ikRestOffset).elementByLogicalIndex(j);
		DagUtils::setMatrixPlug(pOffset, MathUtils::toMMatrix(setup.ikOffset[j]), dagMod);
	}
	for (int i = 0; i < setup.bindCount; ++i)
	{
		dagMod.newPlugValueDouble(MPlug(oModule, attrs.bindU).elementByLogicalIndex(i), setup.bindU[i]);
		dagMod.newPlugValueDouble(MPlug(oModule, attrs.bindRestArc).elementByLogicalIndex(i), setup.bindRestArc[i]);
		MPlug pOffset = MPlug(oModule, attrs.bindRestOffset).elementByLogicalIndex(i);
		DagUtils::setMatrixPlug(pOffset, MathUtils::toMMatrix(setup.bindOffset[i]), dagMod);
	}
	if (setup.fkCount > 0)
	{
		for (int j = 0; j < setup.controlCount; ++j)
		{
			dagMod.newPlugValueDouble(MPlug(oModule, attrs.fkRollShare).elementByLogicalIndex(j), setup.fkRollShare[j]);
		}
	}
	for (int k = 0; k < setup.fkCount; ++k)
	{
		dagMod.newPlugValueDouble(MPlug(oModule, attrs.fkRollRest).elementByLogicalIndex(k), setup.fkRollRest[k]);
		dagMod.newPlugValueDouble(MPlug(oModule, attrs.fkRollRestIn).elementByLogicalIndex(k), setup.fkRollRestIn[k]);
	}
	dagMod.newPlugValueDouble(MPlug(oModule, attrs.restLength), setup.restLength);
	dagMod.newPlugValueDouble(MPlug(oModule, attrs.chainSign), setup.chainSign);
	for (const auto& [oAttr, vValue] : { std::pair<const MObject&, RibbonMath::Vec3>{ attrs.restUp, setup.restUp }, { attrs.restTangent, setup.restTangent } })
	{
		MPlug pVector(oModule, oAttr);
		dagMod.newPlugValueDouble(pVector.child(0), vValue.x);
		dagMod.newPlugValueDouble(pVector.child(1), vValue.y);
		dagMod.newPlugValueDouble(pVector.child(2), vValue.z);
	}
}
