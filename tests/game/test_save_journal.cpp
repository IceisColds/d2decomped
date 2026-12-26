// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// Files that change together (character/save_journal.hpp): stopped after any
// write, the next start leaves them all old or all new; a file changed since
// is never written over; a disk that fills up leaves the old ones.
#include <d2s_write.hpp>
#include <save_journal.hpp>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#ifndef _WIN32
#include <csignal>
#include <sys/resource.h>
#endif

namespace fs = std::filesystem;
using namespace d2d::game;

namespace {

std::vector<std::byte> bytes_of(std::string_view text) {
    const auto bytes = std::as_bytes(std::span(text));
    return { bytes.begin(), bytes.end() };
}

std::string read(const fs::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(stream), {} };
}

void write(const fs::path& path, std::string_view text) {
    std::ofstream stream(path, std::ios::binary);
    stream.write(text.data(), std::streamsize(text.size()));
}

constexpr const char* kJournal = "shared-stash.journal";

struct Folder {
    fs::path dir = fs::temp_directory_path() / "d2d_test_save_journal";
    Folder() { fs::remove_all(dir); fs::create_directories(dir); }
    ~Folder() { std::error_code error; fs::remove_all(dir, error); }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;
};

// Two files there already, a third that's new.
std::vector<PendingFile> three(const fs::path& dir) {
    write(dir / "One.d2s", "one old");
    write(dir / "Two.d2s", "two old");
    fs::remove(dir / "stash");
    return { { .path = dir / "One.d2s", .before = bytes_of("one old"), .after = bytes_of("one new") },
             { .path = dir / "Two.d2s", .before = bytes_of("two old"), .after = bytes_of("two new, longer") },
             { .path = dir / "stash", .before = {}, .after = bytes_of("stash new") } };
}

void assert_new(const fs::path& dir) {
    assert(read(dir / "One.d2s") == "one new");
    assert(read(dir / "Two.d2s") == "two new, longer");
    assert(read(dir / "stash") == "stash new");
    assert(!fs::exists(dir / kJournal));
}

void commits() {
    const Folder folder;
    const auto files = three(folder.dir);
    const auto why = commit_files(folder.dir, files);
    assert(why.empty());
    assert_new(folder.dir);
    assert(finish_journal(folder.dir) == JournalResult::kNone);
}

// The journal a commit of `files` leaves if it's cut off.
std::string journal_of(const std::vector<PendingFile>& files) {
    const auto bytes = encode_journal(files);
    return { reinterpret_cast<const char*>(bytes.data()), bytes.size() };
}

void all_or_nothing() {
    const Folder folder;
    const auto journal = journal_of(three(folder.dir));
    for (std::size_t written = 0; written <= 3; ++written) {
        const auto files = three(folder.dir);
        write(folder.dir / kJournal, journal);
        for (std::size_t i = 0; i < written; ++i)
            write(files[i].path, std::string_view(reinterpret_cast<const char*>(files[i].after.data()), files[i].after.size()));
        const auto result = finish_journal(folder.dir);
        assert(result == JournalResult::kFinished);
        assert_new(folder.dir);
    }
    // Cut off while the journal itself was being written: nothing had changed yet.
    for (std::size_t length = 0; length < journal.size(); ++length) {
        (void)three(folder.dir);
        write(folder.dir / kJournal, std::string_view(journal).substr(0, length));
        const auto result = finish_journal(folder.dir);
        assert(result == JournalResult::kNone);
        assert(read(folder.dir / "One.d2s") == "one old" && read(folder.dir / "Two.d2s") == "two old" && !fs::exists(folder.dir / "stash"));
        assert(!fs::exists(folder.dir / kJournal));
    }
}

void changed_elsewhere() {
    const Folder folder;
    const auto journal = journal_of(three(folder.dir));
    (void)three(folder.dir);
    write(folder.dir / kJournal, journal);
    write(folder.dir / "Two.d2s", "played elsewhere");
    const auto result = finish_journal(folder.dir);
    assert(result == JournalResult::kRefused);
    assert(read(folder.dir / "One.d2s") == "one old" && read(folder.dir / "Two.d2s") == "played elsewhere" && !fs::exists(folder.dir / "stash"));
    assert(!fs::exists(folder.dir / kJournal) && fs::exists(folder.dir / "shared-stash.journal.refused"));
    assert(finish_journal(folder.dir) == JournalResult::kNone);
}

// A character deleted since isn't brought back.
void deleted_since() {
    const Folder folder;
    const auto journal = journal_of(three(folder.dir));
    (void)three(folder.dir);
    write(folder.dir / kJournal, journal);
    fs::remove(folder.dir / "One.d2s");
    assert(finish_journal(folder.dir) == JournalResult::kRefused);
    assert(!fs::exists(folder.dir / "One.d2s"));
}

void path_escape() {
    const Folder folder;
    const auto inner = folder.dir / "save";
    fs::create_directories(inner);
    for (const char* name : { "..", "a/b.d2s", "a\\b.d2s", "c:x.d2s" }) {
        const auto why = commit_files(inner, { { .path = fs::path(name), .before = {}, .after = bytes_of("x") } });
        assert(!why.empty());
        assert(!fs::exists(inner / kJournal));
    }
    // Nor one in another folder.
    const auto outside = commit_files(inner, { { .path = folder.dir / "x.d2s", .before = {}, .after = bytes_of("x") } });
    assert(!outside.empty() && !fs::exists(folder.dir / "x.d2s"));
    // Nor by a journal that was changed to name one, its sum put right.
    auto journal = encode_journal({ { .path = inner / "abcdef.d2s", .before = {}, .after = bytes_of("x") } });
    const std::string_view inside = "abcdef.d2s", escaped = "../def.d2s";
    const auto found = std::ranges::search(journal, std::as_bytes(std::span(inside)));
    assert(!found.empty());
    std::ranges::copy(std::as_bytes(std::span(escaped)), found.begin());
    const auto sum = d2d::d2s::save_checksum(journal);
    std::memcpy(journal.data() + 0x0C, &sum, sizeof sum);
    write(inner / kJournal, std::string_view(reinterpret_cast<const char*>(journal.data()), journal.size()));
    assert(finish_journal(inner) == JournalResult::kRefused);
    assert(!fs::exists(folder.dir / "def.d2s"));
}

void put_back() {
    const Folder folder;
    const auto files = three(folder.dir);
    fs::create_directories(folder.dir / "stash" / "in the way");   // the third can't be written
    const auto why = commit_files(folder.dir, files);
    assert(!why.empty());
    assert(read(folder.dir / "One.d2s") == "one old" && read(folder.dir / "Two.d2s") == "two old");
    assert(!fs::exists(folder.dir / kJournal));
}

void disk_full() {
#ifndef _WIN32
    const Folder folder;
    const auto files = three(folder.dir);
    std::signal(SIGXFSZ, SIG_IGN);
    rlimit old{};
    getrlimit(RLIMIT_FSIZE, &old);
    rlimit low = old;
    low.rlim_cur = 8;
    if (setrlimit(RLIMIT_FSIZE, &low) != 0) return;
    const auto why = commit_files(folder.dir, files);
    setrlimit(RLIMIT_FSIZE, &old);
    assert(!why.empty());
    assert(read(folder.dir / "One.d2s") == "one old" && read(folder.dir / "Two.d2s") == "two old" && !fs::exists(folder.dir / "stash"));
#endif
}

}  // namespace

int main() try {
    commits();
    all_or_nothing();
    changed_elsewhere();
    deleted_since();
    path_escape();
    put_back();
    disk_full();
    std::puts("test_save_journal: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_save_journal: %s\n", error.what());
    return 1;
}
