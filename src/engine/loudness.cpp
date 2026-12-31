// loudness.cpp -- BS.1770 loudness, true peak and the limiter (see rmtn/loudness.hpp).
#include "rmtn/loudness.hpp"
#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>

namespace rmtn {
namespace media {
namespace {

constexpr double kPi = 3.14159265358979323846;

struct Biquad {
    double b0, b1, b2, a1, a2;
    double z1 = 0, z2 = 0;
    double operator()(double x) {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

// The two K-weighting stages at any sample rate (the constants of libebur128, which give
// the coefficients BS.1770 lists for 48 kHz).
Biquad shelf(int rate) {
    const double f = 1681.974450955533, gain = 3.999843853973347, q = 0.7071752369554196;
    const double k = std::tan(kPi * f / rate), vh = std::pow(10.0, gain / 20), vb = std::pow(vh, 0.4996667741545416);
    const double a0 = 1 + k / q + k * k;
    return { (vh + vb * k / q + k * k) / a0, 2 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0,
             2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0 };
}
Biquad highpass(int rate) {
    const double f = 38.13547087602444, q = 0.5003270373238773;
    const double k = std::tan(kPi * f / rate), a0 = 1 + k / q + k * k;
    return { 1, -2, 1, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0 };
}

double toLufs(double meanSquare) { return -0.691 + 10 * std::log10(meanSquare); }

// For each sample frame, the largest absolute value of either channel at it and at the
// three points between it and its neighbours (a 12-tap windowed sinc per point).
std::vector<float> peaks(const std::vector<float>& x) {
    constexpr int kTaps = 12;
    double fir[3][kTaps];
    for (int p = 0; p < 3; p++) {
        const double frac = (p + 1) / 4.0;
        double sum = 0;
        for (int i = 0; i < kTaps; i++) {
            const double d = i - (kTaps / 2 - 1) - frac;       // distance from the point
            const double w = 0.5 + 0.5 * std::cos(kPi * d / (kTaps / 2));
            fir[p][i] = std::sin(kPi * d) / (kPi * d) * w;
            sum += fir[p][i];
        }
        for (double& v : fir[p]) v /= sum;
    }
    const long long n = (long long)(x.size() / 2);
    std::vector<float> out((size_t)n, 0.f);
    for (long long s = 0; s < n; s++) {
        for (int ch = 0; ch < 2; ch++) {
            out[(size_t)s] = std::max(out[(size_t)s], std::fabs(x[(size_t)(s * 2 + ch)]));
            double around = 0;
            for (int i = 0; i < kTaps; i++) {
                const long long k = s + i - (kTaps / 2 - 1);
                if (k >= 0 && k < n) around = std::max(around, (double)std::fabs(x[(size_t)(k * 2 + ch)]));
            }
            if (around == 0) continue;
            for (int p = 0; p < 3; p++) {
                double v = 0;
                for (int i = 0; i < kTaps; i++) {
                    const long long k = s + i - (kTaps / 2 - 1);
                    if (k >= 0 && k < n) v += fir[p][i] * x[(size_t)(k * 2 + ch)];
                }
                // the point lies between s and s+1: it counts for both
                const float a = (float)std::fabs(v);
                out[(size_t)s] = std::max(out[(size_t)s], a);
                if (s + 1 < n) out[(size_t)s + 1] = std::max(out[(size_t)s + 1], a);
            }
        }
    }
    return out;
}

} // namespace

double integratedLoudness(const std::vector<float>& x, int rate) {
    const size_t n = x.size() / 2;
    if (n == 0 || rate <= 0) return -std::numeric_limits<double>::infinity();
    // Weighted energy per 100 ms step; a gating block is four steps.
    const size_t step = (size_t)std::max(1, rate / 10);
    std::vector<double> energy((n + step - 1) / step, 0.0);
    for (int ch = 0; ch < 2; ch++) {
        Biquad a = shelf(rate), b = highpass(rate);
        for (size_t s = 0; s < n; s++) {
            const double y = b(a(x[s * 2 + ch]));
            energy[s / step] += y * y;
        }
    }
    std::vector<double> blocks;
    for (size_t i = 0; (i + 4) * step <= n; i++)
        blocks.push_back((energy[i] + energy[i + 1] + energy[i + 2] + energy[i + 3]) / (4.0 * step));
    if (blocks.empty()) {                                   // under 400 ms: one block
        double sum = 0;
        for (double e : energy) sum += e;
        blocks.push_back(sum / n);
    }
    auto gated = [&](double above) {
        double sum = 0;
        size_t count = 0;
        for (double b : blocks)
            if (b > 0 && toLufs(b) > above) { sum += b; count++; }
        return count ? sum / count : 0.0;
    };
    const double absolute = gated(-70);
    if (absolute <= 0) return -std::numeric_limits<double>::infinity();
    return toLufs(gated(std::max(-70.0, toLufs(absolute) - 10)));
}

double truePeakDb(const std::vector<float>& stereo, int rate) {
    (void)rate;
    float top = 0;
    for (float v : peaks(stereo)) top = std::max(top, v);
    return top > 0 ? 20 * std::log10((double)top) : -std::numeric_limits<double>::infinity();
}

void limitPeaks(std::vector<float>& x, int rate, double ceilingDb) {
    const size_t n = x.size() / 2;
    const std::vector<float> p = peaks(x);
    // a little inside the ceiling: a moving gain shifts the values between samples slightly
    const double ceiling = std::pow(10.0, (ceilingDb - 0.05) / 20);
    std::vector<double> need(n);
    bool any = false;
    for (size_t s = 0; s < n; s++) {
        need[s] = p[s] > ceiling ? ceiling / p[s] : 1.0;
        any = any || need[s] < 1;
    }
    if (!any) return;
    // Hold each reduction from 5 ms before its peak, release over 60 ms, then average over
    // the look-ahead so the gain never steps and is still low enough at the peak.
    const size_t ahead = (size_t)std::max(1, rate / 200);
    const double back = std::exp(-1.0 / (0.06 * rate));
    std::vector<double> held(n);
    std::deque<size_t> low;                                  // indices with rising `need`
    size_t next = 0;
    double g = 1;
    for (size_t s = 0; s < n; s++) {
        for (; next < n && next <= s + ahead; next++) {
            while (!low.empty() && need[low.back()] >= need[next]) low.pop_back();
            low.push_back(next);
        }
        while (low.front() < s) low.pop_front();
        const double m = need[low.front()];
        g = std::min(m, g * back + (1 - back));
        held[s] = g;
    }
    double sum = 0;
    for (size_t s = 0; s < n; s++) {
        sum += held[s];
        if (s >= ahead) sum -= held[s - ahead];
        const double gain = std::min(1.0, sum / (double)std::min(s + 1, ahead));
        x[s * 2] = (float)(x[s * 2] * gain);
        x[s * 2 + 1] = (float)(x[s * 2 + 1] * gain);
    }
}

Mastered normalizeLoudness(std::vector<float>& stereo, int rate, double target, double ceilingDb) {
    Mastered m;
    m.before = m.after = integratedLoudness(stereo, rate);
    m.peak = truePeakDb(stereo, rate);
    if (!std::isfinite(m.before) || !std::isfinite(target)) return m;
    const std::vector<float> original = stereo;
    m.gainDb = target - m.before;
    for (int round = 0; round < 4; round++) {
        const float g = (float)std::pow(10.0, m.gainDb / 20);
        for (size_t i = 0; i < stereo.size(); i++) stereo[i] = original[i] * g;
        limitPeaks(stereo, rate, ceilingDb);
        m.after = integratedLoudness(stereo, rate);
        if (std::fabs(target - m.after) <= 0.1 || round == 3) break;
        m.gainDb += target - m.after;
    }
    m.peak = truePeakDb(stereo, rate);
    return m;
}

} // namespace media
} // namespace rmtn
