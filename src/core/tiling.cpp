#include "silenwm/core/tiling.hpp"

#include <algorithm>
#include <cmath>

namespace silenwm {
namespace {

struct Span {
    int offset;
    int length;
};

Span cell(int length, int index, int count, int gap) {
    // At very small sizes, keep a one-pixel tile inside the area.
    if (length < count) {
        return {std::min(index, length - 1), 1};
    }
    if (count == 1) {
        return {0, length};
    }
    gap = std::clamp(gap, 0, (length - count) / (count - 1));
    const int available = length - gap * (count - 1);
    const int size = available / count;
    const int remainder = available % count;
    return {index * (size + gap) + std::min(index, remainder),
            size + (index < remainder)};
}

}  // namespace

TileBox tile_box(TileBox area, int index, int count, std::string_view mode,
                 float master_ratio, int outer_gap, int inner_gap) {
    if (area.width < 1 || area.height < 1 || index < 0 || index >= count) {
        return {};
    }
    if (mode == "monocle") {
        return area;
    }

    const int inset_x = std::clamp(outer_gap, 0, (area.width - 1) / 2);
    const int inset_y = std::clamp(outer_gap, 0, (area.height - 1) / 2);
    area = {area.x + inset_x, area.y + inset_y,
            area.width - 2 * inset_x, area.height - 2 * inset_y};
    if (count == 1) {
        return area;
    }
    if (mode == "grid") {
        const int cols = static_cast<int>(std::ceil(std::sqrt(count)));
        const int rows = (count - 1) / cols + 1;
        const int row = index / cols;
        const int cols_in_row = std::min(cols, count - row * cols);
        const auto x = cell(area.width, index % cols, cols_in_row, inner_gap);
        const auto y = cell(area.height, row, rows, inner_gap);
        return {area.x + x.offset, area.y + y.offset, x.length, y.length};
    }

    const bool vertical = mode == "vertical";
    const int main_length = vertical ? area.height : area.width;
    if (main_length < 2) {
        return area;
    }
    const int gap = std::clamp(inner_gap, 0, main_length - 2);
    const int available = main_length - gap;
    const int master = std::clamp(
        static_cast<int>(available * static_cast<double>(master_ratio)), 1, available - 1);
    if (index == 0) {
        return {area.x, area.y, vertical ? area.width : master,
                vertical ? master : area.height};
    }

    const int cross_length = vertical ? area.width : area.height;
    const auto stack = cell(cross_length, index - 1, count - 1, inner_gap);
    if (vertical) {
        return {area.x + stack.offset, area.y + master + gap,
                stack.length, available - master};
    }
    return {area.x + master + gap, area.y + stack.offset,
            available - master, stack.length};
}

int fitted_border(TileBox slot, int border_width) {
    return std::clamp(border_width, 0, std::max(0, (std::min(slot.width, slot.height) - 1) / 2));
}

std::optional<NeighborScore> neighbor_score(TileBox origin, TileBox candidate,
                                            Direction direction) {
    const bool horizontal = direction == Direction::Left || direction == Direction::Right;
    const auto center_x = [](TileBox box) { return box.x + box.width / 2.0; };
    const auto center_y = [](TileBox box) { return box.y + box.height / 2.0; };
    const double dx = center_x(candidate) - center_x(origin);
    const double dy = center_y(candidate) - center_y(origin);
    const double along = horizontal ? dx : dy;
    const bool forward = direction == Direction::Right || direction == Direction::Down;
    if ((forward ? along : -along) <= 0) {
        return std::nullopt;
    }
    const double across = std::abs(horizontal ? dy : dx);
    const double half_extent = horizontal
        ? (static_cast<double>(origin.height) + candidate.height) / 2.0
        : (static_cast<double>(origin.width) + candidate.width) / 2.0;
    return NeighborScore{across >= half_extent, dx * dx + dy * dy, across};
}

}  // namespace silenwm
