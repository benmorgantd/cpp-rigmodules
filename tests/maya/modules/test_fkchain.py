"""FkChain module: contract tests, pose cases from fixtures/poses/fkchain, and FkChain-only behaviour."""
import json

from maya import cmds

from rigtest.case import RigTestCase, rig_name
from rigtest.cases import add_pose_cases
from rigtest.module_contract import ModuleContract


class FkChainContract(ModuleContract, RigTestCase):
    TEMPLATE = "fkchain_three"
    SKELETON = "fk_three"
    MODULE_TYPE = "fkChainModule"
    JOINT_OWNERS = {"a_00_M_JNT": "fkchain_01_M_MOD", "b_00_M_JNT": "fkchain_01_M_MOD", "c_00_M_JNT": "fkchain_01_M_MOD"}
    MIRROR_TEMPLATE = "mirror_arms"
    MIRROR_SKELETON = "mirror_arms"


class FkChainPoses(RigTestCase):
    pass


add_pose_cases(FkChainPoses, "fkchain")


class FkChainDriverCatalog(RigTestCase):
    """The driver catalog (design/driver-catalog.md): one entry per control, named without its type, with its world and rest."""

    MODULE = "fkchain_01_M_MOD"

    def _names(self):
        module = rig_name(self.MODULE)
        count = cmds.getAttr(module + ".driverName", size=True)
        return [cmds.getAttr("{}.driverName[{}]".format(module, i)) for i in range(count)]

    def _matrix(self, plug):
        return cmds.getAttr(plug)

    def assertMatricesClose(self, actual, expected, places=5):
        self.assertEqual(len(actual), 16)
        for a, e in zip(actual, expected):
            self.assertAlmostEqual(a, e, places=places)

    def test_an_entry_is_named_for_each_control(self):
        self.build_standard("fkchain_three", "fk_three")
        self.assertEqual(self._names(), ["a_00_M", "b_00_M", "c_00_M"])

    def test_an_entrys_world_follows_its_control(self):
        self.build_standard("fkchain_three", "fk_three")
        cmds.setAttr(rig_name("a_00_M_CTRL") + ".rotateZ", 30)
        for index, control in enumerate(("a_00_M_CTRL", "b_00_M_CTRL", "c_00_M_CTRL")):
            world = cmds.xform(rig_name(control), query=True, worldSpace=True, matrix=True)
            self.assertMatricesClose(self._matrix("{}.driverWorld[{}]".format(rig_name(self.MODULE), index)), world)

    def test_an_entrys_rest_is_its_rest_world(self):
        self.build_standard("fkchain_three", "fk_three")
        rest = [cmds.xform(rig_name(j), query=True, worldSpace=True, matrix=True) for j in ("a_00_M_JNT", "b_00_M_JNT", "c_00_M_JNT")]
        cmds.setAttr(rig_name("a_00_M_CTRL") + ".rotateZ", 30)
        for index, expected in enumerate(rest):
            self.assertMatricesClose(self._matrix("{}.driverRest[{}]".format(rig_name(self.MODULE), index)), expected)


class FkChainBehaviour(RigTestCase):

    def test_controls_rotate_in_xyz(self):
        # +X down the bone, +Z bend: Y is the middle axis, so gimbal lock needs a 90 degree side swing.
        self.build_standard("fkchain_three", "fk_three")
        for name in ("a_00_M_CTRL", "b_00_M_CTRL", "c_00_M_CTRL"):
            self.assertEqual(cmds.getAttr(rig_name(name) + ".rotateOrder"), 0, name)

    def test_one_control_per_joint(self):
        self.build_standard("fkchain_three", "fk_three")
        controls = sorted(n.split(":")[-1] for n in cmds.ls(rig_name("*"), type="rigControlNode")
                          if not n.split(":")[-1].startswith("layout_"))
        self.assertEqual(controls, ["a_00_M_CTRL", "b_00_M_CTRL", "c_00_M_CTRL"])

    def test_controls_form_a_dag_chain_under_the_layout(self):
        # DAG parenting does not drive transforms (D1), but animators navigate the outliner with it.
        self.build_standard("fkchain_three", "fk_three")
        parent = lambda n: (cmds.listRelatives(rig_name(n), parent=True) or [""])[0].split(":")[-1]
        self.assertEqual(parent("a_00_M_CTRL"), "layout_02_M_CTRL")
        self.assertEqual(parent("b_00_M_CTRL"), "a_00_M_CTRL")
        self.assertEqual(parent("c_00_M_CTRL"), "b_00_M_CTRL")

    def test_single_joint_chain_start_and_end_are_one_socket(self):
        self.build_standard("fkchain_two_chains", "fk_two_chains")
        names = json.loads(cmds.getAttr(rig_name("fkchain_02_L_MOD") + ".socketNames[0]"))
        self.assertEqual(names, ["index_0", "start", "end"])
