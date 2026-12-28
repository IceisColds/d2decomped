# SPDX-License-Identifier: GPL-3.0-or-later
import json
import unittest

from report import summarize


def event(kind, amount=1, name="Vex", difficulty=2, boss=0, hardcore=0):
    return f"1700000000\t{name}\t1\t1\t{hardcore}\t{difficulty}\t42\t81\t{kind}\t{amount}\tdiablo\t{boss}\n"


def first(rows):
    return next(iter(summarize(rows)["heroes"].values()))


class CareerTests(unittest.TestCase):
    def test_overlap(self):
        hero = first([event(kind, boss=int(kind == "superunique"))
                      for kind in ("normal", "champion", "unique", "superunique", "minion")])
        self.assertEqual((hero["kills"], hero["elites"], hero["bosses"]), (5, 3, 1))
        self.assertEqual(hero["victims"], {"diablo": 5})

    def test_party_and_modes(self):
        result = summarize([event("drop", 9), event("drop", 7, "Nox"), event("sale", 4),
                            event("sale", 2, hardcore=1), event("gold_loss", 3), event("xp_loss", 200)])
        heroes = list(result["heroes"].values())
        self.assertEqual([hero["gold"] for hero in heroes], [13, 7, 2])
        self.assertEqual((heroes[0]["gold_loss"], heroes[0]["xp_loss"]), (3, 200))

    def test_streak(self):
        hero = first([event("normal")] * 4 + [event("death", difficulty=1), event("unique")])
        self.assertEqual((hero["best"], hero["streak"]), (4, 1))
        self.assertEqual(hero["recent_deaths"][0]["streak"], 4)
        self.assertEqual(hero["areas"]["Nightmare / area 42"]["deaths"], 1)
        self.assertEqual(hero["areas"]["Hell / area 42"]["deaths"], 0)

    def test_repeated_deaths(self):
        hero = first([event("death")] * 7)
        self.assertEqual(len(hero["recent_deaths"]), 5)
        self.assertEqual(hero["killers"]["diablo"], 7)
        self.assertEqual(hero["best"], 0)

    def test_bad_rows(self):
        result = summarize(["invalid\n", event("unknown"), event("drop", -2), event("sale").rstrip()])
        self.assertEqual(result, {"heroes": {}, "skipped": 4})

    def test_large_totals(self):
        result = summarize([event("sale", 2000000000)] * 3)
        hero = next(iter(json.loads(json.dumps(result))["heroes"].values()))
        self.assertEqual(hero["gold"], 6000000000)


if __name__ == "__main__":
    unittest.main()
