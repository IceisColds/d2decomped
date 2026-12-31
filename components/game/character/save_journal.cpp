// SPDX-License-Identifier: GPL-3.0-or-later
// Definitions for save_journal.hpp.
//
// The journal, little-endian: "D2SJ", u32 version, u32 size, u32 checksum
// at 0x0C (the .d2s's own sum, which skips those four bytes), u32 files;
// each a u16 length and its name (UTF-8, plain or a leader's party member), the u64 hash of what
// it was, and a u32 length and its new bytes. It reaches the disk whole
// before the first file changes, so one that doesn't parse changed nothing.
#include "save_journal.hpp"

#include <d2s_write.hpp>
#include <log.hpp>
#include <save_file.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace d2d::game {

namespace {

constexpr const char* kJournalName = "shared-stash.journal";
constexpr std::string_view kMagic = "D2SJ";
constexpr std::uint32_t kVersion = 1;
constexpr std::size_t kSizeAt = 8, kChecksumAt = 12, kHeaderSize = 16;

struct Entry { std::string name; std::uint64_t before = 0; std::vector<std::byte> after; };

// FNV-1a, 64 bits. A missing file hashes as an empty one.
std::uint64_t hash_of(std::span<const std::byte> bytes) {
    std::uint64_t hash = 0xcbf29ce484222325u;
    for (const auto byte : bytes) hash = (hash ^ std::uint64_t(byte)) * 0x100000001b3u;
    return hash;
}

template <class Number> void put(std::vector<std::byte>& out, Number value) {
    static_assert(std::is_trivially_copyable_v<Number>);
    const auto offset = out.size();
    out.resize(offset + sizeof value);
    std::memcpy(out.data() + offset, &value, sizeof value);
}

std::string name_of(const fs::path& path) {
    const auto name = path.filename().u8string();
    return { reinterpret_cast<const char*>(name.data()), name.size() };
}

fs::path path_of(const fs::path& dir, const std::string& name) {
    return dir / fs::path(std::u8string(reinterpret_cast<const char8_t*>(name.data()), name.size()));
}

// A file right in the folder, on every platform.
bool plain_name(std::string_view name) {
    return !name.empty() && name != "." && name != ".." && name.find_first_of(std::string_view("/\\:\0", 4)) == std::string_view::npos;
}

// Only the roster directory beside its leader's save may cross the journal's
// single-folder boundary. Never follow a redirected party directory.
bool party_name(const fs::path& dir, std::string_view name, const auto& includes) {
    const auto slash = name.find('/');
    if (slash == std::string_view::npos) return false;
    const auto folder = name.substr(0, slash), member = name.substr(slash + 1);
    constexpr std::string_view suffix = "-party";
    if (!plain_name(folder) || !folder.ends_with(suffix) || folder.size() <= suffix.size()
        || !plain_name(member) || !member.ends_with(".d2s") || member.size() <= 4) return false;
    const auto leader = folder.substr(0, folder.size() - suffix.size());
    if (leader.find('.') != std::string_view::npos || member.find('.') != member.size() - 4
        || !includes(std::string(leader) + ".d2s")) return false;
    std::error_code error;
    const auto base = fs::canonical(dir, error);
    if (error) return false;
    const auto expected = path_of(base, std::string(folder));
    const auto actual = fs::canonical(expected, error);
    return !error && actual == expected && fs::is_directory(actual, error);
}

std::string relative_name(const fs::path& dir, const fs::path& path) {
    if (path.parent_path() == dir) return name_of(path);
    if (path.parent_path().parent_path() != dir) return {};
    return name_of(path.parent_path()) + "/" + name_of(path);
}

// Its bytes, empty when there's none; nullopt when it's there but can't be read.
std::optional<std::vector<std::byte>> read_file(const fs::path& path) {
    std::error_code error;
    const auto type = fs::status(path, error).type();
    if (type == fs::file_type::not_found) return std::vector<std::byte>{};
    if (type != fs::file_type::regular) return std::nullopt;
    std::ifstream stream(path, std::ios::binary);
    const std::vector<char> raw{ std::istreambuf_iterator<char>(stream), {} };
    if (!stream.is_open() || stream.bad()) return std::nullopt;
    const auto bytes = std::as_bytes(std::span(raw));
    return std::vector<std::byte>{ bytes.begin(), bytes.end() };
}

// nullopt for one that's damaged or cut short.
std::optional<std::vector<Entry>> decode_journal(std::span<const std::byte> bytes) {
    std::size_t offset = 0;
    const auto left = [&] { return bytes.size() - offset; };
    const auto number = [&]<class Number>(Number& value) {
        if (left() < sizeof value) return false;
        std::memcpy(&value, bytes.data() + offset, sizeof value);
        offset += sizeof value;
        return true;
    };
    if (bytes.size() < kHeaderSize || std::memcmp(bytes.data(), kMagic.data(), kMagic.size()) != 0) return std::nullopt;
    offset = kMagic.size();
    std::uint32_t version = 0, size = 0, sum = 0, count = 0;
    if (!number(version) || !number(size) || !number(sum) || !number(count)) return std::nullopt;
    if (version != kVersion || size != bytes.size() || sum != d2d::d2s::save_checksum(bytes)) return std::nullopt;
    std::vector<Entry> entries;
    for (std::uint32_t i = 0; i < count; ++i) {
        auto& entry = entries.emplace_back();
        std::uint16_t name_length = 0;
        if (!number(name_length) || left() < name_length) return std::nullopt;
        entry.name.assign(reinterpret_cast<const char*>(bytes.data() + offset), name_length);
        offset += name_length;
        std::uint32_t length = 0;
        if (!number(entry.before) || !number(length) || left() < length) return std::nullopt;
        const auto after = bytes.subspan(offset, length);
        entry.after.assign(after.begin(), after.end());
        offset += length;
    }
    if (left() != 0) return std::nullopt;
    return entries;
}

}  // namespace

static std::vector<std::byte> encode_batch(const fs::path& dir, const std::vector<PendingFile>& files) {
    std::vector<std::byte> out;
    const auto magic = std::as_bytes(std::span(kMagic));
    out.insert(out.end(), magic.begin(), magic.end());
    put(out, kVersion);
    put(out, std::uint32_t{ 0 });                 // the size and the checksum, once it's whole
    put(out, std::uint32_t{ 0 });
    put(out, std::uint32_t(files.size()));
    for (const auto& file : files) {
        const auto name = relative_name(dir, file.path);
        put(out, std::uint16_t(name.size()));
        const auto letters = std::as_bytes(std::span(name));
        out.insert(out.end(), letters.begin(), letters.end());
        put(out, hash_of(file.before));
        put(out, std::uint32_t(file.after.size()));
        out.insert(out.end(), file.after.begin(), file.after.end());
    }
    const auto size = std::uint32_t(out.size());
    std::memcpy(out.data() + kSizeAt, &size, sizeof size);
    const std::uint32_t sum = d2d::d2s::save_checksum(out);
    std::memcpy(out.data() + kChecksumAt, &sum, sizeof sum);
    return out;
}

std::vector<std::byte> encode_journal(const std::vector<PendingFile>& files) {
    return encode_batch(files.empty() ? fs::path{} : files.front().path.parent_path(), files);
}

std::string commit_files(const fs::path& dir, const std::vector<PendingFile>& files) {
    const auto includes = [&](const std::string& leader) {
        return std::ranges::find(files, path_of(dir, leader), &PendingFile::path) != files.end();
    };
    for (const auto& file : files) {
        const auto name = relative_name(dir, file.path);
        const bool local = file.path.parent_path() == dir;
        if (local ? !plain_name(name) : dir.empty() || !party_name(dir, name, includes))
            return "not a file of " + dir.string() + ": " + file.path.string();
    }
    std::error_code error;
    fs::create_directories(dir, error);
    const auto journal = dir / kJournalName;
    if (auto why = d2d::d2s::write_file_atomic(journal, encode_batch(dir, files)); !why.empty()) return why;
    for (std::size_t written = 0; written < files.size(); ++written) {
        auto why = d2d::d2s::write_file_atomic(files[written].path, files[written].after);
        if (why.empty()) continue;
        // Back to the old ones. If the disk won't take those either, the journal stays for finish_journal.
        bool restored = true;
        for (std::size_t i = 0; i < written; ++i) {
            if (files[i].before.empty()) restored = fs::remove(files[i].path, error) && restored;
            else restored = d2d::d2s::write_file_atomic(files[i].path, files[i].before).empty() && restored;
        }
        if (restored) fs::remove(journal, error);
        return why;
    }
    fs::remove(journal, error);
    return {};
}

JournalResult finish_journal(const fs::path& dir) {
    const auto journal = dir / kJournalName;
    std::error_code error;
    if (!fs::exists(journal, error)) return JournalResult::kNone;
    const auto bytes = read_file(journal);
    if (!bytes) return JournalResult::kPending;
    const auto entries = decode_journal(*bytes);
    if (!entries) {                               // never whole, so no file was touched
        fs::remove(journal, error);
        return JournalResult::kNone;
    }
    const auto known = [&](const Entry& entry) {
        const auto includes = [&](const std::string& leader) {
            return std::ranges::find(*entries, leader, &Entry::name) != entries->end();
        };
        if (!plain_name(entry.name) && !party_name(dir, entry.name, includes)) return false;
        const auto now = read_file(path_of(dir, entry.name));
        return now && (hash_of(*now) == entry.before || *now == entry.after);
    };
    if (!std::ranges::all_of(*entries, known)) {
        fs::rename(journal, dir / (std::string(kJournalName) + ".refused"), error);
        d2d::log::warn("an unfinished save in {} was set aside: a character or the shared stash has changed since", dir.string());
        return JournalResult::kRefused;
    }
    for (const auto& entry : *entries)
        if (const auto why = d2d::d2s::write_file_atomic(path_of(dir, entry.name), entry.after); !why.empty()) {
            d2d::log::warn("an unfinished save: {}", why);
            return JournalResult::kPending;
        }
    fs::remove(journal, error);
    d2d::log::info("an unfinished save in {} is whole now", dir.string());
    return JournalResult::kFinished;
}

}  // namespace d2d::game
