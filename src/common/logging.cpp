#include "silenwm/common/logging.hpp"
#include <filesystem>

namespace silenwm {

Logger& Logger::instance() {
    static Logger logger;
    return logger;
}

void Logger::set_output_file(const std::string& path) {
    std::lock_guard<std::mutex> lock(mutex_);
    file_ = std::make_unique<std::ofstream>(path, std::ios::app);
    if (!file_->is_open()) {
        std::fprintf(stderr, "Failed to open log file: %s\n", path.c_str());
        file_.reset();
    }
}

void Logger::set_output_callback(std::function<void(LogLevel, const std::string&)> cb) {
    std::lock_guard<std::mutex> lock(mutex_);
    callback_ = std::move(cb);
}

void init_logging(LogLevel level, const std::string& log_file) {
    Logger::instance().set_level(level);
    if (!log_file.empty()) {
        Logger::instance().set_output_file(log_file);
    }
}

}  // namespace silenwm