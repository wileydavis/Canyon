// CANYON - the loops and the desk. An echo is a tape loop slow enough to
// count, a room is many at once. Header only.
#pragma once
#include "Dsp.h"

namespace canyon {

inline int nextPow2(int v) { int p = 1; while (p < v) p <<= 1; return p; }

// ----------------------------------------------------------------------------
// Echo: one tape loop. TIME is its length, RETURN how much comes back round.
// Changing the length changes the tape speed, so the repeats swoop in pitch.
// What comes back is levelled, not clipped: a loop asked to do more than hold
// holds, and only HEAT makes it dirty.
// ----------------------------------------------------------------------------
class EchoLoop {
public:
    void prepare(double fs, double maxSeconds, float hpHz) {
        fs_ = (float)fs;
        size_ = nextPow2((int)(maxSeconds * fs) + 64);
        mask_ = size_ - 1;
        buf_.assign((size_t)size_, 0.0f);
        hp_.setCutoff(hpHz, fs_);
        lp_.setCutoff(6000.0f, fs_);
        stage_.g = 2.5f;                      // about 8 dB of pre-emphasis above 3.5 kHz
        stage_.prepare(fs_, 3500.0f);
        d_ = dTarget_ = 0.375 * fs;
        slewCoef_ = 1.0 / (0.09 * fs);
        envCoef_ = 1.0f - std::exp(-1.0f / (0.06f * fs_));
    }
    // g: what comes back each trip. inScale: how much of the new sound gets on.
    void set(double delaySamples, float g, float lpHz, float drive, float inScale) {
        dTarget_ = clampd(delaySamples, 12.0, (double)(size_ - 64));
        g_ = g;
        inScale_ = inScale;
        lp_.setCutoff(lpHz, fs_);
        stage_.setDrive(drive);
    }
    void snapDelay() { d_ = dTarget_; }
    double delayNow() const { return d_; }
    float g() const { return g_; }
    void killRegen() { fbKill_ = 0.0f; }   // lifters: nothing gets back onto the loop
    void restoreRegen() { fbKill_ = 1.0f; }
    void clear() { std::fill(buf_.begin(), buf_.end(), 0.0f); env_ = 0.0f; }

    // in is what the record head hears. Returns what the play head reads.
    inline float process(float in, float wowMul) {
        double step = (dTarget_ - d_) * slewCoef_;
        // a motor cannot change speed instantly; this also bounds the swoop
        if (step > 0.7) step = 0.7;
        if (step < -0.7) step = -0.7;
        d_ += step;
        double dm = d_ * (double)wowMul;
        if (dm < 8.0) dm = 8.0;
        if (dm > (double)(size_ - 8)) dm = (double)(size_ - 8);
        double rp = (double)w_ - dm;
        if (rp < 0.0) rp += (double)size_;
        int i = (int)rp;
        float t = (float)(rp - (double)i);
        float r = hermite(buf_[(size_t)((i - 1) & mask_)], buf_[(size_t)(i & mask_)],
                          buf_[(size_t)((i + 1) & mask_)], buf_[(size_t)((i + 2) & mask_)], t);
        r = hp_.hp(r);
        r = lp_.lp(r);
        env_ += envCoef_ * (r * r - env_);
        const float lvl = std::sqrt(env_);
        const float lev = lvl > kHold ? kHold / lvl : 1.0f;
        buf_[(size_t)w_] = stage_.process(in * inScale_ + g_ * lev * fbKill_ * r) + 1e-20f;
        w_ = (w_ + 1) & mask_;
        return r;
    }
    // Another play head, further round or nearer: frac of the loop length. Raw tape.
    inline float head(float frac) const {
        double dm = d_ * (double)frac;
        if (dm < 2.0) dm = 2.0;
        if (dm > (double)(size_ - 4)) dm = (double)(size_ - 4);
        double rp = (double)w_ - dm;
        if (rp < 0.0) rp += (double)size_;
        int i = (int)rp;
        float t = (float)(rp - (double)i);
        float a = buf_[(size_t)(i & mask_)], b = buf_[(size_t)((i + 1) & mask_)];
        return a + (b - a) * t;
    }

private:
    static constexpr float kHold = 0.2f;   // level a holding loop settles at
    std::vector<float> buf_;
    int size_ = 0, mask_ = 0, w_ = 0;
    float fs_ = 48000.0f, g_ = 0.0f, inScale_ = 1.0f, fbKill_ = 1.0f, env_ = 0.0f, envCoef_ = 0.001f;
    double d_ = 4800.0, dTarget_ = 4800.0, slewCoef_ = 0.0002;
    OnePole hp_, lp_;
    TapeStage stage_;
};

// ----------------------------------------------------------------------------
// The gate on PRESENCE. Tape pressed harder against the head is louder and
// brighter. Every strike and every echo presses it by its own level, and then
// it relaxes to where PRESENCE holds it: an octave of top for every 6 dB.
// ----------------------------------------------------------------------------
struct Lpg {
    Svf l, r;
    double fs = 48000.0;
    float envF = 0.0f, envS = 0.0f, peak = 1e-3f;
    float atk = 0.01f, decF = 0.001f, decS = 0.0001f, peakDec = 1.0f;
    void prepare(double sampleRate) {
        fs = sampleRate;
        atk = 1.0f - std::exp(-1.0f / (0.002f * (float)fs));
        decF = 1.0f - std::exp(-1.0f / (0.020f * (float)fs));
        decS = 1.0f - std::exp(-1.0f / (0.250f * (float)fs));
        peakDec = std::exp(-1.0f / (6.0f * (float)fs));
        l.set(18000.0, 0.6, fs); r.set(18000.0, 0.6, fs);
    }
    inline void drive(float x) {
        const float a = std::fabs(x);
        envF += (a > envF ? atk : decF) * (a - envF);
        envS += (a > envS ? atk : decS) * (a - envS);
        peak = a > peak ? a : std::max(peak * peakDec, 1e-3f);
    }
    // every few samples. extraOct: a hard touch presses harder still.
    void update(float restHz, float extraOct) {
        const float env = 0.7f * envF + 0.3f * envS;
        const float open = std::max(0.0f, 5.0f + linToDb(env / peak + 1e-6f) / 6.0f) + extraOct;
        const float fc = std::min(restHz * std::pow(2.0f, open), 18000.0f);
        l.set(fc, 0.6, fs); r.set(fc, 0.6, fs);
    }
    inline void process(float& L, float& R) { L = l.lowpass(L); R = r.lowpass(R); }
};

// A hand on each voice's fader that only ever moves a little: 3:1 above the line.
struct Leveller {
    float env = 0.0f, g = 1.0f, atk = 0.01f, rel = 0.001f;
    void prepare(double fs) {
        atk = 1.0f - std::exp(-1.0f / (0.030f * (float)fs));
        rel = 1.0f - std::exp(-1.0f / (0.300f * (float)fs));
    }
    inline void feed(float a) { a = std::fabs(a); env += (a > env ? atk : rel) * (a - env); }
    void update(float threshold) {
        const float t = env > threshold ? std::pow(threshold / env, 0.667f) : 1.0f;
        g += 0.25f * (t - g);
    }
};

// ----------------------------------------------------------------------------
// Room: many loops at once. Sixteen lines, so a pure tone does not find the
// room's own notes; four of them move a little.
// ----------------------------------------------------------------------------
class Space {
public:
    static constexpr int N = 16;
    void prepare(double fs) {
        fs_ = (float)fs;
        static const float ms[N] = {23.3f, 25.9f, 28.1f, 30.7f, 33.1f, 35.3f, 37.9f, 40.7f,
                                    43.3f, 46.1f, 49.3f, 52.7f, 56.3f, 59.9f, 63.7f, 67.9f};
        for (int i = 0; i < N; ++i) {
            baseLen_[i] = ms[i] * 0.001f * fs_;
            int sz = nextPow2((int)(baseLen_[i] * 1.8f) + 64);
            line_[i].assign((size_t)sz, 0.0f);
            mask_[i] = sz - 1;
            w_[i] = 0;
            damp_[i].setCutoff(6000.0f, fs_);
            lo_[i].setCutoff(200.0f, fs_);
        }
        int psz = nextPow2((int)(0.3f * fs_) + 8);
        pre_.assign((size_t)psz, 0.0f);
        preMask_ = psz - 1;
        static const float apMs[3] = {4.7f, 7.9f, 12.3f};
        for (int i = 0; i < 3; ++i) { ap_[i].b.assign((size_t)(apMs[i] * 0.001f * fs_) + 1, 0.0f); ap_[i].w = 0; }
        set(0.3f, 2.0f, 6000.0f, 0.03f, 250.0f);
        size_ = sizeT_;
        updateGains();
    }
    // size 0..1 scales the loops; t60 is the decay; preDelay in seconds; lowHz is what the room refuses.
    void set(float size, float t60, float dampHz, float preDelay, float lowHz) {
        sizeT_ = 0.6f + 1.0f * clampf(size, 0.0f, 1.0f);
        t60_ = std::max(t60, 0.1f);
        for (int i = 0; i < N; ++i) { damp_[i].setCutoff(dampHz, fs_); lo_[i].setCutoff(lowHz * 0.6f, fs_); }
        preLen_ = std::clamp((int)(preDelay * fs_), 1, preMask_ - 1);
    }
    // Call at control rate: the loop gains follow the (slewing) size.
    void updateGains() {
        for (int i = 0; i < N; ++i) g_[i] = std::pow(10.0f, -3.0f * (baseLen_[i] * size_) / (t60_ * fs_));
    }
    inline void process(float in, float& outL, float& outR) {
        pre_[(size_t)preW_] = in;
        float x = pre_[(size_t)((preW_ - preLen_) & preMask_)];
        preW_ = (preW_ + 1) & preMask_;
        for (auto& a : ap_) x = a.tick(x);
        size_ += 0.00008f * (sizeT_ - size_);
        lfo_ += 0.23 / (double)fs_;
        if (lfo_ > 1.0) lfo_ -= 1.0;
        const float m1 = std::sin((float)(kTwoPi * lfo_)), m2 = std::cos((float)(kTwoPi * lfo_));
        const float mod = 0.00015f * fs_;
        float o[N];
        for (int i = 0; i < N; ++i) {
            float L = baseLen_[i] * size_;
            if ((i & 3) == 3) L += ((i & 4) ? m1 : m2) * ((i & 8) ? mod : -mod);
            float rp = (float)w_[i] - L;
            int ri = (int)std::floor(rp);
            float t = rp - (float)ri;
            float a = line_[i][(size_t)(ri & mask_[i])], b = line_[i][(size_t)((ri + 1) & mask_[i])];
            float v = a + (b - a) * t;
            v = damp_[i].lp(v);
            v = lo_[i].hp(v);          // the room keeps out of the lows
            o[i] = v;
        }
        // Hadamard: every line feeds every other, and nothing is lost in the mixing
        float h[N];
        for (int i = 0; i < N; ++i) h[i] = o[i] * g_[i];
        for (int len = 1; len < N; len <<= 1)
            for (int i = 0; i < N; i += len << 1)
                for (int j = i; j < i + len; ++j) { float a = h[j], b = h[j + len]; h[j] = a + b; h[j + len] = a - b; }
        for (int i = 0; i < N; ++i) {
            line_[i][(size_t)w_[i]] = h[i] * 0.25f + ((i & 1) ? -x : x) * 0.25f + 1e-20f;
            w_[i] = (w_[i] + 1) & mask_[i];
        }
        outL = 0.35f * (o[0] - o[2] + o[4] - o[6] + o[8] - o[10] + o[12] - o[14]);
        outR = 0.35f * (o[1] - o[3] + o[5] - o[7] + o[9] - o[11] + o[13] - o[15]);
    }

private:
    struct AP {
        std::vector<float> b; int w = 0; float g = 0.55f;
        inline float tick(float x) {
            float d = b[(size_t)w];
            float y = -g * x + d;
            b[(size_t)w] = x + g * y;
            w = (w + 1) % (int)b.size();
            return y;
        }
    };
    float fs_ = 48000.0f, size_ = 1.0f, sizeT_ = 1.0f, t60_ = 2.0f;
    std::vector<float> line_[N], pre_;
    int mask_[N] = {0}, w_[N] = {0}, preMask_ = 0, preW_ = 0, preLen_ = 1;
    float baseLen_[N] = {0}, g_[N] = {0};
    OnePole damp_[N], lo_[N];
    AP ap_[3];
    double lfo_ = 0.0;
};

// ----------------------------------------------------------------------------
// Rumble: the kick's own echo a sixteenth behind it, kept only where it is felt.
// ----------------------------------------------------------------------------
class Rumble {
public:
    void prepare(double fs) {
        fs_ = fs;
        int sz = nextPow2((int)(0.7 * fs) + 16);
        buf_.assign((size_t)sz, 0.0f);
        mask_ = sz - 1;
        static const float apMs[2] = {11.3f, 17.1f};
        for (int i = 0; i < 2; ++i) { ap_[i].assign((size_t)(apMs[i] * 0.001 * fs) + 1, 0.0f); apW_[i] = 0; }
        set(0.125 * fs, 90.0f);
        hp_.setHP(30.0, 0.707, fs);
    }
    void set(double delaySamples, float lpHz) {
        d_ = std::clamp((int)delaySamples, 16, mask_ - 8);
        if (std::fabs(lpHz - lpHz_) > 0.5f) {
            lpHz_ = lpHz;
            lp1_.setLP(lpHz, 0.54119610, fs_);
            lp2_.setLP(lpHz, 1.30656296, fs_);
        }
    }
    inline float process(float in) {
        float r = buf_[(size_t)((w_ - d_) & mask_)];
        for (int i = 0; i < 2; ++i) {
            float d = ap_[i][(size_t)apW_[i]];
            float y = -0.5f * r + d;
            ap_[i][(size_t)apW_[i]] = r + 0.5f * y;
            apW_[i] = (apW_[i] + 1) % (int)ap_[i].size();
            r = y;
        }
        buf_[(size_t)w_] = in + 0.5f * r + 1e-20f;
        w_ = (w_ + 1) & mask_;
        float y = lp2_.process(lp1_.process(r));
        return hp_.process(std::tanh(y * 2.0f) * 0.5f);
    }

private:
    double fs_ = 48000.0;
    std::vector<float> buf_, ap_[2];
    int mask_ = 0, w_ = 0, d_ = 6000, apW_[2] = {0, 0};
    float lpHz_ = 0.0f;
    Biquad lp1_, lp2_, hp_;
};

// ----------------------------------------------------------------------------
// Master: the part of mixing nobody should have to think about on stage.
// Drums are hit hard and clipped; anything with a chord in it stays clean, so
// saturation never adds notes that are not in the chord.
// ----------------------------------------------------------------------------
class Master {
public:
    void prepare(double fs) {
        fs_ = fs;
        for (int c = 0; c < 2; ++c) {
            wHp_[c].setHP(40.0, 0.707, fs);
            lLp1_[c].setLP(20000.0, 0.707, fs);
            lLp2_[c].setLP(20000.0, 0.707, fs);
            air_[c].setHighShelf(6500.0, 0.0, fs);
            tShelf_[c].setLowShelf(130.0, 0.0, fs);
            sub_[c].setHP(28.0, 0.707, fs);
            tape_[c].g = 2.0f;
            tape_[c].prepare((float)fs, 3600.0f);
            tape_[c].setDrive(1.0f);
        }
        sideHp_.setHP(150.0, 0.707, fs);
        scHp_.setCutoff(100.0f, (float)fs);
        look_ = std::max(8, (int)(0.0015 * fs));
        dl_.assign((size_t)look_, 0.0f);
        dr_.assign((size_t)look_, 0.0f);
        gt_.assign((size_t)look_, 1.0f);
        attCoef_ = 1.0f - std::exp(-1.0f / ((float)look_ / 4.0f));
        relCoef_ = 1.0f - std::exp(-1.0f / (0.08f * (float)fs));
        cAtt_ = 1.0f - std::exp(-1.0f / (0.030f * (float)fs));
        cRel_ = 1.0f - std::exp(-1.0f / (0.150f * (float)fs));
        rmsCoef_ = 1.0f - std::exp(-1.0f / (0.01f * (float)fs));
    }
    // weight, light: 0..1 with 0.5 neutral. kickHz: where the thump is, so the head bump sits on it.
    // lowShelfDb: tension withholding the lows (0 or negative).
    void setTone(float weight, float light, float kickHz, float lowShelfDb) {
        // WEIGHT. Down: the lows are swept away. Up: the head bump rises under the kick.
        const float hpHz = weight < 0.5f ? 0.9f * kickHz * std::pow(400.0f / (0.9f * kickHz), (0.5f - weight) * 2.0f) : 0.9f * kickHz;
        const float q = weight > 0.5f ? 1.0f + (weight - 0.5f) * 2.0f * 1.2f : 1.0f;
        if (std::fabs(hpHz - hpHz_) > 0.02f * hpHz_ || std::fabs(q - q_) > 0.01f) {
            hpHz_ = hpHz; q_ = q;
            for (int c = 0; c < 2; ++c) wHp_[c].setHP(hpHz, q, fs_);
        }
        // LIGHT. Down: the top closes. Up: air. The two filters may meet, never cross.
        float lpHz = light < 0.5f ? 20000.0f * std::pow(0.015f, (0.5f - light) * 2.0f) : 20000.0f;
        lpHz = std::max(lpHz, 6.25f * hpHz);
        const float air = light > 0.5f ? (light - 0.5f) * 2.0f * 5.0f : 0.0f;
        if (std::fabs(lpHz - lpHz_) > 0.01f * lpHz_ || std::fabs(air - air_v_) > 0.02f) {
            lpHz_ = lpHz; air_v_ = air;
            for (int c = 0; c < 2; ++c) {
                lLp1_[c].setLP(lpHz, 0.6, fs_);
                lLp2_[c].setLP(std::min(lpHz * 1.15f, 21000.0f), 0.9, fs_);
                air_[c].setHighShelf(6500.0, air, fs_);
            }
        }
        if (std::fabs(lowShelfDb - shelfDb_) > 0.05f) {
            shelfDb_ = lowShelfDb;
            for (int c = 0; c < 2; ++c) tShelf_[c].setLowShelf(130.0, lowShelfDb, fs_);
        }
    }
    void setHeat(float heat) { for (auto& t : tape_) t.setDrive(1.0f + 3.0f * heat * heat); }
    void setTrim(float g) { trim_ = g; }
    float gainReductionDb() const { return linToDb(limG_ * compG_); }
    float limiterDb() const { return linToDb(limG_); }

    // dl/dr: the drum bus. ml/mr: everything with a pitch.
    inline void process(float dl, float dr, float ml, float mr, float& l, float& r) {
        float x[2];
        const float d[2] = {dl, dr}, m[2] = {ml, mr};
        for (int c = 0; c < 2; ++c) {
            float v = tape_[c].process(d[c] * trim_);
            // shave the tops of the drums: up to 3 dB, softly
            const float a = std::fabs(v);
            if (a > kClip) v = std::copysign(kClip + (1.0f - kClip) * std::tanh((a - kClip) / (1.0f - kClip)), v);
            // the pitched bus is left clean; only a stray peak is caught, far above where chords sit
            float mm = m[c] * trim_;
            const float am = std::fabs(mm);
            if (am > kCatch) mm = std::copysign(kCatch + (1.0f - kCatch) * std::tanh((am - kCatch) / (1.0f - kCatch)), mm);
            v += mm;
            v = wHp_[c].process(sub_[c].process(v));
            v = air_[c].process(lLp2_[c].process(lLp1_[c].process(v)));
            x[c] = tShelf_[c].process(v);
        }
        // mono below 150 Hz
        float mid = 0.5f * (x[0] + x[1]), side = sideHp_.process(0.5f * (x[0] - x[1]));
        x[0] = mid + side; x[1] = mid - side;
        // glue: slow, gentle, and deaf to the kick
        const float sc = scHp_.hp(mid);
        rms_ += rmsCoef_ * (sc * sc - rms_);
        const float lvl = 10.0f * std::log10(rms_ + 1e-12f);
        const float over = lvl - kGlueThr;
        float grDb = 0.0f;
        if (over > -3.0f) {
            const float o = over + 3.0f;                 // 6 dB soft knee
            const float k = o < 6.0f ? o * o / 12.0f : o - 3.0f;
            grDb = -k * 0.5f;                            // 2:1
        }
        const float gT = dbToLin(grDb);
        compG_ += (gT < compG_ ? cAtt_ : cRel_) * (gT - compG_);
        x[0] *= compG_ * kMakeup; x[1] *= compG_ * kMakeup;
        // limiter: look ahead, never above the ceiling
        const float ceil = 0.891f;
        const float pk = std::max(std::fabs(x[0]), std::fabs(x[1]));
        const float need = pk > ceil ? ceil / pk : 1.0f;
        const float needOut = gt_[(size_t)dw_];   // what the sample now leaving asked for
        gt_[(size_t)dw_] = need;
        float gmin = 1.0f;
        for (int i = 0; i < look_; ++i) gmin = std::min(gmin, gt_[(size_t)i]);
        limG_ += (gmin < limG_ ? attCoef_ : relCoef_) * (gmin - limG_);
        const float yl = dl_[(size_t)dw_], yr = dr_[(size_t)dw_];
        dl_[(size_t)dw_] = x[0]; dr_[(size_t)dw_] = x[1];
        dw_ = (dw_ + 1) % look_;
        const float g = std::min(limG_, needOut);
        l = clampf(yl * g, -ceil, ceil);
        r = clampf(yr * g, -ceil, ceil);
    }

private:
    static constexpr float kClip = 0.6f;
    static constexpr float kCatch = 0.7f;
    static constexpr float kGlueThr = -20.0f;
    static constexpr float kMakeup = 1.26f;
    double fs_ = 48000.0;
    Biquad sub_[2], wHp_[2], lLp1_[2], lLp2_[2], air_[2], tShelf_[2], sideHp_;
    OnePole scHp_;
    TapeStage tape_[2];
    float hpHz_ = 0.0f, q_ = 0.0f, lpHz_ = 0.0f, air_v_ = -1.0f, shelfDb_ = 99.0f, trim_ = 1.0f;
    float rms_ = 0.0f, compG_ = 1.0f, cAtt_ = 0.01f, cRel_ = 0.001f, rmsCoef_ = 0.01f;
    std::vector<float> dl_, dr_, gt_;
    int look_ = 72, dw_ = 0;
    float limG_ = 1.0f, attCoef_ = 0.1f, relCoef_ = 0.001f;
};

} // namespace canyon
