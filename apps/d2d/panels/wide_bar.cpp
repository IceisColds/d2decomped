// SPDX-License-Identifier: GPL-3.0-or-later
// Definitions for panels/wide_bar.hpp.
#include "panels/wide_bar.hpp"

#include <screen_size.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <utility>
#include <vector>

namespace d2d::client {

namespace {

constexpr int kClassic = 800, kTall = 104;
// The bar's columns of plain stone, right of its left scroll and left of its right one. The stretch starts in them.
constexpr int kLeftPlain = 190, kLeftPlainEnd = 203, kRightPlain = 596, kRightPlainEnd = 610;
// Its plate: its first row, and how many rows its rails and their shadow take at the top and the foot.
constexpr int kPlateTop = 56, kTopRail = 6, kFootRail = 5;
// invchar6's frame 2, the character screen's lower left: plain stone under the last attribute.
constexpr int kStoneFrame = 2, kStoneLeft = 6, kStoneTop = 74, kStoneWide = 160, kStoneLap = 24;
constexpr int kStoneTall = kTall - kPlateTop - kTopRail - kFootRail;

// Palette indices, 0 see-through.
struct Picture {
    int width;
    std::vector<std::uint8_t> pixels = std::vector<std::uint8_t>(std::size_t(width) * kTall);
    [[nodiscard]] std::uint8_t& at(int x, int y) { return pixels[std::size_t(y) * std::size_t(width) + std::size_t(x)]; }
    [[nodiscard]] std::uint8_t at(int x, int y) const { return pixels[std::size_t(y) * std::size_t(width) + std::size_t(x)]; }
};

bool as_expected(const dc6::Sprite& bar, const dc6::Sprite& panels) {
    const auto cels = rules::control_panel_cels(rules::ScreenSize{ kClassic, 600, true });
    if (int(bar.frames_per_direction()) < cels.count || int(panels.frames_per_direction()) <= kStoneFrame) return false;
    for (int cel = 0; cel < cels.count; ++cel) {
        const auto& frame = bar.frame(0, std::uint32_t(cel));
        if (int(frame.height) > kTall || cels.x[std::size_t(cel)] + int(frame.width) > kClassic) return false;
    }
    const auto& stone = panels.frame(0, kStoneFrame);
    return int(stone.width) >= kStoneLeft + kStoneWide && int(stone.height) >= kStoneTop + kStoneTall;
}

Picture classic_bar(const dc6::Sprite& bar) {
    Picture whole{ .width = kClassic };
    const auto cels = rules::control_panel_cels(rules::ScreenSize{ kClassic, 600, true });
    for (int cel = 0; cel < cels.count; ++cel) {
        const auto& frame = bar.frame(0, std::uint32_t(cel));
        for (int y = 0; y < int(frame.height); ++y)
            for (int x = 0; x < int(frame.width); ++x)
                if (const auto index = frame.pixels[std::size_t(y) * frame.width + std::size_t(x)]; index != 0)
                    whole.at(cels.x[std::size_t(cel)] + x, kTall - int(frame.height) + y) = index;
    }
    return whole;
}

// The stone between the bar's own rails, `mirrored` for the right side.
Picture stone_plate(const Picture& bar, const dc6::Frame& stone, bool mirrored) {
    Picture plate{ .width = kStoneWide };
    constexpr int kRail = kLeftPlainEnd - kLeftPlain;
    for (int y = kPlateTop; y < kTall; ++y)
        for (int x = 0; x < kStoneWide; ++x) {
            const int step = x % (2 * kRail), from = mirrored ? kStoneWide - 1 - x : x;
            const int row = y - kPlateTop - kTopRail;
            plate.at(x, y) = row < 0 || row >= kStoneTall ? bar.at(kLeftPlain + std::min(step, 2 * kRail - 1 - step), y)
                                                          : stone.pixels[std::size_t(kStoneTop + row) * stone.width + std::size_t(kStoneLeft + from)];
        }
    return plate;
}

class Joiner {
public:
    Joiner(int width, const palette::Palette& colours) : made_{ .width = width }, colours_(colours) {}

    // `piece`'s columns from `first` until `last` go on at `left`. Where they lie over what's there, the seam runs
    // down the pixels most alike.
    void add(const Picture& piece, int first, int last, int left) {
        const int lap = std::clamp(end_ - left, 0, last - first);
        const auto seam = lap > 0 ? seam_of(piece, first, left, lap) : std::vector<int>(kTall);
        for (int y = 0; y < kTall; ++y)
            for (int x = seam[std::size_t(y)]; x < last - first; ++x) made_.at(left + x, y) = piece.at(first + x, y);
        end_ = left + last - first;
    }
    [[nodiscard]] int end() const { return end_; }
    [[nodiscard]] Picture take() { return std::move(made_); }

private:
    [[nodiscard]] int apart(std::uint8_t one, std::uint8_t other) const {
        const auto first = colours_[one], second = colours_[other];
        const int red = int(first.r) - second.r, green = int(first.g) - second.g, blue = int(first.b) - second.b;
        return red * red + green * green + blue * blue;
    }
    [[nodiscard]] std::vector<int> seam_of(const Picture& piece, int first, int left, int lap) const {
        std::vector<std::vector<int>> cost(kTall, std::vector<int>(std::size_t(lap)));
        const auto cheapest = [&](int y, int from, int until) {
            const auto& row = cost[std::size_t(y)];
            return int(std::distance(row.begin(), std::min_element(row.begin() + std::max(from, 0), row.begin() + std::min(until, lap))));
        };
        for (int y = 0; y < kTall; ++y)
            for (int x = 0; x < lap; ++x)
                cost[std::size_t(y)][std::size_t(x)] = apart(made_.at(left + x, y), piece.at(first + x, y))
                    + (y > 0 ? cost[std::size_t(y - 1)][std::size_t(cheapest(y - 1, x - 1, x + 2))] : 0);
        std::vector<int> seam(kTall);
        seam[kTall - 1] = cheapest(kTall - 1, 0, lap);
        for (int y = kTall - 2; y >= 0; --y) seam[std::size_t(y)] = cheapest(y, seam[std::size_t(y + 1)] - 1, seam[std::size_t(y + 1)] + 2);
        return seam;
    }

    Picture made_;
    const palette::Palette& colours_;
    int end_ = 0;
};

}  // namespace

dc6::Frame make_wide_bar(const dc6::Sprite& bar, const dc6::Sprite& panels, const palette::Palette& colours, int width) {
    dc6::Frame made{};
    if (width < kClassic || !as_expected(bar, panels)) return made;
    const auto whole = classic_bar(bar);
    const int right = width - kClassic, centre = right / 2;
    Joiner joiner(width, colours);
    const auto stretch = [&](int start, int until, bool mirrored) {
        const auto plate = stone_plate(whole, panels.frame(0, kStoneFrame), mirrored);
        for (int left = start; joiner.end() < until; left += kStoneWide - kStoneLap) joiner.add(plate, 0, std::min(kStoneWide, until - left), left);
    };
    joiner.add(whole, 0, kLeftPlainEnd, 0);
    stretch(kLeftPlain, centre + kLeftPlainEnd, false);
    joiner.add(whole, kLeftPlain, kRightPlainEnd, centre + kLeftPlain);
    stretch(centre + kRightPlain, right + kRightPlainEnd, true);
    joiner.add(whole, kRightPlain, kClassic, right + kRightPlain);
    made.width = std::uint32_t(width);
    made.height = kTall;
    made.pixels = joiner.take().pixels;
    return made;
}

}  // namespace d2d::client
