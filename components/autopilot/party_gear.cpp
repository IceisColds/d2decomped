// SPDX-License-Identifier: GPL-3.0-or-later
#include "party_gear.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace d2d::autopilot {
namespace {

// Rectangular Hungarian assignment. Free dummy columns let a wearer pass.
// Unlike taking the biggest single gain, this preserves alternatives for
// someone who can benefit from only one of the available items.
using Row = std::vector<const GearOffer*>;
std::vector<const GearOffer*> match(const std::vector<Row>& offers, int priority) {
    const auto wearers = offers.size(), columns = offers.front().size() + wearers;
    std::vector<double> row_price(wearers + 1), col_price(columns + 1);
    std::vector<std::size_t> owner(columns + 1), prev(columns + 1);
    for (std::size_t i = 1; i <= wearers; ++i) {
        owner[0] = i;
        std::size_t col = 0;
        std::vector<bool> used(columns + 1);
        std::vector<double> slack(columns + 1, std::numeric_limits<double>::infinity());
        do {
            used[col] = true;
            const auto wearer = owner[col];
            const auto& row = offers[wearer - 1];
            double delta = std::numeric_limits<double>::infinity();
            std::size_t next = 0;
            for (std::size_t to = 1; to <= columns; ++to) {
                if (used[to]) continue;
                const auto* offer = to <= row.size() ? row[to - 1] : nullptr;
                const double gain = offer ? offer->tip.gain * (int(wearer - 1) == priority ? 1.5 : 1.0) : 0.;
                const double cost = -gain - row_price[wearer] - col_price[to];
                if (cost < slack[to]) { slack[to] = cost; prev[to] = col; }
                if (slack[to] < delta) { delta = slack[to]; next = to; }
            }
            for (std::size_t to = 0; to <= columns; ++to) {
                if (used[to]) { row_price[owner[to]] += delta; col_price[to] -= delta; }
                else slack[to] -= delta;
            }
            col = next;
        } while (owner[col]);
        do {
            const auto last = prev[col];
            owner[col] = owner[last];
            col = last;
        } while (col);
    }
    std::vector<const GearOffer*> result(wearers);
    for (std::size_t to = 1; to <= columns - wearers; ++to)
        if (owner[to]) result[owner[to] - 1] = offers[owner[to] - 1][to - 1];
    return result;
}
}  // namespace

std::vector<GearMove> allocate_gear(const std::vector<GearOffer>& offers, int spares,
                                    int item_count, int heroes, int priority) {
    if (heroes <= 0 || spares <= 0 || spares > item_count || offers.empty()) return {};
    std::vector<GearMove> moves;
    // -1 is still worn, 0 is a spare, positive numbers identify the releasing move.
    std::vector<int> available(std::size_t(item_count), -1);
    std::fill_n(available.begin(), spares, 0);
    std::vector<bool> reserved(available.size());
    for (const bool merc : { false, true }) {
        std::vector<bool> assigned(std::size_t(heroes), false);
        for (;;) {
            std::vector<Row> rows(assigned.size(), Row(available.size()));
            bool any = false;
            for (const auto& offer : offers) {
                if (offer.tip.merc != merc || offer.tip.required || offer.tip.gain <= 1.f || !std::isfinite(offer.tip.gain)) continue;
                if (offer.seat < 0 || offer.seat >= heroes || offer.item < 0 || offer.item >= item_count) continue;
                const auto row = std::size_t(offer.seat), col = std::size_t(offer.item);
                if (assigned[row] || reserved[col] || available[col] < 0) continue;
                auto& best = rows[row][col];
                if (!best || offer.tip.gain > best->tip.gain) best = &offer;
                any = true;
            }
            if (!any) break;
            for (const auto* pick : match(rows, priority)) {
                if (!pick) continue;
                const auto item = std::size_t(pick->item);
                assigned[std::size_t(pick->seat)] = true;
                reserved[item] = true;
                moves.push_back({ pick->tip, available[item] });
                if (pick->releases >= spares && pick->releases < item_count) {
                    auto& release = available[std::size_t(pick->releases)];
                    if (release < 0) release = int(moves.size());
                }
            }
        }
    }
    return moves;
}
}  // namespace d2d::autopilot
