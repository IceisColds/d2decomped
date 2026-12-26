// SPDX-License-Identifier: GPL-3.0-or-later
// Definitions for shared_stash.hpp.
//
// The file, little-endian: "D2ST", u32 version, u32 size, u32 checksum at
// 0x0C (the .d2s's own sum, which skips those four bytes), u8 hardcore,
// u8 expansion; u32 tabs, each a u16 length, its name (UTF-8) and an item
// list (d2s item_list.hpp); u32 materials, each a 4-byte code and an item
// list; the grail's item list.
#include "shared_stash.hpp"

#include "save_journal.hpp"

#include <d2s_items.hpp>
#include <d2s_write.hpp>
#include <item_list.hpp>

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <expected>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32)
#  include <windows.h>
#elif !defined(__vita__) && !defined(__SWITCH__)
#  include <fcntl.h>
#  include <sys/file.h>
#  include <unistd.h>
#endif

namespace d2d::game {

namespace {

constexpr std::string_view kMagic = "D2ST";
[[maybe_unused]] constexpr const char* kLockName = "shared-stash.lock";   // none on a console
constexpr std::uint32_t kVersion = 1;
constexpr std::size_t kSizeAt = 8, kChecksumAt = 12, kHeaderSize = 16;
constexpr std::size_t kCodeSize = 4;

template <class Number> void put(std::vector<std::byte>& out, Number value) {
    static_assert(std::is_trivially_copyable_v<Number>);
    const auto offset = out.size();
    out.resize(offset + sizeof value);
    std::memcpy(out.data() + offset, &value, sizeof value);
}

void put_text(std::vector<std::byte>& out, std::string_view text) {
    const auto bytes = std::as_bytes(std::span(text));
    out.insert(out.end(), bytes.begin(), bytes.end());
}

struct Reader {
    std::span<const std::byte> bytes;
    std::size_t offset = 0;
    template <class Number> Number get() {
        Number value{};
        if (bytes.size() - offset < sizeof value) throw std::runtime_error("cut short");
        std::memcpy(&value, bytes.data() + offset, sizeof value);
        offset += sizeof value;
        return value;
    }
    std::string text(std::size_t length) {
        if (bytes.size() - offset < length) throw std::runtime_error("cut short");
        std::string out(reinterpret_cast<const char*>(bytes.data() + offset), length);
        offset += length;
        return out;
    }
};

}  // namespace

std::string stash_file_name(StashKind kind) {
    return std::string("shared-") + (kind.hardcore ? "hardcore" : "softcore") + (kind.expansion ? "-expansion" : "-classic") + ".d2stash";
}

std::vector<std::byte> encode_stash(const SharedStash& stash, const d2d::d2s::ItemTables& tables) {
    std::vector<std::byte> out;
    put_text(out, kMagic);
    put(out, kVersion);
    put(out, std::uint32_t{ 0 });                 // the size and the checksum, once it's whole
    put(out, std::uint32_t{ 0 });
    put(out, std::uint8_t(stash.kind.hardcore));
    put(out, std::uint8_t(stash.kind.expansion));
    std::size_t tab_count = stash.tabs.size();
    while (tab_count > 1 && stash.tabs[tab_count - 1].items.empty() && stash.tabs[tab_count - 1].name.empty()) --tab_count;
    put(out, std::uint32_t(tab_count));
    for (std::size_t i = 0; i < tab_count; ++i) {
        const auto& tab = stash.tabs[i];
        const auto length = std::min<std::size_t>(tab.name.size(), std::numeric_limits<std::uint16_t>::max());
        put(out, std::uint16_t(length));
        put_text(out, std::string_view(tab.name).substr(0, length));
        d2d::d2s::write_item_list(out, tab.items, tables);
    }
    put(out, std::uint32_t(std::ranges::count_if(stash.materials, [](const auto& pile) { return !pile.second.empty(); })));
    for (const auto& [code, pile] : stash.materials) {
        if (pile.empty()) continue;
        std::string padded = code;
        padded.resize(kCodeSize, ' ');
        put_text(out, padded);
        d2d::d2s::write_item_list(out, pile, tables);
    }
    d2d::d2s::write_item_list(out, stash.grail, tables);
    const auto size = std::uint32_t(out.size());
    std::memcpy(out.data() + kSizeAt, &size, sizeof size);
    const std::uint32_t sum = d2d::d2s::save_checksum(out);
    std::memcpy(out.data() + kChecksumAt, &sum, sizeof sum);
    return out;
}

std::expected<SharedStash, std::string> decode_stash(std::span<const std::byte> bytes, StashKind kind, const d2d::d2s::ItemTables& tables) {
    try {
        if (bytes.size() < kHeaderSize) return std::unexpected("cut short");
        Reader reader{ .bytes = bytes };
        if (reader.text(kMagic.size()) != kMagic) return std::unexpected("not a shared stash");
        if (const auto version = reader.get<std::uint32_t>(); version != kVersion) return std::unexpected("version " + std::to_string(version) + " isn't known here");
        if (reader.get<std::uint32_t>() != bytes.size()) return std::unexpected("cut short");
        if (reader.get<std::uint32_t>() != d2d::d2s::save_checksum(bytes)) return std::unexpected("bad checksum");
        SharedStash stash;
        stash.kind.hardcore = reader.get<std::uint8_t>() != 0;
        stash.kind.expansion = reader.get<std::uint8_t>() != 0;
        if (stash.kind != kind) return std::unexpected("another kind of character's");
        stash.tabs.clear();
        const auto tab_count = reader.get<std::uint32_t>();
        for (std::uint32_t i = 0; i < tab_count; ++i) {
            auto& tab = stash.tabs.emplace_back();
            const std::size_t length = reader.get<std::uint16_t>();
            tab.name = reader.text(length);
            tab.items = d2d::d2s::read_item_list(bytes, reader.offset, tables);
        }
        if (stash.tabs.empty()) stash.tabs.emplace_back();
        const auto pile_count = reader.get<std::uint32_t>();
        for (std::uint32_t i = 0; i < pile_count; ++i) {
            auto code = reader.text(kCodeSize);
            code.erase(code.find_last_not_of(' ') + 1);
            stash.materials[std::move(code)] = d2d::d2s::read_item_list(bytes, reader.offset, tables);
        }
        stash.grail = d2d::d2s::read_item_list(bytes, reader.offset, tables);
        if (reader.offset != bytes.size()) return std::unexpected("more than a stash in it");
        return stash;
    } catch (const std::exception& error) {
        return std::unexpected(std::string(error.what()));
    }
}

std::expected<SharedStash, std::string> load_stash(const std::filesystem::path& dir, StashKind kind, const d2d::d2s::ItemTables& tables) {
    namespace fs = std::filesystem;
    const auto file = dir / stash_file_name(kind);
    std::error_code error;
    const auto status = fs::status(file, error);
    if (status.type() == fs::file_type::not_found) {
        SharedStash stash;
        stash.kind = kind;
        return stash;
    }
    if (status.type() != fs::file_type::regular) return std::unexpected(file.string() + " can't be read");
    std::ifstream stream(file, std::ios::binary);
    const std::vector<char> raw{ std::istreambuf_iterator<char>(stream), {} };
    if (!stream.is_open() || stream.bad()) return std::unexpected(file.string() + " can't be read");
    auto stash = decode_stash(std::as_bytes(std::span(raw)), kind, tables);
    if (!stash) return std::unexpected(file.string() + ": " + stash.error());
    return stash;
}

#if defined(_WIN32)
std::optional<StashLock> StashLock::take(const std::filesystem::path& dir) {
    std::error_code error;
    std::filesystem::create_directories(dir, error);
    // Shared with nobody while it's open.
    HANDLE file = ::CreateFileW((dir / kLockName).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return std::nullopt;
    return StashLock(file);
}
StashLock::~StashLock() { if (held) ::CloseHandle(*held); }
#elif defined(__vita__) || defined(__SWITCH__)
std::optional<StashLock> StashLock::take(const std::filesystem::path&) { return StashLock(std::nullopt); }   // one d2d at a time
StashLock::~StashLock() = default;
#else
std::optional<StashLock> StashLock::take(const std::filesystem::path& dir) {
    std::error_code error;
    std::filesystem::create_directories(dir, error);
    const int file = ::open((dir / kLockName).c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (file < 0) return std::nullopt;
    if (::flock(file, LOCK_EX | LOCK_NB) != 0 && errno == EWOULDBLOCK) {   // another error: a filesystem with no locks
        ::close(file);
        return std::nullopt;
    }
    return StashLock(file);
}
StashLock::~StashLock() { if (held) ::close(*held); }
#endif

StashLock::StashLock(StashLock&& other) noexcept : held(std::exchange(other.held, std::nullopt)) {}
StashLock& StashLock::operator=(StashLock&& other) noexcept {
    std::swap(held, other.held);
    return *this;
}

JournalResult finish_saves(const std::filesystem::path& dir) {
    const auto lock = StashLock::take(dir);
    return lock ? finish_journal(dir) : JournalResult::kPending;
}

}  // namespace d2d::game
