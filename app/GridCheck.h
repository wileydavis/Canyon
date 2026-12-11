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

    Imagined() { state.fill(-1); level.fill(-1); }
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
    void lost() { session = 0; admitted = ready = false; state.fill(stNoHost); level.fill(0); }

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
            state.fill(stOff); level.fill(0);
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
                if (e < elements()) { state[(size_t)e] = f.payload[(size_t)(2 + 3 * i)]; level[(size_t)e] = f.payload[(size_t)(3 + 3 * i)]; }
            }
        }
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
    void service() {
        feed.pump();
        haveShown = feed.latest(shown) || haveShown;
        std::vector<Host::Bytes> out;
        host.service(now(), haveShown ? &shown : nullptr, out);
        for (int guard = 0; !out.empty() && guard < 8; ++guard) {
            std::vector<Host::Bytes> back;
            for (const auto& b : out) { sent.push_back(b); for (auto& m : mod) m.hear(b, back); }
            for (const auto& b : back) toHost(b);
            out.clear();
            host.service(now(), haveShown ? &shown : nullptr, out);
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
        for (auto& m : R.mod) for (int e = 0; e < m.elements(); ++e) if (m.state[(size_t)e] < 0 || R.host.fed(m.role, e).first != m.state[(size_t)e]) ++dark;
        check(dark == 0, "%d lights were never told what to be", dark);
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
            int rises = 0;
            bool was = false;
            for (int i = 0; i < 400; ++i) {
                R.run(0.005);
                const bool lit = R.mod[4].state[(size_t)strike->element] == stFull || R.mod[4].level[(size_t)strike->element] >= 30;
                if (lit && !was) ++rises;
                was = lit;
            }
            check(rises >= 3 && rises <= 5, "STRIKE's light does not beat with the pulse (%d flashes in a bar)", rises);
        }
        const Control* pres = R.ctl("SNAP PRESENCE");
        R.toHost(R.mod[3].press(pres->element, true)); R.toHost(R.mod[3].press(pres->element, false)); R.run(0.2);
        check(R.e.muted(SNAP), "pressing PRESENCE did not mute");
        check(R.mod[3].state[(size_t)pres->element] == stMuted && R.mod[0].state[(size_t)R.ctl("SNAP WHEN")->element] == stMuted, "a muted voice does not show drained on PRESENCE and WHEN");
        R.toHost(R.mod[3].press(pres->element, true)); R.toHost(R.mod[3].press(pres->element, false)); R.run(0.2);
        check(!R.e.muted(SNAP) && R.mod[3].state[(size_t)pres->element] == stLevel, "pressing PRESENCE again did not bring the voice back");
        // an edge said twice does nothing twice
        R.toHost(R.mod[3].press(pres->element, true)); R.toHost(R.mod[3].press(pres->element, true)); R.toHost(R.mod[3].press(pres->element, false)); R.run(0.1);
        check(R.e.muted(SNAP), "a press said twice toggled twice");
        R.toHost(R.mod[3].press(pres->element, true)); R.toHost(R.mod[3].press(pres->element, false)); R.run(0.1);

        // ---- a fader that is not a TAPE, by frames ----
        const Control* energy = R.ctl("ENERGY");
        R.toHost(R.mod[1].moved(energy->element, 100)); R.run(0.3);
        check(std::fabs(R.e.param(energy->id) - 100.0f / 127.0f) < 1e-4f, "ENERGY did not follow its fader");
        check(R.mod[1].level[(size_t)energy->element] == 4 + (int)std::lround(40.0 * 100.0 / 127.0), "ENERGY's light does not follow it");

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
        check(R.mod[2].state[(size_t)lt->element] == stLevel, "the fader's light did not come back once the tape was picked up (state %d)", R.mod[2].state[(size_t)lt->element]);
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

        // ---- a module whose firmware cannot send plain MIDI: its TAPE faders come in frames ----
        {
            GridRig N;
            for (auto& m : N.mod) m.tapePlain = false;
            N.run(0.05); N.helloAll(); N.run(0.5);
            check(N.saidWith("cannot send plain MIDI"), "a TAPE module without plain MIDI is not remarked on");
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
            check(R.mod[1].state[(size_t)pulse->element] == stTaking, "PULSE's light is not red while the session is recorded (state %d)", R.mod[1].state[(size_t)pulse->element]);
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
    if (count) *count = checks;
    return fails;
}

} // namespace grid
} // namespace canyon
