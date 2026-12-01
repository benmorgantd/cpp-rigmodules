# tests/: when to run tests and when to write them

Loads when a file in `tests/` is read. How to run the suite, the tiers, the case-file formats and where each kind of test goes are in `tests/README.md` (search it by heading: it is about 40 KB). This file holds only when tests are written and run (author, 2026-12-01).

When the suite runs (filtered per commit, full at push, always through `maya-runner`) is in root `CLAUDE.md`. Brief `maya-runner` with the filter, or "full suite before push".

- **Two kinds of test, two times.** A check you make while working and want to keep is written as a suite test then (root `CLAUDE.md`). The coverage a change still needs, which its commit's "Tests:" bullet lists, is written at push from `git log main..HEAD`, following "Adding tests" in `tests/README.md`. A new module's tests are a `ModuleContract` subclass, pose cases and a golden snapshot. A new or changed worked example in the docs gets a test in `tests/maya/concepts/test_docs_examples.py`.
- **Probes:** any scratch-probe check left at push follows "Temp probes become tests" in `tests/README.md`.
- **Bug fix:** the failing test comes first, in the same commit as the fix, since it proves the fix.
- The Maya-free C++ tests of `core/` are in `tests/core` (D20); `core/FootSolve` is held by `FootSolveTests.cpp` and `test_reverse_foot`.
