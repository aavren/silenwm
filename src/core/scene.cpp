#include "silenwm/core/scene.hpp"
#include "silenwm/common/logging.hpp"

namespace silenwm {

Scene::Scene(Compositor* compositor)
    : compositor_(compositor) {
    scene_.reset(wlr_scene_create());
    if (!scene_) {
        LOG_ERROR("Failed to create scene");
        return;
    }

    root_tree_ = wlr_scene_get_root_tree(scene_.get());

    // Create layer trees
    for (int i = 0; i < 4; ++i) {
        layer_trees_[i] = wlr_scene_tree_create(root_tree_);
    }
}

Scene::~Scene() = default;

wlr_scene_tree* Scene::layer_tree(LayerShellLayer layer) const {
    return layer_trees_[static_cast<int>(layer)];
}

wlr_scene_tree* Scene::create_tree(wlr_scene_tree* parent) {
    return wlr_scene_tree_create(parent ? parent : root_tree_);
}

wlr_scene_rect* Scene::create_rect(wlr_scene_tree* parent, const Size& size, const Color& color) {
    auto* rect = wlr_scene_rect_create(parent, size.width, size.height, color.r, color.g, color.b, color.a);
    return rect;
}

wlr_scene_buffer* Scene::create_buffer(wlr_scene_tree* parent, struct wlr_buffer* buffer) {
    return wlr_scene_buffer_create(parent, buffer);
}

wlr_scene_surface* Scene::create_surface(wlr_scene_tree* parent, wlr_surface* surface) {
    return wlr_scene_surface_create(parent, surface);
}

struct wlr_scene_output* Scene::create_scene_output(Output* output) {
    return wlr_scene_output_create(scene_.get(), output->wlr_output());
}

void Scene::destroy_scene_output(struct wlr_scene_output* scene_output) {
    wlr_scene_output_destroy(scene_output);
}

void Scene::damage_node(wlr_scene_node* node) {
    wlr_scene_node_damage(node);
}

void Scene::damage_rect(const Rect& rect) {
    // Damage a rectangle in the scene
}

void Scene::render_output(Output* output) {
    struct wlr_scene_output* scene_output = output->scene_output();
    if (!scene_output) return;

    wlr_scene_output_commit(scene_output, nullptr);
}

}  // namespace silenwm