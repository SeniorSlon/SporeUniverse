# Contributing to Spore Universe

[Русский](CONTRIBUTING.md) · **English**

Bug reports, playtests on other saves, translations and code changes are welcome. Small fixes can go straight to a pull request. For a new mechanic or save-format change, discuss the intended player experience in an [issue](https://github.com/SeniorSlon/SporeUniverse/issues) first.

## Take an open issue through to a pull request

1. Pick an issue from the [open issues list](https://github.com/SeniorSlon/SporeUniverse/issues?q=is%3Aissue%20is%3Aopen). Check **Assignees**, recent comments and linked PRs. If someone is already working on it, offer to help in the discussion.
2. If the issue is available, leave a comment. For example, on #44: “I'll take this. I'll check editor rejection and timeout with the simulation both running and paused.” A comment is enough even if **Assign yourself** is unavailable.
3. If the expected behavior is clear, start the fix. If the mechanic, architecture or save format is still under discussion, describe your approach in the issue and agree on it before implementation.
4. Create a branch in your fork, make the change and choose checks from the table below. Push the branch to your fork and open a PR against `main` in `SeniorSlon/SporeUniverse`. Give the verification results in the description. If the PR resolves the whole issue, write `Closes #44` using the actual issue number. For a partial fix, write `Refs #44` and list the remaining work.
5. Address review comments on the same branch and rerun the affected checks. When the maintainer merges the PR into `main`, GitHub closes the issue linked with `Closes`. An issue referenced with `Refs` stays open.

## Issues and proposals

Search existing issues first. Open one topic per issue and use a title that names the action and outcome, for example “Reloading the Universe slot returns to Space”. You can write in English or Russian.

Use [Bug report](https://github.com/SeniorSlon/SporeUniverse/issues/new?template=bug.yml) for an observed fault and [Feature request](https://github.com/SeniorSlon/SporeUniverse/issues/new?template=feature.yml) to describe a use case and the outcome you want. For other topics, choose [Open a blank issue](https://github.com/SeniorSlon/SporeUniverse/issues/new). You can reference the public Segeld fixture by name instead of uploading a personal profile.

## Report a bug

If known, include the mod version, game edition, operating system, launcher and other active mods. Describe the starting state, steps, expected outcome and observed result. For Steve, tell us whether this was a first or repeat visit, which answer you chose and what happened after reloading the slot. A screenshot or short clip of the first unexpected result helps. Check media and logs for personal information before posting.

## Report a code-review finding or improvement

For a problem found by reading the source, [open a blank issue](https://github.com/SeniorSlon/SporeUniverse/issues/new). Under **Actual result** (ФР), give the starting state, action and behavior inferred from the code. Link to the relevant lines at a specific commit and say whether you ran the game or a test. Identify any scenario that still needs verification. Under **Expected result** (ОР), describe an observable acceptance criterion. For a fault you reproduced in the game, use the bug form and include the environment described above.

Use the feature form for gameplay, testing or architecture improvements. Use the “Use case” field to describe what gets in the way for the player or developer. Give an acceptance criterion under “Desired outcome”. For example, give two expeditions a single destination and verify that exactly one colony has been founded when both expeditions finish. A blank issue can use the same two sections. The maintainer assigns `bug` or `enhancement` and a priority of `P1` (high), `P2` (normal) or `P3` (low).

You don’t need to pick a target release. We’ll review your issue and assign a milestone when we schedule it. See the [roadmap](ROADMAP.md#english).

## Build and playtest

1. Fork the project and create a branch. Install Git, Python 3, Visual Studio 2022 with the v143 x86 C++ tools, Windows SDK and Spore ModAPI Launcher Kit.
2. From the root, run `.\check.cmd`. It creates a local linter environment and runs Ruff, Cppcheck, MSVC analysis, C++ tests and Python packaging and version checks.
3. Run `.\build.cmd`. After it succeeds, run `python package.py`, install `build/LivingPlanet.sporemod` with Easy Installer and start Galactic Adventures through ModAPI Launcher. Set `SPORE_LAUNCHER` if your Launcher Kit is installed outside its default location.

## Match tests to your change

| Change | What to exercise |
|---|---|
| Game logic | Extend the closest suite under `tests/`. Include the successful path and a relevant early exit. |
| Stage transition, editor or save | Use a copy of a campaign. Exercise the action, cancel, re-enter and reload the same slot. |
| Installer | Build the package and run `python tools/check_release.py --package build/LivingPlanet.sporemod`. |
| UI or translation | Check both player guides against the actual in-game labels. Follow the [UI style guide](SPORE_UI_STYLE_GUIDE.md) for interface changes. |

The [Segeld test slot](tests/fixtures/segeld) starts in Space before the first encounter with Steve. Close Spore, then run `python tests/core_campaign_e2e.py` from the repository root. The runner plays on a copy and restores your profile when done. [Setup, coverage and recovery](docs/releases.md)

## Fast test coverage

`check.cmd` discovers every `tests/*_tests.cpp`. List extra sources in `tests/cpp_sources.json`. The full `build.cmd` build runs the two SDK suites (`campaign_format_tests` and `planet_inventory_tests`).

After `check.cmd`, run `build.cmd coverage <base-SHA>` with x64 LLVM on PATH (clang-cl, llvm-profdata, llvm-cov and the profiling runtime). Both commits run in fresh temporary directories. Uncommitted edits are excluded. The fast-tests summary shows the base and tested merge commit, missed lines and branches (Python arcs and LLVM line#block.branch).

- At least 90% of added and modified executable lines across the diff must run. No eligible lines gives N/A. Markdown-only changes skip measurement.
- Overall line coverage cannot fall, even above 90%. Each gain merged into main raises the floor. Comparisons use exact counts. Branches are informational.
- Scope includes Python scripts in the root and tools and C++ models under src, including unloaded files. Packaging uses a dummy DLL. See GAME and src/universe exclusions in `tests/coverage_report.py` for SDK, rendering and game code. Name the relevant [Spore E2E scenario](docs/releases.md), such as landing again after flooding. If LLVM cannot map a file, add a test calling the function or instantiating the template.

## Game scenarios in a PR

From a clean commit, run `python tests/e2e.py plan <base-SHA>`. Run each [required scenario](docs/releases.md#e2e-coverage) and paste its `E2E-run:` line into the PR body. Verify a new observable outcome in the driver, call `checkpoint("id")` after that check and register it in `tests/e2e_cases.json`. Map new modules to their scenarios. If an existing check suffices, add a separate line such as `E2E-reuse: wheel the same slot is checked after restart` for review. Rerun that scenario too.

CI checks the case ID, tested merge tree and DLL hash against the committed report. Reviewers assess the author's evidence and justification. When game sources, assets, build scripts, fixtures, scenario definitions or shared drivers change, rerun all scenarios with `--game`. For a routes-only edit, verify the same raw runs locally and refresh the report. The planned scenarios must cover every observed native line of each routed file. On a clean commit run `build.cmd coverage <base-SHA>`, then `python tests/combined_coverage.py record <base-SHA>`. Commit tests/combined_coverage.json, repeat fast coverage and paste the lines from `python tests/combined_coverage.py local <base-SHA>`. CI recomputes the union of executable lines and hits, rejecting any loss against the base fraction before rounding. Only the local check verifies DLLs and raw XML. Keep game archives and raw logs local.

## Submit a pull request

Give the PR a title that names the change, for example “Restore the selected star after reload”. Keep one purpose per PR and link the issue when one exists. Fill in the PR template with the observed result of each relevant check. Docs-only changes can cite the pages and links checked. Push the branch to your fork and open a PR against the project’s `main`. The project owner reviews the final diff and merges after checks pass. If you add commits, report results for the updated revision.

Update both player guides when changing controls, mechanics, installation or saves. Add a note under “Не выпущено” (Unreleased) in the changelog. Keep personal saves, diagnostic DLLs and test output out of the change.

Name the outcome in the commit subject, for example “Restore the selected star after a save error”. If the reason for the change is hard to infer from the diff, explain it in the commit body. A fix and the test that reproduces the bug can go in the same commit.

Describe what players will notice in the changelog. For example, “At 10% water, the ocean now covers about a tenth of the planet.” If a release affects saves, say first whether players can continue an existing campaign. Put build and test details in the PR description or contributor guide.

For game C++ changes, run `build.cmd candidate` on the revision under review. Include the reported commit SHA and release DLL SHA-256 in the PR. If the Launcher Kit is unavailable, mention it so the owner can verify the build before merging. During development, use the shortest relevant playtest or checkpoint. Before releasing progression or save changes, the owner runs the full seed-to-Space scenario, selects the SemVer number and publishes the release. [Release process](docs/releases.md) · [License](LICENSE)

## Third-party code and game assets

The DLL uses [Spore ModAPI](https://github.com/Spore-Community/Spore-ModAPI/tree/721b87f46f3673d8fd0cf4380655b1b7e54bd969), including an allocator licensed under GPL-3.0-or-later. Third-party components retain their respective licenses. The MIT license for SeniorSlon’s code does not cover game artwork or other game assets.
