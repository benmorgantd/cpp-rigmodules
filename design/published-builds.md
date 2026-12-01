# Building from a publish (proposal)

**Status:** Decided (author, 2026-12-01) as D81. Nothing built. Touches D29, D32, D33, D54, D70 and D73. The author's answers to section 6: markers are copied into the publish (the working file stays asset-level); the version is a computed ordinal plus an optional label; `publish=` is explicit; no `.ma` is published, so section 3.5 is dropped and the rig is always rebuilt. One question stays open: how a shot holds a rig built from a publish (D32's amendment).

## 1. The gap

`publishing.publish_rig` and `publish_look` (D70) copy a rig's and a look's inputs into a new folder under `rigs/{rig}/publish/{id}/` and `looks/{look}/publish/{id}/`. Nothing reads them back except the breaking-change check and the registry's `latestPublish`. `assettools.build_rig` and `apply_look` read the **working** files through `asset.path(...)`. So a publish is a snapshot nobody can build from, and "go back to publish X" does not exist.

## 2. Answers to the open questions

### Markers: yes, copy them

Markers are asset-level (D73: one `markers/markers.json` per asset, not shared), but so is a skeleton, which can even belong to another asset, and `rig_inputs` already copies it as `skeleton.json`. The test for "goes in the publish" is not who owns the file. It is: does the build read it, and does changing it change the rig or animation? Markers pass both:

- `_build_rig_nodes` passes `markers=` to `createRigFromTemplate` when the file exists.
- D73: a pivot change changes animation, which is why the rig and every pose and ControlAnim file carry `markersHash`.

Without them, rebuilding an old publish today would silently use today's pivots, and the rebuilt rig would carry a different `markersHash` than the animation made on it.

Change: `rig_inputs` adds `markers.json` when `asset.file_exists("markers")`. Publishes made before this change have none. Building one of those uses no markers and warns, instead of picking up the working file.

Open point: `markers.md` says `rig.json` may name the markers file "like a skeleton", but `_build_rig_nodes` reads the asset-level path. Settle one rule before building (I would keep asset-level, since D73 says one per asset).

### Why not a static Maya file? It is not ruled out, it is just not written yet

I mis-stated this earlier. D32 says animators **reference a published rig file**, with the namespace stripped on save, and `docs/assets.md` says the built scene "is not written by this step yet". So the file is planned. What D32 also says is "the rig is regenerable: the template and its component files are the source of truth, and a rig can be deleted and rebuilt from the published version at any time". The two jobs are different:

| | Component copies (built) | Built `.ma` (planned, D32) |
|---|---|---|
| Job | Source of truth: audit, rollback, rebuild, diff against the next publish, rebuild under a newer plugin | What a shot references |
| Plugin dependency | Needs the plugin to build | Needs the plugin only to evaluate, and its nodes are stamped with `pluginVersion` and `moduleVersion` |
| Goes stale | Never: update tables (D33) run on read | Yes: an update means a new publish, then moving the reference (D32) |

So the `.ma` is a **derived artifact of the components**, not an alternative to them. If it is ever lost or the module versions move on, it is rebuilt from the components. The proposal below builds the components path first, because the `.ma` publish is then "build from this publish, strip the namespace, save", and it is verified by the same build.

## 3. Proposal

### 3.1 What a publish records (`publish.json`)

Already: `id`, `user`, `formatVersion`, `inputs`, `breakingChanges`. Add, filled by the Maya side when it publishes from a built rig:

| Key | From | Used for |
|---|---|---|
| `pluginVersion` | `getRigInfo` | Warn when the open plugin is **older** than the publish's. A newer plugin runs update steps (D33) |
| `rigVersion` | template `rigVersion` | Display |
| `moduleVersions` | each module's `moduleVersion` in the rig | Same check, per module, so the message names the module |
| `formatVersions` | template, shape file, weight files, markers file | Say which update steps will run on a rebuild |
| `markersHash`, `skeletonHash` | the rig | Compare with the rebuilt rig: a mismatch is a status, never an error (D70) |
| `look` (look publishes) | `look.json` | The skeletons it fits |

"Works if you go back" then means: **building an old publish with the current plugin runs the update tables and produces a rig whose control and channel names are unchanged.** It is not a promise that the old plugin binary is around. That is the D33 commitment, and this makes it testable (section 5).

### 3.2 A clear version

The id (`20261108T142012Z_bmorgan`) stays the identity (D29 rejected sequential numbers because they collide and changelist numbers because they renumber). Proposal: show a **display ordinal computed from the sorted ids** (`v3`, newest last), never stored. Rejected: storing it, since two people publishing in parallel would both write `v4`. Decision for the author: is a computed `v3` enough, or do you want a hand-set label in `publish.json` (`"label": "pre-playtest"`)? I recommend the computed ordinal plus an optional label.

### 3.3 Commands

All in `bmaya.maya.assettools`, none in C++:

```python
bmaya.maya.assettools.build_rig(asset_id, rig, look=None, namespace=None, parent_rig_root=None,
                                publish=None, look_publish=None)
```

- `publish=None` keeps today's behavior: the working files.
- `publish="latest"` or an id builds from that rig publish folder. It stamps `publishVersion` on the rig root, which the field already exists for.
- `look_publish` builds the look from a look publish the same way. `look_publish` without `look` is an error. The default look follows the same rule as today (`default`), but from the working files unless a publish is named. A rig publish never implies a look publish, because they are published separately.
- The check `look_fits(look, rig)` runs against the **published** skeleton copy, so a look publish that does not fit a rig publish fails before anything is created, as it does now.

`apply_look(node, look, publish=None)` gets the same argument and stamps the look publish id into the rig's `look.publishVersion` (the field is in the `getRigInfo` and `setRigLook` shape already).

Implementation: `_build_rig` and `_build_rig_nodes` ask `asset.path(kind, owner)` for each file. The least invasive change is a small `Sources` object with the same `path()` and `file_exists()` that resolves into a publish folder (`skeleton.json`, `template.json`, `rig.json`, `shapes.json`, `postops.py`, `markers.json`, and `model/`, `weights/`, `textures/`, `shaders/` for a look). The build code takes it instead of the `Asset`. The skeleton of another asset is already copied into the publish, so a published build never reads the other asset's files.

A listing command for the editor and scripts: `bmaya.core.asset.publishes.list_ids` and `info` already exist. Add `describe(asset, kind, name, id)` returning the display ordinal, the user, the time, the versions above and whether the open plugin can build it.

### 3.4 Failure modes

- Publish folder missing a required input: error naming the file, nothing created (the skeleton copy is required, as `publish_rig` already insists).
- Plugin older than `pluginVersion` or any `moduleVersion`: error naming the version. Newer plugin: info line naming the update steps that ran.
- Update step fails: the build fails with the step named. Nothing is left in the scene (same as D70's failed-swap cleanup).
- Rig publish and look publish disagree on the skeleton: error before the build.
- Attachment rigs (D55): the parent is built from its **latest publish** when `publish` was given, else the working files, as today. A parent already in the scene is used as is.

### 3.5 The `.ma` publish: dropped (author, 2026-12-01)

Building is fast, so no built scene is stored. `docs/assets.md`'s "not written by this step yet" becomes "never written" when this is built. Optional later, without a `.ma`: have `publish_rig` do a trial build from the new folder in a scratch scene and refuse the publish if it fails, so a publish is known to build.

**Open:** D32 had shots reference the published file. With none, a shot either builds the rig into the shot scene, or builds it once into a local cached `.ma` that the shot references (which keeps D32's reference edits and namespace strip). The first is simpler. The second keeps the shot file small and the rig read only. A third (author, 2026-12-01): the shot holds no rig and is rebuilt on load from animation data, the rigs' publish ids and referenced environments. No decision. Shots are designed later. What this page guarantees them is only that `build_rig(publish=..., look_publish=...)` is deterministic and fast.

## 4. Names and the mayadev boundary

No control, channel or socket names change. Public additions: the `publish` and `look_publish` arguments, the `publish.json` keys above, and `markers.json` in a rig publish. Existing calls keep working, so no mayadev call site breaks. The work lands in mayadev (`assettools.py`, `publishing.py`, `publishes.py`, the Asset Editor), which per the boundary rule I propose and do not edit.

## 5. Tests

- A publish builds back to a rig with the same control and channel names and the same `skeletonHash` and `markersHash` as the one it came from.
- Edit the working files after a publish, then build the publish: the rig matches the publish, not the working files.
- Add a joint and a marker after a publish: an older publish still builds, with its own markers.
- A fake older publish whose template has `formatVersion` below current builds through the update table.
- A look publish that does not fit a rig publish fails before any node is created.
- `markers.json` in the publish; a publish without one warns and builds with no markers.

## 6. The author's answers (2026-12-01)

1. Markers are copied into the publish. The working file stays asset-level: the publish is the rig-level snapshot, so no move is needed. A move is worth it only if two rigs of one asset need different markers. The `rig.json` key `markers.md` mentions is still unsettled and is not needed by this.
2. Version display: a computed ordinal plus an optional label.
3. `publish=` is explicit.
4. No `.ma` publish.
