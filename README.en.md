# Spore Universe

[Русский](README.md) · **English**

Spore Universe adds a stage to **Spore: Galactic Adventures** on Windows. Choose a star, change a planet’s climate, seed its oceans and follow a species from a single cell to settlements and space expeditions.

[Mod video](https://www.youtube.com/watch?v=P20mBqRHdYA) · [SeniorSlon on YouTube](https://www.youtube.com/@seniorslon) · [Telegram](https://t.me/seniorslon)

## Install and enter the stage

1. Download `LivingPlanet.sporemod` from [Releases](https://github.com/SeniorSlon/SporeUniverse/releases) and install it with **Spore ModAPI Easy Installer**.
2. Start Galactic Adventures through **Spore ModAPI Launcher**. From the galaxy menu, select an unused star and choose **Вселенная** (Universe) on the stage wheel.
3. In an existing Space campaign, the mod watches for a visit to the galactic core. At Steve’s choice screen, press **Enter** to accept, **3** to decline or **Esc** to dismiss the offer. Another core visit can trigger the offer again. See the verification note below.

## Explore and simulate a world

**Find a planet.** Select a galaxy, choose a star and enter its system. Select a rocky world from orbit. Open **Состав планеты** (Planet composition) to inspect its ecosystem, species, events and colonies. Ocean and surface observation become available on eligible worlds.

**Shape its habitat.** Terraforming changes temperature, atmospheric density and water. If a cell population grows but never reaches land, check water and atmosphere. A large population alone cannot advance past an unmet habitat requirement.

**Follow a species.** Choose **Посеять клетки** (Seed cells) on a suitable planet and resume time. Life progresses through cell, creature, tribe, civilization and space stages. Vegetation and habitat suitability matter to creatures. You can also create a species in the editor and introduce it to a suitable world. Pause the simulation to inspect the effects of your changes.

**Watch settlements grow.** Tribal and industrial communities produce and transport food and materials. Their stocks and deliveries affect progression. Spacefaring species can launch expeditions and establish colonies when conditions permit.

## Saves and verification

The atlas is associated with the home planet of the Space campaign. Use the atlas save command and save the native Spore campaign when exiting. The 4.8.42 build and dialogue-choice tests passed. Entering the core in-game, declining and returning, and verifying the original history and stars after a reload still need a test-slot playthrough. [Changelog](CHANGELOG.md)

## Contribute

Playtest reports, interface improvements, translations and code fixes are welcome. If you test the Steve encounter, include your game and mod versions, how you entered the stage, which answer you chose and what you saw after reloading. Open an [issue](https://github.com/SeniorSlon/SporeUniverse/issues) for a bug. For a change, fork the project and submit a [pull request](https://github.com/SeniorSlon/SporeUniverse/pulls) describing the change and how you tested it.

## Build on Windows

Install Visual Studio 2022 with the x86 C++ v143 tools and Windows SDK, Git, Python 3 and Spore ModAPI Launcher Kit. Run `build.cmd` from the repository root. After it succeeds, run `python package.py`. The installer is written to `build/LivingPlanet.sporemod`.

## License

SeniorSlon’s original source code is available under the [MIT license](LICENSE). The DLL uses Spore ModAPI code, including an allocator licensed under GPL-3.0-or-later. Third-party components retain their respective licenses. Game assets and artwork are outside the MIT grant for the source code. [SDK revision used by this build](https://github.com/Spore-Community/Spore-ModAPI/tree/721b87f46f3673d8fd0cf4380655b1b7e54bd969)
