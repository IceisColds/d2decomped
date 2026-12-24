#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Differential oracle for a raised maximum life: whom Oak Sage's % reaches, and what the change
does to the life there is. FUN_0056b7e0 -> FUN_005cedc0 and FUN_0055b800, game.exe 1.14d's own code.

What game.exe does:
  - The Oak Sage Aura (Skills.txt 298, do 65, aurafilter 0x10103) goes the way Prayer does
    (prayer_heal.py, whose units and hooks these are): FUN_005cedc0 tests no unit type, so
    item_maxhp_percent (76) lands on the list of every living player and monster unit of the
    caster's side in range, a hireling's and a summon's too. It moves no hitpoints: 76 has no
    ItemStatCost `direct` flag.
  - 76 is an op 11 stat of maxhp (7), whose fcallback calls the hook FUN_005348c0 (a player,
    0x534915) and the monster stat init (0x573e5b, hirelings and summons too) put on the unit's
    full list: FUN_0055b800. For stat 7 (0x55b8ec) it sets hitpoints to life x new / old
    (an old maximum under 0x100 counts as 0x100), at least 1 and at most the new maximum; a dead
    unit's stay. Stat 9's (0x55b9a6) does the same for mana. So a % that comes and goes gives
    and takes the same share of the life; it heals nothing.
  - A monster unit's regeneration (stat 0x4a) follows: (new >> 8) x MonStats2's DamageRegen >> 4.

Run:
  cd tools/emu && uv run python max_life_share.py [--mutation-check]
  cd tools/emu && uv run python max_life_share.py --dump-cases > ../../tests/max_life_share_cases.inc
"""
import argparse
import random
import struct
import sys

import prayer_heal as walk

ENTRY = 0x55B800
STAT_MAXLIFE_PERCENT = 76
FILTER_OAK_SAGE = 0x10103
PERCENT = 60
WALKS = [
    ("a hireling or a summon in range", 0, (walk.pet(20, 10),), (1,)),
    ("a player of the party in range", 0, (walk.player(-12, 9),), (1,)),
    ("past the radius", 0, (walk.pet(33, 0), walk.player(0, 33)), (0, 0)),
    ("an enemy, one with noAura, a dead one", 0, (walk.pet(2, 2, align=0), walk.pet(2, 3, no_aura=1), walk.pet(3, 3, mode=walk.MODE_DEAD)), (0, 0, 0)),
]
MUTATIONS = ("adds-the-gain", "keeps-the-life", "no-floor")


def cases():
    rows = [(500 << 8, 1000 << 8, 1600 << 8), (1000 << 8, 1000 << 8, 1600 << 8), (800 << 8, 1600 << 8, 1000 << 8),
            (1, 1600 << 8, 100 << 8), (0, 1000 << 8, 1600 << 8), (77, 0x80, 0x300), (900 << 8, 1000 << 8, 1000 << 8)]
    rng = random.Random(4660)
    while len(rows) < 60:
        old, new = rng.randrange(0x100, 3000 << 8), rng.randrange(0x100, 3000 << 8)
        rows.append((rng.randrange(1, old + 1), old, new))
    return rows


def model(life, old, new, bug=None):
    if new == old or old <= 0 or life <= 0:
        return life
    if bug == "adds-the-gain":
        return min(life + max(new - old, 0), new)
    if bug == "keeps-the-life":
        return min(life, new)
    share = int(struct.unpack("<f", struct.pack("<f", new / max(old, 0x100) * life))[0])
    return min(share if bug == "no-floor" else max(share, 1), new)


class Oracle(walk.Oracle):
    def __init__(self):
        super().__init__()
        self.rows = self.e.alloc(400 * 0x144)
        self.e.w32(self.tables + 0xBCC, self.rows)
        self.monster_row = self.e.alloc(0x400)
        self.monster = False
        self.e.hook(0x55B7E0, lambda _em: self.monster_row if self.monster else 0, 0)

    def reached(self, allies, in_town):
        """The % each ally's list holds after one pulse, and whether any hitpoints moved."""
        base = walk.Case("", 32, 0, in_town, 1, 60 << 8, 60 << 8, allies)
        self.run(base)                                      # the units as they stand; Prayer's stat at 0
        self.unit_nodes.clear()
        self.node_info.clear()
        before = dict(self.stats)
        ctx, em = self.aura_ctx, self.e
        em.mu.mem_write(ctx, b"\x00" * 0x80)
        for at, value in ((0, 0x95), (4, 298), (8, 10), (12, 51)):
            em.w32(ctx + at, value)
        for k in range(6):
            em.w32(ctx + 0x10 + 4 * k, STAT_MAXLIFE_PERCENT if k == 0 else 0xFFFFFFFF)
            em.w32(ctx + 0x28 + 4 * k, PERCENT if k == 0 else 0)
        em.call(walk.ADDR_WALK_AREA, 0, 0, base.radius, FILTER_OAK_SAGE, walk.ADDR_AURA_APPLY, ctx, 1, 0, 0, ecx=self.game, edx=self.units[0])
        got = tuple(int(any(self.node_info[node]["stats"].get(STAT_MAXLIFE_PERCENT) == PERCENT for node in self.unit_nodes.get(unit, ())))
                    for unit in self.units[1:1 + len(allies)])
        return got, before == self.stats

    def share(self, stat, life, old, new, monster=False):
        unit = self.units[0]
        self.monster = monster
        self.e.w32(unit, 1 if monster else 0)
        self.stats.clear()
        self.stats[(unit, stat - 1)] = life
        self.e.call(ENTRY, 0, stat << 16, old, new, ecx=self.game, edx=unit)
        return self.stats[(unit, stat - 1)]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--dump-cases", action="store_true")
    parser.add_argument("--mutation-check", action="store_true")
    args = parser.parse_args()
    oracle = Oracle()
    rows = cases()
    if args.dump_cases:
        print("// Stock game.exe 1.14d, FUN_0055b800 on a changed maxhp (0x55b8ec); generated by tools/emu/max_life_share.py --dump-cases.")
        print("struct MaxLifeShareCase { int life, old_max, new_max, want; };")
        print("inline constexpr MaxLifeShareCase kMaxLifeShareCases[] = {")
        for life, old, new in rows:
            print(f"    {{ {life}, {old}, {new}, {oracle.share(7, life, old, new)} }},")
        print("};")
        return 0
    bad = 0
    for name, in_town, allies, want in WALKS:
        got, still = oracle.reached(allies, in_town)
        bad += got != want or not still
        print(f"{'OK  ' if got == want and still else 'FAIL'} {name}: the % on {got}, hitpoints {'as they were' if still else 'moved'}")
    for life, old, new in rows:
        for stat, monster in ((7, False), (7, True), (9, False)):
            got = oracle.share(stat, life, old, new, monster)
            if got != model(life, old, new):
                bad += 1
                print(f"FAIL stat {stat} monster {monster} {life} {old} -> {new}: game.exe {got}, model {model(life, old, new)}")
    print(f"{'FAIL' if bad else 'PASS'}: {len(WALKS)} walks, {len(rows) * 3} changed maxima, {bad} differ")
    if args.mutation_check:
        for bug in MUTATIONS:
            caught = any(oracle.share(7, *row) != model(*row, bug=bug) for row in rows)
            bad += not caught
            print(f"{'OK   mutation caught' if caught else 'FAIL mutation not caught'}: {bug}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
