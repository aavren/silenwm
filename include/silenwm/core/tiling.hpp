#pragma once

#include <optional>
#include <string_view>
#include <tuple>

namespace silenwm {

struct TileBox {
    int x;
    int y;
    int width;
    int height;
};

enum class Direction { Left, Right, Up, Down };

TileBox tile_box(TileBox area, int index, int count, std::string_view mode,
                 float master_ratio, int outer_gap, int inner_gap);

int fitted_border(TileBox slot, int border_width);

// Prefer windows with perpendicular overlap, then the closest centers.
using NeighborScore = std::tuple<bool, double, double>;
std::optional<NeighborScore> neighbor_score(TileBox origin, TileBox candidate,
                                            Direction direction);

}  // namespace silenwm
