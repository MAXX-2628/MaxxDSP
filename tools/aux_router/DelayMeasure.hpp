#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace maxxdsp::tools {

// A 5 ms chirp from 1 kHz to 6 kHz under a Hann window, peak 0.5. Short enough to hear as a tick, wide enough in
// bandwidth that it stands out of room noise when cross-correlated. Its length is in milliseconds, so it is the
// same sound at every sample rate.
inline std::vector<float> makeClick(float sampleRate) {
    const size_t n = std::max<size_t>(8, static_cast<size_t>(std::lround(0.005 * static_cast<double>(sampleRate))));
    constexpr double f0 = 1000.0, f1 = 6000.0, pi = std::numbers::pi;
    const double dur = static_cast<double>(n) / static_cast<double>(sampleRate);
    std::vector<float> c(n);
    for (size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(sampleRate);
        const double phase = 2.0 * pi * (f0 * t + (f1 - f0) * t * t / (2.0 * dur));
        const double window = 0.5 - 0.5 * std::cos(2.0 * pi * static_cast<double>(i) / static_cast<double>(n - 1));
        c[i] = static_cast<float>(0.5 * window * std::sin(phase));
    }
    return c;
}

struct Alignment { float aux1Ms = 0.0f, aux2Ms = 0.0f; };

// Given how late each output sounds, delay the earlier one by the difference (the other stays at 0).
// More than 100 ms apart is outside the slider range: nullopt.
inline std::optional<Alignment> alignDelays(float aux1LatencyMs, float aux2LatencyMs) {
    const float diff = aux2LatencyMs - aux1LatencyMs;
    if (!std::isfinite(diff) || std::fabs(diff) > 100.0f) return std::nullopt;
    return diff >= 0.0f ? Alignment{diff, 0.0f} : Alignment{0.0f, -diff};
}

// Finds `count` clicks in a recording by normalised cross-correlation: the strongest match, then the strongest
// one outside `minGapFrames` of the ones already taken, and so on. Returns their start frames in time order, or
// nullopt when fewer than `count` clicks stand clear of the noise.
inline std::optional<std::vector<size_t>> locateClicks(const std::vector<float>& rec, const std::vector<float>& click,
                                                       size_t count, size_t minGapFrames) {
    const size_t n = rec.size(), m = click.size();
    if (count == 0 || m == 0 || n < m) return std::nullopt;
    constexpr double kMinMatch = 0.5;   // pure noise peaks near 0.3 at these lengths; a click in -3 dB SNR scores above 0.6
    double clickEnergy = 0.0;
    for (float c : click) clickEnergy += static_cast<double>(c) * c;
    if (clickEnergy <= 0.0) return std::nullopt;
    std::vector<double> prefix(n + 1, 0.0);   // running sum of squares: the energy of any window in O(1)
    for (size_t i = 0; i < n; ++i) prefix[i + 1] = prefix[i] + static_cast<double>(rec[i]) * rec[i];
    std::vector<double> score(n - m + 1, 0.0);
    for (size_t i = 0; i + m <= n; ++i) {
        const double e = prefix[i + m] - prefix[i];
        if (e < 1e-9) continue;
        double dot = 0.0;
        for (size_t k = 0; k < m; ++k) dot += static_cast<double>(rec[i + k]) * click[k];
        score[i] = std::fabs(dot) / std::sqrt(e * clickEnergy);   // |.|: a microphone wired in reverse still counts
    }
    std::vector<size_t> found;
    for (size_t c = 0; c < count; ++c) {
        const auto best = std::max_element(score.begin(), score.end());
        if (best == score.end() || *best < kMinMatch) return std::nullopt;
        const size_t at = static_cast<size_t>(best - score.begin());
        found.push_back(at);
        const size_t lo = at > minGapFrames ? at - minGapFrames : 0;
        const size_t hi = std::min(score.size(), at + minGapFrames + 1);
        std::fill(score.begin() + static_cast<std::ptrdiff_t>(lo), score.begin() + static_cast<std::ptrdiff_t>(hi), 0.0);
    }
    std::sort(found.begin(), found.end());
    return found;
}

// `arrivals` are the click starts in the recording, in order AUX 1, AUX 2, AUX 1, AUX 2, ... played `beatMs` apart.
// Returns how much later AUX 2 sounds than AUX 1 (negative = earlier): the median over the pairs. nullopt when the
// count is odd or empty, or a pair strays more than 3 ms from the median (a noisy or interrupted measurement).
inline std::optional<float> latencyDifferenceMs(const std::vector<size_t>& arrivals, float micRate, float beatMs) {
    if (arrivals.size() < 2 || arrivals.size() % 2 != 0 || !(micRate > 0.0f)) return std::nullopt;
    std::vector<float> d;
    for (size_t k = 0; k + 1 < arrivals.size(); k += 2) {
        const double gapMs = (static_cast<double>(arrivals[k + 1]) - static_cast<double>(arrivals[k])) * 1000.0 / static_cast<double>(micRate);
        d.push_back(static_cast<float>(gapMs) - beatMs);
    }
    std::vector<float> sorted = d;
    std::sort(sorted.begin(), sorted.end());
    const float median = sorted.size() % 2 ? sorted[sorted.size() / 2] : 0.5f * (sorted[sorted.size() / 2 - 1] + sorted[sorted.size() / 2]);
    for (float v : d) if (std::fabs(v - median) > 3.0f) return std::nullopt;
    return median;
}

inline std::string alignmentMessage(const Alignment& a, bool measured) {
    char buf[96];
    const char* prefix = measured ? "" : "Estimated: ";
    if (a.aux1Ms < 0.5f && a.aux2Ms < 0.5f) {
        std::snprintf(buf, sizeof buf, "%sOutputs already line up (under 0.5 ms).", prefix);
    } else if (a.aux1Ms >= a.aux2Ms) {
        std::snprintf(buf, sizeof buf, "%sAUX 2 is %.1f ms late: AUX 1 delayed %.1f ms.", prefix, static_cast<double>(a.aux1Ms), static_cast<double>(a.aux1Ms));
    } else {
        std::snprintf(buf, sizeof buf, "%sAUX 1 is %.1f ms late: AUX 2 delayed %.1f ms.", prefix, static_cast<double>(a.aux2Ms), static_cast<double>(a.aux2Ms));
    }
    return buf;
}

// Plays clicks in place of the routed audio: `fill` writes click-only stereo audio for both outputs (silence between
// clicks). The audio thread calls it only while active(); the owner starts and stops it under the router's lock.
class ClickSequencer {
public:
    static constexpr float kClickGain = 0.6f;   // click peak 0.5 * 0.6 = 0.3 of full scale: audible, not startling

    // Loops forever: AUX 1, AUX 2, both together, 0.5 s apart. Heard through the sliders, so a mismatch is a double click.
    static ClickSequencer testPattern(float sampleRate) {
        ClickSequencer s(sampleRate, {{true, false}, {false, true}, {true, true}}, 0.5, 0.0, 0.0, true, false);
        return s;
    }
    // For Measure: 0.3 s of lead-in, then AUX 1 and AUX 2 alternating three times, 0.4 s apart, then 0.6 s of tail.
    static ClickSequencer measurePattern(float sampleRate) {
        ClickSequencer s(sampleRate, {{true, false}, {false, true}, {true, false}, {false, true}, {true, false}, {false, true}},
                         0.4, 0.3, 0.6, false, true);
        return s;
    }

    ClickSequencer() = default;

    void fill(float* aux1Stereo, float* aux2Stereo, size_t frames) {
        for (size_t f = 0; f < frames; ++f) {
            float v1 = 0.0f, v2 = 0.0f;
            if (configured_ && !finished_ && pos_ >= lead_) {
                const size_t q = pos_ - lead_;
                const size_t beatIdx = q / beatFrames_;
                if (loop_ || beatIdx < beats_.size()) {
                    const auto& beat = beats_[beatIdx % beats_.size()];
                    const size_t within = q % beatFrames_;
                    if (within < click_.size()) {
                        if (beat.first) v1 = click_[within] * kClickGain;
                        if (beat.second) v2 = click_[within] * kClickGain;
                    }
                }
            }
            aux1Stereo[f * 2] = aux1Stereo[f * 2 + 1] = v1;
            aux2Stereo[f * 2] = aux2Stereo[f * 2 + 1] = v2;
            if (configured_ && !finished_) {
                ++pos_;
                if (!loop_ && pos_ >= total_) finished_ = true;
            }
        }
    }
    bool active() const { return configured_ && !finished_; }
    bool finished() const { return finished_; }
    bool isMeasure() const { return measure_; }

private:
    ClickSequencer(float sampleRate, std::vector<std::pair<bool, bool>> beats, double beatSec, double leadSec, double tailSec,
                   bool loop, bool measure)
        : click_(makeClick(sampleRate)), beats_(std::move(beats)), loop_(loop), measure_(measure), configured_(true) {
        beatFrames_ = static_cast<size_t>(std::lround(beatSec * static_cast<double>(sampleRate)));
        lead_ = static_cast<size_t>(std::lround(leadSec * static_cast<double>(sampleRate)));
        total_ = lead_ + beatFrames_ * beats_.size() + static_cast<size_t>(std::lround(tailSec * static_cast<double>(sampleRate)));
    }

    std::vector<float> click_;
    std::vector<std::pair<bool, bool>> beats_;   // (on AUX 1, on AUX 2) per beat
    size_t beatFrames_ = 1, lead_ = 0, total_ = 0, pos_ = 0;
    bool loop_ = false, measure_ = false, configured_ = false, finished_ = false;
};

} // namespace maxxdsp::tools
