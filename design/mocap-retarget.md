# Mocap retarget (D83)

**Status:** first slice built 2026-12-01 on `mocap-retarget`. It is the retarget layer that `inverse-solve.md` section 9 left open.

## 1. Goal

Animate a rig from mocap whose skeleton has other names, hierarchy, joint axes, rest pose (T against A) and proportions, and whose takes start in any pose. The rig is posed to match the source's bind pose once, then animated from the take.

## 2. Flow

```
ASF+AMC (BVH, FBX later) --reader--> SourceMotion --resample--> retarget --> JointClip --> animateRigFromJointClip
rig skeleton.json + RetargetMap --> RetargetProfile (stored) ----^        \--> bind pose clip --> poseRigFromJointPose
```

- `rigmodules.mocap.asfamc.read_cmu` reads the files into a `SourceMotion` in centimeters at the take's 120 fps (ASF length units are `length / scale` inches). Its frames follow the Maya skeleton the author's script builds (`tools/mocap/cmu_maya_import.py`): joint orient = the parent's axis frame inverted times the bone's, rotate in the dof order, translate = the parent's bone in the parent's frame. `tests/maya/fixtures/mocap/walk1_oracle.json` holds that skeleton's world matrices (made by `tools/mocap/make_oracle.py`), and the reader matches them to 2e-5 on six frames.
- `sourcemotion.resample` slerps to the scene's rate (30 or 60). Dropping frames would skip fast ones.
- `target.read_skeleton` reads the asset's `skeleton.json`: markup, parent markup, local rest matrix. No Maya, no names resolved in a scene.
- `retarget.RetargetMap` (`maps/cmu_to_standard.json`) says which source joint drives which rig joint (by markup), with a `share` (a distributed spine) and an `aim` (the rig joint the bone points at, default its farthest child).

## 3. The math

For a mapped rig joint k driven by source joint s, in world axes:

- `delta_s(t) = G_s(t) * G_s(rest)^-1`, the source's world rotation since rest. Independent of either skeleton's local axes.
- `match_k = shortest rotation(rig bone at rest -> alignment * source bone at rest)`, stored in the profile. This is the bind pose match: the rig's matched pose has every mapped bone along the source's at rest.
- `G_k(t) = alignment * delta_s(t)^share * alignment^-1 * match_k * G_k(rest)`. An unmapped rig joint keeps its rest local, so it follows its parent. The JointClip's locals are `G_parent^-1 * G_k`.
- The root's translation is `scale * alignment * source translation(t)`, with `scale` = rig root height over source root height (each above its lowest joint or bone tip at rest). Every other joint keeps the rig's own local translation, so bone lengths are the rig's.

World deltas make the first frame irrelevant. A take that starts crouched or in a T-pose gives the same result as one that starts at rest.

## 4. Decisions inside the slice

- **Alignment** (source axes to the rig's) is in the profile and identity for CMU: it is Y up, faces +Z, left +X, like the standard skeleton. What differs is joint local axes and the rest pose, which world deltas and the match absorb.
- **Spine:** the three CMU joints drive the seven standard ones by nearest joint below (share 1). A smoother distribution by height is not built.
- **Wrist and hand:** `hand_00` follows `lhand`, the last joint before the fingers, so the wrist's twist reaches it. The forearm's own twist and the finger and thumb channels are not mapped yet (ring and pinky are not on the skeleton).
- **Frames:** the clip is written at the frame rate asked for, starting at frame 1 unless told. D41 refuses a clip at another rate.

## 5. Run on the solomon rig (2026-12-01, mayapy probe, not yet a suite test)

The solomon rig was rebuilt from its `template.json` and skeleton file, posed with the bind pose clip and keyed from `run_jog1` at 30 fps (44 frames, 94 controls keyed). The joints the rig ended with were compared with the clip's, by forward kinematics:

- **Exact (0.0 cm, 0.0 degrees on every sampled frame):** the spine, clavicles, shoulders, elbows, hands and the neck's rotation. The first `.ma` that was tried gave errors of up to 2.4 m in the legs and a "stored rests could not be read" warning on the foot modules, which a rebuild from the template removed: the saved scene was stale against the plugin.
- **Wrong in some frames:** the legs. On 3 of 8 sampled frames (a swing leg at 0.94 to 0.97 of full reach) the knee is up to 20 cm and the ankle up to 21 cm off, the hip's direction is 39 degrees off in the bind pose (the straight, splayed CMU leg), and the foot is off in the same frames. Frames with a bent leg (reach 0.59, 0.64, 0.90) are exact, and so is frame 1 at 0.98, so reach alone isn't the cause.
- **Ruled out:** the unmapped ribbon joints (leaving them out of the clip changed nothing in the mapped joints), the foot mapping (the same hip and knee error with the ankle and ball unmapped), and the soft IK settings (zeroing every `soft` and `bendSoftness` attribute changed nothing). Mapping no leg joint at all gives an exact result, so the clip is consistent and the rest of the rig reproduces it.
- **The rig's own restore is exact (round trip, same day):** 14 leg poses made with the rig's controls (the IK handle moved forward, back, out and down, pitched both ways, `footRoll` 20, 60 and -30, `heelRaise`, `ballRoll`, `bank`, `toeRaise`, the FK ball, and a forward step with a roll) were captured with `capture_joint_clip`, the controls reset, and the capture restored with `poseRigFromJointPose`. Every joint came back within 0.001 cm, except one toe tip at 0.5 cm (`ballRoll` 25). So the failing frames are poses the rig can't make, or that the restore reads differently from the rig's own, and not a general fault of the leg restore. The retarget's proportions are not the cause either: the clip uses the rig's bone lengths, so its reach can't exceed the leg's, and the knee flexes 20 to 107 degrees, never past straight.
- **Not known:** which part of the clip's leg the rig can't express. The ball's turn relative to the ankle isn't a single hinge in the clip (its axis varies from frame to frame), but that doesn't separate the failing frames from the exact ones. Next check: change a failing frame's leg one joint at a time toward a rig-made pose and see which change makes the restore exact.
- **Head:** `head_00`'s position is 16.7 cm off with an exact rotation. The neck is the ribbon D82 changes (`endFollow`), so it is probably that, not the retarget.
- **Unmapped joints left out of the clip** put the neck's twist joints two million centimeters from where they belong, so the clip keeps every joint of the rig, the unmapped ones at their rest locals (`include_unmapped`, default on).

## 6. Not built

- BVH and other readers (they add a function returning a `SourceMotion`).
- Fingers, thumbs, a forearm twist share.
- Foot locking and root motion fixing: feet slide where the proportions differ.
- Hand and foot placement as IK targets.
- A Maya-tier test that builds a standard skeleton rig, poses it with the bind pose clip and animates it. The clips are valid by the Python checks; the C++ reader has not read one.
