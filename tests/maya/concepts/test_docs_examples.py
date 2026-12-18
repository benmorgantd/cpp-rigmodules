"""Examples in the user docs work as written.

The template is read from README.md itself, so editing the README example into something that no longer
builds fails here. The commands mirror the README's Python. The skeleton fixture matches the joints the
README describes.
"""
import copy
import json
import math
import os
import re

from maya import cmds

from rigtest import config, fixtures
from rigtest.case import rig_controls, rig_name, RigTestCase

README = os.path.join(config.REPO_DIR, "README.md")
TEMPLATES_DOC = os.path.join(config.REPO_DIR, "docs", "templates.md")

# The README builds with asset="shooter\\characters\\hero" and no namespace, so its rig "body" lands in the
# default namespace "{asset name}_{rigName}".
DOC_ASSET = "shooter\\characters\\hero"
DOC_NAMESPACE = "hero_body"

SPINE3_CTRL = rig_name("spine3_00_M_CTRL", DOC_NAMESPACE)
ARM_CTRL = rig_name("arm_00_L_CTRL", DOC_NAMESPACE)
ARM_JNT = rig_name("arm_00_L_JNT", DOC_NAMESPACE)

# arm_00_L_JNT rests at (2, 4, 0), 2 units along +X from spine3_00_M_JNT at (0, 4, 0).
ARM_REST = (2, 4, 0)
# Rotating spine3 90 degrees about Z turns that +X offset into +Y.
ARM_AFTER_SPINE3_ROTATE_Z_90 = (0, 6, 0)


def readme_quick_start_template():
    """The first ```json block under '## Quick start' in README.md."""
    with open(README, encoding="utf-8") as handle:
        text = handle.read()
    section = text.split("## Quick start", 1)[1]
    match = re.search(r"```json\s*\n(.*?)```", section, re.S)
    if not match:
        raise AssertionError("README.md '## Quick start' has no ```json block")
    return json.loads(match.group(1))


ATTACHMENTS_DOC = os.path.join(config.REPO_DIR, "docs", "attachments.md")


class AttachmentsDoc(RigTestCase):
    """The two template snippets in docs/attachments.md are the entries of the attach_face fixture, which
    commands/test_attachment.py builds and checks."""

    def doc_blocks(self):
        with open(ATTACHMENTS_DOC, encoding="utf-8") as handle:
            return [json.loads(block) for block in re.findall(r"```json\s*\n(.*?)```", handle.read(), re.S)]

    def test_snippets_match_the_tested_fixture(self):
        from rigtest import fixtures
        template = fixtures.read_json(fixtures.template_path("attach_face"))
        module, constraint = self.doc_blocks()
        self.assertEqual(module, template["rigModules"][0])
        self.assertEqual(constraint, template["constraints"][0])


class ReadmeQuickStart(RigTestCase):

    def setUp(self):
        super().setUp()
        self.build(readme_quick_start_template(), self.make_skeleton("readme_quick_start"), asset=DOC_ASSET, namespace=None)

    def rotate_spine3_z(self, degrees):
        cmds.setAttr(SPINE3_CTRL + ".rotateZ", degrees)

    def test_builds_the_names_the_readme_gives(self):
        for module in ("spine_00_M_MOD", "arm_00_L_MOD", "layout_00_M_MOD"):
            self.assertExists(rig_name(module, DOC_NAMESPACE))
        for control in ("spine1_00_M_CTRL", "spine2_00_M_CTRL", "spine3_00_M_CTRL", "arm_00_L_CTRL"):
            self.assertExists(rig_name(control, DOC_NAMESPACE))

    def test_arm_hangs_off_the_spine_end(self):
        self.rotate_spine3_z(90)
        self.assertWorldTranslation(ARM_JNT, ARM_AFTER_SPINE3_ROTATE_Z_90)

    def test_space_switch(self):
        con = cmds.createRigConstraint(ARM_CTRL, driver=["layout_00_M_MOD.end", "spine_00_M_MOD.end"], label=["World", "Chest"])
        self.assertEqual(con.lstrip(":"), "hero_body:arm_00_L_CON")
        self.assertEqual(cmds.getAttr(ARM_CTRL + ".space_World"), 1)
        self.assertEqual(cmds.getAttr(ARM_CTRL + ".space_Chest"), 0)

        # World is the first driver, so it starts at weight 1 and the spine no longer carries the arm.
        self.rotate_spine3_z(90)
        self.assertWorldTranslation(ARM_JNT, ARM_REST)
        self.rotate_spine3_z(0)

        cmds.setRigConstraintWeights(con, weight=[0.0, 1.0])
        self.assertEqual(cmds.getAttr(ARM_CTRL + ".space_Chest"), 1)
        self.assertWorldTranslation(ARM_JNT, ARM_REST)
        self.rotate_spine3_z(90)
        self.assertWorldTranslation(ARM_JNT, ARM_AFTER_SPINE3_ROTATE_Z_90)

    def test_get_rig_control_space_example(self):
        """The example under '## getRigControlSpace' in docs/commands.md."""
        cmds.createRigConstraint(ARM_CTRL, driver=["layout_00_M_MOD.end", "spine_00_M_MOD.end"], label=["World", "Chest"], weight=[0.0, 1.0])
        self.assertEqual(json.loads(cmds.getRigControlSpace(ARM_CTRL)),
                         {"constraint": "hero_body:arm_00_L_CON", "module": "", "labels": ["World", "Chest"],
                          "weights": [0.0, 1.0], "current": -1})
        self.assertEqual(cmds.getRigControlSpace(SPINE3_CTRL), "")


    def test_set_rig_control_space_example(self):
        """The first example under '## setRigControlSpace' in docs/commands.md."""
        cmds.createRigConstraint(ARM_CTRL, driver=["layout_00_M_MOD.end", "spine_00_M_MOD.end"], label=["World", "Chest"])
        cmds.setRigControlSpace(ARM_CTRL, label="Chest")
        self.assertEqual(json.loads(cmds.getRigControlSpace(ARM_CTRL))["weights"], [0.0, 1.0])


def templates_doc_orient_constraint():
    """The first ```json block under '### Constraint types' in docs/templates.md."""
    with open(TEMPLATES_DOC, encoding="utf-8") as handle:
        text = handle.read()
    section = text.split("### Constraint types", 1)[1]
    match = re.search(r"```json\s*\n(.*?)```", section, re.S)
    if not match:
        raise AssertionError("docs/templates.md '### Constraint types' has no ```json block")
    return json.loads(match.group(1))


class TemplateSchemaDocExamples(RigTestCase):
    """The docs/commands.md examples under getRigTemplateSchema and validateRigTemplate."""

    def test_schema_example(self):
        schema = json.loads(cmds.getRigTemplateSchema())
        joints = [a for a in schema["modules"]["FkChain"]["args"] if a["key"] == "joints"][0]
        self.assertTrue(joints["required"])
        self.assertEqual(joints["kind"], "joints")
        self.assertIn("minimum", joints)

    def test_ports_example(self):
        args = json.dumps({"joints": [["Left", "a"], ["Left", "b"]], "fkStyle": True})
        ports = json.loads(cmds.getRigTemplateSchema(moduleType="Ribbon", moduleArgs=args))["ports"]
        self.assertIn("endFollow", [p["name"] for p in ports])

    def test_controls_example(self):
        """The controls and drivers example under '## getRigTemplateSchema' in docs/commands.md."""
        arm = {"controlName": "arm", "joints": [["Left", "upperArm"], ["Left", "lowerArm"], ["Left", "hand"]]}
        result = json.loads(cmds.getRigTemplateSchema(moduleType="TwoBoneIk", moduleArgs=json.dumps(arm)))
        self.assertEqual(result["controls"][4], {"side": "Left", "usage": "armPole", "kind": "slot", "plug": "pole", "driver": "armPole_00_L", "driverFromJoint": False})
        self.assertEqual(result["drivers"][:1], ["upperArm_00_L"])
        self.assertIn("armPole_00_L", result["drivers"])
        self.assertIn("end", result["drivers"])
        pole = [p for p in result["ports"] if p["name"] == "pole"][0]
        self.assertTrue(pole["slotOnly"])

    def test_validate_example(self):
        report = json.loads(cmds.validateRigTemplate(template=json.dumps(readme_quick_start_template())))
        self.assertEqual(report["errors"], [])
        self.assertIn("warnings", report)
        broken = readme_quick_start_template()
        broken["rigModules"][0]["moduleArgs"] = {"nope": 1}
        errors = json.loads(cmds.validateRigTemplate(template=json.dumps(broken)))["errors"]
        self.assertTrue(errors and {"where", "message"} <= set(errors[0]))


class OrientConstraintExamples(RigTestCase):
    """docs/templates.md '### Constraint types' and the docs/commands.md Orient example, on the quick start rig.
    Either way the arm's pivot follows spine3 and its rotation stays at rest."""

    def assertPivotFollowsChestRotationDoesNot(self):
        rest_rotation = cmds.xform(ARM_JNT, q=True, ws=True, rotation=True)
        cmds.setAttr(SPINE3_CTRL + ".rotateZ", 90)
        self.assertWorldTranslation(ARM_JNT, ARM_AFTER_SPINE3_ROTATE_Z_90)
        self.assertWorldRotation(ARM_JNT, rest_rotation)

    def test_template_example(self):
        template = readme_quick_start_template()
        template["constraints"] = [templates_doc_orient_constraint()]
        self.build(template, self.make_skeleton("readme_quick_start"), asset=DOC_ASSET, namespace=None)
        self.assertEqual(cmds.getAttr("hero_body:armSpace_00_L_CON.constraintType", asString=True), "Orient")
        self.assertPivotFollowsChestRotationDoesNot()

    def test_command_example(self):
        self.build(readme_quick_start_template(), self.make_skeleton("readme_quick_start"), asset=DOC_ASSET, namespace=None)
        cmds.createRigConstraint("hero_body:arm_00_L_CTRL", driver=["layout_00_M_MOD.end", "spine_00_M_MOD.end"], label=["World", "Chest"], type="Orient")
        self.assertPivotFollowsChestRotationDoesNot()

    def test_constraint_weight_example(self):
        """The docs/commands.md weight example: World at 0.5 leaves the other half to the natural parent, so the arm turns halfway with the chest."""
        import maya.api.OpenMaya as om
        self.build(readme_quick_start_template(), self.make_skeleton("readme_quick_start"), asset=DOC_ASSET, namespace=None)
        cmds.createRigConstraint("hero_body:arm_00_L_CTRL", driver=["layout_00_M_MOD.end", "spine_00_M_MOD.end"], label=["World", "Chest"], type="Orient", weight=[0.5, 0.0])
        rest = om.MMatrix(cmds.xform(ARM_JNT, q=True, ws=True, matrix=True))
        cmds.setAttr(SPINE3_CTRL + ".rotateZ", 90)
        self.assertWorldTranslation(ARM_JNT, ARM_AFTER_SPINE3_ROTATE_Z_90)
        turned = om.MTransformationMatrix(om.MMatrix(cmds.xform(ARM_JNT, q=True, ws=True, matrix=True)) * rest.inverse()).rotation(asQuaternion=True)
        self.assertAlmostEqual(math.degrees(2.0 * math.acos(min(1.0, abs(turned.w)))), 45.0, delta=0.1)


class ConstraintDriverDocExamples(RigTestCase):
    """The docs/commands.md examples under setRigConstraintWeights, addRigConstraintDriver, removeRigConstraintDriver and
    getRigConstraintCandidates, and the targetControl row of docs/templates.md, on the quick start rig."""

    def setUp(self):
        super().setUp()
        self.build(readme_quick_start_template(), self.make_skeleton("readme_quick_start"), asset=DOC_ASSET, namespace=None)
        self.con = cmds.createRigConstraint(ARM_CTRL, driver=["layout_00_M_MOD.end", "spine_00_M_MOD.end"], label=["World", "Chest"])

    def weights(self):
        return json.loads(cmds.getRigControlSpace(ARM_CTRL))["weights"]

    def test_set_rig_constraint_weights_examples(self):
        cmds.setRigConstraintWeights("hero_body:arm_00_L_CON", weight=[0.5, 0.5])
        self.assertEqual(self.weights(), [0.5, 0.5])
        cmds.setRigConstraintWeights("hero_body:arm_00_L_CON", weight=[1.0, 0.0])
        self.assertEqual(self.weights(), [1.0, 0.0])

    def test_add_and_remove_driver_examples(self):
        node = cmds.addRigConstraintDriver(ARM_CTRL, driver="spine_00_M_MOD.index_0", label="Hips", weight=0.0)
        self.assertEqual(node.lstrip(":"), "hero_body:arm_00_L_CON")
        self.assertEqual(json.loads(cmds.getRigControlSpace(ARM_CTRL))["labels"], ["World", "Chest", "Hips"])
        self.assertEqual(self.weights(), [1.0, 0.0, 0.0])
        cmds.removeRigConstraintDriver(ARM_CTRL)
        self.assertEqual(json.loads(cmds.getRigControlSpace(ARM_CTRL))["labels"], ["World", "Chest"])

    def test_candidates_example_lists_sockets_then_catalog_entries(self):
        ids = [c["id"] for c in json.loads(cmds.getRigConstraintCandidates(ARM_CTRL))["candidates"]]
        self.assertIn("layout_00_M_MOD.end", ids)
        self.assertIn("spine_00_M_MOD.end", ids)
        self.assertIn("spine_00_M_MOD.spine1_00_M", ids)
        self.assertLess(ids.index("spine_00_M_MOD.end"), ids.index("spine_00_M_MOD.spine1_00_M"))


class TargetControlDocExample(RigTestCase):
    """The targetControl row of docs/templates.md, on the quick start rig."""

    def test_target_control_row_gives_a_control_with_no_child_plug_a_driver(self):
        template = readme_quick_start_template()
        template["constraints"] = [{"name": "spine2Space_00_M_CON", "targetControl": ["Center", "spine2"],
                                    "drivers": [{"driver": "layout_00_M_MOD.end", "label": "World"},
                                                {"driver": "spine_00_M_MOD.spine1_00_M", "label": "Spine1"}]}]
        self.build(template, self.make_skeleton("readme_quick_start"), asset=DOC_ASSET, namespace=None)
        spine2 = rig_name("spine2_00_M_CTRL", DOC_NAMESPACE)
        space = json.loads(cmds.getRigControlSpace(spine2))
        self.assertEqual(space["labels"], ["World", "Spine1"])
        self.assertEqual(space["weights"], [1.0, 0.0])


CONTROLS_DOC = os.path.join(config.REPO_DIR, "docs", "controls.md")


def controls_doc_shape_file():
    """The first ```json block under '## Shape file' in docs/controls.md."""
    with open(CONTROLS_DOC, encoding="utf-8") as handle:
        text = handle.read()
    section = text.split("## Shape file", 1)[1]
    match = re.search(r"```json\s*\n(.*?)```", section, re.S)
    if not match:
        raise AssertionError("docs/controls.md '## Shape file' has no ```json block")
    return match.group(1)


class ControlDocExamples(RigTestCase):
    """docs/commands.md getRigControls examples and the docs/controls.md shape file, on the quick start rig."""

    def setUp(self):
        super().setUp()
        self.build(readme_quick_start_template(), self.make_skeleton("readme_quick_start"), asset=DOC_ASSET, namespace=None)
        self.root = "hero_body:rigRootModule1"   # the name the docs examples use

    def test_get_rig_controls_examples(self):
        self.assertEqual(len(cmds.getRigControls(self.root)), 7)
        self.assertEqual([c.split(":")[-1] for c in cmds.getRigControls(self.root, moduleType="FkChain", side="Left")],
                         ["arm_00_L_CTRL"])
        self.assertEqual([c.split(":")[-1] for c in cmds.getRigControls(self.root, usage=["spine1", "spine2"])],
                         ["spine1_00_M_CTRL", "spine2_00_M_CTRL"])

    def test_shape_file_example_loads(self):
        path = os.path.join(config.WORK_DIR, "doc_shapes.json").replace("\\", "/")
        with open(path, "w", encoding="utf-8") as handle:
            handle.write(controls_doc_shape_file())
        self.assertEqual([c.split(":")[-1] for c in cmds.loadRigControlShapes(self.root, file=path)], ["arm_00_L_CTRL"])
        self.assertEqual(cmds.getAttr(ARM_CTRL + ".shapeType"), "Circle")
        curves = cmds.listRelatives(ARM_CTRL, shapes=True, fullPath=True, type="nurbsCurve")
        self.assertEqual(len(curves), 1)
        self.assertAlmostEqual(cmds.getAttr(curves[0] + ".overrideColorA"), 0.5, places=5)
        self.assertTrue(cmds.getAttr(curves[0] + ".alwaysDrawOnTop"))

    def test_set_rig_control_shape_examples_run(self):
        # The python block under '## Shapes' in docs/controls.md, run as written.
        with open(CONTROLS_DOC, encoding="utf-8") as handle:
            section = handle.read().split("## Shapes", 1)[1].split("## Shape file", 1)[0]
        code = re.search(r"```python\s*\n(.*?)```", section, re.S).group(1)
        exec(code, {"cmds": cmds})
        self.assertEqual(cmds.getAttr(ARM_CTRL + ".shapeType"), "Circle")
        state = json.loads(cmds.getAttr(ARM_CTRL + ".shapeState"))
        self.assertEqual(state["transform"][0], 2)


SKINNING_DOC = os.path.join(config.REPO_DIR, "docs", "skinning.md")


def skinning_doc_weight_file():
    """The first ```json block under '## File format' in docs/skinning.md."""
    with open(SKINNING_DOC, encoding="utf-8") as handle:
        text = handle.read()
    section = text.split("## File format", 1)[1]
    match = re.search(r"```json\s*\n(.*?)```", section, re.S)
    if not match:
        raise AssertionError("docs/skinning.md '## File format' has no ```json block")
    return match.group(1)


class SkinningDocExample(RigTestCase):
    """The weight file in docs/skinning.md loads onto the cube it describes, on the fk_three joints a and b."""

    def test_weight_file_example_loads(self):
        joints = self.make_skeleton("fk_three")
        box = cmds.polyCube(name=":skel:box_geo", height=2, constructionHistory=False)[0]
        cmds.move(0, 1, 0, box)
        cmds.makeIdentity(box, apply=True, translate=True)
        text = skinning_doc_weight_file()
        cmds.addAttr(box, longName="meshId", dataType="string")
        cmds.setAttr(box + ".meshId", json.loads(text)["meshId"], type="string")
        path = os.path.join(config.WORK_DIR, "doc_weights.json").replace("\\", "/")
        with open(path, "w", encoding="utf-8") as handle:
            handle.write(text)
        cluster = cmds.loadRigSkinWeights(box, file=path)
        top = cmds.skinPercent(cluster, box + ".vtx[3]", transform=joints[1], query=True)
        bottom = cmds.skinPercent(cluster, box + ".vtx[0]", transform=joints[0], query=True)
        self.assertEqual((round(bottom, 6), round(top, 6)), (1.0, 0.75))


class LooksDocExample(RigTestCase):
    """The setRigLook example in docs/looks.md and docs/commands.md, with the names it gives: a rig in hero_body, a mesh
    and its weight file made from the rig, and the call as documented."""

    def test_set_rig_look_example(self):
        self.build_standard("fkchain_three", "fk_three_parented", namespace=DOC_NAMESPACE)
        rig_root = cmds.ls(type="rigRootModule")[0]
        self.assertEqual(rig_root, "hero_body:rigRootModule1")
        body = cmds.polyCube(name=":hero_body:body_geo", height=2, constructionHistory=False)[0]
        cmds.addAttr(body, longName="meshId", dataType="string")
        cmds.setAttr(body + ".meshId", "doc-body", type="string")
        cmds.skinCluster(rig_name("a_00_M_JNT", DOC_NAMESPACE), rig_name("b_00_M_JNT", DOC_NAMESPACE), body, toSelectedBones=True)
        path = os.path.join(config.WORK_DIR, "body_geo.json").replace("\\", "/")
        cmds.saveRigSkinWeights(body, file=path)
        cmds.delete(body)
        body = cmds.polyCube(name=":hero_body:body_geo", height=2, constructionHistory=False)[0]
        cmds.addAttr(body, longName="meshId", dataType="string")
        cmds.setAttr(body + ".meshId", "doc-body", type="string")

        result = cmds.setRigLook("hero_body:rigRootModule1",
                                 mesh=["hero_body:body_geo"],
                                 file=[path],
                                 asset="shooter\\characters\\hero", look="red")
        report = json.loads(result)
        self.assertEqual(report["lookRoot"], "hero_body:lookRoot")
        self.assertEqual([(m["meshName"], m["result"], m["reasons"]) for m in report["meshes"]], [("body_geo", "loaded", [])])
        info = json.loads(cmds.getRigInfo(rig_root))
        self.assertEqual(info["look"], {"assetId": "shooter\\characters\\hero", "name": "red", "publishVersion": ""})


def templates_doc_mirroring_template():
    """The first ```json block under '## Mirroring' in docs/templates.md."""
    with open(TEMPLATES_DOC, encoding="utf-8") as handle:
        text = handle.read()
    section = text.split("## Mirroring", 1)[1]
    match = re.search(r"```json\s*\n(.*?)```", section, re.S)
    if not match:
        raise AssertionError("docs/templates.md '## Mirroring' has no ```json block")
    return json.loads(match.group(1))


class TemplatesDocMirroring(RigTestCase):
    """The mirroring example builds on the mirror_arms skeleton, which has the joints it names."""

    def test_example_builds_both_sides(self):
        self.build_standard(templates_doc_mirroring_template(), "mirror_arms")
        for name in ("clavicle_00_R_MOD", "arm_00_R_MOD", "armSpace_00_R_CON"):
            self.assertExists(rig_name(name))
        self.assertOpmDrivenBy(rig_name("upperArm_00_R_JNT"), "arm_00_R_MOD")
        for channel in ("space_Clavicle", "space_World"):
            self.assertTrue(cmds.attributeQuery(channel, node=rig_name("upperArm_00_R_CTRL"), exists=True))


PYTHON_DOC = os.path.join(config.REPO_DIR, "docs", "python.md")


def python_doc_joint_clip():
    """The first ```json block under '### File format' in docs/python.md."""
    with open(PYTHON_DOC, encoding="utf-8") as handle:
        text = handle.read()
    section = text.split("### File format", 1)[1]
    match = re.search(r"```json\s*\n(.*?)```", section, re.S)
    if not match:
        raise AssertionError("docs/python.md '### File format' has no ```json block")
    return match.group(1)


class JointClipDocExample(RigTestCase):
    """The JointClip file in docs/python.md passes the plugin's reader and the solve runs on it."""

    def test_joint_clip_example_is_accepted(self):
        self.build_standard("mirror_arms", "mirror_arms")
        path = os.path.join(config.WORK_DIR, "doc_joint_clip.json").replace("\\", "/")
        with open(path, "w", encoding="utf-8") as handle:
            handle.write(python_doc_joint_clip())
        root = cmds.ls(rig_name("*"), type="rigRootModule")[0]
        changed = cmds.poseRigFromJointPose(root, jointPose=path) or []
        self.assertIsInstance(changed, list)


class MocapDocExample(RigTestCase):
    """The retarget_cmu call in docs/python.md, run on the fixtures with its paths swapped for the fixtures' and a temp folder."""

    def test_the_retarget_example_runs_and_writes_its_files(self):
        import ast
        import rigmodules.mocap.files

        block = doc_code_block(PYTHON_DOC, "## rigmodules.mocap", "python")
        call = next(node.value for node in ast.parse(block).body
                    if isinstance(node, ast.Assign) and isinstance(node.value, ast.Call)
                    and node.value.func.attr == "retarget_cmu")
        mocap = os.path.join(config.FIXTURES_DIR, "mocap")
        out = os.path.join(config.WORK_DIR, "doc_mocap")
        os.makedirs(out, exist_ok=True)
        paths = {"clip": os.path.join(out, "clip.jointclip.json"), "bind": os.path.join(out, "bind.jointclip.json"),
                 "profile": os.path.join(out, "profile.retarget.json")}
        positional = [os.path.join(mocap, "skeleton1.asf"), os.path.join(mocap, "run_jog1.amc"),
                      os.path.join(mocap, "solomon_skeleton.json"), paths["clip"]]
        keywords = {keyword.arg: ast.literal_eval(keyword.value) for keyword in call.keywords}
        keywords["profile_path"] = paths["profile"]
        keywords["bind_pose_path"] = paths["bind"]
        self.assertEqual(len(call.args), 4)
        profile = rigmodules.mocap.files.retarget_cmu(*positional, **keywords)
        self.assertTrue(profile.match)
        for path in paths.values():
            self.assertTrue(os.path.isfile(path), path)


class FbxDocExample(RigTestCase):
    """The FBX and bone map sections of docs/python.md name what exists, and their examples run."""

    def section(self, heading, next_heading):
        with open(PYTHON_DOC, encoding="utf-8") as handle:
            return handle.read().split(heading, 1)[1].split(next_heading, 1)[0]

    def test_the_bone_map_example_is_accepted_and_every_function_is_documented(self):
        import rigmodules.bonemap
        import rigmodules.jointclip

        section = self.section("### Bone maps", "### File format")
        path = os.path.join(config.WORK_DIR, "doc_bone_map.bonemap.json")
        with open(path, "w", encoding="utf-8") as handle:
            handle.write(re.search(r"```json\s*\n(.*?)```", section, re.S).group(1))
        self.assertEqual(rigmodules.bonemap.read_bone_map(path)["skeletonId"], "shooter\\skeletons\\human")
        everything = self.section("## rigmodules.jointclip", "### File format") + section
        for function in ("write_fbx", "read_fbx", "write_skeleton_fbx", "write_bone_map", "read_bone_map", "apply_bone_map"):
            self.assertIn(function + "(", everything)
            self.assertTrue(hasattr(rigmodules.jointclip, function) or hasattr(rigmodules.bonemap, function), function)

    def test_the_fbx_example_runs(self):
        import rigmodules.jointclip

        section = self.section("### FBX files", "### Bone maps")
        for call in ("capture_joint_clip", "write_fbx", "read_fbx", "animateRigFromJointClip"):
            self.assertIn(call, section)
        self.build_standard("mirror_arms", "mirror_arms")
        root = cmds.ls(rig_name("*"), type="rigRootModule")[0]
        control = rig_name("upperArm_00_L_CTRL")
        cmds.setKeyframe(control + ".rotateZ", time=1, value=0)
        cmds.setKeyframe(control + ".rotateZ", time=3, value=60)
        clip = os.path.join(config.WORK_DIR, "doc_fbx_clip.json")
        fbx = os.path.join(config.WORK_DIR, "doc_fbx_clip.fbx")
        rigmodules.jointclip.capture_joint_clip(root, 1, 3, clip)
        rigmodules.jointclip.write_fbx(clip, fbx)
        cmds.cutKey(control, attribute="rotateZ", clear=True)
        rigmodules.jointclip.read_fbx(fbx, clip)
        cmds.animateRigFromJointClip(root, jointClip=clip.replace("\\", "/"))
        self.assertAlmostEqual(cmds.getAttr(control + ".rotateZ", time=3), 60, places=2)


class ControlAnimDocExample(RigTestCase):
    """The ControlAnim file in docs/library.md loads, and the keys format example in docs/commands.md is accepted."""

    def first_json(self, doc, heading, next_heading=None):
        with open(os.path.join(config.REPO_DIR, "docs", doc), encoding="utf-8") as handle:
            section = handle.read().split(heading, 1)[1]
        if next_heading:
            section = section.split(next_heading, 1)[0]
        return re.search(r"```json\s*\n(.*?)```", section, re.S).group(1)

    def test_the_library_example_loads_and_a_save_has_the_same_shape(self):
        cmds.currentUnit(time="film")
        self.build_standard("mirror_arms", "mirror_arms")
        root = cmds.ls(rig_name("*"), type="rigRootModule")[0]
        path = os.path.join(config.WORK_DIR, "doc_control_anim.json").replace("\\", "/")
        with open(path, "w", encoding="utf-8") as handle:
            handle.write(self.first_json("library.md", "## ControlAnim files"))
        cmds.loadRigAnimation(root, file=path)
        plug = rig_name("upperArm_00_L_CTRL") + ".rotateZ"
        self.assertEqual(cmds.keyframe(plug, query=True, timeChange=True), [1, 10, 20])
        self.assertAlmostEqual(cmds.keyframe(plug, query=True, valueChange=True)[1], 90.0, places=3)
        saved = os.path.join(config.WORK_DIR, "doc_control_anim_saved.json").replace("\\", "/")
        cmds.saveRigAnimation(root, file=saved, startFrame=1, endFrame=20)
        with open(saved, encoding="utf-8") as handle:
            written = json.load(handle)
        documented = json.loads(self.first_json("library.md", "## ControlAnim files"))
        self.assertEqual(sorted(written), sorted(documented), "the documented file has the keys a save writes")

    def test_the_keys_format_example_is_accepted(self):
        self.build_standard("mirror_arms", "mirror_arms")
        root = cmds.ls(rig_name("*"), type="rigRootModule")[0]
        changed = cmds.setRigKeys(root, keys=self.first_json("commands.md", "### Keys format"))
        self.assertEqual(changed, ["rig:upperArm_00_L_CTRL"])


COMMANDS_DOC = os.path.join(config.REPO_DIR, "docs", "commands.md")


def commands_doc_json(heading):
    """The first ```json block after a heading of docs/commands.md."""
    with open(COMMANDS_DOC, encoding="utf-8") as handle:
        text = handle.read()
    section = text.split(heading, 1)[1]
    match = re.search(r"```json\s*\n(.*?)```", section, re.S)
    if not match:
        raise AssertionError("docs/commands.md %r has no ```json block" % heading)
    return match.group(1)


class KeysDocExample(RigTestCase):
    """The setRigKeys string in docs/commands.md keys the mirror_arms rig, and getRigKeys reads it back."""

    def test_set_rig_keys_example(self):
        self.build_standard("mirror_arms", "mirror_arms")
        root = cmds.ls(rig_name("*"), type="rigRootModule")[0]
        keys = commands_doc_json("## setRigKeys")
        changed = cmds.setRigKeys(root, keys=keys)
        self.assertEqual([c.split(":")[-1] for c in changed], ["upperArm_00_L_CTRL"])
        arm = rig_name("upperArm_00_L_CTRL")
        self.assertEqual(cmds.keyframe(arm + ".rotateZ", query=True, valueChange=True), [0, 90, 45])
        self.assertEqual(cmds.keyframe(arm + ".translateX", query=True, valueChange=True), [0, 2.5])
        found = json.loads(cmds.getRigKeys(root))
        self.assertEqual(found["Left"]["upperArm"]["rotateZ"], [[1, 0], [10, 90], [20, 45]])


class AnimationSidecarDocExample(RigTestCase):
    """The sidecar in docs/commands.md is a valid ControlAnim file, and animateRigFromJointClip keys what it gives."""

    def test_sidecar_example_is_accepted(self):
        import rigtest.jointclips as jointclips
        self.build_standard("mirror_arms", "mirror_arms")
        root = jointclips.rig_root()
        rest = jointclips.snapshot()
        folder = config.WORK_DIR
        clip = jointclips.write_json(os.path.join(folder, "doc_anim_clip.json"), jointclips.clip_data(rest, [rest, rest, rest]))
        sidecar = jointclips.write_json(os.path.join(folder, "doc_anim_sidecar.json"), commands_doc_json("### The sidecar"))
        cmds.animateRigFromJointClip(root, jointClip=clip.replace("\\", "/"), sidecar=sidecar.replace("\\", "/"))
        layout = rig_name("layout_00_M_CTRL")
        self.assertEqual(cmds.keyframe(layout + ".translateX", query=True, timeChange=True), [1, 3])
        self.assertEqual(cmds.keyframe(layout + ".translateX", query=True, valueChange=True), [0, 1.0])
        self.assertEqual(cmds.keyframe(rig_name("upperArm_00_L_CTRL") + ".space_World", query=True, valueChange=True), [0])


class LibraryMetaDocExample(RigTestCase):
    """The meta object in docs/library.md is accepted by the save commands, and getRigDataFileInfo's entry has the keys
    docs/commands.md lists."""

    def meta_text(self):
        with open(os.path.join(config.REPO_DIR, "docs", "library.md"), encoding="utf-8") as handle:
            section = handle.read().split("## File meta", 1)[1]
        return re.search(r"```json\s*\n(.*?)```", section, re.S).group(1)

    def documented_info_keys(self):
        with open(COMMANDS_DOC, encoding="utf-8") as handle:
            section = handle.read().split("## getRigDataFileInfo", 1)[1].split("## setRigDataFileMeta", 1)[0]
        table = section.split("Each entry has:", 1)[1].split("\n\n", 2)[1]
        return {key for line in table.splitlines()[2:] for key in re.findall(r"`(\w+)`", line.split("|")[1])}

    def test_the_documented_meta_saves_and_reads_back(self):
        cmds.currentUnit(time="film")
        self.build_standard("mirror_arms", "mirror_arms")
        root = cmds.ls(rig_name("*"), type="rigRootModule")[0]
        meta = json.loads(self.meta_text())
        pose = os.path.join(config.WORK_DIR, "doc_meta_pose.json").replace("\\", "/")
        anim = os.path.join(config.WORK_DIR, "doc_meta_anim.json").replace("\\", "/")
        cmds.setKeyframe(rig_name("upperArm_00_L_CTRL") + ".rotateZ", time=1, value=0)
        cmds.saveRigPose(root, file=pose, meta=self.meta_text())
        cmds.saveRigAnimation(root, file=anim, startFrame=1, endFrame=1, meta=self.meta_text())
        entries = json.loads(cmds.getRigDataFileInfo(root, file=[pose, anim]))
        for entry in entries:
            self.assertEqual({key: entry["meta"][key] for key in meta}, meta)
            self.assertEqual(set(entry["meta"]) - set(meta), {"assetId", "rigName", "skeletonHash", "pluginVersion", "created"})
        self.assertEqual({key for entry in entries for key in entry} - {"file"}, self.documented_info_keys() - {"file"})
        cmds.setRigDataFileMeta(file=pose, meta=json.dumps({"tags": ["hands"], "status": "review"}))
        self.assertEqual(json.loads(cmds.getRigDataFileInfo(root, file=[pose]))[0]["meta"]["status"], "review")


MODULES_DOC = os.path.join(config.REPO_DIR, "docs", "modules.md")


def doc_code_block(path, heading, language, index=0):
    """The index-th fenced block of a language under a heading, up to the next heading of the same level."""
    with open(path, encoding="utf-8") as handle:
        section = handle.read().split(heading, 1)[1]
    blocks = re.findall(r"```%s\s*\n(.*?)```" % language, section, re.S)
    if len(blocks) <= index:
        raise AssertionError("%s '%s' has no %s block number %d" % (path, heading, language, index))
    return blocks[index]


class TwoBoneIkDocExamples(RigTestCase):
    """The TwoBoneIk entry and snippet in docs/modules.md and the mirrored limb in docs/templates.md."""

    def build_entry(self, template):
        self.build(template, self.make_skeleton("twoboneik_mirror"))

    def test_get_rig_control_space_pole_example(self):
        """The armPole example under '## getRigControlSpace' in docs/commands.md: a pole with no drivers has no space switch."""
        self.build_standard("twoboneik_mirror", "twoboneik_mirror")
        self.assertEqual(cmds.getRigControlSpace(rig_name("armPole_00_L_CTRL")), "")

    def test_modules_doc_entry_builds_a_mirrored_limb_at_rest(self):
        entry = json.loads(doc_code_block(MODULES_DOC, "## TwoBoneIk", "json"))
        self.build_entry({"rigVersion": 1, "rigTemplateName": "Doc", "rigAuthor": "you", "rigModules": [entry]})
        for module in ("arm_00_L_MOD", "arm_00_R_MOD", "layout_00_M_MOD"):
            self.assertExists(rig_name(module))
        self.assertWorldTranslation(rig_name("hand_00_L_JNT"), [6, 0, 0])
        self.assertWorldTranslation(rig_name("lowerArm_00_R_JNT"), [-2.8, 2.4, 0])
        # The pole is the mid joint plus poleOffset [0, 2, 0], the settings control the end joint plus [-1, 3, 0] (X negated on the right).
        self.assertWorldTranslation(rig_name("armPole_00_L_CTRL"), [2.8, 4.4, 0])
        self.assertWorldTranslation(rig_name("armPole_00_R_CTRL"), [-2.8, 4.4, 0])
        self.assertWorldTranslation(rig_name("armSettings_00_L_CTRL"), [5, 3, 0])
        self.assertWorldTranslation(rig_name("armSettings_00_R_CTRL"), [-5, 3, 0])

    def test_modules_doc_snippet(self):
        entry = json.loads(doc_code_block(MODULES_DOC, "## TwoBoneIk", "json"))
        self.build_entry({"rigVersion": 1, "rigTemplateName": "Doc", "rigAuthor": "you", "rigModules": [entry]})
        cmds.setAttr("rig:armIK_00_L_CTRL.translateY", 3)
        cmds.setAttr("rig:armSettings_00_L_CTRL.stretch", 1)
        # The hand follows the handle: the root is at (1, 0, 0) and the handle at (6, 3, 0), within reach.
        self.assertWorldTranslation(rig_name("hand_00_L_JNT"), [6, 3, 0])
        self.assertFalse(cmds.attributeQuery("space", node="rig:armPole_00_L_CTRL", exists=True))

    def test_templates_doc_mirrored_limb(self):
        template = json.loads(doc_code_block(TEMPLATES_DOC, "## Mirroring", "json", index=1))
        self.build_entry(template)
        self.assertExists(rig_name("armIkSpace_00_R_CON"))
        for control in ("armIK_00_L_CTRL", "armIK_00_R_CTRL"):
            for channel in ("space_World", "space_Hips"):
                self.assertTrue(cmds.attributeQuery(channel, node=rig_name(control), exists=True))


class AnchoredRibbonDocExample(RigTestCase):
    """The anchored Ribbon's arm in docs/modules.md (D80) is the ribbon_anchored_arm fixture, which modules/test_ribbon_anchored.py builds
    and poses. It builds as written."""

    def test_the_doc_arm_is_the_tested_fixture_and_builds(self):
        modules = json.loads(doc_code_block(MODULES_DOC, "### The anchored form", "json"))
        self.assertEqual(modules, fixtures.read_json(fixtures.template_path("ribbon_anchored_arm"))["rigModules"])
        self.build({"rigVersion": 1, "rigTemplateName": "Doc", "rigAuthor": "you", "rigModules": modules}, self.make_skeleton("limb_arm"))
        self.assertWorldTranslation(rig_name("armRibbonIK_02_L_CTRL"), [4, 0, 0])
        self.assertIn("bendSoftness", cmds.listAttr(rig_name("armSettings_00_L_CTRL"), keyable=True))


SKELETONS_DOC = os.path.join(config.REPO_DIR, "docs", "skeletons.md")
COMMANDS_DOC = os.path.join(config.REPO_DIR, "docs", "commands.md")


class SkeletonDocExamples(RigTestCase):
    """The skeleton file in docs/skeletons.md is what saveRigSkeleton writes for the chain it describes, the
    fk_three_parented fixture, and the hash both pages quote is that file's hash."""

    def test_file_example_is_what_a_save_writes(self):
        joints = self.make_skeleton("fk_three_parented")
        path = os.path.join(config.WORK_DIR, "doc_skeleton.json").replace("\\", "/")
        result = cmds.saveRigSkeleton(*joints, file=path)
        with open(path, encoding="utf-8") as handle:
            saved = handle.read()
        documented = doc_code_block(SKELETONS_DOC, "## File format", "json")
        self.assertEqual(json.loads(documented), json.loads(saved))
        self.assertEqual(documented.strip(), saved.strip(), "the doc should show the file's exact layout")
        for doc, heading in ((SKELETONS_DOC, "## Saving"), (COMMANDS_DOC, "## saveRigSkeleton")):
            self.assertIn('Returns "%s"' % result, doc_code_block(doc, heading, "python"))

    def test_load_example_returns_the_documented_joints(self):
        # The documented file, loaded as both pages show, gives the joints they quote.
        path = os.path.join(config.WORK_DIR, "doc_skeleton_load.json").replace("\\", "/")
        with open(path, "w", encoding="utf-8") as handle:
            handle.write(doc_code_block(SKELETONS_DOC, "## File format", "json"))
        joints = cmds.loadRigSkeleton(file=path, namespace="hero_body")
        self.assertEqual(joints, ["hero_body:a_00_M_JNT", "hero_body:b_00_M_JNT", "hero_body:c_00_M_JNT"])
        for doc, heading in ((SKELETONS_DOC, "## Loading"), (COMMANDS_DOC, "## loadRigSkeleton")):
            self.assertIn("Returns %s" % json.dumps(joints), doc_code_block(doc, heading, "python"))
        self.assertWorldTranslation("hero_body:c_00_M_JNT", [0, 4, 0])


class RibbonDocExamples(RigTestCase):
    """The Ribbon entry and snippet in docs/modules.md."""

    def build_entry(self):
        entry = json.loads(doc_code_block(MODULES_DOC, "## Ribbon", "json"))
        self.build({"rigVersion": 1, "rigTemplateName": "Doc", "rigAuthor": "you", "rigModules": [entry]}, self.make_skeleton("ribbon_basic"))

    def test_modules_doc_entry_builds_a_tail_at_rest(self):
        self.build_entry()
        self.assertExists(rig_name("tail_01_M_MOD"))
        self.assertWorldTranslation(rig_name("tail3_00_M_JNT"), [4, 0, 0])
        self.assertWorldTranslation(rig_name("tail5_00_M_JNT"), [8, 0, 0])

    def test_modules_doc_snippet(self):
        self.build_entry()
        cmds.setAttr("rig:tailIK_01_M_CTRL.translateY", 2)
        cmds.setAttr("rig:tailIK_02_M_CTRL.rotateX", 200)
        cmds.setAttr("rig:tailIK_00_M_CTRL.endTwist", 360)
        cmds.setAttr("rig:tailIK_00_M_CTRL.volumePreserve", 1)
        # The end's 200 degree roll ramps along the ribbon, so the middle control's frame is rolled 100 degrees and its 2 units
        # of local Y point (0, cos 100, sin 100) * 2. The ends don't move.
        self.assertWorldTranslation(rig_name("tail3_00_M_JNT"), [4, 2 * math.cos(math.radians(100)), 2 * math.sin(math.radians(100))])
        self.assertWorldTranslation(rig_name("tail5_00_M_JNT"), [8, 0, 0])

    def test_modules_doc_shoulder_example_sheds_the_twist_at_the_start(self):
        """The 'A shoulder that sheds its twist' snippet: the upper ribbon entry and its two constraints go on the fixture's
        TwoBoneIk and forearm ribbon. With the shoulder turned 60 about X (FK) the upper ribbon's first joint holds no twist and
        its last holds all of it."""
        snippet = json.loads(doc_code_block(MODULES_DOC, "**A shoulder that sheds its twist.**", "json"))
        fixture = fixtures.load_template("ribbon_arm_swing")
        modules = [fixture["rigModules"][0]] + snippet["rigModules"] + [fixture["rigModules"][2]]
        self.build({"rigVersion": 1, "rigTemplateName": "Doc", "rigAuthor": "you", "rigModules": modules, "constraints": snippet["constraints"]},
                   self.make_skeleton("ribbon_arm"))
        cmds.setAttr("rig:armSettings_00_L_CTRL.ikFkBlend", 0)
        cmds.setAttr("rig:upperArm_00_L_CTRL.rotateX", 60)
        rolls = {}
        for joint in ("up1_00_M_JNT", "up5_00_M_JNT"):
            m = cmds.xform(rig_name(joint), query=True, worldSpace=True, matrix=True)
            rolls[joint] = math.degrees(math.atan2(m[6], m[5]))
        self.assertAlmostEqual(rolls["up1_00_M_JNT"], 0.0, delta=1.0)
        self.assertAlmostEqual(rolls["up5_00_M_JNT"], 60.0, delta=1.0)

    def test_modules_doc_end_follow_example_is_the_tested_fixture_and_rolls_the_middle_control_by_half(self):
        """The 'endFollow' snippet is the ribbon_fk_end_follow fixture. A head turned 60 about X leaves the end control alone and rolls
        the middle ik control 30."""
        snippet = json.loads(doc_code_block(MODULES_DOC, "**`endFollow`: the head's twist reaches the neck.**", "json"))
        self.assertEqual(snippet["rigModules"], fixtures.load_template("ribbon_fk_end_follow")["rigModules"])
        self.build({"rigVersion": 1, "rigTemplateName": "Doc", "rigAuthor": "you", "rigModules": snippet["rigModules"]},
                   self.make_skeleton("ribbon_bind_child"))
        cmds.setAttr("rig:extra_00_M_CTRL.rotateX", 60)
        self.assertAlmostEqual(abs(cmds.xform(rig_name("tailIK_01_M_CTRL"), query=True, worldSpace=True, rotation=True)[0]), 30.0, delta=0.01)
        self.assertWorldRotation(rig_name("tailIK_02_M_CTRL"), [0, 0, 0], 1e-4)

    def test_modules_doc_single_joint_example_is_the_tested_fixture_and_the_cog_turns_the_spine_about_the_pelvis(self):
        """The SingleJoint snippet is the single_joint_spine fixture. The cog turned 90 about Z turns the pelvis in place and swings
        the spine joint above it from (0, 2, 0) to (-1, 1, 0)."""
        snippet = json.loads(doc_code_block(MODULES_DOC, "## SingleJoint", "json"))
        self.assertEqual(snippet["rigModules"], fixtures.load_template("single_joint_spine")["rigModules"])
        self.build({"rigVersion": 1, "rigTemplateName": "Doc", "rigAuthor": "you", "rigModules": snippet["rigModules"]},
                   self.make_skeleton("single_joint"))
        cmds.setAttr("rig:cog_00_M_CTRL.rotateZ", 90)
        self.assertWorldTranslation(rig_name("pelvis_00_M_JNT"), [0, 1, 0])
        self.assertWorldTranslation(rig_name("spine_00_M_JNT"), [-1, 1, 0])

    def test_modules_doc_ik_start_example_is_the_tested_fixture_and_lifts_the_first_ik_control(self):
        """The 'ikStart' snippet is the ribbon_fk_ik_start fixture. Lifting the module above the ribbon 1 along Y lifts the first ik
        control by 1 and leaves the end control alone."""
        snippet = json.loads(doc_code_block(MODULES_DOC, "**`ikStart`: the first ik control follows its own parent.**", "json"))
        self.assertEqual(snippet["rigModules"], fixtures.load_template("ribbon_fk_ik_start")["rigModules"])
        self.build({"rigVersion": 1, "rigTemplateName": "Doc", "rigAuthor": "you", "rigModules": snippet["rigModules"]},
                   self.make_skeleton("ribbon_bind_child"))
        cmds.setAttr("rig:extra_00_M_CTRL.translateY", 1)
        self.assertWorldTranslation(rig_name("tailIK_00_M_CTRL"), [0, 1, 0])
        self.assertWorldTranslation(rig_name("tailIK_02_M_CTRL"), [8, 0, 0])

    def test_modules_doc_twist_ramp_example_gives_the_numbers_it_quotes(self):
        """The 'twistRamp' snippet's ramp on a three-control fk ribbon: a 30 degree roll of the first fk control rolls the ik controls
        0, 10.5 and 30 degrees, and the fk control itself the whole 30."""
        snippet = json.loads("{" + doc_code_block(MODULES_DOC, "**`twistRamp`: how much of the fk roll the ik controls take.**", "json") + "}")
        template = copy.deepcopy(fixtures.load_template("ribbon_fk"))
        template["rigModules"][0]["moduleArgs"]["twistRamp"] = snippet["moduleArgs"]["twistRamp"]
        self.build(template, self.make_skeleton("ribbon_basic"))
        cmds.setAttr("rig:tailFK_00_M_CTRL.rotateX", 30)
        self.assertWorldRotation(rig_name("tailFK_00_M_CTRL"), [30, 0, 0], 1e-4)
        for control, roll in zip(("tailIK_00_M_CTRL", "tailIK_01_M_CTRL", "tailIK_02_M_CTRL"), (0.0, 10.5, 30.0)):
            self.assertWorldRotation(rig_name(control), [roll, 0, 0], 1e-4)

    def test_modules_doc_arm_example_builds_with_its_aim_keys_and_meets_at_the_elbow(self):
        """The two ribbon entries under 'An arm' go on the fixture's TwoBoneIk. They build at rest with both ends aimed, and with
        the shoulder turned 60 about X (FK) the upper arm's last joint and the forearm's first both roll 60."""
        ribbons = json.loads(doc_code_block(MODULES_DOC, "**An arm**", "json"))
        arm = json.loads(json.dumps(fixtures.load_template("ribbon_arm")["rigModules"][0]))
        self.build({"rigVersion": 1, "rigTemplateName": "Doc", "rigAuthor": "you", "rigModules": [arm] + ribbons}, self.make_skeleton("ribbon_arm"))
        for control in ("upIK", "foIK"):
            self.assertAlmostEqual(cmds.getAttr("rig:%s_00_M_CTRL.startAimBlend" % control), 1.0, places=6)
            self.assertAlmostEqual(cmds.getAttr("rig:%s_00_M_CTRL.endAimBlend" % control), 1.0, places=6)
        cmds.setAttr("rig:armSettings_00_L_CTRL.ikFkBlend", 0)
        cmds.setAttr("rig:upperArm_00_L_CTRL.rotateX", 60)
        for joint in ("up5_00_M_JNT", "fo1_00_M_JNT"):
            m = cmds.xform(rig_name(joint), query=True, worldSpace=True, matrix=True)
            self.assertAlmostEqual(math.degrees(math.atan2(m[6], m[5])), 60.0, delta=1.0, msg=joint)


class FkHierarchyDocExample(RigTestCase):
    """The FkHierarchy entry in docs/modules.md builds on the fk_hierarchy skeleton, and what the section says about it holds."""

    def test_modules_doc_entry_builds_the_controls_and_sockets_it_describes(self):
        entry = json.loads(doc_code_block(MODULES_DOC, "## FkHierarchy", "json"))
        self.build({"rigVersion": 1, "rigTemplateName": "Doc", "rigAuthor": "you", "rigModules": [entry]}, self.make_skeleton("fk_hierarchy"))
        controls = sorted(n.split(":")[-1] for n in rig_controls(rig_name("*")) if not n.split(":")[-1].startswith("layout_"))
        # The handle is a terminator: it has a control, and the grip and gripEnd below it do not.
        self.assertEqual(controls, ["handle_00_M_CTRL", "magTip_00_M_CTRL", "mag_00_M_CTRL", "root_00_M_CTRL", "trigger_00_M_CTRL"])
        module = rig_name(entry["name"])
        names = [json.loads(cmds.getAttr("%s.socketNames[%d]" % (module, i))) for i in cmds.getAttr(module + ".socketNames", multiIndices=True)]
        self.assertIn(["center_handle"], names)
        self.assertEqual(names[0], ["center_root", "start"])


MARKERS_DOC = os.path.join(config.REPO_DIR, "docs", "markers.md")


def markers_doc_file_text():
    """The first ```json block under '## The file' in docs/markers.md."""
    with open(MARKERS_DOC, encoding="utf-8") as handle:
        section = handle.read().split("## The file", 1)[1]
    match = re.search(r"```json\s*\n(.*?)```", section, re.S)
    if not match:
        raise AssertionError("docs/markers.md '## The file' has no ```json block")
    return match.group(1)


class MarkersDocExample(RigTestCase):
    """The markers file in docs/markers.md loads onto the Left ankle it follows, and saves back to the same hash."""

    def test_markers_file_example_loads_and_its_hash_is_right(self):
        cmds.namespace(add=":skel")
        cmds.select(clear=True)
        ankle = cmds.joint(name=":skel:ankle_00_L_JNT", position=(0, 0, 0))
        cmds.rigJointMarkup(ankle, usage="ankle", side="Left", export=True, skin=True)
        path = os.path.join(config.WORK_DIR, "doc_markers.json").replace("\\", "/")
        with open(path, "w", encoding="utf-8") as handle:
            handle.write(markers_doc_file_text())
        nodes = cmds.loadRigMarkers(file=path, namespace="skel")
        self.assertEqual([node.split("|")[-1] for node in nodes], ["skel:ball_00_L_MRK", "skel:heel_00_L_MRK"])
        self.assertWorldTranslation("skel:ball_00_L_MRK", (0, 10, -8.7))
        self.assertWorldTranslation("skel:heel_00_L_MRK", (0, -9.5, -1.2))
        saved = cmds.saveRigMarkers(*nodes, file=path.replace("doc_markers", "doc_markers_saved"))
        self.assertEqual(json.loads(markers_doc_file_text())["markersHash"], saved)


MODULES_DOC = os.path.join(config.REPO_DIR, "docs", "modules.md")


def modules_doc_foot_module():
    """The first ```json block under '## ReverseFoot' in docs/modules.md: the foot's template entry."""
    with open(MODULES_DOC, encoding="utf-8") as handle:
        section = handle.read().split("## ReverseFoot", 1)[1]
    match = re.search(r"```json\s*\n(.*?)```", section, re.S)
    if not match:
        raise AssertionError("docs/modules.md '## ReverseFoot' has no ```json block")
    return json.loads(match.group(1))


class ReverseFootDocExample(RigTestCase):
    """The ReverseFoot entry in docs/modules.md builds on the TwoBoneIk it names, with the markers it selects, and a roll of 20 puts the
    arm's hand where the pose case ball_regime_roll_20 works it out: 20 about the toe pivot (4, 3.3, 1.8), so (4, 4.573421, 0.347967)."""

    def test_foot_module_example_builds_and_rolls(self):
        template = fixtures.load_template("reverse_foot")
        template["rigModules"][1] = modules_doc_foot_module()
        joints = self.make_skeleton("reverse_foot")
        self.build(template, joints, markers="reverse_foot", label="doc_reverse_foot")
        cmds.setAttr(rig_name("armIK_00_L_CTRL.footRoll"), 20)
        self.assertWorldTranslation(rig_name("hand_00_L_JNT"), [4.0, 4.573421, 0.347967], 1e-4)


POSE_SOLVER_DOC = os.path.join(config.REPO_DIR, "docs", "pose-solver.md")

# The page's modules (armFk, spine, deltoidHelper) are not in layout_rig, so its ids are swapped for ones that are.
POSE_SOLVER_ID_SWAPS = {
    "armFk_00_L_MOD.start": "fkchain_01_M_MOD.start",
    "spine_00_M_MOD.end": "layout_00_M_MOD.end",
    "deltoidHelper_00_L_MOD.start": "fkchain_02_L_MOD.start",
}


def pose_solver_doc_block(heading, fence):
    """The first block of the given fence (json or python) under a heading in docs/pose-solver.md."""
    with open(POSE_SOLVER_DOC, encoding="utf-8") as handle:
        text = handle.read()
    section = text.split(heading, 1)[1]
    match = re.search(r"```" + fence + r"\s*\n(.*?)```", section, re.S)
    if not match:
        raise AssertionError("docs/pose-solver.md '%s' has no ```%s block" % (heading, fence))
    return match.group(1)


def swap_pose_solver_ids(text):
    for old, new in POSE_SOLVER_ID_SWAPS.items():
        text = text.replace(old, new)
    return text


class PoseSolverDocExamples(RigTestCase):
    """docs/pose-solver.md: the poseSolvers example builds, its commands run, and the pose file example loads."""

    SOLVER = rig_name("shoulderFix_00_L_CON")

    def build_example(self):
        entries = json.loads("{" + swap_pose_solver_ids(pose_solver_doc_block("## Example", "json")) + "}")["poseSolvers"]
        for entry in entries:
            entry.pop("poseFile", None)   # the example's file is not in the test's asset folder
        template = fixtures.apply_edits(fixtures.load_template("layout_rig"), [{"set": "/poseSolvers", "value": entries}])
        self.build(template, self.make_skeleton("layout_rig"), label="doc_pose_solver")

    def test_the_template_example_builds_a_solver_and_a_fixup(self):
        self.build_example()
        self.assertEqual(len(cmds.ls(self.SOLVER, type="rigPoseSolver")), 1)
        self.assertEqual(len(cmds.ls(type="rigFixup")), 1)

    def test_the_command_example_runs_as_written(self):
        self.build_example()
        saved = os.path.join(config.WORK_DIR, "shoulder.rigposes.json").replace("\\", "/")
        code = pose_solver_doc_block("## Example", "python")
        code = code.replace("hero_body:shoulderFix_00_L_CON", self.SOLVER).replace("C:/assets/hero/poses/shoulder.rigposes.json", saved)
        namespace = {}
        for line in code.splitlines():
            if "capture=True" in line:
                cmds.setAttr(rig_name("fkchain1_00_M_CTRL.rotateZ"), 90)   # a capture is refused while every driver is at rest
            exec(line, namespace)
        self.assertTrue(os.path.isfile(saved))
        with open(saved, encoding="utf-8") as handle:
            self.assertEqual([p["name"] for p in json.load(handle)["poses"]], ["raise90"])

    @staticmethod
    def commands_doc_python(heading):
        """The first python block under a heading of docs/commands.md, with the page's ids swapped for layout_rig's."""
        with open(os.path.join(config.REPO_DIR, "docs", "commands.md"), encoding="utf-8") as handle:
            section = handle.read().split("\n## " + heading + "\n", 1)[1]
        code = re.search(r"```python\s*\n(.*?)```", section, re.S).group(1)
        # layout_rig has two child plugs with a control (the two targets) and one driver that depends on neither
        # (layout_00_M_MOD.end), so the page's two drivers become that one.
        code = re.sub(r"drivers=json\.dumps\(\[.*?\]\),", 'drivers=json.dumps([{"source": "layout_00_M_MOD.end"}]),', code, flags=re.S)
        swaps = {"deltoidHelper_00_L_MOD.start": "fkchain_02_L_MOD.start", "elbowHelper_00_L_MOD.start": "fkchain_01_M_MOD.start"}
        for old, new in swaps.items():
            code = code.replace(old, new)
        return code.replace("hero_body:shoulderFix_00_L_CON", PoseSolverDocExamples.SOLVER)

    def test_the_edit_and_delete_examples_run_as_written(self):
        self.build_example()
        namespace = {"cmds": cmds}
        exec(self.commands_doc_python("editRigPoseSolver"), namespace)
        report = namespace["report"]
        self.assertEqual(sorted(report), ["droppedDrivers", "droppedTargets", "name", "recapture", "warnings"])
        self.assertEqual(report["name"], "shoulderFix_00_L_CON")
        self.assertEqual(len(cmds.ls(type="rigFixup")), 2)   # one fixup for each of the two targets
        exec(self.commands_doc_python("deleteRigPoseSolver"), namespace)
        self.assertEqual(cmds.ls(type="rigPoseSolver"), [])
        self.assertEqual(cmds.ls(type="rigFixup"), [])

    def test_the_authoring_example_runs_as_written(self):
        self.build_example()
        saved = os.path.join(config.WORK_DIR, "authored.rigposes.json").replace("\\", "/")
        code = pose_solver_doc_block("## Authoring", "python")
        code = code.replace("hero_body:shoulderFix_00_L_CON", self.SOLVER).replace('namespace="hero_body"', "namespace=config.RIG_NAMESPACE")
        code = code.replace("C:/assets/hero/poses/shoulder.rigposes.json", saved)
        namespace = {"cmds": cmds, "config": config}
        captures = 0
        for line in code.splitlines():
            if "# pose the arm" in line:
                cmds.setAttr(rig_name("fkchain1_00_M_CTRL.rotateZ"), 90)   # a capture is refused while every driver is at rest
            elif "# move the deltoid's ghost" in line:
                ghosts = [n for n in cmds.ls(type="rigControlNode") if cmds.attributeQuery("rigPoseGhost", node=n, exists=True)]
                self.assertEqual(len(ghosts), 1)
                cmds.setAttr(ghosts[0] + ".translateY", 0.5)
            elif line.strip() and not line.startswith("#"):
                captures += "capture=True" in line
                exec(line, namespace)
        self.assertEqual(captures, 2)
        with open(saved, encoding="utf-8") as handle:
            pose = json.load(handle)["poses"][0]
        self.assertEqual(pose["name"], "raise90")
        self.assertAlmostEqual(pose["fixups"]["fkchain_02_L_MOD.start"]["translate"][1], 0.5, places=3)

    def test_the_pose_file_example_loads(self):
        self.build_example()
        path = os.path.join(config.WORK_DIR, "doc_poses.rigposes.json").replace("\\", "/")
        with open(path, "w", encoding="utf-8") as handle:
            handle.write(swap_pose_solver_ids(pose_solver_doc_block("## The pose file", "json")))
        self.assertIn(cmds.loadRigSolverPoses(self.SOLVER, file=path), ("ok", "idMismatch"))   # the example's idHash is not this rig's
        poses = json.loads(cmds.getRigPoseSolver(self.SOLVER))["poses"]["poses"]
        self.assertEqual([p["name"] for p in poses], ["raise90", "forward90", "raiseForward"])


REMAP_DOC = os.path.join(config.REPO_DIR, "docs", "remap.md")


def remap_doc_block(fence):
    """The first block of the given fence (json or python) under '## Example' in docs/remap.md."""
    with open(REMAP_DOC, encoding="utf-8") as handle:
        text = handle.read()
    section = text.split("## Example", 1)[1]
    match = re.search(r"```" + fence + r"\s*\n(.*?)```", section, re.S)
    if not match:
        raise AssertionError("docs/remap.md '## Example' has no ```%s block" % fence)
    return match.group(1)


class RemapDocExample(RigTestCase):
    """docs/remap.md: the remaps example builds on the remap_basic skeleton, and its commands give the numbers it quotes."""

    REMAP = rig_name("lidRemap_00_M_CON")

    def build_example(self):
        remaps = json.loads("{" + remap_doc_block("json") + "}")["remaps"]
        template = fixtures.apply_edits(fixtures.load_template("remap_basic"), [{"set": "/remaps", "value": remaps}])
        self.build(template, self.make_skeleton("fk_pushout"), label="doc_remap")

    def test_the_template_example_builds_a_remap_with_two_channels(self):
        self.build_example()
        self.assertEqual(len(cmds.ls(self.REMAP, type="rigRemap")), 1)
        self.assertEqual([c["name"] for c in json.loads(cmds.getRigRemap(self.REMAP))], ["blink", "drive"])

    def test_the_python_example_gives_the_numbers_it_quotes(self):
        self.build_example()
        code = remap_doc_block("python").replace("hero_body:lidRemap_00_M_CON", self.REMAP)
        code = code.replace("hero_body:a_00_M_CTRL", rig_name("a_00_M_CTRL"))
        printed = []
        namespace = {"print": lambda value: printed.append(value)}
        exec(code, namespace)
        self.assertAlmostEqual(printed[0], 5.0, places=5)
        self.assertEqual(printed[1], [[0.0, 0.0], [0.5, 0.2], [1.0, 1.0]])
