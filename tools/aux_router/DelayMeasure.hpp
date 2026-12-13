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

// A Hann-windowed chirp, peak 0.5, `ms` long, sweeping f0 -> f1 Hz. Its length is in milliseconds, so it is the same
// sound at every sample rate.
inline std::vector<float> makeChirp(float sampleRate, double ms, double f0, double f1) {
    const size_t n = std::max<size_t>(8, static_cast<size_t>(std::lround(ms / 1000.0 * static_cast<double>(sampleRate))));
    constexpr double pi = std::numbers::pi;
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
// The Test click: a 5 ms tick, short enough to hear as one sound.
inline std::vector<float> makeClick(float sampleRate) { return makeChirp(sampleRate, 5.0, 1000.0, 6000.0); }
// What Measure plays: 20 ms over a wider band. Four times the length means about twice the certainty of picking it out of
// room noise, which is what matters when a laptop microphone is the listener.
// AUX 1 plays it rising, AUX 2 falling: the two do not match each other, so a stray noise can never be mistaken for the
// other output's sweep, and the answer cannot come out with the wrong sign.
inline std::vector<float> makeSweep(float sampleRate, bool falling = false) {
    return falling ? makeChirp(sampleRate, 20.0, 8000.0, 600.0) : makeChirp(sampleRate, 20.0, 600.0, 8000.0);
}

// Two cascaded 2nd-order Butterworth high-pass sections (24 dB/oct): takes mains hum and room rumble out of a recording.
inline std::vector<float> highPassed(const std::vector<float>& x, float sampleRate, float cutoffHz) {
    const double w0 = 2.0 * std::numbers::pi * static_cast<double>(cutoffHz) / static_cast<double>(sampleRate);
    const double alpha = std::sin(w0) / (2.0 * 0.70710678);
    const double c = std::cos(w0), a0 = 1.0 + alpha;
    const double b0 = (1.0 + c) / 2.0 / a0, b1 = -(1.0 + c) / a0, b2 = b0, a1 = -2.0 * c / a0, a2 = (1.0 - alpha) / a0;
    std::vector<float> y = x;
    for (int pass = 0; pass < 2; ++pass) {
        double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
        for (auto& s : y) {
            const double in = s;
            const double out = b0 * in + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = in; y2 = y1; y1 = out;
            s = static_cast<float>(out);
        }
    }
    return y;
}

struct Alignment { float aux1Ms = 0.0f, aux2Ms = 0.0f; };

// Given how late each output sounds, delay the earlier one by the difference (the other stays at 0).
// More than 100 ms apart is outside the slider range: nullopt.
inline std::optional<Alignment> alignDelays(float aux1LatencyMs, float aux2LatencyMs) {
    const float diff = aux2LatencyMs - aux1LatencyMs;
    if (!std::isfinite(diff) || std::fabs(diff) > 100.0f) return std::nullopt;
    return diff >= 0.0f ? Alignment{diff, 0.0f} : Alignment{0.0f, -diff};
}

struct MatchPeak { size_t at; double score; };

// The strongest, well separated (40 ms) places where `tmpl` appears in the recording, best first, at most 24, each with
// a normalised cross-correlation of at least 0.25 (1 = the template exactly; noise alone stays near 0.15).
inline std::vector<MatchPeak> matchPeaks(const std::vector<float>& rec, const std::vector<float>& tmpl, float micRate) {
    const size_t n = rec.size(), m = tmpl.size();
    std::vector<MatchPeak> peaks;
    if (m == 0 || n < m || !(micRate > 0.0f)) return peaks;
    double tmplEnergy = 0.0;
    for (float c : tmpl) tmplEnergy += static_cast<double>(c) * c;
    if (tmplEnergy <= 0.0) return peaks;
    std::vector<double> prefix(n + 1, 0.0);   // running sum of squares: the energy of any window in O(1)
    for (size_t i = 0; i < n; ++i) prefix[i + 1] = prefix[i] + static_cast<double>(rec[i]) * rec[i];
    std::vector<double> score(n - m + 1, 0.0);
    for (size_t i = 0; i + m <= n; ++i) {
        const double e = prefix[i + m] - prefix[i];
        if (e < 1e-12) continue;
        double dot = 0.0;
        for (size_t k = 0; k < m; ++k) dot += static_cast<double>(rec[i + k]) * tmpl[k];
        score[i] = std::fabs(dot) / std::sqrt(e * tmplEnergy);   // |.|: a microphone wired in reverse still counts
    }
    const size_t gap = static_cast<size_t>(0.04 * static_cast<double>(micRate));
    for (int i = 0; i < 24; ++i) {
        const auto best = std::max_element(score.begin(), score.end());
        if (best == score.end() || *best < 0.25) break;
        const size_t at = static_cast<size_t>(best - score.begin());
        peaks.push_back({at, *best});
        const size_t lo = at > gap ? at - gap : 0, hi = std::min(score.size(), at + gap + 1);
        std::fill(score.begin() + static_cast<std::ptrdiff_t>(lo), score.begin() + static_cast<std::ptrdiff_t>(hi), 0.0);
    }
    return peaks;
}

// Finds Measure's six sweeps in a recording. A microphone hears more than the sweeps (a door, a chime, hum), so the
// strongest matches are not trusted by themselves: AUX 1 plays the rising sweep `rising` and AUX 2 the falling one
// `falling`, alternating `beatMs` apart, so the train is a rhythm: rising at p, falling at q (q - p near beatMs), then both
// again 2*beatMs and 4*beatMs later, each within 3 ms. The rhythm made of the strongest matches wins; nothing fitting
// means nullopt. Returns the six start frames in play order (AUX 1, AUX 2, AUX 1, ...).
inline std::optional<std::vector<size_t>> locateClickTrain(const std::vector<float>& rec, const std::vector<float>& rising,
                                                           const std::vector<float>& falling, float micRate, float beatMs) {
    const auto up = matchPeaks(rec, rising, micRate);
    const auto down = matchPeaks(rec, falling, micRate);
    const double framesPerMs = static_cast<double>(micRate) / 1000.0;
    const auto toFrames = [&](double ms) { return static_cast<long long>(std::llround(ms * framesPerMs)); };
    const long long tol = std::max<long long>(2, toFrames(3.0));
    const auto peakNear = [&](const std::vector<MatchPeak>& from, long long want) -> const MatchPeak* {   // strongest within tol
        const MatchPeak* best = nullptr;
        for (const auto& p : from)
            if (std::llabs(static_cast<long long>(p.at) - want) <= tol && (!best || p.score > best->score)) best = &p;
        return best;
    };
    std::optional<std::vector<size_t>> bestTrain;
    double bestTotal = 0.0;
    for (const auto& p : up) {
        for (const auto& q : down) {
            const double gapMs = (static_cast<double>(q.at) - static_cast<double>(p.at)) / framesPerMs;
            if (std::fabs(gapMs - static_cast<double>(beatMs)) > 100.0) continue;   // AUX 2 is at most 100 ms off its beat
            const long long p1 = static_cast<long long>(p.at) + toFrames(2.0 * beatMs), p2 = static_cast<long long>(p.at) + toFrames(4.0 * beatMs);
            const long long q1 = static_cast<long long>(q.at) + toFrames(2.0 * beatMs), q2 = static_cast<long long>(q.at) + toFrames(4.0 * beatMs);
            const MatchPeak *a = peakNear(up, p1), *c = peakNear(up, p2), *b = peakNear(down, q1), *d = peakNear(down, q2);
            if (!a || !b || !c || !d) continue;
            const double total = p.score + q.score + a->score + b->score + c->score + d->score;
            if (total > bestTotal) {
                bestTotal = total;
                bestTrain = std::vector<size_t>{p.at, q.at, a->at, b->at, c->at, d->at};
            }
        }
    }
    return bestTrain;
}


// `arrivals` are the sweep starts in the recording, in order AUX 1, AUX 2, AUX 1, AUX 2, ... played `beatMs` apart.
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
    static constexpr float kClickGain = 0.6f;     // Test click: peak 0.5 * 0.6 = 0.3 of full scale, audible, not startling
    static constexpr float kMeasureGain = 1.4f;   // Measure sweep: peak 0.7 of full scale; a microphone needs it, and it is 20 ms

    // Loops forever: AUX 1, AUX 2, both together, 0.5 s apart. Heard through the sliders, so a mismatch is a double click.
    static ClickSequencer testPattern(float sampleRate) {
        return ClickSequencer(makeClick(sampleRate), makeClick(sampleRate), kClickGain, sampleRate,
                              {{true, false}, {false, true}, {true, true}}, 0.5, 0.0, 0.0, true, false);
    }
    // For Measure: 0.3 s of lead-in, then AUX 1 and AUX 2 alternating three times, 0.4 s apart, then 0.6 s of tail.
    static ClickSequencer measurePattern(float sampleRate) {
        return ClickSequencer(makeSweep(sampleRate), makeSweep(sampleRate, true), kMeasureGain, sampleRate,
                              {{true, false}, {false, true}, {true, false}, {false, true}, {true, false}, {false, true}},
                              0.4, 0.3, 0.6, false, true);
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
                    {
                        if (beat.first && within < click1_.size()) v1 = click1_[within] * gain_;
                        if (beat.second && within < click2_.size()) v2 = click2_[within] * gain_;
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
    ClickSequencer(std::vector<float> click1, std::vector<float> click2, float gain, float sampleRate, std::vector<std::pair<bool, bool>> beats, double beatSec,
                   double leadSec, double tailSec, bool loop, bool measure)
        : click1_(std::move(click1)), click2_(std::move(click2)), gain_(gain), beats_(std::move(beats)), loop_(loop), measure_(measure), configured_(true) {
        beatFrames_ = static_cast<size_t>(std::lround(beatSec * static_cast<double>(sampleRate)));
        lead_ = static_cast<size_t>(std::lround(leadSec * static_cast<double>(sampleRate)));
        total_ = lead_ + beatFrames_ * beats_.size() + static_cast<size_t>(std::lround(tailSec * static_cast<double>(sampleRate)));
    }

    std::vector<float> click1_, click2_;   // what AUX 1 / AUX 2 play on their beats
    float gain_ = 1.0f;
    std::vector<std::pair<bool, bool>> beats_;   // (on AUX 1, on AUX 2) per beat
    size_t beatFrames_ = 1, lead_ = 0, total_ = 0, pos_ = 0;
    bool loop_ = false, measure_ = false, configured_ = false, finished_ = false;
};

} // namespace maxxdsp::tools
