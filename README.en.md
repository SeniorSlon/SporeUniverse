# Spore Universe

[Русский](https://github.com/SeniorSlon/SporeUniverse/blob/main/README.md) · **English**

Spore Universe continues the Space stage. Pick a planet, seed its oceans and follow the descendants of the first cells as they reach land, build settlements and send expeditions to other worlds.

[Download the mod](https://github.com/SeniorSlon/SporeUniverse/releases/latest) · [Watch the video](https://www.youtube.com/watch?v=P20mBqRHdYA) · [SeniorSlon on YouTube](https://www.youtube.com/@seniorslon) · [Telegram](https://t.me/seniorslon)

## Before you install

Version **5.0.0** requires the Windows edition of **Spore: Galactic Adventures** and the [Spore ModAPI Launcher Kit](https://launcherkit.sporecommunity.com/). The mod ships a 32-bit DLL that uses Spore ModAPI and Direct3D 9. Running the Windows game on Linux through Wine or Proton, or on macOS through Wine or CrossOver, has yet to be tested. If you report a compatibility result, include whether the stage appeared in the game when launched through the ModAPI Launcher.

## Installation

1. Under **Assets** on the release page, download **LivingPlanet.sporemod**. The **Source code** archives are for building the mod.
2. Open **Spore ModAPI Easy Installer** and select the downloaded file as it is.
3. Start **Spore ModAPI Launcher**. To check the installation, select an unused star in the galaxy menu and open the stage wheel. Look for **Вселенная** (Universe).

## Two ways to start

| Starting point | What to do |
| --- | --- |
| Galaxy menu | Select an unused star and choose **Вселенная** on the stage wheel. Use this route to try the mod before reaching the core in a campaign. |
| Existing Space campaign | Enter the galactic core. When Steve’s dialogue appears, press **Enter** to advance. At the choice screen, **1** and **2** ask questions, **Enter** accepts, **3** declines and **Esc** dismisses the dialogue. After declining, you can keep flying and revisit the core. See the verification note below. |

## Your first experiment

Open a star system and select a rocky world with water from orbit. Check **Состав планеты** (Planet composition) for a baseline. Choose **Посеять клетки** (Seed cells), resume time with **Продолжить время**, and check the population again after a few generations. If the population grows but remains at the cell stage, check water and atmospheric density. Change one of them using terraforming, leave that mode and compare the result.

## Explore and simulate a world

**Find a planet.** Select a galaxy, choose a star and enter its system. Select a rocky world from orbit. Open **Состав планеты** (Planet composition) to inspect its ecosystem, species, events and colonies. Ocean and surface observation become available on eligible worlds.

**Shape its habitat.** Terraforming changes temperature, atmospheric density and water. If a cell population grows but never reaches land, check water and atmosphere. A large population alone cannot advance past an unmet habitat requirement.

**Follow a species.** Choose **Посеять клетки** (Seed cells) on a suitable planet and resume time. Life progresses through cell, creature, tribe, civilization and space stages. Vegetation and habitat suitability matter to creatures. You can also create a species in the editor and introduce it to a suitable world. Pause the simulation to inspect the effects of your changes.

**Watch settlements grow.** Tribal and industrial communities produce and transport food and materials. Their stocks and deliveries affect progression. Spacefaring species can launch expeditions and establish colonies when conditions permit.

## Save and back up your campaign

Use **Сохранить** (Save) in the atlas and confirm the native Spore save when exiting. To back up, close the game and keep the `%APPDATA%\Spore\Games` directory together with `%LOCALAPPDATA%\SporeLivingPlanet\galaxy-stage-<ID>.sav`. The number identifies the campaign’s home planet.

## What the playtest covered

On the Segeld test slot, leaving the core system before meeting Steve returned control to the ship. On the next visit Steve awarded the Staff of Life with 42 charges. After declining, saving and restarting Spore, the invitation appeared on re-entry. Accepting opened Universe directly from Space.

After reloading the same slot, the test compared all 42,010 star IDs, coordinates and types. The history screen retained the Space entry and promotion alongside Ascension. This result covers one campaign. SporeCoop compatibility remains unverified.

## Troubleshooting

| Symptom | What to check |
| --- | --- |
| Universe is missing from the wheel | Check that you installed the `.sporemod` with Easy Installer and started Galactic Adventures through ModAPI Launcher. Select an unused star to open the wheel. |
| Seed cells is unavailable | Return to orbit around a habitable rocky planet, check for water and leave terraforming mode. |
| The population does not change | Check whether time is paused. If the population is growing but its stage stays the same, check the habitat requirements for that stage. |

## Contribute

Playtest reports, interface improvements, translations and code fixes are welcome. If you test the Steve encounter, include your game and mod versions, how you entered the stage, which answer you chose and what you saw after reloading. Open an [issue](https://github.com/SeniorSlon/SporeUniverse/issues) for a bug. For a change, fork the project and submit a [pull request](https://github.com/SeniorSlon/SporeUniverse/pulls) describing the change and how you tested it.

[Contribution guide](https://github.com/SeniorSlon/SporeUniverse/blob/main/CONTRIBUTING.en.md) · [Changelog](https://github.com/SeniorSlon/SporeUniverse/blob/main/CHANGELOG.md)

## Build on Windows

Install Visual Studio 2022 with the x86 C++ v143 tools and Windows SDK, Git, Python 3 and Spore ModAPI Launcher Kit. Run `build.cmd` from the repository root. After it succeeds, run `python package.py`. The installer is written to `build/LivingPlanet.sporemod`.

## License

SeniorSlon’s original source code is available under the [MIT license](https://github.com/SeniorSlon/SporeUniverse/blob/main/LICENSE). The DLL uses Spore ModAPI code, including an allocator licensed under GPL-3.0-or-later. Third-party components retain their respective licenses. Game assets and artwork are outside the MIT grant for the source code. [SDK revision used by this build](https://github.com/Spore-Community/Spore-ModAPI/tree/721b87f46f3673d8fd0cf4380655b1b7e54bd969)
