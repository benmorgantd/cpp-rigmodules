"""rigmodules.mocap: the CMU reader, the resample and the retarget onto a rig's skeleton. Plain Python: no scene.

The reader is checked against the world matrices of the Maya skeleton the author's import script builds
(fixtures/mocap/walk1_oracle.json, made by tools/mocap/make_oracle.py), and the retarget by hand-worked bones and by
the rules it states: the bind pose match turns every rig bone onto the source's, and a source at rest gives the bind
pose.
"""
import json
import math
import os
import unittest

import rigmodules.mocap
import rigmodules.mocap.asfamc
import rigmodules.mocap.retarget
import rigmodules.mocap.rotations
import rigmodules.mocap.sourcemotion
import rigmodules.mocap.target
from rigtest import config

MOCAP = os.path.join(config.FIXTURES_DIR, "mocap")
ASF = os.path.join(MOCAP, "skeleton1.asf")
WALK = os.path.join(MOCAP, "walk1.amc")
JOG = os.path.join(MOCAP, "run_jog1.amc")
SOLOMON = os.path.join(MOCAP, "solomon_skeleton.json")
ORACLE = os.path.join(MOCAP, "walk1_oracle.json")

CM_PER_UNIT = 2.54 / 0.45


def rotation_z(degrees):
    half = math.radians(degrees) / 2.0
    return (0.0, 0.0, math.sin(half), math.cos(half))


def angle_between(a, b):
    """The angle in degrees between two rotations."""
    return math.degrees(2.0 * math.acos(min(1.0, abs(rigmodules.mocap.rotations.quaternion_dot(a, b)))))


class Rotations(unittest.TestCase):

    def test_between_turns_one_direction_onto_another(self):
        for a, b in [((1, 0, 0), (0, 1, 0)), ((0, 0, 1), (1, 1, 0)), ((1, 2, 3), (-3, 1, 0.5)), ((1, 0, 0), (-1, 0, 0))]:
            turned = rigmodules.mocap.rotations.quaternion_rotate(rigmodules.mocap.rotations.quaternion_between(a, b), rigmodules.mocap.rotations.vector_normalize(a))
            for component, wanted in zip(turned, rigmodules.mocap.rotations.vector_normalize(b)):
                self.assertAlmostEqual(component, wanted, places=6)

    def test_between_is_the_identity_for_a_zero_vector(self):
        self.assertEqual(rigmodules.mocap.rotations.quaternion_between((0, 0, 0), (1, 0, 0)), rigmodules.mocap.rotations.IDENTITY_QUATERNION)

    def test_share_is_a_fraction_of_the_turn(self):
        self.assertAlmostEqual(angle_between(rigmodules.mocap.rotations.quaternion_share(rotation_z(90), 0.5), rotation_z(45)), 0.0, places=6)
        self.assertAlmostEqual(angle_between(rigmodules.mocap.rotations.quaternion_share(rotation_z(90), 1.0), rotation_z(90)), 0.0, places=6)

    def test_euler_turns_about_the_first_axis_first(self):
        # Rx(90) then Rz(90) sends y to z to z: (0, 1, 0) -> (0, 0, 1) -> (0, 0, 1).
        matrix = rigmodules.mocap.rotations.euler_matrix({"x": math.pi / 2, "z": math.pi / 2}, "xyz")
        for component, wanted in zip(rigmodules.mocap.rotations.matrix_rotate(matrix, (0.0, 1.0, 0.0)), (0.0, 0.0, 1.0)):
            self.assertAlmostEqual(component, wanted, places=9)
        # Rz(90) then Rx(90) sends y to -x to -x.
        matrix = rigmodules.mocap.rotations.euler_matrix({"x": math.pi / 2, "z": math.pi / 2}, "zx")
        for component, wanted in zip(rigmodules.mocap.rotations.matrix_rotate(matrix, (0.0, 1.0, 0.0)), (-1.0, 0.0, 0.0)):
            self.assertAlmostEqual(component, wanted, places=9)

    def test_matrix_and_quaternion_round_trip(self):
        for angles in [(10, 20, 30), (170, -20, 95), (-179, 89, 0.5)]:
            matrix = rigmodules.mocap.rotations.euler_matrix({axis: math.radians(a) for axis, a in zip("xyz", angles)}, "xyz")
            back = rigmodules.mocap.rotations.quaternion_to_matrix(rigmodules.mocap.rotations.matrix_to_quaternion(matrix))
            for row in range(3):
                for column in range(3):
                    self.assertAlmostEqual(back[row][column], matrix[row][column], places=9)


class ReadCmu(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.motion = rigmodules.mocap.asfamc.read_cmu(ASF, WALK)

    def test_the_skeleton_and_the_frames(self):
        motion = self.motion
        self.assertEqual(len(motion.joints), 31)  # root and 30 bones
        self.assertEqual(motion.joints[0].name, "root")
        self.assertEqual(motion.frame_count, 343)
        self.assertEqual(motion.frame_rate, 120.0)
        self.assertTrue(all(joint.parent is None or joint.parent < index for index, joint in enumerate(motion.joints)))

    def test_a_joint_sits_at_the_tip_of_its_parents_bone(self):
        positions, _ = self.motion.get_rest_world()
        for index, joint in enumerate(self.motion.joints):
            if joint.parent in (None, 0):
                continue
            parent = self.motion.joints[joint.parent]
            for axis in range(3):
                self.assertAlmostEqual(positions[index][axis], positions[joint.parent][axis] + parent.bone[axis], places=6)

    def test_lengths_are_centimeters(self):
        # The right leg is the lowest point: its bones' drops from the ASF, in ASF units (direction y * length).
        drop = (0.756381 * 2.37265 + 0.939693 * 7.43386 + 0.939693 * 7.50908 + 0.187661 * 2.41173)
        self.assertAlmostEqual(self.motion.get_ground_height(), drop * CM_PER_UNIT, delta=0.05)

    def test_root_translation_is_in_centimeters(self):
        # frame 1 of walk1.amc: root 10.4194 16.7048 -30.1003
        x, y, z = self.motion.root_translations[0]
        self.assertAlmostEqual(x, 10.4194 * CM_PER_UNIT, places=3)
        self.assertAlmostEqual(y, 16.7048 * CM_PER_UNIT, places=3)
        self.assertAlmostEqual(z, -30.1003 * CM_PER_UNIT, places=3)

    def test_rotations_are_unit_and_continuous(self):
        for frame in range(self.motion.frame_count):
            for rotation in self.motion.rotations[frame]:
                self.assertAlmostEqual(sum(component * component for component in rotation), 1.0, places=9)
        for frame in range(1, self.motion.frame_count):
            for joint in range(len(self.motion.joints)):
                self.assertGreaterEqual(
                    rigmodules.mocap.rotations.quaternion_dot(self.motion.rotations[frame][joint], self.motion.rotations[frame - 1][joint]), 0.0)

    def test_matches_the_maya_skeleton(self):
        """Every joint's world matrix on six frames equals the one Maya made from the same files."""
        with open(ORACLE, encoding="utf-8") as handle:
            oracle = json.load(handle)
        self.assertGreaterEqual(len(oracle["frames"]), 5)
        for frame_text, joints in oracle["frames"].items():
            frame = int(frame_text) - 1
            positions, orientations = rigmodules.mocap.sourcemotion.get_world(
                self.motion.joints, self.motion.rotations[frame], self.motion.root_translations[frame])
            for index, joint in enumerate(self.motion.joints):
                matrix = joints[joint.name]
                for axis in range(3):
                    self.assertAlmostEqual(
                        positions[index][axis] / CM_PER_UNIT, matrix[12 + axis], delta=2e-4,
                        msg=f"{joint.name} position on frame {frame_text}")
                rotation = rigmodules.mocap.rotations.quaternion_to_matrix(orientations[index])
                for row in range(3):
                    for column in range(3):
                        # Maya's matrix holds the axes as rows, ours as columns.
                        self.assertAlmostEqual(
                            rotation[row][column], matrix[column * 4 + row], delta=2e-5,
                            msg=f"{joint.name} rotation on frame {frame_text}")

    def test_a_missing_file(self):
        with self.assertRaises(FileNotFoundError):
            rigmodules.mocap.asfamc.read_cmu(os.path.join(MOCAP, "none.asf"), WALK)

    def test_an_amc_with_no_frames(self):
        path = os.path.join(config.WORK_DIR, "empty.amc")
        with open(path, "w", encoding="utf-8") as handle:
            handle.write(":FULLY-SPECIFIED\n:DEGREES\n")
        with self.assertRaisesRegex(ValueError, "has no frames"):
            rigmodules.mocap.asfamc.read_cmu(ASF, path)


class Resample(unittest.TestCase):

    def make_motion(self):
        joints = [rigmodules.mocap.sourcemotion.SourceJoint("root", None, (0.0, 0.0, 0.0), rigmodules.mocap.rotations.IDENTITY_QUATERNION, (0.0, 0.0, 0.0))]
        frames = [[rotation_z(degrees)] for degrees in (0, 90, 180)]
        return rigmodules.mocap.sourcemotion.SourceMotion(joints, 4.0, frames, [(0.0, 0.0, 0.0), (4.0, 0.0, 0.0), (4.0, 8.0, 0.0)])

    def test_frames_between_are_interpolated(self):
        resampled = rigmodules.mocap.sourcemotion.resample(self.make_motion(), 8.0)
        self.assertEqual(resampled.frame_count, 5)
        self.assertEqual(resampled.frame_rate, 8.0)
        for frame, degrees in enumerate((0, 45, 90, 135, 180)):
            self.assertAlmostEqual(angle_between(resampled.rotations[frame][0], rotation_z(degrees)), 0.0, places=5)
        self.assertEqual(resampled.root_translations[1], (2.0, 0.0, 0.0))
        self.assertEqual(resampled.root_translations[3], (4.0, 4.0, 0.0))

    def test_a_slower_rate_keeps_the_first_frame_and_stays_inside_the_take(self):
        resampled = rigmodules.mocap.sourcemotion.resample(self.make_motion(), 2.0)
        self.assertEqual(resampled.frame_count, 2)
        self.assertAlmostEqual(angle_between(resampled.rotations[1][0], rotation_z(180)), 0.0, places=5)

    def test_walk_at_30_frames(self):
        walk = rigmodules.mocap.asfamc.read_cmu(ASF, WALK)
        resampled = rigmodules.mocap.sourcemotion.resample(walk, 30.0)
        self.assertEqual(resampled.frame_count, 86)  # 342 frames of 1/120 s is 2.85 s
        self.assertEqual(resampled.root_translations[0], walk.root_translations[0])

    def test_a_rate_of_zero(self):
        with self.assertRaisesRegex(ValueError, "above 0"):
            rigmodules.mocap.sourcemotion.resample(self.make_motion(), 0.0)


# ---- a hand-made source and rig ---------------------------------------------------------------


def make_source(rest_a=rotation_z(0)):
    """A root and a two bone arm along +x (a T-pose): `a` at the root, 10 long, `b` 10 further on."""
    joints = [
        rigmodules.mocap.sourcemotion.SourceJoint("root", None, (0.0, 0.0, 0.0), rigmodules.mocap.rotations.IDENTITY_QUATERNION, (0.0, 0.0, 0.0)),
        rigmodules.mocap.sourcemotion.SourceJoint("a", 0, (0.0, 0.0, 0.0), rest_a, (10.0, 0.0, 0.0)),
        rigmodules.mocap.sourcemotion.SourceJoint("b", 1, (10.0, 0.0, 0.0), rigmodules.mocap.rotations.IDENTITY_QUATERNION, (10.0, 0.0, 0.0)),
    ]
    return joints


def make_rig():
    """Root at height 100 and an arm in an A-pose: 45 degrees down, 7.07 and 14.14 long, other bone lengths."""
    def joint(name, usage, parent, translate):
        return rigmodules.mocap.target.TargetJoint(
            name, ("Center", usage), True, True, parent, translate, rigmodules.mocap.rotations.IDENTITY_QUATERNION, (1.0, 1.0, 1.0))

    return rigmodules.mocap.target.TargetSkeleton([
        joint("root_JNT", "root_00", None, (0.0, 100.0, 0.0)),
        joint("arm_JNT", "arm_00", 0, (0.0, 0.0, 0.0)),
        joint("forearm_JNT", "forearm_00", 1, (5.0, -5.0, 0.0)),
        joint("hand_JNT", "hand_00", 2, (10.0, -10.0, 0.0)),
    ])


def make_map():
    return rigmodules.mocap.retarget.RetargetMap("hand made", [
        rigmodules.mocap.retarget.MappedJoint("root", ("Center", "root_00"), 1.0, None),
        rigmodules.mocap.retarget.MappedJoint("a", ("Center", "arm_00"), 1.0, ("Center", "forearm_00")),
        rigmodules.mocap.retarget.MappedJoint("b", ("Center", "forearm_00"), 1.0, ("Center", "hand_00")),
    ])


def get_world_positions(clip, frame):
    """The joints' world positions of one pose of a clip, by forward kinematics."""
    parents = []
    for joint in clip["joints"]:
        parent_path = joint["path"].rpartition("/")[0]
        parents.append(None if not parent_path else [j["path"] for j in clip["joints"]].index(parent_path))
    positions, orientations = [], []
    for index, transform in enumerate(clip["poses"][frame]):
        rotation = tuple(transform["rotate"])
        translate = tuple(transform["translate"])
        if parents[index] is None:
            positions.append(translate)
            orientations.append(rotation)
            continue
        offset = rigmodules.mocap.rotations.quaternion_rotate(orientations[parents[index]], translate)
        parent = positions[parents[index]]
        positions.append((parent[0] + offset[0], parent[1] + offset[1], parent[2] + offset[2]))
        orientations.append(rigmodules.mocap.rotations.quaternion_multiply(orientations[parents[index]], rotation))
    return positions


class RetargetHandMade(unittest.TestCase):

    def make_motion(self, a_degrees=(0, 90)):
        joints = make_source()
        frames = [[rigmodules.mocap.rotations.IDENTITY_QUATERNION, rotation_z(degrees), rigmodules.mocap.rotations.IDENTITY_QUATERNION] for degrees in a_degrees]
        return rigmodules.mocap.sourcemotion.SourceMotion(joints, 30.0, frames, [(0.0, 0.0, 0.0), (10.0, 0.0, 0.0)][:len(a_degrees)])

    def test_the_bind_pose_turns_the_rigs_bones_onto_the_sources(self):
        motion, rig, retarget_map = self.make_motion(), make_rig(), make_map()
        profile = rigmodules.mocap.retarget.build_profile(motion, rig, retarget_map)
        clip = rigmodules.mocap.retarget.get_bind_pose_clip(rig, retarget_map, profile, include_unmapped=True)
        positions = get_world_positions(clip, 0)
        # The A-pose arm lies along +x like the source's, and each bone keeps the rig's own length.
        self.assertAlmostEqual(angle_between(profile.match[("Center", "arm_00")], rotation_z(45)), 0.0, places=5)
        self.assertEqual(positions[0], (0.0, 100.0, 0.0))
        expected_forearm = math.hypot(5.0, 5.0)
        for axis, wanted in enumerate((expected_forearm, 100.0, 0.0)):
            self.assertAlmostEqual(positions[2][axis], wanted, places=6)
        for axis, wanted in enumerate((expected_forearm * 3.0, 100.0, 0.0)):
            self.assertAlmostEqual(positions[3][axis], wanted, places=6)

    def test_the_motion_turns_the_matched_bones_in_world_axes(self):
        motion, rig, retarget_map = self.make_motion(), make_rig(), make_map()
        profile = rigmodules.mocap.retarget.build_profile(motion, rig, retarget_map)
        clip = rigmodules.mocap.retarget.retarget(motion, rig, retarget_map, profile, include_unmapped=True)
        self.assertEqual(clip["frameRate"], 30.0)
        self.assertEqual(len(clip["poses"]), 2)
        # Frame 0: the source is at rest, so the arm is the bind pose.
        def about_root(positions):
            return [tuple(position[axis] - positions[0][axis] for axis in range(3)) for position in positions]

        bind = about_root(get_world_positions(rigmodules.mocap.retarget.get_bind_pose_clip(rig, retarget_map, profile, include_unmapped=True), 0))
        for position, wanted in zip(about_root(get_world_positions(clip, 0)), bind):
            for axis in range(3):
                self.assertAlmostEqual(position[axis], wanted[axis], places=9)
        # Frame 1: `a` turns 90 degrees about z in the world, so the whole arm points up, lengths kept.
        positions = about_root(get_world_positions(clip, 1))
        length = math.hypot(5.0, 5.0)
        for axis, wanted in enumerate((0.0, length, 0.0)):
            self.assertAlmostEqual(positions[2][axis], wanted, places=6)
        for axis, wanted in enumerate((0.0, length * 3.0, 0.0)):
            self.assertAlmostEqual(positions[3][axis], wanted, places=6)

    def test_the_root_travels_by_the_scale(self):
        motion, rig, retarget_map = self.make_motion(), make_rig(), make_map()
        profile = rigmodules.mocap.retarget.build_profile(motion, rig, retarget_map, scale=0.5)
        clip = rigmodules.mocap.retarget.retarget(motion, rig, retarget_map, profile, include_unmapped=True)
        self.assertEqual(clip["poses"][1][0]["translate"], [5.0, 0.0, 0.0])
        # Only the root travels: every other joint keeps the rig's own local translation.
        self.assertEqual(clip["poses"][1][2]["translate"], [5.0, -5.0, 0.0])
        self.assertEqual(clip["poses"][1][3]["translate"], [10.0, -10.0, 0.0])

    def test_joints_the_map_leaves_out_are_not_in_the_clip(self):
        motion, rig, retarget_map = self.make_motion(), make_rig(), make_map()
        profile = rigmodules.mocap.retarget.build_profile(motion, rig, retarget_map)
        clip = rigmodules.mocap.retarget.retarget(motion, rig, retarget_map, profile, include_unmapped=False)
        self.assertEqual([joint["path"] for joint in clip["joints"]], ["root_JNT", "root_JNT/arm_JNT", "root_JNT/arm_JNT/forearm_JNT"])
        self.assertEqual(len(rigmodules.mocap.retarget.retarget(motion, rig, retarget_map, profile)["joints"]), 4)

    def test_a_joint_left_out_between_two_is_composed_into_the_lower_one(self):
        motion, rig = self.make_motion(), make_rig()
        retarget_map = rigmodules.mocap.retarget.RetargetMap("skip", [
            rigmodules.mocap.retarget.MappedJoint("root", ("Center", "root_00"), 1.0, None),
            rigmodules.mocap.retarget.MappedJoint("b", ("Center", "forearm_00"), 1.0, ("Center", "hand_00")),
        ])
        profile = rigmodules.mocap.retarget.build_profile(motion, rig, retarget_map)
        full = rigmodules.mocap.retarget.retarget(motion, rig, retarget_map, profile, include_unmapped=True)
        short = rigmodules.mocap.retarget.retarget(motion, rig, retarget_map, profile, include_unmapped=False)
        self.assertEqual([joint["path"] for joint in short["joints"]], ["root_JNT", "root_JNT/forearm_JNT"])
        for frame in (0, 1):
            for axis in range(3):
                self.assertAlmostEqual(
                    get_world_positions(short, frame)[1][axis], get_world_positions(full, frame)[2][axis], places=9)
        # The rest is composed the same way: the forearm sits where the arm's and its own rest translations put it.
        self.assertEqual(short["joints"][1]["rest"]["translate"], [5.0, -5.0, 0.0])

    def test_the_scale_is_the_ratio_of_the_heights(self):
        joints = make_source()
        joints[1] = rigmodules.mocap.sourcemotion.SourceJoint("a", 0, (0.0, -50.0, 0.0), rigmodules.mocap.rotations.IDENTITY_QUATERNION, (10.0, 0.0, 0.0))
        motion = rigmodules.mocap.sourcemotion.SourceMotion(joints, 30.0, [[rigmodules.mocap.rotations.IDENTITY_QUATERNION] * 3], [(0.0, 0.0, 0.0)])
        rig = make_rig()
        # The rig's root is 15 above its lowest joint (the hand, at 85), the source's 50 above its (a, at -50).
        self.assertAlmostEqual(rigmodules.mocap.retarget.build_profile(motion, rig, make_map()).scale, 0.3, places=9)

    def test_the_alignment_carries_the_sources_axes_to_the_rigs(self):
        # A source whose arm lies along +y (a Z-up capture turned to Y-up) with the alignment that turns y onto x.
        joints = make_source()
        joints[1] = rigmodules.mocap.sourcemotion.SourceJoint("a", 0, (0.0, 0.0, 0.0), rigmodules.mocap.rotations.IDENTITY_QUATERNION, (0.0, 10.0, 0.0))
        joints[2] = rigmodules.mocap.sourcemotion.SourceJoint("b", 1, (0.0, 10.0, 0.0), rigmodules.mocap.rotations.IDENTITY_QUATERNION, (0.0, 10.0, 0.0))
        motion = rigmodules.mocap.sourcemotion.SourceMotion(
            joints, 30.0, [[rigmodules.mocap.rotations.IDENTITY_QUATERNION] * 3], [(0.0, 0.0, 0.0)])
        alignment = rotation_z(-90)
        rig, retarget_map = make_rig(), make_map()
        profile = rigmodules.mocap.retarget.build_profile(motion, rig, retarget_map, alignment=alignment)
        positions = get_world_positions(rigmodules.mocap.retarget.get_bind_pose_clip(rig, retarget_map, profile, include_unmapped=True), 0)
        self.assertAlmostEqual(positions[3][1], 100.0, places=6)
        self.assertGreater(positions[3][0], 0.0)

    def test_a_share_turns_a_fraction(self):
        motion, rig = self.make_motion(), make_rig()
        retarget_map = rigmodules.mocap.retarget.RetargetMap("shares", [
            rigmodules.mocap.retarget.MappedJoint("root", ("Center", "root_00"), 1.0, None),
            rigmodules.mocap.retarget.MappedJoint("a", ("Center", "arm_00"), 1.0, ("Center", "forearm_00")),
            rigmodules.mocap.retarget.MappedJoint("a", ("Center", "forearm_00"), 0.5, ("Center", "hand_00")),
        ])
        profile = rigmodules.mocap.retarget.build_profile(motion, rig, retarget_map)
        clip = rigmodules.mocap.retarget.retarget(motion, rig, retarget_map, profile, include_unmapped=True)
        # The forearm turns half of what `a` does beyond the matched pose, so it bends 45 degrees from the upper arm.
        local = clip["poses"][1][2]["rotate"]
        self.assertAlmostEqual(angle_between(tuple(local), rotation_z(-45)), 0.0, places=5)

    def test_a_map_naming_a_joint_the_rig_lacks(self):
        retarget_map = rigmodules.mocap.retarget.RetargetMap("bad", [rigmodules.mocap.retarget.MappedJoint("a", ("Left", "wing_00"), 1.0, None)])
        with self.assertRaisesRegex(ValueError, "the rig has no joint \\['Left', 'wing_00'\\]"):
            rigmodules.mocap.retarget.build_profile(self.make_motion(), make_rig(), retarget_map)

    def test_a_map_naming_a_source_joint_the_source_lacks(self):
        retarget_map = rigmodules.mocap.retarget.RetargetMap("bad", [rigmodules.mocap.retarget.MappedJoint("c", ("Center", "arm_00"), 1.0, None)])
        with self.assertRaisesRegex(ValueError, "the source has no joint 'c'"):
            rigmodules.mocap.retarget.build_profile(self.make_motion(), make_rig(), retarget_map)

    def test_a_profile_made_for_another_map(self):
        motion, rig = self.make_motion(), make_rig()
        profile = rigmodules.mocap.retarget.build_profile(motion, rig, make_map())
        profile.match.pop(("Center", "arm_00"))
        with self.assertRaisesRegex(ValueError, "no match for"):
            rigmodules.mocap.retarget.retarget(motion, rig, make_map(), profile)

    def test_the_profile_round_trips_through_a_file(self):
        motion, rig = self.make_motion(), make_rig()
        profile = rigmodules.mocap.retarget.build_profile(motion, rig, make_map())
        path = os.path.join(config.WORK_DIR, "profile.json")
        rigmodules.mocap.retarget.write_profile(profile, path)
        back = rigmodules.mocap.retarget.read_profile(path)
        self.assertEqual(back.scale, profile.scale)
        self.assertEqual(back.alignment, profile.alignment)
        self.assertEqual(back.match, profile.match)


class RetargetCmuOnSolomon(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.rig = rigmodules.mocap.target.read_skeleton(SOLOMON)
        cls.retarget_map = rigmodules.mocap.retarget.read_map(rigmodules.mocap.MAPS["cmu_asf"])
        cls.motion = rigmodules.mocap.sourcemotion.resample(rigmodules.mocap.asfamc.read_cmu(ASF, JOG), 30.0)
        cls.profile = rigmodules.mocap.retarget.build_profile(cls.motion, cls.rig, cls.retarget_map)
        cls.clip = rigmodules.mocap.retarget.retarget(cls.motion, cls.rig, cls.retarget_map, cls.profile)

    def test_the_skeleton_reads_parents_first(self):
        self.assertEqual(len(self.rig.joints), 84)
        self.assertTrue(all(joint.parent is None or joint.parent < index for index, joint in enumerate(self.rig.joints)))
        self.assertEqual(self.rig.joints[0].markup, ("Center", "root_00"))

    def test_the_scale_is_the_ratio_of_the_heights(self):
        self.assertAlmostEqual(
            self.profile.scale, self.rig.get_ground_height() / self.motion.get_ground_height(), places=9)
        self.assertGreater(self.profile.scale, 0.8)
        self.assertLess(self.profile.scale, 1.2)

    def test_the_map_lists_every_joint_once(self):
        targets = [mapped.target for mapped in self.retarget_map.joints]
        self.assertEqual(len(targets), len(set(targets)))

    def test_bind_pose_puts_every_bone_along_the_sources(self):
        """For every joint with a bone and an aim, the direction from it to its aim in the posed rig is the source's."""
        positions = get_world_positions(rigmodules.mocap.retarget.get_bind_pose_clip(self.rig, self.retarget_map, self.profile, include_unmapped=True), 0)
        source_positions, _ = self.motion.get_rest_world()
        checked = 0
        for mapped in self.retarget_map.joints:
            source = self.motion.joints[self.motion.index_of(mapped.source)]
            index = self.rig.index_of(mapped.target)
            aim = rigmodules.mocap.retarget._get_aim(self.rig, index, mapped)
            if aim is None or source.bone == (0.0, 0.0, 0.0):
                continue
            along = tuple(positions[aim][axis] - positions[index][axis] for axis in range(3))
            turn = rigmodules.mocap.rotations.quaternion_between(along, source.bone)
            self.assertLess(angle_between(turn, rigmodules.mocap.rotations.IDENTITY_QUATERNION), 0.01, msg=str(mapped.target))
            checked += 1
        self.assertGreater(checked, 20)

    def test_the_bind_pose_keeps_the_rigs_bone_lengths(self):
        positions = get_world_positions(rigmodules.mocap.retarget.get_bind_pose_clip(self.rig, self.retarget_map, self.profile, include_unmapped=True), 0)
        rest_positions, _ = self.rig.get_rest_world()
        for index, joint in enumerate(self.rig.joints):
            if joint.parent is None:
                continue
            posed = math.dist(positions[index], positions[joint.parent])
            rest = math.dist(rest_positions[index], rest_positions[joint.parent])
            self.assertAlmostEqual(posed, rest, places=6, msg=joint.name)

    def test_a_source_at_rest_gives_the_bind_pose(self):
        rest = [[joint.rest_rotate for joint in self.motion.joints]]
        motion = rigmodules.mocap.sourcemotion.SourceMotion(self.motion.joints, 30.0, rest, [(0.0, 0.0, 0.0)])
        clip = rigmodules.mocap.retarget.retarget(motion, self.rig, self.retarget_map, self.profile, include_unmapped=True)
        bind =rigmodules.mocap.retarget.get_bind_pose_clip(self.rig, self.retarget_map, self.profile, include_unmapped=True)
        for rest_transform, bind_transform in zip(clip["poses"][0][1:], bind["poses"][0][1:]):
            self.assertLess(angle_between(tuple(rest_transform["rotate"]), tuple(bind_transform["rotate"])), 1e-4)

    def test_the_clip_follows_the_clip_file_rules(self):
        clip = self.clip
        self.assertEqual(clip["formatVersion"], 1)
        self.assertEqual(clip["frameRate"], 30.0)
        self.assertEqual(clip["startFrame"], 1)
        self.assertEqual(len(clip["poses"]), self.motion.frame_count)
        paths = [joint["path"] for joint in clip["joints"]]
        self.assertEqual(len(set(paths)), len(paths))
        for index, path in enumerate(paths):
            parent = path.rpartition("/")[0]
            self.assertTrue(not parent or parent in paths[:index], msg=path)
        pairs = set()
        for joint in clip["joints"]:
            markup = json.loads(joint["markup"])
            self.assertEqual(markup["markupVersion"], 1)
            pairs.add((markup["side"], markup["usage"]))
        self.assertEqual(len(pairs), len(clip["joints"]))
        for pose in clip["poses"]:
            self.assertEqual(len(pose), len(clip["joints"]))
            for transform in pose:
                self.assertAlmostEqual(sum(component * component for component in transform["rotate"]), 1.0, places=9)

    def test_rotations_do_not_flip_between_frames(self):
        for frame in range(1, len(self.clip["poses"])):
            for joint, transform in enumerate(self.clip["poses"][frame]):
                previous = self.clip["poses"][frame - 1][joint]["rotate"]
                self.assertGreaterEqual(rigmodules.mocap.rotations.quaternion_dot(tuple(transform["rotate"]), tuple(previous)), 0.0)

    def test_only_the_root_travels_and_the_rigs_rest_is_kept(self):
        rest = self.clip["joints"]
        for pose_index, pose in enumerate(self.clip["poses"]):
            for index in range(1, len(pose)):
                self.assertEqual(pose[index]["translate"], rest[index]["rest"]["translate"])
            expected = tuple(self.profile.scale * value for value in self.motion.root_translations[pose_index])
            for axis in range(3):
                self.assertAlmostEqual(pose[0]["translate"][axis], expected[axis], places=9)

    def test_the_rigs_feet_stay_near_the_floor(self):
        """The jog's stance feet are on the ground, so the toes reach the floor and none goes far under it."""
        toe = self.rig.index_of(("Left", "toeTip_00"))
        full = rigmodules.mocap.retarget.retarget(self.motion, self.rig, self.retarget_map, self.profile, include_unmapped=True)
        heights = [get_world_positions(full, frame)[toe][1] for frame in range(len(full["poses"]))]
        self.assertLess(min(heights), 8.0)
        self.assertGreater(min(heights), -12.0)

    def test_the_whole_take_is_fast(self):
        import time
        started = time.perf_counter()
        walk = rigmodules.mocap.sourcemotion.resample(rigmodules.mocap.asfamc.read_cmu(ASF, WALK), 30.0)
        rigmodules.mocap.retarget.retarget(walk, self.rig, self.retarget_map, rigmodules.mocap.retarget.build_profile(walk, self.rig, self.retarget_map))
        self.assertLess(time.perf_counter() - started, 5.0)


class Files(unittest.TestCase):

    def test_retarget_cmu_writes_the_clip_the_bind_pose_and_a_reusable_profile(self):
        import rigmodules.mocap.files
        clip_path = os.path.join(config.WORK_DIR, "jog.clip.json")
        bind_path = os.path.join(config.WORK_DIR, "jog.bind.json")
        profile_path = os.path.join(config.WORK_DIR, "jog.profile.json")
        profile = rigmodules.mocap.files.retarget_cmu(ASF, JOG, SOLOMON, clip_path, 60.0, 10, profile_path, bind_path)
        with open(clip_path, encoding="utf-8") as handle:
            clip = json.load(handle)
        with open(bind_path, encoding="utf-8") as handle:
            bind = json.load(handle)
        self.assertEqual(clip["frameRate"], 60.0)
        self.assertEqual(clip["startFrame"], 10)
        self.assertEqual(len(clip["poses"]), 87)  # 173 frames at 120 fps span 1.433 s, which is 86 frames at 60 and the first
        self.assertEqual((bind["frameRate"], bind["startFrame"], len(bind["poses"])), (60.0, 10, 1))
        # A second take reads the profile instead of making one, so the rig keeps one match.
        self.assertEqual(rigmodules.mocap.retarget.read_profile(profile_path).match, profile.match)
        again = rigmodules.mocap.files.retarget_cmu(
            ASF, WALK, SOLOMON, os.path.join(config.WORK_DIR, "walk.clip.json"), 60.0, 1, profile_path)
        self.assertEqual(again.match, profile.match)
        self.assertEqual(again.scale, profile.scale)

    def test_a_written_clip_reads_back(self):
        rig, retarget_map = make_rig(), make_map()
        motion = RetargetHandMade().make_motion()
        clip = rigmodules.mocap.retarget.retarget(motion, rig, retarget_map, rigmodules.mocap.retarget.build_profile(motion, rig, retarget_map))
        path = os.path.join(config.WORK_DIR, "rigmodules.mocap.retarget.clip.json")
        rigmodules.mocap.retarget.write_joint_clip(clip, path)
        with open(path, encoding="utf-8") as handle:
            self.assertEqual(json.load(handle), clip)
        self.assertFalse(os.path.exists(path + ".tmp"))

    def test_a_skeleton_file_that_is_not_one(self):
        path = os.path.join(config.WORK_DIR, "not_a_skeleton.json")
        with open(path, "w", encoding="utf-8") as handle:
            handle.write(json.dumps({"formatVersion": 9, "joints": []}))
        with self.assertRaisesRegex(ValueError, "formatVersion is not 1"):
            rigmodules.mocap.target.read_skeleton(path)

    def test_a_profile_file_lists_every_problem(self):
        path = os.path.join(config.WORK_DIR, "bad_profile.json")
        with open(path, "w", encoding="utf-8") as handle:
            handle.write(json.dumps({"formatVersion": 1, "source": 3, "alignment": [0, 0, 1], "match": {"Left": [0, 0, 0, 1], "Left/hip": [1]}}))
        with self.assertRaises(ValueError) as caught:
            rigmodules.mocap.retarget.read_profile(path)
        for problem in ("source is missing", "scale is missing", "alignment is not four numbers", "'Left' is not 'side/usage'", "match.Left/hip is not four numbers"):
            self.assertIn(problem, str(caught.exception))

    def test_a_map_file_with_a_bad_share(self):
        path = os.path.join(config.WORK_DIR, "bad_map.json")
        with open(path, "w", encoding="utf-8") as handle:
            handle.write(json.dumps({"formatVersion": 1, "joints": [
                {"source": "a", "targets": [{"markup": ["Center", "x"], "share": 0}]}]}))
        with self.assertRaisesRegex(ValueError, "share must be above 0"):
            rigmodules.mocap.retarget.read_map(path)


if __name__ == "__main__":
    unittest.main()
