#include "screenshot.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <zlib.h>

using namespace silenwm;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    const auto box = screenshot_region(18, 30, -2, 20);
    require(box.x == -2 && box.y == 20 && box.width == 20 && box.height == 10, "normalize a reverse, cross-output drag");
    require(allocate_capture(screenshot_region(2, 3, 2, 8), 1.25).rgb.empty(), "reject an empty selection");
    require(allocate_capture({0, 0, 10000, 10000}, 1).rgb.empty(), "bound capture memory");
    auto pixels = allocate_capture({0, 0, 4, 2}, 1.5);
    require(pixels.width == 6 && pixels.height == 3, "retain fractional density");
    std::ranges::fill(pixels.rgb, 42);
    const auto png = encode_png(pixels);
    const std::array<unsigned char, 8> signature{137, 80, 78, 71, 13, 10, 26, 10};
    require(png.size() > 57 && std::ranges::equal(signature, std::span(png).first(8)), "PNG signature");
    const auto compressed = static_cast<unsigned long>(png[33]) << 24 |
        static_cast<unsigned long>(png[34]) << 16 | static_cast<unsigned long>(png[35]) << 8 | png[36];
    std::array<unsigned char, 57> rows{};
    unsigned long count = rows.size();
    require(uncompress(rows.data(), &count, png.data() + 41, compressed) == Z_OK && count == 57, "valid PNG scanlines");
    require(rows[0] == 0 && rows[1] == 42 && rows[19] == 0 && rows[20] == 42, "PNG pixels and filters");
}
