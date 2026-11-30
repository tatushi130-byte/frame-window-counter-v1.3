#pragma once
// Pure C++ (no Geode dependency) so the maths can be unit-tested anywhere.
#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <string>

namespace fw {

constexpr int kBuckets = 10;       // histogram rows
constexpr int kMaxFrames = 1000;   // windows longer than this are clamped into this value

struct Config {
    bool renderMode = false;   // false: physics ticks (time * tps), true: rendered frames
    int tps = 240;             // physics ticks per second used for conversion
    int samples = 20;          // how many recent windows to average
    double gapSec = 0.4;       // a pause longer than this starts a new burst for avg/min/max/CPS (not for the histogram)
};

// One histogram row. hi == 0 means "no upper limit" (shown as "lo+").
struct Range { int lo = 1; int hi = 1; };
using Ranges = std::array<Range, kBuckets>;

inline Ranges defaultRanges() {
    return {{ {1, 1}, {2, 2}, {3, 3}, {4, 4}, {5, 6}, {7, 8}, {9, 10}, {11, 15}, {16, 49}, {50, 0} }};
}

// Fix user input: lo >= 1, and a reversed pair like "3-2" becomes 2-3.
inline Range normalized(Range r) {
    r.lo = std::clamp(r.lo, 1, kMaxFrames);
    if (r.hi < 0) r.hi = 0;
    if (r.hi != 0 && r.hi < r.lo) std::swap(r.lo, r.hi);
    if (r.hi > kMaxFrames) r.hi = kMaxFrames;
    return r;
}

inline std::string label(Range r) {
    r = normalized(r);
    if (r.hi == 0) return std::to_string(r.lo) + "+";
    if (r.hi == r.lo) return std::to_string(r.lo);
    return std::to_string(r.lo) + "-" + std::to_string(r.hi);
}

struct Stats {
    int n = 0;                 // number of windows measured in the current burst
    double last = 0;           // most recent window (frames)
    double mean = 0, min = 0, max = 0, stdev = 0;
    double cps = 0;            // clicks per second implied by the average window
    double consistency = 0;    // 100% = every window identical
};

class Tracker {
public:
    void reset() {
        m_frames.clear(); m_secs.clear(); m_has = false; m_total = 0;
        m_byFrames.fill(0);
        m_lastWindow = 0; m_hasLastWindow = false;
    }
    void tickRender() { ++m_render; }   // call once per rendered frame

    void click(double nowSec, const Config& c) {
        ++m_total;
        if (m_has) {
            double dt = nowSec - m_lastT;
            double f = c.renderMode ? double(m_render - m_lastR) : dt * c.tps;
            // every pair of consecutive clicks is a window: shown as "Window" and counted in the histogram
            m_lastWindow = f; m_hasLastWindow = true;
            ++m_byFrames[std::clamp(static_cast<int>(std::lround(f)), 1, kMaxFrames)];
            // only the avg / min / max / CPS statistics are limited to the current spam burst
            if (dt > c.gapSec) {
                m_frames.clear(); m_secs.clear();
            } else {
                m_frames.push_back(f);
                m_secs.push_back(dt);
            }
        }
        while (static_cast<int>(m_frames.size()) > std::max(1, c.samples)) {
            m_frames.pop_front(); m_secs.pop_front();
        }
        m_lastT = nowSec; m_lastR = m_render; m_has = true;
    }

    int totalClicks() const { return m_total; }
    bool hasLastWindow() const { return m_hasLastWindow; }
    double lastWindow() const { return m_lastWindow; }   // frames between the last two clicks (any gap)

    // Re-binned on demand, so changing the ranges in settings applies instantly to the whole attempt.
    // A window counts in the first row whose range contains it; windows outside every row are ignored.
    std::array<int, kBuckets> histogram(const Ranges& ranges) const {
        std::array<int, kBuckets> out{};
        std::array<Range, kBuckets> r;
        for (int i = 0; i < kBuckets; ++i) r[i] = normalized(ranges[i]);
        for (int f = 1; f <= kMaxFrames; ++f) {
            int n = m_byFrames[f];
            if (!n) continue;
            for (int i = 0; i < kBuckets; ++i) {
                int hi = r[i].hi == 0 ? kMaxFrames : r[i].hi;
                if (f >= r[i].lo && f <= hi) { out[i] += n; break; }
            }
        }
        return out;
    }

    Stats stats() const {
        Stats s;
        s.n = static_cast<int>(m_frames.size());
        if (s.n == 0) return s;
        double sum = 0, secSum = 0;
        s.min = s.max = m_frames.front();
        for (size_t i = 0; i < m_frames.size(); ++i) {
            double f = m_frames[i];
            sum += f; secSum += m_secs[i];
            s.min = std::min(s.min, f); s.max = std::max(s.max, f);
        }
        s.last = m_frames.back();
        s.mean = sum / s.n;
        double var = 0;
        for (double f : m_frames) var += (f - s.mean) * (f - s.mean);
        s.stdev = std::sqrt(var / s.n);
        double meanSec = secSum / s.n;
        s.cps = meanSec > 0 ? 1.0 / meanSec : 0;
        s.consistency = s.mean > 0 ? std::max(0.0, 100.0 - 100.0 * s.stdev / s.mean) : 0;
        return s;
    }

private:
    std::deque<double> m_frames, m_secs;
    std::array<int, kMaxFrames + 1> m_byFrames{};   // how many windows of each whole-frame size this attempt
    double m_lastT = 0;
    long m_lastR = 0, m_render = 0;
    bool m_has = false;
    int m_total = 0;
    double m_lastWindow = 0;
    bool m_hasLastWindow = false;
};

} // namespace fw
