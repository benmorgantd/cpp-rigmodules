"""Scheduling in the evaluation manager: every plugin node that computes is scheduled Parallel, and evaluating in parallel gives
the same joints as the plain DG.

Maya's default for a plugin node is Serial, which fuses directly connected Serial nodes into one group that runs on one thread.
A node type returns kParallel from schedulingType() only if its compute() touches nothing but its own data block (D105).
"""
import json

from maya import cmds

from rigtest.case import RigTestCase

# (template, skeleton) pairs that between them put every computing node type in a scene. mirror_arms has constraints,
# pose_solver_mirror a pose solver and fixups, remap_basic a remap.
CASES = [
    ("fkchain_three", "fk_three", None),
    ("fk_hierarchy", "fk_hierarchy", None),
    ("aim_basic", "aim_basic", None),
    ("twoboneik_basic", "twoboneik_basic", None),
    ("ribbon_basic", "ribbon_basic", None),
    ("single_joint", "single_joint_bare", None),
    ("reverse_foot", "reverse_foot", "reverse_foot"),
    ("mirror_arms", "mirror_arms", None),
    ("pose_solver_mirror", "mirror_arms", None),
    ("remap_basic", "fk_pushout", None),
]

# Node types that compute and are scheduled Parallel. layoutModule is a module like the rest.
PARALLEL_TYPES = [
    "fkChainModule", "fkHierarchyModule", "layoutModule", "aimModule", "twoBoneIkModule", "ribbonModule", "singleJointModule",
    "reverseFootModule", "rigConstraint", "rigPoseSolver", "rigFixup", "rigRemap",
]

# Left at the default on purpose: they compute nothing (rigRootModule, lookRoot, rigDraw) or compute only while a guide is being
# authored, with allocations and a connection query (rigGuide), so Parallel buys nothing.
SERIAL_TYPES = ["rigRootModule", "lookRoot", "rigDraw", "rigGuide"]
# Registered, no rig control uses it since D104, and left at the default on purpose: its postEvaluation threading was never confirmed.
UNSCHEDULED_TYPES = ["rigControlNode"]


def _controls():
    return [n for n in cmds.ls(type="transform") if cmds.attributeQuery("controlMarkup", node=n, exists=True)]


def _scheduling():
    """Builds the evaluation graph (it stays empty until something animated has evaluated) and returns the dbpeek scheduling
    lists, {"Parallel": [node names], "Serial": [...], ...}."""
    # Every settable channel, so a remap or a solver that reads a translate is downstream of an animated plug too.
    for control in _controls():
        for channel in ("rotateX", "rotateY", "rotateZ", "translateX", "translateY", "translateZ"):
            if cmds.getAttr("%s.%s" % (control, channel), settable=True):
                cmds.setKeyframe(control, attribute=channel, time=1, value=0)
                cmds.setKeyframe(control, attribute=channel, time=10, value=30)
    for frame in (1, 2, 3, 4):
        cmds.currentTime(frame)
        cmds.flushIdleQueue()
    dump = json.loads(cmds.dbpeek(operation="graph", evaluationGraph=True, argument="scheduling"))
    return dump["scheduling"]["scheduling"]


class Scheduling(RigTestCase):

    def setUp(self):
        super().setUp()
        mode = cmds.evaluationManager(query=True, mode=True)[0]
        self.addCleanup(cmds.evaluationManager, mode=mode)
        cmds.evaluationManager(mode="parallel")

    def test_every_computing_node_type_is_parallel_and_the_rest_keep_the_default(self):
        seen = set()
        for template, skeleton, markers in CASES:
            with self.subTest(template=template):
                cmds.file(new=True, force=True)
                self.build_standard(template, skeleton, markers=markers)
                lists = _scheduling()
                parallel = {name.lstrip(":") for name in lists["Parallel"]}
                serial = {name.lstrip(":") for name in lists["Serial"]}
                self.assertEqual(lists["GloballySerial"], [])
                self.assertEqual(lists["Untrusted"], [])
                for node_type in PARALLEL_TYPES:
                    for node in cmds.ls(type=node_type, long=False):
                        seen.add(node_type)
                        self.assertIn(node.lstrip(":"), parallel, "%s (%s) is not scheduled Parallel" % (node, node_type))
                        self.assertNotIn(node.lstrip(":"), serial)
        self.assertEqual(sorted(set(PARALLEL_TYPES) - seen), [], "no case put these node types in a scene")

    def test_the_serial_types_are_the_ones_left_on_purpose(self):
        """A new plugin node type is Serial until it returns kParallel: it must be put in one of the two lists."""
        registered = {t for t in cmds.allNodeTypes() if t in PARALLEL_TYPES + SERIAL_TYPES}
        self.assertEqual(sorted(registered), sorted(PARALLEL_TYPES + SERIAL_TYPES))
        plugin_types = set(cmds.pluginInfo("RigModules", query=True, dependNode=True))
        known = set(PARALLEL_TYPES + SERIAL_TYPES + UNSCHEDULED_TYPES)
        self.assertEqual(sorted(plugin_types - known), [], "decide Parallel or Serial for a new node type, and add it to a list")


class ParallelMatchesSerial(RigTestCase):
    """The same pose, evaluated by the plain DG and by the parallel evaluation manager, gives the same joints. Repeated, so a
    race between nodes that now run together shows up as a mismatch on some pass."""

    PASSES = 12

    def _pose(self, controls, step):
        for index, control in enumerate(controls):
            for channel, axis in enumerate("XYZ"):
                for plug, value in (("rotate%s" % axis, (step * 7 + index * 3 + channel * 11) % 60 - 30),
                                    ("translate%s" % axis, ((step + index + channel) % 5 - 2) * 0.1)):
                    if cmds.getAttr("%s.%s" % (control, plug), settable=True):
                        cmds.setAttr("%s.%s" % (control, plug), value)

    def _joint_worlds(self, joints):
        cmds.dgdirty(allPlugs=True)
        return [cmds.xform(joint, query=True, worldSpace=True, matrix=True) for joint in joints]

    def test_poses_match_in_both_modes(self):
        mode = cmds.evaluationManager(query=True, mode=True)[0]
        self.addCleanup(cmds.evaluationManager, mode=mode)
        for template, skeleton, markers in CASES:
            with self.subTest(template=template):
                cmds.file(new=True, force=True)
                self.build_standard(template, skeleton, markers=markers)
                controls = _controls()
                joints = cmds.ls(type="joint")
                for step in range(self.PASSES):
                    self._pose(controls, step)
                    cmds.evaluationManager(mode="off")
                    want = self._joint_worlds(joints)
                    cmds.evaluationManager(mode="parallel")
                    cmds.currentTime(step + 1)
                    got = self._joint_worlds(joints)
                    for joint, a, b in zip(joints, want, got):
                        for x, y in zip(a, b):
                            self.assertAlmostEqual(x, y, places=5, msg="%s differs on pass %d" % (joint, step))
