"""Module and constraint mirroring: "mirror": true in a template, the checkMirrorPositions build flag,
getRigMirrorControl and mirrorRigControlShapes. Template errors are validation cases (fixtures/validation/mirror_*)."""
import json
import math

from maya import cmds
import maya.api.OpenMaya as om

from rigtest import config, fixtures
from rigtest.case import RigTestCase, rig_name
from rigtest.cases import rig_interface

ARM_L = rig_name("upperArm_00_L_CTRL")
ARM_R = rig_name("upperArm_00_R_CTRL")
FOREARM_L = rig_name("lowerArm_00_L_CTRL")
FOREARM_R = rig_name("lowerArm_00_R_CTRL")
CHEST = rig_name("chest_00_M_CTRL")
REFLECT_X = om.MMatrix([-1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1])


def matrix(plug):
    return om.MMatrix(cmds.getAttr(plug))


def rig_root():
    return cmds.ls(rig_name("*"), type="rigRootModule")[0]


def mirror_template_path():
    return fixtures.template_path("mirror_arms").replace("\\", "/")


def curve_shapes(control):
    return cmds.listRelatives(control, shapes=True, fullPath=True, type="nurbsCurve") or []


def shape_world_points(control):
    """Every CV of every curve of the control in world space."""
    points = []
    for shape in curve_shapes(control):
        flat = cmds.xform(shape + ".cv[*]", query=True, worldSpace=True, translation=True)
        points += [om.MPoint(*flat[i:i + 3]) for i in range(0, len(flat), 3)]
    return points


COS30 = math.cos(math.radians(30))
SIN30 = 0.5
# Scaled by (1.5, 0.5, 2), turned 30 degrees about Z and offset, so a wrong reflection shows.
DISTORT = [1.5 * COS30, 1.5 * SIN30, 0, 0, -0.5 * SIN30, 0.5 * COS30, 0, 0, 0, 0, 2, 0, 0.5, 1, -0.75, 1]
SCALE_THREE = [3, 0, 0, 0, 0, 3, 0, 0, 0, 0, 3, 0, 0, 0, 0, 1]


def place_shape(control, delta):
    """Puts a control's shape through a matrix on top of the placement it has. The curves are locked, so the plugin does it."""
    state = json.loads(cmds.getAttr(control + ".shapeState"))["transform"]
    product = [sum(state[row * 4 + k] * delta[k * 4 + col] for k in range(4)) for row in range(4) for col in range(4)]
    cmds.setRigControlShape(control, shapeTransform=product)


def distort_shape(control):
    place_shape(control, DISTORT)


class MirrorTemplate(RigTestCase):

    def test_mirror_matches_template_written_by_hand(self):
        # "A mirror module's JSON is exactly like its source": the built rigs have the same public names.
        self.build_standard("mirror_arms", "mirror_arms")
        mirrored = rig_interface()
        self.setUp()
        self.build_standard("mirror_arms_explicit", "mirror_arms")
        self.assertEqual(mirrored, rig_interface())

    def test_mirror_module_drives_the_other_side(self):
        self.build_standard("mirror_arms", "mirror_arms")
        self.assertOpmDrivenBy(rig_name("upperArm_00_R_JNT"), "arm_00_R_MOD")
        self.assertOpmDrivenBy(rig_name("clavicle_00_R_JNT"), "clavicle_00_R_MOD")
        self.assertEqual(cmds.getAttr(rig_name("arm_00_R_MOD") + ".side"), 2)   # Right

    def test_mirror_constraint_uses_mirrored_sockets(self):
        self.build_standard("mirror_arms", "mirror_arms")
        con = rig_name("armSpace_00_R_CON")
        sources = cmds.listConnections(con + ".drivers[0].driverMatrix", source=True, destination=False)
        self.assertEqual([s.split(":")[-1] for s in sources], ["clavicle_00_R_MOD"])
        # A label is copied to the mirror as written, so both sides have the same weight channel names.
        self.assertEqual(cmds.getAttr(con + ".drivers[0].driverLabel"), "Clavicle")
        self.assertEqual(cmds.getAttr(con + ".drivers[1].driverLabel"), "World")


class CheckMirrorPositions(RigTestCase):

    def test_asymmetric_skeleton_builds_by_default(self):
        # A skeleton can be asymmetric where the rig is not.
        self.build_standard("mirror_arms", "mirror_arms_asymmetric")
        self.assertExists(ARM_R)

    def test_flag_fails_a_mirror_joint_off_its_reflected_source(self):
        joints = self.make_skeleton("mirror_arms_asymmetric")
        build = lambda: cmds.createRigFromTemplate(*joints, template=mirror_template_path(), asset=config.ASSET_ID, namespace=config.RIG_NAMESPACE, checkMirrorPositions=True)
        self.assertMayaError(build, "lowerArm", "checkMirrorPositions")
        self.assertNothingBuilt()

    def test_flag_passes_a_symmetric_skeleton(self):
        joints = self.make_skeleton("mirror_arms")
        cmds.createRigFromTemplate(*joints, template=mirror_template_path(), asset=config.ASSET_ID, namespace=config.RIG_NAMESPACE, checkMirrorPositions=True)
        self.assertExists(ARM_R)


class GetRigMirrorControl(RigTestCase):

    def setUp(self):
        super().setUp()
        self.build_standard("mirror_arms", "mirror_arms")

    def test_left_returns_right(self):
        self.assertEqual(cmds.getRigMirrorControl(ARM_L), "rig:upperArm_00_R_CTRL")

    def test_right_returns_left(self):
        self.assertEqual(cmds.getRigMirrorControl(ARM_R), "rig:upperArm_00_L_CTRL")

    def test_center_returns_itself(self):
        self.assertEqual(cmds.getRigMirrorControl(CHEST), "rig:chest_00_M_CTRL")
        self.assertEqual(cmds.getRigMirrorControl(rig_name("layout_01_M_CTRL")), "rig:layout_01_M_CTRL")

    def test_no_mirror_is_an_error(self):
        RigTestCase.setUp(self)
        self.build_standard("fkchain_two_chains", "fk_two_chains")
        self.assertMayaError(lambda: cmds.getRigMirrorControl(rig_name("c_00_L_CTRL")), "c_00_L_CTRL", "Right")

    def test_not_a_control_is_an_error(self):
        self.assertMayaError(lambda: cmds.getRigMirrorControl(rig_name("upperArm_00_L_JNT")), "Not a rig control")

    def test_needs_one_control(self):
        self.assertMayaError(lambda: cmds.getRigMirrorControl(ARM_L, ARM_R))


class MirrorRigControlShapes(RigTestCase):

    def setUp(self):
        super().setUp()
        self.build_standard("mirror_arms", "mirror_arms")
        for control in (ARM_L, FOREARM_L):
            distort_shape(control)

    def assertShapesReflect(self, source, mirror):
        expected = [p * REFLECT_X for p in shape_world_points(source)]
        actual = shape_world_points(mirror)
        self.assertEqual(len(expected), len(actual))
        for want, got in zip(expected, actual):
            self.assertTrue(want.isEquivalent(got, 1e-3), "%s: point %s, expected %s" % (mirror, got, want))

    def test_left_to_right_reflects_shapes_in_world_space(self):
        changed = cmds.mirrorRigControlShapes(rig_root())
        self.assertEqual(sorted(changed), ["rig:clavicle_00_R_CTRL", "rig:lowerArm_00_R_CTRL", "rig:upperArm_00_R_CTRL"])
        self.assertShapesReflect(ARM_L, ARM_R)
        self.assertShapesReflect(FOREARM_L, FOREARM_R)
        self.assertEqual(cmds.getAttr(ARM_R + ".shapeType"), cmds.getAttr(ARM_L + ".shapeType"))

    def test_right_to_left(self):
        cmds.mirrorRigControlShapes(rig_root())
        place_shape(ARM_L, SCALE_THREE)
        cmds.mirrorRigControlShapes(rig_root(), leftToRight=False)
        self.assertShapesReflect(ARM_R, ARM_L)

    def test_uses_rest_not_the_current_pose(self):
        cmds.setAttr(rig_name("clavicle_00_R_CTRL") + ".rotateZ", 45)
        cmds.setAttr(ARM_L + ".rotateY", 30)
        cmds.mirrorRigControlShapes(rig_root())
        cmds.setAttr(rig_name("clavicle_00_R_CTRL") + ".rotateZ", 0)
        cmds.setAttr(ARM_L + ".rotateY", 0)
        self.assertShapesReflect(ARM_L, ARM_R)

    def test_center_and_color_untouched(self):
        chest = [list(p) for p in shape_world_points(CHEST)]
        color = cmds.getAttr(curve_shapes(ARM_R)[0] + ".overrideColorRGB")
        cmds.mirrorRigControlShapes(rig_root())
        self.assertEqual([list(p) for p in shape_world_points(CHEST)], chest)
        self.assertEqual(cmds.getAttr(curve_shapes(ARM_R)[0] + ".overrideColorRGB"), color)

    def test_undo_and_redo(self):
        before = [list(p) for p in shape_world_points(ARM_R)]
        cmds.mirrorRigControlShapes(rig_root())
        cmds.undo()
        self.assertEqual([list(p) for p in shape_world_points(ARM_R)], before)
        cmds.redo()
        self.assertShapesReflect(ARM_L, ARM_R)

    def test_object_must_be_a_rig_root(self):
        self.assertMayaError(lambda: cmds.mirrorRigControlShapes(ARM_L), "Not a rig root")
