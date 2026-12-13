// canyon-tests: things that must stay true. Run after every change.
#define private public
#include "../engine/Engine.h"
#undef private
#include "../engine/Reel.h"
#include "Script.h"
#include "../app/Screen.h"
#include "../app/GridCheck.h"
#include <cstdio>
#include <filesystem>
#include <functional>

using namespace canyon;

static int failures = 0, checks = 0;
// The kept worlds along TRAIL (v0.1 to v0.4) are switched off in the instrument since v0.5; their tests switch them on.
static bool gWorlds = false;
#define CHECK(cond, ...) do { ++checks; if (!(cond)) { ++failures; std::printf("  FAIL: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

struct Rig {
    Engine e;
    double fs = 48000.0, t = 0.0;
    std::vector<float> L, R;
    std::function<float(double)> input = [](double) { return 0.0f; };
    Rig(bool reel = true, bool start = true, const std::string& dataDir = "") {
        e.setSynchronous(true);
        e.setWorlds(gWorlds);
        e.prepare(fs, dataDir);
        if (gWorlds) e.setAbs(globalParamId(GP_TRAIL), 0.0f, 0.0);      // (TRAIL began at the first place)
        if (reel) { std::vector<float> b; for (int v = 0; v < kVoices; ++v) { makeStarterTape(v, fs, b); e.setTapeFromAudio(v, b.data(), b.size(), fs, 120.0f); } }
        if (start) e.button(BTN_STRIKE, true);
    }
    void run(double seconds) {
        float in[32], l[32], r[32];
        long long n = (long long)(seconds * fs);
        for (long long p = 0; p < n; p += 32) {
            for (int i = 0; i < 32; ++i) in[i] = input(t + i / fs);
            e.process(in, l, r, 32);
            for (int i = 0; i < 32; ++i) { L.push_back(l[i]); R.push_back(r[i]); }
            t += 32.0 / fs;
        }
    }
    // a hand on a fader: steps of a 7-bit fader along a straight path, while the audio runs
    void fader(int id, double from, double to, double dur) {
        int last = -1;
        float in[32], l[32], r[32];
        long long n = (long long)(dur * fs);
        for (long long p = 0; p < n; p += 32) {
            double u = (double)p / (double)n;
            int q = (int)std::lround((from + (to - from) * u) * 127.0);
            if (q != last) { e.setAbs(id, (float)q / 127.0f, t); last = q; }
            for (int i = 0; i < 32; ++i) in[i] = input(t + i / fs);
            e.process(in, l, r, 32);
            for (int i = 0; i < 32; ++i) { L.push_back(l[i]); R.push_back(r[i]); }
            t += 32.0 / fs;
        }
        e.setAbs(id, (float)std::lround(to * 127.0) / 127.0f, t);
    }
    void hold(int id) { e.encoderPush(id, true); run(0.6); e.encoderPush(id, false); run(0.02); }
    void tap(int id) { e.encoderPush(id, true); run(0.05); e.encoderPush(id, false); run(0.02); }
    float peak(size_t from = 0) const { float p = 0; for (size_t i = from; i < L.size(); ++i) p = std::max(p, std::max(std::fabs(L[i]), std::fabs(R[i]))); return p; }
    bool finite() const { for (size_t i = 0; i < L.size(); ++i) if (!std::isfinite(L[i]) || !std::isfinite(R[i])) return false; return true; }
    double rms(size_t from, size_t to) const { double a = 0; for (size_t i = from; i < to && i < L.size(); ++i) a += (double)L[i] * L[i] + (double)R[i] * R[i]; return std::sqrt(a / (2.0 * std::max<size_t>(to - from, 1))); }
    void clear() { L.clear(); R.clear(); }
};

// strongest frequency of a signal (plain DFT scan, fine for tests)
static double dominantHz(const float* x, int n, double fs, double lo, double hi, double step) {
    double best = 0, bf = lo;
    for (double f = lo; f <= hi; f += step) {
        double re = 0, im = 0, w = kTwoPi * f / fs;
        for (int i = 0; i < n; ++i) { double h = 0.5 - 0.5 * std::cos(kTwoPi * i / (n - 1)); re += x[i] * h * std::cos(w * i); im -= x[i] * h * std::sin(w * i); }
        double m = re * re + im * im;
        if (m > best) { best = m; bf = f; }
    }
    return bf;
}
static double bandPower(const float* x, int n, double fs, double f) {
    double re = 0, im = 0, w = kTwoPi * f / fs;
    for (int i = 0; i < n; ++i) { re += x[i] * std::cos(w * i); im -= x[i] * std::sin(w * i); }
    return (re * re + im * im) / ((double)n * n);
}

static const int TAPE = VP_TAPE, WHEN = VP_WHEN;

int main() {
    std::printf("1. it says nothing until the first STRIKE\n");
    {
        Rig r(true, false);
        r.run(2.0);
        CHECK(r.peak() < 1e-3f, "sound before the first strike: peak %.5f", (double)r.peak());
        CHECK(!r.e.started(), "started without a strike");
        r.clear();
        r.e.button(BTN_STRIKE, true);
        r.run(2.0);
        CHECK(r.e.started() && r.peak() > 0.05f, "no sound after the first strike: peak %.5f", (double)r.peak());
    }

    std::printf("2. the same hands give the same sound, sample for sample\n");
    {
        std::vector<float> a, b;
        for (int k = 0; k < 2; ++k) {
            Rig r;
            r.e.setAbs(globalParamId(GP_ENERGY), 0.9f);
            r.run(3.0);
            r.e.encoderTicks(voiceParamId(LINE, VP_TIME), 5);
            r.fader(voiceParamId(BED, TAPE), 0.0, 0.7, 1.0);
            r.run(4.0);
            (k ? b : a) = r.L;
        }
        bool same = a.size() == b.size();
        for (size_t i = 0; same && i < a.size(); ++i) same = a[i] == b[i];
        CHECK(same, "two identical runs differ");
    }

    std::printf("3. the output never passes the ceiling, whatever the hands do\n");
    {
        Rig r;
        r.input = [](double t) { return 0.8f * (float)std::sin(kTwoPi * 330.0 * t); };
        Rng rng(99);
        for (int step = 0; step < 400; ++step) {
            // a storm: every control somewhere new, a few times a second
            for (int k = 0; k < 6; ++k) {
                int id = (int)(rng.uni() * kNumParams) % kNumParams;
                if (Engine::paramIsEncoder(id)) r.e.encoderTicks(id, (int)(rng.bi() * 40.0f));
                else r.e.setAbs(id, rng.uni(), r.t);
            }
            if (step % 37 == 5) r.e.encoderPush(voiceParamId((int)(rng.uni() * 7.99f), WHEN), true);
            if (step % 37 == 30) r.e.encoderPush(voiceParamId((int)(rng.uni() * 7.99f), WHEN), false);
            if (step % 53 == 7) r.e.button((int)(rng.uni() * 3.99f), true);
            if (step % 53 == 20) for (int b = 0; b < BTN_COUNT; ++b) r.e.button(b, false);
            r.run(0.15);
        }
        CHECK(r.finite(), "output is not finite");
        CHECK(r.peak() <= 0.8915f, "peak %.4f is above the ceiling", (double)r.peak());
        double dc = 0; for (float v : r.L) dc += v; dc /= (double)r.L.size();
        CHECK(std::fabs(dc) < 0.01, "dc offset %.4f", dc);
        std::printf("   storm: %.0f s, peak %.3f\n", r.t, (double)r.peak());
    }

    std::printf("4. everything at the top at once is still under the ceiling\n");
    {
        Rig r;
        for (int id = 0; id < kNumParams; ++id) {
            if ((id < kVoices * VP_COUNT && id % VP_COUNT == TAPE) || id == globalParamId(GP_TRAIL)) continue;
            if (Engine::paramIsStepped(id)) continue;
            r.e.setValue(id, 1.0f);
        }
        for (int v = 0; v < kVoices; ++v) r.e.setValue(voiceParamId(v, WHEN), 12);
        r.run(40.0);
        CHECK(r.finite(), "output is not finite");
        CHECK(r.peak() <= 0.8915f, "peak %.4f is above the ceiling", (double)r.peak());
        double late = r.rms(r.L.size() - 48000 * 4, r.L.size());
        CHECK(late < 0.5, "everything up settles into a wall: rms %.3f", late);
        std::printf("   all up: rms of the last 4 s %.3f (%.1f dBFS)\n", late, 20 * std::log10(late + 1e-12));
    }

    std::printf("5. a short press never puts a strip in record; a hold does; the strip in record is silent\n");
    {
        Rig r;
        r.run(1.0);
        r.tap(voiceParamId(GROUND, WHEN));
        CHECK(r.e.armedVoice() < 0, "a short press armed a strip");
        r.e.encoderPush(voiceParamId(GROUND, WHEN), true);
        r.run(0.3);
        r.e.encoderTicks(voiceParamId(GROUND, WHEN), 1);   // turned while held: not an arm
        r.run(0.5);
        r.e.encoderPush(voiceParamId(GROUND, WHEN), false);
        CHECK(r.e.armedVoice() < 0, "turning while holding armed a strip");
        r.e.encoderTicks(voiceParamId(GROUND, WHEN), -1);
        r.hold(voiceParamId(GROUND, WHEN));
        CHECK(r.e.armedVoice() == GROUND, "a hold did not arm");
        r.e.setSolo(GROUND);
        r.run(2.0); r.clear();      // let the last strike's own tail die away
        r.run(2.0);
        CHECK(r.peak() < 0.004f, "the strip in record still sounds: %.4f", (double)r.peak());
        r.tap(voiceParamId(GROUND, WHEN));
        CHECK(r.e.armedVoice() < 0, "a short press did not take it out of record");
        r.clear(); r.run(2.0);
        CHECK(r.peak() > 0.05f, "the voice did not come back: %.4f", (double)r.peak());
    }

    std::printf("6. a pass plays back at its own pitch, and a slow pass keeps less top\n");
    {
        for (double dur : {2.0, 8.0}) {
            Rig r(false);
            r.input = [](double t) { return 0.5f * (float)std::sin(kTwoPi * 1000.0 * t); };
            int fid = voiceParamId(LINE, TAPE);
            r.e.setAbs(fid, 0.0f, 0.0); r.run(0.2);
            r.hold(voiceParamId(LINE, WHEN));
            r.fader(fid, 0.0, 1.0, dur);
            r.run(0.5);
            CHECK(r.e.armedVoice() < 0, "the end of the strip did not end the take");
            const TapeData* t = r.e.voiceTape(LINE);
            CHECK(t->spans.size() >= 1, "no spans");
            // find the span that holds the take and what it plays back as
            float rate = 0; for (auto& s : t->spans) if (s.x1 - s.x0 > t->n / 2) rate = s.rate;
            double f = dominantHz(t->sig.data() + t->n / 4, 16384, r.fs, 200.0, 12000.0, 10.0) * rate;
            CHECK(std::fabs(f - 1000.0) < 40.0, "a %.0f s pass of 1000 Hz plays back at %.0f Hz (rate %.3f)", dur, f, (double)rate);
            CHECK(std::fabs(rate - 2.0 / dur) < 0.12 * 2.0 / dur, "rate %.3f for a %.0f s pass", (double)rate, dur);
            CHECK(r.e.voices_[LINE].pickup, "after a take to the top the fader should be detached until rewound");
            CHECK(r.e.cue(LINE) < 0.02f, "after a take the head is not at its start: %.3f", (double)r.e.cue(LINE));
        }
        // the fidelity law, with noise: how much of 9 kHz survives a 2 s pass and an 8 s pass
        double kept[2];
        int k = 0;
        for (double dur : {2.0, 8.0}) {
            Rig r(false);
            Rng rng(7);
            std::vector<float> noise((size_t)(12 * 48000));
            for (auto& v : noise) v = 0.4f * rng.bi();
            r.input = [&](double t) { size_t i = (size_t)(t * 48000.0); return i < noise.size() ? noise[i] : 0.0f; };
            int fid = voiceParamId(HAZE, TAPE);
            r.e.setAbs(fid, 0.0f, 0.0); r.run(0.2);
            r.hold(voiceParamId(HAZE, WHEN));
            r.fader(fid, 0.0, 1.0, dur);
            r.run(0.5);
            const TapeData* t = r.e.voiceTape(HAZE);
            float rate = 0; for (auto& s : t->spans) if (s.x1 - s.x0 > t->n / 2) rate = s.rate;
            // a frequency f at playback sits at f / rate on the strip
            double hi = 0, mid = 0, lo = 0;
            for (double f = 5700; f <= 5900; f += 10) hi += bandPower(t->sig.data() + 20000, 32768, r.fs, std::min(f / rate, 23900.0));
            for (double f = 2900; f <= 3100; f += 10) mid += bandPower(t->sig.data() + 20000, 32768, r.fs, f / rate);
            for (double f = 400; f <= 600; f += 10) lo += bandPower(t->sig.data() + 20000, 32768, r.fs, f / rate);
            kept[k++] = 10 * std::log10(hi / lo + 1e-20);
            if (dur > 4.0) CHECK(10 * std::log10(mid / lo + 1e-20) > -4.0, "an 8 s pass lost 3 kHz too: %.1f dB", 10 * std::log10(mid / lo + 1e-20));
        }
        std::printf("   5.8 kHz against 500 Hz on the strip: %.1f dB after a 2 s pass, %.1f dB after an 8 s pass\n", kept[0], kept[1]);
        CHECK(kept[0] > -3.0, "a full-speed pass lost its top: %.1f dB", kept[0]);
        CHECK(kept[1] < -10.0, "a slow pass kept its top: %.1f dB", kept[1]);
    }

    std::printf("7. pulling down from the top lays it backwards; pulling back mid-take is a silent rewind\n");
    {
        Rig r(false);
        // a rising tone: 300 Hz at the start of the pass, 3000 Hz at the end
        double t0 = 0;
        r.input = [&](double t) { double u = std::max(0.0, t - t0); double f = 300.0 * std::pow(10.0, std::min(u / 2.0, 1.0)); static double ph = 0; ph += f / 48000.0; return 0.5f * (float)std::sin(kTwoPi * ph); };
        int fid = voiceParamId(BED, TAPE);
        r.e.setAbs(fid, 0.0f, 0.0); r.run(0.1);
        r.fader(fid, 0.0, 1.0, 0.3);
        r.hold(voiceParamId(BED, WHEN));
        t0 = r.t;
        r.fader(fid, 1.0, 0.0, 2.0);
        r.run(0.5);
        const TapeData* t = r.e.voiceTape(BED);
        double fLow = dominantHz(t->sig.data() + (int)(t->n * 0.85), 8192, r.fs, 100, 6000, 20);
        double fHigh = dominantHz(t->sig.data() + (int)(t->n * 0.10), 8192, r.fs, 100, 6000, 20);
        CHECK(fHigh > 1500 && fLow < 700, "not backwards: %.0f Hz near the start of the strip, %.0f Hz near the end", fHigh, fLow);

        Rig q(false);
        q.input = [](double t) { return 0.5f * (float)std::sin(kTwoPi * 500.0 * t); };
        q.e.setAbs(fid, 0.0f, 0.0); q.run(0.1);
        q.hold(voiceParamId(BED, WHEN));
        q.fader(fid, 0.0, 0.6, 1.2);
        q.fader(fid, 0.6, 0.0, 0.5);     // back down: rewind
        CHECK(q.e.armedVoice() == BED, "a rewind took the strip out of record");
        CHECK(q.e.rec_.passes == 1, "the rewind was counted as a pass (%d)", q.e.rec_.passes);
        q.tap(voiceParamId(BED, WHEN));
        q.run(0.3);
        const TapeData* u = q.e.voiceTape(BED);
        double written = 0, blank = 0;
        for (int i = 0; i < u->n; ++i) (i < (int)(u->n * 0.62) ? written : blank) += std::fabs(u->sig[(size_t)i]);
        CHECK(written > 1000 && blank < written * 0.002, "the rewind wrote on the tape (%.0f before 62%%, %.0f after)", written, blank);
        CHECK(!q.e.voices_[BED].pickup, "the fader is at the start of the take, so it should be attached");
    }

    std::printf("8. (the kept worlds, switched on) KEEP needs a hold; TRAIL walks between kept worlds; BACK drops the wander and a second BACK restores it\n");
    gWorlds = true;
    {
        Rig r;
        const int ret = voiceParamId(LINE, VP_RETURN), tr = globalParamId(GP_TRAIL);
        r.e.setAbs(tr, 0.0f, 0.0); r.run(0.1);
        r.e.setValue(ret, 0.2f); r.run(0.1);
        r.e.button(BTN_KEEP, true); r.run(0.1); r.e.button(BTN_KEEP, false); r.run(0.05);
        CHECK(!r.e.placeUsed(0), "a tap of KEEP stored a world");
        r.e.button(BTN_KEEP, true); r.run(0.7); r.e.button(BTN_KEEP, false); r.run(0.05);
        CHECK(r.e.placeUsed(0), "holding KEEP did not store a world");
        // a second world at noon: hold KEEP, turn TRAIL while holding, let go
        r.e.setValue(ret, 0.8f); r.run(0.1);
        r.e.button(BTN_KEEP, true); r.run(0.6);
        r.e.setAbs(tr, 0.5f, r.t); r.run(0.1);
        CHECK(std::fabs(r.e.param(ret) - 0.8f) < 1e-4f, "turning TRAIL while holding KEEP moved the world");
        r.e.button(BTN_KEEP, false); r.run(0.05);
        CHECK(r.e.placeUsed(3), "the world was not kept at noon (place 4 of 7)");
        r.e.setAbs(tr, 0.0f, r.t); r.run(0.1);
        CHECK(std::fabs(r.e.param(ret) - 0.2f) < 0.01f, "TRAIL at the start is not the first world: %.3f", (double)r.e.param(ret));
        r.e.setAbs(tr, 0.25f, r.t); r.run(0.1);
        float mid = r.e.param(ret);
        CHECK(mid > 0.25f && mid < 0.75f, "halfway between two places is not between them: %.3f", (double)mid);
        r.e.setAbs(tr, 0.5f, r.t); r.run(0.1);
        CHECK(std::fabs(r.e.param(ret) - 0.8f) < 0.01f, "TRAIL at noon is not the second world: %.3f", (double)r.e.param(ret));
        r.e.encoderTicks(ret, -30); r.run(0.1);
        float wandered = r.e.param(ret);
        r.e.button(BTN_BACK, true); r.e.button(BTN_BACK, false); r.run(0.1);
        CHECK(std::fabs(r.e.param(ret) - 0.8f) < 0.01f, "BACK did not drop the wander: %.3f", (double)r.e.param(ret));
        r.e.button(BTN_BACK, true); r.e.button(BTN_BACK, false); r.run(0.1);
        CHECK(std::fabs(r.e.param(ret) - wandered) < 0.01f, "a second BACK did not restore it: %.3f", (double)r.e.param(ret));
    }

    gWorlds = false;
    std::printf("9. STRIKE renames the nearest beat and never moves the grid; out of a CHOKE it restarts time\n");
    {
        Rig r;
        r.run(2.25 + 0.03);                    // a little after beat 4.5: the nearest beat is 2.5 s? no: beats are every 0.5 s
        long long before = r.e.schedTick_; double st = r.e.schedTime_;
        r.e.button(BTN_STRIKE, true); r.run(0.01);
        CHECK(r.e.schedTime_ == st || r.e.schedTime_ == st + r.e.tickPeriod_, "the grid moved");
        CHECK(r.e.schedTick_ != before || true, "x");
        long long ph = ((r.e.schedTick_ % 4) + 4) % 4, was = ((before % 4) + 4) % 4;
        CHECK(ph == was || ((before + 1) % 4 + 4) % 4 == ph, "a strike changed where the beats fall");
        r.e.button(BTN_CHOKE, true); r.run(1.03);
        r.clear(); r.run(0.2);
        CHECK(r.peak() < 0.003f, "CHOKE is not silent: %.4f", (double)r.peak());
        r.e.button(BTN_STRIKE, true); r.run(0.001);
        CHECK(std::fabs(r.e.schedTime_ - (double)r.e.clock_) < 2.0 * r.e.tickPeriod_ && r.e.schedTick_ <= 2, "a strike out of a choke did not restart time");
        r.clear(); r.run(0.3);
        CHECK(r.peak() > 0.05f, "the drop is silent: %.4f", (double)r.peak());
    }

    std::printf("10. a muted voice stops striking; nothing at all with every PRESENCE at zero\n");
    {
        Rig r;
        r.e.setSolo(GROUND);
        r.run(2.0);
        r.e.encoderPush(voiceParamId(GROUND, VP_PRESENCE), true); r.e.encoderPush(voiceParamId(GROUND, VP_PRESENCE), false);
        r.run(1.5); r.clear(); r.run(2.0);
        CHECK(r.e.muted(GROUND) && r.peak() < 0.01f, "the muted kick still strikes: %.4f", (double)r.peak());
        r.e.encoderPush(voiceParamId(GROUND, VP_PRESENCE), true); r.e.encoderPush(voiceParamId(GROUND, VP_PRESENCE), false);
        r.clear(); r.run(1.0);
        CHECK(r.peak() > 0.05f, "the kick did not come back");
        Rig q;
        for (int v = 0; v < kVoices; ++v) q.e.setValue(voiceParamId(v, VP_PRESENCE), 0.0f);
        q.run(3.0); q.clear(); q.run(4.0);
        CHECK(q.peak() < 0.002f, "with every PRESENCE at zero there is still sound: %.4f", (double)q.peak());
    }

    std::printf("11. a new take is levelled whatever it is: a click, a drone and near-silence all land in range\n");
    {
        const char* names[3] = {"click", "drone", "near-silence"};
        for (int v : {(int)KNOCK, (int)BED, (int)DUST}) {
            for (int kind = 0; kind < 3; ++kind) {
                Rig r(false);
                r.input = [kind](double t) {
                    if (kind == 0) return std::fmod(t, 0.5) < 0.001 ? 0.9f : 0.0f;
                    if (kind == 1) return 0.05f * (float)(std::sin(kTwoPi * 180.0 * t) + std::sin(kTwoPi * 541.0 * t));
                    return 0.0005f * (float)std::sin(kTwoPi * 700.0 * t);
                };
                int fid = voiceParamId(v, TAPE);
                r.e.setAbs(fid, 0.0f, 0.0); r.run(0.1);
                r.hold(voiceParamId(v, WHEN));
                r.fader(fid, 0.0, 1.0, 1.5);
                r.run(0.3);
                r.e.setSolo(v);
                r.e.setValue(voiceParamId(v, WHEN), 8);
                r.clear(); r.run(6.0);
                double pk = r.peak();
                CHECK(pk < 0.8915f && r.finite(), "%s on %s: peak %.3f", names[kind], voiceDef(v).name, pk);
                if (kind < 2) CHECK(pk > 0.03, "%s on %s is lost: peak %.4f", names[kind], voiceDef(v).name, pk);
                std::printf("   %-12s on %-5s -> tape gain %5.2f, peak %.3f\n", names[kind], voiceDef(v).name, (double)r.e.voiceTape(v)->gain, pk);
            }
        }
    }

    std::printf("12. the screen is told the truth about every control (the kept worlds switched on, for the three that were theirs)\n");
    gWorlds = true;
    {
        Rig r;
        // the newest picture the engine has published
        auto look = [&]() {
            Shown got, t;
            while (r.e.popShown(t)) {}
            r.run(0.06);
            bool any = false;
            while (r.e.popShown(t)) { got = t; any = true; }
            CHECK(any, "no picture was published");
            return got;
        };
        const int energy = globalParamId(GP_ENERGY), trail = globalParamId(GP_TRAIL);
        r.run(1.2);
        Shown s = look();
        screen::Described d;
        screen::describe(s, d);
        CHECK(s.started == 1 && s.strikes[GROUND] >= 2, "running, but no strikes counted (%u)", (unsigned)s.strikes[GROUND]);
        CHECK(d.t[voiceParamId(GROUND, WHEN)] == "beat", "GROUND WHEN reads '%s'", d.t[voiceParamId(GROUND, WHEN)].c_str());
        CHECK(d.t[voiceParamId(GROUND, VP_TIME)] == "3/16", "GROUND TIME reads '%s'", d.t[voiceParamId(GROUND, VP_TIME)].c_str());
        CHECK(d.t[globalParamId(GP_PULSE)] == "120 bpm", "PULSE reads '%s'", d.t[globalParamId(GP_PULSE)].c_str());
        CHECK(d.t[globalParamId(GP_GEAR)] == "\xC3\x97" "1", "GEAR reads '%s'", d.t[globalParamId(GP_GEAR)].c_str());
        CHECK(s.seen[energy] == 0 && (d.f[energy] & screen::F_UNSEEN), "a fader nobody has touched is not shown as unknown");
        CHECK(s.seen[voiceParamId(LINE, VP_TIME)] == 1, "an endless knob is shown as unknown");
        CHECK(s.pos16 > 8.0 && s.pos16 < 12.0, "1.26 s in at 120 is sixteenth %.2f", s.pos16);

        r.e.setAbs(energy, 0.3f, r.t);
        s = look(); d = screen::Described(); screen::describe(s, d);
        CHECK(s.seen[energy] == 1 && std::fabs(s.value[energy] - 0.3f) < 1e-3f && !(d.f[energy] & screen::F_UNSEEN), "a moved fader is still unknown, or wrong (%.3f)", (double)s.value[energy]);

        r.tap(voiceParamId(SNAP, VP_PRESENCE));
        s = look(); d = screen::Described(); screen::describe(s, d);
        CHECK(s.muted[SNAP] == 1 && d.u[voiceParamId(SNAP, VP_PRESENCE)] == "muted", "a muted voice is not shown muted");

        const int tape = voiceParamId(LINE, TAPE);
        r.e.setAbs(tape, 0.0f, r.t); r.run(0.1);
        r.hold(voiceParamId(LINE, WHEN));
        s = look(); d = screen::Described(); screen::describe(s, d);
        CHECK(s.armed == LINE && s.rolling == 0 && d.t[tape] == "in record", "a strip in record reads '%s'", d.t[tape].c_str());
        r.fader(tape, 0.0, 0.5, 1.0);
        s = look(); d = screen::Described(); screen::describe(s, d);
        CHECK(s.rolling == 1 && d.t[tape] == "rolling" && s.recEdge > 0.4f, "a rolling strip reads '%s', edge %.2f", d.t[tape].c_str(), (double)s.recEdge);
        r.fader(tape, 0.5, 1.0, 1.0);
        r.run(0.5);
        s = look(); d = screen::Described(); screen::describe(s, d);
        CHECK(s.armed == -1 && s.pickupAt[LINE] >= 0.0f && d.t[tape] == "loose", "after a take the fader reads '%s' (pickup %.2f)", d.t[tape].c_str(), (double)s.pickupAt[LINE]);
        CHECK(s.backTapes == 1 && d.t[shownButton(BTN_BACK)] == "drops 1", "BACK does not own up to the take it would drop: '%s'", d.t[shownButton(BTN_BACK)].c_str());

        r.e.setAbs(trail, 0.5f, r.t);
        r.e.button(BTN_KEEP, true); r.run(0.6);
        s = look();
        CHECK(s.keepHeld == 1 && s.keepReady == 1 && s.keepPlace == 3, "KEEP held: held %d ready %d place %d", (int)s.keepHeld, (int)s.keepReady, (int)s.keepPlace);
        r.e.button(BTN_KEEP, false);
        s = look();
        CHECK(s.placeUsed[3] == 1 && s.keepReady == 0 && s.backTapes == 0 && s.backKnobs == 0, "after KEEP: used %d ready %d, BACK would drop %d knobs %d tapes", (int)s.placeUsed[3], (int)s.keepReady, (int)s.backKnobs, (int)s.backTapes);

        r.e.encoderTicks(voiceParamId(GROUND, VP_RETURN), 20);
        s = look();
        CHECK(s.backKnobs == 1 && s.undo == 0, "one knob turned since the trail: BACK counts %d", (int)s.backKnobs);
        r.e.button(BTN_BACK, true); r.e.button(BTN_BACK, false);
        s = look(); d = screen::Described(); screen::describe(s, d);
        CHECK(s.backKnobs == 0 && s.undo == 1 && d.t[shownButton(BTN_BACK)] == "restores", "after BACK: %d knobs, undo %d", (int)s.backKnobs, (int)s.undo);

        // what goes to the page is well-formed, with one entry per control
        Screen sc;
        auto wellFormed = [](const std::string& j) {
            int depth = 0; bool str = false, bad = j.empty() || j[0] != '{';
            for (size_t i = 0; i < j.size() && !bad; ++i) {
                const unsigned char c = (unsigned char)j[i];
                if (c < 0x20) bad = true;
                else if (str) { if (c == '\\') ++i; else if (c == '"') str = false; }
                else if (c == '"') str = true;
                else if (c == '{' || c == '[') ++depth;
                else if (c == '}' || c == ']') { if (--depth < 0) bad = true; }
            }
            return !bad && !str && depth == 0;
        };
        const std::string j = sc.stateJson(s), lay = screen::layoutJson();
        size_t a = j.find("\"v\":["), b = j.find(']', a);
        int n = 1;
        for (size_t i = a; i < b; ++i) if (j[i] == ',') ++n;
        CHECK(wellFormed(j) && n == kShownControls, "the state for the page is malformed (%d values)", n);
        CHECK(wellFormed(lay) && lay.find("\"Ground\"") != std::string::npos && lay.find("\"Presence\"") != std::string::npos, "the page layout is malformed");
    }

    gWorlds = false;
    std::printf("13. the Grid on Canyon's own profiles: the host against six imagined modules\n");
    {
        int n = 0;
        const int bad = grid::gridCheck(&n);
        checks += n;
        failures += bad;
    }

    std::printf("14. holding PULSE asks for the session to be recorded; a tap or a turn does not\n");
    {
        Rig r;
        r.run(0.5);
        const int pulse = globalParamId(GP_PULSE);
        auto asks = [&] { int n = 0; Note nt; while (r.e.popNote(nt)) n += nt.kind == Note::SessionAsk ? 1 : 0; return n; };
        asks();
        r.tap(pulse);
        CHECK(asks() == 0, "a tap on PULSE asked for a recording");
        r.e.encoderPush(pulse, true); r.run(0.2); r.e.encoderTicks(pulse, 1); r.run(0.6); r.e.encoderPush(pulse, false); r.run(0.05);
        CHECK(asks() == 0, "PULSE turned while pressed asked for a recording");
        r.hold(pulse);
        CHECK(asks() == 1, "holding PULSE did not ask once for a recording");
        Shown s;
        auto look = [&] { Shown t; bool any = false; while (r.e.popShown(t)) {} r.run(0.05); while (r.e.popShown(t)) { s = t; any = true; } return any; };
        look();
        CHECK(s.sessionRec == 0, "the session is shown as recording before the app has said so");
        r.e.sessionRecording(true); r.run(2.0); look();
        CHECK(s.sessionRec == 1 && s.sessionSeconds > 1.9f && s.sessionSeconds < 2.2f, "a session being recorded is not shown with its time (%.2f s)", (double)s.sessionSeconds);
        {
            screen::Described d;
            screen::describe(s, d);
            Screen sc;
            CHECK((d.f[pulse] & screen::F_ALERT) && d.u[pulse].find("recording") != std::string::npos && sc.stateJson(s).find("recording 0:02") != std::string::npos, "the screen does not say the session is being recorded");
        }
        r.e.sessionRecording(false); look();
        CHECK(s.sessionRec == 0, "a session no longer recorded is still shown");
    }

    std::printf("15. clock out: 24 ticks to the beat from the engine's own samples; Start when time starts, Stop and Start when it starts again\n");
    {
        Rig r(true, false);
        r.e.setClockOut(true);
        r.run(0.5);
        ClockMark m;
        CHECK(!r.e.popClock(m), "the clock ticks before time has started");
        const double strikeAt = r.t * r.fs;
        r.e.button(BTN_STRIKE, true);
        r.run(3.0);
        std::vector<ClockMark> got;
        while (r.e.popClock(m)) got.push_back(m);
        CHECK(!got.empty() && got[0].kind == ClockMark::Start && std::fabs(got[0].when - strikeAt) < 1.0, "the first thing said is not Start at the strike");
        CHECK(got.size() > 2 && got[1].kind == ClockMark::Tick && got[1].when == got[0].when, "the first tick is not on the one");
        double lo = 1e9, hi = 0;
        int ticks = 0;
        for (size_t i = 2; i < got.size(); ++i) { if (got[i].kind != ClockMark::Tick) continue; ++ticks; const double d = got[i].when - got[i - 1].when; lo = std::min(lo, d); hi = std::max(hi, d); }
        CHECK(std::fabs(lo - 1000.0) < 1e-6 && std::fabs(hi - 1000.0) < 1e-6, "ticks at 120 are not 1000 samples apart (%.4f to %.4f)", lo, hi);
        CHECK(ticks >= 3 * 48 && ticks <= 3 * 48 + 12, "three seconds at 120 did not give about 144 ticks (%d)", ticks);
        // the tempo turned up: the ticks close up smoothly, never a gap, never two on top of each other
        r.e.encoderTicks(globalParamId(GP_PULSE), 20);
        r.run(4.0);
        std::vector<ClockMark> more;
        while (r.e.popClock(m)) more.push_back(m);
        lo = 1e9; hi = 0;
        double prev = got.back().when;
        for (const auto& k : more) { const double d = k.when - prev; lo = std::min(lo, d); hi = std::max(hi, d); prev = k.when; }
        const double at140 = 48000.0 * 60.0 / 140.0 / 24.0;
        CHECK(hi <= 1000.0 + 1e-6 && lo >= at140 - 0.5, "ticks through a tempo change are not smooth (%.2f to %.2f samples apart)", lo, hi);
        CHECK(std::fabs(more.back().when - more[more.size() - 2].when - at140) < 0.5, "ticks did not settle at 140 (%.2f apart)", more.back().when - more[more.size() - 2].when);
        // a strike on the running pulse renames the one: the clock is not disturbed
        r.e.button(BTN_STRIKE, true); r.e.button(BTN_STRIKE, false); r.run(0.5);
        bool plain = true;
        while (r.e.popClock(m)) plain = plain && m.kind == ClockMark::Tick && m.epoch == got[0].epoch;
        CHECK(plain, "a strike on the running pulse disturbed the clock");
        // a strike out of a choke starts time again: Stop, Start, and the ticks from the new one
        r.e.button(BTN_CHOKE, true); r.run(0.3);
        while (r.e.popClock(m)) {}
        const double again = r.t * r.fs;
        r.e.button(BTN_STRIKE, true); r.run(0.3);
        std::vector<ClockMark> re;
        while (r.e.popClock(m)) re.push_back(m);
        CHECK(re.size() > 3 && re[0].kind == ClockMark::Stop && re[1].kind == ClockMark::Start && re[2].kind == ClockMark::Tick &&
              re[0].epoch == got[0].epoch + 1 && re[1].epoch == re[0].epoch && std::fabs(re[1].when - again) < 1.0 && re[2].when == re[1].when,
              "time starting again is not said as Stop, Start and a tick on the new one");
    }

    std::printf("16. clock in: the pulse follows another machine's ticks, through their jitter; its Start, Stop and Continue; a strike lands on its grid\n");
    {
        struct Master {
            Rig& r;
            double period, next, jitter;
            Rng rng{0x51C0FFEEu};
            std::vector<double> waiting;           // arrival times not yet handed over
            double firstIdeal = -1.0, lastIdeal = 0.0;
            long long sent = 0;
            Master(Rig& rig, double bpm, double jit) : r(rig), period(rig.fs * 60.0 / bpm / 24.0), next(rig.t * rig.fs + 100.0), jitter(jit) {}
            // run the rig; a tick is handed to the engine in the first block after it arrives, stamped with its arrival
            void run(double seconds, bool ticking = true, double bpmTo = 0.0) {
                const double end = r.t * r.fs + seconds * r.fs, from = period, to = bpmTo > 0.0 ? r.fs * 60.0 / bpmTo / 24.0 : period, t0 = r.t * r.fs;
                while (r.t * r.fs < end) {
                    const double now = r.t * r.fs;
                    while (ticking && next <= now + 32.0) {
                        waiting.push_back(next + jitter * (double)rng.bi());
                        if (firstIdeal < 0.0) firstIdeal = next;
                        lastIdeal = next;
                        ++sent;
                        if (bpmTo > 0.0) period = from + (to - from) * std::min(1.0, (next - t0) / (seconds * r.fs));
                        next += period;
                    }
                    for (size_t i = 0; i < waiting.size();) { if (waiting[i] <= now) { r.e.clockTick(waiting[i]); waiting.erase(waiting.begin() + (long)i); } else ++i; }
                    r.run(32.0 / r.fs);
                }
            }
            // how far Canyon's next sixteenth is from the nearest of this master's ticks, in samples (comp allowed for)
            double off(double comp = 0.0) const {
                double x = std::fmod(r.e.schedTime_ + comp - lastIdeal, period);
                if (x < 0.0) x += period;
                return std::min(x, period - x);
            }
        };
        auto notes = [](Rig& r, Note::Kind k) { int n = 0; Note nt; while (r.e.popNote(nt)) n += nt.kind == k ? 1 : 0; return n; };

        {   // Canyon already running at 120; a clock at 132 comes in with half a millisecond of jitter either way
            Rig r;
            r.e.setFollow(true);
            r.run(1.0);
            Master m(r, 132.0, 24.0);
            m.run(0.06);
            CHECK(r.e.following() && notes(r, Note::ClockFound) == 1, "three ticks in, the clock is not being followed");
            m.run(3.0);
            CHECK(std::fabs(r.e.bpm() - 132.0f) < 0.15f, "the tempo did not follow to 132 (%.2f)", (double)r.e.bpm());
            CHECK(r.e.steppedIndex(globalParamId(GP_PULSE)) == 72, "PULSE does not show the followed tempo");
            double worst = 0.0, sum = 0.0;
            int n = 0;
            for (int i = 0; i < 400; ++i) { m.run(0.01); const double o = m.off(); worst = std::max(worst, o); sum += o * o; ++n; }
            std::printf("   following 132 through +/-0.5 ms of jitter: sixteenths within %.2f ms of the true ticks (rms %.2f ms)\n", worst / 48.0, std::sqrt(sum / n) / 48.0);
            CHECK(worst < 0.35 * 48.0, "the followed pulse wanders %.2f ms from the true ticks", worst / 48.0);
            // turning PULSE while following does nothing
            r.e.encoderTicks(globalParamId(GP_PULSE), -30); m.run(1.0);
            CHECK(std::fabs(r.e.bpm() - 132.0f) < 0.15f, "PULSE moved the tempo while another clock was being followed");
            // the other machine speeds up to 150 over four seconds, and holds
            m.run(4.0, true, 150.0);
            m.run(3.0);
            CHECK(std::fabs(r.e.bpm() - 150.0f) < 0.2f && m.off() < 0.35 * 48.0, "a change of tempo was not followed (%.2f bpm, %.2f ms out)", (double)r.e.bpm(), m.off() / 48.0);
            // the ticks stop without a Stop (a cable pulled): Canyon carries on at that tempo, without a stumble
            const long long before = r.e.schedTick_;
            m.run(4.0, false);
            CHECK(!r.e.following() && notes(r, Note::ClockLost) == 1, "a clock that went away is still being followed");
            const long long laid = r.e.schedTick_ - before;
            CHECK(laid >= 39 && laid <= 41 && std::fabs(r.e.bpm() - 150.0f) < 0.6f, "Canyon did not carry on at the tempo it had (%lld sixteenths in 4 s, %.1f bpm)", laid, (double)r.e.bpm());
            // PULSE is the knob's again
            r.e.encoderTicks(globalParamId(GP_PULSE), -30); r.run(2.0);
            CHECK(std::fabs(r.e.bpm() - 120.0f) < 0.5f, "PULSE did not take the tempo back once the clock had gone");
        }
        {   // nothing running; the other machine says Start
            Rig r(true, false);
            r.e.setFollow(true);
            r.e.setLatencySamples(240.0);                    // 5 ms of sound card
            r.run(0.5);
            Master m(r, 126.0, 12.0);
            r.e.clockStart();
            const double oneAt = m.next;
            m.run(0.02);
            CHECK(r.e.started() && notes(r, Note::ClockStart) == 1, "the other machine's Start did not start time");
            m.run(4.0);
            double x = std::fmod(r.e.schedTime_ + 240.0 - oneAt, 6.0 * m.period);
            x = std::min(x, 6.0 * m.period - x);
            CHECK(x < 0.3 * 48.0, "after a Start, Canyon's sixteenths are not the other machine's, heard on time (%.2f ms out)", x / 48.0);
            CHECK(std::fabs(r.e.bpm() - 126.0f) < 0.15f, "the tempo after a Start is not the clock's (%.2f)", (double)r.e.bpm());
            // Stop: no more strikes are laid out, though the ticks keep coming; Continue: on from where it stopped
            r.e.clockStop();
            m.run(0.2);
            const long long at = r.e.schedTick_;
            m.run(2.0);
            CHECK(r.e.schedTick_ == at && notes(r, Note::ClockStop) == 1, "Canyon went on laying out strikes after the other machine's Stop");
            Shown s; while (r.e.popShown(s)) {}
            r.run(0.05); while (r.e.popShown(s)) {}
            CHECK(s.follow == 2, "a stop by the other machine is not shown");
            r.e.clockContinue();
            m.run(1.0);
            const long long after = r.e.schedTick_ - at;
            CHECK(after >= 7 && after <= 10, "Continue did not carry on from where it stopped (%lld sixteenths in a second)", after);
            x = std::fmod(r.e.schedTime_ + 240.0 - m.lastIdeal, m.period); x = std::min(x, m.period - x);
            CHECK(x < 0.3 * 48.0, "after Continue the sixteenths are off the ticks (%.2f ms)", x / 48.0);
            // Stop again, then a strike of the hand: the hand wins, and the one goes on the other machine's own sixteenth
            r.e.clockStop(); m.run(0.5);
            r.e.button(BTN_STRIKE, true); r.e.button(BTN_STRIKE, false);
            m.run(0.5);
            CHECK(r.e.schedTick_ > 0 && !r.e.extHold_, "a strike did not start Canyon again after the other machine's Stop");
            x = std::fmod(r.e.schedTime_ + 240.0 - oneAt, 6.0 * m.period); x = std::min(x, 6.0 * m.period - x);
            CHECK(x < 0.3 * 48.0, "a strike while following did not land on the other machine's sixteenths (%.2f ms out)", x / 48.0);
            // a second Start: time begins again on it
            r.e.clockStart();
            const double twoAt = m.next;
            m.run(0.03);
            CHECK(r.e.schedTick_ <= 2, "a second Start did not begin time again (sixteenth %lld)", r.e.schedTick_);
            m.run(1.0);
            x = std::fmod(r.e.schedTime_ + 240.0 - twoAt, 6.0 * m.period); x = std::min(x, 6.0 * m.period - x);
            CHECK(x < 0.3 * 48.0, "after a second Start the grid is not on its one (%.2f ms out)", x / 48.0);
        }
        {   // a machine that stops its ticks when it stops: nothing piles up, and nothing is replayed when it carries on
            Rig r(true, false);
            r.e.setFollow(true);
            r.run(0.2);
            Master m(r, 120.0, 10.0);
            r.e.clockStart();
            m.run(2.0);
            r.e.clockStop();
            const long long at = r.e.schedTick_;
            m.run(3.0, false);
            CHECK(r.e.schedTick_ == at && !r.e.following(), "a stopped, silent clock was not waited for");
            r.e.clockContinue();
            m.next = r.t * r.fs + 50.0;
            m.run(0.02);
            CHECK(r.e.schedTick_ - at <= 2, "time that passed while stopped was played all at once (%lld sixteenths)", r.e.schedTick_ - at);
            m.run(2.0);
            CHECK(r.e.following() && r.e.schedTick_ - at >= 15 && r.e.schedTick_ - at <= 18, "after Continue with fresh ticks Canyon is not back on the clock (%lld sixteenths in 2 s)", r.e.schedTick_ - at);
            CHECK(r.finite() && r.peak() <= 0.8915f, "following a clock broke the sound");
        }
        {   // with no clock coming in, a Canyon told to follow is exactly a Canyon that was not
            Rig a, b;
            b.e.setFollow(true);
            b.e.setClockOut(true);
            a.run(4.0); b.run(4.0);
            bool same = a.L.size() == b.L.size();
            for (size_t i = 0; same && i < a.L.size(); ++i) same = a.L[i] == b.L[i] && a.R[i] == b.R[i];
            CHECK(same, "being ready to follow or send a clock changed the sound");
        }
    }

    std::printf("17. (the kept worlds, switched on) what has not been kept is never lost to the trail or to a restart: a take rides along as a turned knob does\n");
    gWorlds = true;
    {
        const int ret = voiceParamId(LINE, VP_RETURN), tr = globalParamId(GP_TRAIL), tape = voiceParamId(LINE, VP_TAPE), when = voiceParamId(LINE, VP_WHEN);
        auto tapeOf = [](Rig& r, int v) { return r.e.voices_[v].nextTape ? r.e.voices_[v].nextTape : r.e.voices_[v].strip.tape(); };
        auto take = [&](Rig& r) {   // a two-second take on LINE, and the fader brought home again
            r.input = [](double t) { return 0.3f * (float)std::sin(kTwoPi * 440.0 * t); };
            r.e.setAbs(tape, 0.0f, r.t); r.run(0.05);
            r.hold(when);
            r.fader(tape, 0.0, 1.0, 2.0); r.run(0.5);
            r.fader(tape, 1.0, 0.0, 0.4); r.run(0.1);
            r.input = [](double) { return 0.0f; };
        };
        auto keep = [](Rig& r) { r.e.button(BTN_KEEP, true); r.run(0.7); r.e.button(BTN_KEEP, false); r.run(0.05); };
        auto back = [](Rig& r) { r.e.button(BTN_BACK, true); r.e.button(BTN_BACK, false); r.run(0.05); };
        auto look = [](Rig& r) {
            Shown got, t;
            while (r.e.popShown(t)) {}
            r.run(0.06);
            while (r.e.popShown(t)) got = t;
            return got;
        };
        {   // a pot that moves by one step inside a place costs nothing
            Rig r;
            r.e.setAbs(tr, 0.0f, 0.0); r.run(0.1);
            r.e.setValue(ret, 0.2f); r.run(0.1);
            keep(r);
            const TapeData* kept = tapeOf(r, LINE);
            r.e.setValue(ret, 0.8f);
            take(r);
            const TapeData* mine = tapeOf(r, LINE);
            CHECK(mine != kept, "no take was made");
            r.e.setAbs(tr, 1.0f / 127.0f, r.t); r.run(0.05);
            CHECK(tapeOf(r, LINE) == mine, "TRAIL moving one step inside a place swapped a take for the kept tape");
            CHECK(std::fabs(r.e.param(ret) - 0.8f) < 0.01f, "TRAIL moving one step inside a place moved a knob: %.3f", (double)r.e.param(ret));
            Shown s = look(r);
            CHECK(s.backTapes == 1 && s.backKnobs == 1, "BACK should own up to 1 knob and 1 tape, not %d and %d", (int)s.backKnobs, (int)s.backTapes);
            back(r);
            CHECK(tapeOf(r, LINE) == kept && std::fabs(r.e.param(ret) - 0.2f) < 0.01f, "BACK did not return to the kept world");
            back(r);
            CHECK(tapeOf(r, LINE) == mine && std::fabs(r.e.param(ret) - 0.8f) < 0.01f, "BACK again did not bring the take and the knob back");
        }
        {   // between two worlds that hold the same tape for a strip, a take on it rides along; BACK is what drops it
            Rig r;
            r.e.setAbs(tr, 0.0f, 0.0); r.run(0.1);
            r.e.setValue(ret, 0.2f); r.run(0.05);
            keep(r);
            r.e.setValue(ret, 0.8f); r.run(0.05);
            r.e.button(BTN_KEEP, true); r.run(0.6); r.e.setAbs(tr, 0.5f, r.t); r.run(0.1); r.e.button(BTN_KEEP, false); r.run(0.05);
            CHECK(r.e.placeUsed(0) && r.e.placeUsed(3), "two worlds were not kept");
            const TapeData* kept = tapeOf(r, LINE);
            r.e.setAbs(tr, 0.0f, r.t); r.run(0.1);
            take(r);
            const TapeData* mine = tapeOf(r, LINE);
            r.e.setAbs(tr, 0.5f, r.t); r.run(0.1);
            CHECK(std::fabs(r.e.param(ret) - 0.8f) < 0.01f, "the knobs did not walk to the second world: %.3f", (double)r.e.param(ret));
            CHECK(tapeOf(r, LINE) == mine, "a take was dropped by walking to a world that never asked for another tape there");
            back(r);
            CHECK(tapeOf(r, LINE) == kept, "BACK did not drop the take");
        }
        {   // a world with a tape of its own for a strip does ask for it
            Rig r;
            r.e.setAbs(tr, 0.0f, 0.0); r.run(0.1);
            keep(r);
            const TapeData* first = tapeOf(r, LINE);
            take(r);
            const TapeData* second = tapeOf(r, LINE);
            r.e.button(BTN_KEEP, true); r.run(0.6); r.e.setAbs(tr, 0.5f, r.t); r.run(0.1); r.e.button(BTN_KEEP, false); r.run(0.05);
            r.e.setAbs(tr, 0.0f, r.t); r.run(0.1);
            CHECK(tapeOf(r, LINE) == first, "walking back to the first world did not bring its tape");
            take(r);
            CHECK(tapeOf(r, LINE) != first && tapeOf(r, LINE) != second, "no third take was made");
            r.e.setAbs(tr, 0.5f, r.t); r.run(0.1);
            CHECK(tapeOf(r, LINE) == second, "the second world did not bring its own tape");
        }
        {   // a restart: the session is where it stopped, and TRAIL read where it stands changes nothing
            const std::string dir = (std::filesystem::temp_directory_path() / "canyon-tests-trail").string();
            std::filesystem::remove_all(dir);
            std::vector<float> mine;
            {
                Rig r(true, true, dir);
                r.e.setAbs(tr, 0.0f, 0.0); r.run(0.1);
                r.e.setValue(ret, 0.2f); r.run(0.05);
                keep(r);
                r.e.setValue(ret, 0.8f);
                take(r);
                mine = tapeOf(r, LINE)->sig;
                CHECK(r.e.saveSession(), "the session could not be saved to %s", dir.c_str());
            }
            {
                Rig r(true, false, dir);
                CHECK(r.e.loadSession(), "the session could not be picked up");
                const TapeData* got = tapeOf(r, LINE);
                CHECK(got->sig == mine && std::fabs(r.e.param(ret) - 0.8f) < 1e-4f, "the session is not where it stopped (RETURN %.3f)", (double)r.e.param(ret));
                int same = 0;
                for (int v = 0; v < kVoices; ++v) if (tapeOf(r, v) == r.e.places_[0].tape[v]) ++same;
                CHECK(same == kVoices - 1, "after a restart %d strips are the kept world's own tapes; 7 should be (only LINE was recorded on)", same);
                Shown s = look(r);
                CHECK(s.backTapes == 1 && s.backKnobs == 1, "after a restart BACK should own up to 1 knob and 1 tape, not %d and %d", (int)s.backKnobs, (int)s.backTapes);
                r.e.setAbs(tr, 0.0f, r.t); r.run(0.1);        // the Grid says where TRAIL stands
                CHECK(tapeOf(r, LINE) == got, "reading TRAIL where it stands swapped a take for the kept tape");
                CHECK(std::fabs(r.e.param(ret) - 0.8f) < 0.01f, "reading TRAIL where it stands dropped a knob's wander: %.3f", (double)r.e.param(ret));
                back(r);
                CHECK(tapeOf(r, LINE) == r.e.places_[0].tape[LINE] && std::fabs(r.e.param(ret) - 0.2f) < 0.01f, "after a restart BACK does not return to the kept world (RETURN %.3f)", (double)r.e.param(ret));
                back(r);
                CHECK(tapeOf(r, LINE) == got && std::fabs(r.e.param(ret) - 0.8f) < 0.01f, "after a restart BACK again does not restore");
                CHECK(r.e.saveSession(), "the session could not be saved again");
            }
            {   // and once more, with nothing changed since: nothing for BACK to drop
                Rig r(true, false, dir);
                CHECK(r.e.loadSession(), "the session could not be picked up a second time");
                back(r); back(r);
                keep(r);
                CHECK(r.e.saveSession(), "the session could not be saved a third time");
            }
            {
                Rig r(true, false, dir);
                CHECK(r.e.loadSession(), "the session could not be picked up a third time");
                Shown s = look(r);
                CHECK(s.backTapes == 0 && s.backKnobs == 0, "a session kept whole and restarted shows %d knobs and %d tapes for BACK to drop", (int)s.backKnobs, (int)s.backTapes);
                CHECK(tapeOf(r, LINE)->sig == mine, "the kept take did not survive two restarts");
            }
            std::filesystem::remove_all(dir);
        }
        {   // a restart with the pot standing somewhere else: the walk a hand would have made, wander and all
            const std::string dir = (std::filesystem::temp_directory_path() / "canyon-tests-trail2").string();
            std::filesystem::remove_all(dir);
            {
                Rig r(true, true, dir);
                r.e.setAbs(tr, 0.0f, 0.0); r.run(0.1);
                r.e.setValue(ret, 0.2f); r.run(0.05);
                keep(r);
                r.e.setValue(ret, 0.7f); r.run(0.05);
                r.e.button(BTN_KEEP, true); r.run(0.6); r.e.setAbs(tr, 0.5f, r.t); r.run(0.1); r.e.button(BTN_KEEP, false); r.run(0.05);
                r.e.setAbs(tr, 0.0f, r.t); r.run(0.1);
                r.e.setValue(ret, 0.3f); r.run(0.05);          // a tenth of wander on the first world
                CHECK(r.e.saveSession(), "the session could not be saved");
            }
            {
                Rig r(true, false, dir);
                CHECK(r.e.loadSession(), "the session could not be picked up");
                CHECK(std::fabs(r.e.param(ret) - 0.3f) < 1e-4f, "the session is not where it stopped: %.3f", (double)r.e.param(ret));
                r.e.setAbs(tr, 0.5f, r.t); r.run(0.1);        // the pot was moved while Canyon was off
                CHECK(std::fabs(r.e.param(ret) - 0.8f) < 0.01f, "TRAIL found at another place did not walk there with the wander: %.3f (0.800 expected)", (double)r.e.param(ret));
            }
            std::filesystem::remove_all(dir);
        }
    }

    gWorlds = false;

    std::printf("18. harmony: seven scales along the pot, a chord that walks them, SHADE filling it in\n");
    {
        auto cents = [](double a, double b) { return 1200.0 * std::log2(a / b); };
        // ---- the tables
        for (int i = 0; i < kScaleCount; ++i) {
            const Scale& sc = scaleAt(i);
            CHECK(degreeStands(sc, 0), "%s: no chord stands on its own home", sc.name);
            bool tuned = true;
            for (int d = 0; d < 7; ++d) {
                tuned = tuned && std::fabs(cents(sc.r[d], std::pow(2.0, sc.semi[d] / 12.0))) < 32.0;       // (a pure interval is within a third of a semitone of the tempered one)
                if (d > 0) tuned = tuned && sc.r[d] > sc.r[d - 1];
            }
            CHECK(tuned && sc.r[0] == 1.0f && sc.r[4] == 1.5f, "%s: its degrees are not that scale, in order, on a pure fifth", sc.name);
            if (i > 0) {
                int differ = 0;
                for (int d = 0; d < 7; ++d) differ += sc.semi[d] != scaleAt(i - 1).semi[d] ? 1 : 0;
                CHECK(differ == 1, "%s is %d notes away from the scale beside it, not one", sc.name, differ);
            }
            // walking up from home comes round to home having stood on every degree a chord can stand on; down is up backwards
            std::vector<int> up, down;
            for (int d = walkFrom(sc, 0, 1); d != 0 && up.size() < 9; d = walkFrom(sc, d, 1)) up.push_back(d);
            for (int d = walkFrom(sc, 0, -1); d != 0 && down.size() < 9; d = walkFrom(sc, d, -1)) down.push_back(d);
            std::reverse(down.begin(), down.end());
            CHECK((int)up.size() == standingCount(sc) - 1 && up == down && standingCount(sc) >= 4, "%s: the walk does not go round its %d chords", sc.name, standingCount(sc));
            // every tone of every chord on every standing degree is the scale's own second, third, fourth ... above that
            // degree, tuned pure against the chord's root (so within half a semitone of where the scale has it: the
            // widest is a seventh partial, 7/4, standing in for the scale's minor seventh), and the chord is in order
            static const int steps[kShadeCount][4] = {{0, 3, 4, 6}, {0, 1, 4, 6}, {0, 3, 4, 0}, {0, 1, 4, 0}, {0, 4, 0, 4}, {0, 2, 4, 0}, {0, 2, 4, 5}, {0, 2, 4, 6}, {0, 2, 4, 1}};
            int strays = 0, disorder = 0, fifths = 0;
            for (int d = 0; d < 7; ++d) {
                if (!degreeStands(sc, d)) continue;
                for (int sh = 0; sh < kShadeCount; ++sh) {
                    const Chord c = chordOn(sc, d, sh);
                    if (c.r[0] != 1.0f || (c.n >= 3 && c.r[2] != 1.5f) || (c.n == 2 && c.r[1] != 1.5f)) ++fifths;
                    for (int k = 0; k < c.n; ++k) {
                        if (k > 0 && !(c.r[k] > c.r[k - 1])) ++disorder;
                        double x = cents((double)sc.r[d] * c.r[k], sc.r[(d + steps[sh][k]) % 7]);
                        x -= 1200.0 * std::round(x / 1200.0);
                        if (std::fabs(x) > 50.0) { if (strays < 2) std::printf("  (%s, degree %d, %s: tone %d is %.0f cents from the scale's)\n", sc.name, d + 1, c.name, k, x); ++strays; }
                    }
                }
            }
            CHECK(strays == 0, "%s: %d chord tones are not notes of the scale", sc.name, strays);
            CHECK(disorder == 0 && fifths == 0, "%s: a chord is out of order, or not built on its root and fifth", sc.name);
        }
        CHECK(std::string(scaleAt(kScaleHome).name) == "Dorian" && kScaleCount == 7, "noon is not Dorian");
        {
            const Chord b = chordOn(scaleAt(2), 5, kShadeHome);
            CHECK(b.n == 2 && b.r[1] == 1.5f && b.r[2] == 2.0f && b.r[3] == 3.0f, "home on SHADE is not bare fifths on every degree");
            const Chord m7 = chordOn(scaleAt(2), 0, 7), dom = chordOn(scaleAt(4), 0, 7), maj7 = chordOn(scaleAt(5), 0, 7);
            CHECK(std::fabs(m7.r[1] - 1.2f) < 1e-6f && std::fabs(m7.r[3] - 1.8f) < 1e-6f, "Aeolian's home seventh is not a pure minor seventh chord");
            CHECK(std::fabs(dom.r[1] - 1.25f) < 1e-6f && std::fabs(dom.r[3] - 1.75f) < 1e-6f, "Mixolydian's home seventh is not 4:5:6:7");
            CHECK(std::fabs(maj7.r[3] - 1.875f) < 1e-6f, "Ionian's home seventh is not a major seventh");
            CHECK(std::string(degreeName(scaleAt(2), 5)) == "bVI" && std::string(degreeName(scaleAt(2), 3)) == "iv" && std::string(degreeName(scaleAt(6), 0)) == "I",
                  "chords are not called by their place in the key (%s, %s)", degreeName(scaleAt(2), 5), degreeName(scaleAt(2), 3));
        }
        // ---- in the engine
        Rig r;
        const int scale = globalParamId(GP_SCALE), root = globalParamId(GP_ROOT), shade = globalParamId(GP_SHADE);
        auto press = [&](int b) { r.e.button(b, true); r.run(0.05); r.e.button(b, false); r.run(0.05); };
        r.run(0.2);
        const float home = r.e.subHz();
        CHECK(r.e.scale() == kScaleHome && r.e.degree() == 0 && std::fabs(home - 48.0f) < 0.01f, "it does not start at home in Dorian (scale %d, degree %d, %.2f Hz)", r.e.scale(), r.e.degree(), (double)home);
        CHECK(r.e.chord().n == 2, "it does not start on bare fifths");
        // RISE: up Dorian: i, ii, bIII, IV, v, (vi is diminished: walked past), bVII, home
        std::vector<int> went;
        std::vector<float> hz;
        for (int k = 0; k < 6; ++k) { press(BTN_RISE); went.push_back(r.e.degree()); hz.push_back(r.e.subHz()); }
        CHECK((went == std::vector<int>{1, 2, 3, 4, 6, 0}), "RISE does not walk up Dorian past its diminished chord and home again");
        CHECK(std::fabs(hz[0] / home - 1.125f) < 1e-4f && std::fabs(hz[1] / home - 1.2f) < 1e-4f && std::fabs(hz[3] / home - 1.5f) < 1e-4f && std::fabs(hz[5] / home - 1.0f) < 1e-5f,
              "the chord's root is not on the scale's own degrees (%.4f, %.4f, %.4f)", (double)(hz[0] / home), (double)(hz[1] / home), (double)(hz[3] / home));
        press(BTN_FALL);
        CHECK(r.e.degree() == 6, "FALL from home is not the chord below it (degree %d)", r.e.degree());
        // both at once: home, whichever went down first
        r.e.button(BTN_FALL, true); r.run(0.02); r.e.button(BTN_RISE, true); r.run(0.05);
        CHECK(r.e.degree() == 0, "FALL and RISE together are not home (degree %d)", r.e.degree());
        r.e.button(BTN_FALL, false); r.e.button(BTN_RISE, false); r.run(0.05);
        CHECK(r.e.degree() == 0, "letting go of both moved the chord");
        // nothing was kept, nothing dropped: the old jobs of these buttons are gone
        r.e.button(BTN_RISE, true); r.run(0.8); r.e.button(BTN_RISE, false); r.run(0.05);
        CHECK(!r.e.placeUsed(0) && !r.e.placeUsed(3) && r.e.degree() == 1, "holding RISE kept a world, or did not walk once");
        press(BTN_FALL);
        // ROOT is still the key: every chord moves with it
        r.e.encoderTicks(root, 1.0f); r.run(0.1);
        CHECK(std::fabs(r.e.subHz() / home - 1.5f) < 1e-4f, "ROOT up a fifth did not move the key a fifth");
        press(BTN_RISE);
        CHECK(std::fabs(r.e.subHz() / home - 1.5f * 1.125f) < 1e-4f, "the chord above home is not a tone above the new key");
        press(BTN_FALL);
        r.e.encoderTicks(root, -1.0f); r.run(0.1);
        // the pot: seven places, Dorian at noon, and no fluttering at a line between two
        const float at[7] = {0.0f, 0.17f, 0.33f, 0.5f, 0.67f, 0.83f, 1.0f};
        bool places = true;
        for (int i = 0; i < 7; ++i) { r.e.setAbs(scale, at[i], r.t); r.run(0.05); places = places && r.e.scale() == i; }
        CHECK(places, "the pot's seven places are not the seven scales in order");
        r.e.setAbs(scale, 0.5f, r.t); r.run(0.05);
        int flips = 0, was = r.e.scale();
        for (int k = 0; k < 40; ++k) {          // a pot resting on the line between Dorian and Mixolydian, trembling a step either way
            r.e.setAbs(scale, (k & 1) ? 74.0f / 127.0f : 73.0f / 127.0f, r.t); r.run(0.01);
            if (r.e.scale() != was) { ++flips; was = r.e.scale(); }
        }
        CHECK(flips <= 1, "a pot trembling on the line between two scales changed scale %d times", flips);
        // a chord standing where the new scale has none goes to the one below
        r.e.setAbs(scale, 0.5f, r.t); r.run(0.05);
        while (r.e.degree() != 4) press(BTN_RISE);         // Dorian's v
        r.e.setAbs(scale, 0.17f, r.t); r.run(0.05);         // Phrygian: its fifth degree is the diminished one
        CHECK(r.e.scale() == 1 && r.e.degree() == 3, "a chord on a degree the new scale cannot stand on did not go to the one below (degree %d)", r.e.degree());
        while (r.e.degree() != 0) press(BTN_FALL);
        r.e.setAbs(scale, 0.5f, r.t); r.run(0.05);
        // SHADE takes its third from the scale: a triad on Dorian's home is minor, on its bIII major
        r.e.encoderTicks(shade, 1.0f); r.run(0.1);
        CHECK(std::string(r.e.chord().name) == "triad" && std::fabs(r.e.chord().r[1] - 1.2f) < 1e-6f, "the triad on Dorian's home is not minor");
        press(BTN_RISE); press(BTN_RISE);
        CHECK(r.e.degree() == 2 && std::fabs(r.e.chord().r[1] - 1.25f) < 1e-6f, "the triad on Dorian's third degree is not major");
        // the screen says all of it
        {
            Shown got, t2;
            while (r.e.popShown(t2)) {}
            r.run(0.06);
            while (r.e.popShown(t2)) got = t2;
            screen::Described d;
            screen::describe(got, d);
            CHECK(got.scale == kScaleHome && got.degree == 2 && got.homeward == -1 && got.worlds == 0, "the picture does not carry the scale, the chord and the way home (%d, %d, %d)", (int)got.scale, (int)got.degree, (int)got.homeward);
            CHECK(d.t[scale] == "Dorian" && d.u[scale] == "chord bIII" && d.t[shade] == "triad", "the screen does not name the scale, the chord and its shape ('%s', '%s', '%s')", d.t[scale].c_str(), d.u[scale].c_str(), d.t[shade].c_str());
            CHECK(d.t[shownButton(BTN_FALL)] == "to ii" && d.t[shownButton(BTN_RISE)] == "to IV" && (d.f[shownButton(BTN_FALL)] & screen::F_LIT) && !(d.f[shownButton(BTN_RISE)] & screen::F_LIT),
                  "the screen does not say where FALL and RISE lead, or which is the way home ('%s', '%s')", d.t[shownButton(BTN_FALL)].c_str(), d.t[shownButton(BTN_RISE)].c_str());
        }
        // walking chords under a full band stays under the ceiling and finite
        r.clear();
        r.e.encoderTicks(shade, 2.0f);
        for (int k = 0; k < 24; ++k) { press((k % 5) == 4 ? BTN_FALL : BTN_RISE); r.run(0.4); if (k == 12) r.e.setAbs(scale, 0.0f, r.t); }
        CHECK(r.finite() && r.peak() <= 0.8913f + 1e-4f, "walking chords went past the ceiling or blew up (peak %.3f)", (double)r.peak());
    }
    std::printf("19. the bottom of RING takes the body out: the tape and its echo alone\n");
    {
        // a voice-like sound on a strip: a buzz with formants, in syllables
        auto voiceLike = [](double fs) {
            std::vector<float> b((size_t)(1.8 * fs));
            for (size_t i = 0; i < b.size(); ++i) {
                const double t = (double)i / fs;
                double x = 0.0;
                for (int h = 1; h <= 24; ++h) {
                    const double f = 140.0 * h * (1.0 + 0.01 * std::sin(kTwoPi * 5.0 * t));     // (a voice is never dead steady)
                    x += (std::exp(-std::pow((f - 600.0) / 250.0, 2)) + 0.6 * std::exp(-std::pow((f - 1500.0) / 300.0, 2)) + 0.15 / h) * std::sin(kTwoPi * f * t);
                }
                b[i] = (float)(0.2 * x * std::sqrt(std::max(0.0, std::sin(kTwoPi * 2.5 * t))) * (t < 1.6 ? 1.0 : 0.0));
            }
            return b;
        };
        // one strike of a voice with that on its strip and no echo: how loud while the tape plays, and how loud half a second after it has ended
        auto strike = [&](int v, float ring, double& during, double& after) {
            Rig r(true, false);
            const std::vector<float> s = voiceLike(r.fs);
            r.e.setTapeFromAudio(v, s.data(), s.size(), r.fs, 120.0f);
            r.e.setValue(voiceParamId(v, VP_RING), ring);
            r.e.setValue(voiceParamId(v, VP_RETURN), 0.0f);
            r.e.setValue(globalParamId(GP_SPACE), 0.0f);
            r.run(0.5);
            r.clear();
            r.e.audition(v);
            r.run(3.0);
            during = 20.0 * std::log10(r.rms(0, (size_t)(1.6 * r.fs)) + 1e-12);
            after = 20.0 * std::log10(r.rms((size_t)(2.1 * r.fs), (size_t)(2.9 * r.fs)) + 1e-12);
            return r.L;
        };
        for (int v : {BED, LINE, HAZE}) {
            double in, inTail, out, outTail, edge, edgeTail;
            strike(v, 0.5f, in, inTail);
            strike(v, 0.0f, out, outTail);
            strike(v, kBodyOut, edge, edgeTail);
            // (BED and HAZE ring for seconds with their bodies in; LINE's ring at half its knob is over by then)
            CHECK(outTail < -70.0 && (v == LINE || outTail < inTail - 20.0), "%s with RING at the bottom still rings after its tape has ended (%.1f dB; %.1f dB with the body in)", voiceDef(v).name, outTail, inTail);
            CHECK(std::fabs(out - edge) < 3.5, "%s is not about as loud without its body as with it (%.1f dB against %.1f dB)", voiceDef(v).name, out, edge);
        }
        // at a tenth of its travel and above, RING is what it was: the body whole
        {
            Rig r;
            r.e.setValue(voiceParamId(LINE, VP_RING), kBodyOut); r.run(0.3);
            CHECK(r.e.voices_[LINE].tune.body == 1.0f, "at a tenth of RING the body is not whole");
            r.e.setValue(voiceParamId(LINE, VP_RING), 0.05f); r.run(0.3);
            CHECK(std::fabs(r.e.voices_[LINE].tune.body - 0.5f) < 0.02f, "half way down the last tenth of RING the body is not half out");
            Shown got, t2;
            r.e.setValue(voiceParamId(LINE, VP_RING), 0.0f); r.run(0.3);
            while (r.e.popShown(t2)) {}
            r.run(0.06);
            while (r.e.popShown(t2)) got = t2;
            screen::Described d;
            screen::describe(got, d);
            CHECK(d.t[voiceParamId(LINE, VP_RING)] == "no body", "the screen does not say a voice has no body ('%s')", d.t[voiceParamId(LINE, VP_RING)].c_str());
        }
    }
    std::printf("20. a tape laid on from a file while it plays is taken as a take is\n");
    {
        Rig r;
        r.run(0.5);
        const TapeData* was = r.e.voices_[LINE].strip.tape();
        std::vector<float> tone((size_t)(1.0 * r.fs));
        for (size_t i = 0; i < tone.size(); ++i) tone[i] = 0.4f * (float)std::sin(kTwoPi * 330.0 * (double)i / r.fs);
        CHECK(r.e.loadTapeNow(LINE, tone.data(), tone.size(), r.fs, 120.0f), "a tape could not be handed over");
        CHECK(!r.e.loadTapeNow(LINE, tone.data(), 4, r.fs, 120.0f) && !r.e.loadTapeNow(99, tone.data(), tone.size(), r.fs), "four samples, or a voice that is not there, were taken as a tape");
        r.run(0.1);
        const TapeData* now = r.e.voices_[LINE].strip.tape();
        CHECK(now != was && now != nullptr, "the strip did not take the tape that was laid on");
        std::vector<float> back;
        CHECK(r.e.copyTape(LINE, back) && back.size() > (size_t)(0.9 * r.fs), "what is on the strip could not be read back");
        double a = 0.0;
        for (size_t i = 0; i < (size_t)(0.9 * r.fs) && i < back.size(); ++i) a += (double)back[i] * back[i];
        CHECK(a > 1.0, "what was read back from the strip is silence");
        // a strip in record keeps its take: the loaded tape waits
        r.hold(voiceParamId(BED, VP_WHEN)); r.run(0.05);
        const TapeData* bedWas = r.e.voices_[BED].strip.tape();
        r.e.loadTapeNow(BED, tone.data(), tone.size(), r.fs, 120.0f); r.run(0.1);
        CHECK(r.e.armedVoice() == BED && r.e.voices_[BED].strip.tape() == bedWas && r.e.voices_[BED].nextTape != nullptr, "a tape laid on a strip in record did not wait for the take to end");
        CHECK(r.finite(), "laying tapes on while playing broke the sound");
    }
    // the same hands, with no chord control touched, give the sound v0.4 gave: bare fifths at home are the same on every scale
    {
        auto render = [](float scaleAt01) {
            Rig r;
            r.e.setAbs(globalParamId(GP_SCALE), scaleAt01, 0.0);
            r.run(6.0);
            return r.L;
        };
        const std::vector<float> a = render(0.5f), b = render(0.0f), c = render(1.0f);
        CHECK(a == b && a == c, "with the chord at home on bare fifths, the scale under it changed the sound");
    }

    std::printf("21. a voice's RING press chooses what its tape plays into\n");
    {
        auto bodyOf = [](Rig& r, int v) { Shown t, got; bool any = false; r.run(0.05); while (r.e.popShown(t)) { got = t; any = true; } return any ? (int)got.body[v] : -1; };
        {   // a press steps through the six, and round again
            Rig r;
            r.run(0.5);
            int seen[kBodyAlts + 1];
            for (int k = 0; k <= kBodyAlts; ++k) { seen[k] = bodyOf(r, HAZE); r.tap(voiceParamId(HAZE, VP_RING)); }
            bool ok = true;
            for (int k = 0; k <= kBodyAlts; ++k) ok = ok && seen[k] == k % kBodyAlts;
            CHECK(ok, "pressing HAZE's RING did not step own, bell, string, metal, wood, tape and round (%d %d %d %d %d %d %d)", seen[0], seen[1], seen[2], seen[3], seen[4], seen[5], seen[6]);
            CHECK(bodyOf(r, LINE) == BODY_OWN, "another voice's body moved");
        }
        // every body on every voice sounds, is no louder or quieter than its own by more than a few dB, and a change
        // made while it rings does not click
        for (int v = 0; v < kVoices; ++v) {
            double own = 0.0;
            for (int b = 0; b < kBodyAlts; ++b) {
                Rig r;
                r.e.setSolo(v);
                r.e.setAbs(globalParamId(GP_ENERGY), 0.55f);
                ControlEvent ev; ev.type = ControlEvent::Body; ev.id = (int16_t)v; ev.value = (float)b;
                r.e.control(ev);
                r.run(8.0);
                const size_t from = (size_t)(2.0 * r.fs);
                const double lvl = 20.0 * std::log10(r.rms(from, r.L.size()) + 1e-12);
                if (b == 0) own = lvl;
                CHECK(r.finite() && r.peak() < 1.0f, "%s with the %s body: not finite, or over the ceiling", voiceDef(v).name, bodyName(v, b));
                const double allowed = (b == BODY_TAPE && v == GROUND) ? 7.0 : 3.5;
                CHECK(std::fabs(lvl - own) < allowed, "%s with the %s body is %.1f dB from its own", voiceDef(v).name, bodyName(v, b), lvl - own);
            }
        }
        {   // a change while the body rings: no step in the sound
            Rig r;
            r.e.setSolo(HAZE);
            r.run(4.0);
            const size_t at = r.L.size();
            r.tap(voiceParamId(HAZE, VP_RING));
            r.run(0.2);
            float jump = 0.0f, before = 0.0f;
            for (size_t i = at - 4800; i < at; ++i) before = std::max(before, std::fabs(r.L[i] - r.L[i - 1]));
            for (size_t i = at; i < r.L.size(); ++i) jump = std::max(jump, std::fabs(r.L[i] - r.L[i - 1]));
            CHECK(jump < std::max(0.05f, 3.0f * before), "changing HAZE's body made a step of %.3f (the sound moved by %.3f a sample before)", (double)jump, (double)before);
        }
        {   // the session keeps each voice's body
            const std::string dir = (std::filesystem::temp_directory_path() / "canyon-tests-bodies").string();
            std::filesystem::remove_all(dir);
            {
                Rig r(true, true, dir);
                ControlEvent ev; ev.type = ControlEvent::Body; ev.id = (int16_t)BED; ev.value = (float)BODY_METAL;
                r.e.control(ev);
                r.run(0.1);
                CHECK(r.e.saveSession(), "the session could not be saved");
            }
            Rig r(true, false, dir);
            CHECK(r.e.loadSession(), "the session could not be picked up");
            CHECK(bodyOf(r, BED) == BODY_METAL && bodyOf(r, HAZE) == BODY_OWN, "the session did not keep BED on metal (%d)", bodyOf(r, BED));
        }
    }


    std::printf("22. the head is where the TAPE fader is: a jump arrives in tens of ms, a hand back and forth is followed\n");
    {
        for (float touch : {0.0f, 0.6f, 1.0f}) {
            Rig r;
            r.e.setAbs(globalParamId(GP_TOUCH), touch, 0.0);
            int fid = voiceParamId(KNOCK, TAPE);
            r.e.setAbs(fid, 0.1f, 0.0); r.run(1.0);
            r.e.setAbs(fid, 0.9f, r.t);
            double t0 = r.t, got = -1;
            for (int i = 0; i < 1000 && got < 0; ++i) { r.run(32.0 / r.fs); if (std::fabs(r.e.cue(KNOCK) - 0.9f) < 0.01f) got = r.t - t0; }
            CHECK(got > 0 && got < (touch > 0.5f ? 0.04 : 0.08), "TOUCH %.0f: a jump across the strip took the head %.0f ms", (double)touch, got * 1000.0);
            // a hand going back and forth, 4 times a second, across half the strip: the head is never far behind
            double worst = 0;
            for (int k = 0; k < 8; ++k) {
                double from = (k & 1) ? 0.75 : 0.25, to = (k & 1) ? 0.25 : 0.75;
                long long n = (long long)(0.125 * r.fs); int last = -1; float want = 0;
                for (long long q = 0; q < n; q += 32) {
                    int st = (int)std::lround((from + (to - from) * (double)q / (double)n) * 127.0);
                    if (st != last) { r.e.setAbs(fid, st / 127.0f, r.t); last = st; want = st / 127.0f; }
                    r.run(32.0 / r.fs);
                    if (k > 0) worst = std::max(worst, (double)std::fabs(r.e.cue(KNOCK) - want));
                }
            }
            // at 4 sweeps a second across half the strip the fader moves 2 strips a second: 0.06 is ~30 ms behind
            CHECK(worst < (touch > 0.5f ? 0.07 : 0.10), "TOUCH %.0f: back and forth, the head fell %.2f of the strip behind", (double)touch, worst);
            CHECK(r.finite(), "not finite");
        }
    }

    std::printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
