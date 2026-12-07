#include "silenwm/core/compositor.hpp"
#include "silenwm/common/config.hpp"
#include "silenwm/common/logging.hpp"

int main() {
    using namespace silenwm;

    // Initialize logging
    init_logging(LogLevel::Info);

    LOG_INFO("Starting SilenWM v0.2.0");

    // Load configuration
    ConfigManager config_mgr;
    if (!config_mgr.load()) {
        LOG_ERROR("Failed to load configuration");
        return 1;
    }

    // Create and run compositor
    Compositor compositor(config_mgr);
    int result = compositor.run();

    LOG_INFO("SilenWM exited with code {}", result);
    return result;
}
