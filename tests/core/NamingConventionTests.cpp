// core/NamingConvention: the name a driver catalog entry takes (design/driver-catalog.md).

#include "CoreTests.h"

#include "core/NamingConvention.h"

#include <string>

CORE_TEST(driverNameKeepsTheSideAndDropsTheType)
{
	NamingConvention::Name name;
	CHECK(NamingConvention::parse("spine_00_M_CTRL", name));
	CHECK(NamingConvention::driverName(name) == "spine_00_M");

	CHECK(NamingConvention::parse("a_00_L_JNT", name));
	CHECK(NamingConvention::driverName(name) == "a_00_L");
	CHECK(NamingConvention::parse("a_00_R_CTRL", name));
	CHECK(NamingConvention::driverName(name) == "a_00_R");
}

CORE_TEST(controlDriverNameFollowsTheControlsName)
{
	std::string name;
	CHECK(NamingConvention::controlDriverName("upperArm_00_L_JNT", "Left", name));
	CHECK(name == "upperArm_00_L");
	CHECK(NamingConvention::controlDriverName("layout_1", "Center", name));
	CHECK(name == "layout_01_M");
	CHECK(!NamingConvention::controlDriverName("Not A Name", "Left", name));
}

CORE_TEST(driverNameOfAJointAndItsControlMatch)
{
	NamingConvention::Name joint;
	NamingConvention::Name control;
	CHECK(NamingConvention::parse("upperArm_03_L_JNT", joint));
	CHECK(NamingConvention::parse("upperArm_03_L_CTRL", control));
	CHECK(NamingConvention::driverName(joint) == NamingConvention::driverName(control));
}
