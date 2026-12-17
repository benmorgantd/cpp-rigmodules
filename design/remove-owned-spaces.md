# Remove the module-owned spaces of the TwoBoneIk pole and settings controls (signed off 2026-12-17, option B, built in D103)

**Status:** signed off by the author on 2026-12-17: option B, existing templates and rigs are not migrated, and `poleParentDefault` is a read-phase error that gives the recipe (D103). Built on branch `unify-control-pipeline`. The driver the pole takes is the IK control's catalog entry (`arm_00_L_MOD.armIK_00_L`), not the `ik` socket, which an own-module constraint still refuses; the text below was written with the socket and is corrected where it names the driver. It amends D52, D90 (the 2026-12-16 amendments), D91, D27, D34 and D41, and replaces the base-layer idea of `owned-space-layers.md` section 3. The reasoning below rests on reading the decision entries (via `decisions-lookup`), the call-site search of mayadev, and `TwoBoneIkSolve.cpp` (`poleDelta`, `settingsDelta`), `TwoBoneIkModule.cpp` (`aPoleSpace`, the `space` channel) and `poleParentDefault`. Section 9 lists the three points the build had to prove; tests hold them.

## 1. The author's request and why

Remove "owned" spaces entirely. A control such as the TwoBoneIk pole sits under its DAG parent. The user makes constraints for any other space. The module-owned `space` enum (`Parent`, `Ik`) and the owned layer go.

Reason: with the owned `Ik`/`Parent` space and a user driver on top (the leg pole driven by the layout end control, say), the user's weight is applied to the owned result. Switching the `space` enum then moves nothing the animator can see while the user weight is 1. Two mechanisms act on one control and one of them hides the other.

## 2. Recommendation (option B): one mechanism, the slot override, with the pole's Ik behaviour as a default driver

- The pole and settings controls stop having a module-owned space. Their natural parent is their DAG parent (the `pole` and `settings` plug's parent socket from `parentStructure`), as an FkChain control's is.
- Their spaces are slot-override drivers, written in the template as a constraint on the control (`targetControl: ["Left", "armPole"]`). That is the path phase 1 (pole) and phase 2 (settings) already built. What goes away is the base: `poleDelta` becomes `SlotOverrideSolve::apply(drivers, Pole, rest, plugParentDelta)` with no `poleFollowsIk` branch.
- **The Ik default is kept as data, not as an enum.** A TwoBoneIk template that wants the pole to follow the hand carries one constraint on the pole with one driver, the module's own IK control (its catalog entry `armIK_00_L`; the `ik` socket stays refused because it is a connection and would be a DG cycle), weight 1.0:

```json
{"name": "armPoleSpace_00_L_CON", "targetControl": ["Left", "armPole"], "mirror": true,
 "drivers": [{"driver": "arm_00_L_MOD.armIK_00_L", "label": "Ik", "weight": 1.0}]}
```

  With one driver the weight is rig data, not keyable (D90): the pole follows the hand in IK, as `poleParentDefault: "ik"` did, and there is no channel to fight a second mechanism. A rigger or animator who wants a switch adds a second driver (the layout end, the COG, the DAG parent's socket): the control then gets keyable `space_Ik` and `space_<label>` weights, and `setRigControlSpace(control, label="Ik")` switches with matching, as for every other constraint control.
- The `poleParentDefault` module argument is retired. `"Parent"` (the default) means no constraint. `"Ik"` means the constraint above. See section 6 for what happens to existing templates.
- The settings control has no enum and no default driver. Nothing about it changes except that it is no longer called owned: it is a plug control with no constraint node and takes slot drivers.

### What this needs in C++

1. **Lift the D91 refusal for the module's own IK control on the pole, and only that one.** D91 refuses own-module drivers on the pole. The IK control's entry is safe in-node: the slot override is applied inside the TwoBoneIk's own loop, from the `ik` control's world, which the node already has. There is no DG edge, so no cycle. Section 9 says what to verify: that the delta of an `ik` driver with weight 1 equals today's `computeDeltaFromRest(rest[Ik], ikWorld)`.
2. **Delete the enum:** `aPoleSpace`, `PoleSpaceLabels`, `eval.poleFollowsIk`, the `ControlSpace` channel on the pole (`addEnumChannel` at `TwoBoneIkModule.cpp:590`, the `{ Pole, ControlSpace, aPoleSpace }` connection at 611, the inverse channel at 749 and 781), `outRest.poleSpace`, and the two `attributeAffects` of `aPoleSpace`.
3. **Delete `ownedControls`, `ownedReasons`, `ModuleArgSchema::OwnedReason`** and their readers (`RigTemplateValidation.cpp` 472 and 641 to 644, `ModuleArgSchema.cpp:929`, `SlotOverrideScene.cpp:64`, `ModuleRegistry.cpp:64`, `RigModule.h:158`, `TwoBoneIkSolve.cpp:351 to 352`). The pole and settings join the slot-override set: `resolveSlotControl` accepts them, as it does now, and the plug path keeps refusing a plug constraint on a plug whose control takes slot drivers (that refusal stays, with the text "use targetControl", but it is no longer about an owned space).
4. **Schema:** drop the `owned` port key and the `owned` control kind. The pole and settings controls are `kind: "slot"`.
5. **Commands and query:** `setRigControlSpace` no longer switches a module-owned enum (its pole branch goes). `getRigControlSpace` keeps its original keys and drops the `layers` key; `rigmodules.query.SpaceLayer` and `ControlSpace.layers` go. The `layers` key was built on this unpushed branch (2026-12-16), so no published API loses it. `matchControlAround` stays, and still serves `setRigConstraintWeights` and the constraint-control path of `setRigControlSpace`; D27's consequence "setting the `space` enum directly does no matching" is deleted with the enum.
6. **Mirror (D28):** the default constraint carries `"mirror": true` like any constraint, so the right side gets its own `ik` driver and weight. The old `space` channel was `mirrorCopy`; a one-driver weight is rig data, so nothing is left to mirror at animation time.
7. **Inverse (D41):** the pole's slot weights come from the sidecar as they do for the FK slot overrides (phase 1 already does this). The owned `space` value leaves the sidecar and the inverse's `Space` channel input.

Net: less C++ than today (the enum, the owned layer, the owned reasons and the `layers` report go; nothing new is added except the one lifted refusal).

## 3. The editor, the rig panel and mayadev

Call sites found in mayadev (`mayadev-callsites`; nothing in `toolsets/`; no hit for `ownedControls`, `ownedReasons` or `matchControlAround`). None breaks at runtime. The owned code goes inert when the schema stops sending `owned`, and then it is dead and its tests fail:

| Where | What | Change |
|---|---|---|
| `core/rigtemplate/graph.py` 159 to 253 | `owned_plugs`, `ControlChoice.kind` "owned", `control_choices` (skips owned plugs), `control_kind` "owned", `weights_note` "owned" branch, validation error 505 to 506 | remove the owned kind and the branch. The pole and settings controls are listed as "slot" |
| `core/rigtemplate/schema.py` 49, 189 to 190, 215 | `Port.owned` | remove |
| `core/rigtemplate/edit.py` 146 to 151, 195, 210 | `_refuse_owned_plug` | becomes the generic refusal for a plug whose control takes slot drivers (the schema says which), or goes if the C++ validator is enough |
| `maya_ui/templateinspector.py` 197 to 206, 230, 246 to 256 | owned tooltip text, `_owned_note` | remove the note and the tooltip's "owned" sentence. The Control chooser stays |
| `maya_ui/templatefields.py` 325 | docstring | one word |
| `maya/rigpanel.py` 67 to 96, 256 to 262, 280 to 296 | `SpaceState.layers`, `user_drivers`, the owned note, `find_control_space` passes `layers` | back to the one drivers list. The Space buttons of a slot-override control are what the panel already shows for any constraint control |
| `maya_ui/rigpanel.py` 245 to 274, 291 | owned buttons and driver sliders from `layers` | one set: the buttons and sliders of the drivers |
| `docs/rigmodules.md` 58 and 81, `docs/assets.md` 84, `docs/tools.md` 261, `docs/rig-template-editor.md` 26 to 28 | the owned text | rewrite |
| tests | `tests/core/test_maya_rigpanel_view.py` 277 to 317 and 459 to 520, `tests/core/test_maya_rigtemplate_constraints.py` 147 to 176, 226 to 247 and 300 to 365, `tests/asset/test_maya_rigpanel.py` 466 to 480 | rewrite for the slot kind and the default driver. The real-Maya pole tests at 466 to 480 drive the Parent/Ik switch and need the new two-driver case |

The RigModules `docs/mayadev.md` was not searched for the owned names (one hit in the count): the boundary page changes with the same commit.

Item 3 of the author's feedback (how the pole's spaces are shown and changed) is answered by this: after the change the pole's spaces are exactly the drivers of the constraint on it.
- **In the editor:** the constraint is a pill on the arm module in the graph, named for what it does (`armPoleSpace_00_L_CON`). The author reads the pole's spaces in its Drivers list, adds a space with Add Driver, changes the default by editing the `Ik` row's driver, and removes the Ik follow by deleting the constraint (the pole then sits under its DAG parent). The weights note says one driver is rig data and two or more are keyable channels. There is no second, hidden space.
- **For the animator:** the rig panel shows the pole's `space_<label>` sliders and Space buttons like any constraint control, and nothing else. With one driver there is nothing to switch.

## 4. Saved poses, animation, templates (names are public API)

- **Removed names:** the pole's `space` channel (`RigAttr::ControlSpace` on the pole), `poleSpace` as a module input, the `poleParentDefault` argument, and (unpushed, so no break) the `layers` key and `SpaceLayer`.
- **Saved poses and animation** that hold the pole's `space` value: D34 makes channels the animation interface and keeps label order append-only, and it does not cover removing a channel. Today a pose with a channel the control lacks is, as far as I know, skipped with a warning, but I did not verify it (section 9). Animation keyed on `pole.space` loses those keys on a rebuilt rig: the keyed Ik/Parent switch in a shot is not reproduced, because the new default constraint has no switch. Your memory note says this is a portfolio project and no legacy rig needs to survive, so the proposal accepts that break and records it in the decision entry, instead of building a migration of keys.
- **Weights channels added:** `space_<label>` channels appear only where a control has two or more drivers, exactly as for every constraint control, so poses saved on a rig with the old pole load onto it with the channels missing (at rest, D34).
- **Templates:** `poleParentDefault` is read-phase handled like the `"Limb"` entry in D80: a template that still writes it fails the read phase with an error that gives the recipe (the constraint above, one line). `moduleVersion` of TwoBoneIk does not change: the author said not to worry about existing templates. The shipped templates (solomon, the test fixtures, the perf rig) are edited in the same change. Nothing is rewritten silently. `tests/maya/fixtures/validation/twoboneik_pole_parent_default_other_value.json` is replaced by `twoboneik_pole_parent_default_removed.json` (the removed key and its recipe).
- **Goldens:** `twoboneik_basic.json`, `ribbon_anchored_arm.json` and `reverse_foot.json` list the pole's `space` channel; each loses a line. They are the three files that mention `ControlSpace`. No golden holds `slotDrivers`.
- **Other tests:** `test_constraints.py` (14 mentions of owned names, including `TwoBoneIkPoleDrivers`), `test_two_bone_ik.py` (5), `test_two_bone_ik_cmds.py` (2), `ModuleArgSchemaTests.cpp` (2), `test_docs_examples.py` (2). `docs/`: `commands.md`, `modules.md`, `python.md`, `source-map.md`, `mayadev.md`, `tests/README.md`.

## 5. Matching on a space change

`matchControlAround` (D27) keeps the control's world matrix across a change by evaluating before and after. It stays, and now serves one family of changes, the weights of a control's drivers (`setRigConstraintWeights` and the Space buttons). The pole's `space` enum switch is the only thing that did no matching on its own path, and it is gone. Nothing new is added.

## 6. Failure modes

- The pole jumps when a weight is keyed and the control's channels are locked: the same limit as every slot override (phase 2, question 2 of section 15 in `owned-space-layers.md`).
- A driver the pole follows that depends on the limb's joints makes a DG loop: the candidate query reports it (D90 phase 3). The IK control's catalog entry is in-node, so the one case the old enum supported stays loop free.
- A rebuild drops user constraints (D90, unchanged). The default constraint is in the template, so it is rebuilt.
- An old rig on disk (built before the change) keeps its `space` channel until it is rebuilt.

## 7. Alternatives

**A. The pole and settings take a plug constraint (a `rigConstraint` node) instead of a slot override.** One mechanism for every plug control, and `ownedControls` goes. Rejected as the recommendation: a constraint node on the pole's own plug whose driver is the module's own `ik` socket would be a DG cycle, because the `ik`, `pole` and `settings` sockets share one output array (`aHandleSocketMatrix`) and Maya's cycle check is per attribute. It needs the pole and settings sockets moved to their own output array (the split that section 4 of `owned-space-layers.md` describes), a golden change for the attribute list, and a plug-path rule for a weight of 0 that I have not read. B needs none of it. If the author wants the constraint node (for the single-mechanism story), A is the second choice and costs that split.

**B2. Keep the enum, and let the user layer replace the owned space when any user weight is above 0.** Smallest change and removes the "does nothing" surprise. Rejected: it is still two mechanisms, and an animator now has a space that is a mode of another space.

**C. The module builds the default constraint itself in the read phase from `poleParentDefault`.** Keeps old templates building with no edit. Rejected: the pole's default space is then rig data the author cannot see or edit in the editor, which is the owned space again with a different name. The read-phase error with a recipe keeps it visible.

**D. Keep `poleParentDefault` as a key that the editor's Add module flow turns into the constraint.** Same visible result as the recommendation, but the argument lingers in the schema. Rejected on simplicity; the recipe is one line.

**E. Add an `Ik` label to the enum next to `Parent` and a third label `User`.** Rejected: the user's drivers become a mode of the owned space, not a space.

## 8. Decision entries (when signed off, one commit with the code)

A new entry amending D52 (retires module-owned spaces and `poleParentDefault`), D90 (the two 2026-12-16 amendments: the pole and settings take slot drivers with no base layer), D91 (an own-module `ik` driver is allowed on the pole), D27 (no enum, so no "does no matching" consequence), D34 (the `space` channel is removed, a stated break) and D41 (the sidecar's owned space). Index rows for each. D28 needs no change. `design/owned-space-layers.md` gets a status line that sections 3 to 6 and 15.1 are superseded for the base layer, and `design/README.md` gets this page's row.

## 9. Proved by tests in the build (D103)

1. The slot-override delta for an own-module `ik` driver at weight 1 equals `computeDeltaFromRest(rest[Ik], ikWorld)`, including the pole's rest, and the inverse round trip holds. A test against hand-worked worlds, as `TwoBoneIkPoleDrivers` does.
2. How a saved pose with a channel the control lacks loads (skipped with a warning, or an error). If it errors, the pose loader needs the skip first.
3. D91's reason for refusing own-module drivers on the pole (the pole control has no rotate channels, so a driver that turns the frame turns the pole in the world). The `ik` driver turns the pole when the hand rotates, which is today's `Ik` behaviour, but the phase 1 rule was written for the general case and the author should confirm it is fine to make the one exception.

## 10. Questions for the author (answered 2026-12-17)

1. Option B (slot override, default `ik` driver in the template) or option A (plug constraint, which costs the socket split)? **B.**
2. Should the default pole constraint have two drivers (Ik and the DAG parent) so the animator keeps a keyable Ik switch, or one driver (a fixed follow) as proposed? Two drivers give `space_Ik` and a second weight channel and change what the pole does at rest. **One driver.**
3. Accept that animation keyed on the pole's `space` loses those keys, and that a template that writes `poleParentDefault` becomes a read error with a recipe? **Yes, and do not worry about existing templates or rigs.**
4. Are the settings control's drivers worth keeping now that it has no module space to switch? Dropping phase 2 as well would remove more code, but the author signed it off on 2026-12-16 as a way to follow the chest. **Keep them.**

## 11. Phases (after sign-off, one commit each)

1. C++: lift the `ik` refusal, delete the enum and the owned set, schema `owned` key and `layers`, goldens, shipped templates, the version bump and the read error. Build and the filtered suite through `maya-runner`.
2. Python package: `query.py` (`layers`, `SpaceLayer`), the commands doc.
3. mayadev (call sites in section 3), one commit in that repo, tests via mayapy offscreen.
4. Docs pass and the decision entries (one commit with phase 1, as `design/CLAUDE.md` says).
