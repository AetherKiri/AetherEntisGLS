#pragma once

#include "compatibility/sdk/legacy/gls.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace study::motion {
// The native voice analyser converts to mono S16 before measuring changes
// at 60 Hz. Decode in place, without allocating a second full PCM clip.
inline std::vector<double> VoiceCurve(const SakuraGL::SGLSoundFormat& format,
                                      const std::vector<uint8_t>& data) {
    const auto channels = format.channels;
    const auto bits = format.bitsPerSample;
    const bool floating = format.format == SakuraGL::formatSoundIEEEFloat;
    if (!format.frequency || !channels || channels > 8 ||
        (floating ? bits != 32 : (format.format != SakuraGL::formatSoundLinearPCM ||
            (bits != 8 && bits != 16 && bits != 24 && bits != 32)))) return {};
    const size_t stride = channels * (bits / 8);
    if (data.size() % stride) return {};
    const auto mono = [&](const uint8_t* p) {
        int sum = 0;
        for (uint32_t ch = 0; ch < channels; ++ch, p += bits / 8) {
            if (floating) {
                float value;
                std::memcpy(&value, p, sizeof(value));
                if (std::isfinite(value))
                    sum += int(std::clamp(value * 32768.f, -32768.f, 32767.f));
            } else if (bits == 8) {
                sum += (int(*p) - 128) * 256;
            } else {
                const auto* hi = p + bits / 8 - 2;
                sum += int16_t(uint16_t(hi[0]) | uint16_t(hi[1]) << 8);
            }
        }
        return sum / int(channels);
    };
    const size_t chunk = (uint64_t(format.frequency) + 59) / 60;
    const size_t samples = data.size() / stride;
    std::vector<double> curve;
    curve.reserve((samples + chunk - 1) / chunk);
    int previous = 0;
    double maximum = 0;
    for (size_t first = 0; first < samples; first += chunk) {
        const auto end = std::min(samples, first + chunk);
        double sum = 0;
        for (size_t i = first; i < end; ++i) {
            const int sample = mono(data.data() + i * stride);
            sum += std::abs(sample - previous);
            previous = sample;
        }
        const double amplitude = std::pow(sum / (end - first), .25);
        curve.push_back(amplitude);
        maximum = std::max(maximum, amplitude);
    }
    if (maximum > 0) for (auto& value : curve) value /= maximum;
    return curve;
}
} // namespace study::motion
