# Spore Universe

Version 6.0.3

[Русский](https://github.com/SeniorSlon/SporeUniverse/blob/main/README.md) · **English**

What if you could start life all over again after meeting Steve? **Universe** adds a new stage to Spore. Pick a planet, seed its ocean with cells and watch their descendants reach land, build cities and travel to other stars. You can try it straight from the main menu.

**[Download the mod](https://github.com/SeniorSlon/SporeUniverse/releases/latest)** · [Watch the video](https://www.youtube.com/watch?v=P20mBqRHdYA) · **[Report a problem](https://github.com/SeniorSlon/SporeUniverse/issues/new?template=bug.yml)** · **[Suggest an idea](https://github.com/SeniorSlon/SporeUniverse/issues/new?template=feature.yml)**

[Roadmap](ROADMAP.md#english)

## How did your game go?

If something broke or you couldn't work out what to click, **please tell me**. Even if it only happened once, knowing what you saw on screen helps me figure out where to look.

- **[Report a problem](https://github.com/SeniorSlon/SporeUniverse/issues/new?template=bug.yml)** — “I picked an unused star. I can see the five usual stages, but Universe is missing.”
- **[Suggest an idea](https://github.com/SeniorSlon/SporeUniverse/issues/new?template=feature.yml)** — “I'd love a notification when my creatures start their first colony so I can go and see it.”

Sign in to GitHub, follow either link, give your post a short title and fill in the form in your own words. Click **Create** at the bottom. A mod version or screenshot helps if you have one handy. Check screenshots for personal details before posting.

**Prefer Telegram?** Visit [SeniorSlon's Telegram channel](https://t.me/seniorslon) and comment on a Spore post. Ask if anyone else has run into the same problem or share an idea with other players.

You can also comment [under the YouTube video](https://www.youtube.com/watch?v=P20mBqRHdYA). Tell me what you were doing and what happened next.

## Installation

You'll need **Spore: Galactic Adventures** for Windows and the [Spore ModAPI Launcher Kit](https://launcherkit.sporecommunity.com/). Compatibility with Wine, Proton, CrossOver and SporeCoop is unverified.

1. Expand **Assets** in the [latest release](https://github.com/SeniorSlon/SporeUniverse/releases/latest) and download **LivingPlanet.sporemod**.
2. Open **Spore ModAPI Easy Installer** and select the file without unpacking it.
3. Start the game through **Spore ModAPI Launcher**.

If an update reports a missing GetDefaultTerrainThemeFlora or PickAnimalSpecies entry point, update the Spore ModAPI Launcher Kit.

## Two ways to start

**Try it right away.** Pick an unused star in the main menu. Choose the blue spiral labelled **Вселенная** (Universe) at the bottom of the stage wheel and accept the invitation in the prologue.

![Hovering over the blue spiral shows the Universe stage description](assets/readme/stage-wheel.png)

When starting from the stage wheel, press **Esc** or decline to return directly to the wheel. Loading starts after you accept. Press **Esc** during the approach to cancel. If Spore has already started loading Space, wait for it to return to the galaxy. If the exit is still pending after 45 seconds, press **Esc** again to return to Spore's own controls. After three minutes, the mod returns control to Spore automatically.

In either opening, click **Продолжить** (Continue) or press Space to advance. Click a question, then choose **Продолжить** to return to the list. You can ask either question again. **Я готов** (I’m ready) accepts the invitation. **Я пока останусь здесь** (I’ll stay here for now) declines it.

**Continue your Space campaign.** Fly into the galactic core and press **Enter** to advance through Steve's dialogue. At the choice screen, **1** and **2** ask questions, **Enter** accepts, **3** declines and **Esc** closes the dialogue. If you decline, you can keep flying and come back later.

## Raise your first species

If two stars overlap, drag the map or use **WASD** to rotate it. A blue ring marks the star under the pointer. A gold ring marks your selection. Use the wheel to zoom in on a star and reveal its neighbours. Click a star and press **Enter**. Select **К звёздам** (Back to stars) to return to the same view and zoom level. In your original galaxy, a house marks the system where your journey began. Hover over the star to see **Родина капитана** (Captain’s home).

1. Select a galaxy and press **Enter**. Open a star system and pick a rocky planet with at least 25% **Вода** (Water).
2. From orbit, open **Состав планеты** (Planet composition) to see what already lives there. Return to the planet overview and click **Посеять клетки** (Seed cells).
3. The ocean view opens automatically. Click **Продолжить** (Resume) to start time. If the button says **Пауза** (Pause), time is already running. To visit your cells again from orbit, click **Рассмотреть клетки** (View cells).

If you introduce a land species to an empty planet and then seed its ocean, the animals keep their original mobility.

![Life in the Ocean shows the cell count and progress towards land](assets/design/lineages/ocean-after-1280.png)

The game displays up to 12 cells in the ocean. In a narrow window, some may be outside the visible area. The counter shows the full population.

When a new event appears, the last cause of death on this planet stays on the second line. In the ocean, the top line describes the lineage you are watching. Identical messages appear only once.

![Ducky gained 11 cells. The second line explains why four Pinky cells died](assets/design/events/ocean-after-1280.png)

When descendants of the built-in cells first reach land, the editor opens. Change their colours and click the green check mark, or cancel to keep their original look.

If you're back in orbit, click **К поверхности** (Go to surface). Once you land, click **К существам** (View creatures) to see the herd. If any cells remain in the ocean, you can revisit them from orbit with **В океан** (Enter ocean).

<details>
<summary>What if my cells stay in the ocean or I can't see the herd?</summary>

- **Мало воды (Low water).** From orbit, open **Терраформирование** (Terraforming) and raise **Вода** (Water). You need at least 18% to seed cells and 25% for them to reach land.
- **Мало воздуха (Low atmosphere).** Click **На орбиту** (Return to orbit) → **Терраформирование** (Terraforming). Cells can live in the ocean without an atmosphere. To reach land, raise **Атмосфера** (Atmosphere) to at least 32% and resume time. The panel rounds to whole percentages. If air or water is just below the threshold, the orbital hint will suggest increasing it by one more step. The temperature hint applies to the leading line. Another line may reach land first.
- **Мало особей (Too few cells).** A cell lineage needs at least 30 individuals to gain progress toward land.
- **No herd yet.** Give the terrain time to load. You can stay where you landed.
- **Flooded coast.** Pause time and lower **Вода** (Water) one step at a time in Terraforming until there's dry ground above the shoreline for a nest. Water estimates ocean coverage across the whole planet, so the two hemispheres may look different. **Суша** (Land) counts the entire land population of this lineage.

</details>

If a population dies out, restore the planet’s climate. Once conditions suit a colony, an expedition can settle there again. If you settle the planet first, the expedition cancels its landing. You can see the reason in orbit and on the star map. The **Журнал** (Log) tab shows up to 36 characters of the planet name. If the name does not fit on two lines, an ellipsis replaces part of the middle.

Once a lineage you seeded establishes a colony, the campaign goal stays complete even if the home planet is resettled. The summary still counts surviving colonies of your lineage. Unrelated settlers on the home planet do not count toward that total.

[More about evolution, settlements and expeditions](docs/mechanics.en.md)

## Save and back up your campaign

**Before updating**, make a backup as described below. The mod reads existing campaigns and writes them in GALAXY18 format the next time it saves. To return to a version that only reads GALAXY17 or earlier, restore both parts of the backup you made before updating.

Hover over a dimmed button to see why the action is unavailable. A gold line marks the selected brush or tab.

On the **Вселенная** (Universe) map, click the disk icon at the top right next to the menu gear. In **Жизнь в океане** (Life in the Ocean), the same button is next to **На орбиту** (Return to orbit). Look for **Вселенная сохранена** (Universe saved). Choose **Меню → В главное меню** (Menu → Main menu), then **Сохранить и выйти** (Save and exit) or **Отмена** (Cancel). Confirm Spore's own save prompt too. If saving fails, follow the message and retry or choose **Продолжить** (Continue). Exiting with saving disabled discards changes. Closing **История** (History) returns to the pause menu.

A blue marker follows the object under the pointer. Click to select it. The gold marker and the name at the top left show your selection. Press **Enter** or use the Open button at the bottom. The other controls show a summary and let you create a galaxy. To go back, click **Назад** (Back) next to Pause or the medallion to the left of the name.

![Universe map with a selected galaxy and controls to open a galaxy, create one or view the summary](assets/design/map/universe-1280.png)

*Map interface preview on a test background.*

**Известные космические расы** (Known spacefaring species) counts distinct species at the Space stage on surveyed worlds in the campaign. A species with several colonies counts once. Use **Ⅱ** to pause time and **▶** to resume. The gear opens the menu.

If the game says there is no room for a galaxy at the edge of the map, move the map toward the center and try again. You can still save your campaign.

If you see **Не удалось прочитать сохранение** (Could not read save), the mod has disabled saving to protect your file. Close the game and restore your backup. If you have no backup, keep the original file and [let me know](https://github.com/SeniorSlon/SporeUniverse/issues/new?template=bug.yml).

If saving fails while creating a galaxy, restore write access and click **Создать галактику** (Create galaxy) again.

When you revisit a system, the planets you created stay in their original orbits. Destroyed worlds remain inaccessible.

If the T-score is unavailable, check that your version of Spore is compatible with the mod. Climate changes that require this calculation are cancelled.

Open **Экосистема** (Ecosystem) in Planet inventory. The forage row shows the current stock and the amount left after herbivores and land creatures eat. Selecting an action compares the end of the generation with and without that action, with the unchanged forecast first.

If the ocean camera is unavailable, try entering again from orbit. If the Staff of Life cannot find enough plants or animals, check **Состав планеты** (Planet inventory). Landing stops and the previous climate and species remain intact. If the restored inventory cannot be saved, the changes are rolled back. Check write access to your saves and reopen Planet inventory.

**To make a backup**, close the game and copy the `%APPDATA%\Spore\Games` folder together with `%LOCALAPPDATA%\SporeLivingPlanet\galaxy-stage-<ID>.sav`. The number identifies the campaign's home planet.

## About the project

[SeniorSlon on YouTube](https://www.youtube.com/@seniorslon) · [Telegram](https://t.me/seniorslon) · [Help with translations or code](CONTRIBUTING.en.md) · [Changelog](CHANGELOG.md)

## License

SeniorSlon’s code — [MIT](LICENSE). [Third-party code and game assets](CONTRIBUTING.en.md#third-party-code-and-game-assets)

## Support the project

The mod is free and open source. If you enjoyed it, you can buy the author a coffee.

[![Buy the author a coffee](https://img.shields.io/badge/%E2%98%95%20Buy%20the%20author%20a%20coffee-FFDD00?style=for-the-badge)](https://pay.cloudtips.ru/p/ec67def6)
