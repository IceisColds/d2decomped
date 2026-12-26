// SPDX-License-Identifier: GPL-3.0-or-later
// A bare list of items outside a character's save: a u32 count, then each
// item as a .d2s writes it (d2s_write.hpp, save version 0x60). The shared
// stash's file is made of them.
#pragma once

#include "d2s_items.hpp"
#include "d2s_write.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

namespace d2d::d2s {

inline void write_item_list(std::vector<std::byte>& out, const std::vector<Item>& items, const ItemTables& tables) {
    detail::BitWriter writer;
    writer.write(std::uint32_t(items.size()), 32);
    for (const auto& item : items) detail::write_item(writer, item, tables);
    out.insert(out.end(), writer.out.begin(), writer.out.end());
}

// The list at `offset`, which moves past it. Throws on one that doesn't parse.
inline std::vector<Item> read_item_list(std::span<const std::byte> bytes, std::size_t& offset, const ItemTables& tables) {
    if (offset > bytes.size()) throw std::runtime_error("item list: past the end");
    detail::Bits bits{ bytes.subspan(offset) };
    const std::uint32_t count = bits.read(32);
    std::vector<Item> items;                     // no reserve: the count isn't to be trusted, the bytes run out first
    for (std::uint32_t i = 0; i < count; ++i) items.push_back(detail::item(bits, tables));
    offset += bits.pos / 8;
    return items;
}

}  // namespace d2d::d2s
