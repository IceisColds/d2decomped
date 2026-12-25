# Paladin companion

This fork can hire a Paladin who fights beside you with the game's own
Paladin skills, wears player gear, and keeps his own backpack and skill tree.
Your `.d2s` stays a normal save: he lives in `<name>.companion` beside it.

He's archived: the party of your own heroes took his place, so nobody offers him
and one you hired stays home. `--toggle paladin_companion=on` brings both back;
off, his file is kept as it is.

## Hire and revive

1. Talk to **Kashya**, Greiz, Asheara, Tyrael or Qual-Kehk in an expansion
   game and open Hire. The first row is **Paladin**, cost 0, at your level.
   Before level 8 Kashya offers only the Paladin. Tyrael and Qual-Kehk
   also offer him even when they have no regular hire list.
2. A mercenary you already had steps aside with his gear; both stay in the
   `.d2s` as they were. While the Paladin is hired no other is offered.
3. When he dies, or you do, the same NPCs resurrect him for gold (a mercenary's price).

## The panel (O)

Also a right-click on his portrait. Three pages:

- **Gear:** ten body places and a 10×4 backpack, as your own inventory.
  Click to take, click with an item in hand to give; a place goes green
  where the item fits, red where it doesn't. A potion goes to his life.
- **Skills:** the Paladin's tree. Left-click learns a skill, a point a
  level. Right-click uses a learned one, or stops using it: one attack
  (gold frame) and one aura (blue frame). Your first of each is used at
  once. Holy Shield needs no pick: he raises it when he holds a shield.
- **Stats:** the Hireling screen, with his real numbers.

## How he fights

He takes the hireling's turn (`components/game/fight/merc.cpp`): the same
follow, path, foe search, swing timing, to-hit, resistances, death and
experience. Where a hireling picks a Hireling.txt skill,
`Fight::companion_attack` (`fight/companion.cpp`) picks his own:

| Skill | What runs |
|---|---|
| Auras | the hireling's aura slot: on him, you, your party and foes, with their pulses |
| Sacrifice, Smite, Vengeance, Zeal, Conversion | the player's swing for that skill, at his levels and synergies; Zeal's run of hits |
| Holy Bolt, Blessed Hammer, Fist of the Heavens | the skill's own missiles, from where they reach, with its casting delay |
| Holy Shield | its state: defence, block, Smite's damage |

Like a hireling he pays no mana. He earns experience as one: none while he's
at your level, never past it.

## What he picks up

Outside town, items that drop within 3 cells, a second after they land:
gear for a free place he can wear at once, else magic or better items, gems,
runes and jewels into the backpack. Gold goes to your purse. He leaves
potions, quest items, plain spares and anything you put down.

## The sidecar file

`<name>.companion` is text. Each `itemhex` line is an item exactly as a
`.d2s` holds it, so sockets, affixes, sets, runewords and durability survive.
It's written with the save, to a temporary file first. An item line that
can't be read stays in the file; a file that can't be read at all is copied
to `.companion.bak` before anything replaces it. Later recoveries use
`.bak.1` through `.bak.9` and reuse an identical backup. If the file is
inaccessible or a backup cannot be made, hiring a Paladin is disabled for
that character until the file is recovered or moved and the game reloaded.
Files of the first format still load; those never held more than an item's plain fields.

## Tests

```sh
ctest --test-dir build -R test_companion
```

`test_companion_rules` (gear, backpack, pickup, skills, the file) and
`test_companion` (the World: hire, revive, save) use made-up rows.
`test_companion_fight` needs the game data: each combat skill, the auras,
death, the client's view and a real item's bits.

## Gaps

- Charge is a faster run and then its blow, not the player's one moving skill.
- On a LAN, only the host's own Paladin is there: a joiner's sidecar is on
  their machine, and the host has no copy.
- His skill tips count no mana.
