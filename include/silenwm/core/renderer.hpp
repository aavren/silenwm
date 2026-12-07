#pragma once

#include "silenwm/common/raii_wrappers.hpp"
#include "silenwm/common/math.hpp"
#include <functional>

struct wlr_renderer;
struct wlr_renderer_impl;
struct wlr_allocator;
struct wlr_buffer;
struct wlr_texture;
struct wlr_drm_format_set;

namespace silenwm {

class Compositor;
class Output;

class Renderer {
public:
    Renderer(Compositor* compositor);
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // Getters
    wlr_renderer* wlr_renderer() const { return renderer_.get(); }
    wlr_allocator* allocator() const { return allocator_.get(); }
    const struct wlr_drm_format_set* dmabuf_formats() const { return dmabuf_formats_.get(); }

    // Texture creation
    wlr_texture* create_texture_from_pixels(const void* data, uint32_t format, uint32_t stride, const Size& size);
    wlr_texture* create_texture_from_dmabuf(struct wlr_dmabuf_attributes* attribs);

    // Rendering
    bool begin_output(Output* output, int* width, int* height);
    void end_output(Output* output);

    // Clear
    void clear(const Color& color, const Rect& damage);

    // Scissor
    void push_scissor(const Rect& rect);
    void pop_scissor();

    // Events
    using RenderCallback = std::function<void()>;
    void on_render(RenderCallback cb) { render_callbacks_.push_back(std::move(cb)); }

private:
    Compositor* compositor_;
    UniqueWlrRenderer renderer_;
    UniqueWlrAllocator allocator_;
    UniqueWlrDrmFormatSet dmabuf_formats_;

    std::vector<RenderCallback> render_callbacks_;

    // Output damage tracking
    struct OutputDamage {
        Output* output = nullptr;
        std::vector<Rect> damage_rects;
    };
    std::vector<OutputDamage> output_damage_;
};

}  // namespace silenwm