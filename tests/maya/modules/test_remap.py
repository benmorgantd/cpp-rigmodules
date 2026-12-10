"""rigRemap: the remaps list, the channels' maths, the sculptable curve ramp and getRigRemap. The read-phase checks are the
remap_* validation cases in fixtures/validation.

Setup (fixtures/templates/remap_basic.json): one remap with two channels on an FkChain's first control a.
  blink: reads a.translateY over 0..2, curve (0, 0) to (1, 1) linear, out 0..10, nothing connected to its output.
      translateY 1 is t = 0.5, so 5.
  drive: reads a.translateX over 0..1, curve through (0.5, 0.2), smooth, and feeds b.translateY.
      translateX 0.5 sits on the curve's middle point, so 0.2 whatever the interpolation.

RampMatchesCurveEval compares core/CurveEval, which compute() runs, with Maya's own MRampAttribute, which draws the widget.
"""
import json
import os
import tempfile

from maya import cmds
from maya.api import OpenMaya

from rigtest import fixtures
from rigtest.case import RigTestCase, rig_name

REMAP = "lidRemap_00_M_CON"
CONTROL = "a_00_M_CTRL"
FOLLOWER = "b_00_M_CTRL"

# Maya's ramp interpolation ids, which CurveEval's enum shares.
STEP, LINEAR, SMOOTH, SPLINE = 0, 1, 2, 3
INTERP_NAMES = {STEP: "step", LINEAR: "linear", SMOOTH: "smooth", SPLINE: "spline"}


def output(index=0):
    return "%s.outputs[%d]" % (rig_name(REMAP), index)


class RemapBehaviour(RigTestCase):

    def setUp(self):
        super().setUp()
        self.build_standard("remap_basic", "fk_pushout")

    def test_it_is_a_constraint_kind_node_on_the_rig_root(self):
        self.assertEqual(cmds.nodeType(rig_name(REMAP)), "rigRemap")
        self.assertTrue(cmds.listConnections(rig_name(REMAP) + ".rigRoot"))

    def test_a_channel_normalises_its_input_and_scales_the_curve_to_the_output_range(self):
        cmds.setAttr(rig_name(CONTROL + ".translateY"), 1.0)
        self.assertAlmostEqual(cmds.getAttr(output(0)), 5.0, places=5)
        cmds.setAttr(rig_name(CONTROL + ".translateY"), 0.5)
        self.assertAlmostEqual(cmds.getAttr(output(0)), 2.5, places=5)

    def test_clamp_holds_the_output_at_its_ends(self):
        cmds.setAttr(rig_name(CONTROL + ".translateY"), 9.0)
        self.assertAlmostEqual(cmds.getAttr(output(0)), 10.0, places=5)
        cmds.setAttr(rig_name(CONTROL + ".translateY"), -3.0)
        self.assertAlmostEqual(cmds.getAttr(output(0)), 0.0, places=5)

    def test_an_inverted_input_range_runs_the_other_way(self):
        cmds.setAttr(rig_name(REMAP) + ".channels[0].inMin", 2.0)
        cmds.setAttr(rig_name(REMAP) + ".channels[0].inMax", 0.0)
        cmds.setAttr(rig_name(CONTROL + ".translateY"), 0.5)
        self.assertAlmostEqual(cmds.getAttr(output(0)), 7.5, places=5)

    def test_an_output_feeds_the_plug_the_template_names(self):
        cmds.setAttr(rig_name(CONTROL + ".translateX"), 0.5)
        self.assertAlmostEqual(cmds.getAttr(rig_name(FOLLOWER + ".translateY")), 0.2, places=5)
        self.assertEqual(cmds.listConnections(output(1), plugs=True), [rig_name(FOLLOWER + ".translateY").lstrip(":")])

    def test_an_output_nothing_is_connected_to_still_evaluates_in_place_and_after_a_reload(self):
        # compute() writes the output element it finds in the datablock, and falls back to a builder only when the element
        # is not there (a loaded scene with an unconnected output). Both paths must give the same number.
        cmds.setAttr(rig_name(CONTROL + ".translateY"), 1.0)
        self.assertAlmostEqual(cmds.getAttr(output(0)), 5.0, places=5)
        path = os.path.join(tempfile.mkdtemp(), "remap.ma").replace("\\", "/")
        cmds.file(rename=path)
        cmds.file(save=True, type="mayaAscii")
        cmds.file(path, open=True, force=True)
        self.assertAlmostEqual(cmds.getAttr(output(0)), 5.0, places=5)
        cmds.setAttr(rig_name(CONTROL + ".translateY"), 0.5)
        self.assertAlmostEqual(cmds.getAttr(output(0)), 2.5, places=5)

    def test_sculpting_the_ramp_changes_the_output_and_getRigRemap_reports_it(self):
        ramp = rig_name(REMAP) + ".channels[0].curve[1]"
        cmds.setAttr(ramp + ".curve_FloatValue", 0.5)
        cmds.setAttr(rig_name(CONTROL + ".translateY"), 1.0)
        self.assertAlmostEqual(cmds.getAttr(output(0)), 2.5, places=5)
        channels = json.loads(cmds.getRigRemap(rig_name(REMAP)))
        self.assertEqual(channels[0]["curve"], [[0.0, 0.0], [1.0, 0.5]])

    def test_getRigRemap_returns_the_template_channels(self):
        channels = json.loads(cmds.getRigRemap(rig_name(REMAP)))
        self.assertEqual([channel["name"] for channel in channels], ["blink", "drive"])
        blink, drive = channels
        self.assertEqual(blink["source"], CONTROL + ".translateY")
        self.assertEqual((blink["inMin"], blink["inMax"], blink["outMin"], blink["outMax"]), (0.0, 2.0, 0.0, 10.0))
        self.assertEqual((blink["interp"], blink["clamp"]), ("linear", True))
        self.assertEqual(drive["interp"], "smooth")
        self.assertEqual(drive["curve"], [[0.0, 0.0], [0.5, 0.2], [1.0, 1.0]])
        self.assertEqual(drive["connectTo"], FOLLOWER + ".translateY")
        self.assertNotIn("connectTo", blink)

    def test_what_getRigRemap_reports_builds_the_same_remap_again(self):
        channels = json.loads(cmds.getRigRemap(rig_name(REMAP)))
        data = fixtures.load_template("remap_basic")
        data["remaps"][0]["channels"] = channels
        self.build(data, self.make_skeleton("fk_pushout"), namespace="again")
        self.assertEqual(json.loads(cmds.getRigRemap("again:" + REMAP)), channels)

    def test_getRigRemap_names_a_curve_whose_points_have_different_interpolations_mixed(self):
        cmds.setAttr(rig_name(REMAP) + ".channels[0].curve[0].curve_Interp", SPLINE)
        channels = json.loads(cmds.getRigRemap(rig_name(REMAP)))
        self.assertEqual(channels[0]["interp"], "mixed")

    def test_getRigRemap_refuses_a_node_that_is_not_a_remap(self):
        self.assertMayaError(lambda: cmds.getRigRemap(rig_name(CONTROL)), "not a rigRemap node")

    def test_undo_and_redo_bring_the_channels_and_the_curve_back(self):
        before = cmds.getRigRemap(rig_name(REMAP))
        cmds.undo()
        self.assertFalse(cmds.objExists(rig_name(REMAP)))
        cmds.redo()
        self.assertEqual(cmds.getRigRemap(rig_name(REMAP)), before)


class RemapAttributeEditor(RigTestCase):
    """Maya's own ramp control cannot draw a ramp nested in a compound array, so the module ships the node's template
    (scripts/AErigRemapTemplate.mel, found through RigModules.mod, which the runner's MAYA_MODULE_PATH points at).

    A batch session has no editor, so the procedures cannot run here: this only checks Maya finds the file by the node type's
    name and that sourcing it defines the helpers. What they draw was checked in a GUI Maya (a ramp per channel, a point added
    and dragged, the output following)."""

    def test_maya_finds_the_attribute_editor_template_and_defines_its_helpers(self):
        from maya import mel
        self.assertEqual(mel.eval('exists "AErigRemapTemplate"'), 1)
        mel.eval('source "AErigRemapTemplate.mel"')
        for procedure in ("AErigRemapTemplate", "rigRemapChannelsNew", "rigRemapChannelsReplace", "rigRemapAddRamp"):
            self.assertEqual(mel.eval('exists "%s"' % procedure), 1, procedure)


class RemapBuildErrors(RigTestCase):

    def test_a_target_that_is_not_a_plug_fails_the_build_and_names_it(self):
        data = fixtures.load_template("remap_basic")
        data["remaps"][0]["channels"][1]["connectTo"] = "b_00_M_CTRL.noSuchAttribute"
        self.assertMayaError(lambda: self.build(data, self.make_skeleton("fk_pushout")), "noSuchAttribute")


class RampMatchesCurveEval(RigTestCase):
    """The ramp widget draws its own interpolation, and the node computes core/CurveEval's. This compares the two at 100
    positions per interpolation and prints the largest difference per type, so a widget that lies shows up as a number."""

    TOLERANCE = 1.0e-4

    # Each set is (position, value) points. "outside" does not span 0..1, to check what the curve does beyond its ends.
    SETS = {
        "monotone": [(0.0, 0.0), (0.3, 0.1), (0.6, 0.9), (1.0, 1.0)],
        "bump": [(0.0, 0.0), (0.4, 1.0), (0.7, 0.2), (1.0, 0.8)],
        "two": [(0.0, 0.0), (1.0, 1.0)],
        "five": [(0.0, 0.2), (0.15, 0.8), (0.5, 0.3), (0.75, 0.6), (1.0, 0.0)],
        "outside": [(0.2, 0.3), (0.8, 0.9)],
        "close": [(0.0, 0.0), (0.45, 0.9), (0.5, 0.1), (1.0, 1.0)],
    }
    POSITIONS = [(k + 0.5) / 100.0 for k in range(100)]

    def make_node(self, points, interps):
        node = cmds.createNode("rigRemap")
        cmds.setAttr(node + ".channels[0].clamp", True)
        for i, ((position, value), interp) in enumerate(zip(points, interps)):
            base = "%s.channels[0].curve[%d]" % (node, i)
            cmds.setAttr(base + ".curve_Position", position)
            cmds.setAttr(base + ".curve_FloatValue", value)
            cmds.setAttr(base + ".curve_Interp", interp)
        return node, self.make_reference_ramp(points, interps)

    def make_reference_ramp(self, points, interps):
        """The widget's own curve: a remapValue's ramp with the same points. MRampAttribute cannot evaluate a ramp that lives inside
        a compound array (Maya crashes), so the reference is a top-level ramp, which is the same interpolation code."""
        reference = cmds.createNode("remapValue")
        for index in cmds.getAttr(reference + ".value", multiIndices=True) or []:
            cmds.removeMultiInstance("%s.value[%d]" % (reference, index), b=True)
        for i, ((position, value), interp) in enumerate(zip(points, interps)):
            base = "%s.value[%d]" % (reference, i)
            cmds.setAttr(base + ".value_Position", position)
            cmds.setAttr(base + ".value_FloatValue", value)
            cmds.setAttr(base + ".value_Interp", interp)
        selection = OpenMaya.MSelectionList()
        selection.add(reference + ".value")
        return OpenMaya.MRampAttribute(selection.getPlug(0))

    def deviation(self, points, interps):
        node, ramp = self.make_node(points, interps)
        worst = 0.0
        for position in self.POSITIONS:
            cmds.setAttr(node + ".channels[0].input", position)
            computed = cmds.getAttr(node + ".outputs[0]")
            worst = max(worst, abs(computed - ramp.getValueAtPosition(position)))
        return worst

    def test_every_interpolation_matches_the_widget(self):
        report = []
        for interp in (STEP, LINEAR, SMOOTH, SPLINE):
            worst = 0.0
            for name, points in self.SETS.items():
                deviation = self.deviation(points, [interp] * len(points))
                self.assertLess(deviation, self.TOLERANCE, "%s on the %s set" % (INTERP_NAMES[interp], name))
                worst = max(worst, deviation)
            report.append("%s %.2e" % (INTERP_NAMES[interp], worst))
        print("rigRemap curve vs MRampAttribute, max deviation over 100 positions and %d point sets: %s"
              % (len(self.SETS), ", ".join(report)))

    def test_each_point_shapes_the_segment_after_it(self):
        points = [(0.0, 0.0), (0.3, 0.5), (0.6, 0.2), (1.0, 1.0)]
        self.assertLess(self.deviation(points, [LINEAR, SMOOTH, SPLINE, STEP]), self.TOLERANCE)
        self.assertLess(self.deviation(points, [STEP, SPLINE, LINEAR, SMOOTH]), self.TOLERANCE)
