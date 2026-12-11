// CANYON - the starter reel. Eight strips of tape to play before you have
// recorded your own. Nothing here has a pitch: these are things that were
// struck, shaken, rubbed and breathed. The loops give them their notes.
//
// Every strip is one bar long at 120 BPM, cut on the grid, so a strike from
// the bottom of the fader plays a bar-long phrase in time at any tempo.
#pragma once
#include "Dsp.h"
#include "Tables.h"

namespace canyon {

namespace reel {

struct Pen {
    std::vector<float>& b;
    double fs;
    Rng rng;
    Pen(std::vector<float>& buf, double sampleRate, uint32_t seed) : b(buf), fs(sampleRate), rng(seed) {}
    // two milliseconds of leader before the grid, so nothing begins on the very edge of the strip
    int at(double sixteenths) const { return (int)std::lround((sixteenths * 0.125 + 0.002) * fs); }
    void put(int i, float v) { if (i >= 0 && i < (int)b.size()) b[(size_t)i] += v; }

    // a hard, bright tick: half a sine
    void click(int i0, double ms, float amp) {
        int len = std::max(2, (int)(ms * 0.001 * fs));
        for (int i = 0; i < len; ++i) put(i0 + i, amp * (float)std::sin(kPi * (double)i / (double)len));
    }
    // a soft blow: one full cycle of raised cosine, no top end, no DC
    void thud(int i0, double ms, float amp) {
        int len = std::max(4, (int)(ms * 0.001 * fs));
        for (int i = 0; i < len; ++i) {
            double x = (double)i / (double)len;
            put(i0 + i, amp * (float)(std::sin(kTwoPi * x) * 0.5 * (1.0 - std::cos(kTwoPi * x))));
        }
    }
    // filtered noise with a shaped life: rise, then die away
    void noise(int i0, double attackMs, double decayMs, float amp, double hpHz, double lpHz) {
        Biquad hp, lp;
        hp.setHP(std::max(hpHz, 10.0), 0.707, fs);
        lp.setLP(std::min(lpHz, fs * 0.45), 0.707, fs);
        int att = std::max(1, (int)(attackMs * 0.001 * fs));
        double dec = decayMs * 0.001 * fs;
        int len = att + (int)(dec * 7.0);
        // run the filters in before the burst so it does not start with a thump
        for (int i = 0; i < 64; ++i) lp.process(hp.process(rng.bi()));
        for (int i = 0; i < len; ++i) {
            float e = i < att ? (float)i / (float)att : (float)std::exp(-(double)(i - att) / dec);
            put(i0 + i, amp * e * lp.process(hp.process(rng.bi())));
        }
    }
};

inline void normalise(std::vector<float>& b, float peakTo) {
    double mean = 0.0;
    for (float v : b) mean += v;
    mean /= (double)std::max<size_t>(b.size(), 1);
    float pk = 0.0f;
    for (auto& v : b) { v -= (float)mean; pk = std::max(pk, std::fabs(v)); }
    if (pk > 1e-9f) for (auto& v : b) v *= peakTo / pk;
    // the two ends of the strip are always silent
    int n = (int)b.size(), f = std::min(64, n / 8);
    for (int i = 0; i < f; ++i) { float w = (float)i / (float)f; b[(size_t)i] *= w; b[(size_t)(n - 1 - i)] *= w; }
}

} // namespace reel

// Fills out with kTapeSeconds of audio at fs for the given voice.
inline void makeStarterTape(int voice, double fs, std::vector<float>& out) {
    using namespace reel;
    const int n = (int)std::lround(2.0 * fs);
    out.assign((size_t)n, 0.0f);
    Pen p(out, fs, 0xC0FFEEu + 7919u * (uint32_t)voice);
    switch (voice) {
        case GROUND: {
            // four blows on the four beats, each a different hand
            p.click(p.at(0), 1.2, 1.0f);  p.noise(p.at(0), 0.2, 7.0, 0.8f, 20.0, 400.0);                  // punch
            p.thud(p.at(4), 9.0, 1.0f);   p.noise(p.at(4), 2.0, 42.0, 0.55f, 20.0, 150.0);                // felt
            p.click(p.at(8), 0.7, 1.0f);  p.noise(p.at(8), 0.2, 5.0, 0.45f, 1500.0, 6500.0);
                                          p.noise(p.at(8), 0.3, 18.0, 0.85f, 20.0, 320.0);                // knuckle
            p.thud(p.at(12), 14.0, 0.7f); p.noise(p.at(12), 5.0, 150.0, 0.95f, 20.0, 115.0);              // boom
            break;
        }
        case KNOCK: {
            p.click(p.at(0), 0.8, 0.9f);  p.noise(p.at(0), 0.2, 9.0, 0.8f, 500.0, 1900.0);                // wood
            p.noise(p.at(4), 0.4, 20.0, 0.8f, 1400.0, 7000.0); p.noise(p.at(4), 1.0, 28.0, 0.6f, 60.0, 220.0);   // slap
            p.click(p.at(6), 0.6, 0.28f);                                                                 // ghost
            p.click(p.at(8), 0.7, 0.8f);  p.click(p.at(8) + (int)(0.016 * fs), 0.7, 0.95f);
                                          p.noise(p.at(8) + (int)(0.016 * fs), 0.2, 12.0, 0.6f, 700.0, 3000.0);  // flam
            p.thud(p.at(12), 8.0, 1.0f);  p.noise(p.at(12), 1.5, 36.0, 0.5f, 80.0, 520.0);                // mallet
            p.click(p.at(15), 0.6, 0.22f);                                                                // pickup
            break;
        }
        case SNAP: {
            for (int k = 0; k < 3; ++k) p.noise(p.at(0) + (int)(0.0095 * k * fs), 0.2, 5.5, 0.8f, 900.0, 7000.0);
            p.noise(p.at(0) + (int)(0.028 * fs), 0.5, 95.0, 0.55f, 800.0, 6000.0);                        // clap
            p.click(p.at(4), 0.8, 0.8f);  p.noise(p.at(4), 0.3, 120.0, 0.8f, 280.0, 9000.0);              // wire
            p.click(p.at(8), 0.6, 1.0f);  p.noise(p.at(8), 0.2, 13.0, 0.7f, 1700.0, 3400.0);              // rim
            p.noise(p.at(12), 26.0, 190.0, 0.7f, 2000.0, 11000.0);                                         // brush
            p.noise(p.at(14), 0.3, 30.0, 0.3f, 1200.0, 6000.0);                                            // drag
            break;
        }
        case DUST: {
            const double dec[8] = {16.0, 28.0, 11.0, 70.0, 19.0, 26.0, 11.0, 150.0};
            const float amp[8] = {0.9f, 0.6f, 0.75f, 0.8f, 0.9f, 0.55f, 0.7f, 0.85f};
            const double hp[8] = {6500.0, 5200.0, 8000.0, 4800.0, 6800.0, 5600.0, 8500.0, 4200.0};
            for (int k = 0; k < 8; ++k) p.noise(p.at(2.0 * k), 0.3, dec[k], amp[k], hp[k], 16000.0);
            p.noise(p.at(3), 0.3, 8.0, 0.25f, 7000.0, 16000.0);
            p.noise(p.at(11), 0.3, 8.0, 0.3f, 7000.0, 16000.0);
            break;
        }
        case DEEP: {
            p.click(p.at(0), 1.0, 0.5f);  p.noise(p.at(0), 0.4, 38.0, 0.9f, 30.0, 1500.0);                // pluck
            p.noise(p.at(4), 1.5, 85.0, 0.9f, 30.0, 520.0);                                               // thumb
            p.noise(p.at(8), 30.0, 230.0, 0.8f, 30.0, 420.0);                                             // bow
            p.click(p.at(12), 0.9, 0.4f); p.noise(p.at(12), 0.4, 30.0, 0.8f, 30.0, 1100.0);
            p.noise(p.at(14), 0.4, 46.0, 0.7f, 30.0, 800.0);                                              // two-step
            break;
        }
        case BED: {
            // one long breath that opens and closes
            Svf lp;
            Biquad hp;
            hp.setHP(90.0, 0.707, fs);
            OnePole tilt;
            tilt.setCutoff(1800.0f, (float)fs);
            for (int i = 0; i < n; ++i) {
                double x = (double)i / (double)n;
                double env = std::pow(std::sin(kPi * std::min(1.0, x / 0.92)), 1.5);
                double cut = 500.0 * std::pow(9.0, 0.5 - 0.5 * std::cos(kTwoPi * (x * 0.85 + 0.05)));
                if ((i & 15) == 0) lp.set(cut, 0.6, fs);
                float w = p.rng.bi();
                float v = tilt.lp(w) * 1.6f + 0.25f * w;
                out[(size_t)i] = (float)env * lp.lowpass(hp.process(v));
            }
            break;
        }
        case LINE: {
            // eight plucks, no two alike, and one bowed
            const double dec[8] = {9.0, 22.0, 6.0, 40.0, 12.0, 18.0, 7.0, 0.0};
            const float amp[8] = {0.9f, 0.7f, 0.8f, 0.75f, 0.9f, 0.6f, 0.75f, 0.0f};
            const double lpf[8] = {7000.0, 2500.0, 9000.0, 1600.0, 5000.0, 3200.0, 8000.0, 0.0};
            for (int k = 0; k < 7; ++k) {
                p.click(p.at(2.0 * k), 0.5, 0.6f * amp[k]);
                p.noise(p.at(2.0 * k), 0.2, dec[k], amp[k], 250.0, lpf[k]);
            }
            p.noise(p.at(14), 45.0, 60.0, 0.55f, 300.0, 2600.0);
            break;
        }
        case HAZE: {
            // grains of grit and a little air behind them
            p.noise(0, 500.0, 260.0, 0.07f, 2500.0, 12000.0);
            for (int k = 0; k < 46; ++k) {
                int i0 = (int)(p.rng.uni() * 0.97f * (float)n);
                float a = 0.25f + 0.75f * p.rng.uni() * p.rng.uni();
                if (k % 3 == 0) p.click(i0, 0.25 + 0.5 * p.rng.uni(), a);
                else p.noise(i0, 0.2, 1.5 + 9.0 * p.rng.uni(), a, 1800.0 + 5000.0 * p.rng.uni(), 15000.0);
            }
            break;
        }
        default: break;
    }
    reel::normalise(out, 0.6f);
}

} // namespace canyon
