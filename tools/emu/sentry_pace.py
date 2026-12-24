# SPDX-License-Identifier: GPL-3.0-or-later
"""A sentry's next think after a shot: aidel frames past the shot's mode.

uv run python sentry_pace.py

The sentries' think (FUN_005ea3d0) drops the pending thinks and starts the
shot's mode (S2 9 or SQ 0xe; pet_ais.py checks those calls). This runs the
mode's end for real, FUN_005a8030, for the five sentries' classes: it asks for
mode 1 (NU, FUN_005a7c20 hooked), and that mode's start FUN_005a73e0 files
event 2, the think, at the frame + MonStats aidel (15 when 0) unless one is
due later. Prints `PASS`, or the first failure. d2d: `Fight::pets_turn`,
tests/game/test_trap_shots.cpp.
"""
import struct
import sys

from unicorn.x86_const import UC_X86_REG_EIP

from emu import RET_MAGIC, Emu

CLASSES = (410, 411, 412, 415, 416)     # wakeofdestruction, chargeboltsentry, lightningsentry, infernosentry, deathsentry
ROW, STATS2 = 0x1a8, 0x134


def main():
    machine = Emu()
    asked, filed, due = [], [], [0]
    tables, game = machine.alloc(0x1000), machine.alloc(0x200)
    machine.w32(0x744304, tables)
    machine.w32(tables + 0xa80, 500)
    rows = machine.alloc(ROW * 500)
    machine.w32(tables + 0xa78, rows)
    machine.w32(tables + 0xa98, 500)
    machine.w32(tables + 0xa90, machine.alloc(STATS2 * 500))
    machine.hook(0x639df0, lambda emulated: 0, 2)                       # none of the states it asks for
    machine.hook(0x5541b0, lambda emulated: 0, 0)
    machine.hook(0x620210, lambda emulated: 0, 2)
    machine.hook(0x553540, lambda emulated: 0, 2)
    machine.hook(0x553570, lambda emulated: 0, 1)
    machine.hook(0x5415a0, lambda emulated: due[0], 1)                  # the pending think's frame
    machine.hook(0x5417d0, lambda emulated: filed.append((emulated.arg(0), emulated.arg(1))) or 0, 4)
    machine.hook(0x5a7c20, lambda emulated: asked.append(emulated.r32(emulated.arg(1))) or 1, 3)
    cases = 0
    for monster_class in CLASSES:
        for difficulty in range(3):
            for mode in (9, 0xe):
                for aidel, wants in ((15, 15), (0, 15), (7, 7)):
                    now = 1000 + cases
                    row = rows + ROW * monster_class
                    machine.mu.mem_write(row + 0x4f, bytes([aidel] * 3))
                    machine.mu.mem_write(row + 2, struct.pack("<h", monster_class))
                    unit, data = machine.alloc(0x200), machine.alloc(0x100)
                    machine.w32(unit, 1)
                    machine.w32(unit + 4, monster_class)
                    machine.w32(unit + 0x10, mode)
                    machine.w32(unit + 0x14, data)
                    machine.w32(data, row)
                    machine.w32(game + 0xa8, now)
                    machine.mu.mem_write(game + 0x6a, b"\1")
                    machine.mu.mem_write(game + 0x6d, bytes([difficulty]))
                    asked.clear()
                    machine.call(0x5a8030, ecx=game, edx=unit, limit=100000)
                    if machine.mu.reg_read(UC_X86_REG_EIP) != RET_MAGIC or asked != [1]:
                        raise SystemExit(f"FAIL: class {monster_class} mode {mode}'s end asked for {asked}")
                    request = machine.alloc(0x40)
                    machine.w32(request, 1)
                    machine.w32(request + 4, unit)
                    for due[0], expected in ((-1 & 0xffffffff, [(2, now + wants)]), (now + 40, [])):
                        filed.clear()
                        machine.call(0x5a73e0, ecx=game, edx=request, limit=100000)
                        if filed != expected:
                            raise SystemExit(f"FAIL: class {monster_class}, aidel {aidel}: {filed}, not {expected}")
                    cases += 1
    print(f"PASS: {cases} ends of modes 9 and 14 stand, the think aidel frames on")
    return 0


if __name__ == "__main__":
    sys.exit(main())
