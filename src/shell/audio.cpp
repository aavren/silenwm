#include "silenwm/shell/audio.hpp"

namespace silenwm {

std::optional<int> audioVolume(const QJsonObject& device) {
    int total = 0;
    int count = 0;
    const auto channels = device.value("volume").toObject();
    for (const auto& channel : channels) {
        auto percentage = channel.toObject().value("value_percent").toString().trimmed();
        if (!percentage.endsWith(u'%')) continue;
        percentage.chop(1);
        bool valid;
        const int value = percentage.toInt(&valid);
        if (valid && value >= 0 && value <= 65536 && count < 32) {
            total += value;
            ++count;
        }
    }
    if (!count) return std::nullopt;
    return total / count;
}

std::optional<AudioLevel> audioLevel(const QJsonObject& device) {
    const auto mute = device.value("mute");
    const auto percent = audioVolume(device);
    if (!mute.isBool() || !percent) return std::nullopt;
    return AudioLevel{*percent, mute.toBool()};
}

AudioGlyph audioGlyph(std::optional<AudioLevel> level) {
    if (!level) return AudioGlyph::Unavailable;
    if (level->muted) return AudioGlyph::Muted;
    if (!level->percent) return AudioGlyph::Zero;
    if (level->percent < 34) return AudioGlyph::Low;
    if (level->percent < 67) return AudioGlyph::Medium;
    return AudioGlyph::High;
}

} // namespace silenwm
