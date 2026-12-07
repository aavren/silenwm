#include "silenwm/core/renderer.hpp"
#include "silenwm/common/logging.hpp"

namespace silenwm {

Renderer::Renderer(Compositor* compositor)
    : compositor_(compositor) {
    renderer_.reset(wlr_renderer_autocreate(compositor->backend()));
    if (!renderer_) {
        LOG_ERROR("Failed to create renderer");
        return;
    }

    allocator_.reset(wlr_allocator_autocreate(compositor->backend(), renderer_.get()));
    if (!allocator_) {
        LOG_ERROR("Failed to create allocator");
        return;
    }

    dmabuf_formats_.reset(wlr_renderer_get_dmabuf_formats(renderer_.get()));
}

Renderer::~Renderer() = default;

wlr_texture* Renderer::create_texture_from_pixels(const void* data, uint32_t format, uint32_t stride, const Size& size) {
    return wlr_texture_from_pixels(renderer_.get(), format, stride, size.width, size.height, data);
}

wlr_texture* Renderer::create_texture_from_dmabuf(struct wlr_dmabuf_attributes* attribs) {
    return wlr_texture_from_dmabuf(renderer_.get(), attribs);
}

bool Renderer::begin_output(Output* output, int* width, int* height) {
    struct wlr_renderer* r = renderer_.get();
    struct wlr_output* o = output->wlr_output();

    struct wlr_output_state state;
    wlr_output_state_init(&state);
    wlr_output_state_set_enabled(&state, true);

    struct wlr_render_pass* pass = wlr_renderer_begin_buffer_pass(r, nullptr, &state);
    if (!pass) {
        wlr_output_state_finish(&state);
        return false;
    }

    *width = o->width;
    *height = o->height;
    return true;
}

void Renderer::end_output(Output* output) {
    // End render pass
}

void Renderer::clear(const Color& color, const Rect& damage) {
    float c[4] = {color.r, color.g, color.b, color.a};
    struct wlr_render_pass* pass = nullptr;  // Would get current pass
    if (pass) {
        struct wlr_render_rect_options options = {
            .box = {damage.x, damage.y, damage.width, damage.height},
            .color = {color.r, color.g, color.b, color.a},
        };
        wlr_render_pass_add_rect(pass, &options);
    }
}

void Renderer::push_scissor(const Rect& rect) {
    // Push scissor
}

void Renderer::pop_scissor() {
    // Pop scissor
}

}  // namespace silenwm