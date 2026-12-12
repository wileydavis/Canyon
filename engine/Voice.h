// CANYON - the bodies. A note is an echo too fast to count: struck things
// ring in a handful of modes, sung things are tape loops running at pitch.
// One VoiceDsp per lane; the same class is used offline to level a new take.
#pragma once
#include "Blocks.h"
#include "Tables.h"

namespace canyon {

// A long ring spreads the same blow over more time. Without this RING would
// be a volume knob for anything that sustains.
inline float ringGain(float t60) { return std::pow(0.3f / std::max(t60, 0.3f), 0.35f); }

// Fold a frequency by octaves into [lo, 2 lo).
inline float foldInto(float f, float lo) {
    if (!(f > 0.0f)) return lo;
    while (f < lo) f *= 2.0f;
    while (f >= 2.0f * lo) f *= 0.5f;
    return f;
}

// ----------------------------------------------------------------------------
// Modes: each one a point going round a circle and slowly falling inward.
// Turning the circle faster or slower never changes how far out the point is,
// so a kick can be swept three octaves in fifteen milliseconds without a click.
// ----------------------------------------------------------------------------
class ModalBody {
public:
    static constexpr int kMax = 14;
    void prepare(double fs) { fs_ = fs; in_ = (float)(600.0 / fs); reset(); }
    void reset() { for (auto& m : m_) { m.re = m.im = 0.0f; } dampLeft_ = 0; }
    void setCount(int n) { n_ = std::clamp(n, 0, kMax); }
    void setMode(int i, float f, float amp, float t60, float pan) {
        Mode& m = m_[i];
        m.f = f;
        m.r = (float)std::exp(-6.9078 / ((double)std::max(t60, 0.0008f) * fs_));
        const float g = amp * ringGain(t60);
        const float ang = (clampf(pan, -1.0f, 1.0f) * 0.5f + 0.5f) * (float)(kPi * 0.5);
        m.gL = g * std::cos(ang) * 1.414f;
        m.gR = g * std::sin(ang) * 1.414f;
    }
    void retune(float mul) {
        for (int i = 0; i < n_; ++i) {
            Mode& m = m_[i];
            const double w = kTwoPi * clampd((double)m.f * (double)mul, 10.0, fs_ * 0.45) / fs_;
            m.c = (float)std::cos(w);
            m.s = (float)std::sin(w);
        }
    }
    // Lay a hand on it: the ring is gone in about three milliseconds.
    void damp(int samples) { dampLeft_ = samples; }
    inline void process(float x, float& L, float& R) {
        float l = 0.0f, r = 0.0f;
        float k = 1.0f;
        if (dampLeft_ > 0) { --dampLeft_; k = 0.965f; }
        x *= in_;
        for (int i = 0; i < n_; ++i) {
            Mode& m = m_[i];
            const float re = (m.re * m.c - m.im * m.s) * m.r * k + x;
            const float im = (m.re * m.s + m.im * m.c) * m.r * k;
            m.re = re + 1e-20f;
            m.im = im;
            l += im * m.gL;
            r += im * m.gR;
        }
        L = l; R = r;
    }

private:
    struct Mode { float re = 0, im = 0, c = 1, s = 0, r = 0.99f, gL = 0, gR = 0, f = 100; };
    Mode m_[kMax];
    int n_ = 0, dampLeft_ = 0;
    double fs_ = 48000.0;
    float in_ = 0.0125f;
};

// ----------------------------------------------------------------------------
// A loop at pitch rate: the echo loop again, a few milliseconds long. Every
// trip loses a little top, so it has twenty harmonics when struck and fewer as
// it dies, which gives LIGHT and PRESENCE something to close on.
// ----------------------------------------------------------------------------
class Comb {
public:
    void prepare(double fs, float minHz) {
        fs_ = fs;
        minHz_ = minHz;
        int sz = nextPow2((int)(fs / minHz) + 16);
        buf_.assign((size_t)sz, 0.0f);
        mask_ = sz - 1;
        w_ = 0; lp_ = 0.0f;
    }
    void reset() { std::fill(buf_.begin(), buf_.end(), 0.0f); lp_ = 0.0f; }
    void tune(float f, float t60, float dampHz) {
        f = clampf(f, minHz_, (float)(fs_ * 0.2));
        a_ = 1.0f - (float)std::exp(-kTwoPi * (double)dampHz / fs_);
        const double w = kTwoPi * (double)f / fs_, b = 1.0 - (double)a_;
        // the damping filter is late by a little at the fundamental: shorten the loop to stay in tune
        const double lag = std::atan2(b * std::sin(w), 1.0 - b * std::cos(w)) / w;
        const double mag = (double)a_ / std::sqrt(1.0 - 2.0 * b * std::cos(w) + b * b);
        delay_ = std::max(2.0, fs_ / (double)f - lag);
        const double G = std::pow(10.0, -3.0 / ((double)f * (double)std::max(t60, 0.01f)));
        g_ = (float)std::min(G / mag, 0.99995);
        inScale_ = (float)std::pow(1.0 - G * G, 0.35);
    }
    inline float tick(float x, float invMul) {
        double d = delay_ * (double)invMul;
        if (d < 2.0) d = 2.0;
        if (d > (double)(mask_ - 4)) d = (double)(mask_ - 4);
        double rp = (double)w_ - d;
        if (rp < 0.0) rp += (double)(mask_ + 1);
        const int i = (int)rp;
        const float t = (float)(rp - (double)i);
        const float a = buf_[(size_t)(i & mask_)], b = buf_[(size_t)((i + 1) & mask_)];
        const float r = a + (b - a) * t;
        lp_ += a_ * (r - lp_);
        buf_[(size_t)w_] = x * inScale_ + g_ * lp_ + 1e-20f;
        w_ = (w_ + 1) & mask_;
        return r;
    }

private:
    std::vector<float> buf_;
    int mask_ = 0, w_ = 0;
    double fs_ = 48000.0, delay_ = 100.0;
    float minHz_ = 40.0f, a_ = 0.3f, g_ = 0.9f, lp_ = 0.0f, inScale_ = 0.3f;
};

// What the engine tells a body, at control rate.
struct VoiceTune {
    float sub = 48.0f;            // the root, any octave (Hz)
    const Chord* chord = nullptr;
    float t60 = 1.0f;             // from RING and MEMORY
    float mul = 1.0f;             // common pitch multiplier: wow and flutter
    float beatHz = 0.0f;          // tension: partner tones lean apart by this much
    float slotRelax = 0.0f;       // 0..1: the lows are silent, this voice may reach down
    bool choked = false;          // CHOKE lays a hand on every body
    float body = 1.0f;            // how much of the body is heard: 1 all of it; 0 none, the tape and its echo alone (the bottom of RING)
};

class VoiceDsp {
public:
    void prepare(double fs, int voice) {
        fs_ = fs;
        v_ = voice;
        def_ = &voiceDef(voice);
        modal_.prepare(fs);
        // (every voice may be given a string: GROUND's goes down to 43 Hz)
        for (auto& c : comb_) c.prepare(fs, 28.0f);
        alt_ = want_ = BODY_OWN; swap_ = 1.0f;
        tapBuf_.assign(4096, 0.0f);
        tapW_ = 0;
        dryHp_.setHP(def_->dryHP, 0.707, fs);
        dryGain_ = dbToLin(def_->dryDb);
        // How loud the tape is once its body is out (the bottom of RING), set so that a voice recorded onto the strip
        // is about as loud without the body as with it. (Measured with a voice-like take; each voice's band differs.)
        static const float rawDb[kVoices] = {-3.5f, -5.5f, 1.0f, -9.0f, 0.0f, 3.0f, 1.5f, 7.0f};
        rawGain_ = dbToLin(rawDb[std::clamp(voice, 0, kVoices - 1)]);
        relax_ = -1.0f;
        setSlots(0.0f);
        const float ang = (def_->pan * 0.5f + 0.5f) * (float)(kPi * 0.5);
        panL_ = std::cos(ang) * 1.414f;
        panR_ = std::sin(ang) * 1.414f;
        routeCoef_ = 1.0f - std::exp(-1.0f / (0.004f * (float)fs));
        for (int k = 0; k < 4; ++k) { route_[k] = k == 0 ? 1.0f : 0.0f; lineTone_[k] = 1.0f; }
        active_ = 0; lineStep_ = 0;
        oct_ = 0.0f; useFifth_ = false; tone_ = 1.0f; inv_ = false;
        f0_ = def_->lo * 1.2f;
        reset();
    }
    void reset() {
        modal_.reset();
        for (auto& c : comb_) c.reset();
        std::fill(tapBuf_.begin(), tapBuf_.end(), 0.0f);
        dryHp_.reset();
        for (auto& b : slot_) b.reset();
    }

    // A strike settles which octave the body sits in and which tone it takes.
    // rung: the level of the bar the strike lands on (0 is the cycle's one).
    void strike(const VoiceTune& t, int rung) {
        switch (v_) {
            case GROUND: {
                // root or fifth, whichever lands between 43 and 64 Hz
                const float r = foldInto(t.sub, 43.0f), f = foldInto(t.sub * 1.5f, 43.0f);
                const float cur = useFifth_ ? f : r;
                if (cur > 66.5f) {
                    if (r <= 64.0f) useFifth_ = false;
                    else if (f <= 64.0f) useFifth_ = true;
                    else useFifth_ = std::fabs(std::log2(f / 53.0f)) < std::fabs(std::log2(r / 53.0f));
                }
                break;
            }
            case KNOCK: tone_ = rung <= 4 ? 1.0f : 1.5f; break;
            case DEEP: tone_ = rung >= 6 ? 1.5f : 1.0f; break;
            case BED: inv_ = rung == 2 || rung == 4 || rung >= 6; break;
            case LINE: {
                // strong beats take the root, weaker ones climb the chord
                static const int start[kLevels] = {0, 0, 0, 0, 2, 1, 3, 2};
                active_ = (active_ + 1) & 3;
                lineStep_ = start[std::clamp(rung, 0, kLevels - 1)];
                lineTone_[active_] = arp(t, lineStep_);
                break;
            }
            default: break;
        }
        tune(t);
    }
    // LINE: each echo takes the next tone up.
    void echoStep(const VoiceTune& t) {
        if (v_ != LINE || alt_ != BODY_OWN) return;
        active_ = (active_ + 1) & 3;
        lineTone_[active_] = arp(t, ++lineStep_);
        tune(t);
    }

    // Which body the tape plays into (BodyAlt). The one ringing now fades out over a few milliseconds and the new
    // one comes in silent, so nothing clicks.
    void setBody(int alt) { want_ = std::clamp(alt, 0, kBodyAlts - 1); }
    int body() const { return want_; }

    void tune(const VoiceTune& t) {
        last_ = t; haveLast_ = true;
        const float t60 = t.choked ? std::min(t.t60, 0.06f) : t.t60;
        bodyWant_ = alt_ == BODY_TAPE ? 0.0f : t.body;
        const float w = def_->width;
        static const Chord bare = {2, {1.0f, 1.5f, 2.0f, 3.0f}, "bare fifths"};
        const Chord& ch = t.chord ? *t.chord : bare;
        invMul_ = 1.0f / t.mul;
        if (alt_ != BODY_OWN) {
            tuneOther(t, t60, ch);
            if (std::fabs(t.slotRelax - relax_) > 0.02f) setSlots(t.slotRelax);
            return;
        }
        switch (v_) {
            case GROUND: {
                f0_ = foldInto(useFifth_ ? t.sub * 1.5f : t.sub, 43.0f);
                modal_.setCount(2);
                modal_.setMode(0, f0_, 1.0f, t60, 0.0f);
                modal_.setMode(1, f0_ * 2.0f, 0.316f, t60 * 0.5f, 0.0f);
                break;
            }
            case KNOCK: {
                f0_ = foldInto(t.sub * tone_, def_->lo);
                static const float ratio[5] = {1.0f, 1.593f, 2.136f, 2.296f, 2.653f};
                static const float amp[5] = {1.0f, 0.5f, 0.316f, 0.25f, 0.2f};
                modal_.setCount(5);
                for (int i = 0; i < 5; ++i) modal_.setMode(i, f0_ * ratio[i], amp[i], i == 0 ? t60 : t60 * 0.4f, (i & 1) ? w : -w);
                break;
            }
            case SNAP: {
                // two shells, and four wide formants that turn any burst into a crack
                f0_ = foldInto(t.sub * 1.5f, def_->lo);
                static const float fm[4] = {1100.0f, 1800.0f, 2900.0f, 4600.0f};
                static const float fa[4] = {5.0f, 4.5f, 4.0f, 3.5f};
                modal_.setCount(6);
                modal_.setMode(0, f0_, 0.5f, t60, -0.3f * w);
                modal_.setMode(1, f0_ * 1.593f, 0.5f, t60 * 0.8f, 0.3f * w);
                const float stretch = clampf(t60 / 0.1f, 0.6f, 3.0f);
                for (int i = 0; i < 4; ++i)
                    modal_.setMode(2 + i, fm[i], fa[i], 6.91f * 4.0f / ((float)kPi * fm[i]) * stretch, (i & 1) ? w : -w);
                break;
            }
            case DUST: {
                // a metal cluster: six partials, each a pair a hair apart, so it shimmers
                f0_ = def_->lo;
                static const float ratio[6] = {1.0f, 1.48f, 1.80f, 2.14f, 2.55f, 2.63f};
                modal_.setCount(12);
                for (int i = 0; i < 6; ++i) {
                    modal_.setMode(2 * i, f0_ * ratio[i], 1.0f, t60, -w);
                    modal_.setMode(2 * i + 1, f0_ * ratio[i] * 1.007f, 1.0f, t60 * 0.9f, w);
                }
                break;
            }
            case HAZE: {
                // glass: each chord tone twice, left and right a cent apart, with a bar's partial above
                holdOctave(t.sub);
                f0_ = t.sub * oct_;
                const int n = std::min(ch.n == 2 ? 3 : ch.n, 4);
                modal_.setCount(n * 3);
                for (int i = 0; i < n; ++i) {
                    float f = f0_ * (ch.n == 2 ? bare.r[i] : ch.r[i]);
                    while (f > 2600.0f) f *= 0.5f;
                    const float lean = 0.000578f + 0.5f * t.beatHz / f;
                    const float tilt = std::min(1.0f, 1500.0f / f);
                    modal_.setMode(3 * i, f * (1.0f - lean), 0.7f * tilt, t60, -w);
                    modal_.setMode(3 * i + 1, f * (1.0f + lean), 0.7f * tilt, t60, w);
                    modal_.setMode(3 * i + 2, f * 2.76f, 0.125f * tilt, t60 * 0.5f, (i & 1) ? 0.3f * w : -0.3f * w);
                }
                break;
            }
            case DEEP: {
                holdOctave(t.sub);
                f0_ = foldInto(t.sub * oct_ * tone_, def_->lo);
                comb_[0].tune(f0_, t60, 560.0f);
                break;
            }
            case BED: {
                // root and fifth low, the seventh above them, the colour an octave up: nothing muddy below 250 Hz
                holdOctave(t.sub);
                const float R = t.sub * oct_;
                f0_ = R;
                float tones[4] = {R, inv_ ? R * 0.75f : R * 1.5f, ch.n == 4 ? R * ch.r[3] : R * 2.0f,
                                  ch.n >= 3 ? R * 2.0f * ch.r[1] : R * 3.0f};
                static const float cents[4] = {0.0f, 1.5f, -2.0f, 2.5f};
                static const float tl[4] = {1.0f, 0.9f, 0.8f, 0.7f};
                for (int k = 0; k < 4; ++k) {
                    float f = tones[k] * std::pow(2.0f, cents[k] / 1200.0f) + ((k & 1) ? 0.5f : -0.5f) * t.beatHz;
                    comb_[k].tune(f, t60 * tl[k], 4500.0f);
                }
                break;
            }
            case LINE: {
                holdOctave(t.sub);
                f0_ = t.sub * oct_;
                for (int k = 0; k < 4; ++k) comb_[k].tune(f0_ * lineTone_[k], t60, 4200.0f);
                break;
            }
            default: break;
        }
        if (def_->kind == BODY_MODAL) modal_.retune(t.mul * sweep_);
        if (std::fabs(t.slotRelax - relax_) > 0.02f) setSlots(t.slotRelax);
    }

    // The bodies any voice may take, in the voice's own register.
    void tuneOther(const VoiceTune& t, float t60, const Chord& ch) {
        const float w = def_->width;
        holdOctave(t.sub);
        f0_ = t.sub * oct_;
        // (each body's level on each voice, so that a body changed is not a volume changed: dB, measured with the
        // starter tapes against the voice's own body, `tools/bodies.sh`)
        static const float trimDb[kVoices][kBodyAlts] = {
            //  own   bell    string  metal   wood    tape
            {0.0f,  0.3f,   8.6f,   0.0f,   6.0f,  10.1f},    // GROUND
            {0.0f,  0.3f,   2.1f,  -1.1f,   3.3f,   8.9f},    // KNOCK
            {0.0f,  6.9f,  -0.2f,   2.7f,   7.0f,   1.0f},    // SNAP
            {0.0f,  7.1f,   3.8f,   2.9f,   7.3f,   7.6f},    // DUST
            {0.0f,-11.4f,  -5.1f, -13.3f,  -2.6f,   1.0f},    // DEEP
            {0.0f, -2.7f,   3.4f,  -9.9f,   1.9f,   1.4f},    // BED
            {0.0f, -4.8f,  -4.2f, -12.2f,  -1.9f,  -2.1f},    // LINE
            {0.0f,  2.1f,  18.4f,  -2.9f,   8.1f,   1.6f}};   // HAZE
        otherGain_ = dbToLin(trimDb[std::clamp(v_, 0, kVoices - 1)][alt_]);
        switch (alt_) {
            case BODY_BELL: {
                // each chord tone, and a bell's minor-third-and-octave partial above it
                const int n = std::min(ch.n == 2 ? 3 : ch.n, 4);
                modal_.setCount(n * 2);
                for (int i = 0; i < n; ++i) {
                    const float f = f0_ * ch.r[i];
                    const float tilt = std::min(1.0f, 900.0f / f);
                    modal_.setMode(2 * i, f, 0.8f * (1.0f - 0.12f * (float)i), t60, (i & 1) ? w : -w);
                    modal_.setMode(2 * i + 1, f * 2.4f, 0.3f * tilt, t60 * 0.45f, (i & 1) ? -w : w);
                }
                modal_.retune(t.mul * sweep_);
                break;
            }
            case BODY_STRING: {
                // dark in the lows, bright in the highs, as a string is
                const float damp = clampf(f0_ * 14.0f, 500.0f, 6500.0f);
                comb_[0].tune(f0_, t60, damp);
                comb_[1].tune(f0_ * 1.5f, t60 * 0.8f, damp);
                break;
            }
            case BODY_METAL: {
                // not on the chord: its lowest partial on the root, the rest wherever metal puts them
                const float m = f0_ < 110.0f ? f0_ * 4.0f : f0_ < 220.0f ? f0_ * 2.0f : f0_;
                static const float ratio[6] = {1.0f, 1.483f, 1.932f, 2.546f, 2.954f, 3.607f};
                static const float amp[6] = {1.0f, 0.8f, 0.7f, 0.55f, 0.45f, 0.35f};
                modal_.setCount(12);
                for (int i = 0; i < 6; ++i) {
                    const float ti = t60 * (1.0f - 0.11f * (float)i);
                    modal_.setMode(2 * i, m * ratio[i], amp[i], ti, -w);
                    modal_.setMode(2 * i + 1, m * ratio[i] * 1.0045f, amp[i], ti * 0.92f, w);
                }
                modal_.retune(t.mul * sweep_);
                break;
            }
            case BODY_WOOD: {
                // a bar's modes (1, 3.9, 9.2), damped: RING sets how hard, from a skin's thud to a log's knock
                const float tw = clampf(0.04f + 0.18f * t60, 0.04f, 0.45f);
                modal_.setCount(4);
                modal_.setMode(0, f0_, 1.0f, tw, -0.3f * w);
                modal_.setMode(1, f0_ * 3.93f, 0.45f, tw * 0.45f, 0.3f * w);
                modal_.setMode(2, f0_ * 9.2f, 0.18f, tw * 0.25f, -0.3f * w);
                modal_.setMode(3, f0_ * 1.007f, 0.5f, tw * 0.8f, 0.3f * w);
                modal_.retune(t.mul * sweep_);
                break;
            }
            default: modal_.setCount(0); break;      // TAPE
        }
    }
    // GROUND: the pitch sweep of a strike, applied on top of the tuning, at audio rate.
    void sweep(float mul, float commonMul) { sweep_ = mul; if (alt_ == BODY_OWN ? def_->kind == BODY_MODAL : (alt_ != BODY_STRING && alt_ != BODY_TAPE)) modal_.retune(commonMul * mul); }
    void damp(int samples) { modal_.damp(samples); }
    float fundamental() const { return f0_; }
    // Offline levelling measures what goes into the drive stages, so a take is always driven the same amount.
    void setMeasuring(bool m) { measuring_ = m; }

    // x: what reaches the body (strike and echoes). echoOnly: for the kick, whose
    // echoes are its click and never its sub; they join the raw tape, not the body.
    inline void process(float x, float echoOnly, float& L, float& R) {
        // another body asked for: the one ringing fades out, the change is made, the new one comes in
        if (want_ != alt_) {
            swap_ -= 1.0f / (0.006f * (float)fs_);
            if (swap_ <= 0.0f) {
                swap_ = 0.0f;
                alt_ = want_;
                modal_.reset();
                for (auto& c : comb_) c.reset();
                if (haveLast_) tune(last_);
            }
        } else if (swap_ < 1.0f) swap_ = std::min(1.0f, swap_ + 1.0f / (0.004f * (float)fs_));
        float e = x;
        if (v_ == SNAP || v_ == BED) {
            tapBuf_[(size_t)tapW_] = x;
            if (v_ == SNAP && alt_ == BODY_OWN) e = x + 0.8f * tap(0.009f) + 0.6f * tap(0.019f);   // three heads: a flam from any take
        }
        float bl = 0.0f, br = 0.0f;
        if (alt_ != BODY_OWN) {
            if (alt_ == BODY_STRING) {
                const float a = comb_[0].tick(e, invMul_), b = comb_[1].tick(e, invMul_) * 0.55f;
                const float p = def_->width;
                bl = (a * (1.0f + p) + b * (1.0f - p)) * otherGain_;
                br = (a * (1.0f - p) + b * (1.0f + p)) * otherGain_;
            } else if (alt_ != BODY_TAPE) {
                modal_.process(e, bl, br);
                bl *= otherGain_; br *= otherGain_;
            }
        } else if (def_->kind == BODY_MODAL) {
            modal_.process(e, bl, br);
        } else if (v_ == BED) {
            // strummed: each tone hears the blow fifteen milliseconds after the one below
            static const float lv[4] = {1.0f, 0.71f, 0.5f, 0.63f};
            static const float pn[4] = {-0.5f, 0.5f, -0.2f, 0.25f};
            for (int k = 0; k < 4; ++k) {
                const float o = comb_[k].tick(k == 0 ? x : tap(0.015f * (float)k), invMul_) * lv[k];
                const float p = pn[k] * def_->width * 2.0f;
                bl += o * (1.0f - p); br += o * (1.0f + p);
            }
        } else if (v_ == LINE) {
            for (int k = 0; k < 4; ++k) {
                route_[k] += routeCoef_ * ((k == active_ ? 1.0f : 0.0f) - route_[k]);
                const float o = comb_[k].tick(e * route_[k], invMul_);
                const float p = ((k & 1) ? 1.0f : -1.0f) * def_->width;
                bl += o * (1.0f - p); br += o * (1.0f + p);
            }
        } else {
            bl = br = comb_[0].tick(e, invMul_);
        }
        if (v_ == SNAP || v_ == BED) tapW_ = (tapW_ + 1) & 4095;
        // The raw tape beside the body. As the body is taken out (the bottom of RING) the tape comes up to stand in
        // its place and is let through whole, without the thinning it has when it only rides beside a body.
        bodyNow_ += 0.002f * (bodyWant_ - bodyNow_);
        const float out = 1.0f - bodyNow_;
        const float in = e + echoOnly, thin = dryHp_.process(in);
        const float d = (thin + (in - thin) * out) * (dryGain_ + (rawGain_ - dryGain_) * out) * (alt_ == BODY_TAPE ? otherGain_ : 1.0f);
        float l = bl * bodyNow_ * swap_ + d, r = br * bodyNow_ * swap_ + d;
        if (v_ == GROUND && !measuring_) {
            // the kick is driven after its body, lopsided, so it has a flat top and harmonics a small speaker can find
            const float m = 0.5f * (l + r);
            l = r = (std::tanh(4.0f * m + 0.25f) - 0.24492f) * 0.5f;
        } else if (v_ == DEEP && !measuring_) {
            l = r = std::tanh(1.5f * l) * (1.0f / 1.5f);
        }
        l = slot_[1].process(slot_[0].process(l));
        r = slot_[3].process(slot_[2].process(r));
        L = l * panL_;
        R = r * panR_;
    }

private:
    inline float tap(float seconds) const { return tapBuf_[(size_t)((tapW_ - (int)(seconds * (float)fs_)) & 4095)]; }
    // keep the octave the body is in unless the root has left the window by a clear margin
    void holdOctave(float sub) {
        const float lo = def_->lo;
        const float f = sub * oct_;
        if (!(oct_ > 0.0f) || f < lo / 1.06f || f >= 2.0f * lo * 1.06f) oct_ = foldInto(sub, lo) / sub;
    }
    float arp(const VoiceTune& t, int k) const {
        static const Chord bare = {2, {1.0f, 1.5f, 2.0f, 3.0f}, "bare fifths"};
        const Chord& ch = t.chord ? *t.chord : bare;
        const int n = ch.n, idx = ((k % (2 * n)) + 2 * n) % (2 * n);
        return ch.r[idx % n] * (idx >= n ? 2.0f : 1.0f);
    }
    void setSlots(float relax) {
        relax_ = relax;
        // when the kick and bass are silent the other voices may come down an octave
        const float hp = (v_ == GROUND || v_ == DEEP || v_ == DUST) ? def_->slotHP : def_->slotHP * (1.0f - 0.5f * relax);
        slot_[0].setHP(hp, 0.707, fs_); slot_[2].setHP(hp, 0.707, fs_);
        slot_[1].setLP(def_->slotLP, 0.707, fs_); slot_[3].setLP(def_->slotLP, 0.707, fs_);
    }

    double fs_ = 48000.0;
    int v_ = 0;
    const VoiceDef* def_ = nullptr;
    ModalBody modal_;
    Comb comb_[4];
    std::vector<float> tapBuf_;
    int tapW_ = 0;
    Biquad dryHp_, slot_[4];
    float dryGain_ = 0.3f, panL_ = 1.0f, panR_ = 1.0f, relax_ = -1.0f;
    float bodyWant_ = 1.0f, bodyNow_ = 1.0f, rawGain_ = 1.0f;     // the body's share; how loud the tape is with the body out
    float route_[4] = {1, 0, 0, 0}, routeCoef_ = 0.01f, lineTone_[4] = {1, 1, 1, 1};
    int active_ = 0, lineStep_ = 0;
    float oct_ = 0.0f, tone_ = 1.0f, f0_ = 100.0f, invMul_ = 1.0f, sweep_ = 1.0f;
    bool useFifth_ = false, inv_ = false, measuring_ = false;
    int alt_ = BODY_OWN, want_ = BODY_OWN;      // the body now; the one asked for
    float swap_ = 1.0f, otherGain_ = 1.0f;      // the body's share while changing over; a chosen body's level
    VoiceTune last_;
    bool haveLast_ = false;
};

} // namespace canyon
