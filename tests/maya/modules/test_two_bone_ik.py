"""TwoBoneIk module: contract tests, pose cases from fixtures/poses/twoboneik, and what only this module does.

The pose cases hold hand-worked numbers (design/two-bone-ik.md sections 4.2 and 4.2a). Nothing here is recorded from the rig.
"""
import copy
import json
import math
import os
import tempfile

from maya import cmds

import rigmodules.query
from rigtest import fixtures
from rigtest.case import CapturedWarnings, RigTestCase, rig_name
from rigtest.cases import add_pose_cases
from rigtest.jointclips import SolveTestCase, rig_root
from rigtest.module_contract import ModuleContract

ARM = ["upperArm_00_L_CTRL", "lowerArm_00_L_CTRL", "hand_00_L_CTRL"]
HANDLE = "armIK_00_L_CTRL"
POLE = "armPole_00_L_CTRL"
SETTINGS = "armSettings_00_L_CTRL"
LIMB_JOINTS = ["upperArm_00_M_JNT", "lowerArm_00_M_JNT", "hand_00_M_JNT"]
IK_START = "armIkStart_00_L_CTRL"
ALL_CONTROLS = ARM + [HANDLE, POLE, SETTINGS, IK_START]


class TwoBoneIkContract(ModuleContract, RigTestCase):
    TEMPLATE = "twoboneik_basic"
    SKELETON = "twoboneik_basic"
    MODULE_TYPE = "twoBoneIkModule"
    JOINT_OWNERS = {"upperArm_00_M_JNT": "arm_01_L_MOD", "lowerArm_00_M_JNT": "arm_01_L_MOD", "hand_00_M_JNT": "arm_01_L_MOD"}
    MIRROR_TEMPLATE = "twoboneik_mirror"
    MIRROR_SKELETON = "twoboneik_mirror"

    def joints_cannot_give(self, control, channel):
        """The contract poses every channel and the blend stays at 1 (IK), so the FK controls the blend hides can't come
        back from joints: the start, lower and end controls entirely (the IK root is the IK start control, which does come
        back). The joints still match, which the round trip checks."""
        name = control.split(":")[-1].split("_")[0]   # upperArm_00_L_CTRL, or upperArm_00_L_CTRL in the mirror skeleton
        return name in ("upperArm", "lowerArm", "hand")

    def controls_lost_with_joint(self, root, markup):
        """The IK handle and pole are solved from all three limb joints, so a source that lacks the hand gives
        none of the limb's controls: every one of them comes from the sidecar. The settings control has no joint anyway."""
        return [c for c in rigmodules.query.get_rig_controls(root) if cmds.nodeType(c.module) == self.MODULE_TYPE]


class TwoBoneIkDriverCatalog(RigTestCase):
    """The driver catalog (design/driver-catalog.md): entry i is control i, FK or derived, with its own world and rest.
    At blend 1 the FK controls are hidden and the limb joints follow the handle, so an FK entry is the control's world, not its joint's."""

    MODULE = "arm_01_L_MOD"

    def _plug(self, name, index):
        return "{}.{}[{}]".format(rig_name(self.MODULE), name, index)

    def assertMatricesClose(self, actual, expected, places=5):
        self.assertEqual(len(actual), 16)
        for a, e in zip(actual, expected):
            self.assertAlmostEqual(a, e, places=places)

    def test_an_entry_is_named_for_each_control(self):
        self.build_standard("twoboneik_basic", "twoboneik_basic")
        module = rig_name(self.MODULE)
        count = cmds.getAttr(module + ".driverName", size=True)
        names = [cmds.getAttr("{}.driverName[{}]".format(module, i)) for i in range(count)]
        self.assertEqual(names, [c[:-len("_CTRL")] for c in ALL_CONTROLS])

    def test_an_entrys_world_is_its_controls_world(self):
        self.build_standard("twoboneik_basic", "twoboneik_basic")
        set_attr(ARM[0], "rotateZ", 25)
        set_attr(ARM[1], "rotateY", -15)
        set_attr(HANDLE, "translateX", -2)
        set_attr(POLE, "translateY", 3)
        for index, control in enumerate(ALL_CONTROLS):
            self.assertMatricesClose(cmds.getAttr(self._plug("driverWorld", index)), world_matrix(control))

    def test_an_entrys_rest_is_its_controls_rest_world(self):
        self.build_standard("twoboneik_basic", "twoboneik_basic")
        rest = [world_matrix(control) for control in ALL_CONTROLS]
        set_attr(ARM[0], "rotateZ", 25)
        set_attr(HANDLE, "translateX", -2)
        for index, expected in enumerate(rest):
            self.assertMatricesClose(cmds.getAttr(self._plug("driverRest", index)), expected)


class TwoBoneIkPoses(RigTestCase):
    pass


add_pose_cases(TwoBoneIkPoses, "twoboneik")


def translation(node):
    return cmds.xform(rig_name(node), query=True, worldSpace=True, translation=True)


def attr(node, name):
    return cmds.getAttr("%s.%s" % (rig_name(node), name))


def set_attr(node, name, value):
    cmds.setAttr("%s.%s" % (rig_name(node), name), value)


def world_matrix(node):
    return cmds.xform(rig_name(node), query=True, worldSpace=True, matrix=True)


class TwoBoneIkBehaviour(RigTestCase):

    def build_with_constraints(self, constraints, template="twoboneik_basic", skeleton="twoboneik_basic"):
        joints = self.make_skeleton(skeleton)
        data = copy.deepcopy(fixtures.load_template(template))
        data["constraints"] = constraints
        self.build(data, joints, label="twoboneik_constraints")

    # ---- blend ---------------------------------------------------------------------------------

    def test_blend_0_is_the_fk_chain_exactly(self):
        self.build_standard("twoboneik_basic", "twoboneik_basic")
        set_attr(SETTINGS, "ikFkBlend", 0)
        set_attr(ARM[0], "rotateZ", 31.7)
        set_attr(ARM[1], "rotateY", -12.3)
        set_attr(ARM[2], "rotateX", 58.1)
        set_attr(ARM[2], "scaleY", 1.25)
        # Move the IK side too: at blend 0 it has no say.
        set_attr(HANDLE, "translateX", -3)
        set_attr(POLE, "translateY", 4)
        for control, joint in zip(ARM, LIMB_JOINTS):
            expected = world_matrix(control)
            actual = world_matrix(joint)
            for e, a in zip(expected, actual):
                self.assertAlmostEqual(e, a, places=9, msg="%s is not at %s at blend 0" % (joint, control))

    def test_blend_1_hand_follows_the_handle(self):
        self.build_standard("twoboneik_basic", "twoboneik_basic")
        set_attr(HANDLE, "translateX", -2)
        set_attr(HANDLE, "translateY", 3)
        set_attr(HANDLE, "translateZ", 1)
        set_attr(HANDLE, "rotateZ", 40)
        self.assertWorldTranslation(rig_name("hand_00_M_JNT"), translation(HANDLE), 1e-6)
        self.assertWorldRotation(rig_name("hand_00_M_JNT"), [0, 0, 40], 1e-6)

    def test_visibility_follows_the_blend(self):
        self.build_standard("twoboneik_basic", "twoboneik_basic")
        # (blend, visible controls). The FK controls show below 1, the IK handle, pole and root above 0.
        always = [SETTINGS]
        cases = [
            (1.0, always + [HANDLE, POLE, IK_START]),
            (0.0, always + ARM),
            (0.5, ALL_CONTROLS),
        ]
        for blend, visible in cases:
            set_attr(SETTINGS, "ikFkBlend", blend)
            for control in ALL_CONTROLS:
                self.assertEqual(bool(attr(control, "shown")), control in visible, "%s at blend %s" % (control, blend))
                self.assertTrue(attr(control, "visibility"), "%s: the blend must not hide it through visibility (D78)" % control)

    # ---- the ikFkBlend template key --------------------------------------------------------------

    def _with_blend(self, value):
        data = copy.deepcopy(fixtures.load_template("twoboneik_basic"))
        data["rigModules"][0]["moduleArgs"]["ikFkBlend"] = value
        return data

    def test_the_ik_fk_blend_key_sets_the_channels_value_and_rest(self):
        """ikFkBlend: 0 builds the limb in FK. The channel holds 0 and its rest is 0, so zeroRigControls returns to FK and not to IK."""
        self.build(self._with_blend(0), self.make_skeleton("twoboneik_basic"), label="twoboneik_fk")
        self.assertAlmostEqual(attr(SETTINGS, "ikFkBlend"), 0.0, places=9)
        root = cmds.ls(rig_name("*"), type="rigRootModule")[0]
        settings = [c for c in rigmodules.query.get_rig_controls(root) if c.usage == "armSettings"][0]
        channels = {c.name: c for c in rigmodules.query.get_control_channels(settings.node)}
        self.assertEqual((channels["ikFkBlend"].rest, channels["ikFkBlend"].min, channels["ikFkBlend"].max), (0.0, 0.0, 1.0))
        set_attr(SETTINGS, "ikFkBlend", 1)
        cmds.zeroRigControls(rig_name(SETTINGS))
        self.assertAlmostEqual(attr(SETTINGS, "ikFkBlend"), 0.0, places=9)

    def test_a_limb_built_with_ik_fk_blend_0_follows_its_fk_controls(self):
        self.build(self._with_blend(0), self.make_skeleton("twoboneik_basic"), label="twoboneik_fk")
        set_attr(ARM[0], "rotateZ", 20)
        set_attr(HANDLE, "translateX", -3)   # the IK side has no say at blend 0
        for control, joint in zip(ARM, LIMB_JOINTS):
            for e, a in zip(world_matrix(control), world_matrix(joint)):
                self.assertAlmostEqual(e, a, places=9, msg="%s is not at %s" % (joint, control))
        self.assertFalse(attr(HANDLE, "shown"))
        self.assertTrue(attr(ARM[1], "shown"))

    # ---- sockets and child modules -------------------------------------------------------------

    def test_sockets_and_child_plugs(self):
        self.build_standard("twoboneik_basic", "twoboneik_basic")
        module = rig_name("arm_01_L_MOD")
        sockets = [cmds.getAttr("%s.socketNames[%d]" % (module, i)) for i in range(6)]
        self.assertEqual(sockets, ['["index_0","start"]', '["index_1"]', '["index_2","end"]', '["ik"]', '["pole"]', '["settings"]'])
        plugs = [cmds.getAttr("%s.childPlugs[%d].childPlugName" % (module, i)) for i in (0, 3, 4, 5)]
        self.assertEqual(plugs, ["start", "ik", "pole", "settings"])

    def test_index_sockets_follow_the_blended_joints_and_a_child_keeps_its_visibility(self):
        self.build_standard("twoboneik_hand", "twoboneik_hand")
        finger_control = "finger_00_L_CTRL"
        # IK: the FK hand control is not drawn, the finger is, and it rides on the IK hand. The finger's DAG parent is the FK hand
        # control (the socket's transform) and is still shown, because the blend drives `shown` and not visibility.
        self.assertFalse(attr(ARM[2], "shown"))
        self.assertTrue(attr(finger_control, "shown"))
        self.assertTrue(attr(finger_control, "visibility"))
        parents = cmds.listRelatives(rig_name(finger_control), parent=True, fullPath=True) or []
        self.assertTrue(any(p.endswith("hand_00_L_CTRL") for p in parents), "the finger's DAG parent is the FK hand control")
        set_attr(HANDLE, "translateX", -5)
        set_attr(HANDLE, "translateY", 5)
        self.assertWorldTranslation(rig_name("finger_00_M_JNT"), [1, 6, 0])
        # FK: the same socket follows the FK hand.
        set_attr(SETTINGS, "ikFkBlend", 0)
        set_attr(ARM[0], "rotateZ", 90)
        self.assertWorldTranslation(rig_name("hand_00_M_JNT"), [0, 5, 0])
        self.assertWorldTranslation(rig_name("finger_00_M_JNT"), [-1, 6, 0])
        self.assertTrue(attr(finger_control, "visibility"))

    def test_a_dag_parent_and_a_matrix_parent_can_differ(self):
        """parentStructure is the DAG parent (the settings control, a socket with a control) and matrixParentStructure the matrix the
        finger follows (the blended hand, a socket that is the joint's world). Names the rigger chose, so the build does not compare them."""
        data = copy.deepcopy(fixtures.load_template("twoboneik_hand"))
        data["rigModules"][1]["parentStructure"] = {"start": "arm_01_L_MOD.settings"}
        data["rigModules"][1]["matrixParentStructure"] = {"start": "arm_01_L_MOD.end"}
        self.build(data, self.make_skeleton("twoboneik_hand"), label="twoboneik_dag_matrix")
        finger_control = "finger_00_L_CTRL"
        parents = cmds.listRelatives(rig_name(finger_control), parent=True, fullPath=True) or []
        self.assertTrue(any(p.endswith(SETTINGS) for p in parents), "the DAG parent is the settings control: %s" % parents)
        set_attr(HANDLE, "translateX", -5)
        set_attr(HANDLE, "translateY", 5)
        self.assertWorldTranslation(rig_name("finger_00_M_JNT"), [1, 6, 0])   # it still rides the IK hand

    # ---- the settings control and spaces -------------------------------------------------------

    def test_start_and_ik_take_constraint_spaces(self):
        constraints = [
            {"name": "armStartSpace_00_L_CON", "type": "Parent", "target": "arm_01_L_MOD.start", "drivers": [
                {"driver": "layout_00_M_MOD.end", "label": "Chest"}, {"driver": "layout_00_M_MOD.index_0", "label": "Hips"}]},
            {"name": "armIkSpace_00_L_CON", "type": "Parent", "target": "arm_01_L_MOD.ik", "drivers": [
                {"driver": "layout_00_M_MOD.end", "label": "Chest"}, {"driver": "layout_00_M_MOD.index_0", "label": "Hips"}]},
        ]
        self.build_with_constraints(constraints)
        for control in (ARM[0], HANDLE):
            for channel in ("space_Chest", "space_Hips"):
                self.assertTrue(cmds.attributeQuery(channel, node=rig_name(control), exists=True), control)
            self.assertFalse(cmds.attributeQuery("space", node=rig_name(control), exists=True), control)
        set_attr("layout_02_M_CTRL", "translateY", 2)
        self.assertWorldTranslation(rig_name("hand_00_M_JNT"), [5, 2, 0])
        set_attr(HANDLE, "space_Chest", 0)
        set_attr(HANDLE, "space_Hips", 1)
        self.assertWorldTranslation(rig_name("hand_00_M_JNT"), [5, 0, 0])

    def test_no_control_has_a_space_channel_until_it_is_given_drivers(self):
        self.build_standard("twoboneik_basic", "twoboneik_basic")
        for control in ARM + [HANDLE, POLE, SETTINGS]:
            self.assertFalse(cmds.attributeQuery("space", node=rig_name(control), exists=True), control)

    def test_the_settings_and_pole_can_name_their_own_parent(self):
        """The settings control takes start's parent unless the template names one, so a rigger can keep it off a moving hips or chest.
        The pole takes its own entry the same way."""
        data = copy.deepcopy(fixtures.load_template("twoboneik_basic"))
        module = next(entry for entry in data["rigModules"] if entry["moduleType"] == "TwoBoneIk")
        module["parentStructure"]["settings"] = "layout_00_M_MOD.index_0"
        module["parentStructure"]["pole"] = "layout_00_M_MOD.index_0"
        module["matrixParentStructure"] = {"settings": "layout_00_M_MOD.index_0"}
        self.build(data, self.make_skeleton("twoboneik_basic"), label="twoboneik_own_settings_parent")
        for control in (SETTINGS, POLE):
            parents = cmds.listRelatives(rig_name(control), parent=True, fullPath=True) or []
            self.assertTrue(any(p.endswith("layout_00_M_CTRL") for p in parents), "%s hangs from the hips control: %s" % (control, parents))
        start = cmds.xform(rig_name(SETTINGS), query=True, worldSpace=True, translation=True)
        set_attr("layout_02_M_CTRL", "translateY", 2)   # the chest, which start follows
        self.assertWorldTranslation(rig_name("hand_00_M_JNT"), [5, 2, 0])
        moved = cmds.xform(rig_name(SETTINGS), query=True, worldSpace=True, translation=True)
        self.assertEqual([round(v, 4) for v in moved], [round(v, 4) for v in start], "the settings control stayed with the hips")

    # ---- the solve at its edges ----------------------------------------------------------------

    def test_pole_on_the_line_keeps_the_rest_bend_and_gives_no_nan(self):
        self.build_standard("twoboneik_basic", "twoboneik_basic")
        set_attr(POLE, "translateY", -5)   # the pole sits at (2.5, 0, 0), on the root-to-handle line
        self.assertWorldTranslation(rig_name("lowerArm_00_M_JNT"), [1.8, 2.4, 0])
        set_attr(HANDLE, "translateX", -1)
        for joint in LIMB_JOINTS:
            self.assertTrue(all(math.isfinite(v) for v in translation(joint)), joint)

    def test_handle_on_the_root_folds_without_nan(self):
        self.build_standard("twoboneik_basic", "twoboneik_basic")
        set_attr(HANDLE, "translateX", -5)
        for joint in LIMB_JOINTS:
            self.assertTrue(all(math.isfinite(v) for v in translation(joint)), joint)
        # Folded: the end is |L1 - L2| = 1 from the root, along the rest axis.
        self.assertWorldTranslation(rig_name("hand_00_M_JNT"), [1, 0, 0], 1e-3)

    def test_the_channels_are_limited_to_zero_to_one(self):
        self.build_standard("twoboneik_basic", "twoboneik_basic")
        for control, name in ((SETTINGS, "ikFkBlend"), (SETTINGS, "stretch"), (SETTINGS, "soft"), (POLE, "pin")):
            plug = "%s.%s" % (rig_name(control), name)
            self.assertEqual(cmds.attributeQuery(name, node=rig_name(control), range=True), [0.0, 1.0])
            self.assertMayaError(lambda: cmds.setAttr(plug, 7), "maximum")
            self.assertMayaError(lambda: cmds.setAttr(plug, -1), "minimum")
        # The module's own inputs clamp too, for a value that reaches them another way.
        module = rig_name("arm_01_L_MOD")
        for name in ("ikFkBlend", "stretch", "soft", "pin"):
            self.assertEqual(cmds.attributeQuery(name, node=module, range=True), [0.0, 1.0])

    # ---- the animation interface ---------------------------------------------------------

    def test_channels_defaults_ranges_and_mirror_modes(self):
        self.build_standard("twoboneik_basic", "twoboneik_basic")

        def channels(control):
            return {c.name: c for c in rigmodules.query.get_control_channels(rig_name(control))}

        settings = channels(SETTINGS)
        self.assertEqual(sorted(settings), ["ikFkBlend", "soft", "stretch", "visibility"])
        self.assertEqual((settings["ikFkBlend"].rest, settings["ikFkBlend"].min, settings["ikFkBlend"].max), (1.0, 0.0, 1.0))
        self.assertEqual((settings["stretch"].rest, settings["soft"].rest), (0.0, 0.0))
        self.assertEqual({c.mirror for c in settings.values()}, {"copy"})   # visibility is a built-in channel and copies

        handle = channels(HANDLE)
        self.assertEqual(sorted(handle), ["roll", "rotateX", "rotateY", "rotateZ", "translateX", "translateY", "translateZ"])
        self.assertEqual((handle["roll"].type, handle["roll"].rest, handle["roll"].mirror), ("doubleAngle", 0.0, "negate"))
        self.assertEqual({c.mirror for n, c in handle.items() if n != "roll"}, {"copy"})

        pole = channels(POLE)
        self.assertEqual(sorted(pole), ["pin", "translateX", "translateY", "translateZ"])
        self.assertEqual((pole["pin"].rest, pole["pin"].mirror), (0.0, "copy"))

        # The IK root has only its translation.
        self.assertEqual(sorted(channels(IK_START)), ["translateX", "translateY", "translateZ"])

        # The FK controls are FkChain's: translate, rotate and scale. The module drives each one's visibility, so it is no channel.
        for control in ARM:
            self.assertEqual(len(channels(control)), 9, control)

    def test_keep_list_leaves_only_the_named_channels_keyable_and_unlocked(self):
        self.build_standard("twoboneik_basic", "twoboneik_basic")
        free = {
            HANDLE: {"translateX", "translateY", "translateZ", "rotateX", "rotateY", "rotateZ"},
            POLE: {"translateX", "translateY", "translateZ"},
            IK_START: {"translateX", "translateY", "translateZ"},
            SETTINGS: set(),
        }
        for control, kept in free.items():
            for channel in ("translate", "rotate", "scale"):
                for axis in "XYZ":
                    name = channel + axis
                    plug = "%s.%s" % (rig_name(control), name)
                    if name in kept:
                        self.assertTrue(cmds.getAttr(plug, keyable=True) and not cmds.getAttr(plug, lock=True), plug)
                    else:
                        self.assertTrue(cmds.getAttr(plug, lock=True) and not cmds.getAttr(plug, keyable=True), "%s should be locked and hidden" % plug)

    def test_mirroring_a_pose_negates_roll_and_copies_the_rest(self):
        joints = self.make_skeleton("twoboneik_mirror")
        self.build("twoboneik_mirror", joints)
        root = cmds.ls(rig_name("*"), type="rigRootModule")[0]
        left, right = "armIK_00_L_CTRL", "armIK_00_R_CTRL"
        set_attr(left, "roll", 35)
        set_attr("armSettings_00_L_CTRL", "stretch", 0.4)
        set_attr("armPole_00_L_CTRL", "pin", 0.25)
        path = os.path.join(tempfile.mkdtemp(), "arm.json").replace("\\", "/")
        cmds.saveRigPose(root, file=path)
        cmds.zeroRigControls(root)
        cmds.loadRigPose(root, file=path, mirror=True)
        self.assertAlmostEqual(attr(right, "roll"), -35, places=4)
        self.assertAlmostEqual(attr("armSettings_00_R_CTRL", "stretch"), 0.4, places=6)
        self.assertAlmostEqual(attr("armPole_00_R_CTRL", "pin"), 0.25, places=6)
        self.assertAlmostEqual(attr(left, "roll"), 0, places=6)

    # ---- playback ------------------------------------------------------------------------------

    def test_playback_never_pulls_the_match_outputs(self):
        """The match outputs allocate in compute(), so only setRigIkFkBlend may pull them. Maya's profiler
        records computeMatch's scope: a keyed playback range must leave it out, while the same recording sees the module's
        other outputs (so it is recording) and sees computeMatch once a match output is pulled (so the scope fires)."""
        import maya.OpenMaya
        self.build_standard("twoboneik_basic", "twoboneik_basic")
        cmds.evaluationManager(mode="off")   # plain DG: only what is pulled evaluates
        module = rig_name("arm_01_L_MOD")
        for frame, blend, handle in ((1, 1.0, 0.0), (6, 0.5, 2.0), (12, 0.0, -2.0), (18, 1.0, 3.0)):
            cmds.setKeyframe(rig_name(SETTINGS) + ".ikFkBlend", time=frame, value=blend)
            cmds.setKeyframe(rig_name(HANDLE) + ".translateX", time=frame, value=handle)

        def recorded_events(action):
            cmds.profiler(reset=True)
            cmds.profiler(sampling=True)
            try:
                action()
            finally:
                cmds.profiler(sampling=False)
            profiler = maya.OpenMaya.MProfiler
            return [(profiler.getEventName(i), profiler.getDescription(i)) for i in range(profiler.getEventCount())]

        def play():
            for frame in range(1, 19):
                cmds.currentTime(frame)
                for joint in LIMB_JOINTS:
                    cmds.getAttr(rig_name(joint) + ".worldMatrix[0]")

        def pull_match():
            cmds.setAttr(rig_name(HANDLE) + ".translateY", 0.5)
            cmds.getAttr(module + ".fkMatchLocal[0]")

        playback = recorded_events(play)
        self.assertTrue(any(name.endswith("arm_01_L_MOD") and description == "jointOPM" for name, description in playback),
                        "the profiler did not record the module's evaluation")
        self.assertFalse(any("computeMatch" in name for name, _ in playback), "playback pulled a match output")
        pulled = recorded_events(pull_match)
        self.assertTrue(any("computeMatch" in name for name, _ in pulled), "computeMatch left no profiler event")


class TwoBoneIkDerivedControls(RigTestCase):
    """The IK handle, pole and settings controls come from the three limb joints: where they sit, how they are named, and
    what an old template does. Expectations are worked by hand from the fixtures' joint positions."""

    def _template(self, name="twoboneik_basic", **args):
        """A copy of a fixture template with its offsets and controlName replaced by args."""
        data = copy.deepcopy(fixtures.load_template(name))
        module_args = data["rigModules"][0]["moduleArgs"]
        for key in ("controlName", "poleOffset", "settingsOffset"):
            module_args.pop(key, None)
        module_args.update(args)
        return data

    def _usages(self):
        root = cmds.ls(rig_name("*"), type="rigRootModule")[0]
        return sorted(c.usage for c in rigmodules.query.get_rig_controls(root) if c.usage.endswith(("IK", "Pole", "Settings")))

    def _build_basic(self, **args):
        self.build(self._template(**args), self.make_skeleton("twoboneik_basic"), label="derived")

    # ---- placement -----------------------------------------------------------------------------

    def test_the_default_settings_control_of_a_mirrored_limb_is_the_reflection(self):
        """Without settingsOffset the right side's default is -X from its end, the reflection of the left's."""
        data = self._template("twoboneik_mirror", controlName="arm", poleOffset=[0.7, 2.6, 0])
        self.build_standard(data, "twoboneik_mirror")
        left = cmds.xform(rig_name("armSettings_00_L_CTRL"), query=True, worldSpace=True, translation=True)
        right = cmds.xform(rig_name("armSettings_00_R_CTRL"), query=True, worldSpace=True, translation=True)
        for expected, actual in zip([left[0], left[1], left[2]], [-right[0], right[1], right[2]]):
            self.assertAlmostEqual(expected, actual, places=4)
        self.assertGreater(left[0], 6.0)

    # ---- a world-aligned handle ----------------------------------------------------------

    def _assert_bind_pose_kept(self):
        """The IK joints take their own rest offsets, so any handle rotation leaves the joints on the FK controls at rest."""
        for control, joint in zip(ARM, LIMB_JOINTS):
            for e, a in zip(world_matrix(control), world_matrix(joint)):
                self.assertAlmostEqual(e, a, places=6, msg="%s moved off %s" % (joint, control))

    def test_ik_orient_to_world_gives_the_handle_world_axes_on_a_turned_hand(self):
        """The tilted arm's hand is turned 35 degrees about Z, and the handle normally turns with it. With ikOrientToWorld the
        handle is on world axes and the hand is where it was."""
        data = self._template("ribbon_arm", controlName="arm", poleOffset=[0, -4.7, 0], settingsOffset=[-8, 8, 0], ikOrientToWorld=True)
        self.build(data, self.make_skeleton("ribbon_arm_tilted"), label="world_handle")
        self.assertWorldRotation(rig_name(HANDLE), [0, 0, 0], 1e-6)
        self.assertWorldRotation(rig_name("hand_00_M_JNT"), [0, 0, 35], 1e-4)
        self.assertWorldTranslation(rig_name(HANDLE), translation("hand_00_M_JNT"), 1e-6)

    def test_ik_orient_to_world_keeps_the_bind_pose_and_turning_the_handle_turns_the_hand(self):
        self._build_basic(controlName="arm", ikOrientToWorld=True)
        self._assert_bind_pose_kept()
        set_attr(HANDLE, "rotateZ", 40)
        self.assertWorldRotation(rig_name("hand_00_M_JNT"), [0, 0, 40], 1e-6)

    def test_ik_align_to_pole_turns_the_handle_about_y_so_z_faces_the_pole(self):
        """End (5,0,0), mid (1.8,2.4,0), poleOffset (0,2.6,3): the pole is (1.8,5,3), so the horizontal line from the end to it is
        (-3.2,0,3). +Z along it is a turn about Y of atan2(-3.2, 3) = -46.85 degrees, with nothing about X or Z."""
        self._build_basic(controlName="arm", poleOffset=[0, 2.6, 3], ikOrientToWorld=True, ikAlignToPole=True)
        self.assertWorldRotation(rig_name(HANDLE), [0, math.degrees(math.atan2(-3.2, 3)), 0], 1e-4)
        self.assertWorldTranslation(rig_name(HANDLE), [5, 0, 0])
        self._assert_bind_pose_kept()

    # ---- the pole's space is a constraint (poleParentDefault removed) ----------------------------

    def _move_handle_and_get_pole_motion(self):
        """Moves the handle by a pure translation and returns (the handle's world motion, the pole's). The handle takes the end
        joint's axes, so its translate is not in world axes: the test compares world motions, not channel values."""
        pole_rest, handle_rest = translation(POLE), translation(HANDLE)
        cmds.setAttr(rig_name(HANDLE + ".translate"), 1, 2, 0)
        handle_motion = [n - r for n, r in zip(translation(HANDLE), handle_rest)]
        pole_motion = [n - r for n, r in zip(translation(POLE), pole_rest)]
        self.assertGreater(sum(v * v for v in handle_motion), 1.0)
        return handle_motion, pole_motion

    @staticmethod
    def _pole_follows_handle(data, module="arm_01_L_MOD", mirror=False):
        """The template's constraint that puts the pole on the IK handle: what poleParentDefault "ik" built."""
        data["constraints"] = [{"name": "armPoleSpace_00_L_CON", "targetControl": ["Left", "armPole"], "mirror": mirror,
                                "drivers": [{"driver": module + ".armIK_00_L", "label": "Ik", "weight": 1.0}]}]
        return data

    def test_left_out_the_pole_stays_when_the_handle_moves(self):
        self._build_basic(controlName="arm")
        self.assertFalse(cmds.attributeQuery("space", node=rig_name(POLE), exists=True))
        _, pole_motion = self._move_handle_and_get_pole_motion()
        for value in pole_motion:
            self.assertAlmostEqual(value, 0.0, places=4)

    def test_the_pole_has_no_space_channel(self):
        self._build_basic(controlName="arm")
        self.assertNotIn("space", [c.name for c in rigmodules.query.get_control_channels(rig_name(POLE))])

    def test_a_constraint_on_the_ik_handle_makes_the_pole_follow_it(self):
        self.build(self._pole_follows_handle(self._template(controlName="arm")), self.make_skeleton("twoboneik_basic"), label="pole_on_handle")
        handle_motion, pole_motion = self._move_handle_and_get_pole_motion()
        for handle_value, pole_value in zip(handle_motion, pole_motion):
            self.assertAlmostEqual(pole_value, handle_value, places=4)

    def test_the_constraint_at_rest_puts_the_pole_where_the_plug_does(self):
        data = self._pole_follows_handle(self._template(controlName="arm", poleOffset=[0, 2.6, 0]))
        self.build(data, self.make_skeleton("twoboneik_basic"), label="pole_on_handle")
        self.assertWorldTranslation(rig_name(POLE), [1.8, 5, 0])
        self._assert_bind_pose_kept()

    def test_both_sides_of_a_mirrored_limb_take_the_constraint(self):
        data = self._pole_follows_handle(self._template("twoboneik_mirror", controlName="arm"), module="arm_00_L_MOD", mirror=True)
        self.build_standard(data, "twoboneik_mirror")
        for side in ("L", "R"):
            pole = rig_name("armPole_00_%s_CTRL" % side)
            self.assertEqual(len(json.loads(cmds.getRigConstraints(rigmodules.query.get_rig_info(pole).rig_root))["constraints"]), 2)

    def test_the_removed_pole_parent_default_key_is_a_read_error_with_the_recipe(self):
        for value in ("parent", "ik"):
            with self.subTest(value=value):
                self.assertMayaError(lambda: self._build_basic(controlName="arm", poleParentDefault=value), "poleParentDefault", "targetControl", "IK_00_")

    # ---- a straight limb -----------------------------------------------------------------------

    def test_a_straight_limb_bends_toward_its_pole_when_the_handle_comes_in(self):
        self.build_standard("twoboneik_straight", "twoboneik_straight")
        set_attr("armIK_00_L_CTRL", "translateX", -4)
        for joint in ("upperArm_00_L_JNT", "lowerArm_00_L_JNT", "hand_00_L_JNT"):
            self.assertTrue(all(math.isfinite(v) for v in translation(joint)), joint)
        # The pole is below the limb, so the elbow bends down.
        self.assertLess(translation("lowerArm_00_L_JNT")[1], -0.1)

    # ---- names ---------------------------------------------------------------------------------

    def test_control_name_sets_the_base_of_the_usages(self):
        self._build_basic(controlName="wing")
        self.assertEqual(self._usages(), ["wingIK", "wingPole", "wingSettings"])
        for node in ("wingIK_00_L_CTRL", "wingPole_00_L_CTRL", "wingSettings_00_L_CTRL"):
            self.assertExists(rig_name(node))

    def test_the_default_base_is_the_first_joints_usage(self):
        self._build_basic()
        self.assertEqual(self._usages(), ["upperArmIK", "upperArmPole", "upperArmSettings"])

    # ---- no joints on the derived controls -----------------------------------------------------

    def test_there_are_no_joints_on_the_derived_controls(self):
        self.build_standard("twoboneik_basic", "twoboneik_basic")
        indices = cmds.getAttr(rig_name("arm_01_L_MOD.jointOPM"), multiIndices=True)
        self.assertEqual(list(indices), [0, 1, 2], "only the three limb joints are driven")

    # ---- an old template -----------------------------------------------------------------------

    def test_a_version_1_template_reads_and_builds_with_the_derived_places(self):
        """Version 1 named three marker joints (ik, pole, settings). The update step drops them and has no scene to turn their
        positions into offsets, so the controls are where a version 2 template with no offsets puts them, which is not where
        the old pole (2.5,5,0) and settings joint (0,8,0) were. The marker joints stay in the skeleton, unclaimed."""
        self.build_standard("twoboneik_v1", "twoboneik_v1")
        self.assertWorldTranslation(rig_name("upperArmIK_00_L_CTRL"), [5, 0, 0])
        self.assertWorldTranslation(rig_name("upperArmPole_00_L_CTRL"), [1.8, 9.4, 0])
        self.assertWorldTranslation(rig_name("upperArmSettings_00_L_CTRL"), [6.75, 0, 0])
        for joint in LIMB_JOINTS:
            self.assertTrue(all(math.isfinite(v) for v in translation(joint)), joint)


FOOT = "foot_00_L_CTRL"
TARGET_LIMB = "arm_01_L_MOD"
TARGET_JOINTS = ["upperArm_00_L_JNT", "lowerArm_00_L_JNT", "hand_00_L_JNT"]


class TwoBoneIkIkTarget(RigTestCase):
    """ikTarget (D62 section 8, on TwoBoneIk since D80 phase 2): a foot-shaped module (an FkChain with one joint at the hand) hangs from
    the TwoBoneIk's ik socket and feeds its ikTarget plug (twoboneik_foot). The arm is upper arm (0,0,0), lower arm (4,0,0), hand
    (4,4,0), bones 4 and 4. Expectations are worked from that: the end joint reaches where the foot control is, and a pose of the foot
    control is whatever direction it moved."""

    def _build(self):
        self.build_standard("twoboneik_foot", "twoboneik_foot")

    def _raise_the_foot(self, amount=1.0):
        cmds.setAttr(rig_name(FOOT + ".translateY"), amount)
        return translation(FOOT)

    def test_a_two_bone_ik_with_no_target_reaches_its_handle(self):
        data = copy.deepcopy(fixtures.load_template("twoboneik_foot"))
        data["rigModules"] = data["rigModules"][:1]
        del data["rigModules"][0]["parentStructure"]["ikTarget"]
        self.build(data, self.make_skeleton("twoboneik_foot"), label="twoboneik_no_target")
        self.assertFalse(cmds.getAttr(rig_name(TARGET_LIMB + ".ikTargetConnected")))
        cmds.setAttr(rig_name(HANDLE + ".translateY"), 1.0)
        self.assertWorldTranslation(rig_name(TARGET_JOINTS[2]), translation(HANDLE), 1e-4)

    def test_the_foot_at_rest_leaves_the_limb_where_it_is(self):
        self._build()
        self.assertTrue(cmds.getAttr(rig_name(TARGET_LIMB + ".ikTargetConnected")))
        self.assertWorldTranslation(rig_name(TARGET_JOINTS[2]), [4, 4, 0], 1e-4)
        self.assertWorldTranslation(rig_name(FOOT), [4, 4, 0], 1e-4)

    def test_the_target_comes_from_the_foot_and_the_foot_from_the_handles_own_sockets(self):
        """The ik, pole and settings sockets are on handleSocketMatrix, apart from outputSocketMatrix, which the target moves."""
        self._build()
        target = cmds.listConnections(rig_name(TARGET_LIMB + ".ikTargetMatrix"), source=True, destination=False, plugs=True)
        self.assertEqual([p.split(":")[-1] for p in target], ["foot_01_L_MOD.outputSocketMatrix[0]"])
        start = cmds.listConnections(rig_name("foot_01_L_MOD.childPlugs[0].childPlugParentMatrix"), source=True, destination=False, plugs=True)
        self.assertEqual([p.split(":")[-1] for p in start], [TARGET_LIMB + ".handleSocketMatrix[3]"])

    def test_the_end_joint_reaches_the_foot_and_the_handle_stays(self):
        """The foot control moves one unit. The handle, which the foot hangs from, does not, and the hand goes where the foot is: its
        distance from the root is then under the reach of 8, so nothing stretches or softens, and the bones keep their lengths."""
        self._build()
        handle = translation(HANDLE)
        pole = translation(POLE)
        foot = self._raise_the_foot(1.0)
        self.assertAlmostEqual(math.dist(foot, [4, 4, 0]), 1.0, places=4)
        self.assertWorldTranslation(rig_name(TARGET_JOINTS[2]), foot, 1e-4)
        self.assertWorldTranslation(rig_name(HANDLE), handle, 1e-5)
        self.assertWorldTranslation(rig_name(POLE), pole, 1e-5)
        lower = translation(TARGET_JOINTS[1])
        self.assertAlmostEqual(math.dist([0, 0, 0], lower), 4.0, places=4)
        self.assertAlmostEqual(math.dist(lower, foot), 4.0, places=4)

    def test_in_fk_the_target_is_ignored(self):
        self._build()
        cmds.setAttr(rig_name(SETTINGS + ".ikFkBlend"), 0)
        self._raise_the_foot(1.0)
        self.assertWorldTranslation(rig_name(TARGET_JOINTS[2]), [4, 4, 0], 1e-4)

    def test_a_half_blend_is_halfway_between_fk_and_the_target(self):
        self._build()
        foot = self._raise_the_foot(1.0)
        cmds.setAttr(rig_name(SETTINGS + ".ikFkBlend"), 0.5)
        end = translation(TARGET_JOINTS[2])
        for axis in range(3):
            self.assertAlmostEqual(end[axis], (4, 4, 0)[axis] * 0.5 + foot[axis] * 0.5, places=3)

    def test_the_graph_has_no_cycle_in_either_evaluation_mode(self):
        """TwoBoneIk to foot to TwoBoneIk is acyclic at the plug level: the ik, pole and settings sockets never read ikTarget. Maya
        reports a real cycle as a warning when it evaluates."""
        self._build()
        mode = cmds.evaluationManager(query=True, mode=True)[0]
        self.addCleanup(cmds.evaluationManager, mode=mode)
        for evaluation in ("off", "parallel"):
            with self.subTest(mode=evaluation):
                cmds.evaluationManager(mode=evaluation)
                with CapturedWarnings() as warnings:
                    foot = self._raise_the_foot(1.0 if evaluation == "off" else 1.5)
                    self.assertWorldTranslation(rig_name(TARGET_JOINTS[2]), foot, 1e-4)
                    cmds.dgdirty(allPlugs=True)
                    cmds.getAttr(rig_name(TARGET_JOINTS[2] + ".worldMatrix[0]"))
                self.assertFalse(warnings.contain("ycle"), warnings.messages)

    def test_the_loop_through_a_socket_that_sees_the_target_is_still_an_error(self):
        data = copy.deepcopy(fixtures.load_template("twoboneik_foot"))
        data["rigModules"][1]["parentStructure"]["start"] = TARGET_LIMB + ".end"
        self.assertMayaError(lambda: self.build(data, self.make_skeleton("twoboneik_foot"), label="twoboneik_foot_loop"), "cycle")
        self.assertNothingBuilt()

    def test_undo_and_redo_rebuild_the_target(self):
        self._build()
        cmds.undo()
        self.assertEqual(cmds.ls(type="rigRootModule"), [])
        cmds.redo()
        foot = self._raise_the_foot(1.0)
        self.assertWorldTranslation(rig_name(TARGET_JOINTS[2]), foot, 1e-4)

    def test_a_match_both_ways_with_a_raised_foot_puts_no_pop_in_the_hand(self):
        """The match places the handle so the foot's motion lands the hand on the joints, as a Limb's does (D74)."""
        self._build()
        self._raise_the_foot(1.0)
        before = cmds.xform(rig_name(TARGET_JOINTS[2]), query=True, worldSpace=True, matrix=True)
        for blend in (0, 1):
            with self.subTest(blend=blend):
                cmds.setRigIkFkBlend(rig_name(TARGET_LIMB), blend=blend)
                after = cmds.xform(rig_name(TARGET_JOINTS[2]), query=True, worldSpace=True, matrix=True)
                for got, want in zip(after, before):
                    self.assertAlmostEqual(got, want, places=4)


class TwoBoneIkIkTargetRestore(SolveTestCase):
    """ikTarget is not a child plug, so the module loop does not stop a restore ordering the modules, and a rig at rest comes back where
    it was. An FkChain on the target gives the TwoBoneIk no motion (only a ReverseFoot's inverse does, D74)."""

    def test_a_restore_orders_a_two_bone_ik_and_its_foot(self):
        self.build_standard("twoboneik_foot", "twoboneik_foot")
        rest = self.snapshot()
        clip = self.write_clip(rest, [rest])
        sidecar = self.write_sidecar({})
        cmds.poseRigFromJointPose(rig_root(), jointPose=clip, sidecar=sidecar)
        self.assertJointsAt(rest)
