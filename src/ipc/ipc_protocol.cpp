#include "silenwm/core/ipc.hpp"
#include "silenwm/common/logging.hpp"
#include "silenwm/common/string_utils.hpp"
#include <json/json.h>

namespace silenwm {

// JSON serialization helpers for common types
namespace json {

Json::Value to_json(const Rect& rect) {
    Json::Value v;
    v["x"] = rect.x;
    v["y"] = rect.y;
    v["width"] = static_cast<int>(rect.width);
    v["height"] = static_cast<int>(rect.height);
    return v;
}

Json::Value to_json(const Size& size) {
    Json::Value v;
    v["width"] = static_cast<int>(size.width);
    v["height"] = static_cast<int>(size.height);
    return v;
}

Json::Value to_json(const Point& point) {
    Json::Value v;
    v["x"] = point.x;
    v["y"] = point.y;
    return v;
}

Json::Value to_json(const Color& color) {
    Json::Value v;
    v["r"] = color.r;
    v["g"] = color.g;
    v["b"] = color.b;
    v["a"] = color.a;
    return v;
}

}  // namespace json

// Standard request implementations
std::string handle_get_windows(const std::string& /*payload*/) {
    // Implementation would query compositor for windows
    Json::Value result;
    result["windows"] = Json::Value(Json::arrayValue);
    // Populate from compositor
    Json::StreamWriterBuilder writer;
    return Json::writeString(writer, result);
}

std::string handle_get_workspaces(const std::string& /*payload*/) {
    Json::Value result;
    result["workspaces"] = Json::Value(Json::arrayValue);
    Json::StreamWriterBuilder writer;
    return Json::writeString(writer, result);
}

std::string handle_get_outputs(const std::string& /*payload*/) {
    Json::Value result;
    result["outputs"] = Json::Value(Json::arrayValue);
    Json::StreamWriterBuilder writer;
    return Json::writeString(writer, result);
}

std::string handle_get_focused_window(const std::string& /*payload*/) {
    Json::Value result;
    result["window"] = Json::Value(Json::objectValue);
    Json::StreamWriterBuilder writer;
    return Json::writeString(writer, result);
}

std::string handle_get_focused_workspace(const std::string& /*payload*/) {
    Json::Value result;
    result["workspace"] = Json::Value(Json::objectValue);
    Json::StreamWriterBuilder writer;
    return Json::writeString(writer, result);
}

}  // namespace silenwm