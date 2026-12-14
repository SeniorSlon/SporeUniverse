# Contributing to Spore Universe

[Русский](CONTRIBUTING.md) · **English**

Bug reports, playtests on other saves, translations and code changes are welcome. Small fixes can go straight to a pull request. For a new mechanic or save-format change, discuss the intended player experience in an [issue](https://github.com/SeniorSlon/SporeUniverse/issues) first.

## Issues and proposals

Search existing issues first. Open one topic per issue and use a title that names the action and outcome, for example “Reloading the Universe slot returns to Space”. You can write in English or Russian.

Use [Bug report](https://github.com/SeniorSlon/SporeUniverse/issues/new?template=bug.yml) for an observed fault and [Feature request](https://github.com/SeniorSlon/SporeUniverse/issues/new?template=feature.yml) to describe a use case and the outcome you want. For other topics, choose [Open a blank issue](https://github.com/SeniorSlon/SporeUniverse/issues/new). You can reference the public Segeld fixture by name instead of uploading a personal profile.

## Report a bug

Include the mod version, game edition, operating system, launcher and other active mods. Describe the starting state, steps, expected outcome and observed result. For Steve, tell us whether this was a first or repeat visit, which answer you chose and what happened after reloading the slot. A screenshot or short clip of the first unexpected result helps. Check media and logs for personal information before posting.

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

## Submit a pull request

Give the PR a title that names the change, for example “Restore the selected star after reload”. Keep one purpose per PR and link the issue when one exists. Fill in the PR template with the observed result of each relevant check. Docs-only changes can cite the pages and links checked. Push the branch to your fork and open a PR against the project’s `main`. The project owner reviews the final diff and merges after checks pass. If you add commits, report results for the updated revision.

Update both player guides when changing controls, mechanics, installation or saves. Add a note under “Не выпущено” (Unreleased) in the changelog. Keep personal saves, diagnostic DLLs and test output out of the change.

Name the outcome in the commit subject, for example “Restore the selected star after a save error”. If the reason for the change is hard to infer from the diff, explain it in the commit body. A fix and the test that reproduces the bug can go in the same commit.

Describe what players will notice in the changelog. For example, “At 10% water, the ocean now covers about a tenth of the planet.” If a release affects saves, say first whether players can continue an existing campaign. Put build and test details in the PR description or contributor guide.

For game C++ changes, run `build.cmd candidate` on the revision under review. Include the reported commit SHA and release DLL SHA-256 in the PR. If the Launcher Kit is unavailable, mention it so the owner can verify the build before merging. During development, use the shortest relevant playtest or checkpoint. Before releasing progression or save changes, the owner runs the full seed-to-Space scenario, selects the SemVer number and publishes the release. [Release process](docs/releases.md) · [License](LICENSE)
