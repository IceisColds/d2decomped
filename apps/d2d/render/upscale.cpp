// SPDX-License-Identifier: GPL-3.0-or-later
// The xbr filter: Hyllian's xBR rule at 2x, its first level, written from the published description. A picture's
// four pixels round a grid point share one question: does an edge run along one diagonal or the other? Colours
// needn't match, only be nearer along it than across, so it works on Diablo's grain, where Scale2x's test for equal
// neighbours changes one pixel in fifteen.
#include "render/upscale.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <future>
#include <stdexcept>

namespace d2d::client {
namespace {

using Pixel = std::uint32_t;                          // four bytes as they lie, alpha last
constexpr int kBorder = 2;                            // pixels past the picture's edge the rule reads, the edge's own again
constexpr std::size_t kBytes = sizeof(Pixel);

// How far apart two colours look: green counts most, blue least. 1785 at most, so eight fit 16 bits.
// Two channels at a time, no branch and no abs, so that the compiler makes it wide.
inline Pixel apart(Pixel first, Pixel second) {
    constexpr Pixel kEven = 0x00ff00ffU, kGuard = 0x01000100U;
    const Pixel outer = ((first & kEven) | kGuard) - (second & kEven), inner = ((first >> 8 & kEven) | kGuard) - (second >> 8 & kEven);
    // A guard bit still there: no borrow, first was the greater or equal. Else the difference is turned round.
    const auto turned = [](Pixel off) {
        const Pixel less = (~off & kGuard) >> 8;
        return ((off ^ (less * 0xffU)) & kEven) + less;
    };
    const Pixel sides = turned(outer), green = turned(inner);
    return 2 * (sides & 0x1ffU) + 4 * (green & 0x1ffU) + (sides >> 16);
}

inline Pixel halfway(Pixel first, Pixel second) { return (first & second) + (((first ^ second) & 0xfefefefeU) >> 1); }

// For the grid points of a row, each with the pixel up left of it at [column]: how unlike the two pixels are on
// the falling diagonal, and on the rising one.
struct Diagonals {
    std::vector<std::uint16_t> falling, rising;
};

void measure(const Pixel* upper, const Pixel* lower, int count, Diagonals& into) {
    auto* __restrict falling = into.falling.data();
    auto* __restrict rising = into.rising.data();
    for (int column = 0; column < count; ++column) falling[column] = std::uint16_t(apart(upper[column], lower[column + 1]));
    for (int column = 0; column < count; ++column) rising[column] = std::uint16_t(apart(upper[column + 1], lower[column]));
}

// Which diagonal an edge runs along at each grid point of a row, from its own and its four neighbours' pairs:
// all bits where the rising one's pixels are the more alike, for `rises`, or the falling one's, for `falls`.
struct Edges {
    std::vector<Pixel> rises, falls;
};

void decide(const Diagonals& above, const Diagonals& here, const Diagonals& below, int count, Edges& into) {
    // Falling less rising, a point's own pair four times.
    const auto off = [](const std::uint16_t* rising, const std::uint16_t* falling, int column) { return int(falling[column]) - int(rising[column]); };
    const auto *rising = here.rising.data(), *falling = here.falling.data(), *rising_above = above.rising.data(), *falling_above = above.falling.data(),
               *rising_below = below.rising.data(), *falling_below = below.falling.data();
    auto* __restrict rises = into.rises.data();
    auto* __restrict falls = into.falls.data();
    const int last = count - 1;
    for (int column = 1; column < last; ++column) {
        const int unlike = 4 * off(rising, falling, column) + off(rising, falling, column - 1) + off(rising, falling, column + 1)
                           + off(rising_above, falling_above, column) + off(rising_below, falling_below, column);
        rises[column] = Pixel(-unlike >> 31);          // over 0: all its bits
        falls[column] = Pixel(unlike >> 31);
    }
}

// The nearer of the two to the centre's colour.
inline Pixel nearer(Pixel centre, Pixel one, Pixel other) {
    const auto first = Pixel(int(apart(centre, other) - apart(centre, one)) >> 31);   // all bits: `other` is
    return one ^ ((one ^ other) & first);
}

// One of each pixel's four children, for a picture row. It goes halfway to the nearer of the two pixels its corner
// touches, `over` and `beside`, where the edge cuts that corner off.
void children(const Pixel* row, const Pixel* over, const Pixel* beside, const Pixel* cut, int width, Pixel* __restrict output) {
    for (int column = 0; column < width; ++column) {
        const Pixel centre = row[column];
        output[column] = centre ^ ((centre ^ halfway(centre, nearer(centre, over[column], beside[column]))) & cut[column]);
    }
}

void rows(std::span<const std::uint8_t> source, int width, int height, std::uint8_t* output, int begin, int end) {
    const int across = width + 2 * kBorder;
    const auto pitch = std::size_t(width) * kBytes;
    std::vector<Pixel> pixels(std::size_t(across) * std::size_t(end - begin + 2 * kBorder));
    // The row's pixel 0; from kBorder rows before `begin` to kBorder after the last.
    const auto line = [&](int row) { return pixels.data() + std::size_t(across) * std::size_t(row - begin + kBorder) + kBorder; };
    for (int row = begin - kBorder; row < end + kBorder; ++row) {
        auto* const into = line(row);
        std::memcpy(into, source.data() + std::size_t(std::clamp(row, 0, height - 1)) * pitch, pitch);
        for (int column = 1; column <= kBorder; ++column) {
            into[-column] = into[0];
            into[width - 1 + column] = into[width - 1];
        }
    }
    const int points = across - 1;
    std::array<Diagonals, 3> diagonals;
    for (auto& each : diagonals) { each.falling.resize(std::size_t(points)); each.rising.resize(std::size_t(points)); }
    std::array<Edges, 2> edges;
    for (auto& each : edges) { each.rises.resize(std::size_t(points)); each.falls.resize(std::size_t(points)); }
    // Grid row n lies under picture row n.
    const auto measured = [&](int row) -> Diagonals& { return diagonals[std::size_t(row - begin + 3) % diagonals.size()]; };
    const auto decided = [&](int row) -> Edges& { return edges[std::size_t(row - begin + 2) % edges.size()]; };
    const auto measure_row = [&](int row) { measure(line(row) - kBorder, line(row + 1) - kBorder, points, measured(row)); };
    const auto decide_row = [&](int row) { decide(measured(row - 1), measured(row), measured(row + 1), points, decided(row)); };
    for (int row = begin - 2; row <= begin; ++row) measure_row(row);
    decide_row(begin - 1);
    std::vector<Pixel> left(pitch / kBytes), right(left.size()), made(left.size() * 2);
    // The half of a picture row's output towards the row `over`, the edges between them cutting its corners.
    const auto put = [&](int row, int half, const Pixel* over, const Pixel* left_cut, const Pixel* right_cut) {
        children(line(row), over, line(row) - 1, left_cut - 1, width, left.data());
        children(line(row), over, line(row) + 1, right_cut, width, right.data());
        for (std::size_t column = 0; column < left.size(); ++column) {
            made[column * 2] = left[column];
            made[column * 2 + 1] = right[column];
        }
        std::memcpy(output + std::size_t(row * 2 + half) * pitch * 2, made.data(), pitch * 2);
    };
    for (int row = begin; row < end; ++row) {
        measure_row(row + 1);
        decide_row(row);
        const auto& above = decided(row - 1);
        const auto& below = decided(row);
        put(row, 0, line(row - 1), above.rises.data() + kBorder, above.falls.data() + kBorder);
        put(row, 1, line(row + 1), below.falls.data() + kBorder, below.rises.data() + kBorder);
    }
}

}  // namespace

void upscale(std::span<const std::uint8_t> source, int width, int height, std::vector<std::uint8_t>& output, int workers) {
    if (width <= 0 || height <= 0 || source.size() != std::size_t(width) * std::size_t(height) * kBytes)
        throw std::invalid_argument("not a frame to upscale");
    output.resize(source.size() * 4);
    workers = std::clamp(workers, 1, std::min(16, height));
    // Futures, not std::jthread: Xcode 16.4's libc++ has none. They wait where they end, thrown past too.
    std::vector<std::future<void>> bands;
    bands.reserve(std::size_t(workers));
    for (int part = 1; part < workers; ++part)
        bands.push_back(std::async(std::launch::async, rows, source, width, height, output.data(), height * part / workers, height * (part + 1) / workers));
    rows(source, width, height, output.data(), 0, height / workers);
    for (auto& band : bands) band.get();
}

void keep_plain(std::span<const std::uint8_t> source, int width, int height, int x, int y, int radius, std::vector<std::uint8_t>& output) {
    const auto pitch = std::size_t(width) * kBytes;
    for (int row = std::max(y - radius, 0); row <= std::min(y + radius, height - 1); ++row)
        for (int column = std::max(x - radius, 0); column <= std::min(x + radius, width - 1); ++column) {
            if ((column - x) * (column - x) + (row - y) * (row - y) > radius * radius) continue;
            const auto* const pixel = source.data() + std::size_t(row) * pitch + std::size_t(column) * kBytes;
            auto* const made = output.data() + (std::size_t(row) * pitch * 2 + std::size_t(column) * kBytes) * 2;
            for (const std::size_t spot : { std::size_t{ 0 }, kBytes, pitch * 2, pitch * 2 + kBytes }) std::memcpy(made + spot, pixel, kBytes);
        }
}

}  // namespace d2d::client
