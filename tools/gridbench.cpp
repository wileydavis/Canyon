// canyon-gridbench: the real Grid host and the real engine on a bench, driven
// by lines on stdin. grid/tests runs the real profiles' Lua in a stand-in for
// the Grid's runtime and wires it to this, so that the two ends that will meet
// on the desk have met before.
//
//   rx <hex>            a SysEx message from the Grid
//   cc <ch> <num> <val> a plain controller from the Grid          -> plain 0|1
//   run <ms>            let that much time pass (audio runs, the host is served every 5 ms)
//   latency <ms>        how long after a sample is made it is heard (the lights are timed to that)
//   begin | end         the host starts listening | stops
//   get <what> [..]     param NAME | step NAME | started | armed | rolling | muted V | choke | cue V | in | tape V
//   said                the lines the host has said since last asked
// Frames the host sends come out as "tx <hex>" as they are made; every command ends with "ok".
#define private public
#include "../engine/Engine.h"
#undef private
#include "../engine/Reel.h"
#include "../app/Feed.h"
#include "../app/GridHost.h"
#include "../app/Surface.h"

#include <cstdio>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace canyon;

int main() {
    Engine e;
    const double fs = 48000.0;
    e.setSynchronous(true);
    e.prepare(fs, "");
    {
        std::vector<float> buf;
        for (int v = 0; v < kVoices; ++v) { makeStarterTape(v, fs, buf); e.setTapeFromAudio(v, buf.data(), buf.size(), fs, 120.0f); }
    }
    Feed feed;
    feed.attach(&e);
    const std::vector<Control> surface = makeSurface();
    grid::Host host(surface);
    std::vector<std::string> said;
    host.control = [&](const ControlEvent& ev) { e.control(ev); };
    host.say = [&](const std::string& s) { said.push_back(s); };

    long long samples = 0;
    double phase = 0.0, latency = 0.0;
    Shown shown;
    bool haveShown = false;
    auto now = [&] { return (double)samples / fs; };
    auto service = [&] {
        feed.pump();
        haveShown = feed.latest(shown) || haveShown;
        std::vector<grid::Host::Bytes> out;
        // (when a sample is heard: `latency` after it is made; the lights are timed to that)
        grid::Host::StepClock ck;
        ck.run = shown.started != 0 && shown.follow != 2;
        ck.pos = shown.pos16; ck.at = shown.at / fs + latency; ck.period = shown.per16 / fs;
        host.service(now(), haveShown ? &shown : nullptr, out, haveShown ? &ck : nullptr);
        for (const auto& b : out) {
            std::printf("tx ");
            for (uint8_t x : b) std::printf("%02x", x);
            std::printf("\n");
        }
    };
    auto byName = [&](const std::string& name) -> const Control* {
        for (const auto& c : surface) if (c.name == name) return &c;
        return nullptr;
    };

    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::string cmd;
        in >> cmd;
        if (cmd == "quit") break;
        if (cmd == "rx") {
            std::string hex;
            in >> hex;
            std::vector<uint8_t> b;
            for (size_t i = 0; i + 1 < hex.size(); i += 2) b.push_back((uint8_t)std::stoi(hex.substr(i, 2), nullptr, 16));
            host.receive(b.data(), b.size(), now());
        } else if (cmd == "cc") {
            int ch = 0, num = 0, val = 0;
            in >> ch >> num >> val;
            std::printf("plain %d\n", host.plain(ch, num, val, now()) ? 1 : 0);
        } else if (cmd == "run") {
            double ms = 0.0;
            in >> ms;
            const long long until = samples + (long long)std::llround(ms * 0.001 * fs);
            float inb[48], l[48], r[48];
            while (samples < until) {
                const int n = (int)std::min<long long>(48, until - samples);
                for (int k = 0; k < n; ++k) { inb[k] = 0.3f * (float)std::sin(phase); phase += 6.283185307 * 330.0 / fs; }
                e.process(inb, l, r, n);
                samples += n;
                if (samples % 240 == 0) service();
            }
            service();
        } else if (cmd == "latency") {
            double ms = 0.0;
            in >> ms;
            latency = ms * 0.001;
        } else if (cmd == "begin") {
            host.begin(now());
            service();
        } else if (cmd == "end") {
            host.end();
            service();
        } else if (cmd == "said") {
            for (const auto& s : said) std::printf("said %s\n", s.c_str());
            said.clear();
        } else if (cmd == "get") {
            std::string what, rest;
            in >> what;
            std::getline(in, rest);
            while (!rest.empty() && rest.front() == ' ') rest.erase(rest.begin());
            feed.pump();
            haveShown = feed.latest(shown) || haveShown;
            if (what == "param") { const Control* c = byName(rest); std::printf("val %.6f\n", c ? (double)e.param(c->id) : -1.0); }
            else if (what == "step") { const Control* c = byName(rest); std::printf("val %d\n", c ? e.steppedIndex(c->id) : -1); }
            else if (what == "started") std::printf("val %d\n", e.started() ? 1 : 0);
            else if (what == "armed") std::printf("val %d\n", e.armedVoice());
            else if (what == "rolling") std::printf("val %d\n", e.rolling() ? 1 : 0);
            else if (what == "muted") std::printf("val %d\n", e.muted(std::atoi(rest.c_str())) ? 1 : 0);
            else if (what == "choke") std::printf("val %d\n", e.chokeHeld_ ? 1 : 0);
            else if (what == "cue") std::printf("val %.6f\n", (double)e.cue(std::atoi(rest.c_str())));
            else if (what == "in") std::printf("val %d\n", host.modulesIn());
            else if (what == "tape") std::printf("val %p\n", (const void*)e.voiceTape(std::atoi(rest.c_str())));
            else if (what == "dropped") std::printf("val %ld\n", host.dropped());
            else if (what == "surface") {
                for (const auto& c : surface) std::printf("ctl %d %d %c %s\n", c.module, c.element, c.kind == K_ABS ? 'a' : (c.kind == K_TURN ? 't' : (c.kind == K_PUSH ? 'p' : 'b')), c.name.c_str());
                std::printf("val %zu\n", surface.size());
            }
            else if (what == "caught") { int r = 0, el = 0; std::istringstream rr(rest); rr >> r >> el; std::printf("val %d\n", host.caught(r, el) ? 1 : 0); }
            else if (what == "placeused") std::printf("val %d\n", e.placeUsed(std::atoi(rest.c_str())) ? 1 : 0);
            else if (what == "scale") std::printf("val %d\n", e.scale());
            else if (what == "degree") std::printf("val %d\n", e.degree());
            // where time is, for the lights: sixteenths past the cycle's one at the moment `at` (seconds), a sixteenth's length, the cycle, FEEL
            else if (what == "time") std::printf("val %.6f %.6f %.6f %d %.4f %d\n", shown.pos16, shown.at / fs + latency, shown.per16 / fs, shown.cycleTicks, (double)shown.value[globalParamId(GP_FEEL)], (int)shown.started);
            else if (what == "strikes") { std::printf("val"); for (int v = 0; v < kVoices; ++v) std::printf(" %u", shown.strikes[v]); std::printf("\n"); }
            else if (what == "selected") std::printf("val %d\n", host.selected(std::atoi(rest.c_str())));
            else if (what == "bar") { int v = 0, b = 0; std::istringstream rr(rest); rr >> v >> b; const auto w = host.bar(v, b); std::printf("val %d %d\n", w.first, w.second); }
            else if (what == "now") std::printf("val %.6f\n", now());
            else std::printf("val ?\n");
        }
        std::printf("ok\n");
        std::fflush(stdout);
    }
    return 0;
}
