"""Aim module: contract tests, pose cases from fixtures/poses/aim, and Aim-only behaviour."""
from maya import cmds

from rigtest.case import RigTestCase, rig_name
from rigtest.cases import add_pose_cases
from rigtest.module_contract import ModuleContract


class AimContract(ModuleContract, RigTestCase):
    TEMPLATE = "aim_basic"
    SKELETON = "aim_basic"
    MODULE_TYPE = "aimModule"
    JOINT_OWNERS = {"eye_00_M_JNT": "aim_01_R_MOD", "eyeTarget_00_M_JNT": "aim_01_R_MOD", "eyeUp_00_M_JNT": "aim_01_R_MOD"}
    MIRROR_TEMPLATE = "aim_mirror"
    MIRROR_SKELETON = "aim_mirror"


class AimPoses(RigTestCase):
    pass


add_pose_cases(AimPoses, "aim")


class AimDriverCatalog(RigTestCase):
    """The driver catalog (design/driver-catalog.md): entry i is part i, the aim joint (solved, no control), then the target and
    up controls."""

    MODULE = "aim_01_R_MOD"

    def _names(self):
        module = rig_name(self.MODULE)
        count = cmds.getAttr(module + ".driverName", size=True)
        return [cmds.getAttr("{}.driverName[{}]".format(module, i)) for i in range(count)]

    def _world(self, index):
        return cmds.getAttr("{}.driverWorld[{}]".format(rig_name(self.MODULE), index))

    def assertMatricesClose(self, actual, expected, places=4):
        self.assertEqual(len(actual), 16)
        for a, e in zip(actual, expected):
            self.assertAlmostEqual(a, e, places=places)

    def test_an_entry_is_named_for_each_part(self):
        self.build_standard("aim_basic", "aim_basic")
        names = self._names()
        self.assertEqual(len(names), 3)
        self.assertEqual(len(set(names)), 3)
        self.assertTrue(names[0].startswith("eye_"), names)
        self.assertTrue(names[1].startswith("eyeTarget_"), names)
        self.assertTrue(names[2].startswith("eyeUp_"), names)

    def test_the_target_and_up_entries_are_their_controls_worlds(self):
        self.build_standard("aim_basic", "aim_basic")
        cmds.setAttr(rig_name("eyeTarget_00_R_CTRL") + ".translateY", 2)
        cmds.setAttr(rig_name("eyeUp_00_R_CTRL") + ".translateX", 1)
        for index, control in ((1, "eyeTarget_00_R_CTRL"), (2, "eyeUp_00_R_CTRL")):
            self.assertMatricesClose(self._world(index), cmds.xform(rig_name(control), query=True, worldSpace=True, matrix=True))

    def test_the_aim_entry_is_the_solved_joint_world(self):
        self.build_standard("aim_basic", "aim_basic")
        cmds.setAttr(rig_name("eyeTarget_00_R_CTRL") + ".translateY", 2)
        self.assertMatricesClose(self._world(0), cmds.xform(rig_name("eye_00_M_JNT"), query=True, worldSpace=True, matrix=True))

    def test_an_entrys_rest_is_its_rest_world(self):
        self.build_standard("aim_basic", "aim_basic")
        module = rig_name(self.MODULE)
        rest = [cmds.xform(rig_name(j), query=True, worldSpace=True, matrix=True)
                for j in ("eye_00_M_JNT", "eyeTarget_00_M_JNT", "eyeUp_00_M_JNT")]
        cmds.setAttr(rig_name("eyeTarget_00_R_CTRL") + ".translateY", 2)
        for index, expected in enumerate(rest):
            self.assertMatricesClose(cmds.getAttr("{}.driverRest[{}]".format(module, index)), expected)


class AimBehaviour(RigTestCase):

    def test_target_and_up_get_controls_aim_joint_does_not(self):
        self.build_standard("aim_basic", "aim_basic")
        controls = sorted(n.split(":")[-1] for n in cmds.ls(rig_name("*"), type="rigControlNode")
                          if not n.split(":")[-1].startswith("layout_"))
        self.assertEqual(controls, ["eyeTarget_00_R_CTRL", "eyeUp_00_R_CTRL"])

    def test_up_on_aim_line_fails_validation(self):
        joints = self.make_skeleton("aim_basic")
        cmds.xform(joints[2], worldSpace=True, translation=(0, 0, 10))
        self.assertMayaError(lambda: self.build("aim_basic", joints), "rigModules[0] 'aim_01_R_MOD'", "Nothing was built")
        self.assertNothingBuilt()

    def test_target_on_aim_joint_fails_validation(self):
        joints = self.make_skeleton("aim_basic")
        cmds.xform(joints[1], worldSpace=True, translation=(0, 0, 0))
        self.assertMayaError(lambda: self.build("aim_basic", joints), "rigModules[0] 'aim_01_R_MOD'", "Nothing was built")
        self.assertNothingBuilt()
