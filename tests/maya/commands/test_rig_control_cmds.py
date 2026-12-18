"""getRigControls, getRigControlInfo, saveRigControlShapes and loadRigControlShapes, plus the control markup the build writes.

Every test builds fkchain_two_chains: fkchain_1 (Center a, b), fkchain_2 (Left c) and the layout (Center layout_0..2).
"""
import json
import os

from maya import cmds

import rigmodules.query
from rigtest import config
from rigtest.case import RigTestCase, rig_name

ALL_CONTROLS = ["a_00_M_CTRL", "b_00_M_CTRL", "c_00_L_CTRL", "layout_00_M_CTRL", "layout_01_M_CTRL", "layout_02_M_CTRL"]
SCALE_TWO = [2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1]
IDENTITY = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]


def short(names):
    return [n.split(":")[-1] for n in names]


def markup(control):
    return json.loads(cmds.getAttr(rig_name(control) + ".controlMarkup"))


def curve_shapes(control):
    """The control's nurbsCurve shapes, by full path."""
    return cmds.listRelatives(control, shapes=True, fullPath=True, type="nurbsCurve") or []


def cvs(control):
    """Every CV of every curve of the control, in the control's space, rounded."""
    points = []
    for shape in curve_shapes(control):
        flat = cmds.xform(shape + ".cv[*]", query=True, objectSpace=True, translation=True)
        points += [[round(v, 4) for v in flat[i:i + 3]] for i in range(0, len(flat), 3)]
    return points


class RigControlTestCase(RigTestCase):

    def assertCvsEqual(self, actual, expected, msg=None):
        self.assertEqual(len(actual), len(expected), msg)
        for a, e in zip(actual, expected):
            self.assertEqual(len(a), 3, msg)
            for av, ev in zip(a, e):
                self.assertAlmostEqual(av, ev, places=3, msg=msg)

    def setUp(self):
        super().setUp()
        self.build_standard("fkchain_two_chains", "fk_two_chains")
        self.root = cmds.ls(rig_name("*"), type="rigRootModule")[0]
        self.path = os.path.join(config.WORK_DIR, "shapes.json").replace("\\", "/")

    def write_file(self, data):
        with open(self.path, "w", encoding="utf-8") as handle:
            json.dump(data, handle)

    def read_file(self):
        with open(self.path, encoding="utf-8") as handle:
            return json.load(handle)


class ControlMarkup(RigControlTestCase):

    def test_fk_control_takes_its_joint_markup(self):
        self.assertEqual(markup("a_00_M_CTRL"), {"markupVersion": 1, "side": "Center", "usage": "a"})
        self.assertEqual(markup("c_00_L_CTRL"), {"markupVersion": 1, "side": "Left", "usage": "c"})

    def test_layout_controls_are_center_layout_n(self):
        for i in range(3):
            self.assertEqual(markup("layout_%02d_M_CTRL" % i), {"markupVersion": 1, "side": "Center", "usage": "layout_%d" % i})


class ControlDisplayDefaults(RigControlTestCase):

    def test_a_control_is_a_transform_with_curves_drawn_on_top_in_its_side_color(self):
        for control in ("a_00_M_CTRL", "c_00_L_CTRL"):
            name = rig_name(control)
            self.assertEqual(cmds.nodeType(name), "transform")
            shapes = curve_shapes(name)
            self.assertEqual(len(shapes), 1)
            self.assertEqual(cmds.nodeType(shapes[0]), "nurbsCurve")
            self.assertTrue(cmds.getAttr(shapes[0] + ".alwaysDrawOnTop"))
            self.assertTrue(cmds.getAttr(shapes[0] + ".overrideEnabled"))
            self.assertEqual(cmds.getAttr(shapes[0] + ".overrideRGBColors"), 1)
            self.assertAlmostEqual(cmds.getAttr(shapes[0] + ".overrideColorA"), 1.0)
            self.assertEqual(cmds.getAttr(name + ".shapeType"), "Box")


class AimControlMarkup(RigTestCase):

    def test_aim_controls_take_target_and_up_markup(self):
        self.build_standard("aim_basic", "aim_basic")
        root = cmds.ls(rig_name("*"), type="rigRootModule")[0]
        self.assertEqual(short(cmds.getRigControls(root, moduleType="Aim")), ["eyeTarget_00_R_CTRL", "eyeUp_00_R_CTRL"])
        self.assertEqual(markup("eyeUp_00_R_CTRL"), {"markupVersion": 1, "side": "Right", "usage": "eyeUp"})


class GetRigControls(RigControlTestCase):

    def test_no_filter_returns_every_control_by_module_name(self):
        self.assertEqual(short(cmds.getRigControls(self.root)), ALL_CONTROLS)

    def test_filter_by_module_type(self):
        self.assertEqual(short(cmds.getRigControls(self.root, moduleType="FkChain")), ["a_00_M_CTRL", "b_00_M_CTRL", "c_00_L_CTRL"])
        self.assertEqual(short(cmds.getRigControls(self.root, moduleType="Layout")), ALL_CONTROLS[3:])

    def test_filter_by_side(self):
        self.assertEqual(short(cmds.getRigControls(self.root, side="Left")), ["c_00_L_CTRL"])

    def test_values_of_one_flag_are_alternatives(self):
        self.assertEqual(short(cmds.getRigControls(self.root, usage=["a", "c"])), ["a_00_M_CTRL", "c_00_L_CTRL"])

    def test_flags_must_all_match(self):
        self.assertEqual(short(cmds.getRigControls(self.root, side="Center", usage=["a", "c"])), ["a_00_M_CTRL"])
        self.assertEqual(short(cmds.getRigControls(self.root, moduleType="Layout", usage="a")), [])

    def test_no_match_returns_empty(self):
        self.assertEqual(cmds.getRigControls(self.root, usage="nothing") or [], [])

    def test_bad_side_is_an_error(self):
        self.assertMayaError(lambda: cmds.getRigControls(self.root, side="Middle"), "Middle", "Center, Left, Right")

    def test_bad_module_type_is_an_error(self):
        self.assertMayaError(lambda: cmds.getRigControls(self.root, moduleType="RigRoot"), "RigRoot", "Layout, FkChain, FkHierarchy, SingleJoint, Aim")

    def test_object_must_be_a_rig_root(self):
        self.assertMayaError(lambda: cmds.getRigControls(rig_name("fkchain_01_M_MOD")), "Not a rig root")
        self.assertMayaError(lambda: cmds.getRigControls("missing"), "Rig root not found")

    def test_control_without_markup_is_an_error(self):
        cmds.setAttr(rig_name("b_00_M_CTRL") + ".controlMarkup", "", type="string")
        self.assertMayaError(lambda: cmds.getRigControls(self.root), "b_00_M_CTRL", "no control markup")

    def test_selection_is_not_used(self):
        cmds.select(self.root)
        self.assertMayaError(lambda: cmds.getRigControls())


def info(*controls):
    return json.loads(cmds.getRigControlInfo(*controls))


class GetRigControlInfo(RigControlTestCase):

    def test_reports_module_markup_and_mirror(self):
        found = info(rig_name("c_00_L_CTRL"), rig_name("a_00_M_CTRL"))
        self.assertEqual(sorted(found), ["rig:a_00_M_CTRL", "rig:c_00_L_CTRL"])
        self.assertEqual(found["rig:a_00_M_CTRL"]["moduleType"], "FkChain")
        self.assertEqual(found["rig:a_00_M_CTRL"]["side"], "Center")
        self.assertEqual(found["rig:a_00_M_CTRL"]["usage"], "a")
        self.assertEqual(found["rig:a_00_M_CTRL"]["mirror"], "rig:a_00_M_CTRL")   # a Center control is its own mirror
        self.assertEqual(cmds.nodeType(found["rig:a_00_M_CTRL"]["module"]), "fkChainModule")

    def test_a_side_control_with_no_mirror_reports_null(self):
        self.assertIsNone(info(rig_name("c_00_L_CTRL"))["rig:c_00_L_CTRL"]["mirror"])

    def test_layout_controls_report_the_layout_module(self):
        found = info(rig_name("layout_01_M_CTRL"))["rig:layout_01_M_CTRL"]
        self.assertEqual((found["moduleType"], found["side"], found["usage"]), ("Layout", "Center", "layout_1"))

    def test_object_must_be_a_rig_control(self):
        self.assertMayaError(lambda: cmds.getRigControlInfo(rig_name("fkchain_01_M_MOD")), "Not a rig control")
        self.assertMayaError(lambda: cmds.getRigControlInfo("missing"), "Not a rig control")

    def test_control_without_markup_is_an_error(self):
        cmds.setAttr(rig_name("b_00_M_CTRL") + ".controlMarkup", "", type="string")
        self.assertMayaError(lambda: cmds.getRigControlInfo(rig_name("b_00_M_CTRL")), "b_00_M_CTRL", "no control markup")

    def test_selection_is_not_used(self):
        cmds.select(rig_name("a_00_M_CTRL"))
        self.assertMayaError(lambda: cmds.getRigControlInfo())


class MirrorControlInfo(RigTestCase):

    def test_a_pair_reports_each_other_as_mirror(self):
        self.build_standard("mirror_arms", "mirror_arms")
        left, right = rig_name("upperArm_00_L_CTRL"), rig_name("upperArm_00_R_CTRL")
        found = info(left, right)
        self.assertEqual(found["rig:upperArm_00_L_CTRL"]["mirror"], "rig:upperArm_00_R_CTRL")
        self.assertEqual(found["rig:upperArm_00_R_CTRL"]["mirror"], "rig:upperArm_00_L_CTRL")
        self.assertEqual(cmds.getRigMirrorControl(left), found["rig:upperArm_00_L_CTRL"]["mirror"])


class PythonControlQuery(RigControlTestCase):

    def test_get_rig_controls_returns_every_control_in_module_order(self):
        controls = rigmodules.query.get_rig_controls(self.root)
        self.assertEqual(short(c.node for c in controls), ALL_CONTROLS)
        self.assertEqual(controls[2], rigmodules.query.RigControl(
            node="rig:c_00_L_CTRL", module=controls[2].module, module_type="FkChain", side="Left", usage="c", mirror=None))

    def test_get_rig_controls_filters_like_the_command(self):
        self.assertEqual(short(c.node for c in rigmodules.query.get_rig_controls(self.root, module_type="Layout")), ALL_CONTROLS[3:])
        self.assertEqual(short(c.node for c in rigmodules.query.get_rig_controls(self.root, side="Center", usage=["a", "c"])), ["a_00_M_CTRL"])
        self.assertEqual(rigmodules.query.get_rig_controls(self.root, usage="nothing"), [])

    def test_get_control_and_find_control(self):
        control = rigmodules.query.get_control(rig_name("b_00_M_CTRL"))
        self.assertEqual((control.module_type, control.side, control.usage, control.mirror), ("FkChain", "Center", "b", "rig:b_00_M_CTRL"))
        self.assertEqual(rigmodules.query.find_control(rig_name("b_00_M_CTRL")), control)
        self.assertIsNone(rigmodules.query.find_control(rig_name("fkchain_01_M_MOD")))
        self.assertIsNone(rigmodules.query.find_control(self.root))

    def test_get_control_raises_for_another_node(self):
        with self.assertRaises(RuntimeError):
            rigmodules.query.get_control(self.root)

    def test_get_channels_is_one_call_for_many_controls(self):
        channels = rigmodules.query.get_channels([rig_name("a_00_M_CTRL"), rig_name("c_00_L_CTRL")])
        self.assertEqual(sorted(channels), ["rig:a_00_M_CTRL", "rig:c_00_L_CTRL"])
        self.assertEqual(channels["rig:a_00_M_CTRL"], rigmodules.query.get_control_channels(rig_name("a_00_M_CTRL")))
        self.assertEqual(rigmodules.query.get_channels([]), {})


class SaveShapes(RigControlTestCase):

    def test_returns_saved_controls(self):
        self.assertEqual(short(cmds.saveRigControlShapes(self.root, file=self.path)), ALL_CONTROLS)

    def test_file_is_keyed_by_side_and_usage_and_holds_the_type_and_transform_not_the_points(self):
        control = rig_name("c_00_L_CTRL")
        cmds.setAttr(curve_shapes(control)[0] + ".overrideColorA", 0.8)
        cmds.saveRigControlShapes(self.root, file=self.path)

        data = self.read_file()
        self.assertEqual(sorted(data), ["controls", "formatVersion"])
        self.assertEqual(data["formatVersion"], 4)
        self.assertEqual(sorted(data["controls"]), ["Center", "Left"])
        self.assertEqual(sorted(data["controls"]["Center"]), ["a", "b", "layout_0", "layout_1", "layout_2"])
        self.assertEqual(data["controls"]["Center"]["a"]["wireframeAlpha"], 1.0)
        entry = data["controls"]["Left"]["c"]
        self.assertEqual(sorted(entry), ["shapeTransform", "shapeType", "wireframeAlpha", "xray"])
        self.assertEqual(entry["shapeTransform"], IDENTITY)
        self.assertTrue(entry["xray"])
        self.assertEqual(entry["shapeType"], "Box")
        self.assertAlmostEqual(entry["wireframeAlpha"], 0.8, places=3)

    def test_the_matrix_is_one_line(self):
        cmds.saveRigControlShapes(self.root, file=self.path)
        with open(self.path, encoding="utf-8") as handle:
            lines = [line.strip() for line in handle if line.strip().startswith('"shapeTransform"')]
        self.assertEqual(len(lines), len(ALL_CONTROLS))

    def test_needs_file(self):
        self.assertMayaError(lambda: cmds.saveRigControlShapes(self.root), "needs -file")


class LoadShapes(RigControlTestCase):

    def save_edited(self):
        """Saves with c_00_L_CTRL scaled by two, then puts it back to its built shape."""
        control = rig_name("c_00_L_CTRL")
        self.built = cvs(control)
        cmds.setRigControlShape(control, shapeTransform=SCALE_TWO)
        self.scaled = cvs(control)
        cmds.saveRigControlShapes(self.root, file=self.path)
        cmds.setRigControlShape(control, shapeTransform=IDENTITY)
        # Read the curve so it evaluates. Without a read between two writes of the curve's create input, the undo of the
        # second restores the value from before the first (found by probe 2026-12-18, only when nothing reads in between).
        self.assertCvsEqual(cvs(control), self.built)

    def test_round_trip_restores_shapes(self):
        self.save_edited()
        self.assertEqual(short(cmds.loadRigControlShapes(self.root, file=self.path)), ALL_CONTROLS)
        self.assertCvsEqual(cvs(rig_name("c_00_L_CTRL")), self.scaled)

    def test_round_trip_restores_alpha(self):
        control = rig_name("c_00_L_CTRL")
        cmds.setAttr(curve_shapes(control)[0] + ".overrideColorA", 0.4)
        cmds.saveRigControlShapes(self.root, file=self.path)
        cmds.setAttr(curve_shapes(control)[0] + ".overrideColorA", 1.0)
        cmds.loadRigControlShapes(self.root, file=self.path)
        self.assertAlmostEqual(cmds.getAttr(curve_shapes(control)[0] + ".overrideColorA"), 0.4, places=5)
        cmds.undo()
        self.assertAlmostEqual(cmds.getAttr(curve_shapes(control)[0] + ".overrideColorA"), 1.0, places=5)

    def test_round_trip_restores_xray_and_the_shape_placement(self):
        control = rig_name("c_00_L_CTRL")
        cmds.setRigControlShape(control, shapeTransform=SCALE_TWO)
        cmds.setAttr(curve_shapes(control)[0] + ".alwaysDrawOnTop", False)
        cmds.saveRigControlShapes(self.root, file=self.path)
        cmds.setRigControlShape(control, shapeTransform=IDENTITY)
        cmds.setAttr(curve_shapes(control)[0] + ".alwaysDrawOnTop", True)
        cmds.loadRigControlShapes(self.root, file=self.path)
        self.assertFalse(cmds.getAttr(curve_shapes(control)[0] + ".alwaysDrawOnTop"))
        self.assertEqual(json.loads(cmds.getAttr(control + ".shapeState"))["transform"], SCALE_TWO)

    def test_version_3_file_loads_and_its_xray_and_matrix_are_kept(self):
        # A version 3 file has the same keys plus filled, which version 4 drops.
        control = rig_name("c_00_L_CTRL")
        built = cvs(control)
        cmds.saveRigControlShapes(self.root, file=self.path)
        data = self.read_file()
        data["formatVersion"] = 3
        for usages in data["controls"].values():
            for entry in usages.values():
                entry.update({"shapeType": "Box", "shapeTransform": SCALE_TWO, "filled": False, "xray": False})
        self.write_file(data)
        cmds.loadRigControlShapes(self.root, file=self.path)
        self.assertCvsEqual(cvs(control), [[2 * v for v in point] for point in built])
        self.assertFalse(cmds.getAttr(curve_shapes(control)[0] + ".alwaysDrawOnTop"))
        self.assertEqual(json.loads(cmds.getAttr(control + ".shapeState"))["transform"], SCALE_TWO)

    def test_version_1_file_loads_with_alpha_1_and_xray_on(self):
        # A version 1 file has no wireframeAlpha or xray. The update steps give the defaults.
        control = rig_name("c_00_L_CTRL")
        cmds.saveRigControlShapes(self.root, file=self.path)
        data = self.read_file()
        data["formatVersion"] = 1
        for usages in data["controls"].values():
            for entry in usages.values():
                del entry["wireframeAlpha"]
                del entry["xray"]
                entry.update({"shapeType": "Box", "shapeTransform": IDENTITY, "filled": False})
        self.write_file(data)
        cmds.setAttr(curve_shapes(control)[0] + ".overrideColorA", 0.3)
        cmds.setAttr(curve_shapes(control)[0] + ".alwaysDrawOnTop", False)
        cmds.loadRigControlShapes(self.root, file=self.path)
        self.assertAlmostEqual(cmds.getAttr(curve_shapes(control)[0] + ".overrideColorA"), 1.0, places=5)
        self.assertTrue(cmds.getAttr(curve_shapes(control)[0] + ".alwaysDrawOnTop"))

    def test_load_does_not_change_color(self):
        # Color follows the module's side, so the file neither stores nor restores it.
        self.save_edited()
        shape = curve_shapes(rig_name("c_00_L_CTRL"))[0]
        cmds.setAttr(shape + ".overrideColorRGB", 0, 1, 0, type="double3")
        cmds.loadRigControlShapes(self.root, file=self.path)
        self.assertEqual([round(v, 5) for v in cmds.getAttr(curve_shapes(rig_name("c_00_L_CTRL"))[0] + ".overrideColorRGB")[0]], [0, 1, 0])

    def test_undo_and_redo(self):
        self.save_edited()
        cmds.loadRigControlShapes(self.root, file=self.path)
        self.assertCvsEqual(cvs(rig_name("c_00_L_CTRL")), self.scaled)
        cmds.undo()
        self.assertCvsEqual(cvs(rig_name("c_00_L_CTRL")), self.built, "after undo")
        cmds.redo()
        self.assertCvsEqual(cvs(rig_name("c_00_L_CTRL")), self.scaled, "after redo")

    def test_a_loaded_shape_may_have_other_curves(self):
        # The curves are replaced, so a file may hold a shape of another number of curves: an Axis has six.
        control = rig_name("c_00_L_CTRL")
        self.assertEqual(len(curve_shapes(control)), 1)
        cmds.saveRigControlShapes(self.root, file=self.path)
        data = self.read_file()
        data["controls"]["Left"]["c"]["shapeType"] = "Axis"
        self.write_file(data)
        cmds.loadRigControlShapes(self.root, file=self.path)
        self.assertTrue(cmds.objExists(control))
        self.assertEqual(len(curve_shapes(control)), 6)
        self.assertEqual(cmds.getAttr(control + ".shapeType"), "Axis")
        cmds.undo()
        self.assertEqual(len(curve_shapes(control)), 1)

    def test_a_shape_type_change_recolors_every_curve(self):
        # Axis draws its parts in their own colors. Changing to Circle must give the curve back the side color, and
        # changing back to Axis must give the parts their colors again.
        control = rig_name("c_00_L_CTRL")

        def colors():
            return [tuple(round(v, 3) for v in cmds.getAttr(shape + ".overrideColorRGB")[0]) for shape in curve_shapes(control)]

        side_color = colors()[0]
        cmds.setRigControlShape(control, shapeType="Axis")
        axis_colors = colors()
        self.assertEqual(len(set(axis_colors)), 3)
        cmds.setRigControlShape(control, shapeType="Circle")
        self.assertEqual(colors(), [side_color])
        cmds.setRigControlShape(control, shapeType="Axis")
        self.assertEqual(colors(), axis_colors)

    def test_missing_entries_are_skipped_and_extra_entries_ignored(self):
        self.save_edited()
        data = self.read_file()
        del data["controls"]["Center"]["a"]
        data["controls"]["Right"] = {"ghost": data["controls"]["Left"]["c"]}
        self.write_file(data)
        applied = short(cmds.loadRigControlShapes(self.root, file=self.path))
        self.assertNotIn("a_00_M_CTRL", applied)
        self.assertIn("c_00_L_CTRL", applied)
        self.assertCvsEqual(cvs(rig_name("c_00_L_CTRL")), self.scaled)

    def test_invalid_file_changes_nothing(self):
        self.save_edited()
        data = self.read_file()
        data["controls"]["Center"]["a"]["shapeType"] = "Blob"
        self.write_file(data)
        self.assertMayaError(lambda: cmds.loadRigControlShapes(self.root, file=self.path),
                             "controls.Center.a.shapeType", "Blob", "nothing was loaded")
        self.assertCvsEqual(cvs(rig_name("c_00_L_CTRL")), self.built)

    def test_validation_errors(self):
        def entry(**changes):
            fields = {"shapeType": "Box", "shapeTransform": IDENTITY, "xray": True, "wireframeAlpha": 1.0}
            fields.update(changes)
            return {"formatVersion": 4, "controls": {"Left": {"c": fields}}}

        def without(key):
            data = entry()
            del data["controls"]["Left"]["c"][key]
            return data

        cases = [
            ({"formatVersion": 5, "controls": {}}, "formatVersion"),
            ({"formatVersion": 0, "controls": {}}, "formatVersion"),
            ({"formatVersion": "4", "controls": {}}, "must be an integer"),
            ({"controls": {}}, "missing required key 'formatVersion'"),
            ({"formatVersion": 4, "controls": {}, "colors": {}}, "unknown key 'colors'"),
            ({"formatVersion": 4, "controls": {"Middle": {}}}, "Middle"),
            (without("shapeTransform"), "missing required key 'shapeTransform'"),
            (without("xray"), "missing required key 'xray'"),
            (without("wireframeAlpha"), "missing required key 'wireframeAlpha'"),
            (entry(curves=[]), "unknown key 'curves'"),
            (entry(shapeTransform=[1, 2, 3]), "shapeTransform", "16 numbers"),
            (entry(shapeTransform="identity"), "shapeTransform", "16 numbers"),
            (entry(xray="yes"), "xray", "true or false"),
            (entry(wireframeAlpha=1.5), "wireframeAlpha", "0 to 1"),
            (entry(wireframeAlpha=-0.1), "wireframeAlpha", "0 to 1"),
            (entry(wireframeAlpha="1"), "wireframeAlpha", "0 to 1"),
        ]
        for data, *expected in cases:
            with self.subTest(expected=expected):
                self.write_file(data)
                self.assertMayaError(lambda: cmds.loadRigControlShapes(self.root, file=self.path), *expected)

    def test_bad_json(self):
        with open(self.path, "w", encoding="utf-8") as handle:
            handle.write("{ not json")
        self.assertMayaError(lambda: cmds.loadRigControlShapes(self.root, file=self.path), "shape file")

    def test_missing_file(self):
        self.assertMayaError(lambda: cmds.loadRigControlShapes(self.root, file=self.path + ".missing"), "Could not read")


class SetRigControlShape(RigControlTestCase):

    def test_the_shape_types_are_the_librarys_in_order(self):
        names = cmds.getRigControlShapeTypes()
        self.assertEqual((len(names), names[0], names[1], names[-1]), (18, "Box", "Sphere", "Axis"))

    def test_a_control_takes_the_library_shape_and_keeps_its_alpha_and_color(self):
        control = rig_name("a_00_M_CTRL")
        shape = curve_shapes(control)[0]
        cmds.setAttr(shape + ".overrideColorA", 0.5)
        color = cmds.getAttr(shape + ".overrideColorRGB")
        self.assertEqual(cmds.setRigControlShape(control, shapeType="Sphere"), [control.lstrip(":")])
        self.assertEqual(cmds.getAttr(control + ".shapeType"), "Sphere")
        self.assertEqual(len(cvs(control)), 190)
        shape = curve_shapes(control)[0]
        self.assertAlmostEqual(cmds.getAttr(shape + ".overrideColorA"), 0.5)
        self.assertEqual(cmds.getAttr(shape + ".overrideColorRGB"), color)

    def test_a_new_matrix_places_the_current_shape_and_the_curves_are_locked_against_hand_edits(self):
        control = rig_name("a_00_M_CTRL")
        shape = curve_shapes(control)[0]
        built = cvs(control)
        self.assertTrue(cmds.getAttr(shape + ".controlPoints", lock=True))
        self.assertMayaError(lambda: cmds.setAttr(shape + ".cv[0]", 9, 9, 9), "locked")
        cmds.setRigControlShape(control, shapeTransform=SCALE_TWO)
        self.assertCvsEqual(cvs(control), [[2 * v for v in point] for point in built])
        self.assertEqual(cmds.getAttr(control + ".shapeType"), "Box")
        self.assertEqual(json.loads(cmds.getAttr(control + ".shapeState"))["transform"], SCALE_TWO)
        self.assertTrue(cmds.getAttr(curve_shapes(control)[0] + ".controlPoints", lock=True))

    def test_a_shape_that_gains_curves_locks_them_too(self):
        cmds.undoInfo(state=True, infinity=True)
        control = rig_name("a_00_M_CTRL")
        cmds.setRigControlShape(control, shapeType="Axis")
        self.assertEqual({cmds.getAttr(s + ".controlPoints", lock=True) for s in curve_shapes(control)}, {True})
        cmds.undo()
        cmds.redo()
        self.assertEqual({cmds.getAttr(s + ".controlPoints", lock=True) for s in curve_shapes(control)}, {True})

    def test_a_bad_matrix_changes_nothing(self):
        control = rig_name("a_00_M_CTRL")
        before = cvs(control)
        self.assertMayaError(lambda: cmds.setRigControlShape(control, shapeTransform=[1, 2, 3]), "16 numbers")
        self.assertCvsEqual(cvs(control), before)

    def test_the_new_shape_keeps_the_placement_and_xray_of_the_old_one(self):
        control = rig_name("a_00_M_CTRL")
        cmds.setAttr(control + ".shapeState", json.dumps({"transform": SCALE_TWO}), type="string")
        cmds.setAttr(curve_shapes(control)[0] + ".alwaysDrawOnTop", False)
        cmds.setRigControlShape(control, shapeType="Circle")
        # A unit circle through a scale of two reaches a radius of two.
        self.assertAlmostEqual(max(abs(v) for point in cvs(control) for v in point), 2.0, places=3)
        self.assertEqual(json.loads(cmds.getAttr(control + ".shapeState"))["transform"], SCALE_TWO)
        self.assertFalse(cmds.getAttr(curve_shapes(control)[0] + ".alwaysDrawOnTop"))

    def test_a_shape_of_several_curves_and_back_to_one(self):
        control = rig_name("a_00_M_CTRL")
        cmds.setRigControlShape(control, shapeType="Axis")
        self.assertEqual(len(curve_shapes(control)), 6)
        cmds.setRigControlShape(control, shapeType="Circle")
        self.assertEqual((len(curve_shapes(control)), len(cvs(control))), (1, 25))
        self.assertTrue(cmds.objExists(control))

    def test_it_is_one_undo_step_over_every_control(self):
        cmds.undoInfo(state=True, infinity=True)
        controls = [rig_name("a_00_M_CTRL"), rig_name("c_00_L_CTRL")]
        before = [cvs(c) for c in controls]
        cmds.setRigControlShape(*controls, shapeType="Sphere")
        self.assertEqual([len(cvs(c)) for c in controls], [190, 190])
        cmds.undo()
        for control, expected in zip(controls, before):
            self.assertCvsEqual(cvs(control), expected)
            self.assertEqual(cmds.getAttr(control + ".shapeType"), "Box")

    def test_a_bad_shape_or_a_node_that_is_not_a_control_changes_nothing(self):
        control = rig_name("a_00_M_CTRL")
        before = cvs(control)
        self.assertMayaError(lambda: cmds.setRigControlShape(control, shapeType="Hexagon"), "Not a shape type")
        self.assertMayaError(lambda: cmds.setRigControlShape(control, rig_name("a_00_M_JNT"), shapeType="Sphere"))
        self.assertMayaError(lambda: cmds.setRigControlShape(control))
        self.assertCvsEqual(cvs(control), before)
        self.assertEqual(cmds.getAttr(control + ".shapeType"), "Box")


class ControlMarkupValidation(RigTestCase):

    def test_joint_usage_clashing_with_layout_control_fails(self):
        joints = self.make_skeleton("fk_three")
        cmds.rigJointMarkup(joints[1], edit=True, usage="layout_0")
        template = {
            "rigVersion": 1, "rigAuthor": "tests",
            "rigTemplateName": "Clash",
            "rigModules": [{"moduleType": "FkChain", "name": "fkchain_01_M_MOD", "shapeType": "Box", "side": "Center",
                            "moduleArgs": {"joints": [["Center", "a"], ["Center", "layout_0"]]}}],
        }
        self.assertMayaError(lambda: self.build(template, joints[:2]), "fkchain_01_M_MOD", "usage layout_0", "Nothing was built")
        self.assertNothingBuilt()
