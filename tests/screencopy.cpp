#include "screencopy-client.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <iostream>
#include <memory>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>

namespace {

struct Display {
    wl_shm* shm = nullptr;
    zwlr_screencopy_manager_v1* manager = nullptr;
    std::vector<wl_output*> outputs;
    bool imageSource = false;
    bool imageCopy = false;
    bool presentation = false;
    bool viewporter = false;
};

struct Capture {
    wl_shm* shm;
    wl_buffer* buffer = nullptr;
    void* data = MAP_FAILED;
    uint32_t format = 0, width = 0, height = 0, stride = 0;
    size_t size = 0;
    bool done = false;
    bool success = false;

    ~Capture() {
        if (buffer) wl_buffer_destroy(buffer);
        if (data != MAP_FAILED) munmap(data, size);
    }
};

const wl_registry_listener registryListener{
    [](void* data, wl_registry* registry, uint32_t name, const char* interface, uint32_t version) {
        auto& display = *static_cast<Display*>(data);
        if (std::strcmp(interface, "wl_shm") == 0)
            display.shm = static_cast<wl_shm*>(wl_registry_bind(registry, name, &wl_shm_interface, 1));
        else if (std::strcmp(interface, "wl_output") == 0)
            display.outputs.push_back(static_cast<wl_output*>(wl_registry_bind(registry, name, &wl_output_interface, 1)));
        else if (std::strcmp(interface, "zwlr_screencopy_manager_v1") == 0 && version >= 3)
            display.manager = static_cast<zwlr_screencopy_manager_v1*>(
                wl_registry_bind(registry, name, &zwlr_screencopy_manager_v1_interface, 3));
        else if (std::strcmp(interface, "ext_output_image_capture_source_manager_v1") == 0)
            display.imageSource = true;
        else if (std::strcmp(interface, "ext_image_copy_capture_manager_v1") == 0)
            display.imageCopy = true;
        else if (std::strcmp(interface, "wp_presentation") == 0)
            display.presentation = true;
        else if (std::strcmp(interface, "wp_viewporter") == 0)
            display.viewporter = true;
    },
    [](void*, wl_registry*, uint32_t) {}
};

const zwlr_screencopy_frame_v1_listener frameListener{
    [](void* data, zwlr_screencopy_frame_v1*, uint32_t format, uint32_t width, uint32_t height, uint32_t stride) {
        auto& capture = *static_cast<Capture*>(data);
        capture.format = format;
        capture.width = width;
        capture.height = height;
        capture.stride = stride;
    },
    [](void*, zwlr_screencopy_frame_v1*, uint32_t) {},
    [](void* data, zwlr_screencopy_frame_v1*, uint32_t, uint32_t, uint32_t) {
        auto& capture = *static_cast<Capture*>(data);
        capture.done = true;
        const auto* begin = static_cast<const std::byte*>(capture.data);
        capture.success = std::any_of(begin, begin + capture.size, [](std::byte pixel) { return pixel != std::byte{}; });
    },
    [](void* data, zwlr_screencopy_frame_v1*) { static_cast<Capture*>(data)->done = true; },
    [](void*, zwlr_screencopy_frame_v1*, uint32_t, uint32_t, uint32_t, uint32_t) {},
    [](void*, zwlr_screencopy_frame_v1*, uint32_t, uint32_t, uint32_t) {},
    [](void* data, zwlr_screencopy_frame_v1* frame) {
        auto& capture = *static_cast<Capture*>(data);
        capture.size = size_t(capture.stride) * capture.height;
        capture.done = true;
        if (!capture.width || !capture.height || !capture.size || capture.size > 256u * 1024u * 1024u) return;
        const int fd = memfd_create("silenwm-capture-test", MFD_CLOEXEC);
        if (fd < 0) return;
        if (ftruncate(fd, capture.size) == 0)
            capture.data = mmap(nullptr, capture.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (capture.data != MAP_FAILED) {
            auto* pool = wl_shm_create_pool(capture.shm, fd, capture.size);
            capture.buffer = wl_shm_pool_create_buffer(pool, 0, capture.width, capture.height, capture.stride, capture.format);
            wl_shm_pool_destroy(pool);
            zwlr_screencopy_frame_v1_copy(frame, capture.buffer);
            capture.done = false;
        }
        close(fd);
    }
};

} // namespace

int main() {
    std::unique_ptr<wl_display, decltype(&wl_display_disconnect)> connection(wl_display_connect(nullptr), wl_display_disconnect);
    if (!connection) return 1;
    auto* registry = wl_display_get_registry(connection.get());
    Display display;
    wl_registry_add_listener(registry, &registryListener, &display);
    if (wl_display_roundtrip(connection.get()) < 0 || !display.manager || !display.shm ||
        display.outputs.empty() || !display.imageCopy || !display.imageSource || !display.presentation || !display.viewporter) {
        std::cerr << "Required Wayland capture and presentation globals were not advertised\n";
        return 1;
    }
    for (auto* output : display.outputs) {
        for (int pass = 0; pass < 3; ++pass) {
            Capture capture{display.shm};
            auto* frame = zwlr_screencopy_manager_v1_capture_output(display.manager, pass == 1, output);
            zwlr_screencopy_frame_v1_add_listener(frame, &frameListener, &capture);
            while (!capture.done && wl_display_dispatch(connection.get()) >= 0) {}
            zwlr_screencopy_frame_v1_destroy(frame);
            if (!capture.success) {
                std::cerr << "Could not read real output pixels on pass " << pass << '\n';
                return 1;
            }
            std::cout << capture.width << 'x' << capture.height << '\n';
        }
        wl_output_destroy(output);
    }
    zwlr_screencopy_manager_v1_destroy(display.manager);
    wl_shm_destroy(display.shm);
    wl_registry_destroy(registry);
}
