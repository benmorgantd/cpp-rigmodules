# Proposal to mayadev: the guides file handler, guide panel and presets (D93 phase 4)

**Status:** Built 2026-12-04 on the mayadev branch `guides-phase4` (`aec2e66`, committed, not pushed or merged), at the author's request. Differences from this proposal: the project file went to version 5 with an update step (not a `setdefault`), `saveRigGuides` had no `guides` flag so RigModules gained one (`c8d4e57`), the user presets live in `<project>/presets/rigging/guides` (the author's answer to question 1), a name in both sources shows twice (question 2), and the tab has the guide tree, Duplicate, Mirror On and Off, Fit Lengths, Make with a preview, and presets, but not a New Guide kind picker, an attribute editor, or pin insert and remove. Not run in a GUI Maya. The text below is the original proposal.

mayadev depends on RigModules, never the reverse (D24), so this page says what RigModules provides and what mayadev adds.

Source: `design/skeleton-guides.md` sections 3 (attributes), 11 (the file) and 14 (phases).

**Decided by the author (2026-12-04):**
- A guides file is **one per skeleton**: `skeletons/{skeleton}/guides.json`.
- The panel is **a tab in the asset editor**, in a scroll widget.
- Presets are **content, not code**: a preset added from the tool never causes a repo change or a push (section 4).

## 1. What RigModules already provides

| Need | Provided by |
|---|---|
| Write the scene's guides to a file, whole or some of them | `cmds.saveRigGuides(file=..., guides=[...])`, returns the number of guides written |
| Read a file into the scene, whole or partly | `cmds.loadRigGuides(file=..., guides=[...])`, returns the first pin of each guide loaded; loading a Left guide with `mirror` rebuilds its Right follower |
| List guides and their state | `cmds.getRigGuides(...)` |
| Make or edit a guide | `createRigGuide`, `insertRigGuidePin`, `removeRigGuidePin`, `fitRigGuideLengths`, `duplicateRigGuide`, `setRigGuideMirror` |
| Skeleton and markers from guides, with a report first | `createRigSkeletonFromGuides(query=True)` then the real call; `createRigMarkersFromGuides` |
| Typed attributes act | `jointCount` and `mirror` typed on the solver run their command on idle, undoable, so a panel sets attributes directly |

A preset is a guides file. Nothing in the file format changes for presets.

## 2. The file handler (small, mechanical)

1. **`project.py`**: add `"guides": {"path": "skeletons/{skeleton}/guides.json"}` to `DEFAULT_PROJECT["fileTypes"]`, owned by the skeleton as `skeleton` is, and a `setdefault` beside the one for markers so older projects gain it.
2. **`assethandlers.py`**: `RigGuidesHandler(handlers.FileHandler)` beside `RigSkeletonHandler`, registered in `register()`. `save(asset, path, guides=None)` calls `cmds.saveRigGuides` and raises when there are no guides. `load(asset, path, guides=None)` calls `cmds.loadRigGuides` and returns the names.
3. **`assettools.py`**: `save_guides` and `load_guides` beside the markers ones.
4. **`assetfiles.py`**: `GuidesAction(FileAction)`, key `guides`, owner kind `skeleton`. Blocked messages: "There are no guides in the scene." and "The guides are not saved yet." Row tools: Make Skeleton (query first, show the report, then create in place), Make Markers, Select Guides.
5. **Publishing**: guides are an authoring input, not a runtime one, so they are not added to the published file set.

The file records the hash of the skeleton it last made. Loading guides beside a skeleton with another hash is a status, never an error (D70): the row shows it as a note and never blocks.

## 3. The guide panel: a tab in the asset editor

A tab on the asset editor, with its contents in a scroll area so a long guide list and attribute editor never squeeze the window. It uses `bmaya.maya_ui.theme`: dark, flat, icons, no ad-hoc colours.

- **Guide list:** a tree by parent, with side, kind, export and skin as columns. A Right follower is greyed with a link icon and its pins are not editable.
- **Attribute editor:** the selected guide's attributes (design section 3), set by `setAttr` so the channel box and the panel agree.
- **Actions:** New (kind picker), Duplicate, Mirror toggle (`setRigGuideMirror`), Insert Pin, Remove Pin, Fit Lengths.
- **Make:** Make Skeleton and Make Markers run as query first and show the moved, created and unguided joints, then Apply. `removeUnguided` is a separate, unticked checkbox.
- **Presets:** section 4.
- **Status line:** the skeleton-hash note and the solver `warnings` for the selection.

Two PySide gotchas apply (`addAction(text)` and `addMenu(text)` die in a GUI Maya): build actions explicitly and run the GUI check.

## 4. Presets: shipped and user

**Two sources, one search path.** A preset is a guides file in a folder, and the panel lists every folder on a search path:

| Source | Where | Owned by | Changes through |
|---|---|---|---|
| **Shipped** | `content/guides/` in the RigModules repo, found through `RIGMODULES_GUIDES` in `RigModules.mod` | the repo (design phase 5) | a normal commit |
| **User** | a folder outside the repo, proposed as `<project>/presets/guides/` in the asset project, so it travels with the project's other content | the author or the studio | nothing in git: saving a preset writes a file there and stops |

The panel merges the two, marks each preset's source, and a user preset hides a shipped one of the same name only when the user chooses to (a copy, not an override, by default). A user-only setup is the same list with no shipped folder.

**Create a preset from the selection.** In the guide list, select guides and press **Create Preset**. The panel asks for a name and calls `cmds.saveRigGuides(guides=<selected>, file=<user folder>/<name>.json)`. That is the whole of it: no commit, no push, no rebuild. Delete and Rename Preset act on user presets only. Shipped presets are read-only in the panel.

**Loading a preset** calls `cmds.loadRigGuides(file=..., guides=...)` under a chosen parent socket. The rename on load the design's presets section describes is not built: the file's names are kept.

**RigModules question to settle before building this.** A preset saved from a selection can have guides whose `parent` is outside the selection (an arm whose parent is the clavicle that was not selected). I have not checked what `saveRigGuides(guides=[...])` writes for that parent. The proposal is that it is written as `null` and recorded in the file, so the preset loads under any socket the user picks. If the command writes the dangling name today, that is a small RigModules change, made with this phase, and not a mayadev one.

## 5. Order and cost

| Step | Size | Depends on |
|---|---|---|
| Handler and tools (2.1 to 2.3) | about 100 lines, plus tests next to the markers ones in `test_maya_asset_handlers.py` | none |
| The Files row (2.4) | about 60 lines, plus a row test like the markers one | handler |
| The panel tab (3), without presets | the larger part; needs a GUI Maya run | handler |
| Presets (4): search path, list, Create, Load | about 120 lines, plus tests with a temp user folder | panel, and the parent question above |

Do the handler first: it gives save and load in the asset editor and is testable headless.

## 6. Impact

- **Names:** the `guides` file type and `skeletons/{skeleton}/guides.json` are new in mayadev's project file; a project without it gets the default from `setdefault`. The user presets folder is a new path in the asset project.
- **Existing assets, poses, animation, exports:** none.
- **Tests (mayadev):** handler round trip with a failing no-guides case, `DEFAULT_PROJECT` and the old-project upgrade giving the file type, the Files row's blocked messages, preset save to a temp user folder and the merged list. The panel is a GUI Maya run.

## 7. Open questions

1. Is `<project>/presets/guides/` the right home for user presets, or a per-user folder (such as under the user's Maya prefs) that no project owns? A project folder shares presets with the team through the project's own version control. A prefs folder keeps them private.
2. On a name clash, should a user preset hide the shipped one, or both show with their source?
