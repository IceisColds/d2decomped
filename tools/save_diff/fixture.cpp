// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic test data only. Never opens a file or reads an existing save.
#include <d2s_write.hpp>
#include <iostream>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

int main(int argc, char**) {
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    using namespace d2d::d2s;
    const bool later = argc > 1;
    ItemTables tables;
    tables.stats.resize(16);
    for (auto& stat : tables.stats) stat.csv_bits = 16;
    Header h;
    h.name = "Fixture";
    h.level = later ? 36 : 35;
    h.cls = 6;
    h.status = 0x20;
    h.difficulty[0] = 0x84;
    h.merc_seed = 10;
    if (later) {
        h.quests[0][72] = 1;
        h.waypoints[0][4] = 2;
    }
    Stats stats;
    stats.values[kLevel] = h.level;
    stats.values[kStr] = later ? 80 : 75;
    stats.values[kExp] = later ? 55000 : 54000;
    stats.skills[0] = later ? 2 : 1;
    Item ring;
    ring.code = "rin";
    ring.uid = 73;
    ring.ilvl = 29;
    ring.location = later ? item_location::kStored : item_location::kEquipped;
    ring.panel = later ? item_panel::kStash : 0;
    ring.slot = later ? 0 : body_location::kRightRing;
    const auto bytes = write_save({}, h, stats, {ring}, tables);
    std::cout.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
}
