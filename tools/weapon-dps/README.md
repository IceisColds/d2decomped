# weapon-dps

What a hero deals a second with each of the weapons a sheet lists, by one
melee skill, to one monster. The hero stands beside the monster in d2d's own
fight and swings for four minutes of game time, so base speed, attack speed,
the skill, masteries, criticals, resistances and misses count as in play.

```sh
build/tools/weapon-dps/weapon-dps tools/weapon-dps/frenzy.txt ~/Workspace/private/diablo2
```

Build it with `-DD2D_BUILD_TOOLS=ON`. Without a folder it reads `D2_MPQ_DIR`.

## The sheet

One line each, cells split by `|`; `#` starts a comment.

| Line | What it says |
|---|---|
| `hero\|barbarian\|90\|138\|70` | class, level, strength, dexterity (before gear) |
| `skill\|Frenzy\|20` | points in a skill (`skill` in Skills.txt) |
| `use\|Frenzy` | the skill it swings with; `Attack` if there is no such line |
| `target\|sandleaper4\|2` | an Id of MonStats.txt, and 0 Normal, 1 Nightmare or 2 Hell |
| `word\|Grief\|Phase Blade\|4\|eth` | a runeword, its base, the slot; `eth` for ethereal |
| `unique\|Arreat's Face\|1` | a unique item and its slot |
| `base\|Berserker Axe\|5` | a plain item and its slot |
| `base\|Bone Wand\|5\|50:1\|51:432` | the same with magic on it: ItemStatCost.txt's row and the value |
| `try\|Two Griefs` | starts a row of the answer: the items below it go on for that row only |
| `stats\|138\|136` | after a `try`: its own strength and dexterity |

Slots: 1 head, 2 amulet, 3 body, 4 right hand, 5 left hand, 6 and 7 rings,
8 belt, 9 feet, 10 gloves. Items above the first `try` are worn in every row.
Uniques and runewords get the best of 200 rolls.

## The columns

| Column | What it says |
|---|---|
| damage/s | life taken a second, crushing blow left out |
| hits/s | blows that landed a second; a spell the weapon casts (Oath's Bone Spirit) counts as one |
| a hit | what one took, criticals averaged in |
| land % | of the swings, how many landed |
| seconds | from full life to dead, crushing blow counted in |

A hero that can't use an item stops the run. A party's auras and a mercenary
aren't in it. Grief and Oath do more to demons, so try a target of each kind.
