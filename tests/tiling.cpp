#include "silenwm/core/tiling.hpp"

#include <array>
#include <cstdlib>
#include <iostream>

using namespace silenwm;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

bool contains(TileBox area, TileBox window) {
    return window.width > 0 && window.height > 0 &&
           window.x >= area.x && window.y >= area.y &&
           window.x + window.width <= area.x + area.width &&
           window.y + window.height <= area.y + area.height;
}

bool overlaps(TileBox a, TileBox b) {
    return a.x < b.x + b.width && b.x < a.x + a.width &&
           a.y < b.y + b.height && b.y < a.y + a.height;
}

int main() {
    const TileBox area{-100, 25, 1000, 801};
    for (const auto* mode : {"tiling", "vertical", "grid"}) {
        for (int count = 1; count <= 32; ++count) {
            std::array<TileBox, 32> boxes{};
            for (int i = 0; i < count; ++i) {
                boxes[i] = tile_box(area, i, count, mode, 0.6f, 8, 6);
                check(contains({area.x + 8, area.y + 8, area.width - 16, area.height - 16},
                               boxes[i]), "tile exceeds the outer gap");
                for (int j = 0; j < i; ++j) {
                    check(!overlaps(boxes[i], boxes[j]), "tiles overlap at normal output size");
                }
            }
        }
        const TileBox small{10, 15, 2, 1};
        for (int i = 0; i < 10; ++i) {
            const auto tile = tile_box(small, i, 10, mode, 0.6f, 256, 256);
            check(contains(small, tile), "oversized gaps moved a tile outside a tiny output");
            check(fitted_border(tile, 32) == 0, "tiny tile cannot reserve a border");
        }
    }

    const TileBox left = tile_box(area, 0, 2, "tiling", 0.6f, 8, 6);
    const TileBox right = tile_box(area, 1, 2, "tiling", 0.6f, 8, 6);
    check(left.x + left.width + 6 == right.x, "horizontal split lost its gap");
    check(right.x + right.width == area.x + area.width - 8, "split lost the final pixels");
    const TileBox top = tile_box(area, 0, 3, "vertical", 0.6f, 8, 6);
    const TileBox bottom = tile_box(area, 1, 3, "vertical", 0.6f, 8, 6);
    const TileBox bottom_right = tile_box(area, 2, 3, "vertical", 0.6f, 8, 6);
    check(top.y + top.height + 6 == bottom.y, "vertical split lost its gap");
    check(bottom.y == bottom_right.y && bottom.x + bottom.width + 6 == bottom_right.x,
          "vertical split should place secondary windows side by side");
    check(fitted_border(left, 2) == 2, "normal tile should reserve its configured border");
    check(fitted_border({0, 0, 4, 6}, 4) == 1, "border must leave space for the surface");

    const TileBox origin{0, 0, 100, 100};
    const auto aligned = neighbor_score(origin, {121, 30, 50, 30}, Direction::Right);
    const auto diagonal = neighbor_score(origin, {71, 105, 50, 30}, Direction::Right);
    check(aligned && diagonal && *aligned < *diagonal, "directional focus should prefer overlap");
    check(!neighbor_score(origin, {-100, 0, 100, 100}, Direction::Right),
          "window on the wrong side should not be a candidate");
    check(neighbor_score(origin, {0, 100, 100, 100}, Direction::Down).has_value(),
          "window below should be a valid candidate");
}
