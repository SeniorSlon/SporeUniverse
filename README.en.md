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

## Two ways to start

**Try it right away.** Pick an unused star in the main menu. Choose the blue spiral labelled **Вселенная** (Universe) at the bottom of the stage wheel and accept the invitation in the prologue.

![Hovering over the blue spiral shows the Universe stage description](assets/readme/stage-wheel.png)

**Continue your Space campaign.** Fly into the galactic core and press **Enter** to advance through Steve's dialogue. At the choice screen, **1** and **2** ask questions, **Enter** accepts, **3** declines and **Esc** closes the dialogue. If you decline, you can keep flying and come back later.

## Raise your first species

1. Select a galaxy and press **Enter**. Open a star system and pick a rocky planet with at least 25% **Вода** (Water).
2. From orbit, open **Состав планеты** (Planet composition) to see what already lives there. Return to the planet overview and click **Посеять клетки** (Seed cells).
3. The ocean view opens automatically. Click **Продолжить** (Resume) to start time. If the button says **Пауза** (Pause), time is already running. To visit your cells again from orbit, click **Рассмотреть клетки** (View cells).

![Life in the Ocean shows the cell count and progress towards land](assets/readme/ocean.png)

When descendants of the built-in cells first reach land, the editor opens. Change their colours and click the green check mark, or cancel to keep their original look.

If you're back in orbit, click **К поверхности** (Go to surface). Once you land, click **К существам** (View creatures) to see the herd. If there are no living animals nearby, the button can show the nest. If any cells remain in the ocean, you can revisit them from orbit with **В океан** (Enter ocean).

In **Состав планеты** (Planet composition), **Виды** (Species) counts each food-web group separately, even when groups share an appearance. **Найти стадо** (Find herd) selects the group on that row and disappears once the group dies out. In **Экология** (Ecology), relocation can use a vacant species slot on another world in the same system.

<details>
<summary>What if my cells stay in the ocean or I can't see the herd?</summary>

- **Мало воды (Low water).** From orbit, open **Терраформирование** (Terraforming) and raise **Вода** (Water). You need at least 18% to seed cells and 25% for them to reach land. The water indicator shows how many whole percentage points the planet has reached.
- **Мало воздуха (Low atmosphere).** Click **На орбиту** (Return to orbit) → **Терраформирование** (Terraforming). Raise **Атмосфера** (Atmosphere) to at least 32% and resume time.
- **Мало особей (Too few cells).** A cell lineage needs at least 30 individuals to gain progress toward land.
- **No herd yet.** Give the terrain time to load. You can stay where you landed.
- **Flooded coast.** Pause time and lower **Вода** (Water) one step at a time in Terraforming until there's dry ground above the shoreline for a nest. Water estimates ocean coverage across the whole planet, so the two hemispheres may look different. **Суша** (Land) counts the entire land population of this lineage.

</details>

If a lineage reaches land while you are observing the ocean, the editor will let you save its first land appearance. If several lineages reach land in the same generation, their editors open one at a time. To edit manually, select a living individual first. If the editor fails to open, time returns to its previous running or paused state.

If the launch to update a settlement times out, click **На орбиту** (Return to orbit) to retry it.

Relocated animals keep their age and lifespan, including after you reload the campaign.

[More about evolution, settlements and expeditions](docs/mechanics.en.md)

## Find or bookmark a planet

On the star map, click **Поиск планет** (Planet Search) at the bottom of the right panel. In orbit, use **Меню** (Menu) → **Поиск планет**. Enter part of the planet's name. Each result shows its star system. Click a result to open that planet's card.

To bookmark the selected world, open Planet Search in its system and click **Закрепить планету** (Bookmark Planet). The **Закреплённые** (Bookmarks) list is saved in your current campaign. Open a planet's card or remove its bookmark from the list.

## Save and back up your campaign

On the **Вселенная** (Universe) map, click **Сохранить** (Save) at the bottom of the right panel. In **Жизнь в океане** (Life in the Ocean), the same button is next to **На орбиту** (Return to orbit). Look for **Вселенная сохранена** (Universe saved). Confirm Spore's own save prompt when you exit as well.

![The Save button is at the bottom right of the Universe map panel](assets/readme/universe.png)

If the game says there is no room for a galaxy at the edge of the map, move the map toward the center and try again. You can still save your campaign.

If you see **Не удалось прочитать сохранение** (Could not read save), the mod has disabled saving to protect your file. Close the game and restore your backup. If you have no backup, keep the original file and [let me know](https://github.com/SeniorSlon/SporeUniverse/issues/new?template=bug.yml).

If saving fails while creating a galaxy, restore write access and click **Создать галактику** (Create galaxy) again.

When you revisit a system, the planets you created keep their orbits and saved water, temperature, and atmosphere. If the exit to the main menu is interrupted, those planets are available again in the same system. Destroyed worlds remain inaccessible.

**To make a backup**, close the game and copy the `%APPDATA%\Spore\Games` folder together with `%LOCALAPPDATA%\SporeLivingPlanet\galaxy-stage-<ID>.sav`. The number identifies the campaign's home planet.

Keep a backup from before the update if you plan to return to a version without planet search. Saves containing the new catalogue or animal lifespans require a version that supports those data.

## About the project

[SeniorSlon on YouTube](https://www.youtube.com/@seniorslon) · [Telegram](https://t.me/seniorslon) · [Help with translations or code](CONTRIBUTING.en.md) · [Changelog](CHANGELOG.md)

## License

SeniorSlon’s code — [MIT](LICENSE). [Third-party code and game assets](CONTRIBUTING.en.md#third-party-code-and-game-assets)

## Support the project

The mod is free and open source. If you enjoyed it, you can buy the author a coffee.

[![Buy the author a coffee](https://img.shields.io/badge/%E2%98%95%20Buy%20the%20author%20a%20coffee-FFDD00?style=for-the-badge)](https://pay.cloudtips.ru/p/ec67def6)
