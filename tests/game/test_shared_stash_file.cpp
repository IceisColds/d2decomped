// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// The shared stash's file (character/shared_stash.hpp): what goes in comes
// back whole, a damaged file is refused and left as it was, and one running
// d2d at a time holds each stash.
#include <d2s_items.hpp>
#include <d2s_write.hpp>
#include <shared_stash.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;
using d2d::d2s::Item;

namespace {

constexpr StashKind kSoftcore{ .hardcore = false, .expansion = true };

d2d::d2s::ItemTables made_tables() {
    d2d::d2s::ItemTables tables;
    tables.stats.resize(200);
    tables.stats[7] = { .save_bits = 9, .save_add = 32 };
    tables.stats[107] = { .save_bits = 3, .save_add = 0, .param_bits = 9 };
    tables.armor.insert("uap");
    tables.compact.insert("r01");
    tables.compact.insert("gcv");
    return tables;
}

Item stored(const std::string& code, int column, int row) {
    Item item;
    item.code = code;
    item.panel = d2d::d2s::item_panel::kStash;
    item.column = column;
    item.row = row;
    item.identified = true;
    return item;
}

Item shako() {
    Item item = stored("uap", 1, 2);
    item.quality = 7;
    item.unique_id = 248;
    item.ilvl = 85;
    item.uid = 0x12345678;
    item.defense = 141;
    item.max_durability = 12;
    item.durability = 9;
    item.socketed = true;
    item.sockets = 1;
    item.props = { { .stat = 7, .param = 0, .value = 40 }, { .stat = 107, .param = 54, .value = 2 } };
    Item rune = stored("r01", 0, 0);
    rune.location = d2d::d2s::item_location::kSocketed;
    item.socketed_items.push_back(std::move(rune));
    return item;
}

SharedStash filled() {
    SharedStash stash;
    stash.kind = kSoftcore;
    stash.tabs.clear();
    stash.tabs.push_back({ .name = "Rings", .items = { shako(), stored("r01", 5, 7) } });
    stash.tabs.push_back({ .name = "", .items = { stored("gcv", 0, 0) } });
    stash.materials["gcv"].assign(300, stored("gcv", 0, 0));
    stash.grail.push_back(shako());
    return stash;
}

std::vector<char> read_all(const fs::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(stream), {} };
}

// The checksum put right again after a test changed the bytes.
void sum_again(std::vector<std::byte>& bytes) {
    const std::uint32_t sum = d2d::d2s::save_checksum(bytes);
    std::memcpy(bytes.data() + 0x0C, &sum, sizeof sum);
}

void round_trip(const d2d::d2s::ItemTables& tables) {
    const auto bytes = encode_stash(filled(), tables);
    const auto back = decode_stash(bytes, kSoftcore, tables);
    assert(back);
    assert(back->kind == kSoftcore);
    assert(back->tabs.size() == 2 && back->tabs[0].name == "Rings" && back->tabs[1].name.empty());
    assert(back->tabs[0].items.size() == 2);
    const Item& hat = back->tabs[0].items[0];
    assert(hat.code == "uap" && hat.column == 1 && hat.row == 2 && hat.unique_id == 248 && hat.uid == 0x12345678);
    assert(hat.defense == 141 && hat.durability == 9);
    assert(hat.props.size() == 2 && hat.props[1].param == 54 && hat.props[1].value == 2);
    assert(hat.socketed_items.size() == 1 && hat.socketed_items[0].code == "r01");
    assert(back->materials.size() == 1 && back->materials.at("gcv").size() == 300);
    assert(back->grail.size() == 1 && back->grail[0].unique_id == 248);
    assert(encode_stash(*back, tables) == bytes);
}

void empty_last_tabs_drop(const d2d::d2s::ItemTables& tables) {
    SharedStash stash;
    stash.kind = kSoftcore;
    stash.tabs = { { .name = "", .items = {} }, { .name = "", .items = { stored("r01", 0, 0) } }, { .name = "", .items = {} }, { .name = "", .items = {} } };
    auto back = decode_stash(encode_stash(stash, tables), kSoftcore, tables);
    assert(back && back->tabs.size() == 2 && back->tabs[1].items.size() == 1);   // an empty tab before a full one stays
    stash.tabs = { { .name = "", .items = {} }, { .name = "Keep", .items = {} }, { .name = "", .items = {} } };
    back = decode_stash(encode_stash(stash, tables), kSoftcore, tables);
    assert(back && back->tabs.size() == 2 && back->tabs[1].name == "Keep");
    stash.tabs = { { .name = "", .items = {} } };
    back = decode_stash(encode_stash(stash, tables), kSoftcore, tables);
    assert(back && back->tabs.size() == 1);
}

void damaged(const d2d::d2s::ItemTables& tables) {
    const auto bytes = encode_stash(filled(), tables);
    for (std::size_t length = 0; length < bytes.size(); ++length)
        assert(!decode_stash(std::span(bytes).first(length), kSoftcore, tables));
    for (std::size_t at = 0; at < bytes.size(); ++at) {
        auto changed = bytes;
        changed[at] ^= std::byte{ 0x11 };
        assert(!decode_stash(changed, kSoftcore, tables));
    }
    // Cut short with its size and checksum put right: the lists run out.
    for (std::size_t length = 0x10; length < bytes.size(); ++length) {
        std::vector<std::byte> cut(bytes.begin(), bytes.begin() + std::ptrdiff_t(length));
        const auto size = std::uint32_t(length);
        std::memcpy(cut.data() + 8, &size, sizeof size);
        sum_again(cut);
        assert(!decode_stash(cut, kSoftcore, tables));
    }
    auto longer = bytes;                                    // bytes past the end
    longer.push_back(std::byte{ 0 });
    const auto size = std::uint32_t(longer.size());
    std::memcpy(longer.data() + 8, &size, sizeof size);
    sum_again(longer);
    assert(!decode_stash(longer, kSoftcore, tables));
}

void wrong_kind(const d2d::d2s::ItemTables& tables) {
    const auto bytes = encode_stash(filled(), tables);
    assert(!decode_stash(bytes, { .hardcore = true, .expansion = true }, tables));
    assert(!decode_stash(bytes, { .hardcore = false, .expansion = false }, tables));
}

void huge_count(const d2d::d2s::ItemTables& tables) {
    auto bytes = encode_stash(filled(), tables);
    std::memset(bytes.data() + 0x12, 0xff, 4);              // the tab count, after the header and two flags
    sum_again(bytes);
    assert(!decode_stash(bytes, kSoftcore, tables));
}

void names() {
    assert(stash_file_name(kSoftcore) == "shared-softcore-expansion.d2stash");
    assert(stash_file_name({ .hardcore = true, .expansion = false }) == "shared-hardcore-classic.d2stash");
}

void load(const fs::path& dir, const d2d::d2s::ItemTables& tables) {
    const auto fresh = load_stash(dir, kSoftcore, tables);  // no file: a new one
    assert(fresh && fresh->kind == kSoftcore && fresh->tabs.size() == 1 && fresh->materials.empty() && fresh->grail.empty());
    const auto file = dir / stash_file_name(kSoftcore);
    const std::string garbage = "not a stash at all";
    { std::ofstream out(file, std::ios::binary); out << garbage; }
    assert(!load_stash(dir, kSoftcore, tables));
    const auto after = read_all(file);
    assert(std::string(after.begin(), after.end()) == garbage);
    const auto bytes = encode_stash(filled(), tables);
    { std::ofstream out(file, std::ios::binary); out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size())); }
    const auto back = load_stash(dir, kSoftcore, tables);
    assert(back && back->materials.at("gcv").size() == 300);
    fs::remove(file);
    fs::create_directory(file);                             // there, but not readable as a file
    assert(!load_stash(dir, kSoftcore, tables));
    fs::remove(file);
}

void lock(const fs::path& dir) {
    auto first = StashLock::take(dir, kSoftcore);
    assert(first);
    assert(!StashLock::take(dir, kSoftcore));
    assert(StashLock::take(dir, { .hardcore = true, .expansion = true }));
    std::optional<StashLock> moved = std::move(first);
    first.reset();
    assert(!StashLock::take(dir, kSoftcore));               // the lock went with the move
    moved.reset();
    assert(StashLock::take(dir, kSoftcore));
}

}  // namespace

int main() try {
    const auto tables = made_tables();
    const fs::path dir = fs::temp_directory_path() / "d2d_test_shared_stash_file";
    fs::remove_all(dir);
    fs::create_directories(dir);
    round_trip(tables);
    empty_last_tabs_drop(tables);
    damaged(tables);
    wrong_kind(tables);
    huge_count(tables);
    names();
    load(dir, tables);
    lock(dir);
    fs::remove_all(dir);
    std::puts("test_shared_stash_file: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_shared_stash_file: %s\n", error.what());
    return 1;
}
