# Shared Stash Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Unlimited shared stash tabs, a materials tab and a collection-style grail tab beside the original stash.

**Architecture:** The World owns one `SharedStash`, apart from every character's items; its own commands move items between it and the hand or inventory. The View carries only the page a player has open. A save goes through a journal, so the stash and all local characters change together or not at all.

**Tech Stack:** C++23, CMake/Ninja, SDL3 (client only), plain-`assert` tests. No new dependency.

**Spec:** `docs/superpowers/specs/2026-12-26-shared-stash-design.md`

## Global Constraints

- Switch `shared_stash`, off by default; with it off, no behaviour changes and no stash file is written.
- The .d2s format does not change; shared items never enter `Character::items` except by being moved there.
- Shared tabs use the original grid size (`GameData::stash_layout[expansion]`).
- Refused from `own_screen` (LAN joiner) players; hidden when `net_game` or `lan_client` is set.
- AGENTS.md section 7: SPDX line first, sorted includes and CMake lists, no one- or two-letter names, lean headers, `main` catches in tests, files under about 1,500 lines.
- Leave `docs/PLAN.md` alone. Never commit game files. Ask before any push.
- Item codes below are from memory, not read from a table: Task 5's data test checks them, and the code says "unverified" until the player has run it.

Build and test, used by every task (game code and tests; first configure once):

    cmake -S . -B build -G Ninja
    cmake --build build --target <test_name> && ctest --test-dir build -R '^<test_name>$' --output-on-failure

If SDL3 or Qt is missing here, ask before installing it (AGENTS.md section 2).

## Review Focus

1. Ctrl+click out with a full inventory: the item stays in the stash (Tasks 5, 6).
2. A stash file cut short, or made with another mod's tables: tabs stay shut, the file is byte-identical afterwards (Task 1).
3. The disk fills or the process dies between any two file writes: the next start gives all old or all new (Task 2).
4. Two co-op players on one tab, both clicking the same item: one gets it, the other gets nothing (Task 4).
5. A character file restored or played elsewhere while a journal is pending: the journal is not applied over it (Task 2).

## Files

| File | Responsibility |
|---|---|
| `components/d2s/item_list.hpp` (new) | a bare item list to and from bytes |
| `components/game/character/shared_stash.{hpp,cpp}` (new) | the stash's contents, its file, its lock |
| `components/game/character/save_journal.{hpp,cpp}` (new) | several files written as one |
| `components/game/world/stash.cpp` (new) | the World's stash commands and view |
| `components/rules/items/materials.{hpp,cpp}` (new) | which codes are materials, and their slots |
| `components/rules/items/grail.{hpp,cpp}` (new) | the grail's slots, and an item's slot |
| `apps/d2d/panels/shared_stash.{hpp,cpp}` (new) | layout, hit boxes, drawing |
| `apps/d2d/session/stash_tabs.cpp` (new) | clicks, rename, controller points |

---

## Stage 1: shared tabs

### Task 1: The stash and its file

**Files:** create `components/d2s/item_list.hpp`, `components/game/character/shared_stash.{hpp,cpp}`; modify `components/game/CMakeLists.txt`; test `tests/game/test_shared_stash_file.cpp`.

**Interfaces — Produces:**

```cpp
// d2d::d2s
void write_item_list(std::vector<std::byte>& out, const std::vector<Item>& items, const ItemTables& tables);   // u32 count, then .d2s items, version 0x60
std::vector<Item> read_item_list(std::span<const std::byte> bytes, std::size_t& offset, const ItemTables& tables);   // throws on a bad list

// d2d::game
struct StashKind { bool hardcore = false, expansion = true; auto operator<=>(const StashKind&) const = default; };
struct StashTab { std::string name; std::vector<d2d::d2s::Item> items; };
struct SharedStash {
    StashKind kind;
    std::vector<StashTab> tabs{ 1 };
    std::map<std::string, std::vector<d2d::d2s::Item>> materials;   // by item code
    std::vector<d2d::d2s::Item> grail;
};
std::string stash_file_name(StashKind kind);   // "shared-softcore-expansion.d2stash", "shared-hardcore-classic.d2stash", ...
std::vector<std::byte> encode_stash(const SharedStash& stash, const d2d::d2s::ItemTables& tables);
std::expected<SharedStash, std::string> decode_stash(std::span<const std::byte> bytes, StashKind kind, const d2d::d2s::ItemTables& tables);
std::expected<SharedStash, std::string> load_stash(const std::filesystem::path& dir, StashKind kind, const d2d::d2s::ItemTables& tables);   // no file: a new stash
class StashLock { public: static std::optional<StashLock> take(const std::filesystem::path& dir, StashKind kind); };   // move-only; released by its destructor
```

Format, little-endian: `"D2ST"`, u32 version 1, u8 hardcore, u8 expansion, u32 tab count, each tab as u16 name length + UTF-8 name + item list; u32 material count, each as 4-byte code + item list; grail item list; last, u32 `d2s::save_checksum`-style rotating sum of everything before it.

- [ ] **Step 1: Failing test.** With `ItemTables` built in the test, cases:
  - `round_trip`: two tabs ("Rings", ""), 300 of one gem, one grail item with props and a socketed item; decode(encode(x)) gives the same counts, names, cells, props, and encodes to the same bytes.
  - `empty_last_tabs_drop`: tabs {items, "", ""} decode to 1 tab; an empty tab named "Keep" stays; a stash never has 0 tabs.
  - `cut_short`: every prefix of the bytes returns an error and never throws out or crashes.
  - `one_byte_changed`: every single-byte flip returns an error.
  - `wrong_kind`: a hardcore file read as softcore is an error.
  - `huge_count`: a tab count of 0xffffffff with a valid checksum is an error, with no large allocation.
  - `bad_file_untouched`: `load_stash` on a garbage file errors and leaves its bytes as they were.
  - `lock`: a second `take` of the same kind is empty while the first lives, and works after; the other kinds are free.
- [ ] **Step 2:** Run `test_shared_stash_file`; expect a build failure (missing header).
- [ ] **Step 3: Implement.** Check every count against the bytes left before reserving. The lock is `flock` on `<file name>.lock` (POSIX), `LockFileEx` (Windows), always granted on Vita and Switch.
- [ ] **Step 4:** Run it; expect PASS.
- [ ] **Step 5: Commit** `stash: the shared stash's file and lock`.

### Task 2: Saves that change together

**Files:** create `components/game/character/save_journal.{hpp,cpp}`; modify `character_store.{hpp,cpp}`, `components/game/world.hpp`, `components/game/world/view.cpp` (`World::save`), `apps/d2d/session/setup.cpp` (`ClientSession::save`), `apps/d2d/load.cpp` (before `load_saves`); test `tests/game/test_save_journal.cpp`.

**Interfaces — Consumes:** Task 1. **Produces:**

```cpp
struct PendingFile { std::filesystem::path path; std::vector<std::byte> before, after; };   // before empty: no file yet
std::string commit_files(const std::filesystem::path& dir, const std::vector<PendingFile>& files);   // "" when done
enum class JournalResult { kNone, kFinished, kRefused };
JournalResult finish_journal(const std::filesystem::path& dir);   // at start, whatever the switch says
std::expected<PendingFile, std::string> CharacterStore::prepare(...same arguments as save...) const;   // save()'s checks, nothing written
// World
std::optional<SharedStash> stash;   std::optional<StashLock> stash_lock;
```

The journal `shared-stash.journal` holds, for each file, its name (no folder), the checksum of `before`, and `after`; then its own checksum. Order: write the journal with `write_file_atomic`, write each file the same way, remove the journal.

`finish_journal`: a journal that fails its checksum was never committed, so remove it (kNone). If any target's current bytes match neither `before` nor `after`, apply nothing, rename the journal to `.refused`, log it (kRefused). Otherwise write every `after` and remove the journal (kFinished). Names with a path separator or `..` refuse the journal.

With `stash` set, `World::save()` prepares every player that isn't `own_screen` (through `act_as`, restoring the actor) plus the stash, and commits once. If any prepare fails, nothing is written. `ClientSession::save` then calls it once. Without `stash`, both work as today.

- [ ] **Step 1: Failing test:**
  - `all_or_nothing`: for three files, stop after each write in turn (journal; file 1; 2; 3) by building that on-disk state directly; after `finish_journal` all three are new. With no whole journal, all three are old.
  - `changed_elsewhere`: one target altered after the journal: kRefused, every file untouched, `.refused` exists.
  - `path_escape`: a journal naming `../x.d2s` is refused.
  - `disk_full`: with `RLIMIT_FSIZE` as in `tests/test_save_file.cpp`, `commit_files` reports an error and the old files stand.
  - `world_saves_everyone`: a World with two local players and a stash; one `save()` writes both .d2s and the stash; an item moved from player one through the stash to player two exists exactly once across the three files.
  - `off_writes_no_stash`: without `stash`, no `.d2stash` or journal appears.
- [ ] **Step 2:** Run `test_save_journal`; expect a build failure.
- [ ] **Step 3: Implement.** Keep the existing `.d2s.bak` rule; copy the previous stash to `.d2stash.bak` on each save.
- [ ] **Step 4:** Run it with `test_save_full_disk` and `test_save_file`; expect PASS (`test_save_full_disk` skips without game files).
- [ ] **Step 5: Commit** `stash: the stash and every local character save as one`.

### Task 3: Commands and what the client sees

**Files:** modify `components/game/protocol.{hpp,cpp}`, `components/game/world.hpp`, `components/game/replication.{hpp,cpp}`; test `tests/test_protocol.cpp`, `tests/game/test_stash_wire.cpp`.

**Interfaces — Produces:**

```cpp
enum class StashPage : std::uint8_t { kPersonal, kShared, kMaterials, kGrail };
namespace cmd {
struct StashShow { StashPage page = StashPage::kPersonal; int index = 0; };   // index: the tab, or the grail's category * 100 + its page
struct StashPut { StashPage page; int index = 0, col = 0, row = 0; };         // the item in hand
struct StashTake { StashPage page; int item = -1; std::string code; bool to_bag = false; };   // code: a material's
struct StashSend { StashPage page; int item = -1; };                          // Ctrl+click: an inventory item in
struct StashStack { int item = -1; };                                         // the hand onto a shared tab's stack
struct StashAddTab {};
struct StashNameTab { int index = 0; std::string name; };
}
struct StashView {
    bool available = false;
    StashPage page = StashPage::kPersonal; int index = 0;
    std::vector<std::string> tab_names;
    std::vector<d2d::d2s::Item> items;                          // the open tab's, or the open grail page's
    std::vector<std::pair<std::string, std::uint32_t>> materials;   // only on that page
    int grail_found = 0, grail_total = 0;
};
// View::stash; opcode::kStash = 0x66, then a u8 for which, then the fields
```

- [ ] **Step 1: Failing tests:** each command survives encode/decode; every truncation decodes to `nullopt`; an unknown page or sub-kind is `nullopt`. A `StashView` survives the View's encode/decode, an unchanged one costs one byte, and `available == false` sends no items.
- [ ] **Step 2:** Run `test_protocol` and `test_stash_wire`; expect build failures.
- [ ] **Step 3: Implement** as a tenth View section (`ViewEncoder::section`), and bump the LAN protocol's version so mixed d2d versions refuse each other.
- [ ] **Step 4:** Run both and the other `*_wire` tests; expect PASS.
- [ ] **Step 5: Commit** `stash: its commands and view on the wire`.

### Task 4: Tabs in the World

**Files:** create `components/game/world/stash.cpp`; modify `world.hpp`, `world/commands.cpp` (one call: `if (stash_command(command, now_ms)) return;`, before the cursor commands), `world/setup.cpp`, `world/view.cpp`, `world/tick.cpp`; test `tests/game/test_stash_tabs.cpp`.

**Interfaces — Consumes:** Tasks 1 to 3, `rules::put_in_grid`, `rules::pick_up`, `rules::stack_takes`, `rules::stack_onto`. **Produces:**

```cpp
bool World::stash_command(const Command& command, std::uint32_t now_ms);   // true: it was one of ours
bool World::open_stash(const std::filesystem::path& dir);   // loads and locks the lead's kind; false: tabs shut, why is logged
StashView World::stash_view() const;                        // the actor's
bool World::stash_refuses(const d2d::d2s::Item& item) const;   // a quest item or the Cube, materials aside
bool World::may_carry(const d2d::d2s::Item& item) const;    // the pickup's carry1 rule (loot.cpp carries_like, shared)
// Player: StashPage stash_page; int stash_index;
```

Every stash command needs: `stash` set, not `own_screen`, not dead, in town, and the actor's hardcore/expansion equal to the stash's kind. Stash items get ids from `loot.next_id` as it loads. Tome counts follow `World::tome_add` / `tome_remove` as items enter or leave the bags.

- [ ] **Step 1: Failing test** on `TestData`:
  - `put_and_take`: hand to tab 2 at (3, 4) and back; the item is in exactly one place after each step.
  - `swap`: putting onto one item returns it to the hand; onto two is refused, hand unchanged.
  - `off_the_grid`: column or tab index -1, or past the end, changes nothing.
  - `same_item_twice`: two players take one id; the first has it, the second's hand is empty.
  - `refusals`: quest item, `box`, dead player, `own_screen` player, mismatched kind, a second carry1 unique out.
  - `tabs`: 200 `StashAddTab` give 201 tabs; a name is cut to 15 characters on a UTF-8 boundary, control characters dropped.
  - `saved_items_only_once`: after a put and a `save()`, the .d2s lacks the item and the stash has it.
- [ ] **Step 2:** Run `test_stash_tabs`; expect a build failure.
- [ ] **Step 3: Implement.** A refusal plays `class_cue("impossible_1", now_ms)`; a move plays the item's own sound, as `ToGrid` and `ToCursor` do.
- [ ] **Step 4:** Run it with `test_tome_count_world`; expect PASS.
- [ ] **Step 5: Commit** `stash: shared tabs in the World`.

---

## Stage 2: materials

### Task 5: Materials

**Files:** create `components/rules/items/materials.{hpp,cpp}`; modify `components/rules/CMakeLists.txt`, `world/stash.cpp`; test `tests/test_materials.cpp`, `tests/game/test_stash_materials.cpp`.

**Interfaces — Produces:**

```cpp
struct MaterialSlot { std::string_view code; int col, row; bool expansion; };
std::span<const MaterialSlot> material_slots();
const MaterialSlot* material_slot(std::string_view code, bool expansion);   // nullptr: not one
```

Slots, on a 10 x 9 grid (`unverified` until checked against Misc.txt):

| Rows | Columns | Codes |
|---|---|---|
| 0-4, chipped to perfect | 0-6 | `gcv gfv gsv gzv gpv`, `gcy gfy gsy gly gpy`, `gcb gfb gsb glb gpb`, `gcg gfg gsg glg gpg`, `gcr gfr gsr glr gpr`, `gcw gfw gsw glw gpw`, `skc skf sku skl skz` |
| 0 / 1 | 7-9 | keys `pk1 pk2 pk3` / organs `dhn bey mbr` |
| 2-3 | 7-8 | essences `tes ceh` / `bet fed` |
| 4 | 7 | `toa` |
| 5-8 | 0-9 | runes `r01`..`r33`, in order |

- [ ] **Step 1: Failing tests.** Rules: 79 slots, no code or cell twice, all inside 10 x 9; classic has the 35 gems only; `hp1` and `key` are not materials. World:
  - `piles`: 60 sends of `r01` read 60; there is no cap.
  - `take`: to the hand gives one; `to_bag` puts it on a free inventory spot.
  - `full_bag`: `to_bag` with no room changes nothing and plays the refusal.
  - `empty_pile`: taking from 0 changes nothing.
  - `not_a_material`: refused; the item stays where it was.
  - `item_whole`: an item with a quantity or props comes back equal to the one put in.
  - `real_codes` (skips without game files, exit 77): every code is in the real `item_info`.
- [ ] **Step 2:** Run both; expect build failures.
- [ ] **Step 3: Implement.** Last in, first out.
- [ ] **Step 4:** Run both; expect PASS.
- [ ] **Step 5: Commit** `stash: the materials tab's piles`.

---

## Stage 3: grail

### Task 6: The grail's slots

**Files:** create `components/rules/items/grail.{hpp,cpp}`; modify `components/rules/CMakeLists.txt`, `world/stash.cpp`; test `tests/test_grail.cpp`, `tests/game/test_stash_grail.cpp`.

**Interfaces — Produces:**

```cpp
enum class GrailKind { kUnique, kSet, kRune };
struct GrailSlot { GrailKind kind; int row; std::string code; int category; };   // row: uniques / sets index; a rune's number
inline constexpr int kGrailPageSize = 15;
struct Grail { std::vector<GrailSlot> slots; std::vector<std::string_view> categories; };
Grail grail_of(const Tables& tables, bool expansion);
int grail_slot(const Grail& grail, const d2d::d2s::Item& item);   // -1 none
```

Categories, first match by `type_is`: Helms, Armor, Shields, Gloves, Belts, Boots, Swords, Axes, Maces, Spears and Polearms, Bows and Crossbows, Staves and Wands, Other Weapons, Rings and Amulets, Jewels and Charms; then Sets (by set, then member) and Runes. An empty category is left out. Rows left out: not enabled, no known base, a base with a quest byte, and in a classic game any row or base of version 100.

- [ ] **Step 1: Failing tests.** Rules: a ladder row is in; disabled, quest and (classic) expansion rows are out; two rows with one name have two slots; an unidentified unique, a rare, and a runeword on a unique's base give -1. World:
  - `fills_once`: a put fills the slot; a second of that row is refused and stays in hand.
  - `ethereal_same_slot`.
  - `take_empties`: the item comes back equal, sockets included, and found drops by one.
  - `full_bag`: `to_bag` with no room leaves it in the grail.
  - `rune`: with the grail open Ctrl+click fills the rune's slot; with materials open it joins the pile.
  - `unknown_kept`: a stored item whose row the tables no longer have survives load and save.
- [ ] **Step 2:** Run both; expect build failures.
- [ ] **Step 3: Implement.** Build the `Grail` once as the stash opens.
- [ ] **Step 4:** Run both; expect PASS.
- [ ] **Step 5: Commit** `stash: the grail's slots`.

---

## The screen

Do Task 7 right after Task 4 if Stage 1 should be playable first; its materials and grail parts then follow Tasks 5 and 6.

### Task 7: Layout and drawing

**Files:** create `apps/d2d/panels/shared_stash.{hpp,cpp}`; modify `apps/d2d/CMakeLists.txt`, `apps/d2d/render/ingame.{hpp,cpp}`, `apps/d2d/session/draw.cpp`; test `tests/test_stash_layout.cpp`.

**Interfaces — Produces:**

```cpp
enum class StashHit { kNone, kPersonal, kTab, kAdd, kLeft, kRight, kMaterials, kGrail, kCategoryBack, kCategoryNext, kPageBack, kPageNext, kMaterialCell, kGrailCell };
struct StashClick { StashHit hit = StashHit::kNone; int index = -1; };
StashClick stash_hit(const StashView& view, int first_tab, int mouse_x, int mouse_y);
void draw_stash_tabs(...);  void draw_materials(...);  void draw_grail(...);   // framebuffer, Scene, StashView, mouse, as draw_storage takes them
```

At 800 x 600: the strip sits above the panel, x 80 to 400, y 36 to 58. Left to right: `<`, Personal, up to four tabs from `first_tab`, `+`, `>`, Materials, Grail. Material cells are 29 px from (96, 123), each with its count bottom right. Grail cells are 5 x 3 of 58 x 116 px from (95, 130), with the category and `found/total` above. Materials and grail pages draw the panel's border over a plain dark fill, hiding the original grid's lines. Missing entries draw at a quarter strength; hover shows the full tooltip for a held item, else its name.

- [ ] **Step 1: Failing test:** every box is inside x 80 to 400, y 36 to 540; no two overlap for 1, 4, 5 and 200 tabs; the centre of each box hits itself; none covers `stash_close(expansion)`; `first_tab` past the end hits nothing.
- [ ] **Step 2:** Run `test_stash_layout`; expect a build failure.
- [ ] **Step 3: Implement.** Shared tabs draw with `draw_storage` on `StashView::items`. The stash's gold shows on Personal only.
- [ ] **Step 4:** Run it with `test_storage_close`; expect PASS, and `d2d` builds.
- [ ] **Step 5: Commit** `stash: the tab strip, materials and grail pages`.

### Task 8: Clicks, controller and touch

**Files:** create `apps/d2d/session/stash_tabs.cpp`; modify `apps/d2d/session.hpp`, `items/cursor.{hpp,cpp}`, `session/update.cpp`, `session/input.cpp` (`pad_snap_points`), `session/touch.cpp`; test `tests/test_stash_clicks.cpp`.

**Interfaces — Consumes:** `StashClick`, the commands. **Produces:** `CursorClick shared_stash_command(const Scene&, const StashView&, const std::optional<d2s::Item>& held, const OpenPanels&, StashClick, int mouse_x, int mouse_y)`.

- [ ] **Step 1: Failing test:** hand full on a tab gives `StashPut`, or `StashStack` on its own stack; hand empty gives `StashTake`; Ctrl gives `to_bag`; Ctrl on an inventory item with Materials or Grail open gives `StashSend`, and with a store open still sells; on Personal every click gives what it gives today.
- [ ] **Step 2:** Run `test_stash_clicks`; expect a build failure.
- [ ] **Step 3: Implement.** Right-click a tab to rename it: typing goes to the name, Enter keeps it, Escape cancels, neither closes the stash. The wheel over the strip scrolls the tabs. Closing the stash returns to Personal. No strip when `net_game` or `lan_client`, or `available` is false. Gold's coin is inert off Personal. The strip's boxes and the pages' cells join `pad_snap_points`.
- [ ] **Step 4:** Run it with `test_equip_bag` and `test_panel_navigation`; expect PASS.
- [ ] **Step 5: Commit** `stash: clicks, renaming, controller and touch`.

### Task 9: The switch and the docs

**Files:** modify `apps/d2d/main.cpp` (`kToggles`, cfg read, `World::open_stash` on entering), `apps/d2d/options.cpp`, `apps/launcher/main.cpp`, `apps/d2d/README.md`, `README.md`, `docs/research/re/deviations.md` ("Additions").

- [ ] **Step 1:** Add `{ "shared_stash", &g_shared_stash }`, default false; `shared_stash = 1` in d2d.cfg turns it on and `--toggle` wins; the launcher gets a "Shared stash" box beside Widescreen.
- [ ] **Step 2:** When the stash can't open (locked or unreadable), show the reason in the game's OK popup once, and play on with Personal alone.
- [ ] **Step 3:** Write the docs: what it does, where its files are, and that restoring an old character backup can duplicate or lose shared items.
- [ ] **Step 4:** Run the whole `ctest --test-dir build`, `python3 tools/presubmit.py --quick` and `python3 tools/pr_guard.py`; record passed, failed and skipped.
- [ ] **Step 5: Commit** `stash: the shared_stash switch, off by default`.

### Task 10: Played on the real game (the player)

- [ ] Run `test_stash_materials` with the game files: every code is real. Then drop its "unverified" note.
- [ ] Back up the save folder. Turn the switch on; move items through every tab between two characters; restart; nothing is missing or doubled.
- [ ] Kill d2d mid-game: character and stash both return to the last save.
- [ ] Open a character in the original game: it loads.
- [ ] Look over the strip, materials and grail pages; report what to change.
