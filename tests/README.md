# RigModules tests

Python `unittest` tests that run in mayapy against the built plugin (D20).

## Running

Build the Release configuration, then run `tests\RigTests.cmd` (double-click or terminal).

| Command | Does |
|---|---|
| `RigTests.cmd` | every tier, stopping at the first tier that fails |
| `RigTests.cmd --keep-going` | run every tier even after one fails |
| `RigTests.cmd fkchain naming` | only tests whose id contains `fkchain` or `naming`. Earlier tiers are not run as prerequisites. |
| `RigTests.cmd -v` | print each test as it runs |
| `RigTests.cmd --jobs N` | share each tier out between N Maya workers (default 4). `--jobs 1` runs every tier in one Maya, which is the easiest to read in the log after a crash |
| `RigTests.cmd --durations [N]` | after the TOTAL line, print the Maya test time summed over the workers, the plain Python time and the wall time, then the N slowest test files and tests (default 10) |
| `RigTests.cmd --update-golden golden` | rewrite the golden snapshots. Review the diff before committing. |
| `RigTests.cmd --plugin path\to\RigModules.mll` | test another build |

### From a mayapy that is already running

To check a change, a script often starts mayapy and loads the plugin anyway. End that script with the suite instead of starting Maya a second time:

```python
sys.path.insert(0, r"<repo>\tests")
import run_tests
ok = run_tests.run_in_current_maya()          # filters=["fkchain"], verbose=True, keep_going=True also work
```

- **Speed:** the Maya tiers run one after another in that one process (about 40 s of tests, with no second Maya startup), the plain Python files in their workers beside it, and it prints the same tier report.
- **Call it last.** Every test starts with `file -new`, so the script's own scene is gone afterwards.
- **No crash protection.** If Maya crashes, the script dies with it, so rerun with `RigTests.cmd` to find the test.
- **Never in interactive Maya:** it refuses to run there, because `file -new` would throw away your scene. It also refuses if the plugin is not loaded.

**Setup:**
- The runner copies the `.mll` to a temp folder before loading it, so the build output stays unlocked.
- mayapy comes from `MAYA_LOCATION`, or the Maya 2026 default path if that is unset.

**Output:**
- Maya's own output goes to a log file whose path is printed at the end.
- The exit code is 0 only when nothing failed.
- While a tier runs it prints one mark per test (`.` pass, `F` fail, `E` error, `x` expected failure, `X` unexpected pass). Each failure's message follows the tier's line.
- The window waits for a key press when the script is started by double-click or from PowerShell.

### Launching Maya (mayalaunch)

Every script here that starts Maya (the suite runner, the viewport gallery, `perf_scenes.py`, the shape generator) does it through `python/mayalaunch` (D48), a plain-Python package beside `rigmodules`. mayadev's batch framework calls it too. A new script that starts Maya adds `python/` to `sys.path` and calls `mayalaunch` instead of setting `MAYA_DISABLE_CER`, copying the plugin, calling `os._exit` or writing a `maya.exe -command` string itself.

| Module | Does |
|---|---|
| `install` | `find_maya_dir`, `mayapy_exe`, `maya_exe`: the argument, else `MAYA_LOCATION`, else the Maya 2026 folder. A missing install raises `FileNotFoundError` naming what was tried |
| `process` | `child_environment` (`MAYA_DISABLE_CER`, `MAYA_SKIP_USERSETUP_PY`, `PYTHONDONTWRITEBYTECODE`, and `TEMP` inside a run folder), `copy_plugin`, `run_watched` and `run_mayapy` (a child with a timeout: on timeout the process tree stops by pid, and after a crash or timeout the `senddmp.exe` and `cer_dialog.exe` it started are closed), and `start_mayapy` (a child started without waiting, its output in a log, for a caller that watches several: it stops one with `kill_process_tree` and cleans up with `close_crash_reporters`) |
| `standalone` | Inside a mayapy: `start_standalone`, `Redirect` (Maya's C++ output and Python's print into a log), `stop_standalone`, `finish_standalone` (uninitialize, flush, `os._exit`: Maya 2026 crashes at exit otherwise) |
| `gui` | `run_gui`: a script in a Maya window. The script path goes through `MAYALAUNCH_SCRIPT`, because `-command` takes MEL and a path in the string is mangled |

Its tests are `tests/maya/concepts/test_mayalaunch.py`, in the suite's plain Python group (see Tiers: about 15 s, because they start child processes and one starts a real mayapy, so they run beside the Maya tiers). Stopping Maya is always by the pid the launcher started, never by name.

## Tiers

Maya tests can't each run in isolation. If the plugin doesn't load, every test fails, and if building breaks, every behaviour test fails. To keep that readable, tests run in tiers, in dependency order:

| Tier | Proves | Test files |
|---|---|---|
| 1 registration | the plugin loads, and every node type, command and long flag exists | `concepts/test_plugin` |
| 2 read only | commands and checks that never build a rig | joint markup command, control shapes and bounds (`concepts/test_control_shapes`), template loading, validation cases that expect errors |
| 3 build smoke | every fixture template builds | `concepts/test_smoke` (each golden file's template and skeleton, plus valid validation cases), `commands/test_create_rig`, `commands/test_selection_sets` (selection sets and `rigmodules.selection`) |
| 4 modules | each module poses correctly, and the rig around it is wired and named right | `commands/test_guide_cmds` (the guide commands and the rigGuide and rigDraw nodes: default layouts, pins and sockets, resize and resample, curve chains, roll pins, limb plane, live mirror, duplicate, the guides file, the skeleton and markers made from guides; the solve itself is in `tests/core/Guide*Tests.cpp`), `modules/test_remap` (the `remaps` build, a channel's range and clamp worked by hand, the sculptable ramp, `getRigRemap` and its round trip; the curve maths is in `tests/core/CurveEvalTests.cpp`, which compares against Maya's own ramp in `test_remap`, and the rounding for template numbers in `VectorMathTests.cpp`), `concepts/test_rig_scale` (the layout scale test, D94: one rig per module type and the anchored arm ribbon, a layout control scaled uniformly, and every joint's world matrix compared with the rest world scaled about that control's origin), `concepts/test_scheduling` (D105: every computing node type in a scene of each module type, constraint, fixup, remap and pose solver is in `dbpeek`'s Parallel list and not in the Serial one, every registered plugin node type is in the Parallel list or the on-purpose Serial one, and joint world matrices after 12 poses per template are equal with the evaluation manager off and in parallel), `concepts/test_naming` (golden interface snapshots, the control, module and joint names the build makes, the naming convention's parse rules and `renameRigNodes`, D58), `modules/*` (`modules/test_single_joint` (the SingleJoint: contract with its inverse round trips and a mirrored side, 3 pose cases, the control stack and sockets, no leads by default, a bad lead name, D87), `modules/test_fk_hierarchy` (the FkHierarchy: contract with its inverse round trips, pose cases on a branching gun skeleton, terminators, a second module below a terminator, a joint added to the skeleton, an unmarked joint, a joint under a group, mirroring with a different hierarchy and a dropped terminator, markup-named sockets, D71), `modules/test_ribbon`, `modules/test_ribbon_anchored` (the anchored Ribbon on a TwoBoneIk, D80: the contract with its inverse round trips, `AnchoredRibbonPoses` (the removed Limb's hand-worked pose cases, in fixtures/poses/ribbon_anchored), `AnchoredForearmWrist` (the hand's twist easing in along the forearm, its swing moving nothing, a swing with a twist leaving only the twist, a moved IK hand dragging the end onto the wrist), `AnchoredArmElbowAndRamp` (the sharp and softened elbow, the stored twist ramp, a pitched hand, a bind joint with a child), `AnchoredArmSwitch` (the matched switch keeps every bind joint, and a ribbon control names no limb), the `index_<n>` and `bind_<n>` sockets (`AnchoredRibbonIkSockets`, `AnchoredRibbonBindSockets`), the interior ik controls and their DAG parents, one interior control keeping the corner, an anchor plug on the wrong socket, the 13 channels hosted on the settings control with their rests, mirror modes and connections, two ribbons clashing on one host, the hosted softness, the hosted channels through the mirror pose, and each anchor rotation (`"swing"` and `"twist"` on the arm, `"full"` on an FkChain of three as a tail would be), the pair at the mid (D92: `AnchoredPairContract` with its inverse round trip, `AnchoredPairPoses` on the 10-joint `limb_arm_pair` and `limb_mirror_pair` skeletons in fixtures/poses/ribbon_anchored_pair, and `AnchoredPairBehaviour`: the sharp and the smooth corner, the softness blend, the mid control turning half the bend, a reversed pair failing the build), plus 17 validation cases, six of them the removed Limb's, and `limb_removed` for the read-phase error a Limb entry gives), `modules/test_reverse_foot` (the ReverseFoot, D74: the contract with its inverse round trips (its arm, a TwoBoneIk and an anchored Ribbon since D80, under test_ribbon_anchored's `AnchoredArmRoundTripRules`, the foot's handle moved but not turned), `ReverseFootInverse` (the phase 5 inverse: no sidecar, the sidecar gauge, a tilted and scaled Layout, the FK to IK match with a raised foot), 30 pose cases (the toes, the toe FK control and the blend among them) worked from the core foot at a tenth of its size on the limb_arm hand (each peel regime, a roll exactly at the break, `ballRaise` not starting the toe tip, bank both signs on a left and a mirrored right foot, swivels, `ballRoll`, the ankle pushed up), the 11 channels on the IK handle with their rests and mirror modes, no foot control, the plugs' sources, the markers resolved through the turned left and right hands, the graph with no cycle in both evaluation modes, the loop through the `ik` plug, a constraint on a plug, an arm with a foot at rest equal to the arm alone, the `ReverseFootToes` class (stage 2: the toes, toe FK control, blend, unreachable leg and pivot sockets, hand-worked from the same core foot, D74) and the `reverse_foot_*` validation cases; the markers file is the `markers` key of a pose, golden or validation case, or `MARKERS` of a contract), the contract (and the same on a ribbon with an fk chain, `RibbonFkContract`, D59), 45 hand-worked pose cases (the fk chain's turns, rolls and twist ramps, the derived controls on a curved and an uneven chain, the end's parents, stretch, an interior control, sine, the ends' twist running the whole chain and an interior control's own twist adding to it, `startTwist` and `endTwist` as offsets, including an offset of a full turn (`end_twist_offset_90`, `twist_offsets_blend_from_start_to_end`), scale, volume stretched, squashed, halved and with the profile, a control's scale with volume, aim blend, a rotated parent), and what only the Ribbon does: its channels and their mirror modes, hidden keyable tweakers, locality, a pure evaluation, a parent that moves, a saved and reopened scene, the plan step's checks (the `ribbon_*` validation cases, and the chain checks in `tests/core/ControlPlacementChainTests.cpp` with one Maya test that the build runs them), and derived control placement (a twisted chain; the curved and uneven chains are pose cases), control names, the chain checks and the `moduleVersion` 1 update step, D56 and D57, and `RibbonBindSockets`: a child plug on `bind_<n>` and on `fk_<n>`, and a constraint driven by `bind_<n>`, each following its joint or control through a pose, D78; `AnchoredRibbonIkSockets` and `AnchoredRibbonBindSockets` in `test_ribbon_anchored` and the `toeFk` socket check in `ReverseFootToes` cover the anchored ribbon's and the foot's, D78), (`modules/test_two_bone_ik`: the contract (with `joints_cannot_give`, the FK controls the blend hides at the posed blend 1), 39 hand-worked pose cases (the derived controls' placement among them), the derived controls (`TwoBoneIkDerivedControls`: a world-aligned handle keeping the bind pose, the pole following the handle through a constraint and the removed `poleParentDefault` key's error, the straight limb bending, names, no joints on them, a version 1 template; the placement, offsets and mirrored offsets are `derived_*` pose cases and `mirror_rest`, and the template errors `twoboneik_*` validation cases), and what only TwoBoneIk does: blend, visibility, sockets and child modules, the settings control, spaces, the pole on the line, channels and their mirror modes, the keep-list locks, the roll negated by a mirrored pose, D52; and `ikTarget`, D80 phase 2: `TwoBoneIkIkTarget` on `twoboneik_foot`, a one-joint FkChain foot on the handle feeding the target: the end reaches it and the handle stays, FK ignores it, a half blend, no cycle in DG or parallel mode, the end-socket loop, undo and redo, the match both ways, and a restore), sockets, naming, undo/redo, control markup and the control commands (`commands/test_template_schema` (`getRigTemplateSchema` and `validateRigTemplate`, D100: every module's arguments and ports served, ports following the arguments, the naming and key tables, the remap channel rule, every template fixture passing validation, and the report's paths; the port expansion is also `tests/core/ModuleArgSchemaTests.cpp`), `commands/test_rig_control_cmds`), `commands/test_skin_brush` (the skin brush, D65, below the mouse: `skinBrushStroke` from hit points and rays on a 5 x 5 plane, falloff over the surface worked by hand, a shell that is close in space but not connected, closest-surface and through-mesh picking, multi-mesh strokes, one undo step; the `skinBrushCtx` settings class is skipped in batch because Maya creates no contexts in `mayapy`, so run that file in a GUI Maya; and `RestMatchCases`, the rest-match brushes `restDelta` and `restEdge`, D66: a stretched vertex's weights worked by hand, nothing moves at rest or under a rigid move, strength, edge error falling, locks, max influences, undo, the dual quaternion refusal), `commands/test_smooth_skin_weights` (`smoothSkinWeights`, D64, on a 5 x 5 plane: one vertex, a mesh, a face, the selection, `strength` and the default three passes, all hand-worked; a locked influence and an influence locked everywhere; maintainMaxInfluences; weights that stay at one; undo and redo exactly; two meshes in one undo step; every error), `commands/test_bake_delta_mush` (`bakeDeltaMushToSkinCluster`, D83, on a skinned cylinder over `fkchain_three`: hard split smoothing, posed-rig invariance, selection, `rigRoot`, `envelope`, locks and `maintainMaxInfluences`, multi-mesh undo/redo, every error), `commands/test_rig_look` (`setRigLook`, the `lookRoot`, swap and undo, the look report, the hash as a status, the fallback ladder (loaded, folded, rigid) and weight file version 3 (D54, D70), and `rigidMesh`: the bind to the top skin joint, a non-skin root, membership, a weight save, swap, undo and the refusals, D68), `commands/test_attachment` (`parentRig` and `parent:` ids on a body and a face: a chain following a body socket and a constraint-driven control following another, hand-worked world positions, the driven control hidden and locked and a mixed-driver one left free, `getRigInfo` and the parent's `attachments`, the read-phase failures with every miss listed, the mirrored `parent:` id, undo and redo, D55) |
| 5 constraints | constraint commands and space switching | `commands/test_pose_solver`, `commands/test_pose_solver_edit` (`deleteRigPoseSolver` and `editRigPoseSolver`: delete restores the chain, an edit of targets, drivers and spaces, float mode, refusals for a cycle or an unsolvable result, the candidates' `space`, `solver` and `mode` answers, undo and redo, D99) (the `poseSolvers` build, one `rigFixup` per target plug, the pose commands, the pose file round trip and the id-hash status; the validation cases are `fixtures/validation/pose_solver_*.json`, the math is in `tests/core/RbfSolveTests.cpp`, `FixupBlendTests.cpp`, `PoseSetTests.cpp`, `PoseFixupsTests.cpp` and `PoseSolverConfigTests.cpp`; the three nodes are not modules, so they have no `ModuleContract` class or golden snapshot: `test_pose_solver` and `test_remap` hold their behaviour, and `concepts/test_scheduling` their scheduling), `commands/test_constraints` (the commands and space switching, including `getRigControlSpace` and `find_control_space`, D50, and `setRigControlSpace` on a constrained control: it matches as `setRigConstraintWeights` does, undo and redo, every error, D52; the types, Orient, Point, Swing and Twist, Twist keeping the parent's position and scale (a driver swinging alone moves nothing), and the shoulder ribbon with a Swing start: the twist eases in from nothing at the shoulder to the whole twist at the elbow, a swing alone, a twist and a swing together, the forearm meeting it, and the same arm without the constraint turning rigidly; and the per-driver weights (the `space_<label>` channels, D63 as amended): the remainder goes to the natural parent, sums over 1 are normalised, a weight of 0 on every driver is the unconstrained pose for every type, hand-worked halfway cases, template key, matching at partial weight, rejected values), `concepts/test_docs_examples` (the README quick start ends with a space switch, and `ConstraintDriverDocExamples` runs the weights, add and remove driver, candidates and `targetControl` examples), the driver catalog classes of `commands/test_constraints` (`TwoBoneIkSlotOverride`, `ModuleControlsAsDrivers`) and of `commands/test_inverse` (`ModuleEntryDrivers`: which catalog entries the inverse follows and which read as no motion with a warning, D91), `concepts/test_mirror` (mirrored templates include mirrored constraints), `commands/test_rig_pose_cmds` (the animation interface: channels, zero, mirror and flip pose, pose files and `rigmodules.pose` keying, D34), `commands/test_inverse` (the inverse, D41 and D52: the commands, `poseRigFromJointPose` and `animateRigFromJointClip`: argument checks, every JointClip reader rule, the ControlAnim sidecar's refusals, a clip that matches no joint, D41; the solve, the solve: a hand-worked clip, round trips through FkChain, Aim, Layout, space switches and an Orient constraint, missing joints, sidecar precedence, scopes, undo, and `animateRigFromJointClip` on clips: baked keys, ranges, euler continuity, the ControlAnim sidecar sampled on the clip's frames with its own sparse keys, D41, D42; and `TwoBoneIkInverse`, the TwoBoneIk inverse, hand-worked from the design: the handle and its rotation, the start control, the pole's side, pin 0.5 and 1 giving the pole back exactly, roll from the sidecar and without it, soft with and without stretch, a stretched source, a limb near full reach and past it, the rig's current channel against the sidecar's, a pole following the handle, FK at blend 0 matched by IK, FK scale, warnings at a blend of 0.5 and for a longer source arm, a missing limb joint, and a clip with keys, D52), `commands/test_joint_clip_capture` (`rigmodules.jointclip.capture_joint_clip` on flat and parented rigs, hand-worked values, D41), `commands/test_joint_clip_fbx` (`write_fbx`, `read_fbx`, `write_skeleton_fbx` and `rigmodules.bonemap`: hand-written clips round trip through FBX with continuous rotation past 180 degrees and a scaled parent, markup with and without a bone map, a scene left as it was, every refusal, the skeleton export at rest, a rig animation through FBX and restore, D42), `commands/test_two_bone_ik_cmds` (`setRigIkFkBlend`, the matched IK/FK switch: hand-worked control values for a rotated FK limb and a moved IK handle, and at rest; no pop in either direction at rest and posed, stretched, pinned, soft, rolled, with a space switch on the handle and the pole following the handle, on a mirrored right limb; the matched controls holding the joints at blends 0, 0.5 and 1; the match equal to what `poseRigFromJointPose` writes; warnings for a pose IK can't make, a blend between 0 and 1 and a locked channel, and none for the pole's locked channels; the command's form, undo and redo, and every error; `rigmodules.query.find_ik_fk_limb` (every control of a limb finds it, the blend read, none for another module, an error for a non-control), and the pole following the handle: hand-worked pole worlds with the handle moved, turned and in a constraint space, the matched IK/FK switch leaving the pole where it was, and the errors of `setRigControlSpace` on a control with no space switch, D52), `commands/test_rig_animation_cmds` (`saveRigAnimation` and `loadRigAnimation` and the tangents and flags of the keys payload: every tangent kind and infinity applied, fixed tangents with weights, every refusal, a save and load round trip, range clipping, offset, undo, mirror with negated channels and fixed angles and a Center flip, D42), `commands/test_rig_data_files` (the `meta` block in pose and ControlAnim files: the rig's fields and the caller's, every refusal, version 1 files, `getRigDataFileInfo`, `setRigDataFileMeta`, `rigmodules.library`, `loadRigPose(mirror=True)` against load then flip, and a save, zero and load of every channel of every control as a pose and as an animation on the Fk, Layout, space switch and Aim rigs, D51), `commands/test_rig_key_cmds` (`getRigKeys` and `setRigKeys`: keys by markup, units, stepped enums, replacing keys, scopes, one undo, every validation rule, D34) |
| 6 known bugs | expected failures. Never blocks anything. | `known/*` |
| plain Python | files that never touch the plugin or a scene, run in their own Python process beside the Maya tiers and gating nothing | `concepts/test_source_layout` (`core/` Maya-free, known folders, include paths, sorted include blocks, braces on their own lines: reads the source tree), `concepts/test_mayalaunch`, `concepts/test_python_template`, `concepts/test_mocap` (`rigmodules.mocap`, D84: the quaternion math, the CMU reader checked against the world matrices of the Maya skeleton the author's script builds (`fixtures/mocap/walk1_oracle.json`, made by `tools/mocap/make_oracle.py`), the resample, the retarget onto a hand-made arm (bind pose, world turns, the root scale, the alignment, a share, the map's errors, a joint left out) and onto the solomon skeleton from a jog (every bone along the source's in the bind pose, the rig's bone lengths kept, the root's travel, a source at rest giving the bind pose, no quaternion flips, the clip file's rules), and the file functions), `concepts/test_core_cpp` (the Maya-free C++ of `core/`: `tests/core/CoreTests.h` is a small harness with `CORE_TEST`, `CHECK` and `CHECK_CLOSE`, one `<File>Tests.cpp` per core file; the test builds every `core/*.cpp` and `tests/core/*.cpp` with the Visual Studio compiler into `cpp/x64/CoreTests/CoreTests.exe` and fails on any `FAIL` line the program prints. The objects are kept in `cpp/x64/CoreTests`: only a source newer than its object compiles again (every source after a header change), so one changed test file takes about 5 s instead of about 20 s. It needs Visual Studio, found with `vswhere`. Covers `MarkerFile` (D73), `FootSolve` (D74: the frame, the peel split, the bank pivot choice, the chain fold and the rotation split, 28 cases worked by hand from one foot), `RibbonMath`'s `twistRamp` (D75: the share at each ik control's parameter, the held ends and every validation error, `RibbonTwistRampTests.cpp`), the stretch (`RibbonStretchTests.cpp`: spacing under a pull, a bend and a squash, overshoot, the end joints' shift) and the anchored Ribbon's setup (D80: the interior controls' parameters and a curve through three anchors giving every bind joint its rest, and a pair at the mid under softness 0 and 1 and under stretch, D92, `RibbonAnchorTests.cpp`) and `ControlPlacement`'s chain checks (D57: a joint turned 55 and 65 degrees off the chain, one pointing back, two on each other, a chain running back, and the joint each message names; D92: a pair allowed only with a tolerance, a reversed pair, three joints or two pairs, a pair first or last, `ControlPlacementChainTests.cpp`), and `DeltaMushBake` (D83: invalid settings, hard-split cylinder where the bend error goes down (how close it gets to Maya's `deltaMush` is measured in `test_bake_delta_mush`), locks and `maxInfluences`, `envelope`, zero-weight influence filtering, multi-joint compound poses, the scene-free `bakeDeltaMushSkinWeights` against the table solve and its refusals, `DeltaMushBakeTests.cpp`) |

- **Gating:** a tier runs only if every earlier tier passed. A blocked tier prints `NOT RUN (blocked by ...)` instead of a failure for every test in it, so the first failure shown is the root cause. Within a tier, every test runs, each from a new scene.
- **Parallel Maya workers, watched (D20, amended 2026-11-27):** `run_tests.py` starts `--jobs` mayapy workers (default 4) at once. Each loads the plugin a single time and then runs tier after tier. Within a tier, a worker takes the next test file nobody has taken (a claim file in the run folder), runs it, and takes another until none is left, so a slow file never holds up a fixed share. The next tier starts only when every worker has finished this one and it passed. A full run takes about 20 s (about 70 s in one process). Every worker writes each outcome as it happens and records the running test's id before the test starts, in its own files in the run folder, and the report streams the marks of all of them.
  - **Crash:** the report names the worker and the test that caused it, keeps every result from before it, and the other workers finish the tier, which then shows `STOPPED`. The later tiers are `NOT RUN`. With `--keep-going` the run goes on with the workers left, and starts new ones if none is.
  - **Startup failure:** if mayapy or the plugin fails to load, the report shows the error, with the end of the worker's Maya log when there is no Python error to show.
  - **Hang:** a run that has not finished after `--timeout` seconds (default 900, the suite takes about 20 s) stops its workers, and the report names the test each was running.
  - **Logs:** the run folder printed after the TOTAL line holds each worker's log (`maya1.log` and on), outcomes and progress.
  - **The module file is loaded:** `mayalaunch` puts the repo root on the children's `MAYA_MODULE_PATH`, so `RigModules.mod` applies as in an install: `scripts/` is on the script path (the rigRemap Attribute Editor template is found) and `RIGMODULES_GUIDES` is set. A test of the no-module-file case unsets the variable itself. `concepts.test_remap_template` (plain Python) holds the template's attribute names to `RemapAttr`.
  - **No crash dialogs:** the workers run with `MAYA_DISABLE_CER=1`, so a crash opens no "Error Report" window. `TEMP` points at the run folder, so crash dumps and recovery files stay out of your Temp folder. After a crash, the runner also closes any `senddmp.exe` or `cer_dialog.exe` that the crashed process started. It finds them by parent process id, so your own Maya sessions are never touched.
- **Plain Python group, run in parallel:** `PLAIN_PYTHON` in `run_tests.py` lists the files that import no `maya` module. `run_tests.py` starts one plain Python worker per file before it starts Maya, and the report shows them on a `plain python` line after the tiers. They gate nothing: if the launcher is broken the Maya tiers fail on their own, and both results are reported. Their time overlaps Maya's startup and tests. The slowest is `test_mayalaunch` (about 16 s, because it starts a real mayapy and waits on timeouts), which with the Maya workers' startup sets the floor of a full run. A file moves here only if it needs no plugin and no scene.
- **Where tiers are defined:** `TIERS` and `PLAIN_PYTHON` in `run_tests.py` are the one place that says which file runs where. A test file missing from it fails the run before anything starts.
- **Future tiers:** animation, then import/export, go after constraints, because they need working modules and constraints.

## Layout

```
tests/
  RigTests.cmd, run_tests.py     entry point and runner
  ViewportGallery.cmd            manual VP2 check of every control shape (not part of the suite)
  viewport/run_gallery.py        starts the gallery (through mayalaunch) and reports its log
  viewport/gallery.py            the script that runs in a GUI Maya (rigControlNode shapes)
  viewport/curve_gallery.py      the manual check of native curve controls
  maya/
    rigtest/                     shared helpers (no tests)
      case.py                    RigTestCase: new scene per test, build helpers, assertions
      cases.py                   loaders for the three data-driven case types
      module_contract.py         ModuleContract: tests every module must pass (the inverse round trip included, D41)
      jointclips.py              writing a rig's joints as a flat JointClip file, for tests of the solve
      fixtures.py                reading skeletons, templates, case files; JSON pointer edits
    fixtures/
      skeletons/                 marked skeletons, built in the 'skel' namespace
      templates/                 test templates
      poses/<module>/            pose cases
      validation/                validation cases
      weights/                   hand-written skin weight files, loaded by commands/test_skin_weight_cmds.py
      mocap/                     the CMU skeleton and takes, solomon's skeleton file and the Maya skeleton's world matrices, for concepts/test_mocap.py
    golden/                      golden interface snapshots
    modules/                     one file per rig module
    commands/                    one file per Maya command
    concepts/                    naming, sockets, undo/redo, save/reopen, validation, loading, plugin, doc examples
    known/                       known bugs as expected failures
```

## What goes where

Expected results that are data (a pose and the transforms it gives, a template edit and the errors it gives) live in JSON. Step-by-step behaviour (undo sequences, namespaces, command errors) lives in code.

### Skeleton: `fixtures/skeletons/<name>.json`

```json
{
  "joints": [
    { "name": "a_00_M_JNT", "side": "Center", "usage": "a", "translate": [0, 0, 0], "rotate": [0, 0, 30] },
    { "name": "b_00_M_JNT", "side": "Center", "usage": "b", "translate": [0, 2, 0], "parent": "a_00_M_JNT", "export": false }
  ]
}
```

- **Required keys:** `name`, `side`, `usage` and `translate`.
- **Optional keys:** `rotate`, `parent`, `export` and `skin`. They default to `[0, 0, 0]`, no parent, `true` and `true`.
- **Values** are world space, rotation in degrees (XYZ order), whether or not the joint has a parent. Joints are created in file order, so a parent comes before its children.
- **Rotated sockets:** a skeleton without `rotate` gives every socket a translation-only rest. Use a rotated skeleton (`fk_two_chains_rotated`) when the math under test composes rotations.

### Pose case: `fixtures/poses/<module>/<name>.json`

```json
{
  "description": "Rotating the first FK control 90 degrees about Z swings the whole chain around the origin",
  "skeleton": "fk_three",
  "template": "fkchain_three",
  "set": { "a_00_M_CTRL.rotateZ": 90 },
  "expect": {
    "b_00_M_JNT": { "translate": [-2, 0, 0], "rotate": [0, 0, 90] }
  },
  "tolerance": 0.0001
}
```

- **Required keys:** `description`, `skeleton`, `template` and `expect`.
- **Optional keys:** `set`, which defaults to no changes, so a case with no `set` is a rest-pose test, `tolerance`, which defaults to 1e-4, `edits`, the same JSON pointer edits a validation case applies, made to `template` before the build (a template variant, such as one more module argument, needs no new template file), and `markers`, the name of a `fixtures/markers/<name>.json` file the rig is built with (D73). Validation and golden cases take `markers` too.
- **Node names** are written without a namespace and resolve in `rig:`. `RigTestCase.build` passes `asset=config.ASSET_ID` (`tests\rig`), whose last token gives that default namespace (D29).
- **Values** are world space, rotation in degrees. Rotations are compared as matrices, so equivalent euler triples pass.
- **Partial checks:** only the nodes and channels listed are checked.
- **Hand-written only:** work expected values out by hand. Never copy them from what the rig currently does, because a recorded value turns a bug into the expected result.

### Validation case: `fixtures/validation/<name>.json`

```json
{
  "description": "A parentStructure value must name an existing socket",
  "base": "layout_rig",
  "skeleton": "layout_rig",
  "edits": [ { "set": "/rigModules/1/parentStructure/start", "value": "fkchain_1.ned" } ],
  "expectErrors": [ { "path": "rigModules[1] 'fkchain_2'.parentStructure.start", "contains": "ned" } ]
}
```

- **Edits:** `edits` applies `{"set": pointer, "value": v}` or `{"remove": pointer}` to the base template in order. Pointers are JSON pointers.
- **Matching errors:** each `expectErrors` entry must match one error line. The line must start with `path` (optional) and contain `contains` after it. Match on a name or key, not on wording, so error messages can be reworded.
- **Failed builds:** when errors are expected, the test also checks that nothing was built and that the `rig` namespace was not created.
- **Valid templates:** `"expectErrors": []` means the template must build.

### Golden snapshot: `golden/<name>.json`

Golden snapshots record the rig's public names: modules with their sockets and child plugs, controls with their keyable attributes, markup and space labels, joints, and constraint labels.

- **Adding one:** write `description`, `template` and `skeleton`, then run `RigTests.cmd --update-golden golden`.
- **When one fails:** a public name changed, which breaks saved poses, animation and exports. If the change is intended, update the golden file and record it in `design/decisions.md` in the same change.

### Unknown keys

Every fixture rejects unknown keys, the same rule templates follow, so a typo fails instead of silently testing nothing.

## Adding tests

Every new test file goes into `TIERS` in `run_tests.py` (or `PLAIN_PYTHON`, if it imports no `maya` module and needs no plugin), in the earliest tier whose prerequisites it needs and no earlier. A test that builds a rig cannot go in tier 2, and a test that uses constraints cannot go in tier 4. A file that mixes tiers is split.

- **New module:** create `modules/test_<module>.py` with a `ModuleContract` subclass (template, skeleton, node type, joint owners, and `MIRROR_TEMPLATE` and `MIRROR_SKELETON`: a template with the module marked `"mirror": true` and a skeleton with both sides, or `MIRROR_TEMPLATE = False` for a Center-only module; leaving it unset fails the mirror tests), `add_pose_cases(<Class>, "<module>")`, and module-specific tests. Add the fixtures it needs, a `fixtures/poses/<module>/` folder and a golden snapshot.
- **New command:** create `commands/test_<command>.py`. Cover flags, objects passed by name (the selection is never used, apart from `setRigMeshId`, `pruneToMaxInfluences`, `smoothSkinWeights` and `bakeDeltaMushToSkinCluster` with nothing named), every error path, and undo/redo. Add its long flags to `concepts/test_plugin.py`.
- **Python package:** a test of `python/rigmodules` goes in the tier its command needs (`commands/test_rig_info.py` builds a rig; `concepts/test_python_template.py` reads a file, so it is in `PLAIN_PYTHON`). The runner puts `python/` on `sys.path`, so tests import `rigmodules` directly.
- **New template check:** add a validation case. Write a code test in `concepts/test_template_validation.py` only when the check needs a scene change, such as a driven OPM. A check whose logic is in `core/` (a function of numbers or JSON) gets its cases in `tests/core`, with at most one Maya test that the build runs it.
- **New pose check:** a test that only sets control channels and compares world transforms is a pose case, not code. Code is for steps a case can't say: undo, a query, a command, a comparison between two nodes, a value checked midway.
- **Bug fix:** write the failing test first. If the bug can't be fixed yet, put the test in `known/` with `@unittest.expectedFailure` and name the open item in `design/decisions.md`.

### Temp probes become tests

While working out a change, a throwaway mayapy script is often the fastest way to look at what the rig does. That is fine, but a check that only lives in a scratch script protects nothing later. Before a branch is pushed or merged, turn every check a probe made into a suite test, using the rules above. If you are not sure it belongs, list it as a proposed test instead (what it checks, which tier, data case or code).

## Viewport gallery

The suite runs in mayapy, which has no viewport, so it checks control bounds but never sees a control drawn. Batch renders (`mayabatch`, `ogsRender`) draw meshes but skip curves and draw override UI drawables, so they can't check it either. After changing `RigControlNode`'s draw code (guide pins, markers and ghosts) or the shape library, run:

```powershell
cmd /c tests\ViewportGallery.cmd
```

Rig controls are native curves, which have their own manual check, `viewport/curve_gallery.py`: it builds controls of every shape and the `Axis` part colors, and playblasts them. Run it through `viewport/run_gallery.py`, which takes `[PLUGIN] [SCRIPT]`: the plugin path first (the default is `cpp\x64\Release\RigModules.mll`), then `curve_gallery.py`.

It starts Maya with a window (`maya.exe -command`, through `mayalaunch`, which stops it after 5 minutes if it hangs), builds every shape beside a -1 to 1 reference cube with a red line along +X, playblasts ten views, closes Maya and opens the image folder (`%TEMP%\RigViewportGallery\out`). It takes about a minute. Pass a plugin path to check another build. The docstring at the top of `viewport/gallery.py` says what each image should show.

- **Exit code:** 0 when every image was written. It does not judge the images. Look at them.
- **Unattended:** like the suite, it skips `userSetup.py` and turns off the crash reporter, so nothing waits for input.

## Performance scenes

`tools/perf/perf_scenes.py` builds scenes with 50 copies of a rig, animated, to measure playback speed at scale. It is a developer tool and a manual run: nothing here is in `RigTests.cmd` (D36). A full run is long (about 45 minutes with every mode), so run it when a module or constraint type changes, not on every build. `mayapy tools\perf\perf_scenes.py check` runs `check_perf_scene.py`, which takes seconds and confirms the generated rig is still valid, so a slow result is never a broken build. Run it after changing the generator or the plugin's modules.

```powershell
mayapy tools\perf\perf_scenes.py human                      # 50 instances of the Human asset, a pose cycle keyed every frame
mayapy tools\perf\perf_scenes.py complex                    # 50 instances of a generated 420 joint, 103 constraint rig (526 controls, 112 of them with no joint, D57) with FkChain, FkHierarchy (6, D71), SingleJoint (6, D87), Aim, TwoBoneIk (12 limbs), split limbs (8, a TwoBoneIk and an anchored Ribbon each, D80) and Ribbon (7) modules, with a -90 to 90 range of motion and the limbs' blend, stretch, soft, and pin keyed, and the split limbs' twists, elbow softness, sine and volume too
mayapy tools\perf\perf_scenes.py complex --count 20 --attachments 4   # the same with 4 attachment rigs (D55) built onto each rig, saved as complex_x20_at4.mb: bench it beside complex_x20 for what attachments cost (the floor has none, so the 1.5 times check stays on 0)
mayapy tools\perf\perf_scenes.py complex --count 20 --fk-style   # the same with an fk chain on every ribbon (D59), saved as complex_x20_fk.mb: bench it beside complex_x20 for what the chain costs
mayapy tools\perf\perf_scenes.py floor                      # the same scene with native transforms and joints only: bench it beside complex for the 1.5 times check
mayapy tools\perf\perf_scenes.py bench tools\perf\out\complex_x50.mb   # evaluation only: no viewport, parallel (--all-modes adds serial and DG)
mayapy tools\perf\perf_scenes.py gui tools\perf\out\complex_x50.mb     # real playback in a Maya window: eval mode, viewport on and off
mayapy tools\perf\perf_scenes.py profile tools\perf\out\complex_x50.mb --frames 10   # where the time goes, from Maya's profiler, in a Maya window
```

- **Output:** scenes, the generated skeleton and the generated template go to `tools/perf/out` (ignored by git). `--count` and `--frames` change the size, and `--asset-dir` points `human` at the asset folder (`skeletons/default/skeleton.json` and `rigs/human/`, the layout of D54).
- **The goal** (D36, amended and signed off 2026-11-11) is 30 fps, 1:1 playback, for 20 of the complex rig (`complex --count 20`, then `bench tools\perf\out\complex_x20.mb`). The 50-rig scene (the default `--count`) is the stress benchmark: report its fps, and compare it with the native floor (no tool yet, so a manual comparison, within 1.5 times). Frame time is linear in rig count, so the floor on the author's machine is about 40 ms for 50 rigs (80 ms measured for 100), which is why 30 fps for that many rigs is out of reach. `floor` builds the native floor of the same scene (the same controls, the skeleton's joint hierarchy, the same keys, no rig layer), so the 1.5 times check is `bench` on `complex_xN.mb` and `floor_xN.mb` in one session. `bench` times parallel evaluation (the mode that counts, D36), prints PASS or FAIL against `--target-fps` (default 30) and exits 1 on FAIL. Timings drift by up to about 30% between sessions on the same scene, so compare numbers from one session, and the machine has 8 physical cores (16 logical). `--all-modes` adds serial and DG, which are much slower to run. When a module or constraint type is added, add many instances of it to the complex rig (`chain_specs`, `aim_specs` and `limb_specs` in `perf_scenes.py`) in the same change and run `bench`.
- **`bench`** stops after `--max-seconds` (default 300) and reports the rate it measured, so a scene far under the target fails in 5 minutes instead of running on. It steps the time with `MAnimControl`, times it with `perf_counter` over `--passes` passes after a warm-up, and pulls every chain tip's world matrix, in each evaluation manager mode (`off` is plain DG, which only evaluates what is pulled). That is evaluation only, with no viewport and no UI, so its numbers are an upper bound on playback speed. A Maya window measured several times slower on the complex scene.
- **`gui`** starts `maya.exe`, steps through the frame range as fast as it can (a redraw per frame), drops the first 1.5 seconds, and prints the frame rate per evaluation manager mode, with the viewport drawn and with it hidden. Close other heavy programs first, and don't run the suite at the same time.
- **`profile`** starts `maya.exe` through `profile_gui.py`, in parallel evaluation with cached playback off, and records Maya's profiler. It times each part without the profiler, then records it, and prints the plugin's own events (the `RigModules` category) in full plus the top events by total time. Node events are grouped by node type and attribute (`rigControlNode worldMatrix`), so 20,000 controls make one row. The parts are: a shape edit on one control (a check that the plugin's events record, so an empty table means no calls), selecting one rig's controls and then every control, and playback with the viewport drawn, suspended, with joints hidden and with controls hidden. `--frames` sets the playback length and the number of selection toggles (default 20). `--plugin` compares two builds. Build the other one in its own git worktree, never with a redirected `OutDir`. Durations from worker threads add up past the wall time, so compare rows with each other and take frame times from the unprofiled lines.

## Gotchas

- `cmds.namespace(add=..., setNamespace=...)` is undoable and clears the redo queue. Between an undo and a redo, use `om.MNamespace` instead.
- A Maya command error arrives as a `RuntimeError` whose text is everything the command passed to `displayError`. `assertMayaError` checks that text.
