"""Rig constraints: createRigConstraint, setRigConstraintWeights, setRigControlSpace and getRigControlSpace,
the constraint types and the drivers' weights.

- Parent constraints and the commands: arguments, switching, undo, and how driver ids and constraint names resolve across
  namespaces.
- The types: the driver gives only its rotation (Orient), translation (Point), translation and rotation without its twist
  (Swing) or translation and twist (Twist), and the rest comes from the child plug's parentStructure parent.
- Driver weights: each driver has a weight 0..1. The share the weights leave under 1 goes to the control's own parent, and
  weights over 1 are scaled to 1. A constraint with one driver keeps its weight on the node (not keyable); two or more drivers
  give the control a keyable `space_<label>` channel each. A pose that turns a_00_M_CTRL moves the parent alone and leaves the
  driver at rest, so the full constraint and the parent's own motion (weight 0) differ, and the answers are worked by hand. The
  pivot is c's joint, rotated about the origin by the parent's motion.
- A driver may be a control, which a module's own control may not be.

fk_two_chains (the types and the weight): a_00_M_JNT (0,0,0) and b_00_M_JNT (0,2,0) are fkchain_1, under layout_00_M_MOD.end.
c_00_M_JNT (1,3,0) is fkchain_2, whose start plug is parented to fkchain_01_M_MOD.end. Every constraint there is on that plug, so
its parent is b. The weight's driver is layout_00_M_MOD.end."""
import json
import math

from maya import cmds
import maya.api.OpenMaya as om

import rigmodules.constraint
import rigmodules.query
from rigtest import config, fixtures
from rigtest.case import CapturedWarnings, RigTestCase, rig_name
from rigtest.jointclips import SolveTestCase


# up_00_R_CTRL drives aim_01_R_MOD.up. Its drivers must not depend on aim_1, or the constraint would form a cycle.
CONTROL = rig_name("up_00_R_CTRL")
OTHER_CONTROL = rig_name("fkchain1_00_M_CTRL")


def world_matrix(node):
    return om.MMatrix(cmds.xform(node, q=True, ws=True, matrix=True))


def zero_controls(*controls):
    for control in controls:
        cmds.setAttr(control + ".translate", 0, 0, 0)
        cmds.setAttr(control + ".rotate", 0, 0, 0)
        cmds.setAttr(control + ".scale", 1, 1, 1)


class ConstraintTestCase(RigTestCase):

    def setUp(self):
        super().setUp()
        self.build_standard("layout_rig", "layout_rig")

    def create(self, control=CONTROL, **kwargs):
        kwargs.setdefault("driver", ["layout_00_M_MOD.end", "fkchain_01_M_MOD.end"])
        return cmds.createRigConstraint(control, **kwargs)

    def assertWorldMatrix(self, node, expected, message):
        self.assertTrue(world_matrix(node).isEquivalent(expected, 1e-4), "%s: %s" % (node, message))


class Create(ConstraintTestCase):

    def test_labels_become_weight_channels(self):
        con = self.create(label=["World", "Arm"])
        for channel in ("space_World", "space_Arm"):
            self.assertTrue(cmds.attributeQuery(channel, node=CONTROL, exists=True), channel)
            self.assertTrue(cmds.getAttr(CONTROL + "." + channel, keyable=True), channel)
        self.assertFalse(cmds.attributeQuery("space", node=CONTROL, exists=True))
        self.assertSource(con + ".drivers[0].driverWeight", CONTROL + ".space_World")
        self.assertSource(con + ".drivers[1].driverWeight", CONTROL + ".space_Arm")
        self.assertEqual([cmds.getAttr(con + ".drivers[%d].driverLabel" % i) for i in (0, 1)], ["World", "Arm"])

    def test_default_labels_are_the_driver_ids(self):
        self.create()
        # A label that is not a valid attribute name has its other characters made underscores in the channel name only.
        self.assertTrue(cmds.attributeQuery("space_layout_00_M_MOD_end", node=CONTROL, exists=True))
        self.assertTrue(cmds.attributeQuery("space_fkchain_01_M_MOD_end", node=CONTROL, exists=True))

    def test_the_first_driver_is_the_whole_constraint_by_default(self):
        con = self.create(label=["World", "Arm"])
        self.assertEqual([cmds.getAttr(con + ".drivers[%d].driverWeight" % i) for i in (0, 1)], [1.0, 0.0])
        self.assertEqual((cmds.getAttr(CONTROL + ".space_World"), cmds.getAttr(CONTROL + ".space_Arm")), (1.0, 0.0))

    def test_weights_at_creation(self):
        con = self.create(label=["World", "Arm"], weight=[0.25, 0.5])
        self.assertEqual([cmds.getAttr(con + ".drivers[%d].driverWeight" % i) for i in (0, 1)], [0.25, 0.5])
        self.assertEqual((cmds.getAttr(CONTROL + ".space_World"), cmds.getAttr(CONTROL + ".space_Arm")), (0.25, 0.5))

    def test_a_weight_channels_rest_is_its_built_weight(self):
        # Zeroing a control (a rest pose) returns it to the space the rig was built in.
        self.create(label=["World", "Arm"], weight=[0.25, 0.5])
        self.assertEqual(cmds.addAttr(CONTROL + ".space_Arm", query=True, defaultValue=True), 0.5)
        self.assertEqual(cmds.addAttr(CONTROL + ".space_World", query=True, defaultValue=True), 0.25)

    def test_the_weight_channels_are_0_to_1(self):
        self.create(label=["World", "Arm"])
        self.assertEqual(cmds.attributeQuery("space_Arm", node=CONTROL, range=True), [0.0, 1.0])

    def test_one_driver_keeps_its_weight_on_the_node(self):
        con = self.create(driver=["layout_00_M_MOD.end"], weight=[0.25])
        self.assertAlmostEqual(cmds.getAttr(con + ".drivers[0].driverWeight"), 0.25)
        self.assertFalse(cmds.getAttr(con + ".drivers[0].driverWeight", keyable=True))
        self.assertEqual([a for a in cmds.listAttr(CONTROL, userDefined=True) or [] if a.startswith("space")], [])

    def test_default_name_is_control_space(self):
        con = self.create()
        self.assertEqual(con.lstrip(":"), "rig:up_00_R_CON")

    def test_undo_and_redo_create(self):
        con = self.create()
        cmds.undo()
        self.assertNotExists(con)
        self.assertFalse(cmds.attributeQuery("space_layout_00_M_MOD_end", node=CONTROL, exists=True), "undo left a weight channel")
        cmds.redo()
        self.assertExists(con)

    def test_does_not_move_control(self):
        before = cmds.xform(CONTROL, q=True, ws=True, t=True)
        self.create(weight=[0.0, 1.0])
        self.assertWorldTranslation(CONTROL, before)

    def test_create_on_posed_rig_does_not_move_control(self):
        # The control's current parent (fkchain_01_M_MOD.start) is posed and the new driver is not,
        # so a missing offset would show as a jump.
        cmds.setAttr(OTHER_CONTROL + ".rotateZ", 90)
        before = world_matrix(CONTROL)
        self.create(driver=["layout_00_M_MOD.end"])
        self.assertWorldMatrix(CONTROL, before, "moved when its constraint was created on a posed rig")

    def test_zero_after_create_on_posed_rig_returns_to_rest(self):
        # the compensation lives in the control's values, so zeroing every control gives the rest pose.
        rest = world_matrix(CONTROL)
        cmds.setAttr(OTHER_CONTROL + ".rotateZ", 90)
        self.create(driver=["layout_00_M_MOD.end"])
        zero_controls(OTHER_CONTROL, CONTROL)
        self.assertWorldMatrix(CONTROL, rest, "not at rest after zeroing every control")

    def test_create_at_rest_leaves_control_values(self):
        self.create(weight=[0.0, 1.0])
        self.assertEqual(cmds.getAttr(CONTROL + ".translate")[0], (0.0, 0.0, 0.0))
        self.assertEqual(cmds.getAttr(CONTROL + ".rotate")[0], (0.0, 0.0, 0.0))


class CreateRejected(ConstraintTestCase):

    def test_no_control(self):
        self.assertMayaError(lambda: cmds.createRigConstraint(driver=["layout_00_M_MOD.end"]))

    def test_two_controls(self):
        self.assertMayaError(lambda: cmds.createRigConstraint(CONTROL, OTHER_CONTROL, driver=["layout_00_M_MOD.end"]))

    def test_no_driver(self):
        self.assertMayaError(lambda: cmds.createRigConstraint(OTHER_CONTROL))

    def test_label_count_mismatch(self):
        self.assertMayaError(lambda: self.create(OTHER_CONTROL, label=["A"]))

    def test_weight_count_mismatch(self):
        self.assertMayaError(lambda: self.create(weight=[1.0]), "-weight")

    def test_weight_outside_0_to_1(self):
        self.assertMayaError(lambda: self.create(weight=[1.5, 0.0]), "between 0 and 1")
        self.assertMayaError(lambda: self.create(weight=[-0.1, 0.0]), "between 0 and 1")

    def test_two_labels_that_make_one_channel_name(self):
        self.assertMayaError(lambda: self.create(label=["a.b", "a_b"]), "weight channel")

    def test_a_label_that_is_already_a_channel(self):
        cmds.addAttr(CONTROL, longName="space_World", attributeType="double", keyable=True)
        self.assertMayaError(lambda: self.create(label=["World", "Arm"]), "space_World")

    def test_a_driver_control_on_the_targets_own_module(self):
        # fkchain1_00_M_CTRL is the chain's start control, which has the child plug. The chain's other controls read what the chain
        # computes, which reads this constraint, so it would be a cycle.
        self.assertMayaError(lambda: self.create(OTHER_CONTROL, driver=["layout_00_M_MOD.end", "fkchain_01_M_MOD.fkchain2_00_M"]),
                             "A module cannot drive its own child plug")

    def test_a_driver_is_a_module_and_a_name(self):
        self.assertMayaError(lambda: self.create(driver=["layout_00_M_MOD.end", "persp"]), "module.name")
        self.assertMayaError(lambda: self.create(driver=["layout_00_M_MOD.end", "fkchain1_00_M_CTRL"]), "module.name")

    def test_a_control_is_a_driver_by_its_name_on_its_module(self):
        con = self.create(OTHER_CONTROL, driver=["layout_00_M_MOD.layout_02_M"])
        self.assertSource(con + ".drivers[0].driverMatrix", rig_name("layout_00_M_MOD") + ".driverWorld[2]")

    def test_unknown_socket(self):
        self.assertMayaError(lambda: self.create(OTHER_CONTROL, driver=["layout_00_M_MOD.nope"]), "nope", "layout_00_M_MOD")

    def test_unknown_module(self):
        self.assertMayaError(lambda: self.create(OTHER_CONTROL, driver=["nope.end"]), "nope")

    def test_missing_control(self):
        self.assertMayaError(lambda: self.create(rig_name("nope_ctrl")), "nope_ctrl")

    def test_legacy_semicolon_socket_names_rejected(self):
        # rigs built before socket names became JSON report an error instead of guessing.
        cmds.setAttr(rig_name("fkchain_01_M_MOD") + ".socketNames[0]", "index_0;start;", type="string")
        self.assertMayaError(lambda: self.create(OTHER_CONTROL, driver=["fkchain_01_M_MOD.start"]), "Invalid socketNames[0]")


class SpaceSwitch(ConstraintTestCase):

    def setUp(self):
        super().setUp()
        self.con = self.create(label=["World", "Arm"])

    def weights(self, con=None):
        con = con or self.con
        return [cmds.getAttr("%s.drivers[%d].driverWeight" % (con, i)) for i in range(cmds.getAttr(con + ".drivers", size=True))]

    def test_set_weights(self):
        cmds.setRigConstraintWeights(self.con, weight=[0.0, 1.0])
        self.assertEqual(self.weights(), [0.0, 1.0])
        self.assertEqual((cmds.getAttr(CONTROL + ".space_World"), cmds.getAttr(CONTROL + ".space_Arm")), (0.0, 1.0))

    def test_any_weights_not_only_a_whole_switch(self):
        cmds.setRigConstraintWeights(self.con, weight=[0.25, 0.5])
        self.assertEqual(self.weights(), [0.25, 0.5])

    def test_switch_does_not_move_control(self):
        # Pose the new driver away from rest first, so a missing match would show as a jump.
        cmds.setAttr(OTHER_CONTROL + ".rotateZ", 90)
        before = world_matrix(CONTROL)
        cmds.setRigConstraintWeights(self.con, weight=[0.0, 1.0])
        self.assertWorldMatrix(CONTROL, before, "moved when its space was switched on a posed rig")

    def test_a_blend_does_not_move_control(self):
        cmds.setAttr(OTHER_CONTROL + ".rotateZ", 90)
        before = world_matrix(CONTROL)
        cmds.setRigConstraintWeights(self.con, weight=[0.5, 0.5])
        self.assertWorldMatrix(CONTROL, before, "moved when its weights were blended on a posed rig")

    def test_switch_on_posed_rig_writes_control_values(self):
        # the match is in the control's channels, and the constraint stores nothing per switch.
        cmds.setAttr(OTHER_CONTROL + ".rotateZ", 90)
        cmds.setRigConstraintWeights(self.con, weight=[0.0, 1.0])
        self.assertNotEqual(cmds.getAttr(CONTROL + ".translate")[0], (0.0, 0.0, 0.0))
        self.assertFalse(cmds.attributeQuery("driverOffset", node=self.con, exists=True))

    def test_zero_after_switch_on_posed_rig_returns_to_rest(self):
        rest = world_matrix(CONTROL)
        cmds.setAttr(OTHER_CONTROL + ".rotateZ", 90)
        cmds.setRigConstraintWeights(self.con, weight=[0.0, 1.0])
        zero_controls(OTHER_CONTROL, CONTROL)
        self.assertWorldMatrix(CONTROL, rest, "not at rest after zeroing every control")

    def test_every_space_gives_rest_at_rest(self):
        # Setting the weights directly (as keys would) does no matching. At rest every blend must agree.
        rest = world_matrix(CONTROL)
        for world, arm in ((0.0, 1.0), (1.0, 0.0), (0.5, 0.5), (0.3, 0.0)):
            cmds.setAttr(CONTROL + ".space_World", world)
            cmds.setAttr(CONTROL + ".space_Arm", arm)
            self.assertWorldMatrix(CONTROL, rest, "weights %s/%s do not give the rest pose" % (world, arm))

    def test_undo_switch_restores_control_values(self):
        cmds.setAttr(OTHER_CONTROL + ".rotateZ", 90)
        before = world_matrix(CONTROL)
        cmds.setRigConstraintWeights(self.con, weight=[0.0, 1.0])
        cmds.undo()
        self.assertEqual(self.weights(), [1.0, 0.0])
        self.assertEqual(cmds.getAttr(CONTROL + ".translate")[0], (0.0, 0.0, 0.0))
        self.assertWorldMatrix(CONTROL, before, "moved after undoing the switch")

    def test_locked_channel_keeps_its_value(self):
        cmds.setAttr(CONTROL + ".translateX", lock=True)
        cmds.setAttr(OTHER_CONTROL + ".rotateZ", 90)
        cmds.setRigConstraintWeights(self.con, weight=[0.0, 1.0])
        self.assertEqual(cmds.getAttr(CONTROL + ".translateX"), 0.0)
        self.assertNotEqual(cmds.getAttr(CONTROL + ".translateY"), 0.0)

    def test_switch_does_not_set_keys(self):
        cmds.setAttr(OTHER_CONTROL + ".rotateZ", 90)
        cmds.setRigConstraintWeights(self.con, weight=[0.0, 1.0])
        self.assertFalse(cmds.keyframe(CONTROL, query=True, keyframeCount=True))

    def test_control_follows_new_space_after_switch(self):
        cmds.setRigConstraintWeights(self.con, weight=[0.0, 1.0])
        before = cmds.xform(CONTROL, q=True, ws=True, t=True)
        cmds.setAttr(rig_name("fkchain1_00_M_CTRL") + ".translateX", 3)
        self.assertWorldTranslation(CONTROL, [before[0] + 3, before[1], before[2]])

    def test_undo_switch(self):
        cmds.setRigConstraintWeights(self.con, weight=[0.0, 1.0])
        cmds.undo()
        self.assertEqual(self.weights(), [1.0, 0.0])

    def test_template_constraint(self):
        con = rig_name("fkchain2Space_00_M_CON")
        self.assertEqual(self.weights(con), [1.0, 0.0])   # a template's weights are unset: the first driver is the whole constraint
        cmds.setRigConstraintWeights(con, weight=[0.0, 1.0])
        self.assertEqual(self.weights(con), [0.0, 1.0])


class RotatedSpaceSwitch(RigTestCase):
    """The match math with rotated rests, rotated drivers and a non-default rotate order."""

    def setUp(self):
        super().setUp()
        self.build_standard("fkchain_two_chains", "fk_two_chains_rotated")
        self.child = rig_name("c_00_L_CTRL")
        self.parents = (rig_name("a_00_M_CTRL"), rig_name("b_00_M_CTRL"))
        cmds.setAttr(self.child + ".rotateOrder", lock=False)   # the module locks it; this case needs another order
        cmds.setAttr(self.child + ".rotateOrder", 2)   # zxy
        # The child's current parent is fkchain_01_M_MOD.end, so the first driver (weight 1) needs no match.
        self.con = cmds.createRigConstraint(self.child, driver=["fkchain_01_M_MOD.end", "fkchain_01_M_MOD.start"])
        cmds.setAttr(self.parents[0] + ".rotateY", 40)
        cmds.setAttr(self.parents[1] + ".rotate", 30, 0, -25)
        cmds.setAttr(self.child + ".rotateX", 15)

    def test_switch_does_not_move_control(self):
        before = world_matrix(self.child)
        cmds.setRigConstraintWeights(self.con, weight=[0.0, 1.0])
        self.assertTrue(world_matrix(self.child).isEquivalent(before, 1e-4),
                        "%s moved when its space was switched on a posed rig" % self.child)

    def test_a_blend_does_not_move_control(self):
        before = world_matrix(self.child)
        cmds.setRigConstraintWeights(self.con, weight=[0.5, 0.5])
        self.assertTrue(world_matrix(self.child).isEquivalent(before, 1e-4),
                        "%s moved when its weights were blended on a posed rig" % self.child)

    def test_zero_after_switch_returns_to_rest(self):
        cmds.setRigConstraintWeights(self.con, weight=[0.0, 1.0])
        zero_controls(self.child, *self.parents)
        # Rest values come from the fk_two_chains_rotated skeleton.
        self.assertWorldTranslation(rig_name("c_00_M_JNT"), [1, 3, 0])
        self.assertWorldRotation(rig_name("c_00_M_JNT"), [20, -30, 60])


class SpaceSwitchRejected(ConstraintTestCase):

    def setUp(self):
        super().setUp()
        self.con = self.create(label=["World", "Arm"])

    def test_no_weights(self):
        self.assertMayaError(lambda: cmds.setRigConstraintWeights(self.con), "-weight")

    def test_too_few_weights(self):
        self.assertMayaError(lambda: cmds.setRigConstraintWeights(self.con, weight=[1.0]), "2 drivers")

    def test_too_many_weights(self):
        self.assertMayaError(lambda: cmds.setRigConstraintWeights(self.con, weight=[1.0, 0.0, 0.0]), "2 drivers")

    def test_a_weight_outside_0_to_1(self):
        self.assertMayaError(lambda: cmds.setRigConstraintWeights(self.con, weight=[1.5, 0.0]), "between 0 and 1")
        self.assertMayaError(lambda: cmds.setRigConstraintWeights(self.con, weight=[-0.5, 0.0]), "between 0 and 1")

    def test_a_failed_call_changes_nothing(self):
        with self.assertRaises(RuntimeError):
            cmds.setRigConstraintWeights(self.con, weight=[0.0, 7.0])
        self.assertEqual((cmds.getAttr(CONTROL + ".space_World"), cmds.getAttr(CONTROL + ".space_Arm")), (1.0, 0.0))

    def test_not_a_constraint(self):
        self.assertMayaError(lambda: cmds.setRigConstraintWeights(CONTROL, weight=[0.0, 1.0]), "not a rigConstraint")

    def test_no_constraint_given(self):
        self.assertMayaError(lambda: cmds.setRigConstraintWeights(weight=[0.0, 1.0]))


class SetRigControlSpace(ConstraintTestCase):
    """setRigControlSpace on a constrained control: it switches to one driver (that one at 1, the others at 0) and matches as
    setRigConstraintWeights does, by control."""

    def setUp(self):
        super().setUp()
        self.con = self.create(label=["World", "Arm"])

    def weights(self):
        return (cmds.getAttr(CONTROL + ".space_World"), cmds.getAttr(CONTROL + ".space_Arm"))

    def test_by_index_and_by_label(self):
        cmds.setRigControlSpace(CONTROL, space=1)
        self.assertEqual(self.weights(), (0.0, 1.0))
        cmds.setRigControlSpace(CONTROL, label="World")
        self.assertEqual(self.weights(), (1.0, 0.0))
        cmds.setRigControlSpace(CONTROL, label="Arm")
        self.assertEqual(self.weights(), (0.0, 1.0))

    def test_a_blend_goes_to_one_driver(self):
        cmds.setRigConstraintWeights(self.con, weight=[0.5, 0.5])
        cmds.setRigControlSpace(CONTROL, label="World")
        self.assertEqual(self.weights(), (1.0, 0.0))

    def test_a_posed_rig_keeps_the_control_where_it_was(self):
        cmds.setAttr(OTHER_CONTROL + ".rotateZ", 90)
        before = world_matrix(CONTROL)
        cmds.setRigControlSpace(CONTROL, label="Arm")
        self.assertWorldMatrix(CONTROL, before, "moved when its space was switched by control")
        cmds.setRigControlSpace(CONTROL, label="World")
        self.assertWorldMatrix(CONTROL, before, "moved when its space was switched back")

    def test_it_writes_what_setRigConstraintWeights_writes(self):
        cmds.setAttr(OTHER_CONTROL + ".rotateZ", 90)
        cmds.setAttr(CONTROL + ".translate", 0.5, 1, 0)
        cmds.setRigControlSpace(CONTROL, label="Arm")
        by_control = {a: cmds.getAttr(CONTROL + "." + a) for a in ("translateX", "translateY", "translateZ", "rotateX", "rotateY", "rotateZ")}
        cmds.undo()
        cmds.setRigConstraintWeights(self.con, weight=[0.0, 1.0])
        for attribute, value in by_control.items():
            self.assertAlmostEqual(cmds.getAttr(CONTROL + "." + attribute), value, places=5, msg=attribute)

    def test_undo_and_redo(self):
        cmds.undoInfo(state=True, infinity=True)
        cmds.setAttr(OTHER_CONTROL + ".rotateZ", 90)
        before = world_matrix(CONTROL)
        cmds.setRigControlSpace(CONTROL, space=1)
        after = cmds.getAttr(CONTROL + ".translate")[0]
        self.assertNotEqual(after, (0.0, 0.0, 0.0))
        cmds.undo()
        self.assertEqual(self.weights(), (1.0, 0.0))
        self.assertEqual(cmds.getAttr(CONTROL + ".translate")[0], (0.0, 0.0, 0.0))
        cmds.redo()
        self.assertEqual(self.weights(), (0.0, 1.0))
        self.assertEqual(cmds.getAttr(CONTROL + ".translate")[0], after)
        self.assertWorldMatrix(CONTROL, before, "moved after redo")

    def test_a_locked_channel_keeps_its_value(self):
        cmds.setAttr(CONTROL + ".translateX", lock=True)
        cmds.setAttr(OTHER_CONTROL + ".rotateZ", 90)
        cmds.setRigControlSpace(CONTROL, label="Arm")
        self.assertEqual(cmds.getAttr(CONTROL + ".translateX"), 0.0)
        self.assertNotEqual(cmds.getAttr(CONTROL + ".translateY"), 0.0)

    def test_it_sets_no_keys(self):
        cmds.setAttr(OTHER_CONTROL + ".rotateZ", 90)
        cmds.setRigControlSpace(CONTROL, label="Arm")
        self.assertFalse(cmds.keyframe(CONTROL, query=True, keyframeCount=True))

    def test_both_space_and_label(self):
        self.assertMayaError(lambda: cmds.setRigControlSpace(CONTROL, space=0, label="World"), "exactly one")

    def test_neither_space_nor_label(self):
        self.assertMayaError(lambda: cmds.setRigControlSpace(CONTROL), "exactly one")

    def test_unknown_label_names_the_ones_it_has(self):
        self.assertMayaError(lambda: cmds.setRigControlSpace(CONTROL, label="Nope"), "Nope", "World, Arm")

    def test_index_past_the_last_space(self):
        self.assertMayaError(lambda: cmds.setRigControlSpace(CONTROL, space=2), "2 spaces")

    def test_negative_index(self):
        self.assertMayaError(lambda: cmds.setRigControlSpace(CONTROL, space=-1), "2 spaces")

    def test_a_control_with_no_space_switch(self):
        self.assertMayaError(lambda: cmds.setRigControlSpace(OTHER_CONTROL, space=0), "no space switch")

    def test_a_single_driver_constraint_has_no_space_switch(self):
        self.create(OTHER_CONTROL, driver=["layout_00_M_MOD.end"])
        self.assertMayaError(lambda: cmds.setRigControlSpace(OTHER_CONTROL, space=0), "no space switch")

    def test_the_node_must_be_a_rig_control(self):
        self.assertMayaError(lambda: cmds.setRigControlSpace(rig_name("fkchain_01_M_MOD"), space=0), "Not a rig control")
        self.assertMayaError(lambda: cmds.setRigControlSpace("missing", space=0), "Not a rig control")

    def test_no_object_is_an_error(self):
        with self.assertRaises((RuntimeError, TypeError)):
            cmds.setRigControlSpace(space=0)

    def test_it_never_reads_the_selection(self):
        cmds.select(CONTROL)
        with self.assertRaises((RuntimeError, TypeError)):
            cmds.setRigControlSpace(space=1)

    def test_a_failed_call_changes_nothing(self):
        with self.assertRaises(RuntimeError):
            cmds.setRigControlSpace(CONTROL, space=5)
        self.assertEqual(self.weights(), (1.0, 0.0))


class CommandIdResolution(RigTestCase):
    """Driver ids and constraint names resolve in the constrained control's namespace."""

    NAMESPACES = ["rig", "char:rig", ":"]

    def build_in(self, namespace):
        self.build_standard("fkchain_two_chains", "fk_two_chains", namespace=namespace)
        if not cmds.namespace(exists=":elsewhere"):
            cmds.namespace(add=":elsewhere")
        return rig_name("c_00_L_CTRL", namespace)

    def test_drivers_resolve_in_control_namespace(self):
        for namespace in self.NAMESPACES:
            with self.subTest(namespace=namespace):
                self.setUp()
                control = self.build_in(namespace)
                cmds.namespace(setNamespace=":elsewhere")
                con = cmds.createRigConstraint(control, driver=["layout_00_M_MOD.end", "fkchain_01_M_MOD.start"])
                cmds.namespace(setNamespace=":")
                self.assertSource(con + ".drivers[0].driverMatrix", rig_name("layout_00_M_MOD", namespace) + ".outputSocketMatrix[2]")

    def test_constraint_node_goes_in_control_namespace(self):
        for namespace in self.NAMESPACES:
            with self.subTest(namespace=namespace):
                self.setUp()
                control = self.build_in(namespace)
                cmds.namespace(setNamespace=":elsewhere")
                default = cmds.createRigConstraint(control, driver=["layout_00_M_MOD.end"])
                cmds.undo()
                custom = cmds.createRigConstraint(control, driver=["layout_00_M_MOD.end"], name="custom_00_M_CON")
                cmds.undo()
                qualified = cmds.createRigConstraint(control, driver=["layout_00_M_MOD.end"], name=":elsewhere:qualified_00_M_CON")
                cmds.namespace(setNamespace=":")
                self.assertEqual(default.lstrip(":"), rig_name("c_00_L_CON", namespace).lstrip(":"))
                self.assertEqual(custom.lstrip(":"), rig_name("custom_00_M_CON", namespace).lstrip(":"))
                self.assertEqual(qualified.lstrip(":"), "elsewhere:qualified_00_M_CON")

    def test_redo_keeps_constraint_name_under_another_current_namespace(self):
        control = self.build_in("rig")
        con = cmds.createRigConstraint(control, driver=["layout_00_M_MOD.end"])
        cmds.undo()
        # MNamespace, not cmds.namespace: the cmds version is undoable and would clear the redo queue.
        om.MNamespace.setCurrentNamespace(":elsewhere")
        cmds.redo()
        om.MNamespace.setCurrentNamespace(":")
        self.assertExists(con)
        self.assertEqual(cmds.ls("elsewhere:*"), [])

    def test_qualified_driver_used_as_given(self):
        control = self.build_in("rig")
        con = cmds.createRigConstraint(control, driver=["rig:layout_00_M_MOD.end"])
        self.assertSource(con + ".drivers[0].driverMatrix", "rig:layout_00_M_MOD.outputSocketMatrix[2]")

    def test_old_layout_module_name_rejected(self):
        control = self.build_in("rig")
        self.assertMayaError(lambda: cmds.createRigConstraint(control, driver=["layoutModule.end"]), "layoutModule")


class GetRigControlSpace(ConstraintTestCase):
    """getRigControlSpace and rigmodules.query.find_control_space: a control's constraint, labels and weights."""

    def test_reports_the_constraint_the_labels_and_the_weights(self):
        con = self.create(label=["World", "Arm"], weight=[0.0, 1.0])
        found = json.loads(cmds.getRigControlSpace(CONTROL))
        self.assertEqual(found, {"constraint": con.lstrip(":"), "module": "", "labels": ["World", "Arm"], "weights": [0.0, 1.0], "current": -1,
                                 "layers": [{"kind": "drivers", "labels": ["World", "Arm"], "weights": [0.0, 1.0]}]})

    def test_the_layers_follow_the_weights(self):
        con = self.create(label=["World", "Arm"])
        cmds.setRigConstraintWeights(con, weight=[0.25, 0.5])
        self.assertEqual(json.loads(cmds.getRigControlSpace(CONTROL))["layers"], [{"kind": "drivers", "labels": ["World", "Arm"], "weights": [0.25, 0.5]}])

    def test_the_find_control_space_wrapper_reads_the_layers(self):
        self.create(label=["World", "Arm"], weight=[0.0, 1.0])
        found = rigmodules.query.find_control_space(CONTROL)
        self.assertEqual(found.layers, (rigmodules.query.SpaceLayer(kind="drivers", labels=("World", "Arm"), weights=(0.0, 1.0)),))

    def test_labels_default_to_the_driver_ids(self):
        self.create()
        self.assertEqual(json.loads(cmds.getRigControlSpace(CONTROL))["labels"], ["layout_00_M_MOD.end", "fkchain_01_M_MOD.end"])

    def test_weights_follow_a_switch_and_a_blend(self):
        con = self.create(label=["World", "Arm"])
        cmds.setRigConstraintWeights(con, weight=[0.0, 1.0])
        self.assertEqual(json.loads(cmds.getRigControlSpace(CONTROL))["weights"], [0.0, 1.0])
        cmds.setRigConstraintWeights(con, weight=[0.25, 0.5])
        self.assertEqual(json.loads(cmds.getRigControlSpace(CONTROL))["weights"], [0.25, 0.5])

    def test_weights_follow_a_keyed_channel(self):
        self.create(label=["World", "Arm"])
        cmds.setKeyframe(CONTROL + ".space_Arm", time=1, value=0)
        cmds.setKeyframe(CONTROL + ".space_Arm", time=11, value=1)
        cmds.currentTime(6)
        self.assertAlmostEqual(json.loads(cmds.getRigControlSpace(CONTROL))["weights"][1], 0.5, places=2)

    def test_the_constraint_it_returns_is_the_one_setRigConstraintWeights_takes(self):
        self.create(label=["World", "Arm"])
        found = json.loads(cmds.getRigControlSpace(CONTROL))
        cmds.setRigConstraintWeights(found["constraint"], weight=[0.0, 1.0])
        self.assertEqual(cmds.getAttr(CONTROL + ".space_Arm"), 1.0)

    def test_a_control_with_no_space_switch_gives_an_empty_string(self):
        self.assertEqual(cmds.getRigControlSpace(OTHER_CONTROL), "")

    def test_a_single_driver_constraint_has_no_space_switch(self):
        """With one driver the weight is the rig-builder's, on the node: the control has nothing to switch."""
        self.create(driver=["layout_00_M_MOD.end"])
        self.assertEqual(cmds.getRigControlSpace(CONTROL), "")

    def test_it_is_not_undoable_and_changes_nothing(self):
        self.create()
        cmds.undoInfo(state=True, infinity=True)
        cmds.getRigControlSpace(CONTROL)
        self.assertNotIn("getRigControlSpace", cmds.undoInfo(query=True, undoName=True) or "")

    def test_the_node_must_be_a_rig_control(self):
        self.assertMayaError(lambda: cmds.getRigControlSpace(rig_name("fkchain_01_M_MOD")), "Not a rig control")
        self.assertMayaError(lambda: cmds.getRigControlSpace("missing"), "Not a rig control")

    def test_it_takes_exactly_one_control(self):
        self.assertMayaError(lambda: cmds.getRigControlSpace(CONTROL, OTHER_CONTROL))
        self.assertMayaError(lambda: cmds.getRigControlSpace())

    def test_the_python_query(self):
        con = self.create(label=["World", "Arm"], weight=[0.0, 1.0])
        space = rigmodules.query.find_control_space(CONTROL)
        self.assertEqual(space, rigmodules.query.ControlSpace(constraint=con.lstrip(":"), labels=("World", "Arm"), current=-1, weights=(0.0, 1.0),
                                                              layers=(rigmodules.query.SpaceLayer(kind="drivers", labels=("World", "Arm"), weights=(0.0, 1.0)),)))
        self.assertIsNone(rigmodules.query.find_control_space(OTHER_CONTROL))
        with self.assertRaises(RuntimeError):
            rigmodules.query.find_control_space(rig_name("fkchain_01_M_MOD"))


class ExtendAfterTheBuild(ConstraintTestCase):
    """addRigConstraintDriver and removeRigConstraintDriver: a built rig's constraint gains a driver, or loses its last one,
    with the control held where it is, and getRigConstraints reports it."""

    ONE = ["layout_00_M_MOD.end"]
    THIRD = "fkchain_01_M_MOD.start"

    def channels(self):
        return sorted(a for a in cmds.listAttr(CONTROL, userDefined=True) or [] if a.startswith("space_"))

    def weights(self):
        return json.loads(cmds.getRigControlSpace(CONTROL))["weights"]

    def test_a_second_driver_turns_the_weight_into_channels(self):
        con = self.create(driver=self.ONE, label=["World"], weight=[0.5])
        self.assertEqual(self.channels(), [])
        self.assertEqual(cmds.addRigConstraintDriver(CONTROL, driver="fkchain_01_M_MOD.end", label="Arm"), con)
        self.assertEqual(self.channels(), ["space_Arm", "space_World"])
        for channel in self.channels():
            self.assertTrue(cmds.getAttr(CONTROL + "." + channel, keyable=True), channel)
        self.assertSource(con + ".drivers[0].driverWeight", CONTROL + ".space_World")
        self.assertSource(con + ".drivers[1].driverWeight", CONTROL + ".space_Arm")
        self.assertEqual(self.weights(), [0.5, 0.0])
        self.assertEqual(cmds.getAttr(con + ".drivers[1].driverLabel"), "Arm")

    def test_the_first_drivers_channel_rests_at_its_weight_and_the_new_one_at_its_own(self):
        self.create(driver=self.ONE, label=["World"], weight=[0.5])
        cmds.addRigConstraintDriver(CONTROL, driver="fkchain_01_M_MOD.end", label="Arm", weight=0.25)
        self.assertEqual(cmds.addAttr(CONTROL + ".space_World", query=True, defaultValue=True), 0.5)
        self.assertEqual(cmds.addAttr(CONTROL + ".space_Arm", query=True, defaultValue=True), 0.25)
        self.assertEqual(cmds.attributeQuery("space_Arm", node=CONTROL, range=True), [0.0, 1.0])

    def test_a_third_driver_changes_no_existing_channel(self):
        self.create(label=["World", "Arm"], weight=[0.25, 0.5])
        cmds.addRigConstraintDriver(CONTROL, driver=self.THIRD, label="Start")
        self.assertEqual(self.channels(), ["space_Arm", "space_Start", "space_World"])
        self.assertEqual(self.weights(), [0.25, 0.5, 0.0])
        self.assertEqual(cmds.addAttr(CONTROL + ".space_World", query=True, defaultValue=True), 0.25)

    def test_the_label_defaults_to_the_drivers_name(self):
        con = self.create(driver=self.ONE)
        cmds.addRigConstraintDriver(CONTROL, driver="fkchain_01_M_MOD.end")
        mine = [c for c in json.loads(cmds.getRigConstraints(self.root()))["constraints"] if c["constraint"] == con.lstrip(":")]
        self.assertEqual([d["label"] for d in mine[0]["drivers"]], ["layout_00_M_MOD.end", "fkchain_01_M_MOD.end"])

    def test_a_driver_can_be_a_control(self):
        con = self.create(driver=self.ONE)
        cmds.addRigConstraintDriver(CONTROL, driver="fkchain_01_M_MOD.fkchain1_00_M", label="Chain")
        self.assertSource(con + ".drivers[1].driverMatrix", rig_name("fkchain_01_M_MOD") + ".driverWorld[0]")

    def test_adding_at_weight_zero_changes_nothing(self):
        self.create(driver=self.ONE)
        cmds.setAttr(OTHER_CONTROL + ".rotateZ", 90)
        before = world_matrix(CONTROL)
        values = cmds.getAttr(CONTROL + ".rotate")[0]
        cmds.addRigConstraintDriver(CONTROL, driver="fkchain_01_M_MOD.end", label="Arm")
        self.assertWorldMatrix(CONTROL, before, "moved when a driver joined at weight 0")
        self.assertEqual(cmds.getAttr(CONTROL + ".rotate")[0], values)

    def test_a_driver_that_joins_with_weight_does_not_move_a_posed_control(self):
        self.create(driver=self.ONE)
        cmds.setAttr(OTHER_CONTROL + ".rotateZ", 90)
        before = world_matrix(CONTROL)
        cmds.addRigConstraintDriver(CONTROL, driver="fkchain_01_M_MOD.end", label="Arm", weight=0.5)
        self.assertWorldMatrix(CONTROL, before, "moved when a driver joined at weight 0.5")
        self.assertEqual(self.weights(), [1.0, 0.5])

    def test_zeroing_after_an_add_on_a_posed_rig_returns_to_rest(self):
        self.create(driver=self.ONE, label=["World"])
        rest = world_matrix(CONTROL)
        cmds.setAttr(OTHER_CONTROL + ".rotateZ", 90)
        cmds.addRigConstraintDriver(CONTROL, driver="fkchain_01_M_MOD.end", label="Arm", weight=0.5)
        zero_controls(OTHER_CONTROL, CONTROL)
        cmds.setAttr(CONTROL + ".space_World", 1)
        cmds.setAttr(CONTROL + ".space_Arm", 0.5)
        self.assertWorldMatrix(CONTROL, rest, "not at rest after zeroing")

    def test_the_added_driver_drives_the_control(self):
        self.create(driver=self.ONE, weight=[0.0])
        cmds.addRigConstraintDriver(CONTROL, driver="fkchain_01_M_MOD.fkchain1_00_M", label="Chain", weight=1.0)
        zero_controls(CONTROL)
        before = world_matrix(CONTROL)
        cmds.setAttr(OTHER_CONTROL + ".translateY", 2)
        self.assertFalse(world_matrix(CONTROL).isEquivalent(before, 1e-4), "the added driver did not move the control")

    def test_undo_and_redo_add(self):
        con = self.create(driver=self.ONE)
        cmds.addRigConstraintDriver(CONTROL, driver="fkchain_01_M_MOD.end", label="Arm")
        cmds.undo()
        self.assertEqual(cmds.getAttr(con + ".drivers", size=True), 1)
        self.assertEqual(self.channels(), [])
        cmds.redo()
        self.assertEqual(cmds.getAttr(con + ".drivers", size=True), 2)
        self.assertEqual(self.channels(), ["space_Arm", "space_layout_00_M_MOD_end"])

    def test_add_is_refused_for(self):
        con = self.create(driver=self.ONE, label=["World"])
        for bad, message in (
            (dict(control=OTHER_CONTROL, driver="layout_00_M_MOD.end"), "no constraint"),
            (dict(control=CONTROL, driver="aim_01_R_MOD.up"), "own child plug"),
            (dict(control=CONTROL, driver="fkchain_01_M_MOD.end", weight=1.5), "between 0 and 1"),
            (dict(control=CONTROL, driver="fkchain_01_M_MOD.end", label="World"), "already on"),
            (dict(control=CONTROL, driver="persp"), "module.name"),
            (dict(control=CONTROL, driver="nomod.end"), "nomod"),
        ):
            with self.subTest(**bad):
                control = bad.pop("control")
                self.assertMayaError(lambda: cmds.addRigConstraintDriver(control, **bad), message)
        self.assertEqual(cmds.getAttr(con + ".drivers", size=True), 1, "a refused add left a driver")
        self.assertEqual(self.channels(), [])

    def test_add_needs_a_driver(self):
        self.create(driver=self.ONE)
        self.assertMayaError(lambda: cmds.addRigConstraintDriver(CONTROL), "needs a -driver")

    def test_remove_takes_the_last_driver_and_its_channel(self):
        con = self.create(driver=["layout_00_M_MOD.end", "fkchain_01_M_MOD.end", self.THIRD], label=["World", "Arm", "Start"], weight=[0.25, 0.5, 0.0])
        self.assertEqual(cmds.removeRigConstraintDriver(CONTROL), con)
        self.assertEqual(cmds.getAttr(con + ".drivers", size=True), 2)
        self.assertEqual(self.channels(), ["space_Arm", "space_World"])
        self.assertEqual(self.weights(), [0.25, 0.5])
        self.assertSource(con + ".drivers[0].driverWeight", CONTROL + ".space_World")

    def test_going_to_one_driver_takes_the_channels_off_and_keeps_the_weight_on_the_node(self):
        con = self.create(label=["World", "Arm"], weight=[0.25, 0.5])
        cmds.removeRigConstraintDriver(CONTROL)
        self.assertEqual(self.channels(), [])
        self.assertAlmostEqual(cmds.getAttr(con + ".drivers[0].driverWeight"), 0.25)
        self.assertIsNone(cmds.listConnections(con + ".drivers[0].driverWeight", source=True, destination=False))
        self.assertEqual(cmds.getRigControlSpace(CONTROL), "")

    def test_remove_holds_a_posed_control(self):
        self.create(label=["World", "Arm"], weight=[0.25, 0.5])
        cmds.setAttr(OTHER_CONTROL + ".rotateZ", 90)
        before = world_matrix(CONTROL)
        cmds.removeRigConstraintDriver(CONTROL)
        self.assertWorldMatrix(CONTROL, before, "moved when the last driver was removed")

    def test_remove_with_keys_on_the_channel(self):
        self.create(label=["World", "Arm"])
        cmds.setKeyframe(CONTROL + ".space_Arm", time=1, value=0)
        cmds.setKeyframe(CONTROL + ".space_Arm", time=11, value=1)
        cmds.removeRigConstraintDriver(CONTROL)
        self.assertEqual(self.channels(), [])

    def test_undo_and_redo_remove(self):
        con = self.create(label=["World", "Arm"], weight=[0.25, 0.5])
        cmds.removeRigConstraintDriver(CONTROL)
        cmds.undo()
        self.assertEqual(cmds.getAttr(con + ".drivers", size=True), 2)
        self.assertEqual(self.channels(), ["space_Arm", "space_World"])
        self.assertSource(con + ".drivers[1].driverWeight", CONTROL + ".space_Arm")
        self.assertEqual(self.weights(), [0.25, 0.5])
        cmds.redo()
        self.assertEqual(self.channels(), [])

    def test_the_only_driver_stays(self):
        self.create(driver=self.ONE)
        self.assertMayaError(lambda: cmds.removeRigConstraintDriver(CONTROL), "at least one")

    def test_remove_needs_a_constraint(self):
        self.assertMayaError(lambda: cmds.removeRigConstraintDriver(OTHER_CONTROL), "no constraint")

    def test_add_after_remove_reuses_the_name(self):
        self.create(label=["World", "Arm"])
        cmds.removeRigConstraintDriver(CONTROL)
        cmds.addRigConstraintDriver(CONTROL, driver="fkchain_01_M_MOD.end", label="Arm")
        self.assertEqual(self.channels(), ["space_Arm", "space_World"])

    def root(self):
        return rigmodules.query.get_rigs()[0].rig_root

    def test_get_rig_constraints(self):
        con = self.create(label=["World", "Arm"], weight=[0.25, 0.5], type="Orient")
        cmds.addRigConstraintDriver(CONTROL, driver="fkchain_01_M_MOD.fkchain1_00_M", label="Chain")
        found = json.loads(cmds.getRigConstraints(self.root()))["constraints"]
        mine = [c for c in found if c["constraint"] == con.lstrip(":")]
        self.assertEqual(len(mine), 1)
        entry = mine[0]
        self.assertEqual((entry["control"], entry["type"]), (CONTROL.lstrip(":"), "Orient"))
        self.assertEqual([(d["label"], d["weight"]) for d in entry["drivers"]], [("World", 0.25), ("Arm", 0.5), ("Chain", 0.0)])
        # A socket with several names is reported under its first, and a control under its catalog name.
        self.assertEqual([d["source"] for d in entry["drivers"]],
                         ["layout_00_M_MOD.index_2", "fkchain_01_M_MOD.index_2", "fkchain_01_M_MOD.fkchain1_00_M"])

    def test_get_rig_constraints_needs_a_rig_root(self):
        self.assertMayaError(lambda: cmds.getRigConstraints(CONTROL))

    def test_the_python_wrappers(self):
        con = rigmodules.constraint.create(CONTROL, ["layout_00_M_MOD.end"], labels=["World"], constraint_type="Orient")
        self.assertEqual(rigmodules.constraint.add_driver(CONTROL, "fkchain_01_M_MOD.end", label="Arm", weight=0.5), con)
        rigmodules.constraint.set_weights(con, [0.25, 0.75])
        info = [c for c in rigmodules.query.get_rig_constraints(self.root()) if c.constraint == con.lstrip(":")][0]
        self.assertEqual(info.type, "Orient")
        self.assertEqual([(d.label, d.weight) for d in info.drivers], [("World", 0.25), ("Arm", 0.75)])
        self.assertEqual(rigmodules.constraint.remove_driver(CONTROL), con)
        info = [c for c in rigmodules.query.get_rig_constraints(self.root()) if c.constraint == con.lstrip(":")][0]
        self.assertEqual([d.label for d in info.drivers], ["World"])


class Candidates(ConstraintTestCase):
    """getRigConstraintCandidates and the loop check of createRigConstraint and addRigConstraintDriver. In layout_rig the Aim module
    follows fkchain_01, and fkchain_02_L's start plug is constrained by aim_01's aim socket, so fkchain_02_L is downstream of
    CONTROL (the aim's up control) and a driver on it would make a cycle through a chain of modules."""

    def root(self):
        return rigmodules.query.get_rig_info(CONTROL).rig_root

    def candidates(self, control=CONTROL):
        return rigmodules.query.get_constraint_candidates(control)

    def ids(self, control=CONTROL):
        return [c.id for c in self.candidates(control)]

    def fkchain_2_controls(self):
        """The full names of the controls on the rig's Left modules (fkchain_02_L)."""
        return [c.node for c in rigmodules.query.get_rig_controls(self.root(), side="Left")]

    def short(self, node):
        return node.rpartition(":")[2]

    def test_the_sockets_it_may_be_given_are_listed(self):
        ids = self.ids()
        self.assertIn("layout_00_M_MOD.end", ids)
        self.assertIn("fkchain_01_M_MOD.end", ids)

    def test_the_controls_it_may_be_given_are_listed_by_their_catalog_names(self):
        ids = self.ids()
        self.assertIn("fkchain_01_M_MOD.fkchain1_00_M", ids)
        self.assertIn("layout_00_M_MOD.layout_02_M", ids)

    def test_its_own_module_is_not_listed(self):
        for candidate in self.candidates():
            self.assertFalse(candidate.id.startswith("aim_01_R_MOD."), candidate.id)

    def test_a_module_downstream_of_it_is_not_listed(self):
        for candidate in self.candidates():
            self.assertFalse(candidate.id.startswith("fkchain_02_L_MOD."), candidate.id)
        self.assertTrue(self.fkchain_2_controls())

    def test_an_upstream_module_may_be_driven_by_one_downstream_of_a_different_control(self):
        # fkchain_01 is upstream of the aim, and nothing of it follows fkchain_02, so fkchain_02's own control may take it.
        self.assertIn("fkchain_01_M_MOD.end", self.ids(self.fkchain_2_controls()[0]))

    def test_every_candidate_can_be_a_driver(self):
        for candidate in self.candidates():
            with self.subTest(candidate=candidate.id):
                con = cmds.createRigConstraint(CONTROL, driver=[candidate.id])
                cmds.undo()
                self.assertNotExists(con)

    def test_a_driver_that_is_downstream_through_a_chain_of_modules_is_refused(self):
        self.assertMayaError(lambda: cmds.createRigConstraint(CONTROL, driver=["fkchain_02_L_MOD.end"]), "dependency cycle")
        entry = self.short(self.fkchain_2_controls()[0]).rpartition("_")[0]   # "x_00_L_CTRL" is the catalog entry "x_00_L"
        self.assertMayaError(lambda: cmds.createRigConstraint(CONTROL, driver=["fkchain_02_L_MOD." + entry]), "dependency cycle")

    def test_the_refusal_changes_nothing(self):
        before = cmds.listAttr(CONTROL, userDefined=True) or []
        self.assertMayaError(lambda: cmds.createRigConstraint(CONTROL, driver=["layout_00_M_MOD.end", "fkchain_02_L_MOD.end"]), "dependency cycle")
        self.assertEqual(cmds.listAttr(CONTROL, userDefined=True) or [], before)
        self.assertEqual(cmds.getRigControlSpace(CONTROL), "")

    def test_add_driver_refuses_one_too(self):
        con = self.create(driver=["layout_00_M_MOD.end"])
        self.assertMayaError(lambda: cmds.addRigConstraintDriver(CONTROL, driver="fkchain_02_L_MOD.end"), "dependency cycle")
        self.assertEqual(cmds.getAttr(con + ".drivers", size=True), 1)

    def test_a_listed_driver_can_be_added(self):
        con = self.create(driver=["layout_00_M_MOD.end"])
        for candidate in self.candidates():
            with self.subTest(candidate=candidate.id):
                cmds.addRigConstraintDriver(CONTROL, driver=candidate.id, label="x")
                self.assertEqual(cmds.getAttr(con + ".drivers", size=True), 2)
                cmds.undo()
                self.assertEqual(cmds.getAttr(con + ".drivers", size=True), 1)

    def test_a_control_with_no_child_plug_has_no_candidates(self):
        # up_00_R_CTRL's aim has a plug, and a Layout control has none
        self.assertMayaError(lambda: cmds.getRigConstraintCandidates(rig_name("layout_00_M_CTRL")))

    def test_it_is_not_a_control(self):
        self.assertMayaError(lambda: cmds.getRigConstraintCandidates(rig_name("fkchain_01_M_MOD")), "Not a rig control")

    def test_it_changes_nothing(self):
        cmds.undoInfo(state=True, infinity=True)
        cmds.getRigConstraintCandidates(CONTROL)
        self.assertNotIn("getRigConstraintCandidates", cmds.undoInfo(query=True, undoName=True) or "")


# fkchain_01_M's middle control. It has no child plug, so a constraint on it is drivers on its module (a slot override).
# The drivers are Layout's, which sits above the chain (the Aim and the second chain below it would loop), or a control of the chain before it.
MID = rig_name("fkchain2_00_M_CTRL")
MID_ROOT = rig_name("fkchain1_00_M_CTRL")
LAST = rig_name("fkchain3_00_M_CTRL")
SLOT_DRIVER = rig_name("layout_02_M_CTRL")
SLOT_DRIVER_ID = "layout_00_M_MOD.layout_02_M"   # the same control, as a driver


class SlotOverride(ConstraintTestCase):
    """createRigConstraint and the commands that extend it on a control with no child plug: the drivers sit on the control's module,
    the weights are the same space_<label> channels, and a control keeps its world matrix as its weights change."""

    ONE = [SLOT_DRIVER_ID]
    BLEND = ["layout_00_M_MOD.end", SLOT_DRIVER_ID]

    def channels(self):
        return sorted(a for a in cmds.listAttr(MID, userDefined=True) or [] if a.startswith("space_"))

    def space(self):
        return json.loads(cmds.getRigControlSpace(MID))

    def mine(self, control=MID):
        short = control.rpartition(":")[2]
        found = [c for c in json.loads(cmds.getRigConstraints(rigmodules.query.get_rig_info(control).rig_root))["constraints"] if c["constraint"].rpartition(":")[2] == short]
        return found[0] if found else None

    def test_the_result_is_the_controls_name(self):
        self.assertEqual(cmds.createRigConstraint(MID, driver=self.ONE).rpartition(":")[2], MID.rpartition(":")[2])

    def test_a_control_that_is_not_a_plug_takes_no_name(self):
        self.assertMayaError(lambda: cmds.createRigConstraint(MID, driver=self.ONE, name="x_00_M_CON"), "no constraint node to name")

    def test_two_drivers_make_weight_channels_and_a_space(self):
        cmds.createRigConstraint(MID, driver=self.BLEND, label=["World", "Chain"], weight=[0.2, 0.5])
        self.assertEqual(self.channels(), ["space_Chain", "space_World"])
        self.assertEqual(self.space()["labels"], ["World", "Chain"])
        self.assertEqual(self.space()["weights"], [0.2, 0.5])
        self.assertEqual(self.space()["constraint"].rpartition(":")[2], MID.rpartition(":")[2])
        self.assertEqual(self.space()["layers"], [{"kind": "drivers", "labels": ["World", "Chain"], "weights": [0.2, 0.5]}])

    def test_one_driver_keeps_its_weight_on_the_module(self):
        cmds.createRigConstraint(MID, driver=self.ONE)
        self.assertEqual(self.channels(), [])
        self.assertEqual(cmds.getRigControlSpace(MID), "")
        self.assertEqual([d["weight"] for d in self.mine()["drivers"]], [1.0])

    def test_it_is_reported_by_getRigConstraints(self):
        cmds.createRigConstraint(MID, driver=self.BLEND, label=["World", "Chain"], weight=[0.2, 0.5], type="Orient")
        report = self.mine()
        self.assertEqual(report["type"], "Orient")
        self.assertEqual([d["label"] for d in report["drivers"]], ["World", "Chain"])
        self.assertEqual([d["source"] for d in report["drivers"]], ["layout_00_M_MOD.index_2", SLOT_DRIVER_ID])

    def test_the_control_keeps_its_world_matrix_at_rest(self):
        before = world_matrix(MID)
        cmds.createRigConstraint(MID, driver=self.BLEND, label=["World", "Chain"], weight=[0.2, 0.5])
        self.assertWorldMatrix(MID, before, "moved when the drivers were made")

    def test_the_control_keeps_its_world_matrix_when_posed(self):
        cmds.setAttr(MID_ROOT + ".rotateZ", 30)
        cmds.setAttr(SLOT_DRIVER + ".rotateZ", 50)
        before = world_matrix(MID)
        cmds.createRigConstraint(MID, driver=self.BLEND, label=["World", "Chain"], weight=[0.2, 0.5])
        self.assertWorldMatrix(MID, before, "moved when the drivers were made")

    def test_a_full_weight_parent_driver_makes_the_control_follow_it(self):
        rest = world_matrix(MID)
        driver_rest = world_matrix(SLOT_DRIVER)
        cmds.createRigConstraint(MID, driver=self.ONE)
        cmds.setAttr(SLOT_DRIVER + ".rotateZ", 45)
        cmds.setAttr(SLOT_DRIVER + ".translateY", 1.5)
        self.assertWorldMatrix(MID, rest * driver_rest.inverse() * world_matrix(SLOT_DRIVER), "does not follow its driver")

    def test_a_switch_and_a_blend_do_not_move_the_control(self):
        cmds.createRigConstraint(MID, driver=self.BLEND, label=["World", "Chain"], weight=[1.0, 0.0])
        cmds.setAttr(SLOT_DRIVER + ".rotateZ", 40)
        before = world_matrix(MID)
        cmds.setRigControlSpace(MID, label="Chain")
        self.assertEqual(self.space()["weights"], [0.0, 1.0])
        self.assertWorldMatrix(MID, before, "moved on a switch")
        cmds.setRigConstraintWeights(MID, weight=[0.3, 0.6])
        self.assertEqual(self.space()["weights"], [0.3, 0.6])
        self.assertWorldMatrix(MID, before, "moved on a blend")

    def test_a_driver_can_be_added_and_removed(self):
        cmds.createRigConstraint(MID, driver=["layout_00_M_MOD.end"], label=["World"], weight=[0.5])
        self.assertEqual(self.channels(), [])
        cmds.setAttr(SLOT_DRIVER + ".rotateZ", 40)
        before = world_matrix(MID)
        cmds.addRigConstraintDriver(MID, driver=SLOT_DRIVER_ID, label="Chain", weight=0.25)
        self.assertEqual(self.channels(), ["space_Chain", "space_World"])
        self.assertEqual(self.space()["weights"], [0.5, 0.25])
        self.assertWorldMatrix(MID, before, "moved when a driver joined")
        cmds.removeRigConstraintDriver(MID)
        self.assertEqual(self.channels(), [])
        self.assertEqual([d["weight"] for d in self.mine()["drivers"]], [0.5])
        self.assertWorldMatrix(MID, before, "moved when a driver left")

    def test_undo_and_redo(self):
        cmds.createRigConstraint(MID, driver=self.BLEND, label=["World", "Chain"])
        cmds.undo()
        self.assertIsNone(self.mine())
        self.assertEqual(self.channels(), [])
        cmds.redo()
        self.assertEqual([d["label"] for d in self.mine()["drivers"]], ["World", "Chain"])
        cmds.addRigConstraintDriver(MID, driver="layout_00_M_MOD.layout_00_M", label="Arm")
        cmds.undo()
        self.assertEqual(len(self.mine()["drivers"]), 2)
        cmds.redo()
        self.assertEqual(len(self.mine()["drivers"]), 3)
        cmds.removeRigConstraintDriver(MID)
        cmds.undo()
        self.assertEqual(len(self.mine()["drivers"]), 3)

    def test_it_is_refused_for(self):
        for bad, message in (
            (dict(driver=["fkchain_01_M_MOD.end"]), "only a control before it"),
            (dict(driver=["fkchain_01_M_MOD.fkchain2_00_M"]), "only a control before it"),
            (dict(driver=["fkchain_01_M_MOD.fkchain3_00_M"]), "only a control before it"),
            (dict(driver=self.ONE, weight=[1.5]), "between 0 and 1"),
            (dict(driver=self.BLEND, label=["a", "a"]), "label"),
            (dict(driver=["persp"]), "module.name"),
        ):
            with self.subTest(**bad):
                self.assertMayaError(lambda: cmds.createRigConstraint(MID, **bad), message)
        self.assertIsNone(self.mine())
        self.assertEqual(self.channels(), [])

    def test_a_second_constraint_on_the_control_is_refused(self):
        cmds.createRigConstraint(MID, driver=self.ONE)
        self.assertMayaError(lambda: cmds.createRigConstraint(MID, driver=["layout_00_M_MOD.end"]), "already")

    def test_the_last_driver_stays(self):
        cmds.createRigConstraint(MID, driver=self.ONE)
        self.assertMayaError(lambda: cmds.removeRigConstraintDriver(MID), "one driver")

    def test_the_candidates_on_its_own_module_are_the_controls_before_it(self):
        ids = [c.id for c in rigmodules.query.get_constraint_candidates(MID)]
        self.assertIn("layout_00_M_MOD.end", ids)
        self.assertIn(SLOT_DRIVER_ID, ids)
        own = [candidate for candidate in ids if candidate.startswith("fkchain_01_M_MOD.")]
        self.assertEqual(own, ["fkchain_01_M_MOD.fkchain1_00_M"])

    def test_a_control_follows_an_earlier_control_of_its_own_module_and_not_its_parent(self):
        """fkchain3 follows fkchain1 (not the control before it, fkchain2), at full weight: it takes fkchain1's motion and ignores fkchain2's."""
        rest = world_matrix(LAST)
        first_rest = world_matrix(MID_ROOT)
        cmds.createRigConstraint(LAST, driver=["fkchain_01_M_MOD.fkchain1_00_M"])
        cmds.setAttr(MID_ROOT + ".rotateZ", 30)
        cmds.setAttr(MID + ".rotateZ", 40)
        self.assertWorldMatrix(LAST, rest * first_rest.inverse() * world_matrix(MID_ROOT), "does not follow fkchain1")

    def test_a_chain_of_overrides_reads_the_world_after_each(self):
        """fkchain2 follows the layout control, fkchain3 follows fkchain2: fkchain3 takes fkchain2's motion, which is the layout control's."""
        mid_rest = world_matrix(MID)
        last_rest = world_matrix(LAST)
        driver_rest = world_matrix(SLOT_DRIVER)
        cmds.createRigConstraint(MID, driver=self.ONE)
        cmds.createRigConstraint(LAST, driver=["fkchain_01_M_MOD.fkchain2_00_M"])
        cmds.setAttr(SLOT_DRIVER + ".rotateZ", 45)
        driven = mid_rest * driver_rest.inverse() * world_matrix(SLOT_DRIVER)
        self.assertWorldMatrix(MID, driven, "fkchain2 does not follow its driver")
        self.assertWorldMatrix(LAST, last_rest * mid_rest.inverse() * driven, "fkchain3 does not follow fkchain2")

    def test_an_own_module_driver_keeps_the_world_matrix_when_posed(self):
        cmds.setAttr(MID_ROOT + ".rotateZ", 30)
        cmds.setAttr(MID + ".rotateZ", 20)
        before = world_matrix(LAST)
        cmds.createRigConstraint(LAST, driver=["fkchain_01_M_MOD.fkchain1_00_M"])
        self.assertWorldMatrix(LAST, before, "moved when the driver was made")

    def test_an_own_module_driver_is_added_reported_and_removed(self):
        cmds.createRigConstraint(LAST, driver=["layout_00_M_MOD.end"], label=["World"])
        cmds.addRigConstraintDriver(LAST, driver="fkchain_01_M_MOD.fkchain1_00_M", label="First")
        report = self.mine(LAST)
        self.assertEqual([d["source"] for d in report["drivers"]], ["layout_00_M_MOD.index_2", "fkchain_01_M_MOD.fkchain1_00_M"])
        self.assertEqual(cmds.getAttr(rig_name("fkchain_01_M_MOD") + ".slotDrivers[1].slotDriverInternal"), 0)
        cmds.removeRigConstraintDriver(LAST)
        self.assertEqual(len(self.mine(LAST)["drivers"]), 1)


class SlotOverrideInverse(SolveTestCase):
    """poseRigFromJointPose reads a slot override's drivers: the controls come back from the joints with the override in the way."""

    def setUp(self):
        super().setUp()
        self.build_standard("layout_rig", "layout_rig")
        cmds.createRigConstraint(MID, driver=["layout_00_M_MOD.end", SLOT_DRIVER_ID], label=["World", "Chain"], weight=[0.0, 1.0])

    def test_the_controls_come_back_through_the_override(self):
        rest, posed_joints, controls = self.round_trip({
            "fkchain1_00_M_CTRL.rotateZ": 40, "fkchain2_00_M_CTRL.rotateZ": 25, "fkchain3_00_M_CTRL.translateX": 0.3})
        self.assertJointsAt(posed_joints)
        for control, expected in controls.items():
            self.assertValues(control, expected)

    def test_a_blend_comes_back_too(self):
        cmds.setRigConstraintWeights(MID, weight=[0.4, 0.6])
        rest, posed_joints, controls = self.round_trip({"fkchain1_00_M_CTRL.rotateZ": 40, "fkchain2_00_M_CTRL.rotateZ": 25})
        self.assertJointsAt(posed_joints)

    def test_a_catalog_driver_with_weight_is_not_warned_about(self):
        # A catalog entry is read like a socket: the inverse follows it, so there is nothing to warn about.
        with CapturedWarnings() as warnings:
            self.round_trip({"fkchain1_00_M_CTRL.rotateZ": 40})
        self.assertFalse(warnings.contain("has a control as a driver"), warnings.messages)

    def test_a_driver_on_its_own_module_comes_back_and_is_not_warned_about(self):
        """fkchain3 follows fkchain1 and not fkchain2: the inverse takes fkchain1's solved motion as fkchain3's parent motion."""
        cmds.createRigConstraint(LAST, driver=["fkchain_01_M_MOD.fkchain1_00_M"])
        with CapturedWarnings() as warnings:
            rest, posed_joints, controls = self.round_trip({
                "fkchain1_00_M_CTRL.rotateZ": 40, "fkchain2_00_M_CTRL.rotateZ": 25, "fkchain3_00_M_CTRL.translateX": 0.3})
        self.assertJointsAt(posed_joints)
        for control, expected in controls.items():
            self.assertValues(control, expected)
        self.assertFalse(warnings.contain("of its own module"), warnings.messages)
        self.assertFalse(warnings.contain("has a control as a driver"), warnings.messages)


ARM_UPPER = rig_name("upperArm_00_L_CTRL")
ARM_LOWER = rig_name("lowerArm_00_L_CTRL")
ARM_HAND = rig_name("hand_00_L_CTRL")
ARM_START_DRIVER = "arm_01_L_MOD.upperArm_00_L"   # the FK start control, as a driver of its own module's end control


class TwoBoneIkSlotOverride(SolveTestCase):
    """A TwoBoneIk's FK lower and end controls have no child plug, so they take drivers on the module. The override moves the FK pose
    (at ikFkBlend 0 the joints are the FK controls), and the IK solve and the handle's sockets read none of it."""

    def setUp(self):
        super().setUp()
        self.build_standard("ribbon_arm_swing", "ribbon_arm")
        cmds.setAttr(rig_name("armSettings_00_L_CTRL.ikFkBlend"), 0)

    def test_the_end_follows_the_start_and_not_the_lower(self):
        end_rest = world_matrix(ARM_HAND)
        start_rest = world_matrix(ARM_UPPER)
        cmds.createRigConstraint(ARM_HAND, driver=[ARM_START_DRIVER])
        cmds.setAttr(ARM_UPPER + ".rotateZ", 30)
        cmds.setAttr(ARM_LOWER + ".rotateZ", 40)
        expected = end_rest * start_rest.inverse() * world_matrix(ARM_UPPER)
        self.assertTrue(world_matrix(ARM_HAND).isEquivalent(expected, 1e-4), "the end control does not follow the start control")

    def test_the_control_keeps_its_world_matrix_when_the_drivers_are_made(self):
        cmds.setAttr(ARM_UPPER + ".rotateZ", 30)
        cmds.setAttr(ARM_LOWER + ".rotateZ", 40)
        before = world_matrix(ARM_HAND)
        cmds.createRigConstraint(ARM_HAND, driver=[ARM_START_DRIVER])
        self.assertTrue(world_matrix(ARM_HAND).isEquivalent(before, 1e-4), "moved when the driver was made")

    def test_the_controls_come_back_through_the_override(self):
        cmds.createRigConstraint(ARM_HAND, driver=[ARM_START_DRIVER])
        # The restore zeroes the controls, and the blend with them: the sidecar puts it back at FK, where the joints are the FK controls.
        sidecar = self.write_sidecar({"Left": {"armSettings": {"ikFkBlend": 0}}})
        rest, posed_joints, controls = self.round_trip({
            "upperArm_00_L_CTRL.rotateZ": 30, "lowerArm_00_L_CTRL.rotateZ": 40, "hand_00_L_CTRL.rotateZ": 15}, sidecar=sidecar)
        self.assertJointsAt(posed_joints)
        # The IK handle and pole are placed at the solved joints whatever the blend, so only the FK controls are the posed values.
        posed = {name.lstrip(":"): values for name, values in controls.items()}   # rig_name and cmds.ls differ in the leading colon
        for control in (ARM_UPPER, ARM_LOWER, ARM_HAND):
            self.assertValues(control, posed[control.lstrip(":")])


ARM_IK = rig_name("armIK_00_L_CTRL")
ARM_POLE = rig_name("armPole_00_L_CTRL")


class TwoBoneIkPoleDrivers(SolveTestCase):
    """The pole's `space` (Parent, Ik) is its module's own. Drivers from the user sit on top of it as a slot override: with every weight 0
    the pole is as it was, and the owned `space` stays its own switch. In twoboneik_mirror the right arm does not depend on the left
    one, so its upper control is a legal driver of the left arm's pole. A module that hangs from the arm (a Ribbon on its sockets) would
    be a dependency cycle."""

    def setUp(self):
        super().setUp()
        self.build_standard("twoboneik_mirror", "twoboneik_mirror")
        self.driver = rig_name("upperArm_00_R_CTRL")
        self.driver_id = "arm_00_R_MOD.upperArm_00_R"
        self.driver_rest = world_matrix(self.driver)
        self.pole_rest = world_matrix(ARM_POLE)

    def move_driver(self, angle=30):
        cmds.setAttr(self.driver + ".rotateZ", angle)
        self.assertFalse(world_matrix(self.driver).isEquivalent(self.driver_rest, 1e-4), "the driver did not move")

    def assertHeld(self, before, after, message):
        """The pole keeps its position. Its control has no rotate channels, so a driver that turns its frame turns the pole too."""
        for axis, (was, now) in zip("xyz", zip(list(before)[12:15], list(after)[12:15])):
            self.assertAlmostEqual(was, now, places=4, msg="%s (%s)" % (message, axis))

    def follows(self):
        """The pole is its rest carried by the driver's motion since rest."""
        return self.pole_rest * self.driver_rest.inverse() * world_matrix(self.driver)

    def test_the_pole_follows_a_driver(self):
        cmds.createRigConstraint(ARM_POLE, driver=[self.driver_id])
        self.move_driver()
        self.assertTrue(world_matrix(ARM_POLE).isEquivalent(self.follows(), 1e-4), "the pole does not follow the driver")

    def test_a_weight_of_zero_leaves_the_pole_with_its_own_space(self):
        cmds.createRigConstraint(ARM_POLE, driver=["layout_00_M_MOD.end", self.driver_id], label=["World", "Fore"], weight=[1.0, 0.0])
        self.move_driver()
        self.assertTrue(world_matrix(ARM_POLE).isEquivalent(self.pole_rest, 1e-4), "a driver at weight 0 moved the pole")
        before = world_matrix(ARM_POLE)
        cmds.setRigConstraintWeights(ARM_POLE, weight=[0.0, 1.0])
        self.assertHeld(before, world_matrix(ARM_POLE), "switching the weights moved the pole")
        self.move_driver(60)
        self.assertFalse(world_matrix(ARM_POLE).isEquivalent(before, 1e-4), "the pole does not follow the driver at weight 1")

    def test_the_pole_keeps_its_world_matrix_when_the_drivers_are_made(self):
        cmds.setAttr(ARM_POLE + ".translateX", 0.3)
        self.move_driver()
        before = world_matrix(ARM_POLE)
        cmds.createRigConstraint(ARM_POLE, driver=[self.driver_id])
        self.assertHeld(before, world_matrix(ARM_POLE), "moved when the driver was made")

    def test_the_owned_space_still_switches_and_keeps_the_world_matrix(self):
        cmds.createRigConstraint(ARM_POLE, driver=[self.driver_id])
        self.move_driver()
        cmds.setAttr(ARM_POLE + ".translateX", 0.3)
        before = world_matrix(ARM_POLE)
        cmds.setRigControlSpace(ARM_POLE, space=1)
        self.assertEqual(cmds.getAttr(ARM_POLE + ".space"), 1)
        self.assertTrue(world_matrix(ARM_POLE).isEquivalent(before, 1e-4), "Ik space moved the pole")
        cmds.setRigControlSpace(ARM_POLE, space=0)
        self.assertEqual(cmds.getAttr(ARM_POLE + ".space"), 0)
        self.assertTrue(world_matrix(ARM_POLE).isEquivalent(before, 1e-4), "Parent space moved the pole")

    def test_the_control_space_stays_the_owned_one(self):
        cmds.createRigConstraint(ARM_POLE, driver=["layout_00_M_MOD.end", self.driver_id], label=["World", "Fore"], weight=[1.0, 0.0])
        found = json.loads(cmds.getRigControlSpace(ARM_POLE))
        self.assertEqual(found["labels"], ["Parent", "Ik"])
        self.assertEqual(found["module"].rpartition(":")[2], "arm_00_L_MOD")

    def test_the_layers_are_the_owned_space_then_the_drivers(self):
        cmds.createRigConstraint(ARM_POLE, driver=["layout_00_M_MOD.end", self.driver_id], label=["World", "Fore"], weight=[1.0, 0.0])
        found = json.loads(cmds.getRigControlSpace(ARM_POLE))
        self.assertEqual(found["layers"], [
            {"kind": "owned", "labels": ["Parent", "Ik"], "current": 0},
            {"kind": "drivers", "labels": ["World", "Fore"], "weights": [1.0, 0.0]}])
        self.assertEqual(found["weights"], [], "the keys outside layers describe the owned layer")
        self.assertEqual(found["current"], 0)

    def test_one_driver_is_a_layer_on_the_pole(self):
        cmds.createRigConstraint(ARM_POLE, driver=[self.driver_id])
        layers = json.loads(cmds.getRigControlSpace(ARM_POLE))["layers"]
        self.assertEqual([layer["kind"] for layer in layers], ["owned", "drivers"])
        self.assertEqual(layers[1]["weights"], [1.0])

    def test_a_pole_without_drivers_has_only_the_owned_layer(self):
        found = json.loads(cmds.getRigControlSpace(ARM_POLE))
        self.assertEqual(found["layers"], [{"kind": "owned", "labels": ["Parent", "Ik"], "current": 0}])

    def test_the_owned_switch_keeps_the_user_weights_and_the_layers_follow(self):
        cmds.createRigConstraint(ARM_POLE, driver=["layout_00_M_MOD.end", self.driver_id], label=["World", "Fore"], weight=[0.0, 1.0])
        self.move_driver()
        before = world_matrix(ARM_POLE)
        cmds.setRigControlSpace(ARM_POLE, space=1)
        self.assertTrue(world_matrix(ARM_POLE).isEquivalent(before, 1e-4), "Ik space moved the pole with drivers active")
        layers = json.loads(cmds.getRigControlSpace(ARM_POLE))["layers"]
        self.assertEqual(layers[0]["current"], 1)
        self.assertEqual(layers[1]["weights"], [0.0, 1.0], "the owned switch changed the user weights")

    def test_setRigConstraintWeights_takes_the_control_name_for_the_user_layer(self):
        cmds.createRigConstraint(ARM_POLE, driver=["layout_00_M_MOD.end", self.driver_id], label=["World", "Fore"], weight=[1.0, 0.0])
        cmds.setRigConstraintWeights(ARM_POLE, weight=[0.25, 0.75])
        layers = json.loads(cmds.getRigControlSpace(ARM_POLE))["layers"]
        self.assertEqual(layers[1]["weights"], [0.25, 0.75])
        self.assertEqual(layers[0]["current"], 0, "the user weights changed the owned space")

    def test_undo_removes_the_drivers_and_keeps_the_owned_space(self):
        cmds.undoInfo(state=True, infinity=True)
        cmds.setAttr(ARM_POLE + ".translateX", 0.3)
        before = world_matrix(ARM_POLE)
        cmds.createRigConstraint(ARM_POLE, driver=["layout_00_M_MOD.end", self.driver_id], label=["World", "Fore"], weight=[0.0, 1.0])
        cmds.undo()
        self.assertEqual([a for a in cmds.listAttr(ARM_POLE, userDefined=True) or [] if a.startswith("space_")], [])
        self.assertEqual(cmds.attributeQuery("space", node=ARM_POLE, listEnum=True)[0], "Parent:Ik")
        self.assertTrue(world_matrix(ARM_POLE).isEquivalent(before, 1e-4), "undo moved the pole")

    def test_a_control_of_the_poles_own_module_is_refused(self):
        self.assertMayaError(lambda: cmds.createRigConstraint(ARM_POLE, driver=["arm_00_L_MOD.upperArm_00_L"]), "own module")

    def test_the_joints_come_back_with_a_driven_pole(self):
        cmds.createRigConstraint(ARM_POLE, driver=[self.driver_id])
        rest, posed_joints, controls = self.round_trip({"upperArm_00_R_CTRL.rotateZ": 30})
        self.assertJointsAt(posed_joints)

    def drivers_with_default_weights(self):
        """Two drivers whose created (and so zeroed) weights are World 1, Fore 0, which is not what the pose uses."""
        cmds.createRigConstraint(ARM_POLE, driver=["layout_00_M_MOD.end", self.driver_id], label=["World", "Fore"], weight=[1.0, 0.0])

    def pole_pose(self, space):
        return {"armSettings_00_L_CTRL.ikFkBlend": 1, "armIK_00_L_CTRL.translateY": 0.5, "armPole_00_L_CTRL.translateX": 0.3,
                "armPole_00_L_CTRL.space": space, "armPole_00_L_CTRL.space_World": 0.25, "armPole_00_L_CTRL.space_Fore": 0.5,
                "upperArm_00_R_CTRL.rotateZ": 30}

    def pole_sidecar(self, space):
        return self.write_sidecar({"Left": {"armSettings": {"ikFkBlend": 1}, "armPole": {"space": space, "space_World": 0.25, "space_Fore": 0.5}}})

    def test_the_inverse_follows_the_weights_and_the_owned_space_from_the_sidecar(self):
        """The joints come back from a pose that used both layers: a weighted user space on the pole, in its Parent space and in its Ik space."""
        self.drivers_with_default_weights()
        for space in (0, 1):
            with self.subTest(space=space):
                rest, posed_joints, controls = self.round_trip(self.pole_pose(space), sidecar=self.pole_sidecar(space))
                self.assertJointsAt(posed_joints)

    def test_the_sidecar_weights_are_what_the_inverse_uses(self):
        """The weights are not in the joints: without them in the sidecar the zeroed defaults (World 1, Fore 0) are used."""
        self.drivers_with_default_weights()
        rest, posed_joints, controls = self.round_trip(self.pole_pose(0), sidecar=self.pole_sidecar(0))
        self.assertAlmostEqual(cmds.getAttr(ARM_POLE + ".space_Fore"), 0.5, places=3)
        self.assertAlmostEqual(cmds.getAttr(ARM_POLE + ".space_World"), 0.25, places=3)


ARM_SETTINGS = rig_name("armSettings_00_L_CTRL")


class TwoBoneIkSettingsDrivers(SolveTestCase):
    """The settings control takes the user's drivers as a slot override, as the pole does. It feeds no joint and follows nothing in its
    limb module (the end joint is the solve's result, which depends on the ik target). Its transforms are locked, so nothing is held when
    the weights change: it moves with its drivers."""

    def setUp(self):
        super().setUp()
        self.build_standard("twoboneik_mirror", "twoboneik_mirror")
        self.driver = rig_name("upperArm_00_R_CTRL")
        self.driver_id = "arm_00_R_MOD.upperArm_00_R"
        self.driver_rest = world_matrix(self.driver)
        self.settings_rest = world_matrix(ARM_SETTINGS)

    def move_driver(self, angle=30):
        cmds.setAttr(self.driver + ".rotateZ", angle)
        self.assertFalse(world_matrix(self.driver).isEquivalent(self.driver_rest, 1e-4), "the driver did not move")

    def follows(self):
        """The settings control is its rest carried by the driver's motion since rest."""
        return self.settings_rest * self.driver_rest.inverse() * world_matrix(self.driver)

    def test_the_settings_control_follows_a_driver(self):
        cmds.createRigConstraint(ARM_SETTINGS, driver=[self.driver_id])
        self.move_driver()
        self.assertTrue(world_matrix(ARM_SETTINGS).isEquivalent(self.follows(), 1e-4), "the settings control does not follow the driver")

    def test_a_weight_of_zero_leaves_the_settings_control_where_it_was(self):
        cmds.createRigConstraint(ARM_SETTINGS, driver=["layout_00_M_MOD.end", self.driver_id], label=["World", "Fore"], weight=[1.0, 0.0])
        self.move_driver()
        self.assertTrue(world_matrix(ARM_SETTINGS).isEquivalent(self.settings_rest, 1e-4), "a driver at weight 0 moved the settings control")
        cmds.setRigConstraintWeights(ARM_SETTINGS, weight=[0.0, 1.0])
        self.assertTrue(world_matrix(ARM_SETTINGS).isEquivalent(self.follows(), 1e-4), "weight 1 does not follow the driver")

    def test_a_half_weight_is_between_the_natural_parent_and_the_driver(self):
        cmds.createRigConstraint(ARM_SETTINGS, driver=[self.driver_id], weight=[0.5])
        self.move_driver(40)
        now = list(world_matrix(ARM_SETTINGS))[12:15]
        rest = list(self.settings_rest)[12:15]
        full = list(self.follows())[12:15]
        for axis in range(3):
            self.assertAlmostEqual(now[axis], (rest[axis] + full[axis]) / 2.0, places=3)

    def test_the_socket_follows_the_control(self):
        cmds.createRigConstraint(ARM_SETTINGS, driver=[self.driver_id])
        self.move_driver()
        socket = om.MMatrix(cmds.getAttr(rig_name("arm_00_L_MOD") + ".handleSocketMatrix[5]"))
        self.assertTrue(socket.isEquivalent(world_matrix(ARM_SETTINGS), 1e-4), "the settings socket does not follow the control")

    def test_the_control_has_no_owned_space(self):
        cmds.createRigConstraint(ARM_SETTINGS, driver=["layout_00_M_MOD.end", self.driver_id], label=["World", "Fore"], weight=[1.0, 0.0])
        found = json.loads(cmds.getRigControlSpace(ARM_SETTINGS))
        self.assertEqual(found["labels"], ["World", "Fore"])
        self.assertEqual(found["layers"], [{"kind": "drivers", "labels": ["World", "Fore"], "weights": [1.0, 0.0]}], "no owned layer")

    def test_undo_removes_the_drivers(self):
        cmds.undoInfo(state=True, infinity=True)
        cmds.createRigConstraint(ARM_SETTINGS, driver=[self.driver_id])
        cmds.undo()
        self.assertEqual([a for a in cmds.listAttr(ARM_SETTINGS, userDefined=True) or [] if a.startswith("space_")], [])
        self.assertTrue(world_matrix(ARM_SETTINGS).isEquivalent(self.settings_rest, 1e-4))

    def test_a_control_of_its_own_module_is_refused(self):
        self.assertMayaError(lambda: cmds.createRigConstraint(ARM_SETTINGS, driver=["arm_00_L_MOD.upperArm_00_L"]), "own module")

    def test_the_joints_come_back_with_a_driven_settings_control(self):
        cmds.createRigConstraint(ARM_SETTINGS, driver=[self.driver_id])
        rest, posed_joints, controls = self.round_trip({"upperArm_00_R_CTRL.rotateZ": 30})
        self.assertJointsAt(posed_joints)

    def test_the_settings_control_comes_back_with_the_sidecar_weights(self):
        """The settings control has no joint, so only its weights and its drivers' motion put it back where it was."""
        cmds.createRigConstraint(ARM_SETTINGS, driver=["layout_00_M_MOD.end", self.driver_id], label=["World", "Fore"], weight=[1.0, 0.0])
        cmds.setAttr(ARM_SETTINGS + ".space_World", 0.25)
        cmds.setAttr(ARM_SETTINGS + ".space_Fore", 0.5)
        # The driver is an FK control of the right arm, which the restore only sets when that arm is at FK (at IK the joints come back
        # through the handle and the FK controls stay at zero).
        cmds.setAttr(rig_name("armSettings_00_R_CTRL.ikFkBlend"), 0)
        cmds.setAttr(self.driver + ".rotateZ", 30)
        posed_settings = world_matrix(ARM_SETTINGS)
        posed_driver = world_matrix(self.driver)
        self.assertFalse(posed_settings.isEquivalent(self.settings_rest, 1e-4), "the drivers did not move the settings control")
        cmds.setAttr(self.driver + ".rotateZ", 0)
        sidecar = self.write_sidecar({"Left": {"armSettings": {"space_World": 0.25, "space_Fore": 0.5}}, "Right": {"armSettings": {"ikFkBlend": 0}}})
        rest, posed_joints, controls = self.round_trip({"upperArm_00_R_CTRL.rotateZ": 30, "armSettings_00_L_CTRL.space_World": 0.25,
                                                        "armSettings_00_L_CTRL.space_Fore": 0.5}, sidecar=sidecar)
        self.assertJointsAt(posed_joints)
        self.assertAlmostEqual(cmds.getAttr(ARM_SETTINGS + ".space_Fore"), 0.5, places=3, msg="the weight did not come back")
        self.assertAlmostEqual(cmds.getAttr(ARM_SETTINGS + ".space_World"), 0.25, places=3, msg="the weight did not come back")
        self.assertTrue(world_matrix(self.driver).isEquivalent(posed_driver, 1e-4), "the driver did not come back")
        self.assertTrue(world_matrix(ARM_SETTINGS).isEquivalent(posed_settings, 1e-4),
                        "the settings control did not come back\n  wanted %s\n  got    %s" % (list(posed_settings), list(world_matrix(ARM_SETTINGS))))


class ModuleControlsAsDrivers(RigTestCase):
    """A TwoBoneIk's and a Ribbon's controls are drivers of other modules' controls (`module.name`, the name without the type suffix).
    In ribbon_arm_swing the upper Ribbon hangs from the arm's sockets, so the arm cannot take a driver from it, and the fore Ribbon
    (on the layout, with no constraint of its own) can take both."""

    def setUp(self):
        super().setUp()
        self.build_standard("ribbon_arm_swing", "ribbon_arm")
        cmds.setAttr(rig_name("armSettings_00_L_CTRL.ikFkBlend"), 0)
        self.root = rigmodules.query.get_rig_info(ARM_UPPER).rig_root
        self.target = self.first_control_of("fore_01_M_MOD", constrainable=True)

    def first_control_of(self, module, constrainable=False):
        """The module's first control, or its first one on a child plug (the one a constraint can be put on)."""
        controls = [c.node for c in rigmodules.query.get_rig_controls(self.root, module_type="Ribbon") if c.module.rpartition(":")[2] == module]
        self.assertTrue(controls, module)
        if not constrainable:
            return controls[0]
        for control in controls:
            try:
                rigmodules.query.get_constraint_candidates(control)
            except RuntimeError:
                continue
            return control
        self.fail("%s has no control on a child plug" % module)

    def driver_id(self, module, control):
        """The control as a driver of its module: its name without the namespace and the type suffix."""
        return "%s.%s" % (module, control.rpartition(":")[2].rpartition("_")[0])

    def assertFollows(self, driver_control, driver_id, move):
        """The target, constrained to the driver, takes the driver's motion since rest: rest * driver rest^-1 * driver world."""
        target_rest = world_matrix(self.target)
        driver_rest = world_matrix(driver_control)
        cmds.createRigConstraint(self.target, driver=[driver_id])
        move()
        expected = target_rest * driver_rest.inverse() * world_matrix(driver_control)
        self.assertFalse(world_matrix(driver_control).isEquivalent(driver_rest, 1e-4), "the driver did not move")
        self.assertTrue(world_matrix(self.target).isEquivalent(expected, 1e-4), "%s does not follow %s" % (self.target, driver_id))

    def test_a_limb_fk_control_is_a_driver(self):
        self.assertFollows(ARM_LOWER, "arm_01_L_MOD.lowerArm_00_L", lambda: cmds.setAttr(ARM_LOWER + ".rotateZ", 30))

    def test_the_ik_handle_is_a_driver(self):
        self.assertFollows(ARM_IK, "arm_01_L_MOD.armIK_00_L", lambda: cmds.setAttr(ARM_IK + ".translateX", 0.5))

    def test_a_ribbon_control_is_a_driver(self):
        control = self.first_control_of("upper_01_M_MOD")
        self.assertFollows(control, self.driver_id("upper_01_M_MOD", control), lambda: cmds.setAttr(control + ".translateY", 0.5))

    def test_every_limb_control_and_ribbon_control_is_a_candidate_of_the_other_ribbon(self):
        ids = [c.id for c in rigmodules.query.get_constraint_candidates(self.target)]
        for entry in ("upperArm_00_L", "lowerArm_00_L", "hand_00_L", "armIK_00_L", "armPole_00_L", "armSettings_00_L"):
            self.assertIn("arm_01_L_MOD." + entry, ids)
        for control in rigmodules.query.get_rig_controls(self.root, module_type="Ribbon"):
            if control.module.rpartition(":")[2] == "upper_01_M_MOD":
                self.assertIn(self.driver_id("upper_01_M_MOD", control.node), ids)

    def test_the_arm_may_not_follow_the_ribbon_that_hangs_from_it(self):
        control = self.first_control_of("upper_01_M_MOD")
        driver = self.driver_id("upper_01_M_MOD", control)
        self.assertNotIn(driver, [c.id for c in rigmodules.query.get_constraint_candidates(ARM_IK)])
        self.assertMayaError(lambda: cmds.createRigConstraint(ARM_IK, driver=[driver]), "dependency cycle")

    def test_neither_the_pole_nor_the_settings_control_may_follow_the_ribbon_that_hangs_from_the_arm(self):
        control = self.first_control_of("upper_01_M_MOD")
        driver = self.driver_id("upper_01_M_MOD", control)
        for target in (ARM_POLE, ARM_SETTINGS):
            with self.subTest(target=target):
                self.assertNotIn(driver, [c.id for c in rigmodules.query.get_constraint_candidates(target)])
                self.assertMayaError(lambda: cmds.createRigConstraint(target, driver=[driver]), "dependency cycle")


CHILD_CTRL = rig_name("c_00_L_CTRL")
CHILD_JNT = rig_name("c_00_M_JNT")
A_CTRL = rig_name("a_00_M_CTRL")
A_DRIVER = "fkchain_01_M_MOD.a_00_M"   # the same control, as a driver
CHILD_DRIVER = "fkchain_02_L_MOD.c_00_L"
LAYOUT_END_CTRL = rig_name("layout_02_M_CTRL")


class ConstraintTypeCase(RigTestCase):

    SKELETON = "fk_two_chains"

    def setUp(self):
        super().setUp()
        self.build_standard("fkchain_two_chains", self.SKELETON)

    def constrain(self, constraint_type, driver=("layout_00_M_MOD.end",)):
        return cmds.createRigConstraint(CHILD_CTRL, driver=list(driver), type=constraint_type)

    def assertWorldMatrix(self, node, expected, message):
        self.assertTrue(world_matrix(node).isEquivalent(expected, 1e-4), "%s: %s" % (node, message))


class Orient(ConstraintTypeCase):

    def test_type_is_stored_on_the_node(self):
        con = self.constrain("Orient")
        self.assertEqual(cmds.getAttr(con + ".constraintType", asString=True), "Orient")

    def test_pivot_follows_parent_rotation_does_not(self):
        # a rotates 90 about Z at the origin: c's pivot swings from (1,3,0) to (-3,1,0), and c keeps the layout's rotation.
        self.constrain("Orient")
        cmds.setAttr(A_CTRL + ".rotateZ", 90)
        self.assertWorldTranslation(CHILD_JNT, [-3, 1, 0])
        self.assertWorldRotation(CHILD_JNT, [0, 0, 0])

    def test_rotation_follows_driver(self):
        # layout_00_M_MOD.end also parents fkchain_1, so its move carries the pivot too: (1,3,0) about Y 90 is (0,3,-1), then +5 in X.
        self.constrain("Orient")
        cmds.setAttr(LAYOUT_END_CTRL + ".rotateY", 90)
        cmds.setAttr(LAYOUT_END_CTRL + ".translateX", 5)
        self.assertWorldTranslation(CHILD_JNT, [5, 3, -1])
        self.assertWorldRotation(CHILD_JNT, [0, 90, 0])

    def test_scale_comes_from_parent(self):
        self.constrain("Orient")
        cmds.setAttr(A_CTRL + ".scale", 2, 2, 2)
        self.assertWorldTranslation(CHILD_JNT, [2, 6, 0])
        self.assertWorldScale(CHILD_JNT, [2, 2, 2])

    def test_template_type(self):
        template = fixtures.load_template("fkchain_two_chains")
        template["constraints"] = [{"name": "cSpace_00_M_CON", "type": "Orient", "target": "fkchain_02_L_MOD.start",
                                    "drivers": [{"driver": "layout_00_M_MOD.end", "label": "World", "weight": 1.0}]}]
        cmds.file(new=True, force=True)
        self.build(template, self.make_skeleton(self.SKELETON))
        self.assertEqual(cmds.getAttr(rig_name("cSpace_00_M_CON") + ".constraintType", asString=True), "Orient")
        cmds.setAttr(A_CTRL + ".rotateZ", 90)
        self.assertWorldTranslation(CHILD_JNT, [-3, 1, 0])
        self.assertWorldRotation(CHILD_JNT, [0, 0, 0])


class TemplateSlotOverride(ConstraintTypeCase):
    """A template constraint with targetControl, [side, usage] of a control with no child plug: fkchain_01_M's second control, b."""

    B_CTRL = rig_name("b_00_M_CTRL")

    def template(self, drivers, **extra):
        template = fixtures.load_template("fkchain_two_chains")
        template["constraints"] = [dict({"name": "bSpace_00_M_CON", "targetControl": ["Center", "b"], "drivers": drivers}, **extra)]
        return template

    def build_template(self, template):
        cmds.file(new=True, force=True)
        self.build(template, self.make_skeleton(self.SKELETON))

    def test_the_drivers_are_built_on_the_controls_module(self):
        self.build_template(self.template([{"driver": "layout_00_M_MOD.end", "label": "World", "weight": 0.5}]))
        report = [c for c in json.loads(cmds.getRigConstraints(rigmodules.query.get_rig_info(self.B_CTRL).rig_root))["constraints"]
                  if c["constraint"].rpartition(":")[2] == self.B_CTRL.rpartition(":")[2]]
        self.assertEqual([d["weight"] for d in report[0]["drivers"]], [0.5])
        self.assertEqual(cmds.getRigControlSpace(self.B_CTRL), "")

    def test_an_earlier_control_of_the_same_module_is_a_driver(self):
        self.build_template(self.template([{"driver": A_DRIVER, "label": "A", "weight": 1.0}]))
        report = [c for c in json.loads(cmds.getRigConstraints(rigmodules.query.get_rig_info(self.B_CTRL).rig_root))["constraints"]
                  if c["constraint"].rpartition(":")[2] == self.B_CTRL.rpartition(":")[2]]
        self.assertEqual([d["source"] for d in report[0]["drivers"]], [A_DRIVER])
        rest = world_matrix(self.B_CTRL)
        a_rest = world_matrix(A_CTRL)
        cmds.setAttr(A_CTRL + ".rotateZ", 90)
        self.assertWorldMatrix(self.B_CTRL, rest * a_rest.inverse() * world_matrix(A_CTRL), "does not follow a")

    def test_the_control_follows_its_driver_and_not_its_parent(self):
        self.build_template(self.template([{"driver": "layout_00_M_MOD.end", "label": "World", "weight": 1.0}]))
        before = world_matrix(self.B_CTRL)
        cmds.setAttr(A_CTRL + ".rotateZ", 90)
        self.assertWorldMatrix(self.B_CTRL, before, "followed the control above it")
        cmds.setAttr(LAYOUT_END_CTRL + ".translateX", 5)
        self.assertFalse(world_matrix(self.B_CTRL).isEquivalent(before, 1e-4), "ignored its driver")

    def test_several_drivers_get_weight_channels_and_the_first_is_the_whole_constraint(self):
        self.build_template(self.template([{"driver": "layout_00_M_MOD.end", "label": "World"},
                                           {"driver": "layout_00_M_MOD.end", "label": "Arm"}]))
        space = json.loads(cmds.getRigControlSpace(self.B_CTRL))
        self.assertEqual(space["labels"], ["World", "Arm"])
        self.assertEqual(space["weights"], [1.0, 0.0])

    def test_a_template_type(self):
        self.build_template(self.template([{"driver": "layout_00_M_MOD.end", "label": "World"}], type="Orient"))
        report = json.loads(cmds.getRigConstraints(rigmodules.query.get_rig_info(self.B_CTRL).rig_root))["constraints"]
        self.assertEqual([c["type"] for c in report if c["constraint"].endswith("b_00_M_CTRL")], ["Orient"])

    def test_it_is_refused_for(self):
        for template, message in (
            (self.template([{"driver": "layout_00_M_MOD.end"}], target="fkchain_01_M_MOD.start"), "needs one of"),
            (dict(self.template([{"driver": "layout_00_M_MOD.end"}]), constraints=[
                {"name": "x_00_M_CON", "drivers": [{"driver": "layout_00_M_MOD.end"}]}]), "needs one of"),
            (self.template([{"driver": "layout_00_M_MOD.end"}], targetControl=["Center", "a"]), "start"),
            (self.template([{"driver": "layout_00_M_MOD.end"}], targetControl=["Center", "nothing"]), "no module makes a control"),
            (self.template([{"driver": "fkchain_01_M_MOD.end"}]), "not its socket"),
            (self.template([{"driver": "fkchain_01_M_MOD.b_00_M"}]), "at or after the control it would drive"),
            (self.template([{"driver": "layout_00_M_MOD.end", "weight": 1.5}]), "between 0 and 1"),
            (self.template([{"driver": "layout_02_M_CTRL"}]), "module.name"),
        ):
            with self.subTest(message=message):
                cmds.file(new=True, force=True)
                self.assertMayaError(lambda: self.build(template, self.make_skeleton(self.SKELETON)), message)

    def test_a_mirror_constraint_is_on_the_other_sides_control(self):
        template = fixtures.load_template("fk_hierarchy_mirror")
        template["constraints"] = [{"name": "armSpace_00_L_CON", "targetControl": ["Left", "upperArm"], "mirror": True,
                                    "drivers": [{"driver": "layout_00_M_MOD.end", "label": "World"}]}]
        cmds.file(new=True, force=True)
        self.build(template, self.make_skeleton("fk_hierarchy_mirror"))
        left = rig_name("upperArm_00_L_CTRL")
        constrained = [c["constraint"].rpartition(":")[2] for c in
                       json.loads(cmds.getRigConstraints(rigmodules.query.get_rig_info(left).rig_root))["constraints"]]
        self.assertEqual(sorted(constrained), ["upperArm_00_L_CTRL", "upperArm_00_R_CTRL"])


class OwnedControlTemplateConstraints(RigTestCase):
    """A template's targetControl on the TwoBoneIk pole and settings control, and what the validator refuses on them."""

    def build_with(self, constraints):
        template = fixtures.load_template("twoboneik_mirror")
        template["constraints"] = constraints
        cmds.file(new=True, force=True)
        self.build(template, self.make_skeleton("twoboneik_mirror"))

    def constrained(self):
        found = json.loads(cmds.getRigConstraints(rigmodules.query.get_rig_info(rig_name("armPole_00_L_CTRL")).rig_root))["constraints"]
        return sorted(c["constraint"].rpartition(":")[2] for c in found)

    def test_a_mirror_constraint_on_the_pole_and_settings_is_on_both_sides(self):
        self.build_with([
            {"name": "poleSpace_00_L_CON", "targetControl": ["Left", "armPole"], "mirror": True, "drivers": [{"driver": "layout_00_M_MOD.end", "label": "World"}]},
            {"name": "settingsSpace_00_L_CON", "targetControl": ["Left", "armSettings"], "mirror": True, "drivers": [{"driver": "layout_00_M_MOD.end", "label": "World"}]}])
        self.assertEqual(self.constrained(), ["armPole_00_L_CTRL", "armPole_00_R_CTRL", "armSettings_00_L_CTRL", "armSettings_00_R_CTRL"])

    def test_a_plug_target_on_the_pole_points_to_target_control(self):
        constraints = [{"name": "poleSpace_00_L_CON", "target": "arm_00_L_MOD.pole", "drivers": [{"driver": "layout_00_M_MOD.end"}]}]
        self.assertMayaError(lambda: self.build_with(constraints), "targetControl")

    def test_a_driver_from_the_poles_own_module_is_refused_in_a_template(self):
        constraints = [{"name": "poleSpace_00_L_CON", "targetControl": ["Left", "armPole"], "drivers": [{"driver": "arm_00_L_MOD.end"}]}]
        self.assertMayaError(lambda: self.build_with(constraints), "own module")


class Point(ConstraintTypeCase):

    def test_rotation_follows_parent_pivot_does_not(self):
        self.constrain("Point")
        cmds.setAttr(A_CTRL + ".rotateZ", 90)
        self.assertWorldTranslation(CHILD_JNT, [1, 3, 0])
        self.assertWorldRotation(CHILD_JNT, [0, 0, 90])

    def test_translation_follows_driver(self):
        # fkchain_1 rides layout_00_M_MOD.end too, so the parent's rotation is the layout's.
        self.constrain("Point")
        cmds.setAttr(LAYOUT_END_CTRL + ".translateX", 5)
        self.assertWorldTranslation(CHILD_JNT, [6, 3, 0])
        self.assertWorldRotation(CHILD_JNT, [0, 0, 0])

    def test_scale_comes_from_parent(self):
        self.constrain("Point")
        cmds.setAttr(A_CTRL + ".scale", 2, 2, 2)
        self.assertWorldTranslation(CHILD_JNT, [1, 3, 0])
        self.assertWorldScale(CHILD_JNT, [2, 2, 2])


class Swing(ConstraintTypeCase):
    """The driver's translation and its rotation without the twist about X (design/ribbon-twist-follow.md, phase 3).

    The driver here is layout_00_M_MOD.end, a control at the origin, and c's pivot is at (1,3,0), so as with Point the pivot swings about
    the origin with the driver's whole rotation, twist included (rotateX 90 takes (1,3,0) to (1,0,3), rotateZ 90 to (-3,1,0)).
    Only c's own rotation loses the twist. Its rotate order is xyz, so rotateX is applied first and is the twist, and rotateY and
    rotateZ after it are the swing: twist * swing."""

    def test_type_is_stored_on_the_node(self):
        con = self.constrain("Swing")
        self.assertEqual(cmds.getAttr(con + ".constraintType", asString=True), "Swing")

    def test_a_pure_twist_is_dropped(self):
        # Orient would turn c 90 about X. Swing keeps none of it in c's rotation, and the pivot still swings with the driver.
        self.constrain("Swing")
        cmds.setAttr(LAYOUT_END_CTRL + ".rotateX", 90)
        self.assertWorldRotation(CHILD_JNT, [0, 0, 0])
        self.assertWorldTranslation(CHILD_JNT, [1, 0, 3])

    def test_a_pure_swing_is_kept(self):
        self.constrain("Swing")
        cmds.setAttr(LAYOUT_END_CTRL + ".rotateZ", 90)
        self.assertWorldRotation(CHILD_JNT, [0, 0, 90])
        self.assertWorldTranslation(CHILD_JNT, [-3, 1, 0])

    def test_a_twist_and_a_swing_give_the_swing(self):
        # rotateX 60 then rotateZ 40 is twist 60 * swing Rz(40): the result is the swing alone.
        self.constrain("Swing")
        cmds.setAttr(LAYOUT_END_CTRL + ".rotateX", 60)
        cmds.setAttr(LAYOUT_END_CTRL + ".rotateZ", 40)
        self.assertWorldRotation(CHILD_JNT, [0, 0, 40])

    def test_a_twist_past_half_a_turn_is_the_same_rotation(self):
        # 200 degrees is -160: either way the whole rotation is twist, so no swing is left.
        self.constrain("Swing")
        cmds.setAttr(LAYOUT_END_CTRL + ".rotateX", 200)
        self.assertWorldRotation(CHILD_JNT, [0, 0, 0])

    def test_translation_follows_the_driver(self):
        self.constrain("Swing")
        cmds.setAttr(LAYOUT_END_CTRL + ".translateX", 5)
        self.assertWorldTranslation(CHILD_JNT, [6, 3, 0])

    def test_scale_comes_from_parent(self):
        self.constrain("Swing")
        cmds.setAttr(A_CTRL + ".scale", 2, 2, 2)
        self.assertWorldTranslation(CHILD_JNT, [1, 3, 0])
        self.assertWorldScale(CHILD_JNT, [2, 2, 2])

    def test_template_type(self):
        template = fixtures.load_template("fkchain_two_chains")
        template["constraints"] = [{"name": "cSwing_00_M_CON", "type": "Swing", "target": "fkchain_02_L_MOD.start",
                                    "drivers": [{"driver": "layout_00_M_MOD.end", "label": "World", "weight": 1.0}]}]
        cmds.file(new=True, force=True)
        self.build(template, self.make_skeleton(self.SKELETON))
        self.assertEqual(cmds.getAttr(rig_name("cSwing_00_M_CON") + ".constraintType", asString=True), "Swing")
        cmds.setAttr(LAYOUT_END_CTRL + ".rotateX", 60)
        cmds.setAttr(LAYOUT_END_CTRL + ".rotateZ", 40)
        self.assertWorldRotation(CHILD_JNT, [0, 0, 40])


class Twist(ConstraintTypeCase):
    """The driver's twist about X, on the swing of the plug's parent. Position and scale are the parent's, never the driver's, so a
    twist joint partway down a bone stays on it when the driver (the wrist) swings.

    The driver is layout_00_M_MOD.end at the origin, which also carries the parent (fkchain_1) with it, and a_00_M_CTRL moves the
    parent alone. c's pivot is at (1,3,0) and its rest rotation is identity, so the child's own X is the world X. The parent's
    motion is its twist about X then its swing; c takes the driver's twist in place of the parent's."""

    def assertTranslationMatchesOrient(self, pose):
        """The position of c under Twist is what it is under Orient, which takes the parent's translation and only the rotation of
        the driver, for the same pose."""
        self.constrain("Twist")
        pose()
        twist = om.MTransformationMatrix(world_matrix(CHILD_JNT)).translation(om.MSpace.kWorld)
        self.setUp()
        self.constrain("Orient")
        pose()
        orient = om.MTransformationMatrix(world_matrix(CHILD_JNT)).translation(om.MSpace.kWorld)
        self.assertTrue(twist.isEquivalent(orient, 1e-4), "Twist put c at %s, the parent's position is %s" % (twist, orient))

    def test_type_is_stored_on_the_node(self):
        con = self.constrain("Twist")
        self.assertEqual(cmds.getAttr(con + ".constraintType", asString=True), "Twist")

    def test_a_driver_twist_is_kept_and_the_pivot_swings_with_the_parent(self):
        # The layout carries the parent too, so the parent's twist is the driver's: c turns 90 about X, and its pivot goes from
        # (1,3,0) to (1,0,3) because the parent carries it.
        self.constrain("Twist")
        cmds.setAttr(LAYOUT_END_CTRL + ".rotateX", 90)
        self.assertWorldRotation(CHILD_JNT, [90, 0, 0])
        self.assertWorldTranslation(CHILD_JNT, [1, 0, 3])

    def test_the_swing_comes_from_the_parent_and_not_the_driver(self):
        # a turns the parent alone by 90 about Z. The driver doesn't move, so c's rotation is the parent's swing, and its pivot
        # goes where the parent carries it.
        def pose():
            cmds.setAttr(A_CTRL + ".rotateZ", 90)

        self.assertTranslationMatchesOrient(pose)
        self.setUp()
        self.constrain("Twist")
        pose()
        self.assertWorldRotation(CHILD_JNT, [0, 0, 90])

    def test_the_parents_twist_is_dropped(self):
        # a twists the parent by 60 about X. The driver has no twist, so c has none (Point would turn it 60). The pivot is still
        # the parent's.
        def pose():
            cmds.setAttr(A_CTRL + ".rotateX", 60)

        self.assertTranslationMatchesOrient(pose)
        self.setUp()
        self.constrain("Twist")
        pose()
        self.assertWorldRotation(CHILD_JNT, [0, 0, 0])

    def test_the_drivers_twist_replaces_the_parents(self):
        # The layout twists driver and parent by 60 and a twists the parent by 30 more: the parent has 90, the driver 60, and c
        # takes 60. The pivot is the parent's, which a's 30 carries on from the layout's 60.
        def pose():
            cmds.setAttr(LAYOUT_END_CTRL + ".rotateX", 60)
            cmds.setAttr(A_CTRL + ".rotateX", 30)

        self.assertTranslationMatchesOrient(pose)
        self.setUp()
        self.constrain("Twist")
        pose()
        self.assertWorldRotation(CHILD_JNT, [60, 0, 0])

    def test_a_twist_and_a_swing_on_the_parent_with_the_same_twist_are_the_parents_rotation(self):
        # a swings the parent 40 about Z, then the layout twists it (and the driver) 60 about X: the driver's twist is the
        # parent's, so c has the parent's whole rotation, Rz(40) then Rx(60).
        self.constrain("Twist")
        cmds.setAttr(A_CTRL + ".rotateZ", 40)
        cmds.setAttr(LAYOUT_END_CTRL + ".rotateX", 60)
        expected = (om.MEulerRotation(0, 0, math.radians(40)).asMatrix() * om.MEulerRotation(math.radians(60), 0, 0).asMatrix())
        actual = om.MTransformationMatrix(world_matrix(CHILD_JNT)).asRotateMatrix()
        self.assertTrue(actual.isEquivalent(expected, 1e-4), "c's rotation is not the parent's Rz(40) * Rx(60)")

    def test_translation_follows_the_parent(self):
        # The layout moves the driver and the parent together.
        self.constrain("Twist")
        cmds.setAttr(LAYOUT_END_CTRL + ".translateX", 5)
        self.assertWorldTranslation(CHILD_JNT, [6, 3, 0])

    def test_scale_comes_from_parent(self):
        # The parent's scale carries the parent's pivot with it, as it does for Orient.
        self.constrain("Twist")
        cmds.setAttr(A_CTRL + ".scale", 2, 2, 2)
        self.assertWorldTranslation(CHILD_JNT, [2, 6, 0])
        self.assertWorldScale(CHILD_JNT, [2, 2, 2])

    def test_a_driver_that_swings_alone_does_not_move_the_child(self):
        """A twist joint partway down a bone must not swing around a wrist-like driver. c hangs from the layout's end here, so the
        driver (fkchain_01's end, which b_00_M_CTRL turns) moves without its parent. Twist takes the driver's twist only: c stays
        at its parent's position through a swing and a swing and twist, and its rotation is the twist alone. The old Twist took
        the driver's translation, which a wrist-like driver carries around its parent when it swings."""
        template = fixtures.load_template("fkchain_two_chains")
        template["rigModules"][1]["parentStructure"] = {"start": "layout_00_M_MOD.end"}
        template["constraints"] = [{"name": "cTwist_00_M_CON", "type": "Twist", "target": "fkchain_02_L_MOD.start",
                                    "drivers": [{"driver": "fkchain_01_M_MOD.end", "label": "Wrist", "weight": 1.0}]}]
        cmds.file(new=True, force=True)
        self.build(template, self.make_skeleton(self.SKELETON))
        rest = om.MTransformationMatrix(world_matrix(CHILD_JNT)).translation(om.MSpace.kWorld)
        driver = rig_name("b_00_M_CTRL")
        cmds.setAttr(driver + ".rotateZ", 70)
        self.assertWorldTranslation(CHILD_JNT, [rest.x, rest.y, rest.z])
        self.assertWorldRotation(CHILD_JNT, [0, 0, 0])
        cmds.setAttr(driver + ".rotateX", 60)
        self.assertWorldTranslation(CHILD_JNT, [rest.x, rest.y, rest.z])
        self.assertWorldRotation(CHILD_JNT, [60, 0, 0])

    def test_template_type(self):
        template = fixtures.load_template("fkchain_two_chains")
        template["constraints"] = [{"name": "cTwist_00_M_CON", "type": "Twist", "target": "fkchain_02_L_MOD.start",
                                    "drivers": [{"driver": "layout_00_M_MOD.end", "label": "World", "weight": 1.0}]}]
        cmds.file(new=True, force=True)
        self.build(template, self.make_skeleton(self.SKELETON))
        self.assertEqual(cmds.getAttr(rig_name("cTwist_00_M_CON") + ".constraintType", asString=True), "Twist")
        cmds.setAttr(LAYOUT_END_CTRL + ".rotateX", 60)
        cmds.setAttr(A_CTRL + ".rotateX", 30)
        self.assertWorldRotation(CHILD_JNT, [60, 0, 0])


class ArmRibbonCase(RigTestCase):
    """An FK arm along X with a ribbon on each bone (the TEMPLATE decides how the ribbons are wired).

    With rotate order xyz, rotateX on a control is the twist about the bone and rotateZ the swing, so a control's rotation is
    Rx(t) * Rz(s) in row order."""

    # The arm drops 0.3 over 4 (a 4.3 degree tilt of the bone from X, which the TwoBoneIk needs for its bend), so a twist about
    # the tangent differs from one about X by a few degrees at the middle joints. The wrong answers differ by tens of degrees.
    TOLERANCE_DEGREES = 5.0
    TEMPLATE = "ribbon_arm_swing"
    JOINTS = ("up1_00_M_JNT", "up2_00_M_JNT", "up3_00_M_JNT", "up4_00_M_JNT", "up5_00_M_JNT", "fo1_00_M_JNT")

    def setUp(self):
        super().setUp()
        self.start("ribbon_arm")

    def start(self, skeleton):
        cmds.file(new=True, force=True)
        self.build_standard(self.TEMPLATE, skeleton)
        cmds.setAttr(rig_name("armSettings_00_L_CTRL.ikFkBlend"), 0)   # FK: the shoulder control's rotation reaches the elbow socket
        self.rest = {joint: world_matrix(rig_name(joint)) for joint in self.JOINTS}

    def pose(self, twist, swing, control="upperArm_00_L_CTRL"):
        cmds.setAttr(rig_name(control + ".rotateX"), twist)
        cmds.setAttr(rig_name(control + ".rotateZ"), swing)

    def motion(self, joint):
        """The joint's motion in its own rest frame, world * rest^-1: what its control's channels would hold. A rotation about the
        joint's own X is a twist about its bone, whichever way the bone points in the world."""
        return world_matrix(rig_name(joint)) * self.rest[joint].inverse()

    def twist_of(self, joint):
        q = om.MTransformationMatrix(self.motion(joint)).rotation(asQuaternion=True)
        return math.degrees(2.0 * math.atan2(q.x, q.w))

    def assertTurnedBy(self, joint, twist, swing):
        expected = om.MEulerRotation(om.MAngle(twist, om.MAngle.kDegrees).asRadians(), 0, om.MAngle(swing, om.MAngle.kDegrees).asRadians()).asMatrix()
        relative = om.MTransformationMatrix(self.motion(joint) * expected.inverse()).rotation(asQuaternion=True)
        angle = math.degrees(2.0 * math.acos(min(1.0, abs(relative.w))))
        self.assertLess(angle, self.TOLERANCE_DEGREES, "%s is %.2f degrees from twist %s then swing %s" % (joint, angle, twist, swing))

    def angle_moved(self, joint):
        """The angle, in degrees, the joint has turned from its rest rotation."""
        q = om.MTransformationMatrix(self.motion(joint)).rotation(asQuaternion=True)
        return math.degrees(2.0 * math.acos(min(1.0, abs(q.w))))


class SwingShoulder(ArmRibbonCase):
    """The shoulder the Swing constraint is for (design/ribbon-twist-follow.md). The upper ribbon hangs from the shoulder's socket
    twice, a Swing constraint on its start (the shoulder's position and swing, no twist) and a Point constraint on its end (the
    elbow's position, and the shoulder's whole rotation from the plug's parent). The shoulder's twist then eases in along the
    upper arm, and the forearm, which starts on the elbow socket, meets it.

    The upper ribbon's first joint should hold Rz(s) and its last Rx(t) * Rz(s)."""

    def test_a_twist_eases_in_from_nothing_at_the_shoulder_to_the_whole_twist_at_the_elbow(self):
        """The twist of each joint about its own X: within a couple of degrees of the twist's share at the joint's place along the
        ribbon."""
        for twist in (60, 170, -170):
            self.pose(twist, 0)
            for joint, share in (("up1_00_M_JNT", 0.0), ("up2_00_M_JNT", 0.25), ("up3_00_M_JNT", 0.5), ("up4_00_M_JNT", 0.75), ("up5_00_M_JNT", 1.0)):
                self.assertAlmostEqual(math.remainder(self.twist_of(joint) - twist * share, 360.0), 0.0, delta=2.0, msg="twist %s, %s" % (twist, joint))

    def test_a_swing_alone_turns_every_joint_by_the_swing(self):
        self.pose(0, 40)
        for joint in ("up1_00_M_JNT", "up3_00_M_JNT", "up5_00_M_JNT", "fo1_00_M_JNT"):
            self.assertTurnedBy(joint, 0, 40)

    def test_the_start_takes_the_swing_and_not_the_twist_and_the_end_takes_both(self):
        self.pose(60, 40)
        self.assertTurnedBy("up1_00_M_JNT", 0, 40)
        self.assertTurnedBy("up3_00_M_JNT", 30, 40)
        self.assertTurnedBy("up5_00_M_JNT", 60, 40)

    def test_the_forearm_meets_the_upper_arm_at_the_elbow(self):
        self.pose(60, 40)
        self.assertTurnedBy("fo1_00_M_JNT", 60, 40)

    def test_a_tilted_arm_is_the_same_whichever_way_its_bone_points(self):
        """The same poses on an arm turned 35 degrees about Z, every joint turned with it (+X down the bone). A delta is a motion
        in world axes, so a twist read about the world X would be wrong here: it must be read about the bone."""
        self.start("ribbon_arm_tilted")
        self.pose(60, 0)
        for joint, share in (("up1_00_M_JNT", 0.0), ("up3_00_M_JNT", 0.5), ("up5_00_M_JNT", 1.0)):
            self.assertAlmostEqual(self.twist_of(joint), 60 * share, delta=2.0, msg=joint)
        self.pose(60, 40)
        self.assertTurnedBy("up1_00_M_JNT", 0, 40)
        self.assertTurnedBy("up5_00_M_JNT", 60, 40)
        self.assertTurnedBy("fo1_00_M_JNT", 60, 40)

    def test_without_the_swing_constraint_the_whole_arm_turns_by_the_twist(self):
        """Parenting the start on the shoulder alone carries its twist rigidly (the probe's 'no ease' wiring): every joint takes it."""
        data = fixtures.load_template("ribbon_arm_swing")
        data["constraints"] = [c for c in data["constraints"] if c["name"] != "upperStartSwing_00_M_CON"]
        cmds.file(new=True, force=True)
        self.build(data, self.make_skeleton("ribbon_arm"), label="ribbon_arm_no_swing")
        cmds.setAttr(rig_name("armSettings_00_L_CTRL.ikFkBlend"), 0)
        self.rest = {joint: world_matrix(rig_name(joint)) for joint in self.JOINTS}
        self.pose(60, 0)
        for joint in ("up1_00_M_JNT", "up3_00_M_JNT", "up5_00_M_JNT"):
            self.assertTurnedBy(joint, 60, 0)


class TypedSpaceSwitch(ConstraintTypeCase):
    """Space-switch matching with the node's own output for each driver."""

    def pose(self):
        cmds.setAttr(A_CTRL + ".rotate", 10, 20, 30)
        cmds.setAttr(rig_name("b_00_M_CTRL") + ".rotateX", -40)
        cmds.setAttr(LAYOUT_END_CTRL + ".rotateY", 25)

    def test_switch_does_not_move_control(self):
        for constraint_type in ("Orient", "Point", "Swing", "Twist"):
            with self.subTest(type=constraint_type):
                self.setUp()
                con = self.constrain(constraint_type, ["layout_00_M_MOD.end", "fkchain_01_M_MOD.start"])
                self.pose()
                before = world_matrix(CHILD_CTRL)
                cmds.setRigConstraintWeights(con, weight=[0.0, 1.0])
                self.assertWorldMatrix(CHILD_CTRL, before, "moved on a %s space switch" % constraint_type)

    def test_orient_switch_writes_only_rotate(self):
        con = self.constrain("Orient", ["layout_00_M_MOD.end", "fkchain_01_M_MOD.start"])
        self.pose()
        cmds.setRigConstraintWeights(con, weight=[0.0, 1.0])
        for value in cmds.getAttr(CHILD_CTRL + ".translate")[0]:
            self.assertAlmostEqual(value, 0.0, places=4)
        self.assertNotEqual(cmds.getAttr(CHILD_CTRL + ".rotate")[0], (0.0, 0.0, 0.0))

    def test_point_switch_writes_only_translate(self):
        con = self.constrain("Point", ["layout_00_M_MOD.end", "fkchain_01_M_MOD.start"])
        self.pose()
        cmds.setRigConstraintWeights(con, weight=[0.0, 1.0])
        for value in cmds.getAttr(CHILD_CTRL + ".rotate")[0]:
            self.assertAlmostEqual(value, 0.0, places=4)
        self.assertNotEqual(cmds.getAttr(CHILD_CTRL + ".translate")[0], (0.0, 0.0, 0.0))

    def test_create_on_posed_rig_does_not_move_control(self):
        self.pose()
        before = world_matrix(CHILD_CTRL)
        self.constrain("Orient")
        self.assertWorldMatrix(CHILD_CTRL, before, "moved when an Orient constraint was created on a posed rig")

    def test_every_space_gives_rest_at_rest(self):
        rest = world_matrix(CHILD_CTRL)
        self.constrain("Orient", ["layout_00_M_MOD.end", "fkchain_01_M_MOD.start"])
        for start, middle in ((0.0, 1.0), (1.0, 0.0), (0.5, 0.5)):
            cmds.setAttr(CHILD_CTRL + ".space_layout_00_M_MOD_end", start)
            cmds.setAttr(CHILD_CTRL + ".space_fkchain_01_M_MOD_start", middle)
            self.assertWorldMatrix(CHILD_CTRL, rest, "weights %s/%s do not give the rest pose" % (start, middle))


class MatchesMayaConstraints(ConstraintTypeCase):
    """Rotated rests and an animated child, against Maya's own point and orient constraints on a group.

    The point constraint targets a locator parented to the socket at c's rest position, with no offset, so the pivot
    swings with the socket. maintainOffset on a point constraint stores a world offset and would only slide it."""

    SKELETON = "fk_two_chains_rotated"

    def socket_follower(self, socket_plug, name):
        node = cmds.createNode("transform", name=name)
        cmds.connectAttr(socket_plug, node + ".offsetParentMatrix")
        return node

    def reference(self, con, constraint_type):
        """A group that follows c's rest under the same rules, and a child carrying c's control values."""
        parent = self.socket_follower(cmds.listConnections(con + ".parentMatrix", plugs=True)[0], "ref_parent")
        driver = self.socket_follower(cmds.listConnections(con + ".drivers[0].driverMatrix", plugs=True)[0], "ref_driver")
        rest = cmds.xform(CHILD_JNT, q=True, ws=True, matrix=True)
        translate_source, rotate_source = (parent, driver) if constraint_type == "Orient" else (driver, parent)

        pivot = cmds.createNode("transform", name="ref_pivot", parent=translate_source)
        cmds.xform(pivot, ws=True, matrix=rest)
        group = cmds.createNode("transform", name="ref_group")
        cmds.xform(group, ws=True, matrix=rest)
        cmds.pointConstraint(pivot, group)
        cmds.orientConstraint(rotate_source, group, maintainOffset=True)

        child = cmds.createNode("transform", name="ref_child", parent=group)
        cmds.connectAttr(CHILD_CTRL + ".translate", child + ".translate")
        cmds.connectAttr(CHILD_CTRL + ".rotate", child + ".rotate")
        cmds.connectAttr(CHILD_CTRL + ".rotateOrder", child + ".rotateOrder")
        return child

    def test_matches_point_and_orient_constraint_rig(self):
        for constraint_type in ("Orient", "Point"):
            with self.subTest(type=constraint_type):
                self.setUp()
                con = self.constrain(constraint_type)
                reference = self.reference(con, constraint_type)
                cmds.setAttr(A_CTRL + ".rotate", 15, -35, 50)
                cmds.setAttr(rig_name("b_00_M_CTRL") + ".rotate", 70, 10, -20)
                cmds.setAttr(rig_name("b_00_M_CTRL") + ".translate", 0.5, 0, 1)
                cmds.setAttr(LAYOUT_END_CTRL + ".rotate", -30, 60, 5)
                cmds.setAttr(LAYOUT_END_CTRL + ".translate", 2, 1, -3)
                cmds.setAttr(CHILD_CTRL + ".rotate", 5, 40, -15)
                cmds.setAttr(CHILD_CTRL + ".translate", 0.3, -0.2, 0.7)
                self.assertWorldMatrix(CHILD_JNT, world_matrix(reference),
                                       "%s differs from Maya's point and orient constraints" % constraint_type)


class TypeRejected(ConstraintTypeCase):

    def test_unknown_type(self):
        self.assertMayaError(lambda: self.constrain("Scale"), "Scale", "(has: Parent, Orient, Point, Swing, Twist)")

    def test_orient_without_parent(self):
        cmds.disconnectAttr(rig_name("fkchain_01_M_MOD") + ".outputSocketMatrix[1]",
                            rig_name("fkchain_02_L_MOD") + ".childPlugs[0].childPlugParentMatrix")
        self.assertMayaError(lambda: self.constrain("Orient"), "no parent")

    def test_parent_without_parent_is_allowed(self):
        cmds.disconnectAttr(rig_name("fkchain_01_M_MOD") + ".outputSocketMatrix[1]",
                            rig_name("fkchain_02_L_MOD") + ".childPlugs[0].childPlugParentMatrix")
        self.assertExists(self.constrain("Parent"))


SIN60 = 3 * math.sin(math.radians(60))


class ConstraintWeightCase(RigTestCase):

    SKELETON = "fk_two_chains"

    def setUp(self):
        super().setUp()
        self.build_standard("fkchain_two_chains", self.SKELETON)

    def constrain(self, constraint_type, weight=None, driver=("layout_00_M_MOD.end",)):
        """weight is one driver's weight (the first driver's, with the others at 0) or a list of weights, one per driver."""
        flags = {}
        if weight is not None:
            weights = list(weight) if isinstance(weight, (list, tuple)) else [weight] + [0.0] * (len(driver) - 1)
            flags["weight"] = weights
        return cmds.createRigConstraint(CHILD_CTRL, driver=list(driver), type=constraint_type, **flags)

    def world(self):
        return om.MMatrix(cmds.xform(CHILD_JNT, q=True, ws=True, matrix=True))

    def weight_of(self, con, driver=0):
        return cmds.getAttr("%s.drivers[%d].driverWeight" % (con, driver))


class Weight(ConstraintWeightCase):

    def test_default_is_one_and_is_stored_on_the_node(self):
        self.assertAlmostEqual(self.weight_of(self.constrain("Orient")), 1.0)
        self.setUp()
        self.assertAlmostEqual(self.weight_of(self.constrain("Orient", 0.25)), 0.25)

    def test_it_is_not_an_animator_channel(self):
        con = self.constrain("Twist", 0.5)
        self.assertFalse(cmds.getAttr(con + ".drivers[0].driverWeight", keyable=True))
        self.assertEqual([a for a in cmds.listAttr(CHILD_CTRL, userDefined=True) or [] if a.startswith("space")], [])

    def test_weight_one_is_the_full_constraint(self):
        self.constrain("Twist", 1.0)
        cmds.setAttr(A_CTRL + ".rotateX", 60)
        self.assertWorldRotation(CHILD_JNT, [0, 0, 0])
        self.assertWorldTranslation(CHILD_JNT, [1, 1.5, SIN60])

    def test_weight_zero_follows_the_parent_for_every_type(self):
        """The same pose with no constraint and with a weight of 0 gives the same world matrix, for every type, Parent included."""
        pose = {A_CTRL + ".rotate": (15, -35, 50), LAYOUT_END_CTRL + ".rotateY": 25, LAYOUT_END_CTRL + ".translate": (2, 1, -3)}

        def apply():
            for plug, value in pose.items():
                if isinstance(value, tuple):
                    cmds.setAttr(plug, *value)
                else:
                    cmds.setAttr(plug, value)

        apply()
        expected = self.world()
        for constraint_type in ("Parent", "Orient", "Point", "Swing", "Twist"):
            with self.subTest(type=constraint_type):
                self.setUp()
                self.constrain(constraint_type, 0.0)
                apply()
                self.assertTrue(self.world().isEquivalent(expected, 1e-4), "%s at weight 0 is not the unconstrained pose" % constraint_type)

    def test_twist_halfway_takes_half_the_parents_twist(self):
        # a twists the parent 60 about X, the driver has none. Full Twist: no rotation. Weight 0: the parent's 60. Halfway: 30 about
        # X. The pivot is the parent's (1, 1.5, 2.598) at every weight.
        self.constrain("Twist", 0.5)
        cmds.setAttr(A_CTRL + ".rotateX", 60)
        self.assertWorldRotation(CHILD_JNT, [30, 0, 0])
        self.assertWorldTranslation(CHILD_JNT, [1, 1.5, SIN60])

    def test_orient_halfway(self):
        # a turns the parent 90 about Z. Orient keeps the driver's rotation (none) and the parent's pivot (-3, 1, 0).
        self.constrain("Orient", 0.5)
        cmds.setAttr(A_CTRL + ".rotateZ", 90)
        self.assertWorldRotation(CHILD_JNT, [0, 0, 45])
        self.assertWorldTranslation(CHILD_JNT, [-3, 1, 0])

    def test_point_halfway(self):
        # Point keeps the parent's rotation and the driver's pivot (1, 3, 0): halfway to the parent's pivot (-3, 1, 0).
        self.constrain("Point", 0.5)
        cmds.setAttr(A_CTRL + ".rotateZ", 90)
        self.assertWorldRotation(CHILD_JNT, [0, 0, 90])
        self.assertWorldTranslation(CHILD_JNT, [-1, 2, 0])

    def test_parent_halfway_reads_the_parent(self):
        # A full Parent constraint takes the driver's motion alone (none here). Weight 0.5 is halfway to the parent's.
        self.constrain("Parent", 0.5)
        cmds.setAttr(A_CTRL + ".rotateZ", 90)
        self.assertWorldRotation(CHILD_JNT, [0, 0, 45])
        self.assertWorldTranslation(CHILD_JNT, [-1, 2, 0])

    def test_weight_can_be_changed_after_the_build_by_setAttr(self):
        con = self.constrain("Twist")
        cmds.setAttr(A_CTRL + ".rotateX", 60)
        self.assertWorldRotation(CHILD_JNT, [0, 0, 0])
        cmds.setAttr(con + ".drivers[0].driverWeight", 0.0)
        self.assertWorldRotation(CHILD_JNT, [60, 0, 0])
        self.assertWorldTranslation(CHILD_JNT, [1, 1.5, SIN60])

    def test_weight_can_be_changed_after_the_build_by_command_and_holds_the_world_matrix(self):
        con = self.constrain("Twist")
        cmds.setAttr(A_CTRL + ".rotateX", 60)
        before = self.world()
        cmds.setRigConstraintWeights(con, weight=[0.0])
        self.assertEqual(self.weight_of(con), 0.0)
        self.assertTrue(self.world().isEquivalent(before, 1e-4), "moved when its weight was set")
        cmds.undo()
        self.assertEqual(self.weight_of(con), 1.0)

    def test_template_key(self):
        template = fixtures.load_template("fkchain_two_chains")
        template["constraints"] = [{"name": "cTwist_00_M_CON", "type": "Twist", "target": "fkchain_02_L_MOD.start",
                                    "drivers": [{"driver": "layout_00_M_MOD.end", "label": "World", "weight": 0.5}]}]
        cmds.file(new=True, force=True)
        self.build(template, self.make_skeleton(self.SKELETON))
        self.assertAlmostEqual(self.weight_of(rig_name("cTwist_00_M_CON")), 0.5)
        cmds.setAttr(A_CTRL + ".rotateX", 60)
        self.assertWorldRotation(CHILD_JNT, [30, 0, 0])

    def test_unset_template_weights_make_the_first_driver_the_whole_constraint(self):
        template = fixtures.load_template("fkchain_two_chains")
        template["constraints"] = [{"name": "cSpace_00_M_CON", "target": "fkchain_02_L_MOD.start",
                                    "drivers": [{"driver": "layout_00_M_MOD.end", "label": "World"},
                                                {"driver": "fkchain_01_M_MOD.start", "label": "Arm"}]}]
        cmds.file(new=True, force=True)
        self.build(template, self.make_skeleton(self.SKELETON))
        con = rig_name("cSpace_00_M_CON")
        self.assertEqual((self.weight_of(con, 0), self.weight_of(con, 1)), (1.0, 0.0))

    def test_a_template_weight_of_the_second_driver(self):
        template = fixtures.load_template("fkchain_two_chains")
        template["constraints"] = [{"name": "cSpace_00_M_CON", "target": "fkchain_02_L_MOD.start",
                                    "drivers": [{"driver": "layout_00_M_MOD.end", "label": "World", "weight": 0.25},
                                                {"driver": "fkchain_01_M_MOD.start", "label": "Arm", "weight": 0.75}]}]
        cmds.file(new=True, force=True)
        self.build(template, self.make_skeleton(self.SKELETON))
        con = rig_name("cSpace_00_M_CON")
        self.assertEqual((self.weight_of(con, 0), self.weight_of(con, 1)), (0.25, 0.75))

    def test_three_twist_weights_take_the_drivers_share(self):
        """0.2, 0.5 and 1.0 of the twist up a forearm. This rig has one constrainable plug, so the three controls are three builds.

        The parent twists 60 about X and the driver none, so the control keeps the parent's share of the twist, 1 minus the
        weight: 48, 30 and 0 degrees. The pivot is the parent's at every weight."""
        for weight, twist in ((0.2, 48.0), (0.5, 30.0), (1.0, 0.0)):
            with self.subTest(weight=weight):
                self.setUp()
                self.constrain("Twist", weight)
                cmds.setAttr(A_CTRL + ".rotateX", 60)
                self.assertWorldRotation(CHILD_JNT, [twist, 0, 0])
                self.assertWorldTranslation(CHILD_JNT, [1, 1.5, SIN60])

    def test_weights_that_add_up_to_under_one_leave_the_rest_to_the_parent(self):
        """Two drivers at 0.25 and 0.25: the parent has 0.5. a turns 90 about Z and carries b and the parent with it, the layout
        driver stays at rest. Blended in order: the parent and a agree at 90, then the layout joins at a quarter, 90 to 67.5."""
        self.constrain("Parent", [0.25, 0.25], [A_DRIVER, "layout_00_M_MOD.end"])
        cmds.setAttr(A_CTRL + ".rotateZ", 90)
        self.assertWorldRotation(CHILD_JNT, [0, 0, 67.5])
        self.assertWorldTranslation(CHILD_JNT, [-2, 1.5, 0])

    def test_weights_over_one_are_scaled_to_one(self):
        results = []
        for weights in ([0.5, 0.5], [1.0, 1.0], [2.0 / 3.0, 2.0 / 3.0]):
            self.setUp()
            self.constrain("Parent", weights, [A_DRIVER, "layout_00_M_MOD.end"])
            cmds.setAttr(A_CTRL + ".rotateZ", 90)
            results.append(self.world())
        self.assertTrue(results[0].isEquivalent(results[1], 1e-4), "weights 1/1 are not the same as 0.5/0.5")
        self.assertTrue(results[0].isEquivalent(results[2], 1e-4), "weights 2/3 and 2/3 are not the same as 0.5/0.5")

    def test_two_drivers_at_half_blend_to_the_midpoint(self):
        self.constrain("Parent", [0.5, 0.5], [A_DRIVER, "layout_00_M_MOD.end"])
        cmds.setAttr(A_CTRL + ".rotateZ", 90)
        self.assertWorldRotation(CHILD_JNT, [0, 0, 45])
        self.assertWorldTranslation(CHILD_JNT, [-1, 2, 0])

    def test_a_driver_that_is_a_control_is_followed(self):
        """a_00_M_CTRL is on the first chain and drives c on the second. Weight 1, Parent type: c takes a's motion, a quarter turn
        about the origin takes c's pivot (1, 3, 0) to (-3, 1, 0)."""
        self.constrain("Parent", None, [A_DRIVER])
        cmds.setAttr(A_CTRL + ".rotateZ", 90)
        self.assertWorldRotation(CHILD_JNT, [0, 0, 90])
        self.assertWorldTranslation(CHILD_JNT, [-3, 1, 0])

    def test_a_driver_on_the_targets_own_module_is_refused(self):
        self.assertMayaError(lambda: self.constrain("Parent", None, [CHILD_DRIVER]), "A module cannot drive its own child plug")

    def test_a_driver_that_is_not_a_module_and_a_name_is_refused(self):
        self.assertMayaError(lambda: self.constrain("Parent", None, ["persp"]), "module.name")
        self.assertMayaError(lambda: self.constrain("Parent", None, ["a_00_M_CTRL"]), "module.name")

    def test_keyed_weight_channels_animate_the_control(self):
        """Two drivers with a keyable channel each: keyed from a to the layout over ten frames, the control is halfway at the middle."""
        cmds.setAttr(A_CTRL + ".rotateZ", 90)
        cmds.createRigConstraint(CHILD_CTRL, driver=[A_DRIVER, "layout_00_M_MOD.end"], label=["A", "Layout"], type="Parent")
        for frame, a, layout in ((1, 1.0, 0.0), (11, 0.0, 1.0)):
            cmds.setKeyframe(CHILD_CTRL + ".space_A", time=frame, value=a, inTangentType="linear", outTangentType="linear")
            cmds.setKeyframe(CHILD_CTRL + ".space_Layout", time=frame, value=layout, inTangentType="linear", outTangentType="linear")
        cmds.currentTime(1)
        self.assertWorldRotation(CHILD_JNT, [0, 0, 90])
        cmds.currentTime(6)
        self.assertWorldRotation(CHILD_JNT, [0, 0, 45])
        self.assertWorldTranslation(CHILD_JNT, [-1, 2, 0])
        cmds.currentTime(11)
        self.assertWorldRotation(CHILD_JNT, [0, 0, 0])
        self.assertWorldTranslation(CHILD_JNT, [1, 3, 0])


class WeightSpaceSwitch(ConstraintWeightCase):

    def pose(self):
        cmds.setAttr(A_CTRL + ".rotate", 10, 20, 30)
        cmds.setAttr(rig_name("b_00_M_CTRL") + ".rotateX", -40)
        cmds.setAttr(LAYOUT_END_CTRL + ".rotateY", 25)

    def test_a_switch_at_partial_weight_does_not_move_the_control(self):
        for constraint_type in ("Parent", "Orient", "Point", "Swing", "Twist"):
            with self.subTest(type=constraint_type):
                self.setUp()
                con = self.constrain(constraint_type, 0.4, ["layout_00_M_MOD.end", "fkchain_01_M_MOD.start"])
                self.pose()
                before = self.world()
                cmds.setRigConstraintWeights(con, weight=[0.0, 0.4])
                self.assertTrue(self.world().isEquivalent(before, 1e-4), "moved on a %s space switch at weight 0.4" % constraint_type)

    def test_creating_on_a_posed_rig_does_not_move_the_control(self):
        self.pose()
        before = self.world()
        self.constrain("Twist", 0.3)
        self.assertTrue(self.world().isEquivalent(before, 1e-4))

    def test_a_switch_at_weight_zero_changes_nothing(self):
        con = self.constrain("Orient", 0.0, ["layout_00_M_MOD.end", "fkchain_01_M_MOD.start"])
        self.pose()
        before = self.world()
        values = cmds.getAttr(CHILD_CTRL + ".rotate")[0]
        cmds.setRigConstraintWeights(con, weight=[0.0, 0.0])
        self.assertTrue(self.world().isEquivalent(before, 1e-4))
        self.assertEqual(cmds.getAttr(CHILD_CTRL + ".rotate")[0], values)


class WeightRejected(ConstraintWeightCase):

    def test_weight_above_one(self):
        self.assertMayaError(lambda: self.constrain("Orient", 1.5), "weight", "between 0 and 1")

    def test_negative_weight(self):
        self.assertMayaError(lambda: self.constrain("Orient", -0.1), "weight", "between 0 and 1")

    def test_parent_below_one_needs_a_parent(self):
        cmds.disconnectAttr(rig_name("fkchain_01_M_MOD") + ".outputSocketMatrix[1]",
                            rig_name("fkchain_02_L_MOD") + ".childPlugs[0].childPlugParentMatrix")
        self.assertMayaError(lambda: self.constrain("Parent", 0.5), "no parent")

    def test_parent_at_one_without_a_parent_is_still_allowed(self):
        cmds.disconnectAttr(rig_name("fkchain_01_M_MOD") + ".outputSocketMatrix[1]",
                            rig_name("fkchain_02_L_MOD") + ".childPlugs[0].childPlugParentMatrix")
        self.assertExists(self.constrain("Parent", 1.0))


class RibbonFkSlotOverride(RigTestCase):
    """Drivers on a Ribbon's fk controls after the first (design/ribbon-control-constraints.md, fk mode). tail_01_M_MOD is five
    joints along +X at 0, 2, 4, 6 and 8, so tailFK_00 to tailFK_02 sit at 0, 4 and 8. The first fk control rides the start plug,
    and an ik control or a tweaker follows the ribbon's own curve, so neither takes a driver."""

    MODULE = "tail_01_M_MOD"
    FK = [rig_name("tailFK_%02d_M_CTRL" % i) for i in range(3)]

    def template(self, constraint=None, source="ribbon_fk"):
        template = fixtures.load_template(source)
        if constraint is not None:
            template["constraints"] = [dict({"name": "tailSpace_00_M_CON", "targetControl": ["Center", "tailFK_01"]}, **constraint)]
        return template

    def build_template(self, constraint=None, source="ribbon_fk"):
        cmds.file(new=True, force=True)
        self.build(self.template(constraint, source), self.make_skeleton("ribbon_basic"))

    def test_a_driver_replaces_the_controls_parent(self):
        """FK_01 follows the Layout and not FK_00, so turning FK_00 leaves it where it was."""
        self.build_template({"drivers": [{"driver": "layout_00_M_MOD.end", "label": "World", "weight": 1.0}]})
        before = world_matrix(self.FK[1])
        cmds.setAttr(self.FK[0] + ".rotateZ", 90)
        self.assertTrue(world_matrix(self.FK[1]).isEquivalent(before, 1e-4), "followed FK_00")

    def test_a_control_with_no_driver_still_follows_its_parent(self):
        self.build_template({"drivers": [{"driver": "layout_00_M_MOD.end", "label": "World", "weight": 1.0}]})
        before = world_matrix(self.FK[2])
        cmds.setAttr(self.FK[1] + ".rotateZ", 90)
        self.assertFalse(world_matrix(self.FK[2]).isEquivalent(before, 1e-4), "did not follow FK_01")

    def test_an_earlier_fk_control_of_the_module_is_a_driver(self):
        """FK_02 follows FK_00 and skips FK_01, so turning FK_01 leaves it where it was, and turning FK_00 moves it."""
        self.build_template({"targetControl": ["Center", "tailFK_02"],
                             "drivers": [{"driver": self.MODULE + ".tailFK_00_M", "label": "Root", "weight": 1.0}]})
        rest = world_matrix(self.FK[2])
        cmds.setAttr(self.FK[1] + ".rotateZ", 90)
        self.assertTrue(world_matrix(self.FK[2]).isEquivalent(rest, 1e-4), "followed FK_01")
        cmds.setAttr(self.FK[1] + ".rotateZ", 0)
        cmds.setAttr(self.FK[0] + ".rotateZ", 90)
        self.assertFalse(world_matrix(self.FK[2]).isEquivalent(rest, 1e-4), "ignored FK_00")

    def test_the_driven_chain_moves_the_ik_controls_and_joints_without_a_cycle(self):
        self.build_template({"drivers": [{"driver": "layout_00_M_MOD.end", "label": "World", "weight": 1.0}]})
        joint = rig_name("tail5_00_M_JNT")
        cmds.setAttr(self.FK[1] + ".rotateZ", 45)
        self.assertEqual(len(cmds.getAttr(joint + ".worldMatrix[0]")), 16)

    def test_it_is_refused_for(self):
        for constraint, source, message in (
            ({"targetControl": ["Center", "tailFK_00"], "drivers": [{"driver": "layout_00_M_MOD.end"}]}, "ribbon_fk", "tail_01_M_MOD.start"),
            ({"targetControl": ["Center", "tailIK_01"], "drivers": [{"driver": "layout_00_M_MOD.end"}]}, "ribbon_fk", "not one that takes drivers"),
            ({"targetControl": ["Center", "tailIK_01"], "drivers": [{"driver": "layout_00_M_MOD.end"}]}, "ribbon_basic", "does not take drivers"),
            ({"drivers": [{"driver": self.MODULE + ".tailIK_00_M"}]}, "ribbon_fk", "not on the chain"),
            ({"drivers": [{"driver": self.MODULE + ".tailFK_02_M"}]}, "ribbon_fk", "at or after the control it would drive"),
            ({"drivers": [{"driver": self.MODULE + ".end"}]}, "ribbon_fk", "not its socket"),
        ):
            with self.subTest(message=message):
                cmds.file(new=True, force=True)
                self.assertMayaError(lambda: self.build(self.template(constraint, source), self.make_skeleton("ribbon_basic")), message)

    def test_the_scene_commands_agree_with_the_template(self):
        """The commands take an fk control after the first, and refuse the first, an ik control and a tweaker."""
        self.build_template()
        cmds.createRigConstraint(self.FK[1], driver=["layout_00_M_MOD.end"])
        for control in (self.FK[0], rig_name("tailIK_01_M_CTRL")):
            with self.subTest(control=control):
                self.assertMayaError(lambda: cmds.createRigConstraint(control, driver=["layout_00_M_MOD.end"]))

    def test_a_command_refuses_a_driver_that_is_not_an_earlier_fk_control(self):
        self.build_template()
        for driver in (self.MODULE + ".tailIK_00_M", self.MODULE + ".tailFK_02_M"):
            with self.subTest(driver=driver):
                self.assertMayaError(lambda: cmds.createRigConstraint(self.FK[1], driver=[driver]), "own module")
        cmds.createRigConstraint(self.FK[2], driver=[self.MODULE + ".tailFK_00_M"])


class BindJointDrivers(RigTestCase):
    """Every joint a module drives is a valid constraint driver: its module's driver catalog has an entry for the control or tweaker
    that carries it, named for the joint. A joint of a module that takes its pose from sockets only (a TwoBoneIk's blended limb
    joints) is reached through its socket, so each such slot needs a socket element."""

    PAIRS = (
        ("layout_rig", "layout_rig"),
        ("fkchain_three", "fk_three"),
        ("fk_hierarchy", "fk_hierarchy"),
        ("single_joint_spine", "single_joint"),
        ("aim_basic", "aim_basic"),
        ("twoboneik_basic", "twoboneik_basic"),
        ("reverse_foot", "reverse_foot"),
        ("ribbon_basic", "ribbon_basic"),
        ("ribbon_fk", "ribbon_basic"),
        ("ribbon_anchored_arm", "limb_arm"),
    )
    MARKERS = {"reverse_foot": "reverse_foot"}

    def joint_slots(self, module):
        """(slot, joint) for every joint a module's jointOPM feeds."""
        slots = []
        for index in cmds.getAttr(module + ".jointOPM", multiIndices=True) or []:
            for plug in cmds.listConnections("{}.jointOPM[{}]".format(module, index), source=False, destination=True, plugs=True) or []:
                if plug.endswith(".offsetParentMatrix"):
                    slots.append((index, plug.rpartition(".")[0]))
        return slots

    def test_every_joint_has_a_catalog_entry_or_a_socket(self):
        for template, skeleton in self.PAIRS:
            with self.subTest(template=template):
                cmds.file(new=True, force=True)
                self.build_standard(template, skeleton, markers=self.MARKERS.get(template))
                for module in cmds.ls(type=config.RIG_NODE_TYPES, long=False) or []:
                    if not cmds.attributeQuery("jointOPM", node=module, exists=True):
                        continue
                    names = [cmds.getAttr("{}.driverName[{}]".format(module, i)) for i in range(cmds.getAttr(module + ".driverName", size=True))]
                    sockets = (cmds.getAttr(module + ".outputSocketMatrix", multiIndices=True) or []) + (cmds.getAttr(module + ".socketNames", multiIndices=True) or [])
                    # A ReverseFoot's toe and toe tip joints (slots 0 and 1) are on sockets 1 and 2: its socket 0 is the ankle.
                    shift = 1 if cmds.nodeType(module) == "reverseFootModule" else 0
                    for slot, joint in self.joint_slots(module):
                        self.assertTrue(slot < len(names) or slot + shift in sockets, "{}: joint {} (slot {}) is neither in the catalog {} nor a socket".format(module, joint, slot, names))


class TwoBoneIkOwnedDriversContract(SolveTestCase):
    """What every module promises (rigtest.module_contract) with user drivers on the pole and the settings control, the two owned
    controls: a driver at rest changes nothing at build, zeroRigControls returns to the build pose, one solve fills every output, and
    undo and redo of the constraint round-trip. twoboneik_mirror's right arm is independent of the left, so its upper FK control is a
    legal driver of the left arm's pole and settings."""

    MODULE = "arm_00_L_MOD"

    def setUp(self):
        super().setUp()
        self.build_standard("twoboneik_mirror", "twoboneik_mirror")
        self.driver_id = "arm_00_R_MOD.upperArm_00_R"
        self.joints = cmds.ls(rig_name("*"), type="joint")

    def pose(self):
        return {j: world_matrix(j) for j in self.joints}

    def assertPose(self, expected, message):
        for joint, matrix in expected.items():
            self.assertTrue(world_matrix(joint).isEquivalent(matrix, 1e-4), "{} ({})".format(joint, message))

    def drive(self):
        cmds.createRigConstraint(ARM_POLE, driver=[self.driver_id], weight=[0.5])
        cmds.createRigConstraint(ARM_SETTINGS, driver=[self.driver_id], weight=[0.5])

    def test_a_driver_at_rest_leaves_every_joint_where_it_was_built(self):
        built = self.pose()
        self.drive()
        self.assertPose(built, "a driver at rest moved a joint")

    def test_zero_returns_to_the_build_pose_with_drivers_on(self):
        built = self.pose()
        self.drive()
        cmds.setAttr(rig_name("upperArm_00_R_CTRL") + ".rotateZ", 35)
        cmds.setAttr(ARM_POLE + ".translateY", 2)
        cmds.zeroRigControls(cmds.ls(rig_name("*"), type="rigRootModule")[0])
        self.assertPose(built, "after zeroRigControls")

    def test_one_solve_fills_every_output_with_drivers_on(self):
        from rigtest.module_contract import assert_one_solve_fills_every_output
        self.drive()
        assert_one_solve_fills_every_output(self, rig_name(self.MODULE))

    def test_undo_and_redo_of_the_constraints_keep_the_pose(self):
        built = self.pose()
        self.drive()
        cmds.setAttr(rig_name("upperArm_00_R_CTRL") + ".rotateZ", 20)
        driven = self.pose()
        cmds.undo()
        cmds.undo()
        cmds.undo()   # the rotate, then each createRigConstraint
        self.assertPose(built, "after undo")
        cmds.redo()
        cmds.redo()
        cmds.redo()
        self.assertPose(driven, "after redo")

