# Ribbon end follow: the head's twist reaches an fkStyle neck (proposal, extends D56, D59, D75)

**Status:** signed off by the author 2026-12-01 (D82). Steps 1 (the reorder), 2 (the follow term in `RibbonMath`, with closed-form tests), 3 (the input attributes, the `endFollow` plug, the blind array `blindSocketMatrix`, the validator and Maya tests) and 4 (the inverse: `ModuleInverseInput::endFollowJointWorld` and `endFollowRestWorld`, found from the connection; the end control keeps its fallback twist) of section 9 are built and the filtered suite passes; steps 5 and 6 are not started. Step 4's tests pose the neck on its start control: the fk controls have no joints, so a bend posed on one comes back spread over the end controls, which is valid but was not checked against the build before this change. Built names: `endFollowConnected`, `endFollowMatrix`, `endFollowRestMatrix`, `blindSocketMatrix`. A saved scene's older Ribbon nodes get no upgrade: a rig is rebuilt from its template (author, 2026-12-01), and `argUpdateTable` covers template arguments only, which this adds none of. Not tested: a mirrored neck and a scaled end control. Phase 0 (reading the code, 2026-12-01) is folded into this page. The author's accepted point: **the head holds a restored twist** (section 7). Everything about the code below is from reading `RibbonModule.cpp`, `RibbonMath.cpp`, `RibbonSolve.cpp`, `RigModule.cpp`, `RigBuild.cpp`, `RigInverse.cpp`, `RigTemplateValidation.cpp` and `TwoBoneIkModule.cpp`, not from running a scene. Section 9 lists what only a build and a test can answer.

## 1. Animator-facing problem

A human neck is an `fkStyle` Ribbon (FK controls for posing, IK controls on a curve, bind joints on the curve). The head is an FkChain above it. The animator expects:

- the neck's FK controls carry the head (turn the neck, the head goes with it),
- the head's own twist (turning it left and right) eases down the neck, with none of it at the base and all of it at the head, as a shoulder's twist eases down the arm (`ribbon-twist-follow.md`).

Today the second one is impossible, three ways:

1. **An `fkStyle` ribbon has no `end` plug.** The end rides the fk chain, `RibbonModule.cpp:89` skips the plug, and a template that connects `end` fails the build (`docs/modules.md`).
2. **The solve ignores the end plug even if it existed.** `RibbonModuleNode::compute` passes the identity for the end delta when `fkCount > 0` (`RibbonModule.cpp:266`). The twist the end takes from its plug (`extractTwist(input.endDelta)`, `RibbonMath.cpp:223`) is then always 0.
3. **The head can't hang from the neck's end and also feed it** as the module graph is declared today: the neck would read the head, the head would follow the neck, and the validator rejects the loop (`RigTemplateValidation.cpp:209`, "cycle through parentStructure and constraint drivers").

Workarounds today are a module with special behaviour (what the author wants to stop doing) or a non-fk neck, which loses the FK controls.

## 2. Does something existing cover it?

- A non-fk Ribbon already does this: its `end` plug hangs from the head and the follow term twists the ribbon (`ribbon-twist-follow.md` section 9). It has no FK chain.
- A `Twist` constraint on the end plug is the same idea and needs the plug. An fk ribbon has none, and a constraint can only target a child plug (`control-constraints.md` generalizes that).
- `twistRamp` (D75) shares out the fk chain's own roll. It never reads another module.

So the gap is one input on the fkStyle Ribbon.

## 3. Why there is no loop, and so no new socket

In the fk path the end ik control's frame is `frameMatrix(spline, table, knotU[last], angle)` with `angle = fkRollShare * fkRoll` (`RibbonMath.cpp:471`, `:474`). The ends' ramp is 0, so the end control's world depends on the fk chain, the base curve and its own local, and never on the end twist. The end twist enters only through the interior ik controls (`twists.at(u)`, `:471`) and the detail curve (`twistOut[count - 1]`, `:631`), which is to say the interior controls and the bind joints.

So the head can hang from the existing `neck.end` (or `neck.index_<last>`): the value it follows does not depend on what it feeds. The loop is a declaration problem (every module input affects every module output), not a maths problem, and it is solved by saying so (section 5). No `endBase` socket is added and nothing changes for an animator who never connects the new input. (An earlier draft proposed `endBase`. Reading the code showed the end socket already is that frame.)

## 4. Proposal: an optional `endFollow` input

An `fkStyle` Ribbon gains an optional, control-less child plug, **`endFollow`**, whose input is a world matrix, normally the head's own socket. The ribbon adds the head's twist about the neck's axis to the end's total twist:

```
endTwist = pickTwistBranch( extractTwist(local_end) + extractTwist(followMotion), params.endTwist )   (superseded by D89: the offset is added instead)
```

`followMotion` is the plug's world relative to the end control's world (`end`), against the same pair at rest, conjugated by the end's rest rotation as `RibbonSolve.cpp:54` already does for `endDelta`. It is measured against `end`, not taken as the plug's own delta: the head rides `end`, so its raw motion already contains the end control's twist, and counting it again would double that twist. The ramp stays linear and starts at the start control's twist, so the head's twist is 0 at the base and full at the end, on top of the fk roll (`fkRollShare`, D75), which is added per ik control as before (`RibbonMath.cpp:473`). `twistRamp` still shapes the fk roll, not the follow.

- **Built as input attributes, not a child plug array element,** the way TwoBoneIk's `ikTarget` is (a matrix and its rest, found from the connection). Section 6 says why. `ModulePlugInfo` already expresses it (`hasControl` false, `optional` true, `required` false, `blindSockets`), `RigBuild.cpp:447` skips an optional plug with no entry and `:452` accepts a matrix entry alone for a plug with no control, so the validator and the build need no change for the plug itself.
- **Not constrainable:** `allowsConstraint` false. The input is a socket matrix, and a constraint would hand it a motion from another rest.
- **Optional:** with no template entry the input stays unconnected and the follow is 0, so every existing `fkStyle` ribbon is unchanged.
- **Only with `fkStyle`:** a non-fk ribbon already has `end`. Naming `endFollow` in a non-fk template is an error that points to `end`.
- **Order inside the solve:** today `endTwists` is computed first (`RibbonMath.cpp:1038`) and `evaluateControlsInternal` takes it as an argument. The change is an order, not a second solve: fk composition, base curve, end frame, follow, twists, interior controls, detail.

## 5. The cycle: a blind output array

The validator's rule is that a module's every input affects every output, except through a plug that declares `blindSockets` (`RigTemplateValidation.h:50`). `endFollow` declares the sockets the head can hang from as blind: `start`, `index_0`, `index_<last>`, `end` and every `fk_<n>`. That needs real independence, not only a declaration, and TwoBoneIk is the pattern:

- **An output array of its own** (`aHandleSocketMatrix` there, `TwoBoneIkModule.cpp:431`): the blind slots (ik slot 0, ik slot `controlCount - 1`, the fk slots) are written to it, `attributeAffects` leaves `endFollow` out of it, and `RigModuleNodeBase::getSocketMatrixPlug` (`RigModule.cpp:385`) picks the array by slot index. Socket names and slot indices do not change, so only that function changes for existing sockets. The attribute name is new public API (proposed `blindSocketMatrix`, open question 3).
- **A blind compute** that composes the fk chain, the base curve and the two end frames, and stops. It skips the detail curve, the interior controls and `endFollow`.
- **Direct readers:** none for the Ribbon in `cpp/`. Constraints and the build go through `getSocketMatrixPlug`. The tests that name `outputSocketMatrix[n]` use FkChain, Layout, Aim, ReverseFoot and TwoBoneIk. `module_contract.py:30` lists the output arrays and takes the Ribbon's new one, skipping it for modules without it as it does for TwoBoneIk's handle array.
- **The other sockets** (`index_1` to `index_<last-1>`, `bind_<n>`) do depend on `endFollow`, and the validator already treats them so. A template that hangs the head from one of them still fails with the cycle error.

## 6. Template

```json
"parentStructure": {
  "neck.start": "spine.end",
  "head.start": "neck.end"
},
"matrixParentStructure": {
  "neck.endFollow": "head.start"
}
```

The input has no control, so there is no DAG parent. `matrixParentStructure` gives its source. The plug name `endFollow` is the only new template name.

## 7. The inverse (D41): the head holds the twist

**Order.** Because `endFollow` is not a child plug array element, the inverse's module sort (`RigInverse.cpp:544`, which orders by the child plugs that feed a module) sees no loop between neck and head. A child plug fed by the head would stop the sweep with "feed each other in a cycle" (`:584`). `ikTarget` avoids it the same way: it is found from its connection (`:779`), not from the plug list. The neck's inverse takes the head's twist from the clip: its input gets `endFollowJointWorld`, the clip joint of the slot the input's source socket names, as `ikTargetJointWorld` does for the foot. No pre-pass and no second run of the neck.

**The restore is underdetermined, and a convention fixes it (the author, 2026-12-01).** The neck's last bind joint and the head joint carry the same total twist `T = X + L`, where `X` is the end control's own twist and `L` the head control's twist relative to `end`. Moving twist between `X` and `L` leaves every joint where it is, so the joints cannot say which control held it. **The head holds it.**

- The neck's end control keeps its fallback twist (the sidecar's value, else rest) and takes its swing and position from the last bind joint as today.
- The follow is measured from the head joint against that end frame. The head's local comes out the same way (`localFromWorld` against `end`).
- The end bind joint's tweaker takes whatever the last bind joint still differs by.
- **Why.** It is what the animator did: they turned the head. It is deterministic and needs one pass. The alternative, putting it on the neck's end control, makes the head's local zero and loses the pose's meaning.
- **Cost.** A clip whose neck-end twist and head twist disagree ends up as tweaker motion on the neck end, not as a key on the end control. The pose is reproduced. Only where it lives differs.
- **No head joint** for the input's source: no follow, and a warning.

## 8. What changes for users

- **Names:** one addition to the template (`endFollow`) and two to the node (its two input attributes, named after `ikTarget`'s), plus the new blind output array. No rename. Saved poses, animation, shape files and exports are unaffected: no control or channel changes.
- **Rigs built before:** no `endFollow` entry means no follow, and they behave as before. A rig built before the new array exists needs its Ribbon module nodes to carry it: this is a node attribute, so a scene made before must be rebuilt. Phase 0 did not check how the repo handles a new output attribute on a saved module (open question 4).
- **Mirror (D28):** `matrixParentStructure` ids swap sides like `parentStructure`. A test confirms it.
- **Perf:** one `extractTwist`, one relative frame and a second small compute per fk ribbon. `bench` on a perf rig with a neck, reported against D36.
- **Limits for the docs:**
  - (Superseded by D89: `endTwist` adds the turn as an offset.) Past 180 degrees the follow wraps, and the existing `endTwist` secondary picks the turn (the same limit as `ribbon-twist-follow.md` section 5). A head turning 100 degrees each way is well inside it.
  - The follow is the head's twist about the neck's own X axis relative to `end`. A head tilting sideways does not twist the neck.
  - The head can't be a space of a socket that depends on `endFollow` (`index_1`, a `bind_<n>`): the validator says so. Its spaces are the body's (chest, world) and `neck.end`.

## 9. Implementation plan (steps 1 to 5 built, step 6 not)

Each step is a commit checkpoint: the build and the suite filtered to the area through `maya-runner`.

1. **Reorder, no behaviour change.** In `RibbonMath`, compute the end frame before the twists. With no follow connected the results are identical: the golden snapshot and the existing ribbon tests hold unchanged. This is the check that the reorder is safe.
2. **The follow term.** `Input` gets the end-follow matrix and rest. `endTwists` adds `extractTwist(followMotion)`. Closed-form `RibbonMath` tests: 0 at rest, `T * u` on a straight neck, 0 for a body-only rotation, the fk roll and the follow add.
3. **The input and the blind array.** The two attributes, the `endFollow` plug info (optional, no control, blind sockets), the blind output array and its compute, `getSocketMatrixPlug`'s branch, the pass-2 connection (copied from `ikTarget`'s), `attributeAffects`. Tests: the head on `neck.end` builds, on `neck.index_1` fails with the cycle error, a mirror test, the `ModuleContract` with the array.
4. **The inverse.** `endFollowJointWorld` on `ModuleInverseInput`, found from the connection like `ikTargetOf`, the end control's twist held at its fallback and the follow measured against it. Round trips of a posed neck and head at T = 60, 170 and -170 degrees, a clip whose two twists disagree, a head with no joint.
5. **Docs and decision.** `docs/modules.md` (Ribbon plug and socket tables, the neck example and its test in `test_docs_examples.py`), `docs/templates.md`, `docs/source-map.md` if a file is added, and the decision entry once the author signs off the whole page.
6. **Perf.** Necks on the perf rig and one `bench` run, since this adds evaluation work to a module (the author's rule: run `bench` when the cost could change).

What only a build and a test can answer: that the reordered evaluate gives the same values with no follow connected, that Maya's graph accepts the head on `neck.end` and `neck.endFollow` together once the arrays are split, the follow's cost, and whether a Python caller reads a Ribbon's `outputSocketMatrix` directly (`mayadev-callsites` has not been run).

## 10. Maintenance added

One optional input, one output array with its compute, one term in `RibbonMath`, one `Input` field, one input on the inverse, one `matrixParentStructure` entry in the neck template. No new node, channel, control attribute, command or socket name.

## 11. Not chosen

- **A combined neck and head module.** It hides the same dependency inside one node and adds a module with behaviour only a neck has. The loop is a declaration problem, fixed here for every fk ribbon: a tail with a tip, a spine with a head.
- **An `endBase` socket, or hanging the head from `fk_<last>`.** The existing `end` socket is already the frame without the follow (section 3). `fk_<last>` would ignore the end ik control's posing and count the fk roll twice.
- **A child plug array element for `endFollow`** (like the anchored form's anchors). The inverse's sort would see the neck and head feed each other.
- **A `Twist` constraint on a new fk end plug.** A constraint needs a control to host its `space` attribute and takes the plug's own parent too. The follow needs neither.
- **Reading the head's twist in `twistRamp`.** `twistRamp` shares the fk roll. Mixing in another module's input makes one key mean two things.
- **Putting the restored twist on the neck's end control.** Section 7.

## 12. Open questions

1. Should the follow get its own shaping (a `followRamp`), or stay linear with the fk roll shaped by `twistRamp` as now?
2. Is `endFollow` the right name? (Rejected: `headTwist`, which names a use and not the input.)
3. The names of the blind output array (`blindSocketMatrix`?) and the two input attributes. TwoBoneIk's are `handleSocketMatrix` and `ikTargetMatrix`, which name what they hold.
4. How a saved scene gets a new output attribute on its Ribbon nodes: the repo's rule for it was not checked.
