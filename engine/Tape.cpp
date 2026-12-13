#include "Tape.h"

namespace canyon {

TapeData* makeBlankTape(int n, float bpm) {
    auto* t = new TapeData;
    t->n = n;
    t->sig.assign((size_t)n, 0.0f);
    t->spans.push_back({0, n, 1.0f, bpm});
    return t;
}

TapeData* cloneTape(const TapeData* t) { return new TapeData(*t); }

// A fader has 127 places and an attack lasts a millisecond, so no hand could
// park the head exactly on one. The strip remembers where its attacks begin
// and a strike that starts close to one starts on it.
void findOnsets(TapeData& t, double fs) {
    t.onsets.clear();
    const int n = t.n;
    if (n < 64) return;
    float peak = 0.0f;
    for (float v : t.sig) peak = std::max(peak, std::fabs(v));
    if (peak < 1e-4f) return;
    const float aAtk = 1.0f - std::exp(-1.0f / (0.0005f * (float)fs));
    const float aRel = 1.0f - std::exp(-1.0f / (0.012f * (float)fs));
    const float aSlow = 1.0f - std::exp(-1.0f / (0.060f * (float)fs));
    const int lag = (int)(0.006 * fs), gap = (int)(0.045 * fs), reach = (int)(0.006 * fs), pre = (int)(0.0005 * fs);
    std::vector<float> fastv((size_t)n), slowv((size_t)n);
    float fast = 0.0f, slow = 0.0f;
    int last = -gap;
    bool armed = true;
    for (int i = 0; i < n; ++i) {
        float a = std::fabs(t.sig[(size_t)i]);
        fast += (a > fast ? aAtk : aRel) * (a - fast);
        slow += aSlow * (a - slow);
        fastv[(size_t)i] = fast;
        slowv[(size_t)i] = slow;
        float ref = i >= lag ? slowv[(size_t)(i - lag)] : 0.0f;
        if (armed && fast > std::max(2.8f * ref, 0.08f * peak) && i - last >= gap) {
            int j = i, stop = std::max(i - reach, 0);
            float lim = 0.15f * fast;
            while (j > stop && fastv[(size_t)j] > lim) --j;
            t.onsets.push_back(std::max(j - pre, 0));
            last = i;
            armed = false;
        } else if (!armed && fast < 1.4f * ref) {
            armed = true;
        }
    }
}

// ----------------------------------------------------------------------------
// Real-time reading
// ----------------------------------------------------------------------------
void TapeStrip::prepare(double fs, uint32_t seed) {
    fs_ = fs;
    n_ = (int)std::lround(kTapeSeconds * fs);
    noise_.resize((size_t)n_);
    Rng rng(seed);
    OnePole lp;
    lp.setCutoff(4000.0f, (float)fs);
    double acc = 0.0;
    for (int i = 0; i < n_; ++i) {
        float w = rng.bi();
        float l = lp.lp(w);
        float v = l + 1.6f * (w - l);   // a little extra air, like replayed tape
        noise_[(size_t)i] = v;
        acc += (double)v * v;
    }
    float norm = 1.0f / (float)std::sqrt(acc / n_ + 1e-12);
    for (auto& v : noise_) v *= norm;
    setCoast(0.3f);
    grab_ = 1.0 - std::exp(-1.0 / (0.030 * fs));
    scrubLp_.reset();
}

void TapeStrip::setTape(const TapeData* t) {
    tape_ = t;
    r_[0].span = r_[1].span = sspan_ = 0;
}

void TapeStrip::snapCue(float pos01) {
    cueTarget_ = clampf(pos01, 0.0f, 1.0f);
    spos_ = (double)cueTarget_ * (double)(n_ - 1);
    svel_ = 0.0;
}

void TapeStrip::release() {
    for (auto& r : r_) if (r.on) r.fadeInc = -1.0f / (0.004f * (float)fs_);
    cueTarget_ = n_ > 1 ? (float)(spos_ / (double)(n_ - 1)) : 0.0f;
    svel_ = 0.0;
    scrubAmp_ = 0.0f;
}

// How long the head takes to come to the fader: the reels' weight. (Until 0.12, 0.15 to 0.8 s, with the reels
// taking 30 ms to answer a change of speed and never running faster than eight times the tape's own: the head came
// a good part of a second behind the hand. Now 12 to 60 ms, answering in 3 ms, at up to forty times.)
void TapeStrip::setCoast(float coastSeconds) {
    coast_ = std::max(0.004, (double)coastSeconds) * fs_;
    grab_ = 1.0 - std::exp(-1.0 / (0.0015 * fs_));
}

float TapeStrip::readSig(double pos) const {
    const float* s = tape_->sig.data();
    int n = tape_->n;
    int i = (int)pos;
    if (i < 0) i = 0;
    if (i > n - 1) i = n - 1;
    float t = (float)(pos - (double)i);
    int im1 = i > 0 ? i - 1 : 0;
    int i1 = i + 1 < n ? i + 1 : n - 1;
    int i2 = i + 2 < n ? i + 2 : n - 1;
    return hermite(s[im1], s[i], s[i1], s[i2], t);
}

float TapeStrip::readNoise(double pos) const {
    int i = (int)pos;
    if (i < 0) i = 0;
    if (i > n_ - 2) i = n_ - 2;
    float t = (float)(pos - (double)i);
    return noise_[(size_t)i] + (noise_[(size_t)i + 1] - noise_[(size_t)i]) * t;
}

float TapeStrip::rateAt(double pos, int& idx, float bpm) const {
    const auto& sp = tape_->spans;
    int m = (int)sp.size();
    if (m == 0) return 1.0f;
    if (idx >= m) idx = m - 1;
    if (idx < 0) idx = 0;
    int ip = (int)pos;
    while (idx < m - 1 && ip >= sp[(size_t)idx].x1) ++idx;
    while (idx > 0 && ip < sp[(size_t)idx].x0) --idx;
    return sp[(size_t)idx].rate * (bpm / sp[(size_t)idx].bpm);
}

void TapeStrip::ghost(float velocity) {
    const float fs = (float)fs_;
    Reader& r = r_[2];
    r.on = true;
    r.pos = clampd(spos_ + (double)walk_ * (double)(n_ - 1), 0.0, (double)(n_ - 1));
    if (tape_ && !tape_->onsets.empty()) {
        const auto& on = tape_->onsets;
        const double at = r.pos, lo = at - 0.028 * fs_, hi = at + 0.028 * fs_;
        auto it = std::lower_bound(on.begin(), on.end(), (int)lo);
        double bd = 1e18;
        for (; it != on.end() && (double)*it <= hi; ++it) {
            double d = std::fabs((double)*it - at);
            if (d < bd) { bd = d; r.pos = (double)*it; }
        }
    }
    r.gain = velocity;
    r.fade = 0.0f;
    r.fadeInc = 1.0f / (0.006f * fs);
    r.span = sspan_;
    r.aa = false;
    r.aaPending = true;
    r.spd = 0.6f;                                   // slow to come up, like something heard through the next layer
    r.spdCoef = 1.0f - std::exp(-1.0f / (0.02f * fs));
    r.lp.setCutoff(1800.0f, fs);
    r.lp.reset();
    r.life = (int)(0.35f * fs);                     // and gone again before it can be mistaken for a strike
}

void TapeStrip::strike(float velocity, float spinSeconds, float overshootOct) {
    const float fs = (float)fs_;
    // the old pass fades out under the new one: one head, no clicks
    r_[1] = r_[0];
    if (r_[1].on) r_[1].fadeInc = -1.0f / (0.004f * fs);
    Reader& r = r_[0];
    r.life = 0;
    r.on = true;
    r.pos = clampd(spos_ + (double)walk_ * (double)(n_ - 1), 0.0, (double)(n_ - 1));
    if (tape_ && !tape_->onsets.empty()) {
        // fall into the nearest attack, if the head was left close to one
        const auto& on = tape_->onsets;
        const double at = r.pos, lo = at - 0.028 * fs_, hi = at + 0.028 * fs_;
        auto it = std::lower_bound(on.begin(), on.end(), (int)lo);
        double bd = 1e18;
        for (; it != on.end() && (double)*it <= hi; ++it) {
            double d = std::fabs((double)*it - at);
            if (d < bd) { bd = d; r.pos = (double)*it; }
        }
    }
    r.gain = velocity;
    r.fade = 0.0f;
    r.fadeInc = 1.0f / (0.0012f * fs);
    r.span = sspan_;
    r.aa = false;
    r.aaPending = true;
    if (spinSeconds > 0.004f) {
        // soft: the transport takes time to come up to speed
        r.spd = 0.05f;
        r.spdCoef = 1.0f - std::exp(-1.0f / (spinSeconds * fs));
    } else {
        // hard: a yank that overshoots and settles
        r.spd = std::pow(2.0f, overshootOct);
        r.spdCoef = 1.0f - std::exp(-1.0f / (0.030f * fs));
    }
    // a softer strike is a duller one
    float v = clampf(velocity, 0.0f, 1.0f);
    r.lp.setCutoff(700.0f * std::pow(28.0f, v), fs);
    r.lp.reset();
}

float TapeStrip::tick(float bpm, float wow, float hiss) {
    if (!tape_ || n_ < 8) return 0.0f;
    const double last = (double)(n_ - 1);

    // The reels. They are grabbed quickly and coast to rest, so a flick of the
    // fader becomes a tape that runs on and slows to a stop.
    double target = (double)cueTarget_ * last;
    double vDes = clampd((target - spos_) / coast_, -120.0, 120.0);
    svel_ += (vDes - svel_) * grab_;
    spos_ += svel_;
    if (spos_ < 0.0) { spos_ = 0.0; svel_ = 0.0; }
    if (spos_ > last) { spos_ = last; svel_ = 0.0; }

    float out = 0.0f;

    // Scrub. A replay head's output follows tape speed: fast is loud, high and
    // bright; slow is quiet, low and dull; still is silent. (The true law spans
    // 44 dB between a creep and a flick; this one is its square root.)
    double av = std::fabs(svel_);
    if (av > 2e-4) {
        float nominal = std::max(rateAt(spos_, sspan_, bpm), 1e-3f);
        float rel = (float)(av / nominal);
        float amp = std::min(std::sqrt(rel), 2.0f);
        float s;
        if (av <= 1.5) {
            s = readSig(spos_);
        } else {
            // reading faster than the strip was written: average a few taps
            int k = std::min(8, (int)std::ceil(av));
            double step = svel_ / (double)k;
            float a = 0.0f;
            for (int i = 0; i < k; ++i) a += readSig(clampd(spos_ - step * (double)i, 0.0, last));
            s = a / (float)k;
        }
        s += hiss * readNoise(spos_);
        scrubLp_.a = clampf(0.02f + 2.3f * rel * rel, 0.02f, 1.0f);
        s = scrubLp_.lp(s);
        scrubAmp_ += 0.004f * (amp - scrubAmp_);
        out += s * scrubAmp_;
    } else {
        scrubAmp_ *= 0.995f;
    }

    // Strikes.
    for (auto& r : r_) {
        if (!r.on) continue;
        const float base = rateAt(r.pos, r.span, bpm);
        if (r.aaPending) {
            r.aaPending = false;
            r.aa = base < 0.9f;
            if (r.aa) {
                const double fc = 0.45 * (double)base * fs_;   // 0.9 of what the slow take kept
                r.aa1.setLP(fc, 0.54119610, fs_);
                r.aa2.setLP(fc, 1.30656296, fs_);
                r.aa1.reset(); r.aa2.reset();
            }
        }
        float rate = base * r.spd * wow;
        float s = readSig(r.pos);
        if (r.aa) s = r.aa2.process(r.aa1.process(s));
        s = r.lp.lp(s + hiss * readNoise(r.pos));
        float a = r.gain * r.fade * (r.spd < 1.0f ? r.spd : 1.0f);
        double left = last - r.pos;
        if (left < 256.0) a *= (float)(left / 256.0);   // the end of the strip, tapered
        out += s * a;
        r.pos += (double)rate;
        r.spd += (1.0f - r.spd) * r.spdCoef;
        r.fade += r.fadeInc;
        if (r.fade >= 1.0f) { r.fade = 1.0f; if (r.fadeInc > 0.0f) r.fadeInc = 0.0f; }
        if (r.life > 0 && --r.life == 0) r.fadeInc = -1.0f / (0.05f * (float)fs_);
        if (r.fade <= 0.0f && r.fadeInc < 0.0f) r.on = false;
        if (r.pos >= last - 1.0) r.on = false;
    }
    return out * tape_->gain;
}

// ----------------------------------------------------------------------------
// Printing a pass to tape (worker thread)
// ----------------------------------------------------------------------------
namespace {

void filtfilt4(std::vector<float>& x, double fc, double fs) {
    Biquad a, b;
    a.setLP(fc, 0.54119610, fs);
    b.setLP(fc, 1.30656296, fs);
    for (auto& v : x) v = b.process(a.process(v));
    a.reset(); b.reset();
    for (size_t i = x.size(); i-- > 0;) x[i] = b.process(a.process(x[i]));
}

inline float sampleAt(const std::vector<float>& v, double idx) {
    int n = (int)v.size();
    if (idx < 0.0 || idx > (double)(n - 1)) return 0.0f;
    int i = (int)idx;
    float t = (float)(idx - (double)i);
    int im1 = i > 0 ? i - 1 : 0;
    int i1 = i + 1 < n ? i + 1 : n - 1;
    int i2 = i + 2 < n ? i + 2 : n - 1;
    return hermite(v[(size_t)im1], v[(size_t)i], v[(size_t)i1], v[(size_t)i2], t);
}

void insertSpan(std::vector<TapeSpan>& sp, const TapeSpan& s) {
    std::vector<TapeSpan> o;
    o.reserve(sp.size() + 2);
    for (const auto& e : sp) {
        if (e.x1 <= s.x0 || e.x0 >= s.x1) { o.push_back(e); continue; }
        if (e.x0 < s.x0) o.push_back({e.x0, s.x0, e.rate, e.bpm});
        if (e.x1 > s.x1) o.push_back({s.x1, e.x1, e.rate, e.bpm});
    }
    o.push_back(s);
    std::sort(o.begin(), o.end(), [](const TapeSpan& a, const TapeSpan& b) { return a.x0 < b.x0; });
    sp.swap(o);
}

void movingAverage(std::vector<double>& v, int half) {
    int n = (int)v.size();
    if (n < 2 || half < 1) return;
    std::vector<double> pre((size_t)n + 1, 0.0);
    for (int i = 0; i < n; ++i) pre[(size_t)i + 1] = pre[(size_t)i] + v[(size_t)i];
    std::vector<double> o((size_t)n);
    double first = v.front(), last = v.back();
    for (int i = 0; i < n; ++i) {
        int a = i - half, b = i + half;
        double sum = 0.0;
        int lo = std::max(a, 0), hi = std::min(b, n - 1);
        sum = pre[(size_t)hi + 1] - pre[(size_t)lo];
        // extend the ends so the path keeps its end points
        if (a < 0) sum += first * (double)(-a);
        if (b > n - 1) sum += last * (double)(b - (n - 1));
        o[(size_t)i] = sum / (double)(2 * half + 1);
    }
    v.swap(o);
}

} // namespace

PrintResult printTape(const PrintJob& job) {
    PrintResult res;
    res.voice = job.voice;
    const TapeData* old = job.old;
    Capture* cap = job.cap;
    const int n = old->n;
    const double fs = job.fs;
    TapeData* out = cloneTape(old);
    res.tape = out;
    if (!cap || cap->nEvents < 3 || cap->len < 64) return res;

    // ---- 1. The hand's path, cleaned. ----
    std::vector<double> et, ex;
    for (int i = 0; i < cap->nEvents; ++i) {
        const RecordEvent& e = cap->events[(size_t)i];
        if (ex.empty() || std::fabs((double)e.pos - ex.back()) > 1e-6) { et.push_back(e.time); ex.push_back((double)e.pos); }
    }
    if (et.size() < 3) return res;
    // a step message marks the moment the fader crossed between two values
    std::vector<double> mt, mx;
    mt.push_back(et[0]); mx.push_back(ex[0]);
    for (size_t i = 1; i < et.size(); ++i) { mt.push_back(et[i]); mx.push_back(0.5 * (ex[i - 1] + ex[i])); }
    double lastGap = et.back() - et[et.size() - 2];
    mt.push_back(et.back() + std::min(lastGap, 0.25) * 0.5); mx.push_back(ex.back());

    const double dt = 0.005;
    double T = mt.back();
    int m = (int)(T / dt) + 1;
    if (m < 6) return res;
    std::vector<double> ux((size_t)m);
    {
        size_t k = 0;
        for (int j = 0; j < m; ++j) {
            double t = (double)j * dt;
            while (k + 2 < mt.size() && mt[k + 1] < t) ++k;
            double span = mt[k + 1] - mt[k];
            double a = span > 1e-9 ? clampd((t - mt[k]) / span, 0.0, 1.0) : 1.0;
            ux[(size_t)j] = mx[k] + (mx[k + 1] - mx[k]) * a;
        }
    }
    // Smooth enough to remove the staircase of a 7-bit fader, little enough
    // to keep the wobble of the hand.
    std::vector<double> gaps;
    for (size_t i = 1; i < et.size(); ++i) gaps.push_back(et[i] - et[i - 1]);
    std::sort(gaps.begin(), gaps.end());
    double med = gaps[gaps.size() / 2];
    double win = clampd(std::max(0.09, 2.5 * med), 0.09, 0.6);
    int half = std::max(1, (int)(win / dt / 2.0));
    movingAverage(ux, half);
    movingAverage(ux, half);

    // ---- 2. Monotone runs: a reversal starts a new pass. ----
    struct Run { int a, b; };
    std::vector<Run> runs;
    {
        const double eps = 2e-6;
        int s = 0, dir = 0;
        for (int j = 0; j + 1 < m; ++j) {
            double d = ux[(size_t)j + 1] - ux[(size_t)j];
            if (std::fabs(d) < eps) continue;
            int sd = d > 0 ? 1 : -1;
            if (dir == 0) dir = sd;
            else if (sd != dir) { runs.push_back({s, j}); s = j; dir = sd; }
        }
        runs.push_back({s, m - 1});
    }

    // ---- 3. The audio: level it, then hit the tape. ----
    std::vector<float> raw(cap->raw.begin(), cap->raw.begin() + (long)cap->len);
    {
        double mean = 0.0;
        for (float v : raw) mean += v;
        mean /= (double)raw.size();
        float peak = 0.0f;
        for (auto& v : raw) { v -= (float)mean; peak = std::max(peak, std::fabs(v)); }
        float g = peak > 1e-5f ? std::min(0.6f / peak, 31.6f) : 1.0f;
        // One fixed, gentle trip through the tape's curve. HEAT is a hand, and
        // a hand's position is never printed into a take.
        TapeStage st;
        st.prepare((float)fs);
        st.setDrive(1.5f);
        float p2 = 0.0f;
        for (auto& v : raw) { v = st.process(v * g); p2 = std::max(p2, std::fabs(v)); }
        // put back the level the stage took off, and no more: a take of near-silence stays near-silent
        if (p2 > 1e-6f) { const float g2 = std::min(peak * g, 0.6f) / p2; for (auto& v : raw) v *= g2; }
    }
    const int maxLevel = 7;
    std::vector<std::vector<float>> mip;
    mip.push_back(raw);
    auto getMip = [&](int L) -> const std::vector<float>& {
        while ((int)mip.size() <= L) {
            std::vector<float> v = raw;
            double fc = 0.42 * fs / std::pow(2.0, (double)mip.size());
            filtfilt4(v, fc, fs);
            mip.push_back(std::move(v));
        }
        return mip[(size_t)L];
    };

    std::vector<float> oldLayer;
    if (job.keepOld > 0.001f) {
        oldLayer = old->sig;
        OnePole lp;
        lp.setCutoff(5000.0f, (float)fs);
        for (auto& v : oldLayer) v = lp.lp(v) * job.keepOld;
    }

    // ---- 4. Print each pass. ----
    double bestRate = 0.0;
    for (const Run& run : runs) {
        if (run.b - run.a < 2) continue;
        double xa = ux[(size_t)run.a], xb = ux[(size_t)run.b];
        if (std::fabs(xb - xa) < 1.5 / 127.0) continue;
        bool rev = xb < xa;
        if ((job.dir > 0 && rev) || (job.dir < 0 && !rev)) continue;   // a hand shaking back is not a pass
        std::vector<double> px, pt;
        for (int j = run.a; j <= run.b; ++j) {
            double x = ux[(size_t)j], t = (double)j * dt;
            if (px.empty() || (rev ? x < px.back() - 1e-7 : x > px.back() + 1e-7)) { px.push_back(x); pt.push_back(t); }
        }
        if (px.size() < 3) continue;
        if (rev) { std::reverse(px.begin(), px.end()); std::reverse(pt.begin(), pt.end()); }
        Pchip path;
        path.fit(px, pt);
        int ja = (int)std::ceil(px.front() * (double)(n - 1));
        int jb = (int)std::floor(px.back() * (double)(n - 1));
        if (jb - ja < 32) continue;
        double dur = std::fabs(pt.back() - pt.front());
        if (dur < 0.02) continue;
        int count = jb - ja + 1;
        float rate = clampf((float)((double)count / (dur * fs)), 1.0f / 40.0f, 4.0f);
        int fadeLen = std::min(96, count / 4);
        for (int j = ja; j <= jb; ++j) {
            double xq = (double)j / (double)(n - 1), t = 0.0, dtdx = 0.0;
            path.eval(xq, t, dtdx);
            double d = std::fabs(dtdx) * fs / (double)(n - 1);   // input samples per strip sample
            double L = d > 1.0 ? std::log2(d) : 0.0;
            if (L > (double)maxLevel) L = (double)maxLevel;
            int L0 = (int)L;
            float lf = (float)(L - (double)L0);
            double idx = t * fs;
            float v = sampleAt(getMip(L0), idx);
            if (lf > 1e-3f && L0 < maxLevel) v += (sampleAt(getMip(L0 + 1), idx) - v) * lf;
            float nv = (oldLayer.empty() ? 0.0f : oldLayer[(size_t)j]) + v;
            int e = std::min(j - ja, jb - j);
            if (e < fadeLen) {
                float w = ((float)e + 0.5f) / (float)fadeLen;
                nv = old->sig[(size_t)j] + (nv - old->sig[(size_t)j]) * w;
            }
            out->sig[(size_t)j] = nv;
        }
        insertSpan(out->spans, {ja, jb + 1, rate, job.bpm});
        res.wroteAnything = true;
        res.seconds += (float)dur;
        res.coverage += (float)count / (float)n;
        res.reversed = res.reversed || rev;
        bestRate = std::max(bestRate, (double)rate);
    }
    if (res.wroteAnything) {
        res.bandwidthHz = (float)std::min(20000.0, 0.45 * fs * std::min(bestRate, 1.0));
        findOnsets(*out, fs);
    }
    return res;
}

TapeData* tapeFromAudio(const float* mono, size_t frames, double audioRate, double fs, float bpm) {
    int n = (int)std::lround(kTapeSeconds * fs);
    TapeData* t = makeBlankTape(n, bpm);
    if (!mono || frames < 8) return t;
    double dur = (double)frames / audioRate;
    int count = dur >= kTapeSeconds ? n : std::max(32, (int)std::lround(dur * fs));
    if (count > n) count = n;
    std::vector<float> src(mono, mono + frames);
    double inPerStrip = (double)frames / (double)count;   // input samples per strip sample
    if (inPerStrip > 1.02) filtfilt4(src, 0.42 * audioRate / inPerStrip, audioRate);
    for (int j = 0; j < count; ++j) t->sig[(size_t)j] = sampleAt(src, (double)j * inPerStrip);
    int fl = std::min(128, count / 4);
    for (int k = 0; k < fl; ++k) t->sig[(size_t)(count - 1 - k)] *= (float)k / (float)fl;
    float rate = clampf((float)((double)count / (dur * fs)), 1.0f / 40.0f, 4.0f);
    t->spans.clear();
    t->spans.push_back({0, count, rate, bpm});
    if (count < n) t->spans.push_back({count, n, 1.0f, bpm});
    findOnsets(*t, fs);
    return t;
}

} // namespace canyon
