# Ribbon `ikStart`: a separate matrix parent for the first ik control

Status: signed off by the author's request to build it (2026-12-01), design and plan in this page, decision D86. Built 2026-12-01 in the steps of section 8. Afterwards the source's twist about the ribbon's axis was added to the start twist, so it runs along the ribbon (the D86 amendment): the motion turns ik 0's offset parent matrix, which the start twist, read from the local matrix, did not see.

## 1. Animator-facing problem

An `fkStyle` ribbon (a spine, a neck, a tail) hangs its whole fk chain from the `start` plug, and the first ik control rides the fk base curve at u = 0, so it moves with the chain. When the pelvis is a SingleJoint (a COG, then a pelvis control), the author wants the pelvis to "wiggle" the first ik control, and so the lower ribbon, without turning the whole torso from the bottom up. That needs the first ik control to follow a different parent than the fk chain does.

## 2. Does something existing cover it?

- `matrixParentStructure` already names a socket whose matrix a plug follows when that differs from its DAG parent, but it works per plug, and the ribbon's first ik control is not a plug in the `fkStyle` form: only `start` exists, and it feeds the fk chain (so the whole ribbon).
- A second `start`-style child plug would change the reference-space rule (the first child plug's parent is the ribbon's space) and the inverse's module order. Not chosen.
- `endFollow` (D82) is the precedent: a control-less optional input found by connection. `ikStart` copies its shape.

## 3. What the code does today (read 2026-12-01)

With `fkStyle`, `RibbonMath::evaluateEndControls` composes the fk chain, builds the base curve through it, and puts ik control j on that curve: `controlOPM[j] = ikOffset[j] * frame(curve, knotU[j], roll)`. Only the two end ik controls are built there (the interior ones come in a second step). The solve runs in the space the `start` plug's parent motion carries it out of, and `RibbonSolve` multiplies every OPM by `startDelta` afterwards.

Two facts make `ikStart` cheap:

- Nothing upstream reads ik control 0: the base curve comes from the fk chain, and the interior and last ik controls sit on that curve. So moving ik 0 moves nothing before it, and cannot create a loop inside the module.
- The detail spline the bind joints ride is built from every ik control's world (`RibbonMath.cpp`, `spline.p[j] = origin(output.controlWorld[j])`). Moving ik 0 bends the ribbon near its start, which is the wiggle.

## 4. Proposal: an optional `ikStart` input

- **Behaviour:** ik 0 follows the parent motion of the `ikStart` source instead of the start plug's. The fk curve still defines its frame and rest. At rest, or when `ikStart` names the same socket `start` does, nothing changes.
- **Math (row vectors, as everywhere):** with the source socket's world `P` and rest `R`, and the start plug's parent motion `D`, the motion in the solve space is `M = R^-1 * P * D^-1`. ik 0's solved OPM becomes `OPM0 * M`, so after the solve's final `* D` it is `OPM0 * R^-1 * P`. The shape matches the `endFollow` code (`pFollow->mWorld * startDelta.inverse()`).
- **Plug:** `ikStart`, a control-less optional input like `endFollow`: no control, not constrainable, `fkStyle` only. Set through `matrixParentStructure` (`"matrixParentStructure": { "ikStart": "pelvis_00_M_MOD.end" }`). No DAG change: ik 0 stays where the `start` plug put it, since `inheritsTransform` is off.
- **Attributes:** `ikStartConnected` (bool), `ikStartMatrix` and `ikStartRestMatrix` on the Ribbon node, found by connection like the `endFollow` trio. All three affect `controlOPM`, `jointOPM`, `outputSocketMatrix` and `blindSocketMatrix`.
- **Cycle:** the source must not depend on this ribbon. A pelvis (or any module above the ribbon) is fine. A source that hangs from the ribbon is a module cycle and fails the build, the same as any other plug. No `blindSockets` for it.
- **Blind array:** ik control 0's socket is on the blind array (the `endFollow` pattern), so the array's evaluation must include the `ikStart` motion for ik 0, or a child on `start`/`index_0` would miss the wiggle. `computeBlindSockets` therefore reads the `ikStart` inputs. The fk chain and the last ik control are unaffected.

## 5. Inverse

The end refinement already solves ik 0's local through `solve.mControlOPM[0]` when there is an fk chain. `ikStart` joins it:

- `ModuleInverseInput` gains `ikStartJointWorld` and `ikStartRestWorld` (the `endFollow` pair), filled by `RigInverse` from the joint of the socket that feeds `ikStart`.
- Every `RibbonSolve::evaluate` call in the inverse passes the same `IkStart`, so ik 0's local is solved against the OPM the forward solve will give it.
- The wiggle lives on ik 0's channels and on the source's joint. A source with no joint gives no `ikStart` and a warning, and ik 0 then comes back as if it followed `start` (the same fallback as `endFollow`).

## 6. Template

```json
{ "moduleType": "Ribbon", "name": "spine_00_M_MOD", "shapeType": "Box", "side": "Center",
  "moduleArgs": { "controlName": "spine", "fkStyle": true, "joints": [ ["Center", "spine"], ["Center", "spine_01"], ["Center", "spine_02"] ] },
  "parentStructure": { "start": "cog_00_M_MOD.index_0" },
  "matrixParentStructure": { "ikStart": "pelvis_00_M_MOD.end" } }
```

A ribbon without `fkStyle` that names `ikStart` is a read-phase error that says the plug is an `fkStyle` plug, as `endFollow` does.

## 7. What changes for users

- A new optional plug name, `ikStart`, and three new node attributes on the Ribbon. Saved poses and animation are unchanged: no control or channel is added or renamed.
- An older Ribbon node in a saved scene has no `ikStart` attributes. There is no migration path (the same open question as D82's 4): rebuild the scene.
- Left out, the ribbon is exactly what it was.
- The golden snapshot for `ribbon_fk` is unchanged, because the plug is optional and unwired there. The new fixture is not in the golden.

## 8. Implementation plan

1. **Core.** `RibbonMath::Input` gains `hasIkStart` and `ikStartMotion`. `evaluateEndControls` multiplies ik 0's OPM by it in the fk branch, so `evaluate` and `evaluateEnds` agree. A core test (`RibbonIkStartTests.cpp`): at rest and with the motion equal to the start delta, nothing changes; a motion on ik 0 moves it, the first bind joint and not the fk chain or the last ik control.
2. **Solve.** `RibbonSolve::IkStart { mWorld, mRestWorld }`, a `IkStartPlug` index constant, and `makeInput` builds `ikStartMotion = rest.inverse() * world * startDelta.inverse()`. `evaluate` and `evaluateEnds` take an optional `IkStart*`.
3. **Module.** `RibbonModule`: the three attributes with `attributeAffects`, the `ikStart` entry in `makeRibbonInterface` (fkStyle only, optional, no control), the child plug and the pass 2 callback beside `connectEndFollow`, `compute` and `computeBlindSockets` reading the inputs, and `RigAttr` and `PlugAndSocketNames` names.
4. **Inverse.** `ModuleInverseInput`, `RigInverse` (the source and rest, the input fill, the missing-joint warning) and `RibbonModuleNode::inverse`.
5. **Tests.** A fixture template and skeleton, `RibbonIkStart` behaviour tests (a wiggle moves ik 0 and the bind joints near the start, not the fk chain, the end or the interior controls; `ikStart` on the same socket as `start` changes nothing; a non-`fkStyle` ribbon errors) and an inverse round trip, in `test_ribbon.py`. A validation fixture for the error.
6. **Docs.** `docs/modules.md` (the Ribbon section), `docs/templates.md`, `docs/source-map.md` for any new file, the decision and Index row.
7. **Perf rig.** Not needed: the new work is one matrix multiply and, only when wired, three input reads. `bench` is the author's call.

## 9. Maintenance added

One optional plug, three attributes, one `Input` field pair, one inverse input pair. No new control, socket or channel.

## 10. Not chosen

- A second child plug on the fk chain: breaks the reference-space rule and the inverse order.
- Blind sockets on `ikStart`: the source is meant to be upstream, so a loop is a template error and should say so.
- Moving the base curve's first fk control with `ikStart`: that is `start`'s job, and moving the torso from the bottom up is what the author does not want.
- Applying the motion in world space after `startDelta`: the same result for ik 0, but the detail spline is built in the solve space, so the motion must go in before it.

## 11. Open questions

- Whether the first fk control (the torso's root) should ever follow `ikStart`. Left to `start`.
- `ikStart` on an anchored ribbon: out of scope, the anchored form has no start ik control (D80).
