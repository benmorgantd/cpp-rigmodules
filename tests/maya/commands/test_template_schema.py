"""getRigTemplateSchema and validateRigTemplate: the module table, the shared lists and a template's scene-free checks, served as JSON
to the template editor. They read no scene, so no rig is built."""
import glob
import json
import os

from maya import cmds

from rigtest import config
from rigtest.case import RigTestCase

MODULE_TYPES = {"FkChain", "FkHierarchy", "SingleJoint", "Aim", "TwoBoneIk", "Ribbon", "ReverseFoot"}


def joint(usage, side="Center"):
    return [side, usage]


def template(modules):
    return json.dumps({"rigTemplateName": "Schema", "rigVersion": 1, "rigAuthor": "test", "rigModules": modules})


def module(name, module_type, args, parent_structure=None, side="Center"):
    entry = {"moduleType": module_type, "name": name, "side": side, "moduleArgs": args}
    if parent_structure is not None:
        entry["parentStructure"] = parent_structure
    return entry


class GetRigTemplateSchema(RigTestCase):

    def schema(self):
        return json.loads(cmds.getRigTemplateSchema())

    def ports(self, module_type, args=None):
        kwargs = {"moduleType": module_type}
        if args is not None:
            kwargs["moduleArgs"] = json.dumps(args)
        return json.loads(cmds.getRigTemplateSchema(**kwargs))["ports"]

    def names(self, module_type, args, side):
        return [port["name"] for port in self.ports(module_type, args) if port["side"] == side]

    def test_schema_names_every_module_type_with_its_version_and_args(self):
        schema = self.schema()
        self.assertEqual(schema["schemaVersion"], 1)
        self.assertEqual(set(schema["modules"]), MODULE_TYPES)
        for module_type, entry in schema["modules"].items():
            self.assertIsInstance(entry["moduleVersion"], int, module_type)
            self.assertTrue(entry["args"], module_type)
            for arg in entry["args"]:
                self.assertTrue({"key", "kind", "required"} <= set(arg), (module_type, arg))

    def test_schema_serves_the_shared_lists(self):
        schema = self.schema()
        self.assertIn("Box", schema["controlShapes"])
        self.assertEqual(schema["constraintTypes"][0], "Parent")
        self.assertEqual(schema["poseSolver"]["modes"], ["matrix", "float"])
        self.assertIn("gaussian", schema["poseSolver"]["kernels"])
        self.assertIn("rotation", schema["poseSolver"]["metrics"])
        self.assertEqual(schema["remapInterps"], ["linear", "step", "smooth", "spline"])
        self.assertEqual(schema["sides"], ["Center", "Left", "Right"])
        self.assertEqual(schema["layoutModule"], "layout_00_M_MOD")
        self.assertEqual(schema["parentPrefix"], "parent:")
        self.assertRegex("arm_00_L_MOD", schema["naming"]["pattern"])
        self.assertNotRegex("arm_0_L_MOD", schema["naming"]["pattern"])
        channel = schema["naming"]["remapChannelPattern"]
        self.assertRegex("blink_2", channel)
        self.assertNotRegex("1abc", channel)
        self.assertNotRegex("", channel)

    def test_key_sets_list_every_section(self):
        key_sets = self.schema()["keySets"]
        self.assertEqual(set(key_sets), {"template", "module", "constraint", "constraintDriver",
                                         "poseSolver", "poseSolverDriver", "remap", "remapChannel"})
        self.assertIn("rigModules", key_sets["template"]["required"])
        self.assertIn("matrixParentStructure", key_sets["module"]["optional"])

    def test_ports_follow_the_args(self):
        chain = [joint("a"), joint("b"), joint("c")]
        self.assertEqual(self.names("FkChain", {"joints": chain}, "socket"), ["start", "end", "index_0", "index_1", "index_2"])
        self.assertEqual(self.names("FkChain", {"joints": chain}, "plug"), ["start"])
        self.assertEqual(self.names("TwoBoneIk", {}, "socket")[-3:], ["index_0", "index_1", "index_2"])

    def test_ribbon_ports_change_with_its_form(self):
        free = self.names("Ribbon", {"joints": [joint("a"), joint("b")], "controlCount": 4}, "plug")
        self.assertEqual(free, ["start", "end"])
        fk = self.names("Ribbon", {"joints": [joint("a"), joint("b")], "fkStyle": True}, "plug")
        self.assertEqual(fk, ["start", "endFollow", "ikStart"])
        anchored = self.names("Ribbon", {"joints": [joint("a")] * 6, "anchorJoints": [joint("a"), joint("b"), joint("c")]}, "plug")
        self.assertEqual(sorted(anchored), ["end", "mid", "settings", "start"])

    def test_a_port_carries_its_role_tag_and_matrix_only_flag(self):
        ports = {port["name"]: port for port in self.ports("TwoBoneIk", {}) if port["side"] == "plug"}
        self.assertEqual(ports["ikTarget"]["matrixOnly"], True)
        self.assertEqual(ports["ik"]["role"], "ik")
        self.assertTrue(ports["ik"]["tag"])

    def test_a_plug_whose_control_takes_slot_drivers_only_is_marked_slot_only(self):
        ports = {port["name"]: port for port in self.ports("TwoBoneIk", {}) if port["side"] == "plug"}
        self.assertIs(ports["pole"]["slotOnly"], True)
        self.assertIs(ports["settings"]["slotOnly"], True)
        self.assertNotIn("slotOnly", ports["ik"])
        self.assertTrue(all("slotOnly" not in port and "owned" not in port for port in self.ports("FkChain", {})))
        self.assertTrue(all("owned" not in port for port in ports.values()))

    def module_result(self, module_type, args):
        return json.loads(cmds.getRigTemplateSchema(moduleType=module_type, moduleArgs=json.dumps(args)))

    def test_controls_and_drivers_follow_the_args(self):
        arm = {"joints": [joint("upperArm"), joint("lowerArm"), joint("hand")], "controlName": "arm"}
        result = self.module_result("TwoBoneIk", arm)
        self.assertTrue(result["controlsComplete"])
        by_usage = {control["usage"]: control for control in result["controls"]}
        self.assertEqual(by_usage["armPole"]["kind"], "slot")
        self.assertEqual(by_usage["armPole"]["plug"], "pole")
        self.assertEqual(by_usage["armIK"]["kind"], "plug")
        self.assertEqual(by_usage["lowerArm"]["kind"], "slot")
        self.assertIn("armPole_00_M", result["drivers"])
        self.assertIn("index_0", result["drivers"])

    def test_an_fk_hierarchy_says_its_controls_are_not_complete(self):
        result = self.module_result("FkHierarchy", {"root": joint("spine")})
        self.assertFalse(result["controlsComplete"])
        self.assertEqual([control["usage"] for control in result["controls"]], ["spine"])

    def test_unknown_module_type(self):
        self.assertMayaError(lambda: cmds.getRigTemplateSchema(moduleType="Limb"), "not a module type templates can build")

    def test_module_args_must_be_a_json_object(self):
        self.assertMayaError(lambda: cmds.getRigTemplateSchema(moduleType="Aim", moduleArgs="[1]"), "JSON object")
        self.assertMayaError(lambda: cmds.getRigTemplateSchema(moduleArgs="{}"), "needs -moduleType")


class ValidateRigTemplate(RigTestCase):

    def check(self, text):
        return json.loads(cmds.validateRigTemplate(template=text))

    def errors(self, modules):
        return self.check(template(modules))["errors"]

    def test_every_template_fixture_passes(self):
        paths = glob.glob(os.path.join(config.FIXTURES_DIR, "templates", "*.json"))
        self.assertGreater(len(paths), 40)
        for path in paths:
            with open(path, encoding="utf-8") as handle:
                report = self.check(handle.read())
            self.assertEqual(report["errors"], [], os.path.basename(path))

    def test_a_valid_module_has_no_errors(self):
        chain = module("spine_00_M_MOD", "FkChain", {"joints": [joint("spine_00"), joint("spine_01")]})
        self.assertEqual(self.errors([chain]), [])

    def test_text_that_is_not_json_is_one_error_not_a_failure(self):
        report = self.check("{not json")
        self.assertEqual(len(report["errors"]), 1)
        self.assertIn("invalid JSON", report["errors"][0]["message"])

    def test_an_error_names_its_path_and_message(self):
        chain = module("spine_00_M_MOD", "FkChain", {"joints": []})
        error = self.errors([chain])[0]
        self.assertIn("rigModules[0] 'spine_00_M_MOD'.moduleArgs.joints", error["where"])
        self.assertIn("between 1 and", error["message"])

    def test_an_unknown_arg_is_reported(self):
        chain = module("spine_00_M_MOD", "FkChain", {"joints": [joint("spine_00")], "jonits": []})
        errors = self.errors([chain])
        self.assertEqual(len(errors), 1)
        self.assertIn("unknown key 'jonits'", errors[0]["message"])

    def test_a_removed_or_unknown_module_type(self):
        errors = self.errors([module("arm_00_L_MOD", "Limb", {}, side="Left")])
        self.assertIn("removed", errors[0]["message"])
        errors = self.errors([module("arm_00_L_MOD", "Wobble", {}, side="Left")])
        self.assertIn("not a module type templates can build", errors[0]["message"])

    def test_parent_structure_names_a_real_plug_and_socket(self):
        chain = module("spine_00_M_MOD", "FkChain", {"joints": [joint("spine_00")]})
        arm = module("arm_00_L_MOD", "FkChain", {"joints": [joint("arm_00", "Left")]},
                     {"start": "spine_00_M_MOD.end", "wrong": "spine_00_M_MOD.end"}, side="Left")
        errors = self.errors([chain, arm])
        self.assertEqual(len(errors), 1)
        self.assertIn("parentStructure.wrong", errors[0]["where"])
        self.assertIn("no child plug 'wrong'", errors[0]["message"])

        arm = module("arm_00_L_MOD", "FkChain", {"joints": [joint("arm_00", "Left")]},
                     {"start": "spine_00_M_MOD.nope"}, side="Left")
        self.assertIn("no socket 'nope' on 'spine_00_M_MOD'", self.errors([chain, arm])[0]["message"])

        arm = module("arm_00_L_MOD", "FkChain", {"joints": [joint("arm_00", "Left")]},
                     {"start": "ghost_00_M_MOD.end"}, side="Left")
        self.assertIn("no module 'ghost_00_M_MOD'", self.errors([chain, arm])[0]["message"])

    def test_the_layout_module_and_a_parent_rig_socket_are_accepted(self):
        arm = module("arm_00_L_MOD", "FkChain", {"joints": [joint("arm_00", "Left")]},
                     {"start": "layout_00_M_MOD.end"}, side="Left")
        self.assertEqual(self.errors([arm]), [])
        arm["parentStructure"] = {"start": "parent:head_00_M_MOD.end"}
        self.assertEqual(self.errors([arm]), [])

    def test_the_flag_is_required(self):
        self.assertMayaError(lambda: cmds.validateRigTemplate(), "needs -template")
