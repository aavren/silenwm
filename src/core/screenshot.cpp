#include "screenshot.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string_view>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>
#include <zlib.h>

#include <drm_fourcc.h>
#include <wayland-server-core.h>
extern "C" {
#include <wlr/render/wlr_texture.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/transform.h>
}

namespace silenwm {
namespace {

using Bytes = std::vector<std::uint8_t>;
constexpr std::int64_t max_pixels = 32 * 1024 * 1024;
constexpr std::string_view mime = "image/png";

void append_number(Bytes& bytes, std::uint32_t value) {
    for (int shift : {24, 16, 8, 0}) bytes.push_back(static_cast<std::uint8_t>(value >> shift));
}

void append_chunk(Bytes& bytes, std::string_view name, std::span<const std::uint8_t> data) {
    append_number(bytes, data.size());
    const auto offset = bytes.size();
    bytes.insert(bytes.end(), name.begin(), name.end());
    bytes.insert(bytes.end(), data.begin(), data.end());
    append_number(bytes, crc32(0, bytes.data() + offset, name.size() + data.size()));
}

} // namespace

CaptureBox screenshot_region(int x1, int y1, int x2, int y2) {
    return {std::min(x1, x2), std::min(y1, y2), std::abs(x2 - x1), std::abs(y2 - y1)};
}

PixelImage allocate_capture(CaptureBox region, double density) {
    if (region.width <= 0 || region.height <= 0 || !std::isfinite(density) || density <= 0) return {};
    if (region.width > 65536 || region.height > 65536 ||
        static_cast<std::int64_t>(region.width) * region.height > max_pixels) return {};
    density = std::min(density, std::sqrt(static_cast<double>(max_pixels) / region.width / region.height));
    const int width = std::max(1, static_cast<int>(region.width * density));
    const int height = std::max(1, static_cast<int>(region.height * density));
    return {width, height, Bytes(static_cast<size_t>(width) * height * 3)};
}

bool render_capture(wlr_scene_output* target, wlr_renderer* renderer, CaptureBox bounds,
                    CaptureBox area, PixelImage& image) {
    wlr_box intersection{};
    const wlr_box a{area.x, area.y, area.width, area.height};
    const wlr_box b{bounds.x, bounds.y, bounds.width, bounds.height};
    if (!wlr_box_intersection(&intersection, &a, &b)) return true;

    auto* output = target->output;
    if (output->width <= 0 || output->height <= 0 ||
        static_cast<std::int64_t>(output->width) * output->height > max_pixels) return false;
    wlr_output_state state;
    wlr_output_state_init(&state);
    auto* scene = target->scene;
    const bool direct = scene->WLR_PRIVATE.direct_scanout;
    scene->WLR_PRIVATE.direct_scanout = false;
    const bool built = wlr_scene_output_build_state(target, &state, nullptr);
    scene->WLR_PRIVATE.direct_scanout = direct;
    if (!built || !state.buffer) {
        wlr_output_state_finish(&state);
        return false;
    }

    auto* texture = wlr_texture_from_buffer(renderer, state.buffer);
    Bytes pixels(static_cast<size_t>(output->width) * output->height * 4);
    const auto read = [&](std::uint32_t format) {
        const wlr_texture_read_pixels_options options{pixels.data(), format,
            static_cast<std::uint32_t>(output->width * 4), 0, 0, {}};
        return texture && wlr_texture_read_pixels(texture, &options);
    };
    const bool rgba = read(DRM_FORMAT_ABGR8888);
    const bool success = rgba || read(DRM_FORMAT_ARGB8888);
    if (texture) wlr_texture_destroy(texture);
    wlr_output_state_finish(&state);
    if (!success) return false;

    int tw, th;
    wlr_output_transformed_resolution(output, &tw, &th);
    const auto inverse = wlr_output_transform_invert(output->transform);
    const auto point = [tw, th, inverse](int x, int y) {
        const wlr_box pixel{x, y, 1, 1};
        wlr_box raw{};
        wlr_box_transform(&raw, &pixel, inverse, tw, th);
        return raw;
    };
    const auto origin = point(0, 0);
    const auto step_x = point(1, 0);
    const auto step_y = point(0, 1);
    const auto dest_x = [&](int x) { return static_cast<int>(static_cast<std::int64_t>(x - area.x) * image.width / area.width); };
    const auto dest_y = [&](int y) { return static_cast<int>(static_cast<std::int64_t>(y - area.y) * image.height / area.height); };
    const int left = dest_x(intersection.x), right = dest_x(intersection.x + intersection.width);
    const int top = dest_y(intersection.y), bottom = dest_y(intersection.y + intersection.height);
    for (int y = top; y < bottom; ++y) {
        const double ly = area.y + (y + .5) * area.height / image.height - bounds.y;
        const int iy = std::clamp(static_cast<int>(ly * th / bounds.height), 0, th - 1);
        for (int x = left; x < right; ++x) {
            const double lx = area.x + (x + .5) * area.width / image.width - bounds.x;
            const int ix = std::clamp(static_cast<int>(lx * tw / bounds.width), 0, tw - 1);
            const int rx = origin.x + ix * (step_x.x - origin.x) + iy * (step_y.x - origin.x);
            const int ry = origin.y + ix * (step_x.y - origin.y) + iy * (step_y.y - origin.y);
            const auto* src = pixels.data() + (static_cast<size_t>(ry) * output->width + rx) * 4;
            auto* dst = image.rgb.data() + (static_cast<size_t>(y) * image.width + x) * 3;
            dst[0] = src[rgba ? 0 : 2];
            dst[1] = src[1];
            dst[2] = src[rgba ? 2 : 0];
        }
    }
    return true;
}

Bytes encode_png(const PixelImage& image) {
    if (image.width <= 0 || image.height <= 0 ||
        image.rgb.size() != static_cast<size_t>(image.width) * image.height * 3) return {};
    const size_t stride = static_cast<size_t>(image.width) * 3;
    Bytes rows((stride + 1) * image.height);
    for (int y = 0; y < image.height; ++y)
        std::memcpy(rows.data() + y * (stride + 1) + 1, image.rgb.data() + y * stride, stride);
    uLongf compressed_size = compressBound(rows.size());
    Bytes compressed(compressed_size);
    if (compress2(compressed.data(), &compressed_size, rows.data(), rows.size(), Z_BEST_SPEED) != Z_OK) return {};
    compressed.resize(compressed_size);
    Bytes png{137, 80, 78, 71, 13, 10, 26, 10};
    Bytes header;
    append_number(header, image.width);
    append_number(header, image.height);
    header.insert(header.end(), {8, 2, 0, 0, 0});
    append_chunk(png, "IHDR", header);
    append_chunk(png, "IDAT", compressed);
    append_chunk(png, "IEND", {});
    return png;
}

struct ClipboardImages::Impl {
    struct Source : wlr_data_source {
        Impl* owner;
        std::shared_ptr<const Bytes> bytes;
    };
    struct Transfer {
        Impl* owner;
        int fd;
        std::shared_ptr<const Bytes> bytes;
        std::size_t written = 0;
        wl_event_source* event = nullptr;
        ~Transfer() { if (event) wl_event_source_remove(event); close(fd); }
    };

    wl_display* display;
    wlr_seat* seat;
    Source* source = nullptr;
    std::vector<std::unique_ptr<Transfer>> transfers;

    ~Impl() {
        if (source && seat->selection_source == source)
            wlr_seat_set_selection(seat, nullptr, wl_display_next_serial(display));
    }

    static int writable(int fd, uint32_t events, void* data) {
        auto* transfer = static_cast<Transfer*>(data);
        if (!(events & (WL_EVENT_HANGUP | WL_EVENT_ERROR))) {
            const auto remaining = transfer->bytes->size() - transfer->written;
            const auto n = write(fd, transfer->bytes->data() + transfer->written, std::min<size_t>(remaining, 65536));
            if (n > 0) {
                transfer->written += n;
                if (transfer->written < transfer->bytes->size()) return 0;
            } else if (n < 0 && (errno == EAGAIN || errno == EINTR)) return 0;
        }
        std::erase_if(transfer->owner->transfers, [transfer](const auto& current) { return transfer == current.get(); });
        return 0;
    }

    static void send(wlr_data_source* raw, const char* mime_type, int32_t fd) {
        auto* current = static_cast<Source*>(raw);
        auto* owner = current->owner;
        if (mime != mime_type || owner->transfers.size() >= 16) { close(fd); return; }
        auto transfer = std::make_unique<Transfer>(owner, fd, current->bytes);
        const auto flags = fcntl(fd, F_GETFL);
        if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) return;
        transfer->event = wl_event_loop_add_fd(wl_display_get_event_loop(owner->display),
            fd, WL_EVENT_WRITABLE, writable, transfer.get());
        if (transfer->event) owner->transfers.push_back(std::move(transfer));
    }

    static void release(wlr_data_source* raw) {
        auto* current = static_cast<Source*>(raw);
        if (current->owner->source == current) current->owner->source = nullptr;
        delete current;
    }
};

ClipboardImages::ClipboardImages(wl_display* display, wlr_seat* seat)
    : impl_(std::make_unique<Impl>(display, seat)) {}

ClipboardImages::~ClipboardImages() = default;

bool ClipboardImages::copy(std::shared_ptr<const Bytes> png) {
    static const wlr_data_source_impl callbacks{
        Impl::send, nullptr, Impl::release, nullptr, nullptr, nullptr};
    if (!png || png->empty()) return false;
    auto* source = new Impl::Source{};
    source->owner = impl_.get();
    source->bytes = std::move(png);
    wlr_data_source_init(source, &callbacks);
    auto** slot = static_cast<char**>(wl_array_add(&source->mime_types, sizeof(char*)));
    if (!slot) { wlr_data_source_destroy(source); return false; }
    *slot = strdup(mime.data());
    if (!*slot) { wlr_data_source_destroy(source); return false; }
    impl_->source = source;
    wlr_seat_set_selection(impl_->seat, source, wl_display_next_serial(impl_->display));
    return true;
}

} // namespace silenwm
