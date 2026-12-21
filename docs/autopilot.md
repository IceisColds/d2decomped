# Autopilot

A native, toggleable bot that plays a single-player character through
the World. It reads the same state the client sees and sends the same
commands a player would (`protocol.hpp`): walk, skill, interact, pick
up, trade, stash, waypoint, town portal. It does not scrape the screen.

Off by default. Manual play is unchanged until you turn it on.

## Controls

| Action | How |
|---|---|
| Toggle on / off | **F10**, `--toggle autopilot=on`, `--autopilot`, or devctl `autopilot on`. F10 is Fade Automap in the default key table; the autopilot takes the key while a game is up. |
| Pause / resume | **F11**, HUD **Pause**, or `autopilot pause` / `resume` |
| Leveling ↔ Farming | **F9**, HUD mode button, or `autopilot leveling` / `farming` |
| Next farming target | **F12**, HUD **Next farm**, or `autopilot farm <target>` |

The compact HUD (top left, only while enabled) shows:

- mode: `Auto: Leveling`, `Auto: Farming`, or `Paused`
- difficulty and the current quest, farm, or town objective
- character level, runs completed, deaths, chickens
- the farming target, with buttons to pause, switch mode, or pick the next farm

## Command line and devctl

```sh
d2d --data /path/to/MPQs --autopilot
d2d --data /path/to/MPQs --toggle autopilot=on
```

With `--devctl`:

```
autopilot on
autopilot status
autopilot farming
autopilot farm mephisto
autopilot pause
autopilot off
```

## Architecture

`components/autopilot` is the brain. Each World tick it builds a
`Snapshot` (position, life, quests, monsters, NPCs, warps, items) and
returns `Command`s. The client (`apps/d2d`) draws the HUD, handles
hotkeys, and applies a save-and-restart when a farm run or a failed
unstuck ends.

The World already pathfinds a `Move`, walks to an `Interact`, and
applies trade / stash / waypoint packets. The bot issues those
commands and leaves the player's position to the World.

Phases: town, travel, combat, loot, quest, chicken, recover, farm,
restart.

Stuck detection: if the player barely moves for 40 ticks, the bot
steps aside, then town-portals, then saves and starts a new game.

## Progression

Leveling walks the quest words in `quests.hpp`, `quests_act3.hpp`,
`quests_act4.hpp` and `quests_act5.hpp`: Den of Evil, Blood Raven,
Tools of the Trade, Rescue Cain, Forgotten Tower, Andariel, then Acts
2–5 through Baal, including Radament, Lam Esen's Tome, the Golden
Bird, Izual, Anya and the Ancients.

A readiness gate (`readiness_level`) holds the next act boss until the
character is high enough, and farms Tristram, the Ancient Tunnels,
Lower Kurast, Chaos Sanctuary or the Bloody Foothills meanwhile.

When Hell Baal is done, or you switch to Farming, the bot runs the
chosen farm, town-trips as needed, then saves and starts a new game.

## Classes and builds

Each of the seven classes has a leveling plan and an endgame plan
(`builds.cpp`). Skills are named as Skills.txt names the rest of the
repo uses (`Fire Bolt`, `Might`, `Blessed Hammer`, `Teleport`, …) and
resolved through `GameData` when it is loaded.

Stat points: Strength and Dexterity up to a level-based floor for
gear, a little Energy for Sorceress and Necromancer, the rest
Vitality. At level 24 in Act 1 the bot asks Akara for the Den of Evil
respec when that reward is still unused (`kRespecQuest`).

Paladin keeps Might / Holy Fire / Concentration on the right hand.
Sorceress leveling runs Fire Bolt into Fire Ball / Meteor, then Frozen
Orb.

## Town

In town the bot heals, buys potions and TP/ID tomes, repairs, asks
Cain to identify, stashes runes / gems / uniques / sets / good rares /
charms / socketed bases, sells junk, and hires or resurrects a
mercenary when the hire NPC is one `monster_ids.hpp` names (Kashya in
Act 1). Each chore runs once per visit. The vendor window stays open
until shopping finishes, then closes once. If the store stays shut or
a buy stops adding items, the visit gives up and leaves town.

Item fates are in `items.cpp`. Early runewords it knows by rune code
read in this repo: Steel (`r03`+`r01`) and Spirit (`r07`+`r10`+`r09`+`r11`).

## Farming targets

`countess`, `andariel`, `tunnels`, `kurast`, `mephisto`, `chaos`,
`eldritch`, `pindle`, `baal`, `cows`.

## Tests

```sh
ctest --test-dir build -R autopilot --output-on-failure
```

`test_autopilot_planner`, `test_autopilot_builds`,
`test_autopilot_items` and `test_autopilot_brain` need no game files.
`test_autopilot_world` skips without `d2data.mpq`.

## Limits

The bot is a first native driver, not a finished speedrun AI. Quest
item puzzles (Cain's stones, Khalim's parts, the Hellforge hammer)
still depend on the World finishing those steps once the character is
in the right level and talks to the right NPC. Later-act mercenary
hire NPCs that `monster_ids.hpp` does not name are skipped. Joined
games leave the bot off: it drives the local World only.
