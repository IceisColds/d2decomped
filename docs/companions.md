# Paladin companion

This fork can hire a Paladin hireling who fights beside you, wears player
gear, and keeps his own backpack and skill tree. Vanilla `.d2s` files stay
unchanged: the companion lives in `<name>.companion` beside the save.

`--toggle paladin_companion=off` turns the feature off and leaves the stock
mercenaries as they are.

## Hire and revive

1. Start an expansion game and go to the Rogue Encampment.
2. Talk to **Kashya** and open Hire.
3. The first row is **Paladin**, cost 0, so a new character can hire him at once.
4. The same Paladin row is offered by the other merc sellers (Greiz, Asheara,
   Tyrael, Qual-Kehk) while you have no companion.
5. If he dies, talk to one of those NPCs and resurrect him, as with a merc.

A stock rogue / guard / wolf / barbarian can still be hired when the Paladin
is not hired. Hiring the Paladin while a stock merc is alive is refused.

## Gear, backpack, skills

Press **O** (Hireling screen) after he is hired.

- **Gear:** helm, armor, amulet, weapon, shield, gloves, belt, boots, both rings.
  Click a slot with an item on the cursor to give it; click a filled slot with
  an empty cursor to take it.
- **Backpack:** his own 10×4 grid under the gear. Click a cell to give or take.
- **Skills:** Combat, Offense, Defense. `+` spends a skill point. Click a
  learned skill to pin it as his combat skill (Combat tab) or aura (the other
  tabs). A pinned skill is marked `*`.

He earns a skill point each time he levels. Nearby ground items he can wear
go onto him; anything else goes into the backpack. Gold goes to your purse.

## Look and combat

He is drawn with the Paladin (`PA`) player composite, so helm, armor, weapon
and shield show. He follows you, teleports when left far behind, picks up
nearby drops, and attacks nearby monsters with his gear and pinned skill/aura.

## Persistence

On save, d2d writes `<save folder>/<name>.companion` with hired/dead state,
level, experience, life, attributes, skill points, skill levels, pinned
aura/skill, worn items and backpack. Loading the character reads that file.
The `.d2s` is not extended.

## Tests

```sh
cmake --build build --target test_companion_rules test_companion
./build/tests/test_companion_rules
./build/tests/game/test_companion
```

`test_companion_rules` covers hire, gear, pickup, skills and the sidecar text.
`test_companion` covers World hire/spawn, giving gear, pickup, skill
allocation/pin, combat, death/revive and sidecar load.

## Gaps

- LAN view replication does not yet send the companion sheet; local play does.
- Combat uses the companion's own turn (follow, pickup, melee plus pinned
  skill/aura bonuses), not a full port of every Paladin skill function.
- The gear panel is a compact d2d layout, not the stock NPCInv merc art.
