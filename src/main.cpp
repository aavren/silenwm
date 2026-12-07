#include "silenwm/core/compositor.hpp"
#include "silenwm/common/config.hpp"
#include "silenwm/common/logging.hpp"
#include "silenwm/version.hpp"

#include <cstdlib>
#include <iostream>
#include <string_view>

int main(int argc, char** argv) {
    using namespace silenwm;

    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        std::cout << "SilenWM " << build::version;
        if (build::revision[0]) std::cout << " (" << build::revision << ')';
        std::cout << '\n';
        return 0;
    }
    if (argc != 1) {
        std::cerr << "Usage: silenwm [--version]\n";
        return (argc == 2 && std::string_view(argv[1]) == "--help") ? 0 : 2;
    }

    init_logging(std::getenv("SILENWM_DEBUG") ? LogLevel::Debug : LogLevel::Info);
    LOG_INFO("Starting SilenWM v{}", build::version);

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
