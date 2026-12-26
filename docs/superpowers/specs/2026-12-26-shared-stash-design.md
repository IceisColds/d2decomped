# Shared stash: tabs, materials, grail

Approved in conversation 2026-12-26. Lines marked *(call)* are the
builder's own decisions, open to correction.

## Why

A stash that never fills, so a player keeps what they find without mule
characters, in the spirit of PlugY and Path of Diablo.

## What it does

    [<] [Personal] [1] [2] [3] [+] [>]  [Materials] [Grail]

- **Personal** is the original stash, unchanged, in the character's .d2s.
- **Shared tabs**: any number, the size of the original grid, open to every
  character of the same kind. "+" adds one; a tab can be renamed. An empty,
  unnamed last tab is dropped at the save, so tabs need no delete button
  *(call)*.
- **Materials**: one fixed slot with a count for each gem, rune, key, essence,
  organ and the Token of Absolution. No limit on the count. Ctrl+click sends
  one in from the inventory, or takes one out. Potions are not materials
  *(call)*. A classic game has only the gems.
- **Grail**: a collection. Each unique, set item and rune has one slot; the
  item itself goes in and stays until it's taken out. Taking it empties the
  slot. Pages of pictures by category, found/total counts, missing ones
  greyed out, the name on hover *(call: pictures at full size, 5 x 3 a page)*.
  - Only identified items go in. A filled slot refuses a second one.
  - Ethereal or not, it's the same slot *(call)*.
  - Quest items have no slot. Ladder-only uniques do: they drop here.
  - A rune goes to whichever of Materials or Grail is open.
- **Sharing**: four separate stashes, softcore/hardcore x classic/expansion.
- **Switch**: `shared_stash`, off by default (`--toggle`, d2d.cfg, a launcher
  box). Off hides the tabs and leaves their file alone.

## Limits

- Single player and local co-op. In a joined game the tabs don't show, and a
  host refuses a joiner's requests for them.
- Quest items and the Horadric Cube can't go in a shared tab *(call)*.
- A unique limited to one per player (Annihilus, Hellfire Torch) can't be
  taken out while the player has another, as with a pickup.
- Shared gold, sorting, search and stacking in the inventory are not included.

## Item safety

The one failure that sinks this feature is a lost or duplicated item.

1. The original .d2s format doesn't change. Shared items are never in it.
2. Items are stored whole, in the .d2s item encoding, materials too: a
   material's count is how many are stored.
3. A save writes the shared stash and **every local character** as one
   change: all the new bytes to a journal first, then each file, then the
   journal goes. The next start finishes a journal left by a crash, with the
   switch on or off. It finishes one only if each file still matches its old
   or new checksum; otherwise it touches nothing and says so.
4. Written bytes must read back as the same items before they replace
   anything. The previous stash file is kept as `.bak`.
5. A stash file that can't be read is never overwritten: the tabs stay shut
   for that game, with a message.
6. A second running copy of d2d finds the stash locked and shows no tabs.
7. `--no-save` writes nothing.

## Approaches

| Approach | Trade-off |
|---|---|
| **A separate stash beside the characters, moved by its own commands (picked)** | New code for tabs and saving, but nothing that walks a character's items ever sees shared ones |
| Shared items kept in the character's list under new panel numbers | Less new code, but every save, charm and tooltip loop must learn to skip them; missing one corrupts a .d2s |
| The open tab swapped into the Personal grid, as PlugY does | Reuses all the click handling, but a crash or save in the middle puts shared items in a character's file |

## Where it lives

The player's fork for now. Upstream (docs/design/modding.md) puts matching
game.exe first and keeps a vanilla run 1:1, so the switch is off by default
and deviations.md gets a row under "Additions".

## Checks

Tests that need no game files: the stash file, the journal cut off at every
step, each command, slot rules, layout and hit boxes. With game files, by the
player: the look, real item tables, and moving items across a restart.

## Order

Tabs, then materials, then grail. Each can be played on its own.

## Settled while planning *(all calls)*

- In a shared tab an item can be placed, swapped or added to a stack of its
  kind. Socketing, tomes and right-click use stay in the inventory and the
  Personal tab.
- The stash is written whenever a character is, which today means leaving or
  quitting the game. A crash rolls back both together.
