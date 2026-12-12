#pragma once

#include <cmath>
#include <vector>

namespace maxxdsp::tools {

// Level in dBFS of the sine amplitude at freqHz (Goertzel, Hann window). A full-scale sine reads 0 dBFS;
// silence returns -120.
inline float toneLevelDb(const std::vector<float>& mono, float sampleRate, float freqHz) {
    const size_t n = mono.size();
    if (n < 16) return -120.0f;
    const double w = 2.0 * 3.14159265358979323846 * static_cast<double>(freqHz) / static_cast<double>(sampleRate);
    const double coeff = 2.0 * std::cos(w);
    double s1 = 0.0, s2 = 0.0, windowSum = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const double hann = 0.5 - 0.5 * std::cos(2.0 * 3.14159265358979323846 * static_cast<double>(i) / static_cast<double>(n - 1));
        windowSum += hann;
        const double s = static_cast<double>(mono[i]) * hann + coeff * s1 - s2;
        s2 = s1;
        s1 = s;
    }
    const double power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
    const double amplitude = 2.0 * std::sqrt(power < 0.0 ? 0.0 : power) / windowSum;
    if (amplitude < 1e-6) return -120.0f;
    return static_cast<float>(20.0 * std::log10(amplitude));
}

} // namespace maxxdsp::tools
