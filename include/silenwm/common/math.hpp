#pragma once

#include <cstdint>
#include <algorithm>
#include <cmath>

namespace silenwm {

struct Point {
    int32_t x = 0;
    int32_t y = 0;

    constexpr Point() = default;
    constexpr Point(int32_t x_, int32_t y_) : x(x_), y(y_) {}

    Point& operator+=(const Point& other) { x += other.x; y += other.y; return *this; }
    Point& operator-=(const Point& other) { x -= other.x; y -= other.y; return *this; }
    Point& operator*=(int32_t scalar) { x *= scalar; y *= scalar; return *this; }
    Point& operator/=(int32_t scalar) { x /= scalar; y /= scalar; return *this; }
};

constexpr Point operator+(Point a, const Point& b) { a += b; return a; }
constexpr Point operator-(Point a, const Point& b) { a -= b; return a; }
constexpr Point operator*(Point a, int32_t b) { a *= b; return a; }
constexpr Point operator*(int32_t a, Point b) { b *= a; return b; }
constexpr Point operator/(Point a, int32_t b) { a /= b; return a; }
constexpr bool operator==(const Point& a, const Point& b) { return a.x == b.x && a.y == b.y; }
constexpr bool operator!=(const Point& a, const Point& b) { return !(a == b); }

struct Size {
    uint32_t width = 0;
    uint32_t height = 0;

    constexpr Size() = default;
    constexpr Size(uint32_t w, uint32_t h) : width(w), height(h) {}

    constexpr bool empty() const { return width == 0 || height == 0; }
    constexpr uint32_t area() const { return width * height; }
};

struct Rect {
    int32_t x = 0;
    int32_t y = 0;
    uint32_t width = 0;
    uint32_t height = 0;

    constexpr Rect() = default;
    constexpr Rect(int32_t x_, int32_t y_, uint32_t w, uint32_t h) : x(x_), y(y_), width(w), height(h) {}
    constexpr Rect(Point p, Size s) : x(p.x), y(p.y), width(s.width), height(s.height) {}

    constexpr Point top_left() const { return {x, y}; }
    constexpr Point bottom_right() const { return {x + static_cast<int32_t>(width), y + static_cast<int32_t>(height)}; }
    constexpr Point center() const { return {x + static_cast<int32_t>(width / 2), y + static_cast<int32_t>(height / 2)}; }
    constexpr Size size() const { return {width, height}; }

    constexpr bool contains(Point p) const {
        return p.x >= x && p.x < x + static_cast<int32_t>(width) &&
               p.y >= y && p.y < y + static_cast<int32_t>(height);
    }

    constexpr bool intersects(const Rect& other) const {
        return x < other.x + static_cast<int32_t>(other.width) &&
               x + static_cast<int32_t>(width) > other.x &&
               y < other.y + static_cast<int32_t>(other.height) &&
               y + static_cast<int32_t>(height) > other.y;
    }

    constexpr Rect intersect(const Rect& other) const {
        int32_t left = std::max(x, other.x);
        int32_t top = std::max(y, other.y);
        int32_t right = std::min(x + static_cast<int32_t>(width), other.x + static_cast<int32_t>(other.width));
        int32_t bottom = std::min(y + static_cast<int32_t>(height), other.y + static_cast<int32_t>(other.height));

        if (right <= left || bottom <= top) {
            return Rect{0, 0, 0, 0};
        }
        return Rect{left, top, static_cast<uint32_t>(right - left), static_cast<uint32_t>(bottom - top)};
    }

    constexpr Rect unite(const Rect& other) const {
        if (width == 0 && height == 0) return other;
        if (other.width == 0 && other.height == 0) return *this;

        int32_t left = std::min(x, other.x);
        int32_t top = std::min(y, other.y);
        int32_t right = std::max(x + static_cast<int32_t>(width), other.x + static_cast<int32_t>(other.width));
        int32_t bottom = std::max(y + static_cast<int32_t>(height), other.y + static_cast<int32_t>(other.height));

        return Rect{left, top, static_cast<uint32_t>(right - left), static_cast<uint32_t>(bottom - top)};
    }

    constexpr Rect inset(int32_t amount) const {
        return Rect{
            x + amount,
            y + amount,
            width > static_cast<uint32_t>(amount * 2) ? width - static_cast<uint32_t>(amount * 2) : 0,
            height > static_cast<uint32_t>(amount * 2) ? height - static_cast<uint32_t>(amount * 2) : 0
        };
    }

    constexpr Rect outset(int32_t amount) const {
        return Rect{
            x - amount,
            y - amount,
            width + static_cast<uint32_t>(amount * 2),
            height + static_cast<uint32_t>(amount * 2)
        };
    }
};

struct PointF {
    double x = 0.0;
    double y = 0.0;

    constexpr PointF() = default;
    constexpr PointF(double x_, double y_) : x(x_), y(y_) {}
    explicit PointF(const Point& p) : x(p.x), y(p.y) {}
};

struct SizeF {
    double width = 0.0;
    double height = 0.0;

    constexpr SizeF() = default;
    constexpr SizeF(double w, double h) : width(w), height(h) {}
    explicit SizeF(const Size& s) : width(s.width), height(s.height) {}
};

struct RectF {
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;

    constexpr RectF() = default;
    constexpr RectF(double x_, double y_, double w, double h) : x(x_), y(y_), width(w), height(h) {}
    constexpr RectF(const PointF& p, const SizeF& s) : x(p.x), y(p.y), width(s.width), height(s.height) {}
    explicit RectF(const Rect& r) : x(r.x), y(r.y), width(r.width), height(r.height) {}
};

// Math utilities
constexpr int32_t clamp(int32_t value, int32_t min, int32_t max) {
    return std::max(min, std::min(max, value));
}

constexpr uint32_t clamp(uint32_t value, uint32_t min, uint32_t max) {
    return std::max(min, std::min(max, value));
}

constexpr float clamp(float value, float min, float max) {
    return std::max(min, std::min(max, value));
}

constexpr double clamp(double value, double min, double max) {
    return std::max(min, std::min(max, value));
}

constexpr int32_t lerp(int32_t a, int32_t b, float t) {
    return static_cast<int32_t>(a + (b - a) * clamp(t, 0.0f, 1.0f));
}

constexpr float lerp(float a, float b, float t) {
    return a + (b - a) * clamp(t, 0.0f, 1.0f);
}

constexpr double lerp(double a, double b, double t) {
    return a + (b - a) * clamp(t, 0.0, 1.0);
}

constexpr Point lerp(const Point& a, const Point& b, float t) {
    return {lerp(a.x, b.x, t), lerp(a.y, b.y, t)};
}

constexpr Size lerp(const Size& a, const Size& b, float t) {
    return {static_cast<uint32_t>(lerp(static_cast<float>(a.width), static_cast<float>(b.width), t)),
            static_cast<uint32_t>(lerp(static_cast<float>(a.height), static_cast<float>(b.height), t))};
}

constexpr Rect lerp(const Rect& a, const Rect& b, float t) {
    return {lerp(a.x, b.x, t), lerp(a.y, b.y, t),
            static_cast<uint32_t>(lerp(static_cast<float>(a.width), static_cast<float>(b.width), t)),
            static_cast<uint32_t>(lerp(static_cast<float>(a.height), static_cast<float>(b.height), t))};
}

// Easing functions
constexpr float ease_out_cubic(float t) {
    t = clamp(t, 0.0f, 1.0f);
    return 1.0f - std::pow(1.0f - t, 3.0f);
}

constexpr float ease_in_out_cubic(float t) {
    t = clamp(t, 0.0f, 1.0f);
    return t < 0.5f ? 4.0f * t * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 3.0f) / 2.0f;
}

constexpr float ease_out_expo(float t) {
    t = clamp(t, 0.0f, 1.0f);
    return t == 1.0f ? 1.0f : 1.0f - std::pow(2.0f, -10.0f * t);
}

// Geometry utilities
constexpr uint32_t gcd(uint32_t a, uint32_t b) {
    while (b != 0) {
        uint32_t t = b;
        b = a % b;
        a = t;
    }
    return a;
}

constexpr uint32_t lcm(uint32_t a, uint32_t b) {
    return a == 0 || b == 0 ? 0 : (a / gcd(a, b)) * b;
}

}  // namespace silenwm