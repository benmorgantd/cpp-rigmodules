#include "maya/shared/SlotOverrideSolve.h"
#include "core/Constants.h"
#include "maya/nodes/Constraints.h"
#include "maya/shared/Utilities.h"

#include <algorithm>

#include <maya/MArrayDataHandle.h>
#include <maya/MDataHandle.h>
#include <maya/MFnCompoundAttribute.h>
#include <maya/MFnMatrixAttribute.h>
#include <maya/MFnNumericAttribute.h>
#include <maya/MFnTypedAttribute.h>

MStatus SlotOverrideSolve::createAttributes(SlotOverrideAttrs& attrs)
{
	MStatus status;
	MFnMatrixAttribute mAttr;
	MFnTypedAttribute tAttr;
	MFnNumericAttribute nAttr;
	MFnCompoundAttribute cAttr;

	attrs.slot = nAttr.create(SlotDriverAttr::Slot, SlotDriverAttr::Slot, MFnNumericData::kInt, 0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	nAttr.setStorable(true);

	attrs.type = nAttr.create(SlotDriverAttr::Type, SlotDriverAttr::Type, MFnNumericData::kShort, 0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	nAttr.setStorable(true);

	attrs.matrix = mAttr.create(SlotDriverAttr::Matrix, SlotDriverAttr::Matrix, MFnMatrixAttribute::kDouble, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);

	attrs.rest = mAttr.create(SlotDriverAttr::Rest, SlotDriverAttr::Rest, MFnMatrixAttribute::kDouble, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	mAttr.setStorable(true);

	attrs.label = tAttr.create(SlotDriverAttr::Label, SlotDriverAttr::Label, MFnData::kString, MObject::kNullObj, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	tAttr.setStorable(true);

	// Not keyable, as on the constraint node: with one driver this is the rig-builder's value, and with two or more the control's
	// space_<label> channel is connected to it.
	attrs.weight = nAttr.create(SlotDriverAttr::Weight, SlotDriverAttr::Weight, MFnNumericData::kDouble, 0.0, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	nAttr.setMin(0.0);
	nAttr.setMax(1.0);
	nAttr.setStorable(true);
	nAttr.setKeyable(false);

	attrs.internal = nAttr.create(SlotDriverAttr::Internal, SlotDriverAttr::Internal, MFnNumericData::kInt, -1, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	nAttr.setStorable(true);

	attrs.drivers = cAttr.create(RigAttr::SlotDrivers, RigAttr::SlotDrivers, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	for (const MObject& oChild : { attrs.slot, attrs.type, attrs.matrix, attrs.rest, attrs.label, attrs.weight, attrs.internal })
	{
		CHECK_MSTATUS_AND_RETURN_IT(cAttr.addChild(oChild));
	}
	CHECK_MSTATUS_AND_RETURN_IT(cAttr.setArray(true));
	CHECK_MSTATUS_AND_RETURN_IT(cAttr.setUsesArrayDataBuilder(true));
	return MStatus::kSuccess;
}

MStatus SlotOverrideSolve::read(MDataBlock& data, const SlotOverrideAttrs& attrs, std::vector<SlotDriverInput>& outDrivers)
{
	outDrivers.clear();
	if (attrs.drivers.isNull())
	{
		return MStatus::kSuccess;   // a module that takes no slot drivers
	}

	MStatus status;
	MArrayDataHandle hDrivers = data.inputArrayValue(attrs.drivers, &status);
	CHECK_MSTATUS_AND_RETURN_IT(status);
	const unsigned int count = hDrivers.elementCount();
	for (unsigned int e = 0; e < count; ++e)
	{
		CHECK_MSTATUS_AND_RETURN_IT(hDrivers.jumpToArrayElement(e));
		MDataHandle hDriver = hDrivers.inputValue(&status);
		CHECK_MSTATUS_AND_RETURN_IT(status);

		SlotDriverInput driver;
		driver.slot = static_cast<unsigned int>(std::max(0, hDriver.child(attrs.slot).asInt()));
		driver.type = hDriver.child(attrs.type).asShort();
		driver.weight = std::clamp(hDriver.child(attrs.weight).asDouble(), 0.0, 1.0);
		driver.internal = hDriver.child(attrs.internal).asInt();
		driver.mMotion = MMatrix::identity;
		if (driver.weight > 0.0 && driver.internal < 0)
		{
			driver.mMotion = MathUtils::computeDeltaFromRest(hDriver.child(attrs.rest).asMatrix(), hDriver.child(attrs.matrix).asMatrix());
		}
		outDrivers.push_back(driver);
	}
	return MStatus::kSuccess;
}

bool SlotOverrideSolve::usesInternal(const std::vector<SlotDriverInput>& drivers)
{
	return std::any_of(drivers.begin(), drivers.end(), [](const SlotDriverInput& driver)
		{
			return driver.internal >= 0 && driver.weight > 0.0;
		});
}

void SlotOverrideSolve::setInternalMotion(std::vector<SlotDriverInput>& drivers, unsigned int slot, const std::vector<MMatrix>& solvedMotion)
{
	for (SlotDriverInput& driver : drivers)
	{
		if (driver.slot == slot && driver.internal >= 0 && driver.weight > 0.0 && static_cast<std::size_t>(driver.internal) < solvedMotion.size())
		{
			driver.mMotion = solvedMotion[static_cast<std::size_t>(driver.internal)];
		}
	}
}

MMatrix SlotOverrideSolve::apply(const std::vector<SlotDriverInput>& drivers, unsigned int slot, const MMatrix& mRestWorld, const MMatrix& mParentDelta)
{
	return apply(drivers, slot, mRestWorld, mParentDelta, -1, MMatrix::identity);
}

MMatrix SlotOverrideSolve::apply(const std::vector<SlotDriverInput>& drivers, unsigned int slot, const MMatrix& mRestWorld, const MMatrix& mParentDelta, int solvedEntry, const MMatrix& mSolvedMotion)
{
	double weightSum = 0.0;
	int type = -1;
	for (const SlotDriverInput& driver : drivers)
	{
		if (driver.slot == slot)
		{
			weightSum += driver.weight;
			if (type < 0)
			{
				type = driver.type;
			}
		}
	}
	if (type < 0 || weightSum <= 0.0)
	{
		return mParentDelta;
	}

	ConstraintBlend blend(type, mRestWorld, mParentDelta, weightSum);
	for (const SlotDriverInput& driver : drivers)
	{
		if (driver.slot == slot && driver.weight > 0.0)
		{
			blend.add(solvedEntry >= 0 && driver.internal == solvedEntry ? mSolvedMotion : driver.mMotion, driver.weight);
		}
	}
	return blend.result();
}
