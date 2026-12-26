// SPDX-License-Identifier: GPL-3.0-or-later
// The CharacterStore (docs/design/multiplayer.md, rule 7): where the game
// server loads characters from and writes them to, kept apart from the live
// game. Locally, the .d2s files in the save directory (d2s_write.hpp).
// A save is written only when the new bytes parse back as the same
// character; into a temp file renamed over the old one only when the whole
// file reached the disk (save_file.hpp); and the first time
// d2d writes over a save it didn't make, the original is kept as .d2s.bak.
#pragma once

#include "gamedata.hpp"
#include "save_journal.hpp"

#include <d2s.hpp>
#include <d2s_items.hpp>
#include <d2s_write.hpp>
#include <rules.hpp>
#include <save_file.hpp>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <expected>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace d2d::game {

struct Character;
struct GameData;
struct SharedStash;

struct CharacterStore {
    std::filesystem::path dir;
    const d2d::d2s::ItemTables* tables = nullptr;

    [[nodiscard]] std::filesystem::path path(const std::string& name) const { return dir / (name + ".d2s"); }

    // The character as its file is now, or why not.
    [[nodiscard]] std::expected<Character, std::string> load(const std::string& name, const GameData& game_data) const;

    // Writes the character; "" when it's done, else why not (nothing written).
    // `merc`: what the merc wears (write_save's), nullptr to keep the file's.
    std::string save(const d2d::d2s::Header& header, const d2d::d2s::Stats& stats, const std::vector<d2d::d2s::Item>& items,
                     const std::vector<d2d::d2s::Item>* corpse = nullptr, const std::vector<d2d::d2s::Item>* merc = nullptr,
                     const std::optional<d2d::d2s::Item>* golem = nullptr) const {
        const auto pending = prepare(header, stats, items, corpse, merc, golem);
        return pending ? replace(*pending) : pending.error();
    }

    // save()'s file, checked but not written: for a save of several at once (commit_files).
    [[nodiscard]] std::expected<PendingFile, std::string> prepare(const d2d::d2s::Header& header, const d2d::d2s::Stats& stats,
        const std::vector<d2d::d2s::Item>& items, const std::vector<d2d::d2s::Item>* corpse = nullptr, const std::vector<d2d::d2s::Item>* merc = nullptr,
        const std::optional<d2d::d2s::Item>* golem = nullptr) const;
    // Prepared characters and the shared stash, all or none: "" when they're written. The last
    // stash stays as .d2stash.bak.
    [[nodiscard]] std::string save_with_stash(std::vector<PendingFile> files, const SharedStash& stash) const;

    // A whole .d2s from elsewhere (a game.exe host's save-back, net-join.md
    // "Save-back"): written when it parses as a save of `name` with a
    // good checksum. FUN_0045c520 checks only the magic and the size; d2d
    // checks more and keeps the .bak, as save() does.
    std::string save_bytes(const std::string& name, std::span<const std::byte> bytes) const {
        if (!tables) return "no item tables";
        if (name.empty() || name.find_first_of("/\\.") != std::string::npos) return "bad name";
        try {
            if (d2d::d2s::parse_header(bytes).name != name) return "the save is another character's";
            std::uint32_t checksum = 0;
            std::memcpy(&checksum, bytes.data() + 0x0c, 4);
            if (checksum != d2d::d2s::save_checksum(bytes)) return "bad checksum";
            d2d::d2s::parse_items(bytes, *tables);
        } catch (const std::exception& error) {
            return std::string("not a save: ") + error.what();
        }
        const auto file = path(name);
        auto before = file_bytes(file);
        if (const auto kept = d2d::d2s::unsupported_save_header(before)) return kept->refused;
        return replace({ .path = file, .before = std::move(before), .after = { bytes.begin(), bytes.end() } });
    }

    // A file `prepare` checked, written.
    [[nodiscard]] std::string write(const PendingFile& pending) const { return replace(pending); }

private:
    static std::vector<std::byte> file_bytes(const std::filesystem::path& file);
    // One file: the first .bak, then save_file.hpp's checked temp file and
    // rename, so a failed write (a full disk) leaves it as it was.
    [[nodiscard]] std::string replace(const PendingFile& pending) const;
    static void keep_original(const PendingFile& pending);   // that first .bak
};

// One that doesn't parse stays in the save (write_save keeps it) and no golem comes.
std::optional<d2d::d2s::Item> golem_of(std::span<const std::byte> bytes, const d2d::d2s::ItemTables& tables);
// A whole .d2s's bytes as the in-game character; throws when they aren't one.
Character character_of(const GameData& game_data, std::span<const std::byte> bytes);

// A character made in d2d (the char-create screen): CharStats.txt's start
// (stats, life = vit + hpadd, mana = int, stamina; the start skill at 1;
// its items, each count of them: beltable ones in the belt, one with a loc
// on that body slot, the rest and those that can't in the class's inventory
// grid, as game.exe places them), level 1, normal difficulty, no hotkeys. A stack comes
// full (javelins: 60), a quiver with 250 in a hand or 100 elsewhere.
// Each item of the first slot gets +1 to StartSkill (FUN_00534c70: stat
// 0x6b, item_singleskill, param the skill: Fire Bolt on the Sorceress's
// staff, Raise Skeleton on the Necromancer's wand).
struct NewCharacter { d2d::d2s::Header header; d2d::d2s::Stats stats; std::vector<d2d::d2s::Item> items; };
NewCharacter new_character(const GameData& game_data, int cls, const std::string& name, bool hardcore, bool expansion, d2d::rules::Rng& rng);

}  // namespace d2d::game
