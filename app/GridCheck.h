// CANYON - the Grid host, checked against six imagined modules. Each imagined
// module says on the wire what grid/canyon.lua says (the handshake, OBSERVE,
// INPUT, heartbeats, what it does with WELCOME, REJECT, RESYNC, FEEDBACK), so
// the host can be run through a whole evening without a Grid on the desk:
// `canyon --self-test` on the machine that will play, and tools/tests.cpp.
// The Lua itself is run against this same host by grid/tests (needs Python).
#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../engine/Engine.h"
#include "../engine/Reel.h"
#include "Feed.h"
#include "GridHost.h"
#include "Surface.h"

namespace canyon {
namespace grid {

struct Imagined {
    int role = 0;
    long long instance = 1;
    int page = 3, x = 0, y = 0, revision = kProfileRevision, version = kVersion;
    uint32_t hash = 0;
    bool tapePlain = true;
    int seq = 0, session = 0, hseq = -1;
    bool admitted = false, ready = false, fault = false, beating = true;
    std::array<int, 16> pos{};      // where its faders and pots stand
    std::array<int, 16> state{}, level{};   // its lights, as last told (-1: never)
    int acks = 0, welcomes = 0, rejects = 0, lastReject = 0;
    // The lights that keep time, as the helper keeps them (grid/canyon.lua): its own clock, the bar an EN16 shows,
    // the lights that flash as something lands. t is the time now, kept by whoever runs it; lag is how late its
    // timer fires each time (a real module's timer is not exact, and each step is timed from the one before).
    double t = 0.0, lag = 0.0;
    bool ckRun = false, haveGrid = false, haveSteps = false;
    int ckK = 0, ckPar = 0, dpar = 0, head = -1, clocks = 0;
    int ckPer = 8000, ckSw = 0, ckAcc = 0;          // 64ths of a millisecond, as the helper counts
    double ckNext = 0.0;
    int bars[2][2] = {{0, 0}, {0, 0}};              // by the bar's parity: the steps that strike, that half strike
    std::array<int, 16> flashMask[2];
    std::array<bool, 16> flashing{};
    std::array<int, 16> flashes{}, flashSteps{};    // how often each light came on; for how many sixteenths it was on
    int look[6] = {-1, -1, -1, -1, -1, -1};
    struct Stepped { double at; int k, par, cell; };
    std::vector<Stepped> stepped;                   // every sixteenth it has shown: when, which, what its cell was

    Imagined() { state.fill(-1); level.fill(-1); flashMask[0].fill(0); flashMask[1].fill(0); }
    void still() { ckRun = false; head = -1; flashing.fill(false); }
    void forget() { still(); haveGrid = haveSteps = false; dpar = 0; flashMask[0].fill(0); flashMask[1].fill(0); }
    // 0 a step at rest, 1 one that half strikes, 2 one that strikes: what cell i of an EN16 shows
    int cell(int i) const { return ((bars[dpar][0] >> i) & 1) * 2 + ((bars[dpar][1] >> i) & 1); }
    void show(double at, int k, int par) {
        if (haveGrid) { head = k; dpar = par; }
        stepped.push_back({at, k, par, haveGrid ? cell(k) : -1});
        for (int e = 0; e < 16; ++e) {
            const bool on = ((flashMask[par][(size_t)e] >> k) & 1) != 0;
            if (on && !flashing[(size_t)e]) ++flashes[(size_t)e];
            if (on) ++flashSteps[(size_t)e];
            flashing[(size_t)e] = on;
        }
    }
    // its timer: every sixteenth due by now is shown, and the next timed from it
    void keepTime(double now) {
        t = now;
        while (ckRun && admitted && ckNext + lag <= now + 1e-9) {
            const double fired = ckNext + lag;
            show(fired, ckK, ckPar);
            const bool even = (ckK & 1) == 0;
            ckK = (ckK + 1) & 15;
            if (ckK == 0) ckPar = 1 - ckPar;
            ckAcc += ckPer + (even ? ckSw : -ckSw);
            const int ms = std::max(1, ckAcc >> 6);
            ckAcc &= 63;
            ckNext = fired + (double)ms / 1000.0;
        }
    }
    void at(int r) {
        role = r; hash = kRoleTable[r].hash; x = kRoleTable[r].col; y = -kRoleTable[r].row;
        instance = 1000003LL * (r + 1) + 77;
    }
    int elements() const { return (int)std::strlen(kKinds[(int)kRoleTable[role].module]); }
    char kind(int e) const { return kKinds[(int)kRoleTable[role].module][e]; }

    Host::Bytes frame(int op, const std::vector<int>& payload) {
        seq = (seq + 1) & 16383;
        Frame f;
        f.op = op; f.role = role; f.session = session; f.seq = seq;
        for (int v : payload) f.payload[(size_t)f.length++] = (uint8_t)(v & 127);
        Host::Bytes b((size_t)kMaxFrame);
        b.resize((size_t)encode(f, b.data()));
        b[4] = (uint8_t)version;
        if (version != kVersion) { int c = 0; for (size_t i = 4; i + 2 < b.size(); ++i) c += b[i]; b[b.size() - 2] = (uint8_t)(c & 127); }
        return b;
    }
    Host::Bytes hello() {
        std::vector<int> p;
        for (int i = 0; i < 5; ++i) p.push_back((int)((instance >> (7 * i)) & 127));
        p.push_back(revision);
        for (int i = 0; i < 4; ++i) p.push_back((int)((hash >> (7 * i)) & 127));
        p.push_back((int)kRoleTable[role].module);
        p.push_back(page);
        p.push_back(tapePlain && (role == 0 || role == 2) ? kHelloTapePlain : 0);
        p.push_back(x + 64);
        p.push_back(y + 64);
        return frame(opHello, p);
    }
    Host::Bytes observe() {
        std::vector<int> p{0};
        for (int e = 0; e < elements(); ++e)
            if (kind(e) == 'f' || kind(e) == 'p') { p.push_back(e); p.push_back(pos[(size_t)e]); ++p[0]; }
        return frame(opObserve, p);
    }
    Host::Bytes input(int cc, int v) { return frame(opInput, {role, cc, v & 127}); }
    Host::Bytes turn(int e, int delta) { return input(kTurnCc + e, delta & 127); }
    Host::Bytes press(int e, bool down) { return input(kPressCc + (kind(e) == 'b' ? e - 8 : e), down ? 127 : 0); }
    Host::Bytes moved(int e, int v) { pos[(size_t)e] = v; return input(kind(e) == 'p' ? kPotCc + e : kMoveCc + e - 4, v); }
    Host::Bytes beat() { return frame(opBeat, {page}); }
    void lost() { session = 0; admitted = ready = false; state.fill(stNoHost); level.fill(0); forget(); }

    // What the helper does with a frame from Canyon; what it says back goes in back.
    void hear(const Host::Bytes& b, std::vector<Host::Bytes>& back) {
        Frame f;
        if (!decode(b.data(), b.size(), f)) return;
        if (f.op < 64) return;
        if (f.role != role && f.role != kAllRoles) return;
        if (f.op == opResync) { if (admitted) lost(); back.push_back(hello()); return; }
        if (f.op == opWelcome || f.op == opReject) {
            if (f.length < 5) return;
            long long inst = 0;
            for (int i = 0; i < 5; ++i) inst |= (long long)f.payload[(size_t)i] << (7 * i);
            if (inst != instance) return;
            if (f.op == opReject) { lost(); fault = true; ++rejects; lastReject = f.length > 5 ? f.payload[5] : 0; state.fill(stFault); return; }
            if (f.session == 0) return;
            session = f.session; admitted = true; ready = false; hseq = f.seq; fault = false; ++welcomes;
            state.fill(stOff); level.fill(0); forget();
            back.push_back(observe());
            back.push_back(frame(opReady, {}));
            ready = true;
            return;
        }
        if (!admitted || f.session != session) return;
        if (hseq >= 0) { const int d = (f.seq - hseq) & 16383; if (d == 0 || d >= 8192) return; }
        hseq = f.seq;
        if (f.op == opAck) ++acks;
        if (f.op == opFeedback) {
            const int k = f.length > 0 ? f.payload[0] : 0;
            if (f.length != 1 + 3 * k) return;
            for (int i = 0; i < k; ++i) {
                const int e = f.payload[(size_t)(1 + 3 * i)];
                if (e < elements()) { state[(size_t)e] = f.payload[(size_t)(2 + 3 * i)]; level[(size_t)e] = f.payload[(size_t)(3 + 3 * i)]; flashing[(size_t)e] = false; }
            }
        }
        const auto& p = f.payload;
        auto three = [&](int i) { return p[(size_t)i] | (p[(size_t)i + 1] << 7) | (p[(size_t)i + 2] << 14); };
        if (f.op == opClock && f.length == 10) {
            ++clocks;
            const int par = (p[0] >> 1) & 1, k = p[1] & 15;
            if (p[0] & 1) {
                // (if its own timer is late and it was still waiting to show the sixteenth before, it shows that now)
                const int bk = (k - 1) & 15;
                if ((p[0] & 4) || (ckRun && ckK == bk)) show(t, bk, k == 0 ? 1 - par : par);
                ckRun = true; ckPar = par; ckK = k; ckPer = three(4); ckSw = three(7); ckAcc = 0;
                ckNext = t + (double)std::max(1, p[2] | (p[3] << 7)) / 1000.0;           // (a timer set afresh fires as late as any)
            } else still();
        }
        if (f.op == opGrid && f.length == 12) {
            for (int z = 0; z < 2; ++z) { bars[z][0] = three(6 * z); bars[z][1] = three(6 * z + 3); }
            haveGrid = true;
        }
        if (f.op == opSteps && f.length >= 1 && f.length == 1 + 7 * p[0]) {
            flashMask[0].fill(0); flashMask[1].fill(0);
            for (int i = 0; i < p[0]; ++i) {
                const int e = p[(size_t)(1 + 7 * i)];
                if (e < elements()) { flashMask[0][(size_t)e] = three(2 + 7 * i); flashMask[1][(size_t)e] = three(5 + 7 * i); }
            }
            haveSteps = true;
        }
        if (f.op == opLook && f.length >= 5) for (int i = 0; i < 6 && i < f.length; ++i) look[i] = p[(size_t)i];
    }
};

// An engine, a host and six imagined modules, with time that only moves when told to.
struct GridRig {
    Engine e;
    Feed feed;
    std::vector<Control> surface = makeSurface();
    Host host{surface};
    std::array<Imagined, kRoles> mod;
    std::vector<std::string> said;
    std::vector<Host::Bytes> sent;          // every frame the host has sent
    Shown shown;
    bool haveShown = false;
    long long samples = 0;
    double fs = 48000.0, phase = 0.0;
    int nextBeat = 0;
    double latency = 0.0;                   // how long after a sample is made it is heard
    int mostAtOnce = 0;                     // the most frames of lights the host has sent in one service

    GridRig() {
        e.setSynchronous(true);
        e.prepare(fs, "");
        std::vector<float> buf;
        for (int v = 0; v < kVoices; ++v) { makeStarterTape(v, fs, buf); e.setTapeFromAudio(v, buf.data(), buf.size(), fs, 120.0f); }
        feed.attach(&e);
        host.control = [this](const ControlEvent& ev) { e.control(ev); };
        host.say = [this](const std::string& s) { said.push_back(s); };
        for (int r = 0; r < kRoles; ++r) mod[(size_t)r].at(r);
    }
    double now() const { return (double)samples / fs; }
    int id(const char* name) const { for (const auto& c : surface) if (c.name == name) return c.id; return -1; }
    const Control* ctl(const char* name) const { for (const auto& c : surface) if (c.name == name) return &c; return nullptr; }
    bool saidWith(const char* part) const { for (const auto& s : said) if (s.find(part) != std::string::npos) return true; return false; }
    int count(const char* part) const { int n = 0; for (const auto& s : said) n += s.find(part) != std::string::npos ? 1 : 0; return n; }

    void toHost(const Host::Bytes& b) { host.receive(b.data(), b.size(), now()); }
    // One service of the host: its frames go to every module (as the Grid passes them round), and what the
    // modules say back goes to the host, until nobody has anything left to say.
    // (in this rig a frame arrives the moment it is sent)
    Host::StepClock clockNow() const {
        Host::StepClock c;
        c.run = shown.started != 0 && shown.follow != 2;
        c.pos = shown.pos16; c.at = shown.at / fs + latency; c.period = shown.per16 / fs;
        return c;
    }
    // When the sixteenth nearest a moment is heard, and which it is (counted from the cycle's one), by the engine's
    // newest picture of itself. Offbeat sixteenths are heard later by the swing.
    double heardNear(double at, long long* which = nullptr) const {
        const double per = shown.per16 / fs, t0 = shown.at / fs + latency;
        const double feel = shown.value[globalParamId(GP_FEEL)];
        const double swing = std::min(1.0, std::max(0.0, feel / 0.6)) * 0.34 * per;
        double best = 1e9, bestT = 0.0;
        const long long j0 = (long long)std::floor(shown.pos16 + (at - t0) / per);
        for (long long j = j0 - 1; j <= j0 + 2; ++j) {
            const double T = t0 + ((double)j - shown.pos16) * per + ((j & 1) ? swing : 0.0);
            if (std::fabs(T - at) < best) { best = std::fabs(T - at); bestT = T; if (which) *which = ((j % shown.cycleTicks) + shown.cycleTicks) % shown.cycleTicks; }
        }
        return bestT;
    }
    void service() {
        feed.pump();
        haveShown = feed.latest(shown) || haveShown;
        for (auto& m : mod) m.keepTime(now());
        std::vector<Host::Bytes> out;
        Host::StepClock c = clockNow();
        // (the host hands over a few frames a service; here it is served until it has nothing more to say)
        for (int guard = 0; guard < 64; ++guard) {
            out.clear();
            host.service(now(), haveShown ? &shown : nullptr, out, haveShown ? &c : nullptr);
            if (out.empty()) break;
            std::vector<Host::Bytes> back;
            int lights = 0;                 // (answers to what a module said go at once; what Canyon says unasked is paced)
            for (const auto& b : out) { Frame f; if (decode(b.data(), b.size(), f) && (f.op == opFeedback || f.op >= opClock)) ++lights; }
            mostAtOnce = std::max(mostAtOnce, lights);
            for (const auto& b : out) { sent.push_back(b); for (auto& m : mod) m.hear(b, back); }
            for (const auto& b : back) toHost(b);
        }
    }
    // Let time pass: audio runs, the host is served every 5 ms, admitted modules beat every 500 ms.
    void run(double seconds) {
        const long long until = samples + (long long)(seconds * fs);
        float in[64], l[64], r[64];
        while (samples < until) {
            const int n = (int)std::min<long long>(64, until - samples);
            for (int k = 0; k < n; ++k) { in[k] = 0.3f * (float)std::sin(phase); phase += 6.283185307 * 330.0 / fs; }
            e.process(in, l, r, n);
            samples += n;
            if ((int)(now() / 0.5) >= nextBeat) {
                nextBeat = (int)(now() / 0.5) + 1;
                for (auto& m : mod) if (m.admitted && m.beating) toHost(m.beat());
            }
            if (samples % 240 < 64) service();
        }
        service();
    }
    void helloAll() { for (auto& m : mod) toHost(m.hello()); service(); }
};

// Runs the lot. Returns how many checks failed; *count gets how many were made.
inline int gridCheck(int* count = nullptr, bool quiet = false) {
    int checks = 0, fails = 0;
    auto check = [&](bool ok, const char* fmt, ...) {
        ++checks;
        if (ok) return;
        ++fails;
        if (quiet) return;
        va_list ap;
        va_start(ap, fmt);
        std::printf("  FAIL: ");
        std::vprintf(fmt, ap);
        std::printf("\n");
        va_end(ap);
    };

    // ---- the wire ----
    for (const auto& v : kVectors) {
        Frame f;
        f.op = v.op; f.role = v.role; f.session = v.session; f.seq = v.seq; f.length = v.length;
        for (int i = 0; i < v.length; ++i) f.payload[(size_t)i] = v.payload[i];
        uint8_t out[kMaxFrame];
        const int n = encode(f, out);
        check(n == v.frameLength && std::memcmp(out, v.frame, (size_t)n) == 0, "the frame '%s' does not come out as the reference codec makes it", v.what);
        Frame g;
        const bool ok = decode(v.frame, (size_t)v.frameLength, g);
        check(ok && g.op == v.op && g.role == v.role && g.session == v.session && g.seq == v.seq && g.length == v.length &&
              std::memcmp(g.payload.data(), v.payload, (size_t)v.length) == 0, "the frame '%s' does not read back", v.what);
        Host::Bytes bad(v.frame, v.frame + v.frameLength);
        bad[bad.size() - 2] = (uint8_t)((bad[bad.size() - 2] + 1) & 127);
        check(!decode(bad.data(), bad.size(), g), "'%s' with a wrong check byte was accepted", v.what);
        bad.assign(v.frame, v.frame + v.frameLength);
        bad[2] = kSf000Id[1]; bad[3] = kSf000Id[2];
        check(!decode(bad.data(), bad.size(), g) && isSf000(bad.data(), bad.size()) && !isCanyon(bad.data(), bad.size()), "an SF-000 frame was taken for Canyon's ('%s')", v.what);
        bad.assign(v.frame, v.frame + v.frameLength - 1);
        check(!decode(bad.data(), bad.size(), g), "'%s' cut short was accepted", v.what);
    }

    // ---- six modules come in ----
    {
        GridRig R;
        // where the hands were left: every fader and pot somewhere of its own
        for (auto& m : R.mod) for (int e = 0; e < m.elements(); ++e) if (m.kind(e) == 'f' || m.kind(e) == 'p') m.pos[(size_t)e] = (17 + 23 * m.role + 9 * e) % 128;
        R.run(0.05);
        R.host.begin(R.now());
        R.service();
        Frame f;
        check(!R.sent.empty() && decode(R.sent[0].data(), R.sent[0].size(), f) && f.op == opResync && f.role == kAllRoles, "starting does not ask the modules to say HELLO");
        int in = 0;
        for (auto& m : R.mod) in += m.admitted && m.ready && m.session != 0 ? 1 : 0;
        check(in == kRoles && R.host.modulesIn() == kRoles, "not all six modules were welcomed (%d, the host says %d)", in, R.host.modulesIn());
        R.run(0.6);
        check(R.count("all six modules are in") == 1, "the six coming in is not said once (%d times)", R.count("all six modules are in"));
        // every fader and pot is where the hand left it, with no touch
        int wrong = 0;
        for (const Control& c : R.surface) {
            if (c.kind != K_ABS) continue;
            const float want = (float)R.mod[(size_t)c.module].pos[(size_t)c.element] / 127.0f;
            if (std::fabs(R.e.param(c.id) - want) > 1e-4f) { ++wrong; if (!quiet && wrong == 1) std::printf("  (%s is %.3f, stands at %.3f)\n", c.name.c_str(), (double)R.e.param(c.id), (double)want); }
            if (!R.shown.seen[c.id]) ++wrong;
        }
        check(wrong == 0, "%d faders and pots are not where they stand after the modules came in", wrong);
        // every light has been told what to be
        int dark = 0;
        for (auto& m : R.mod) {
            if ((int)kRoleTable[m.role].module == modEN16) { if (!m.haveGrid) dark += 16; continue; }   // an EN16 is told its bar, not its lights
            for (int e = 0; e < m.elements(); ++e) if (m.state[(size_t)e] < 0 || R.host.fed(m.role, e).first != m.state[(size_t)e]) ++dark;
        }
        check(dark == 0, "%d lights were never told what to be", dark);
        {
            int unlit = 0;
            for (auto& m : R.mod) for (int i = 0; i < 6; ++i) if (m.look[i] != kLook[i]) ++unlit;
            check(unlit == 0, "the modules were not told how bright to be (%d numbers missing)", unlit);
        }
        const Control* strike = R.ctl("STRIKE");
        check(R.mod[4].state[(size_t)strike->element] == stWait, "before the first strike STRIKE's light is not waiting (state %d)", R.mod[4].state[(size_t)strike->element]);

        // ---- knobs: turns, as turns ----
        const Control* ring = R.ctl("BED RING");
        float before = R.e.param(ring->id);
        R.toHost(R.mod[5].turn(ring->element, 1)); R.run(0.2);
        check(std::fabs(R.e.param(ring->id) - before - 1.0f / 80.0f) < 1e-4f, "one unhurried detent is not 1/80 of the turn (%.4f)", (double)(R.e.param(ring->id) - before));
        before = R.e.param(ring->id);
        R.toHost(R.mod[5].turn(ring->element, -1)); R.run(0.2);
        check(std::fabs(before - R.e.param(ring->id) - 1.0f / 80.0f) < 1e-4f, "a detent back is not a detent back (%.4f)", (double)(before - R.e.param(ring->id)));
        before = R.e.param(ring->id);
        R.toHost(R.mod[5].turn(ring->element, 4)); R.run(0.2);
        check(std::fabs(R.e.param(ring->id) - before - 12.0f / 80.0f) < 1e-4f, "four detents in one frame are not a fast turn (%.4f)", (double)(R.e.param(ring->id) - before));
        const Control* when = R.ctl("KNOCK WHEN");
        int at = R.e.steppedIndex(when->id);
        R.toHost(R.mod[0].turn(when->element, 2)); R.run(0.05);
        check(R.e.steppedIndex(when->id) == at + 2, "two detents of WHEN are not two rungs (%d to %d)", at, R.e.steppedIndex(when->id));
        R.toHost(R.mod[0].turn(when->element, -3)); R.run(0.05);
        check(R.e.steppedIndex(when->id) == at - 1, "three detents back are not three rungs (%d to %d)", at + 2, R.e.steppedIndex(when->id));
        const Control* pulse = R.ctl("PULSE");
        at = R.e.steppedIndex(pulse->id);
        R.toHost(R.mod[1].turn(pulse->element, 7)); R.run(0.05);
        check(R.e.steppedIndex(pulse->id) == at + 7, "seven detents of PULSE are not seven beats a minute");
        check(R.mod[1].state[(size_t)pulse->element] == stLevel && R.mod[1].level[(size_t)pulse->element] == 4 + (int)std::lround(40.0 * (at + 7) / 120.0), "PULSE's light does not follow it");

        // ---- presses ----
        R.toHost(R.mod[4].press(strike->element, true)); R.toHost(R.mod[4].press(strike->element, false)); R.run(0.3);
        check(R.e.started(), "STRIKE did not start time");
        check(R.mod[4].state[(size_t)strike->element] != stWait, "STRIKE's light is still waiting once time runs");
        // the beat on STRIKE's light: over a bar it is bright at least four times and dim between
        {
            // the PBF4 flashes STRIKE itself, on each beat it is told of
            const int before = R.mod[4].flashes[(size_t)strike->element];
            R.run(2.0);
            const int rises = R.mod[4].flashes[(size_t)strike->element] - before;
            check(rises >= 3 && rises <= 5, "STRIKE's light does not beat with the pulse (%d flashes in a bar)", rises);
        }
        const Control* pres = R.ctl("SNAP PRESENCE");
        R.toHost(R.mod[3].press(pres->element, true)); R.toHost(R.mod[3].press(pres->element, false)); R.run(0.2);
        check(R.e.muted(SNAP), "pressing PRESENCE did not mute");
        check(R.mod[0].state[(size_t)R.ctl("SNAP WHEN")->element] == stMuted, "a muted voice does not show blue on its WHEN");
        R.toHost(R.mod[3].press(pres->element, true)); R.toHost(R.mod[3].press(pres->element, false)); R.run(0.2);
        check(!R.e.muted(SNAP) && R.mod[0].state[(size_t)R.ctl("SNAP WHEN")->element] == stSelected, "pressing PRESENCE again did not bring the voice back, in amber as the one last touched (state %d)", R.mod[0].state[(size_t)R.ctl("SNAP WHEN")->element]);
        // an edge said twice does nothing twice
        R.toHost(R.mod[3].press(pres->element, true)); R.toHost(R.mod[3].press(pres->element, true)); R.toHost(R.mod[3].press(pres->element, false)); R.run(0.1);
        check(R.e.muted(SNAP), "a press said twice toggled twice");
        R.toHost(R.mod[3].press(pres->element, true)); R.toHost(R.mod[3].press(pres->element, false)); R.run(0.1);

        // ---- a fader that is not a TAPE, by frames ----
        const Control* energy = R.ctl("ENERGY");
        R.toHost(R.mod[1].moved(energy->element, 100)); R.run(0.3);
        check(std::fabs(R.e.param(energy->id) - 100.0f / 127.0f) < 1e-4f, "ENERGY did not follow its fader");
        {
            // the middle EF44's four fader lights are the phrase: one quarter of the cycle lit, and it moves on
            auto lit = [&] { int n = 0, at = -1; for (int e = 4; e < 8; ++e) if (R.mod[1].level[(size_t)e] == kLook[1]) { ++n; at = e - 4; } return n == 1 ? at : -1; };
            const int a = lit();
            check(a == std::min(3, (int)(4.0 * R.shown.pos16 / (double)R.shown.cycleTicks)), "the phrase is not shown on the middle faders (quarter %d at %.1f sixteenths)", a, R.shown.pos16);
        }

        // ---- a take: hold WHEN, push the TAPE fader, one plain message a step ----
        const Control* lw = R.ctl("LINE WHEN");
        const Control* lt = R.ctl("LINE TAPE");
        const int tapeCc = kTapeCc + LINE;
        auto tape = [&](int v) { R.mod[2].pos[(size_t)lt->element] = v; return R.host.plain(kTapeChannel, tapeCc, v, R.now()); };
        check(tape(0), "a TAPE fader's plain message is not taken as Canyon's"); R.run(0.1);
        const TapeData* old = R.e.voiceTape(LINE);
        R.toHost(R.mod[2].press(lw->element, true)); R.run(0.7); R.toHost(R.mod[2].press(lw->element, false)); R.run(0.1);
        check(R.e.armedVoice() == LINE, "holding LINE's WHEN did not put its strip in record");
        check(R.mod[2].state[(size_t)lw->element] == stArmed && R.mod[2].state[(size_t)lt->element] == stArmed, "an armed strip does not show red on its knob and fader (%d, %d)", R.mod[2].state[(size_t)lw->element], R.mod[2].state[(size_t)lt->element]);
        for (int v = 1; v <= 127; ++v) { tape(v); R.run(0.012); if (v == 40) check(R.e.rolling() && R.mod[2].state[(size_t)lt->element] == stTaking, "a rolling strip does not show steady red"); }
        R.run(0.5);
        check(R.e.armedVoice() < 0, "the pass did not end at the top of the strip");
        R.run(0.3);
        check(R.e.voiceTape(LINE) != old || R.shown.tape[LINE] != old, "nothing was printed by a take made over the plain messages");
        check(R.mod[2].state[(size_t)lt->element] == stPickupDown, "after a take the fader's light does not say bring it back down (state %d)", R.mod[2].state[(size_t)lt->element]);
        for (int v = 126; v >= 0; v -= 3) { tape(v); R.run(0.01); }
        tape(0); R.run(0.2);
        check(R.mod[2].state[(size_t)lt->element] == stLevel || R.mod[2].state[(size_t)lt->element] == stSelected, "the fader's light did not come back once the tape was picked up (state %d)", R.mod[2].state[(size_t)lt->element]);
        check(R.mod[2].level[(size_t)lt->element] >= 6, "a parked TAPE fader shows nothing under the head");
        // the light reads the tape: over the whole strip it is not one flat level
        {
            int lo = 127, hi = 0;
            for (int v = 0; v <= 127; v += 2) { tape(v); R.run(0.2); lo = std::min(lo, R.mod[0].level[4]); const int l = R.mod[2].level[(size_t)lt->element]; lo = std::min(lo, l); hi = std::max(hi, l); }
            check(hi == 44 && lo < 30, "sliding a TAPE fader does not show where the sound and its attacks are (levels %d to %d)", lo, hi);
            tape(0); R.run(0.2);
        }

        // ---- heartbeats ----
        const int acks = R.mod[0].acks;
        R.run(1.2);
        check(R.mod[0].acks >= acks + 2, "heartbeats are not answered (%d to %d)", acks, R.mod[0].acks);

        // ---- stale and foreign frames ----
        before = R.e.param(ring->id);
        {
            Imagined ghost = R.mod[5];
            ghost.seq = (R.mod[5].seq - 5) & 16383;                 // said long ago
            R.toHost(ghost.turn(ring->element, 9)); R.run(0.05);
            ghost = R.mod[5];
            ghost.session = (R.mod[5].session % 2000000) + 1;       // another session's
            R.toHost(ghost.turn(ring->element, 9)); R.run(0.05);
            Host::Bytes sf = R.mod[5].turn(ring->element, 9);
            R.mod[5].seq = (R.mod[5].seq - 1) & 16383;              // (that one was never Canyon's: not counted)
            sf[2] = kSf000Id[1]; sf[3] = kSf000Id[2];
            R.toHost(sf); R.run(0.05);
        }
        check(R.e.param(ring->id) == before, "an old frame, another session's or SF-000's turned a knob");
        check(!R.saidWith("SF-000"), "SF-000's frames were remarked on while Canyon's own modules are in");

        // ---- a second module claiming a place that is taken ----
        {
            Imagined twin; twin.at(3); twin.instance = 424242;
            R.toHost(twin.hello()); R.service();
            std::vector<Host::Bytes> back;
            for (const auto& b : R.sent) twin.hear(b, back);
            check(twin.rejects == 1 && twin.lastReject == rjRoleTaken && !twin.admitted, "a second module claiming the left EN16 was not refused");
            check(R.host.in(3) && R.saidWith("a second module says it is the left EN16"), "the refusal is not said, or the first module lost its place");
        }
        {
            Imagined stale; stale.at(1); stale.instance = 5; stale.revision = kProfileRevision + 1;
            const size_t n0 = R.sent.size();
            R.toHost(stale.hello()); R.service();
            std::vector<Host::Bytes> back;
            for (size_t i = n0; i < R.sent.size(); ++i) stale.hear(R.sent[i], back);
            check(stale.rejects == 1 && stale.lastReject == rjProfileMismatch, "a profile of another revision was not refused");
            Imagined v2; v2.at(1); v2.instance = 6; v2.version = kVersion + 1;
            const size_t n1 = R.sent.size();
            R.toHost(v2.hello()); R.service();
            Frame g;
            bool told = false;
            for (size_t i = n1; i < R.sent.size(); ++i) if (decode(R.sent[i].data(), R.sent[i].size(), g) && g.op == opReject && g.payload[5] == rjProtocolVersion) told = true;
            check(told, "a profile of another protocol version was not told so");
        }

        // ---- the Grid goes to another page with CHOKE held, and comes back with faders moved ----
        const Control* choke = R.ctl("CHOKE");
        const Control* heat = R.ctl("HEAT");
        const Control* gt = R.ctl("GROUND TAPE");
        R.toHost(R.mod[4].press(choke->element, true)); R.run(0.2);
        check(R.shown.choke == 1 && R.mod[4].state[(size_t)choke->element] == stFull, "CHOKE held is not held, or its light is not full");
        const float heatWas = R.e.param(heat->id), energyWas = R.e.param(energy->id), groundWas = R.e.param(gt->id);
        for (auto& m : R.mod) m.beating = false;                    // the page has changed: Canyon's profiles are not running
        R.run(4.6);
        check(R.host.modulesIn() == 0 && R.saidWith("the Grid has gone quiet"), "four seconds of silence did not let the modules go");
        check(R.shown.choke == 0, "a CHOKE held by a module that went away is still held");
        {
            Host::Bytes sf = R.mod[0].beat();
            R.mod[0].seq = (R.mod[0].seq - 1) & 16383;
            sf[2] = kSf000Id[1]; sf[3] = kSf000Id[2];
            R.toHost(sf); R.toHost(sf); R.service();
            check(R.count("it is on an SF-000 page") == 1, "SF-000's page is not named once when Canyon's modules are gone (%d)", R.count("it is on an SF-000 page"));
        }
        // on the other page the same faders were something else: three of them now stand elsewhere
        R.mod[4].pos[(size_t)heat->element] = (R.mod[4].pos[(size_t)heat->element] + 50) % 128;
        R.mod[1].pos[(size_t)energy->element] = 20;
        R.mod[0].pos[(size_t)gt->element] = 90;
        for (auto& m : R.mod) { m.lost(); m.beating = true; m.page = 3; }
        R.helloAll(); R.run(0.6);
        check(R.host.modulesIn() == kRoles && R.saidWith("the Grid is back: all six modules are in"), "the modules did not come back in");
        check(R.saidWith("3 faders and pots stand somewhere else"), "the faders that moved while the Grid was away are not counted out");
        check(R.e.param(heat->id) == heatWas && R.e.param(energy->id) == energyWas && R.e.param(gt->id) == groundWas, "a fader moved on another page changed Canyon when the Grid came back");
        check(!R.host.caught(4, heat->element) && !R.host.caught(1, energy->element) && !R.host.caught(0, gt->element), "a fader that came back elsewhere was not left waiting");
        check(R.host.caught(4, R.ctl("TOUCH")->element), "a fader that came back where it was is not simply live");
        check(R.mod[1].state[(size_t)energy->element] == stPickupUp, "ENERGY's light does not say bring it up (state %d)", R.mod[1].state[(size_t)energy->element]);
        check(R.mod[0].state[(size_t)gt->element] == stPickupDown, "GROUND's TAPE light does not say bring it down (state %d)", R.mod[0].state[(size_t)gt->element]);
        R.toHost(R.mod[1].moved(energy->element, 40)); R.run(0.1);
        check(R.e.param(energy->id) == energyWas, "a waiting fader moved Canyon before it was brought back");
        R.toHost(R.mod[1].moved(energy->element, 99)); R.run(0.1);
        check(std::fabs(R.e.param(energy->id) - 99.0f / 127.0f) < 1e-4f && R.mod[1].state[(size_t)energy->element] == stLevel, "a fader brought back to its value was not picked up");
        R.host.plain(kTapeChannel, kTapeCc + GROUND, 60, R.now()); R.run(0.1);
        check(R.e.param(gt->id) == groundWas, "a waiting TAPE fader moved the head");
        R.host.plain(kTapeChannel, kTapeCc + GROUND, 0, R.now()); R.run(0.1);     // through where it was
        check(R.host.caught(0, gt->element), "a TAPE fader brought back through its place was not picked up");

        // ---- Canyon restarted under modules that are still beating ----
        {
            GridRig N;
            Imagined m; m.at(2); m.session = 31337; m.admitted = m.ready = true;
            N.toHost(m.beat()); N.service();
            Frame g;
            bool asked = false;
            for (const auto& b : N.sent) if (decode(b.data(), b.size(), g) && g.op == opResync && g.role == 2) asked = true;
            check(asked && N.host.in(2), "a module beating in a session Canyon does not know is not asked to say HELLO, or not let back in");
            // a TAPE message from a module that is not in is not Canyon's to take
            check(!N.host.plain(kTapeChannel, kTapeCc, 64, N.now()), "a plain TAPE message was taken with no module in");
        }

        // ---- Canyon never makes a module say more at once than it can ----
        // (A module answers each asking with a HELLO and each WELCOME with two frames, and its output holds five or
        // so. Asked or welcomed in a run, it overruns: the Grid Editor's debugger shows that as #stdoFull.)
        {
            // one that beats on in a session Canyon does not know, and is not heard to say HELLO: asked once, and
            // again only when it is still beating most of a second later; not at every beat
            GridRig N;
            Imagined m; m.at(4); m.session = 4242; m.admitted = m.ready = true;
            std::vector<Host::Bytes> out;
            auto asked = [&] { int n = 0; Frame g; for (const auto& b : out) if (decode(b.data(), b.size(), g) && g.op == opResync && g.role == 4) ++n; return n; };
            const double t = 10.0;
            for (int i = 0; i < 20; ++i) { const auto b = m.beat(); N.host.receive(b.data(), b.size(), t + 0.05 * i); }    // (a run of them arriving together)
            N.host.service(t + 1.0, nullptr, out);
            const int run = asked();
            for (int i = 0; i < 4; ++i) { const auto b = m.beat(); N.host.receive(b.data(), b.size(), t + 1.5 + 0.5 * i); }
            N.host.service(t + 3.5, nullptr, out);
            check(run >= 1 && run <= 2 && asked() >= run + 2 && asked() <= run + 3, "a module beating in a session Canyon does not know was asked to say HELLO %d times in a second, and %d times in three and a half", run, asked());

            // HELLO, and HELLO again before its WELCOME can have reached it: welcomed once, and let in on that
            Imagined q; q.at(3);
            out.clear();
            { const auto b = q.hello(); N.host.receive(b.data(), b.size(), 20.0); }
            { const auto b = q.hello(); N.host.receive(b.data(), b.size(), 20.01); }
            { const auto b = q.hello(); N.host.receive(b.data(), b.size(), 20.02); }
            N.host.service(20.03, nullptr, out);
            int welcomes = 0;
            Frame g;
            for (const auto& b : out) if (decode(b.data(), b.size(), g) && g.op == opWelcome && g.role == 3) ++welcomes;
            std::vector<Host::Bytes> back;
            for (const auto& b : out) q.hear(b, back);
            for (const auto& b : back) N.host.receive(b.data(), b.size(), 20.04);
            check(welcomes == 1 && q.welcomes == 1 && N.host.in(3), "a module that said HELLO three times in a breath was welcomed %d times%s", welcomes, N.host.in(3) ? "" : ", and is not in");
            // one whose WELCOME never reached it says HELLO again a second later (as the helper does), and is welcomed then
            Imagined z; z.at(5);
            out.clear();
            { const auto b = z.hello(); N.host.receive(b.data(), b.size(), 30.0); }
            { const auto b = z.hello(); N.host.receive(b.data(), b.size(), 31.0); }
            N.host.service(31.01, nullptr, out);
            welcomes = 0;
            for (const auto& b : out) if (decode(b.data(), b.size(), g) && g.op == opWelcome && g.role == 5) ++welcomes;
            check(welcomes == 2, "a module that said HELLO again a second later, its WELCOME lost, was welcomed %d times in all, not twice", welcomes);
            // and one that is in, and says HELLO anew (its page was changed and changed back), is welcomed at once
            back.clear(); out.clear();
            { const auto b = q.hello(); N.host.receive(b.data(), b.size(), 20.1); }
            N.host.service(20.11, nullptr, out);
            welcomes = 0;
            for (const auto& b : out) if (decode(b.data(), b.size(), g) && g.op == opWelcome && g.role == 3) ++welcomes;
            check(welcomes == 1, "a module that is in and says HELLO anew was not welcomed again at once (%d)", welcomes);
        }

        // ---- frames that come late, or twice, are the wire's doing: left out, and the module is not refused for them ----
        {
            GridRig N;
            N.host.begin(N.now());
            N.helloAll(); N.run(0.6);
            check(N.host.modulesIn() == kRoles, "the six did not come in (%d)", N.host.modulesIn());
            const Control* ring = N.ctl("KNOCK RING");
            Imagined& m = N.mod[3];
            const float before = N.e.param(ring->id);
            // a hand busy on a knob while the Grid is busy: every third frame is overtaken by the one after it
            for (int i = 0; i < 30; ++i) {
                const Host::Bytes a = m.turn(ring->element, 1), b = m.turn(ring->element, 1);
                N.toHost(b); N.toHost(a);                    // (a arrives after b: it is old by then)
                N.run(0.04);
            }
            N.run(0.5);
            check(m.rejects == 0 && N.host.in(3) && !N.saidWith("same profile"), "a module whose frames came out of order was refused (%d refusals%s)", m.rejects, N.saidWith("same profile") ? ", as two modules on one profile" : "");
            check(N.e.param(ring->id) > before + 0.05f, "the knob did not move for the frames that did arrive in order");
            check(N.host.wire().late >= 30, "the frames that came late were not counted (%ld)", N.host.wire().late);
            // every frame twice (two ways round to the computer), heartbeats too, for eight seconds: nothing is done twice, nobody is refused
            N.run(1.0);
            const float top = N.e.param(ring->id);
            N.toHost(m.turn(ring->element, -3)); N.run(1.0);
            const float once = N.e.param(ring->id) - top;        // (what three detents down are worth, said once)
            { const Host::Bytes t = m.turn(ring->element, -3); N.toHost(t); N.toHost(t); }
            N.run(1.0);
            const float twice = N.e.param(ring->id) - top - once;
            check(once < -0.01f && std::fabs(twice - once) < 1e-4f, "a turn that came twice was taken twice (%.4f, and once is %.4f)", (double)twice, (double)once);
            for (int i = 0; i < 16; ++i) {
                for (auto& x : N.mod) x.beating = false;         // (said here by hand, each one twice)
                for (auto& x : N.mod) { const Host::Bytes bt = x.beat(); N.toHost(bt); N.toHost(bt); }
                N.run(0.5);
            }
            int refused = 0;
            for (auto& x : N.mod) refused += x.rejects;
            check(refused == 0 && N.host.modulesIn() == kRoles && !N.saidWith("same profile"), "modules whose every frame came twice were refused (%d refusals, %d in)", refused, N.host.modulesIn());
        }
        // ...and two modules that really are on one profile are still found out, by their heartbeats (grid/tests has
        // the whole of it, with the profiles' own Lua; here: the second counts for itself, behind the first)
        {
            GridRig N;
            N.host.begin(N.now());
            N.helloAll(); N.run(0.6);
            Imagined twin = N.mod[5];                            // the same profile, instance and session; its own count
            twin.seq = (N.mod[5].seq - 40) & 16383;
            for (int i = 0; i < 16; ++i) { N.toHost(twin.beat()); N.run(0.5); }
            check(N.saidWith("right EN16: the same profile is on two modules") && !N.host.in(5), "two modules on one profile, each beating on its own count, were not found out");
            // (and when the second's count is only a little behind the first's: its numbers are ones the first has used)
            GridRig M;
            M.host.begin(M.now());
            M.helloAll(); M.run(0.6);
            Imagined near = M.mod[3];
            near.seq = (M.mod[3].seq - 3) & 16383;
            for (int i = 0; i < 16; ++i) { M.run(0.25); M.toHost(near.beat()); M.run(0.25); }
            check(M.saidWith("left EN16: the same profile is on two modules") && !M.host.in(3), "two modules on one profile whose counts are close were not found out");
        }

        // ---- since revision 4 the TAPE faders come in numbered frames, as every other control does ----
        {
            GridRig N;
            for (auto& m : N.mod) m.tapePlain = false;
            N.run(0.05); N.helloAll(); N.run(0.5);
            check(!N.saidWith("plain MIDI") && !N.saidWith("40 ms frames"), "TAPE faders in frames were remarked on, as if something were missing");
            N.toHost(N.mod[0].moved(4, 77)); N.run(0.1);
            check(std::fabs(N.e.param(N.id("GROUND TAPE")) - 77.0f / 127.0f) < 1e-4f, "a TAPE fader arriving in a frame did not move the head");
        }

        // ---- two profiles on each other's modules ----
        {
            GridRig N;
            std::swap(N.mod[3].x, N.mod[5].x);
            N.run(0.05); N.helloAll(); N.run(0.5);
            check(N.saidWith("check: the left EN16 profile is on the module that sits where the right EN16 belongs") &&
                  N.saidWith("check: the right EN16 profile is on the module that sits where the left EN16 belongs"), "two swapped profiles are not pointed out");
            GridRig M;                              // the cable in another module moves every place alike: nothing to say
            for (auto& m : M.mod) { m.x -= 1; m.y += 1; }
            M.run(0.05); M.helloAll(); M.run(0.5);
            check(!M.saidWith("check:") && M.host.modulesIn() == kRoles, "a Grid cabled at another module is taken for misplaced");
        }

        // ---- the session's tape: PULSE held asks for it, and PULSE's light is red while it runs ----
        {
            Note nt;
            while (R.e.popNote(nt)) {}
            R.toHost(R.mod[1].press(pulse->element, true)); R.run(0.7); R.toHost(R.mod[1].press(pulse->element, false)); R.run(0.1);
            int asks = 0;
            while (R.e.popNote(nt)) asks += nt.kind == Note::SessionAsk ? 1 : 0;
            check(asks == 1, "holding PULSE's knob on the Grid did not ask for the session to be recorded (%d)", asks);
            R.e.sessionRecording(true); R.run(0.3);
            check(R.mod[1].state[(size_t)pulse->element] == stArmed, "PULSE's light does not blink while the session is recorded (state %d)", R.mod[1].state[(size_t)pulse->element]);
            R.e.sessionRecording(false); R.run(0.3);
            check(R.mod[1].state[(size_t)pulse->element] == stLevel, "PULSE's light did not come back when the recording stopped");
        }

        // ---- stopping ----
        R.toHost(R.mod[4].press(choke->element, true)); R.run(0.1);
        R.host.end();
        R.run(0.1);
        int nohost = 0;
        for (auto& m : R.mod) nohost += (!m.admitted && m.state[0] == stNoHost) ? 1 : 0;
        check(nohost == kRoles && R.shown.choke == 0, "stopping does not let go and drop the lights (%d modules told)", nohost);
    }
    // ---- the lights that keep time -------------------------------------------------------------
    // A rig with the hands somewhere sensible, the six modules in, and time not yet started.
    auto ready = [](GridRig& R) {
        R.mod[1].pos[4] = 83; R.mod[1].pos[5] = 64; R.mod[1].pos[6] = 64; R.mod[1].pos[7] = 25;      // ENERGY, WEIGHT, LIGHT, TENSION
        R.mod[4].pos[1] = 64; R.mod[4].pos[4] = 76; R.mod[4].pos[5] = 44; R.mod[4].pos[6] = 38; R.mod[4].pos[7] = 64;   // GEAR; TOUCH, HEAT, SPACE, MEMORY
        R.run(0.05); R.helloAll(); R.run(0.6);
        R.mostAtOnce = 0;
    };
    auto press = [](GridRig& R, const char* name) {
        const Control* c = R.ctl(name);
        R.toHost(R.mod[(size_t)c->module].press(c->element, true)); R.toHost(R.mod[(size_t)c->module].press(c->element, false));
    };
    auto rung = [](GridRig& R, const char* name, int place) {       // a clicking knob, turned to a place
        const Control* c = R.ctl(name);
        const int d = place - R.e.steppedIndex(c->id);
        if (d != 0) R.toHost(R.mod[(size_t)c->module].turn(c->element, d));
    };
    // Let time pass, holding every sixteenth a module shows against when the engine's own count says it is heard.
    // Returns the worst a step was off, in seconds; *order: how many steps did not follow the one before.
    // (the first sixteenth after time starts is counted apart: it cannot be told of before it is known of)
    struct Kept { double worst = 0.0, early = 0.0, first = 0.0; int outOfOrder = 0, wrongStep = 0, shown = 0; };
    auto keep = [](GridRig& R, double seconds, Kept& k) {
        std::array<size_t, kRoles> seen{};
        for (int r = 0; r < kRoles; ++r) seen[(size_t)r] = R.mod[(size_t)r].stepped.size();
        const int n = (int)std::lround(seconds / 0.01);
        for (int i = 0; i < n; ++i) {
            R.run(0.01);
            for (int r = 0; r < kRoles; ++r) {
                auto& st = R.mod[(size_t)r].stepped;
                for (size_t j = seen[(size_t)r]; j < st.size(); ++j) {
                    long long which = 0;
                    const double heard = R.heardNear(st[j].at, &which);
                    if (j == 0) k.first = std::max(k.first, std::fabs(st[j].at - heard));
                    else { k.worst = std::max(k.worst, std::fabs(st[j].at - heard)); k.early = std::max(k.early, heard - st[j].at); }
                    if ((int)(which % 16) != st[j].k) ++k.wrongStep;
                    if (j > 0 && st[j].k != ((st[j - 1].k + 1) & 15)) ++k.outOfOrder;
                    ++k.shown;
                }
                seen[(size_t)r] = st.size();
            }
        }
    };
    {
        GridRig R;
        ready(R);
        int running = 0, bars = 0;
        for (auto& m : R.mod) { running += m.ckRun ? 1 : 0; bars += m.haveGrid ? 1 : 0; }
        check(running == 0 && bars == 2, "before time starts a module's clock runs, or an EN16 has no bar to show (%d running, %d with a bar)", running, bars);
        // GROUND is on the beat and KNOCK on beat three: the left EN16 shows GROUND's bar, the voice nothing else has been touched since
        check(R.host.selected(0) == GROUND && R.host.selected(1) == DEEP, "the voices shown to begin with are not GROUND and DEEP");
        check(R.mod[3].bars[0][0] == 0x1111 && R.mod[3].bars[1][0] == 0x1111 && R.mod[3].cell(4) == 2 && R.mod[3].cell(5) == 0, "the left EN16 does not show GROUND on the four beats (%04x)", R.mod[3].bars[0][0]);
        check(R.mod[0].state[0] == stSelected && R.mod[0].state[1] == stLevel && R.mod[2].state[0] == stSelected, "the WHEN of the voice an EN16 shows is not amber, or another is");
        press(R, "STRIKE");
        Kept k;
        keep(R, 8.0, k);                                 // four bars at 120
        check(k.shown >= 5 * 62 && k.shown <= 5 * 66, "five modules did not each show the sixteenths of four bars (%d steps shown)", k.shown);
        check(k.outOfOrder == 0 && k.wrongStep == 0, "a module skipped a sixteenth, showed one twice or showed the wrong one (%d out of order, %d wrong)", k.outOfOrder, k.wrongStep);
        check(k.worst < 0.002, "a sixteenth was shown %.1f ms from when it is heard", k.worst * 1000.0);
        check(k.first < 0.025, "the one that starts time was shown %.1f ms late", k.first * 1000.0);
        check(R.mod[1].clocks == 0 && R.mod[1].stepped.empty(), "the middle EF44 was given a clock");
        check(R.mod[3].stepped.front().k == 0 && R.mod[3].stepped.front().cell == 2, "the first sixteenth shown is not the one, with GROUND landing on it (step %d)", R.mod[3].stepped.front().k);
        // traffic: a module is told where the bar is about once a beat, and the host never says much at once
        int clocks = 0;
        for (auto& m : R.mod) clocks += m.clocks;
        check(clocks >= 5 * 12 && clocks <= 5 * 22, "the modules were not told where the bar is about once a beat (%d times in sixteen beats)", clocks);
        check(R.mostAtOnce <= 3, "the host sent %d frames in one service", R.mostAtOnce);

        // a hand on KNOCK: the left EN16 is KNOCK's bar now, and its WHEN the amber one
        const Control* kr = R.ctl("KNOCK RING");
        R.toHost(R.mod[3].turn(kr->element, 1)); R.run(0.2);
        check(R.host.selected(0) == KNOCK && R.mod[3].bars[0][0] == 0x0100 && R.mod[0].state[1] == stSelected && R.mod[0].state[0] == stLevel,
              "turning one of KNOCK's knobs did not put KNOCK's bar on the left EN16 (voice %d, bar %04x)", R.host.selected(0), R.mod[3].bars[0][0]);
        // a fader that only trembles between two steps chooses nothing; one that is moved does
        R.host.plain(kTapeChannel, kTapeCc + SNAP, 1, R.now()); R.run(0.05);
        R.host.plain(kTapeChannel, kTapeCc + SNAP, 0, R.now()); R.run(0.1);
        check(R.host.selected(0) == KNOCK, "a TAPE fader trembling by one step took the EN16 from the voice in hand");
        R.host.plain(kTapeChannel, kTapeCc + SNAP, 9, R.now()); R.run(0.2);
        check(R.host.selected(0) == SNAP, "moving SNAP's TAPE fader did not put SNAP's bar on the left EN16");
        // muted, it strikes nowhere: its bar is bare and its WHEN blue
        press(R, "SNAP PRESENCE"); R.run(0.2);
        check(R.e.muted(SNAP) && R.mod[3].bars[0][0] == 0 && R.mod[3].bars[0][1] == 0 && R.mod[0].state[2] == stMuted, "a muted voice still shows strikes on its bar (%04x)", R.mod[3].bars[0][0]);
        press(R, "SNAP PRESENCE"); R.run(0.2);
        check(R.mod[3].bars[0][0] == 0x1010, "SNAP let back in does not show beats two and four (%04x)", R.mod[3].bars[0][0]);

        // the pace changes: forty beats a minute faster, and the lights stay with what is heard
        const Control* pulse = R.ctl("PULSE");
        R.toHost(R.mod[1].turn(pulse->element, 40));
        Kept g;
        keep(R, 4.0, g);
        check(g.outOfOrder == 0 && g.wrongStep == 0 && g.worst < 0.012, "a change of pace lost the lights (%d out of order, %d wrong, %.1f ms off)", g.outOfOrder, g.wrongStep, g.worst * 1000.0);
        Kept g2;
        keep(R, 3.0, g2);
        check(g2.outOfOrder == 0 && g2.wrongStep == 0 && g2.worst < 0.002, "at the new pace a sixteenth is shown %.1f ms from when it is heard", g2.worst * 1000.0);
        // swing: the offbeat sixteenths are heard later, and shown later
        const Control* feel = R.ctl("FEEL");
        R.toHost(R.mod[4].moved(feel->element, 76)); R.run(1.0);
        Kept sw;
        keep(R, 3.0, sw);
        check(sw.outOfOrder == 0 && sw.wrongStep == 0 && sw.worst < 0.0025, "with swing a sixteenth is shown %.1f ms from when it is heard", sw.worst * 1000.0);
        {
            // (and the swing is really there: offbeat sixteenths come more than a tenth of a sixteenth late)
            const auto& st = R.mod[5].stepped;
            const size_t n = st.size();
            const double per = R.shown.per16 / R.fs;
            double evenToOdd = 0.0;
            for (size_t j = n - 8; j + 1 < n; ++j) if ((st[j].k & 1) == 0) evenToOdd = st[j + 1].at - st[j].at;
            check(evenToOdd > 1.25 * per, "swing does not reach the lights (an offbeat sixteenth %.3f of a sixteenth after the one before)", evenToOdd / per);
        }
        R.toHost(R.mod[4].moved(feel->element, 0)); R.run(1.0);

        // STRIKE again while time runs: the nearest beat is renamed the one, and the lights with it
        {
            while (std::fmod(R.shown.pos16, 16.0) < 9.2 || std::fmod(R.shown.pos16, 16.0) > 9.8) R.run(0.005);
            press(R, "STRIKE");
            R.run(0.4);
            Kept a;
            keep(R, 2.0, a);
            check(a.wrongStep == 0 && a.worst < 0.002, "after STRIKE renamed the one the lights are not on the engine's count (%d wrong, %.1f ms)", a.wrongStep, a.worst * 1000.0);
        }
        // a module that comes again (its page was changed and changed back) is told everything again
        {
            R.mod[5].lost();
            R.toHost(R.mod[5].hello()); R.run(0.5);
            check(R.mod[5].admitted && R.mod[5].ckRun && R.mod[5].haveGrid && R.mod[5].look[0] == kLook[0], "a module that came again was not told the bar, the clock and how bright");
            Kept a;
            keep(R, 1.5, a);
            check(a.outOfOrder == 0 && a.wrongStep == 0 && a.worst < 0.002, "a module that came again does not keep time (%d out of order, %.1f ms)", a.outOfOrder, a.worst * 1000.0);
        }
        // RISE and FALL walk the chord up and down the scale the pot has picked; amber is the shorter way home
        {
            const Control* rise = R.ctl("RISE");
            const Control* fall = R.ctl("FALL");
            R.toHost(R.mod[4].moved(R.ctl("SCALE")->element, 64)); R.run(0.2);
            check(R.e.scale() == kScaleHome && R.e.degree() == 0 && R.mod[4].state[(size_t)fall->element] == stLevel && R.mod[4].state[(size_t)rise->element] == stLevel,
                  "at home in Dorian FALL or RISE is lit as a way home (scale %d, degree %d)", R.e.scale(), R.e.degree());
            press(R, "RISE"); R.run(0.2);
            check(R.e.degree() == 1 && R.mod[4].state[(size_t)fall->element] == stSelected && R.mod[4].state[(size_t)rise->element] == stLevel,
                  "RISE did not walk the chord up one, or FALL is not amber as the way home (degree %d)", R.e.degree());
            press(R, "FALL"); press(R, "FALL"); R.run(0.2);
            check(R.e.degree() == 6 && R.mod[4].state[(size_t)rise->element] == stSelected && R.mod[4].state[(size_t)fall->element] == stLevel,
                  "FALL twice did not walk the chord to the one below home, or RISE is not amber (degree %d)", R.e.degree());
            press(R, "RISE"); R.run(0.2);
            check(R.e.degree() == 0, "the chord did not come home");
        }
        // the modules gone, nothing is left stepping
        R.host.end(); R.run(0.2);
        int still = 0;
        for (auto& m : R.mod) still += (!m.ckRun && m.head < 0) ? 1 : 0;
        check(still == kRoles, "stopping Canyon left %d modules' lights stepping", kRoles - still);
    }
    // ---- a sound card that takes its time, and modules whose timers run late ----
    {
        GridRig R;
        R.latency = 0.034;
        ready(R);
        press(R, "STRIKE");
        Kept k;
        keep(R, 4.0, k);
        check(k.outOfOrder == 0 && k.wrongStep == 0 && k.worst < 0.002, "with 34 ms between a sample made and heard, a sixteenth is shown %.1f ms from when it is heard", k.worst * 1000.0);
        check(R.mod[3].stepped.front().k == 0 && k.first < 0.002, "with a slow sound card the one that starts time is not shown as it is heard (step %d, %.1f ms off)", R.mod[3].stepped.front().k, k.first * 1000.0);
        for (auto& m : R.mod) m.lag = 0.003;            // every timer fires three thousandths late, and each step is timed from the last
        Kept l;
        keep(R, 6.0, l);
        check(l.outOfOrder == 0 && l.wrongStep == 0, "late timers made a module skip or repeat a sixteenth (%d out of order, %d wrong)", l.outOfOrder, l.wrongStep);
        check(l.worst < 0.020 && l.early < 0.002, "late timers put the lights %.1f ms behind (and %.1f ms ahead)", l.worst * 1000.0, l.early * 1000.0);
    }
    // ---- what the lights say will strike is what strikes ----
    {
        GridRig R;
        ready(R);
        rung(R, "PULSE", 120); R.run(0.1);              // (180 beats a minute: more bars to the second)
        press(R, "STRIKE");
        // Over some bars: every strike the engine makes falls on a sixteenth lit for that voice, and every lit one is struck.
        auto agree = [&](double seconds, const char* what) {
            R.run(1.2);                                 // (what was just changed has settled)
            const int cyc = R.shown.cycleTicks;
            std::vector<int> struck((size_t)(kVoices * cyc), 0), passed((size_t)cyc, 0);
            uint32_t was[kVoices];
            for (int v = 0; v < kVoices; ++v) was[v] = R.shown.strikes[v];
            long long last = -1, first = -1;
            const int n = (int)std::lround(seconds / 0.005);
            for (int i = 0; i < n; ++i) {
                R.run(0.005);
                const long long tick = ((long long)std::floor(R.shown.pos16 + 0.25) % cyc + cyc) % cyc;
                if (first < 0) first = tick;
                if (tick != last) { ++passed[(size_t)tick]; last = tick; }
                for (int v = 0; v < kVoices; ++v) {
                    if (R.shown.strikes[v] != was[v] && tick != first) struck[(size_t)(v * cyc + tick)] += (int)(R.shown.strikes[v] - was[v]);
                    was[v] = R.shown.strikes[v];
                }
            }
            int wrong = 0, lit = 0;
            for (int v = 0; v < kVoices; ++v)
                for (long long t = 0; t < cyc; ++t) {
                    if (t == first || t == last || passed[(size_t)t] == 0) continue;      // (the ticks the watching began and ended in)
                    const std::pair<int, int> b = R.host.bar(v, t / 16);
                    const int want = (((b.first | b.second) >> (t % 16)) & 1) * passed[(size_t)t];
                    lit += want;
                    if (struck[(size_t)(v * cyc + t)] != want) { if (!quiet && wrong < 3) std::printf("  (%s: %s at sixteenth %lld of the cycle: lit %d, struck %d)\n", what, voiceDef(v).name, t, want, struck[(size_t)(v * cyc + t)]); ++wrong; }
                }
            check(wrong == 0 && lit > 0, "%s: the lights and the strikes differ at %d places (%d strikes lit)", what, wrong, lit);
        };
        agree(11.0, "as it starts");
        const Control* energy = R.ctl("ENERGY");
        R.toHost(R.mod[1].moved(energy->element, 38)); agree(11.0, "ENERGY at 30%");
        R.toHost(R.mod[1].moved(energy->element, 58)); agree(11.0, "ENERGY at 46%");
        R.toHost(R.mod[1].moved(energy->element, 122)); agree(11.0, "ENERGY at 96%, the rung of ghosts");
        R.toHost(R.mod[1].moved(energy->element, 83));
        rung(R, "GROUND WHEN", 2); rung(R, "KNOCK WHEN", 5); rung(R, "SNAP WHEN", 11); rung(R, "DUST WHEN", 12);
        rung(R, "DEEP WHEN", 1); rung(R, "BED WHEN", 3); rung(R, "LINE WHEN", 9); rung(R, "HAZE WHEN", 0);
        agree(11.0, "every voice somewhere else on the ladder");
        R.toHost(R.mod[1].moved(energy->element, 100)); agree(11.0, "the same at ENERGY 79%");
        rung(R, "CYCLE", 0); agree(6.0, "a cycle of one bar");
        rung(R, "CYCLE", 1); agree(8.0, "a cycle of two bars");
        R.toHost(R.mod[4].moved(R.ctl("FEEL")->element, 76)); agree(8.0, "with swing");
        press(R, "KNOCK PRESENCE"); agree(6.0, "with KNOCK muted");
        check(R.mostAtOnce <= 3, "the host sent %d frames in one service", R.mostAtOnce);
    }
    if (count) *count = checks;
    return fails;
}

} // namespace grid
} // namespace canyon
