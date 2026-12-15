# Jump Counter Editor

A Geode mod that adds a small `+` button to Geometry Dash's stats page. Press it, type a number, and your total jumps counter is set to that value.

Scaffolded to match the CustomClickBuffer repo: same workflow, same CMake setup, built on GitHub Actions. No local toolchain needed.

## Getting the .geode

1. Make a new GitHub repo and push these files to it.
2. The **Actions** tab will show a run starting automatically (the workflow triggers on a push to any branch).
3. When it goes green, open the run and download the **Build Output** artifact from the bottom of the page.
4. Unzip it and drop the `.geode` file into your Geometry Dash folder under `geode/mods/`, then restart the game.

Open the stats page and the `+` button should be in the top-right corner of the popup.

## How it works

GD 2.2 keeps stats in `GameStatsManager`, not as plain strings in the save file. Each stat has a numeric ID matching the `GS_value/<id>` keys in `CCGameManager.dat`; **`1` is total jumps**. The mod reads with `getStat("1")` and writes with `setStat("1", value)`, then calls `GameManager::save()` so the change is flushed to disk immediately rather than whenever GD next decides to save.

Before every write it stashes the old value in the mod's own save data, which is what the **Undo** button restores.

## Two things to watch for on the first build

The workflow builds against `sdk: latest`, so CI will tell you quickly if either of these is off:

- **`StatsLayer::init()`** — if the build fails in the `$modify` block, the signature in the current bindings differs (it may take parameters). The compiler error names the expected signature; paste it into the `$modify` block. Geode's DevTools will also confirm that the stats page really is `StatsLayer` on 2.2081 and not something else.
- **The number on screen not matching what you typed.** GD tracks a pending *delta* alongside each stored stat — the displayed figure can be the stored value minus what's still queued for the server. If the popup reports "Wrote X, game reports Y", that's the cause. The popup always shows the read-back value so you can see it straight away.

The stats page doesn't live-refresh, so close and reopen it to see the new number.

## Tweaks

Three mod settings: a confirmation prompt before writing (on by default), and X/Y nudges for the button if it lands somewhere awkward on your resolution.

To edit a different stat, change `kJumpsStat` in `src/main.cpp`. `2` is attempts, `3` completed levels, `6` stars, `10` diamonds, `16` demon keys.

## A caveat worth knowing

Total jumps is one of the stats GD syncs to RobTop's servers, and several achievements are tied to jump thresholds. Setting it high will likely pop those achievements and push the inflated figure to your profile. Nothing here touches stars, demons, or creator points, so it won't affect any ranked leaderboard — but it isn't purely local either.
