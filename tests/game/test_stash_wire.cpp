// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// The shared stash's commands and its part of the View over the wire
// (protocol.cpp, replication.cpp): whole, and refused when malformed.
#include "stash_fixture.hpp"

#include <protocol.hpp>
#include <replication.hpp>
#include <world.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <span>
#include <string>
#include <variant>
#include <vector>

using namespace d2d::game;
using namespace d2d::test;

namespace {

void commands() {
    const std::vector<Command> all{
        cmd::StashShow{ StashPage::kGrail, 1203 }, cmd::StashPut{ StashPage::kShared, 70000, 3, 4 },
        cmd::StashTake{ StashPage::kMaterials, -1, "r01", true }, cmd::StashTake{ StashPage::kShared, 91, "", false },
        cmd::StashSend{ StashPage::kMaterials, 0, 12 }, cmd::StashStack{ 77 }, cmd::StashAddTab{}, cmd::StashNameTab{ 3, "Rings" } };
    for (const auto& command : all) {
        const auto bytes = encode(command);
        const auto back = decode(bytes);
        assert(back && back->index() == command.index() && encode(*back) == bytes);
        for (std::size_t length = 0; length < bytes.size(); ++length) assert(!decode(std::span(bytes).first(length)));
        auto longer = bytes;
        longer.push_back(0);
        assert(!decode(longer));
    }
    const auto taken = decode(encode(cmd::StashTake{ StashPage::kMaterials, -1, "r01", true }));
    const auto* take = taken ? std::get_if<cmd::StashTake>(&*taken) : nullptr;
    assert(take && take->page == StashPage::kMaterials && take->item == -1 && take->code == "r01" && take->to_bag);
    const auto put = decode(encode(cmd::StashPut{ StashPage::kShared, 70000, 3, 4 }));
    const auto* placed = put ? std::get_if<cmd::StashPut>(&*put) : nullptr;
    assert(placed && placed->index == 70000 && placed->col == 3 && placed->row == 4);
    auto bad_page = encode(cmd::StashShow{ StashPage::kShared, 0 });
    bad_page[2] = 4;
    assert(!decode(bad_page));
    auto bad_kind = encode(cmd::StashAddTab{});
    bad_kind[1] = 99;
    assert(!decode(bad_kind));
}

void view() {
    const StashData fixture;
    View sent;
    sent.level = &fixture.data.town;
    ViewEncoder encoder;
    View received;
    const auto send = [&] {
        const auto bytes = encode_view(fixture.data, sent, encoder);
        const bool applied = apply_view(fixture.data, bytes, received);
        assert(applied);
        return bytes.size();
    };
    send();
    const auto quiet = send();
    assert(!received.stash.available && received.stash.items.empty());
    auto item = bag_item("rin", 2, 3);
    item.id = 41;
    sent.stash = { .available = true, .page = StashPage::kShared, .index = 1, .tab_names = { "", "Rings" }, .items = { item },
                   .materials = { { "r01", 70000 } }, .grail_found = 3, .grail_total = 500 };
    assert(send() > quiet);
    const auto& got = received.stash;
    assert(got.available && got.page == StashPage::kShared && got.index == 1 && got.tab_names == sent.stash.tab_names);
    assert(got.items.size() == 1 && got.items[0].id == 41 && got.items[0].column == 2 && got.items[0].row == 3);
    assert(got.materials.size() == 1 && got.materials[0].first == "r01" && got.materials[0].second == 70000);
    assert(got.grail_found == 3 && got.grail_total == 500);
    assert(send() == quiet);                                // unchanged: nothing more than before
    assert(received.stash.items.size() == 1);
}

}  // namespace

int main() try {
    commands();
    view();
    std::puts("test_stash_wire: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_stash_wire: %s\n", error.what());
    return 1;
}
