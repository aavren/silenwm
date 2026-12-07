#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

struct wl_display;
struct wlr_seat;
struct wlr_renderer;
struct wlr_scene_output;

namespace silenwm {

struct CaptureBox {
    int x, y, width, height;
};

struct PixelImage {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgb;
};

CaptureBox screenshot_region(int x1, int y1, int x2, int y2);
PixelImage allocate_capture(CaptureBox region, double density);
bool render_capture(wlr_scene_output* output, wlr_renderer* renderer, CaptureBox output_rect,
                    CaptureBox region, PixelImage& image);
std::vector<std::uint8_t> encode_png(const PixelImage& image);

class ClipboardImages {
public:
    ClipboardImages(wl_display* display, wlr_seat* seat);
    ~ClipboardImages();
    bool copy(std::shared_ptr<const std::vector<std::uint8_t>> png);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace silenwm
