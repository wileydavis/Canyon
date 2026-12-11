// CANYON - small DSP building blocks. Header only, no dependencies.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace canyon {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;

inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
inline double clampd(double x, double lo, double hi) { return x < lo ? lo : (x > hi ? hi : x); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float dbToLin(float db) { return std::pow(10.0f, db * 0.05f); }
inline float linToDb(float l) { return 20.0f * std::log10(std::max(l, 1e-9f)); }
inline float smoothstep(float e0, float e1, float x) {
    float t = clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Deterministic noise. The only randomness in the instrument is tape hiss,
// and even that is a fixed pattern per strip.
struct Rng {
    uint32_t s;
    explicit Rng(uint32_t seed = 0x1234567u) : s(seed ? seed : 1u) {}
    inline uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    inline float uni() { return (float)(next() >> 8) * (1.0f / 16777216.0f); }
    inline float bi() { return uni() * 2.0f - 1.0f; }
};

struct OnePole {
    float z = 0.0f, a = 1.0f;
    void setCutoff(float hz, float fs) { a = 1.0f - std::exp(-(float)kTwoPi * std::max(hz, 0.01f) / fs); if (a > 1.0f) a = 1.0f; }
    inline float lp(float x) { z += a * (x - z); return z; }
    inline float hp(float x) { z += a * (x - z); return x - z; }
    void reset(float v = 0.0f) { z = v; }
};

// One-pole parameter smoother.
struct Smooth {
    float y = 0.0f, a = 1.0f;
    void setTime(float ms, float rate) { a = 1.0f - std::exp(-1.0f / (0.001f * std::max(ms, 0.01f) * rate)); }
    inline float tick(float target) { y += a * (target - y); return y; }
    void snap(float v) { y = v; }
};

// RBJ biquad, transposed direct form II, double state.
struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    inline float process(float x) {
        double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return (float)y;
    }
    void reset() { z1 = z2 = 0; }
    void setRaw(double B0, double B1, double B2, double A0, double A1, double A2) {
        b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0;
    }
    static double w0(double f, double fs) { return kTwoPi * clampd(f, 5.0, fs * 0.49) / fs; }
    void setLP(double f, double q, double fs) {
        double w = w0(f, fs), c = std::cos(w), al = std::sin(w) / (2 * q);
        setRaw((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void setHP(double f, double q, double fs) {
        double w = w0(f, fs), c = std::cos(w), al = std::sin(w) / (2 * q);
        setRaw((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void setPeak(double f, double q, double gainDb, double fs) {
        double A = std::pow(10.0, gainDb / 40.0), w = w0(f, fs), c = std::cos(w), al = std::sin(w) / (2 * q);
        setRaw(1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    void setLowShelf(double f, double gainDb, double fs) {
        double A = std::pow(10.0, gainDb / 40.0), w = w0(f, fs), c = std::cos(w), s = std::sin(w);
        double al = s / 2 * std::sqrt(2.0), sq = 2 * std::sqrt(A) * al;
        setRaw(A * ((A + 1) - (A - 1) * c + sq), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sq),
               (A + 1) + (A - 1) * c + sq, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sq);
    }
    void setHighShelf(double f, double gainDb, double fs) {
        double A = std::pow(10.0, gainDb / 40.0), w = w0(f, fs), c = std::cos(w), s = std::sin(w);
        double al = s / 2 * std::sqrt(2.0), sq = 2 * std::sqrt(A) * al;
        setRaw(A * ((A + 1) + (A - 1) * c + sq), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sq),
               (A + 1) - (A - 1) * c + sq, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sq);
    }
};

// Zero-delay-feedback state variable filter. Safe to retune every sample,
// which the bodies need when a hard strike yanks their pitch.
struct Svf {
    double ic1 = 0, ic2 = 0, g = 0.1, k = 1.0, a1 = 0, a2 = 0, a3 = 0;
    void set(double f, double q, double fs) {
        g = std::tan(kPi * clampd(f, 5.0, fs * 0.45) / fs);
        k = 1.0 / std::max(q, 0.3);
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
    inline void tick(double x, double& lp, double& bp) {
        double v3 = x - ic2;
        double v1 = a1 * ic1 + a2 * v3;
        double v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2 * v1 - ic1;
        ic2 = 2 * v2 - ic2;
        bp = v1;
        lp = v2;
    }
    inline float lowpass(float x) { double l, b; tick(x, l, b); return (float)l; }
    inline float bandpass(float x) { double l, b; tick(x, l, b); return (float)(k * b); } // unity gain at f
    void reset() { ic1 = ic2 = 0; }
};

struct EnvFollower {
    float y = 0.0f, att = 1.0f, rel = 0.001f;
    void set(float attackMs, float releaseMs, float fs) {
        att = 1.0f - std::exp(-1.0f / (0.001f * std::max(attackMs, 0.01f) * fs));
        rel = 1.0f - std::exp(-1.0f / (0.001f * std::max(releaseMs, 0.01f) * fs));
    }
    inline float tick(float x) {
        float a = std::fabs(x);
        y += (a > y ? att : rel) * (a - y);
        return y;
    }
};

// 4-point, 3rd-order Hermite interpolation.
inline float hermite(float xm1, float x0, float x1, float x2, float t) {
    float c1 = 0.5f * (x1 - xm1);
    float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + x0;
}

// One pass over tape. Pre-emphasis, soft saturation, matching de-emphasis:
// highs hit the tape harder, so they squash first, as they do on the real
// thing. drive 1 is nearly clean; 6 is slammed.
struct TapeStage {
    OnePole pre, post;
    float g = 2.0f;      // high shelf gain going in
    float drive = 1.0f;
    float makeup = 1.0f;
    void prepare(float fs, float cornerHz = 3200.0f) {
        pre.setCutoff(cornerHz, fs);
        post.setCutoff(cornerHz / g, fs);
        pre.reset(); post.reset();
    }
    void setDrive(float d) {
        drive = std::max(d, 0.05f);
        // keep small signals at unity gain, let loud ones compress
        makeup = 1.0f / drive;
    }
    inline float process(float x) {
        float lp = pre.lp(x);
        float e = lp + g * (x - lp);              // pre-emphasis
        float s = std::tanh(e * drive) * makeup;  // the tape
        float lp2 = post.lp(s);
        return lp2 + (1.0f / g) * (s - lp2);      // de-emphasis
    }
};

// Monotone cubic interpolation (Fritsch-Carlson). Used to turn the steps of
// a hand-moved fader into a smooth tape path.
struct Pchip {
    std::vector<double> x, y, m;
    void fit(const std::vector<double>& xs, const std::vector<double>& ys) {
        x = xs; y = ys;
        size_t n = x.size();
        m.assign(n, 0.0);
        if (n < 2) return;
        std::vector<double> d(n - 1);
        for (size_t i = 0; i + 1 < n; ++i) d[i] = (y[i + 1] - y[i]) / (x[i + 1] - x[i]);
        m[0] = d[0];
        m[n - 1] = d[n - 2];
        for (size_t i = 1; i + 1 < n; ++i) {
            if (d[i - 1] * d[i] <= 0.0) m[i] = 0.0;
            else {
                double h0 = x[i] - x[i - 1], h1 = x[i + 1] - x[i];
                double w1 = 2 * h1 + h0, w2 = h1 + 2 * h0;
                m[i] = (w1 + w2) / (w1 / d[i - 1] + w2 / d[i]);
            }
        }
    }
    // value and derivative at xq (clamped to the fitted range)
    void eval(double xq, double& v, double& dv) const {
        size_t n = x.size();
        if (n == 0) { v = 0; dv = 0; return; }
        if (n == 1) { v = y[0]; dv = 0; return; }
        if (xq <= x[0]) { v = y[0]; dv = m[0]; return; }
        if (xq >= x[n - 1]) { v = y[n - 1]; dv = m[n - 1]; return; }
        size_t lo = 0, hi = n - 1;
        while (hi - lo > 1) { size_t mid = (lo + hi) / 2; if (x[mid] <= xq) lo = mid; else hi = mid; }
        double h = x[hi] - x[lo], t = (xq - x[lo]) / h;
        double t2 = t * t, t3 = t2 * t;
        double h00 = 2 * t3 - 3 * t2 + 1, h10 = t3 - 2 * t2 + t, h01 = -2 * t3 + 3 * t2, h11 = t3 - t2;
        v = h00 * y[lo] + h10 * h * m[lo] + h01 * y[hi] + h11 * h * m[hi];
        double d00 = 6 * t2 - 6 * t, d10 = 3 * t2 - 4 * t + 1, d01 = -6 * t2 + 6 * t, d11 = 3 * t2 - 2 * t;
        dv = (d00 * y[lo] + d01 * y[hi]) / h + d10 * m[lo] + d11 * m[hi];
    }
};

// Single-producer single-consumer queue. Lock free, fixed size.
template <typename T, size_t N>
class Spsc {
public:
    bool push(const T& v) {
        size_t w = w_.load(std::memory_order_relaxed);
        size_t n = (w + 1) % N;
        if (n == r_.load(std::memory_order_acquire)) return false;
        buf_[w] = v;
        w_.store(n, std::memory_order_release);
        return true;
    }
    bool pop(T& v) {
        size_t r = r_.load(std::memory_order_relaxed);
        if (r == w_.load(std::memory_order_acquire)) return false;
        v = buf_[r];
        r_.store((r + 1) % N, std::memory_order_release);
        return true;
    }
private:
    T buf_[N];
    std::atomic<size_t> w_{0}, r_{0};
};

} // namespace canyon
