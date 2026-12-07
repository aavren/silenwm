#pragma once

#include <string>
#include <string_view>
#include <format>
#include <chrono>
#include <mutex>
#include <fstream>
#include <memory>
#include <functional>
#include <utility>
#include <cstdio>
#include <ctime>

namespace silenwm {

enum class LogLevel {
    Trace = 0,
    Debug = 1,
    Info = 2,
    Warn = 3,
    Error = 4,
    Critical = 5,
    Off = 6
};

class Logger {
public:
    static Logger& instance();

    void set_level(LogLevel level) { level_ = level; }
    LogLevel level() const { return level_; }

    void set_output_file(const std::string& path);
    void set_output_callback(std::function<void(LogLevel, const std::string&)> cb);

    template<typename... Args>
    void log(LogLevel level, std::string_view fmt, Args&&... args) {
        if (level < level_) return;

        auto now = std::chrono::system_clock::now();
        auto time_t = std::chrono::system_clock::to_time_t(now);
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            now.time_since_epoch()) % 1000;

        char time_buf[32];
        std::strftime(time_buf, sizeof(time_buf), "%H:%M:%S", std::localtime(&time_t));

        std::string msg = std::vformat(fmt, std::make_format_args(args...));

        std::string level_str;
        switch (level) {
            case LogLevel::Trace: level_str = "TRACE"; break;
            case LogLevel::Debug: level_str = "DEBUG"; break;
            case LogLevel::Info: level_str = "INFO "; break;
            case LogLevel::Warn: level_str = "WARN "; break;
            case LogLevel::Error: level_str = "ERROR"; break;
            case LogLevel::Critical: level_str = "CRIT "; break;
            default: level_str = "     "; break;
        }

        std::string formatted = std::format("[{}.{:03}] {} {}", time_buf, ms.count(), level_str, msg);

        std::lock_guard<std::mutex> lock(mutex_);

        if (file_ && file_->is_open()) {
            *file_ << formatted << '\n';
            file_->flush();
        }

        if (callback_) {
            callback_(level, formatted);
        } else {
            // Default to stderr for warnings and errors
            if (level >= LogLevel::Warn) {
                std::fprintf(stderr, "%s\n", formatted.c_str());
            } else {
                std::printf("%s\n", formatted.c_str());
            }
        }
    }

private:
    Logger() = default;
    ~Logger() = default;

    LogLevel level_ = LogLevel::Info;
    std::mutex mutex_;
    std::unique_ptr<std::ofstream> file_;
    std::function<void(LogLevel, const std::string&)> callback_;
};

// Convenience macros
#define LOG_TRACE(fmt, ...) silenwm::Logger::instance().log(silenwm::LogLevel::Trace, fmt, ##__VA_ARGS__)
#define LOG_DEBUG(fmt, ...) silenwm::Logger::instance().log(silenwm::LogLevel::Debug, fmt, ##__VA_ARGS__)
#define LOG_INFO(fmt, ...) silenwm::Logger::instance().log(silenwm::LogLevel::Info, fmt, ##__VA_ARGS__)
#define LOG_WARN(fmt, ...) silenwm::Logger::instance().log(silenwm::LogLevel::Warn, fmt, ##__VA_ARGS__)
#define LOG_ERROR(fmt, ...) silenwm::Logger::instance().log(silenwm::LogLevel::Error, fmt, ##__VA_ARGS__)
#define LOG_CRITICAL(fmt, ...) silenwm::Logger::instance().log(silenwm::LogLevel::Critical, fmt, ##__VA_ARGS__)

// Lightweight helpers used by the compositor and panel code.
template<typename... Args>
inline void log_trace(std::string_view fmt, Args&&... args) {
    Logger::instance().log(LogLevel::Trace, fmt, std::forward<Args>(args)...);
}
template<typename... Args>
inline void log_debug(std::string_view fmt, Args&&... args) {
    Logger::instance().log(LogLevel::Debug, fmt, std::forward<Args>(args)...);
}
template<typename... Args>
inline void log_info(std::string_view fmt, Args&&... args) {
    Logger::instance().log(LogLevel::Info, fmt, std::forward<Args>(args)...);
}
template<typename... Args>
inline void log_warn(std::string_view fmt, Args&&... args) {
    Logger::instance().log(LogLevel::Warn, fmt, std::forward<Args>(args)...);
}
template<typename... Args>
inline void log_error(std::string_view fmt, Args&&... args) {
    Logger::instance().log(LogLevel::Error, fmt, std::forward<Args>(args)...);
}

// Initialize logging system
void init_logging(LogLevel level = LogLevel::Info, const std::string& log_file = "");

}  // namespace silenwm