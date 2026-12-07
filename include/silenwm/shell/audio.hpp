#pragma once

#include <QJsonObject>
#include <optional>

namespace silenwm {

enum class AudioGlyph { Unavailable, Muted, Zero, Low, Medium, High };

struct AudioLevel {
    int percent;
    bool muted;
    bool operator==(const AudioLevel&) const = default;
};

std::optional<int> audioVolume(const QJsonObject& device);
std::optional<AudioLevel> audioLevel(const QJsonObject& device);
AudioGlyph audioGlyph(std::optional<AudioLevel> level);

} // namespace silenwm
