# CLAUDE.md: cpp-rigmodules

Maya 2026+ C++ rigging plugin with a Python front end. Repo: https://github.com/benmorgantd/cpp-rigmodules

The author is a senior rigging technical artist (AAA background, advanced Maya, Python and C#). This is their first large C++ project. Skip basic rigging and Maya explanations. Explain C++ idioms only when a choice is non-obvious. Be direct, and avoid clichés and flattery.

Goal: excellent, efficient, scalable rig modules for Autodesk Maya 2026+, synthesizing the author's lessons from complex rigging systems at large AAA studios. Emphasize planning before writing code.

## Where instructions live

| File | Holds | Loads |
|---|---|---|
| `cpp/CLAUDE.md` | Rig architecture, module couplings, naming, the `cpp/` layout and include rules, MTypeIds, command naming, the new-module gate | reading a file in `cpp/` |
| `.claude/rules/cpp.md` | C++ coding rules: reuse, formatting, naming prefixes, Maya API, attribute lookup, the C++ review checklist | touching `cpp/**` |
| `.claude/rules/mayadev-boundary.md` | The mayadev boundary and the Python package | touching `python/**`, commands, the mayadev pages |
| `.claude/rules/shell.md` | Bash and PowerShell failures that recur | always |
| `design/CLAUDE.md` | The planning PDF, decision lookup, writing a decision entry | reading a file in `design/` |
| `docs/CLAUDE.md` | The docs pass, owning pages, writing rules, tested examples | reading a file in `docs/` |
| `tests/CLAUDE.md` | When to run tests, writing them at push | reading a file in `tests/` |
| `.claude/agents/` | One agent per job; each file's description says when to use it | when spawned, with a self-contained brief (diff range or file list) |
| `.claude/skills/` | `asset-flowchart` | when invoked |

### Where new rules go

- A new rule or instruction goes in the **most specific file whose loading covers every situation where it must fire**: a folder's `CLAUDE.md` for work in one folder, a `paths:`-scoped `.claude/rules/*.md` for a set of paths across folders, this file only when it applies to every session or must fire while working in any folder.
- If it must fire from other folders but its detail is long, put a one-line trigger here and the detail in the folder file.
- **Never write a rule in two places.** Update its existing home. Human-facing pages (`README.md`, `docs/`, `tests/README.md`) describe the system. They don't repeat agent rules, and agent files point to them instead of copying them.
- This file stays under 10 KB. A change that would push it over moves something out in the same change.
- A procedure only one agent follows goes in that agent's file.
- A new instruction file gets a row in the table above in the same change.

## Product priorities

This is a full animation and export pipeline, not only a rig builder. Animators are the primary users of what this system produces. Priority order when trade-offs arise:

1. **Animator experience and preference.** Predictable controls, behavior animators expect, nothing surprising when they key, pose, or mirror.
2. **Simplicity.** Fewer concepts, fewer attributes, fewer special cases. If a design needs a long explanation, look for a simpler one.
3. **Stability and maintainability.** Rigs and animation must keep working as the system grows.
4. **Cleverness and flexibility.** Last. Do not add generality nobody has asked for.

Design every module for likely future needs, even when they are not built yet: reanimation and retargeting (animation data survives rig changes and re-sourcing), export (game-engine skeletons, baked animation, clean joint and control separation), pose and animation libraries (stable control and attribute names; data that can be saved, loaded, and mirrored), and rig versioning and migration (older rigs and animation have a defined path forward).

**Names are public API.** Renaming a control, attribute, child plug, or socket can break saved poses, animation, and exports. Flag the impact of any rename.

## Working style

- **Plan before code.** For any new module or architectural change, propose the design first (inputs, outputs, child plugs, sockets, attributes, affects relationships, failure modes) and wait for sign-off. A new module goes through the gate in `cpp/CLAUDE.md`. Before proposing an architectural change, look up the decisions for that area (`decisions-lookup`, or a grep of the Index in `design/decisions.md`).
- If a requirement is ambiguous, ask. Do not guess at rig behavior.
- Prefer small, reviewable diffs. Do not refactor unrelated code in the same change.
- **A decision made, changed or reversed** gets its entry in `design/decisions/` and its Index row in the same commit (how: `design/CLAUDE.md`).
- `design/` explains why the system is built this way. `README.md` and `docs/` say what it does now (D21).
- Never claim code compiles or behaves correctly in Maya unless you built and ran it. Say what was verified and what was not.

### Commits are checkpoints, push is the gate (author, 2026-12-01)

Work on a branch (D20 and D21, amended 2026-12-01).

- **A commit needs:** the build to succeed and the suite filtered to the changed area to pass, both through `maya-runner`. It also carries the docs that cut searching: `docs/source-map.md` rows for added or moved files, `CLAUDE.md` and rules edits, decision entries.
- **Before `git push` or a merge into main**, one pass over `main..HEAD`: write the branch's tests (`tests/CLAUDE.md`), run the full suite, do the docs pass (`docs/CLAUDE.md`), then run `convention-reviewer`, `api-surface-diff` and `docs-auditor` once each on the range. Main only gets tested, documented work.
- **Do not rerun the suite when it already passed** (author, 2026-11-18): if it passed on the current build and no source, test or build file has changed since, cite that run's TOTAL line instead.
- Report the TOTAL line, and any tier that failed, crashed or was blocked.
- **Benchmarks** (`bench`, the fps and floor checks in `tools/perf/`) are slow and are not the suite. Run them only when the author asks (author, 2026-12-10: the run takes many minutes and the rig has been about 15 fps against the 30 fps target since the modules were added, so a new module or node no longer gets a bench run). For a change that could affect evaluation cost, say so and offer a run.

**Commit messages are documentation.** An imperative summary line under about 72 characters, a blank line, then bullets that cover:
- what changed, grouped by area (core, plugin, tests, docs, tools)
- why, including the rejected alternative when there was a real choice, and the decision id (`D26`)
- what is public API or user-visible: renamed or added names, changed shapes or defaults, and the impact on saved poses, animation, shape files and exports
- **Docs:** the pages the push-time docs pass must update, and how (or "none")
- **Tests:** the tests still to write at push (or "none")
- what was verified (the build and the filtered or full suite TOTAL line) and what was not

### Keeping token use down (author, 2026-12-01)

- **Look up before searching.** Search `docs/source-map.md` (never read it whole), or ask `module-explorer` or `mayadev-explorer`, before grepping for where something lives. Use the Grep tool, never `grep -r`, `find` or `ls -R` in Bash. List matching files first, then read content with a limit. Never `cat` a file.
- **Read files over about 15 KB by section**: search, then Read with an offset and limit. This covers the large `docs/` pages, `tests/README.md` and `design/decisions.md`.
- **Use git sparingly.** No `git status` or `git diff` to re-check edits the Edit tool already reported. Start with `--stat` and diff only the files you need.
- **A check worth keeping is written as a suite test from the start** and run filtered. Scratchpad probes are only for answers that get thrown away.
- **One task per session.** After a push, or past about 250k tokens of context, propose a new session with a short brief.

## Conventions that apply everywhere

- **Long flag names** everywhere (`-usage`, never `-us`). Short names appear only inside `newSyntax()`, which needs them. Code reads flags through file-local long-name constants.
- **No MEL anywhere** (docs, `design/`, code, comments, tests, replies) except an Attribute Editor template, `scripts/AE<nodeType>Template.mel` (author, 2026-12-10): Maya finds one only as that global MEL procedure. A Python route is unconfirmed. Command examples are Python `maya.cmds` with long flag names, a list for a multi-use flag: `cmds.rigJointMarkup("skel:arm_00_M_JNT", usage="arm", side="Left", export=True)`.
- **No import aliases in Python.** Write `import bmaya.core.asset` and call `bmaya.core.asset.Asset.create(...)`. The one exception is `import maya.cmds as cmds`.
- **Sibling repo mayadev** (`C:\Users\bmorgan\Documents\dev\maya\mayadev`, package `bmaya`) depends on RigModules, never the reverse. Before renaming, removing or reshaping a command, flag, return value or `rigmodules` function, search mayadev's `py/scripts`, `toolsets` and `tests` (`mayadev-callsites`) and list the call sites it breaks. Propose mayadev edits, never make them. The rest is in `.claude/rules/mayadev-boundary.md`.

## Environments, build and test

- **Cloud sessions** cannot build or run Maya: work on the Maya-free core, tests, fixtures, docs, Python tooling and audits, and never state that Maya-dependent code works (stub syntax checks are a lint only). A Maya-dependent change made without a local run ends with: "Needs local build and Maya verification."
- **Build and suite go through `maya-runner`**, which holds the procedure. The hook blocks them in the main session unless the author asked for a run there.
- **Never** start Maya or write a `maya.exe -command` string by hand: use `python/mayalaunch` (D48). Stop only the processes you started, by PID. Never kill `maya.exe` by name: the author's own Maya may be open.
## Repo map

`cpp/` all C++ (`core/` Maya-free, `maya/` Maya API; layout in `cpp/CLAUDE.md`), `python/` (`rigmodules`, `mayalaunch`), `tests/`, `tools/` (shape generator, `perf/`), `docs/`, `design/`, `RigTemplates/`, `RigModules.mod`. Per file: search `docs/source-map.md`. Topic to page: `docs/README.md`. Layers and build phases: `docs/architecture.md`.

## Known open items

None recorded. See "Open items" in `design/decisions.md`.
