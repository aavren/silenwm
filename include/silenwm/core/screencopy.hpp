#pragma once

#include "silenwm/common/raii_wrappers.hpp"
#include <functional>

struct wlr_screencopy_manager_v1;

namespace silenwm {

class Compositor;

class ScreencopyManager {
public:
    ScreencopyManager(Compositor* compositor);
    ~ScreencopyManager();

    ScreencopyManager(const ScreencopyManager&) = delete;
    ScreencopyManager& operator=(const ScreencopyManager&) = delete;

    // Getters
    wlr_screencopy_manager_v1* wlr_manager() const { return manager_.get(); }

private:
    Compositor* compositor_;
    UniqueWlrScreencopyManager manager_;
};

}  // namespace silenwm