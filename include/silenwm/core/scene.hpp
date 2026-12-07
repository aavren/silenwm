#pragma once

#include "silenwm/common/raii_wrappers.hpp"
#include "silenwm/common/math.hpp"
#include <functional>

struct wlr_scene;
struct wlr_scene_tree;
struct wlr_scene_rect;
struct wlr_scene_buffer;
struct wlr_scene_surface;
struct wlr_surface;

namespace silenwm {

class Compositor;
class Output;
class Window;

class Scene {
public:
    Scene(Compositor* compositor);
    ~Scene();

    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;

    // Getters
    wlr_scene* wlr_scene() const { return scene_.get(); }
    wlr_scene_tree* root_tree() const { return root_tree_; }
    wlr_scene_tree* layer_tree(LayerShellLayer layer) const;

    // Layer trees
    wlr_scene_tree* background_layer() const { return layer_trees_[0]; }
    wlr_scene_tree* bottom_layer() const { return layer_trees_[1]; }
    wlr_scene_tree* top_layer() const { return layer_trees_[2]; }
    wlr_scene_tree* overlay_layer() const { return layer_trees_[3]; }

    // Tree creation
    wlr_scene_tree* create_tree(wlr_scene_tree* parent = nullptr);
    wlr_scene_rect* create_rect(wlr_scene_tree* parent, const Size& size, const Color& color);
    wlr_scene_buffer* create_buffer(wlr_scene_tree* parent, struct wlr_buffer* buffer);
    wlr_scene_surface* create_surface(wlr_scene_tree* parent, wlr_surface* surface);

    // Output scene outputs
    struct wlr_scene_output* create_scene_output(Output* output);
    void destroy_scene_output(struct wlr_scene_output* scene_output);

    // Damage tracking
    void damage_node(wlr_scene_node* node);
    void damage_rect(const Rect& rect);

    // Render
    void render_output(Output* output);

private:
    Compositor* compositor_;
    UniqueWlrScene scene_;
    wlr_scene_tree* root_tree_ = nullptr;
    wlr_scene_tree* layer_trees_[4] = {nullptr};  // Background, Bottom, Top, Overlay
};

}  // namespace silenwm