// CANYON - the app. No window: a sound card, a Grid, a line of text when
// something is worth saying, and (Screen.h) a page to learn it by. Everything
// musical lives in engine/. The Grid is heard two ways: through Canyon's own
// profiles (GridHost.h; nothing to set up here), or as plain MIDI from a page
// on the factory profile, through a map made once (--map, --learn).
#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#include "../third_party/miniaudio.h"
#include "../third_party/RtMidi.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "../engine/Engine.h"
#include "../engine/Reel.h"
#include "../tools/Script.h"
#include "Surface.h"
#include "Feed.h"
#include "Screen.h"
#include "GridHost.h"
#include "GridCheck.h"
#include "Recorder.h"
#include "Samples.h"
#include "Clock.h"
#include "../build/ScreenPage.h"   // made from app/screen.html by build.sh

using namespace canyon;

// ---------------------------------------------------------------------------
struct App {
    Engine engine;
    std::mutex ctl;                 // MIDI thread and main thread both send controls; the audio thread only reads
    std::vector<Control> surface = makeSurface();
    grid::Host host{surface};       // the other end of Canyon's own Grid profiles
    std::unique_ptr<RtMidiOut> midiOut;
    std::mutex outM;                // the port the host answers on: the Grid's service thread sends, the main thread opens and closes
    bool outOpen = false;
    Recorder recorder;              // the session, on its way to disk
    TimeMap timeMap;                // how the computer's clock and the engine's samples lie against each other
    long long samples = 0;          // how many the engine has been asked for (the audio thread's)
    bool keepTime = false;          // a MIDI clock is being sent or followed, so the time map is kept
    std::map<int, int> lookup;      // (note?1:0)<<12 | channel<<8 | number  ->  index into surface
    std::map<int, int> lsbLookup;   // channel<<8 | number -> index, for the fine half of a high-resolution fader
    int inChannel = 0, inChannels = 1;
    std::atomic<bool> quit{false};
    std::atomic<Screen*> screen{nullptr};   // the page for learning by, if it is being served
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    // encoders
    enum EncMode { Auto, Absolute, BinOffset, TwosComp } encMode = Auto;
    int lastEnc[kNumParams];
    int lastMsb[kNumParams];
    float knobScale = 1.0f;
    // watching the wire
    bool monitor = false;
    std::mutex capM;
    std::condition_variable capCv;
    bool capWant = false, capNote = false, capGot = false;
    int capCh = 0, capNum = 0;

    double now() const { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); }
    void send(const ControlEvent& e) { std::lock_guard<std::mutex> g(ctl); engine.control(e); }

    void rebuildLookup() {
        lookup.clear(); lsbLookup.clear();
        for (size_t i = 0; i < surface.size(); ++i) {
            const Control& c = surface[i];
            if (c.channel < 0) continue;
            lookup[((c.note ? 1 : 0) << 12) | (c.channel << 8) | c.number] = (int)i;
            if (c.lsb >= 0) lsbLookup[(c.channel << 8) | c.lsb] = (int)i;
        }
    }

    // An endless knob, however the Grid chooses to report it, as clicks.
    int encoderClicks(const Control& c, int v) {
        int& last = lastEnc[c.id];
        if (encMode == Auto) {
            // A knob that reports where it is never says the same thing twice in the middle
            // of its range; one that reports how far it moved says little else.
            if (v == last && v >= 48 && v <= 80 && v != 64) { encMode = BinOffset; std::printf("  (encoders are sending relative clicks, centred on 64)\n"); }
            else if (v == last && v >= 1 && v <= 15) { encMode = TwosComp; std::printf("  (encoders are sending relative clicks, two's complement)\n"); }
        }
        int clicks = 0;
        if (encMode == BinOffset) clicks = v - 64;
        else if (encMode == TwosComp) clicks = v < 64 ? v : v - 128;
        else {
            if (last < 0) clicks = 0;                 // first sight: no way to know which way it moved
            else if (v == last) clicks = v == 0 ? -1 : (v == 127 ? 1 : 0);   // leaning on an end stop still counts
            else clicks = v - last;
        }
        last = v;
        return clicks;
    }

    void midi(const std::vector<unsigned char>& m) {
        if (m.empty()) return;
        if (m[0] == 0xF0) {
            // a module on Canyon's own profiles (or on SF-000's, which is not for us)
            if (monitor) { const std::string d = grid::Host::describe(m.data(), m.size()); if (!d.empty()) std::printf("  %s\n", d.c_str()); }
            host.receive(m.data(), m.size(), now());
            return;
        }
        if (m.size() < 3) return;
        const int status = m[0] & 0xF0, ch = m[0] & 0x0F, num = m[1], val = m[2];
        const bool isNote = status == 0x90 || status == 0x80, isCc = status == 0xB0;
        if (monitor) std::printf("  %s  channel %2d  number %3d  value %3d\n", isCc ? "controller" : (isNote ? "note      " : "other     "), ch, num, val);
        if (!isNote && !isCc) return;
        if (isCc && host.plain(ch, num, val, now())) return;   // a TAPE fader of a module on Canyon's profiles
        {
            std::lock_guard<std::mutex> g(capM);
            if (capWant && isNote == capNote && (!isNote || (status == 0x90 && val > 0))) {
                capCh = ch; capNum = num; capGot = true; capWant = false;
                capCv.notify_all();
                return;
            }
        }
        const double t = now();
        if (isCc) {
            auto fine = lsbLookup.find((ch << 8) | num);
            if (fine != lsbLookup.end()) {
                const Control& c = surface[(size_t)fine->second];
                if (lastMsb[c.id] >= 0) { ControlEvent e; e.type = ControlEvent::Abs; e.id = (int16_t)c.id; e.value = (float)((lastMsb[c.id] << 7) | val) / 16383.0f; e.time = t; send(e); }
                return;
            }
        }
        auto it = lookup.find(((isNote ? 1 : 0) << 12) | (ch << 8) | num);
        if (it == lookup.end()) return;
        const Control& c = surface[(size_t)it->second];
        ControlEvent e;
        e.id = (int16_t)c.id;
        e.time = t;
        switch (c.kind) {
            case K_ABS:
                if (c.lsb >= 0) { lastMsb[c.id] = val; return; }   // wait for the fine half
                e.type = ControlEvent::Abs; e.value = (float)val / 127.0f; send(e); break;
            case K_TURN: {
                const int clicks = encoderClicks(c, val);
                if (clicks == 0) return;
                e.type = ControlEvent::EncTicks;
                e.value = (float)(Engine::paramIsStepped(c.id) ? clicks : (int)std::lround((float)clicks * knobScale));
                if (e.value == 0.0f) e.value = clicks > 0 ? 1.0f : -1.0f;
                send(e); break;
            }
            case K_PUSH: e.type = ControlEvent::EncPush; e.down = (status == 0x90 && val > 0) ? 1 : 0; send(e); break;
            case K_BUTTON: e.type = ControlEvent::Btn; e.down = (status == 0x90 && val > 0) ? 1 : 0; send(e); break;
        }
    }

    // wait for the next controller (or the next press), up to some seconds
    bool capture(bool note, double seconds, int& ch, int& num) {
        std::unique_lock<std::mutex> g(capM);
        capWant = true; capNote = note; capGot = false;
        const auto until = std::chrono::steady_clock::now() + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(seconds));
        bool ok = false;
        while (!ok && !quit.load() && std::chrono::steady_clock::now() < until)   // in short waits, so Ctrl-C is heard
            ok = capCv.wait_for(g, std::chrono::milliseconds(100), [&] { return capGot; });
        capWant = false;
        if (ok) { ch = capCh; num = capNum; }
        return ok;
    }
    // the page rings the control a mapping pass is asking for
    void sessionFlag(bool on) { ControlEvent e; e.type = ControlEvent::SessionRec; e.down = on ? 1 : 0; send(e); }
    void asking(const Control* c) { if (Screen* sc = screen.load()) sc->asking(!c ? -1 : (c->kind == K_BUTTON ? shownButton(c->id) : c->id)); }
    // what the Grid host has to say to its modules, out through the port (the Grid's service thread only)
    void sendOut(const std::vector<grid::Host::Bytes>& frames) {
        std::lock_guard<std::mutex> g(outM);
        if (!midiOut || !outOpen) return;
        for (const auto& f : frames) { try { midiOut->sendMessage(f.data(), f.size()); } catch (RtMidiError&) {} }
    }
    const Control* byName(const char* name) const { for (const auto& c : surface) if (c.name == name) return &c; return nullptr; }
};

static App* gApp = nullptr;
static void onSignal(int) { if (gApp) gApp->quit.store(true); }
static void midiCallback(double, std::vector<unsigned char>* m, void* user) { if (m) ((App*)user)->midi(*m); }

static void audioCallback(ma_device* dev, void* out, const void* in, ma_uint32 frames) {
    App* a = (App*)dev->pUserData;
    float* o = (float*)out;
    const float* i = (const float*)in;
    float mono[512], l[512], r[512];
    if (a->keepTime) a->timeMap.mark(a->samples, steadyNow());
    ma_uint32 done = 0;
    while (done < frames) {
        const ma_uint32 n = std::min<ma_uint32>(512, frames - done);
        for (ma_uint32 k = 0; k < n; ++k) mono[k] = i ? i[(done + k) * (ma_uint32)a->inChannels + (ma_uint32)a->inChannel] : 0.0f;
        a->engine.process(mono, l, r, (int)n);
        a->recorder.push(l, r, (int)n);
        for (ma_uint32 k = 0; k < n; ++k) { o[(done + k) * 2] = l[k]; o[(done + k) * 2 + 1] = r[k]; }
        done += n;
    }
    a->samples += frames;
}

// MIDI clock from another machine: each message stamped with the engine sample it arrived at.
static void clockCallback(double, std::vector<unsigned char>* m, void* user) {
    App* a = (App*)user;
    if (!m || m->empty()) return;
    ControlEvent e;
    switch ((*m)[0]) {
        case 0xF8:
            if (!a->timeMap.ready()) return;
            e.type = ControlEvent::ClockTick;
            e.time = a->timeMap.sampleAt(steadyNow());
            break;
        case 0xFA: e.type = ControlEvent::ClockStart; break;
        case 0xFB: e.type = ControlEvent::ClockContinue; break;
        case 0xFC: e.type = ControlEvent::ClockStop; break;
        default: return;
    }
    a->send(e);
}

// ---------------------------------------------------------------------------
// The map: which message each control sends. Kept as plain text.
// ---------------------------------------------------------------------------
static bool saveMap(const App& a, const std::string& path) {
    std::ofstream f(path);
    if (!f) return false;
    f << "# Canyon: what each control on the Grid sends. name | channel | number | fine-half number (or -1)\n";
    for (const auto& c : a.surface) if (c.channel >= 0) f << c.name << " | " << c.channel << " | " << c.number << " | " << c.lsb << "\n";
    return (bool)f;
}

static int loadMap(App& a, const std::string& path) {
    std::ifstream f(path);
    if (!f) return 0;
    std::string line;
    int n = 0;
    while (std::getline(f, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream ss(line);
        std::string name, tok;
        if (!std::getline(ss, name, '|')) continue;
        while (!name.empty() && name.back() == ' ') name.pop_back();
        if (name == "TRAIL") name = "SCALE"; else if (name == "BACK") name = "FALL"; else if (name == "KEEP") name = "RISE";   // (their names until v0.5)
        int vals[3] = {-1, -1, -1};
        for (int k = 0; k < 3 && std::getline(ss, tok, '|'); ++k) vals[k] = std::atoi(tok.c_str());
        for (auto& c : a.surface) if (c.name == name) { c.channel = vals[0]; c.number = vals[1]; c.lsb = vals[2]; ++n; }
    }
    a.rebuildLookup();
    return n;
}

// Two touches are enough if the Grid is on its factory profile, where every
// module's messages follow from where it sits: channel from its row, numbers
// from its column, sixteen apart.
static bool quickMap(App& a) {
    int chA, nA, chF, nF;
    std::printf("\nQuick map (factory profile). Two knobs, then two checks.\n");
    struct Quiet { App& a; ~Quiet() { a.asking(nullptr); } } quiet{a};
    auto gaveUp = [&] { std::printf(a.quit.load() ? "   stopped; nothing saved.\n" : "   nothing arrived.\n"); return false; };
    std::printf("1. Turn the knob above GROUND's fader: top-left knob of the left EF44 ...\n");
    a.asking(a.byName("GROUND WHEN"));
    if (!a.capture(false, 60.0, chA, nA)) return gaveUp();
    std::printf("   channel %d, number %d\n", chA, nA);
    std::this_thread::sleep_for(std::chrono::milliseconds(700));
    std::printf("2. Turn DEEP's TIME knob: top-left knob of the right EN16 ...\n");
    a.asking(a.byName("DEEP TIME"));
    bool sameAgain = false;
    for (;;) {
        if (!a.capture(false, 60.0, chF, nF)) {
            if (sameAgain && !a.quit.load()) std::printf("   only the first knob's message arrived again (channel %d, number %d): that knob is sending the same thing.\n", chA, nA);
            return gaveUp();
        }
        if (chF != chA || nF != nA) break;   // still the first knob settling
        sameAgain = true;
    }
    std::printf("   channel %d, number %d\n", chF, nF);
    const int dn = ((nF - nA) % 128 + 128) % 128, dc = ((chF - chA) % 16 + 16) % 16;
    if ((dn != 32 && dn != 96) || (dc != 4 && dc != 12)) {
        std::printf("   Those two do not sit two columns and one row apart on the factory profile\n   (numbers differ by %d, channels by %d). Use --learn instead.\n", dn, dc);
        return false;
    }
    const int stepN = dn == 32 ? 16 : -16;
    static const int col[6] = {0, 1, 2, 0, 1, 2}, rowOf[6] = {0, 0, 0, 1, 1, 1};
    for (auto& c : a.surface) {
        c.channel = ((chA + rowOf[c.module] * dc) % 16 + 16) % 16;
        c.number = ((nA + col[c.module] * stepN + c.element) % 128 + 128) % 128;
        c.lsb = -1;
    }
    a.rebuildLookup();
    // two checks that the numbering inside a module is what was assumed
    bool ok = true;
    int ch, n;
    std::this_thread::sleep_for(std::chrono::milliseconds(700));
    std::printf("3. Check: move GROUND's TAPE fader ...\n");
    a.asking(a.byName("GROUND TAPE"));
    for (;;) { if (!a.capture(false, 60.0, ch, n)) { ok = false; break; } if (!(ch == chF && n == nF)) break; }
    for (const auto& c : a.surface) if (c.name == "GROUND TAPE" && ok) { ok = c.channel == ch && c.number == n; if (!ok) std::printf("   expected channel %d number %d, got channel %d number %d.\n", c.channel, c.number, ch, n); }
    if (ok) {
        std::printf("   yes.\n4. Check: press STRIKE (leftmost button of the PBF4) ...\n");
        a.asking(a.byName("STRIKE"));
        if (!a.capture(true, 60.0, ch, n)) ok = false;
        for (const auto& c : a.surface) if (c.name == "STRIKE" && ok) { ok = c.channel == ch && c.number == n; if (!ok) std::printf("   expected channel %d number %d, got channel %d number %d.\n", c.channel, c.number, ch, n); }
    }
    if (a.quit.load()) { std::printf("   stopped; nothing saved.\n"); return false; }
    if (!ok) { std::printf("   The numbering inside the modules is not what the quick map assumes. Use --learn instead.\n"); return false; }
    std::printf("   yes. All %zu controls mapped.\n", a.surface.size());
    return true;
}

// The slow, certain way: touch every control once, in order.
static bool learnMap(App& a, bool tapesOnly, bool hires) {
    std::printf("\nLearn. Touch each control as it is named. Twenty seconds without a touch skips it.\n");
    int module = -1, prevCh = -1, prevNum = -1, learned = 0;
    for (auto& c : a.surface) {
        if (tapesOnly && !(c.kind == K_ABS && c.name.find("TAPE") != std::string::npos)) continue;
        if (c.module != module) { module = c.module; std::printf("\n-- %s --\n", moduleName(module)); }
        const char* verb = c.kind == K_ABS ? "move" : (c.kind == K_TURN ? "turn" : "press");
        std::printf("%-5s %-22s ", verb, c.name.c_str());
        std::fflush(stdout);
        a.asking(&c);
        int ch = -1, n = -1;
        bool got = false;
        for (;;) {
            got = a.capture(c.note, 20.0, ch, n);
            if (!got) break;
            if (c.note || !(ch == prevCh && n == prevNum)) break;   // the last control may still be settling
        }
        if (a.quit.load()) { a.asking(nullptr); std::printf("\nstopped; nothing saved.\n"); return false; }
        if (!got) { std::printf("skipped\n"); continue; }
        c.channel = ch; c.number = n; c.lsb = -1;
        if (hires && c.kind == K_ABS) {
            // a high-resolution fader sends two numbers for one move: catch the other half
            int ch2, n2;
            for (int tries = 0; tries < 8; ++tries) {
                if (!a.capture(false, 0.5, ch2, n2)) break;
                if (ch2 == ch && n2 != n) { c.lsb = n2; break; }
            }
            if (c.lsb >= 0 && c.lsb < c.number) std::swap(c.lsb, c.number);   // the coarse half is the lower number
        }
        if (!c.note) { prevCh = ch; prevNum = n; }
        if (c.lsb >= 0) std::printf("channel %d, numbers %d and %d\n", ch, c.number, c.lsb);
        else std::printf("channel %d, number %d\n", ch, n);
        ++learned;
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    a.asking(nullptr);
    a.rebuildLookup();
    std::printf("\n%d controls learned.\n", learned);
    return learned > 0;
}

// A Grid on its factory profile, imagined: used to check the mapping code without one on the desk.
// Module (column, row) -> the messages it would send with the PBF4 as the USB module.
static void fakeGridMessage(const Control& c, int value, std::vector<unsigned char>& m) {
    static const int col[6] = {0, 1, 2, 0, 1, 2}, row[6] = {1, 1, 1, 0, 0, 0};
    const int ch = (((row[c.module] - 0) * 4) % 16 + 16) % 16;
    const int num = ((32 + (col[c.module] - 1) * 16 + c.element) % 128 + 128) % 128;
    m = {(unsigned char)((c.note ? 0x90 : 0xB0) | ch), (unsigned char)num, (unsigned char)value};
}

static int selfTest(App& a) {
    Engine& e = a.engine;
    e.setSynchronous(true);
    e.prepare(48000.0, "");
    float l[64], r[64];
    auto pump = [&](int blocks) { for (int i = 0; i < blocks; ++i) e.process(nullptr, l, r, 64); };
    auto touch = [&](const std::string& name, int value) { for (const auto& c : a.surface) if (c.name == name) { std::vector<unsigned char> m; fakeGridMessage(c, value, m); a.midi(m); } };
    // the quick map, with the imagined Grid answering each prompt
    std::thread feeder([&] {
        const char* order[4] = {"GROUND WHEN", "DEEP TIME", "GROUND TAPE", "STRIKE"};
        for (int k = 0; k < 4; ++k) {
            for (;;) { std::this_thread::sleep_for(std::chrono::milliseconds(50)); std::lock_guard<std::mutex> g(a.capM); if (a.capWant) break; }
            touch(order[k], k < 2 ? 5 : 100);
        }
    });
    const bool mapped = quickMap(a);
    feeder.join();
    int bad = mapped ? 0 : 1;
    // every control must have landed on the message the imagined Grid sends for it
    for (const auto& c : a.surface) {
        std::vector<unsigned char> m; fakeGridMessage(c, 0, m);
        if (c.channel != (m[0] & 15) || c.number != m[1]) { std::printf("  %s mapped to channel %d number %d, should be %d %d\n", c.name.c_str(), c.channel, c.number, m[0] & 15, m[1]); ++bad; }
    }
    // and moving it must move the right thing
    pump(4);
    for (const auto& c : a.surface) {
        if (c.kind == K_ABS) {
            touch(c.name, 100); pump(2);
            if (std::fabs(e.param(c.id) - 100.0f / 127.0f) > 1e-3f) { std::printf("  %s did not arrive (%.3f)\n", c.name.c_str(), (double)e.param(c.id)); ++bad; }
        } else if (c.kind == K_TURN) {
            touch(c.name, 60); pump(1);                 // first sight
            const float before = e.param(c.id);
            touch(c.name, 63); pump(1);                 // three clicks up, the absolute way
            if (!(e.param(c.id) > before) && before < 0.999f) { std::printf("  %s did not turn (%.3f -> %.3f)\n", c.name.c_str(), (double)before, (double)e.param(c.id)); ++bad; }
        }
    }
    // presses: STRIKE starts time, a held WHEN arms, a tap disarms, PRESENCE mutes
    touch("STRIKE", 127); pump(2);
    if (!e.started()) { std::printf("  STRIKE did not start the pulse\n"); ++bad; }
    touch("LINE WHEN press", 127); pump(600); touch("LINE WHEN press", 0); pump(2);
    if (e.armedVoice() != LINE) { std::printf("  holding LINE's knob did not arm it\n"); ++bad; }
    touch("LINE WHEN press", 127); pump(8); touch("LINE WHEN press", 0); pump(2);
    if (e.armedVoice() >= 0) { std::printf("  a tap did not disarm\n"); ++bad; }
    touch("SNAP PRESENCE press", 127); touch("SNAP PRESENCE press", 0); pump(2);
    if (!e.muted(SNAP)) { std::printf("  pressing PRESENCE did not mute\n"); ++bad; }
    // relative encoders: the same value twice in a row is the giveaway
    for (int i = 0; i < kNumParams; ++i) a.lastEnc[i] = -1;
    a.encMode = App::Auto;
    const int id = voiceParamId(BED, VP_RING);
    const float v0 = e.param(id);
    touch("BED RING", 65); touch("BED RING", 65); touch("BED RING", 65); pump(2);
    if (a.encMode != App::BinOffset || !(e.param(id) > v0)) { std::printf("  relative clicks were not recognised\n"); ++bad; }
    const float v1 = e.param(id);
    touch("BED RING", 63); touch("BED RING", 63); pump(2);
    if (!(e.param(id) < v1)) { std::printf("  relative clicks down did not go down\n"); ++bad; }
    // and the other way in: six imagined modules on Canyon's own profiles, through a whole evening
    std::printf("\nCanyon's own Grid profiles, imagined: handshake, where the faders stand, knobs, presses, a take, lights, a page change ...\n");
    int gridChecks = 0;
    const int gridBad = grid::gridCheck(&gridChecks);
    if (gridBad) std::printf("   %d of %d checks failed.\n", gridBad, gridChecks);
    else std::printf("   %d checks, all as written.\n", gridChecks);
    bad += gridBad;
    if (bad) std::printf("\nself-test: %d problems\n", bad);
    else std::printf("\nself-test: the map, the Grid host and every control behave as written (%zu controls and presses)\n", a.surface.size());
    return bad ? 1 : 0;
}

static std::string defaultDataDir() {
    const char* home = std::getenv("HOME");
    std::string h = home ? home : ".";
#ifdef __APPLE__
    return h + "/Library/Application Support/Canyon";
#else
    return h + "/.canyon";
#endif
}

static void usage() {
    std::printf(
        "canyon - a tape machine that was never built\n\n"
        "  canyon                 play: picks up where the last session stopped (tapes, knobs, kept places)\n"
        "  canyon --default       play from the eight starter sounds, everything as it was first made\n"
        "  canyon --samples DIR   play from your own sounds: the files in DIR (WAV, AIFF, FLAC, MP3), one to a voice,\n"
        "                         by name (ground, knock, snap, dust, deep, bed, line, haze) or else in order\n"
        "                         (--default and --samples set the last session aside; neither writes over it)\n"
        "  canyon --list          show sound cards and MIDI ports\n"
        "  canyon --monitor       print every message the Grid sends\n\n"
        "Recording the session (what comes out, as 24-bit WAV):\n"
        "  hold PULSE's knob      starts it; hold it again to stop. Its light is red while tape is running.\n"
        "  --record               record the whole run, from the moment Canyon starts until it stops\n"
        "  --sessions DIR         where the recordings go (default: a folder called sessions, here)\n\n"
        "MIDI clock:\n"
        "  --clock-out [NAME]     send clock, Start and Stop to the MIDI output whose name contains NAME;\n"
        "                         without a NAME, Canyon makes a port of its own called \"Canyon clock\" for other programs\n"
        "  --clock-in NAME        follow the clock arriving at the MIDI input whose name contains NAME\n"
        "                         (\"virtual\": a port of Canyon's own, \"Canyon clock in\", for other programs to send to)\n"
        "  --clock-offset MS      what the sound card adds beyond its buffers; raise it if Canyon is heard late\n"
        "                         against the other machine, lower it (it may go below zero) if early\n\n"
        "With Canyon's own profiles on a page of the Grid (grid/README.md) there is nothing to map.\n"
        "For a page still on the factory profile:\n"
        "  canyon --map           quick map: two knobs and two checks\n"
        "  canyon --learn         map by touching every control once\n"
        "  canyon --learn-tape    re-learn only the eight TAPE faders (add --hires for two-number faders)\n\n"
        "  --device NAME          sound card whose name contains NAME (default: Babyface, else the system's)\n"
        "  --input N              which input of the card to record from, counting from 1 (default 1)\n"
        "  --midi NAME            MIDI port whose name contains NAME (default: Grid, else Intech, else the first)\n"
        "  --rate HZ              sample rate (default 48000)\n"
        "  --buffer FRAMES        audio buffer (default 128)\n"
        "  --encoders MODE        factory profile only: auto | absolute | relative | twos   (default auto)\n"
        "  --light-offset MS      the Grid's lights against the sound: raise it if the pass is seen before the step is\n"
        "                         heard, lower it (below zero if need be) if it is seen after\n"
        "  --look A,B,C,D,E[,F]   how bright those lights are, 0 to 127: a step at rest, the pass, a step that strikes,\n"
        "                         one that half strikes, a strike landing; then how much green is in amber\n"
        "                         (default 5,45,70,16,110,48)\n"
        "  --knob COUNTS          detents for an endless knob's whole range (default 80 on Canyon's profiles, where a\n"
        "                         hurried hand goes up to three times as far; 127 on the factory profile)\n"
        "  --trim DB              output drive, dB (default 0; more is louder and leans on the limiter)\n"
        "  --data DIR             where the map, the tapes and kept worlds live\n"
        "  --sample-seconds N     how much of a long sample to lay on a strip (default 8; a strip holds 2 at full quality)\n"
        "  --screen               open the screen: a page showing every control and its setting (for learning by)\n"
        "  --screen-port N        serve that page on another port (default 7373); --no-screen serves nothing\n"
        "  --play SCORE           play a written score live, through the sound card (watch it on the screen)\n"
        "  --render SCORE OUT.wav play a written score to a file instead (see scores/)\n"
        "  --self-test            check the map and the Grid host against an imagined Grid, both ways in\n");
}

int main(int argc, char** argv) {
    App app;
    gApp = &app;
    for (int i = 0; i < kNumParams; ++i) { app.lastEnc[i] = -1; app.lastMsb[i] = -1; }

    std::string device = "", midiName = "", dataDir = defaultDataDir(), reelDir, renderScore, renderOut, playScore;
    std::string sessionsDir = "sessions", clockOutName, clockInName;
    bool list = false, doMap = false, doLearn = false, learnTape = false, hires = false, fresh = false, nullAudio = false;
    bool recordAll = false, clockOut = false, clockIn = false;
    double sampleSeconds = 8.0, clockOffsetMs = 0.0, lightOffsetMs = 0.0;
    bool serveScreen = true, openScreen = false;
    int inputCh = 1, buffer = 128, screenPort = 7373;
    double rate = 48000.0, trimDb = 0.0;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--list") list = true;
        else if (a == "--map") doMap = true;
        else if (a == "--learn") doLearn = true;
        else if (a == "--learn-tape") { doLearn = true; learnTape = true; }
        else if (a == "--hires") hires = true;
        else if (a == "--monitor") app.monitor = true;
        else if (a == "--fresh" || a == "--default") fresh = true;
        else if (a == "--samples" || a == "--reel") { reelDir = next(); fresh = true; }
        else if (a == "--sample-seconds") sampleSeconds = std::clamp(std::atof(next().c_str()), 0.5, 80.0);
        else if (a == "--record") recordAll = true;
        else if (a == "--sessions") sessionsDir = next();
        else if (a == "--clock-out") { clockOut = true; if (i + 1 < argc && std::strncmp(argv[i + 1], "--", 2) != 0) clockOutName = next(); }
        else if (a == "--clock-in") { clockIn = true; clockInName = next(); }
        else if (a == "--clock-offset") clockOffsetMs = std::clamp(std::atof(next().c_str()), -100.0, 200.0);
        else if (a == "--light-offset") lightOffsetMs = std::clamp(std::atof(next().c_str()), -300.0, 300.0);
        else if (a == "--look") {
            // rest,pass,strikes,half,landing[,amber's green]: how bright the lights that keep time are, 0..127
            const std::string v = next();
            size_t at = 0;
            for (int i = 0; i < 6 && at < v.size(); ++i) {
                const size_t comma = v.find(',', at);
                const std::string one = v.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
                if (!one.empty()) app.host.look[i] = std::clamp(std::atoi(one.c_str()), 0, 127);
                if (comma == std::string::npos) break;
                at = comma + 1;
            }
        }
        else if (a == "--null-audio") nullAudio = true;   // no sound card: for testing the app itself
        else if (a == "--self-test") return selfTest(app);   // an imagined Grid on its factory profile
        else if (a == "--device") device = next();
        else if (a == "--input") inputCh = std::atoi(next().c_str());
        else if (a == "--midi") midiName = next();
        else if (a == "--rate") rate = std::atof(next().c_str());
        else if (a == "--buffer") buffer = std::atoi(next().c_str());
        else if (a == "--trim") trimDb = std::atof(next().c_str());
        else if (a == "--knob") { const double c = std::atof(next().c_str()); if (c > 8) { app.knobScale = (float)(127.0 / c); app.host.knobCounts = (float)c; } }
        else if (a == "--data") dataDir = next();
        else if (a == "--encoders") {
            const std::string m = next();
            app.encMode = m == "absolute" ? App::Absolute : (m == "relative" ? App::BinOffset : (m == "twos" ? App::TwosComp : App::Auto));
        }
        else if (a == "--render") { renderScore = next(); renderOut = next(); }
        else if (a == "--screen") openScreen = true;
        else if (a == "--no-screen") serveScreen = false;
        else if (a == "--screen-port") { const int n = std::atoi(next().c_str()); if (n > 1023 && n < 65500) screenPort = n; }
        else if (a == "--play") playScore = next();
        else if (a == "--help" || a == "-h") { usage(); return 0; }
        else { std::printf("unknown option %s\n\n", a.c_str()); usage(); return 2; }
    }
    std::error_code ec;
    std::filesystem::create_directories(dataDir, ec);
    const std::string mapPath = dataDir + "/map.txt";

    // ---- offline: play a score to a file ----
    if (!renderScore.empty()) {
        Script sc;
        std::ifstream f(renderScore);
        if (!f || !sc.parse(f)) { std::printf("%s: %s\n", renderScore.c_str(), f ? sc.error.c_str() : "cannot open"); return 1; }
        Engine& e = app.engine;
        e.setSynchronous(true);
        e.prepare(rate, "");
        e.setMasterTrim(2.0f * (float)std::pow(10.0, trimDb / 20.0));
        std::vector<float> buf;
        if (sc.reel.empty() || sc.reel == "starter") for (int v = 0; v < kVoices; ++v) { makeStarterTape(v, rate, buf); e.setTapeFromAudio(v, buf.data(), buf.size(), rate, 120.0f); }
        else if (sc.reel != "blank") e.loadReel(sc.reel);
        TestInput input;
        input.prepare(sc.inputKind, sc.inputArg, rate);
        if (sc.autostart) e.button(BTN_STRIKE, true);
        const long long total = (long long)(sc.length * rate);
        std::vector<float> out((size_t)total * 2);
        float in[32], l[32], r[32];
        size_t ei = 0;
        char text[160];
        for (long long pos = 0; pos < total; pos += 32) {
            const int n = (int)std::min<long long>(32, total - pos);
            while (ei < sc.events.size() && sc.events[ei].time < (double)(pos + n) / rate) e.control(sc.events[ei++].ev);
            for (int k = 0; k < n; ++k) in[k] = input.next();
            e.process(in, l, r, n);
            for (int k = 0; k < n; ++k) { out[(size_t)(pos + k) * 2] = l[k]; out[(size_t)(pos + k) * 2 + 1] = r[k]; }
            Note nt;
            while (e.popNote(nt)) if (nt.kind != Note::Cycle) std::printf("[%7.2f] %s\n", (double)pos / rate, noteText(nt, text, sizeof text));
        }
        if (!writeWavFloat(renderOut, out.data(), (size_t)total, 2, (int)rate)) { std::printf("cannot write %s\n", renderOut.c_str()); return 1; }
        std::printf("wrote %s (%.1f s)\n", renderOut.c_str(), sc.length);
        return 0;
    }

    // ---- the sound card ----
    ma_context ctx;
    ma_backend nullBackend[1] = {ma_backend_null};
    if (ma_context_init(nullAudio ? nullBackend : nullptr, nullAudio ? 1 : 0, nullptr, &ctx) != MA_SUCCESS) { std::printf("no audio system\n"); return 1; }
    ma_device_info *play = nullptr, *cap = nullptr;
    ma_uint32 nPlay = 0, nCap = 0;
    ma_context_get_devices(&ctx, &play, &nPlay, &cap, &nCap);

    // ---- MIDI ----
    std::unique_ptr<RtMidiIn> midiIn;
    try { midiIn.reset(new RtMidiIn()); } catch (RtMidiError& err) { std::printf("MIDI: %s\n", err.getMessage().c_str()); }
    const unsigned nPorts = midiIn ? midiIn->getPortCount() : 0;

    if (list) {
        std::printf("Sound cards (output):\n");
        for (ma_uint32 i = 0; i < nPlay; ++i) std::printf("  %s\n", play[i].name);
        std::printf("Sound cards (input):\n");
        for (ma_uint32 i = 0; i < nCap; ++i) std::printf("  %s\n", cap[i].name);
        std::printf("MIDI inputs (the Grid; --clock-in):\n");
        for (unsigned i = 0; i < nPorts; ++i) std::printf("  %s\n", midiIn->getPortName(i).c_str());
        std::printf("MIDI outputs (the Grid's lights; --clock-out):\n");
        try {
            RtMidiOut outs;
            for (unsigned i = 0; i < outs.getPortCount(); ++i) std::printf("  %s\n", outs.getPortName(i).c_str());
        } catch (RtMidiError&) {}
        ma_context_uninit(&ctx);
        return 0;
    }

    auto findDev = [&](ma_device_info* d, ma_uint32 n, const std::string& want) -> ma_device_id* {
        auto has = [](const char* hay, const std::string& needle) { return upper(hay).find(upper(needle)) != std::string::npos; };
        if (!want.empty()) { for (ma_uint32 i = 0; i < n; ++i) if (has(d[i].name, want)) return &d[i].id; return nullptr; }
        for (ma_uint32 i = 0; i < n; ++i) if (has(d[i].name, "Babyface")) return &d[i].id;
        return nullptr;   // the system's default
    };
    ma_device_id* playId = findDev(play, nPlay, device);
    ma_device_id* capId = findDev(cap, nCap, device);
    if (!device.empty() && !playId) { std::printf("no sound card called '%s' (try --list)\n", device.c_str()); return 1; }

    ma_device dev;
    ma_device_config cfg = ma_device_config_init(nCap > 0 ? ma_device_type_duplex : ma_device_type_playback);
    cfg.sampleRate = (ma_uint32)rate;
    cfg.periodSizeInFrames = (ma_uint32)buffer;
    cfg.playback.pDeviceID = playId;
    cfg.playback.format = ma_format_f32;
    cfg.playback.channels = 2;
    cfg.capture.pDeviceID = capId;
    cfg.capture.format = ma_format_f32;
    cfg.capture.channels = 0;            // however many the card has
    cfg.dataCallback = audioCallback;
    cfg.pUserData = &app;
    cfg.noPreSilencedOutputBuffer = MA_TRUE;
    cfg.noClip = MA_TRUE;
    bool duplex = nCap > 0;
    if (ma_device_init(&ctx, &cfg, &dev) != MA_SUCCESS) {
        // no input, or no permission for one: play anyway
        duplex = false;
        cfg.deviceType = ma_device_type_playback;
        if (ma_device_init(&ctx, &cfg, &dev) != MA_SUCCESS) { std::printf("cannot open the sound card\n"); return 1; }
    }
    app.inChannels = duplex ? (int)dev.capture.channels : 1;
    app.inChannel = std::clamp(inputCh - 1, 0, std::max(app.inChannels - 1, 0));
    const double fs = (double)dev.sampleRate;

    // ---- the instrument ----
    Engine& e = app.engine;
    e.prepare(fs, dataDir);
    e.setMasterTrim(2.0f * (float)std::pow(10.0, trimDb / 20.0));
    {
        // Three ways to begin: where the last session stopped; the starter sounds; your own from a folder.
        std::vector<float> buf;
        for (int v = 0; v < kVoices; ++v) { makeStarterTape(v, fs, buf); e.setTapeFromAudio(v, buf.data(), buf.size(), fs, 120.0f); }
        if (fresh) {
            const std::string aside = samples::setAside(dataDir, Recorder::stamp());
            if (!aside.empty()) std::printf("the last session is set aside, not written over: %s\n   (to go back to it, move its files up a folder and start Canyon plain)\n", aside.c_str());
            if (reelDir.empty()) std::printf("sounds: the eight starter sounds\n");
            else {
                std::vector<std::string> lines;
                const int n = samples::load(e, reelDir, sampleSeconds, fs, lines);
                std::printf("sounds: %d of 8 from %s\n", n, reelDir.c_str());
                for (const auto& l : lines) std::printf("%s\n", l.c_str());
            }
        } else if (e.loadSession()) std::printf("picked up where the last session stopped (tapes, knobs, kept places)\n");
        else std::printf("sounds: the eight starter sounds (no session yet)\n");
    }

    std::printf("sound: %s, %.0f Hz, %d frames", dev.playback.name, fs, buffer);
    if (duplex) std::printf("; recording from input %d of %d (%s)\n", app.inChannel + 1, app.inChannels, dev.capture.name);
    else std::printf("; no input: tape can be scrubbed and struck but not recorded\n");

    int port = -1;
    for (const char* want : {midiName.c_str(), "Grid", "Intech"}) {
        if (port >= 0 || !*want) continue;
        for (unsigned i = 0; i < nPorts; ++i) if (upper(midiIn->getPortName(i)).find(upper(want)) != std::string::npos) { port = (int)i; break; }
    }
    if (port < 0 && nPorts > 0 && midiName.empty()) port = 0;
    std::string portName;
    if (port >= 0) {
        try {
            midiIn->openPort((unsigned)port);
            midiIn->ignoreTypes(false, true, true);   // SysEx is how modules on Canyon's own profiles speak
            midiIn->setCallback(midiCallback, &app);
            portName = midiIn->getPortName((unsigned)port);
            std::printf("hands: %s\n", portName.c_str());
        } catch (RtMidiError& err) { std::printf("MIDI: %s\n", err.getMessage().c_str()); port = -1; }
    }
    if (port < 0) std::printf("hands: no MIDI port found (try --list). Running without a controller.\n");

    // The way back to the Grid: modules on Canyon's own profiles wait to be answered, and take their lights from here.
    try { app.midiOut.reset(new RtMidiOut()); } catch (RtMidiError&) {}
    auto openOut = [&]() -> bool {
        std::lock_guard<std::mutex> g(app.outM);
        if (!app.midiOut || portName.empty()) return false;
        if (app.outOpen) return true;
        try {
            const unsigned n = app.midiOut->getPortCount();
            int at = -1;
            for (unsigned i = 0; i < n && at < 0; ++i) if (app.midiOut->getPortName(i) == portName) at = (int)i;
            for (const char* want : {midiName.c_str(), "Grid", "Intech"}) {
                if (at >= 0 || !*want) continue;
                for (unsigned i = 0; i < n; ++i) if (upper(app.midiOut->getPortName(i)).find(upper(want)) != std::string::npos) { at = (int)i; break; }
            }
            if (at < 0) return false;
            app.midiOut->openPort((unsigned)at);
            app.outOpen = true;
        } catch (RtMidiError&) { return false; }
        return true;
    };
    auto closeOut = [&] {
        std::lock_guard<std::mutex> g(app.outM);
        if (app.midiOut && app.outOpen) { try { app.midiOut->closePort(); } catch (RtMidiError&) {} }
        app.outOpen = false;
    };
    app.host.control = [&app](const ControlEvent& ev) { app.send(ev); };
    app.host.say = [&app](const std::string& line) {
        std::printf("%s\n", line.c_str());
        std::fflush(stdout);
        if (Screen* sc = app.screen.load()) sc->say(line);
    };
    if (port >= 0 && !openOut())
        std::printf("       (no MIDI output to the Grid was found: modules on Canyon's own profiles cannot be answered; a mapped factory page still plays)\n");

    // ---- MIDI clock: Canyon's pulse for other machines, or another machine's for Canyon ----
    // Sound made now is heard after the sound card's buffers; a clock is lined up with what is heard.
    const double soundLatency = (double)dev.playback.internalPeriodSizeInFrames * (double)std::max<ma_uint32>(dev.playback.internalPeriods, 1u) /
                                (double)std::max<ma_uint32>(dev.playback.internalSampleRate, 1u);
    const double latency = soundLatency + clockOffsetMs * 0.001;
    // The Grid's lights keep time too, and are lined up with what is heard in the same way.
    const double lightLatency = soundLatency + lightOffsetMs * 0.001;
    std::unique_ptr<RtMidiOut> clockOutPort;
    std::unique_ptr<RtMidiIn> clockInPort;
    ClockOut clockSender;
    app.timeMap.reset(fs);
    auto portLike = [](RtMidi& m, const std::string& want) -> int {
        const unsigned n = m.getPortCount();
        for (unsigned i = 0; i < n; ++i) if (upper(m.getPortName(i)).find(upper(want)) != std::string::npos) return (int)i;
        return -1;
    };
    if (clockOut) {
        try {
            if (clockOutName != "null") clockOutPort.reset(new RtMidiOut());
            std::string to;
            if (clockOutName == "null") to = "nowhere (a test of the clockwork)";
            else if (clockOutName.empty() || upper(clockOutName) == "VIRTUAL") { clockOutPort->openVirtualPort("Canyon clock"); to = "a port of Canyon's own, \"Canyon clock\" (choose it as the clock source in the other program)"; }
            else {
                const int at = portLike(*clockOutPort, clockOutName);
                if (at >= 0) { clockOutPort->openPort((unsigned)at, "Canyon clock"); to = clockOutPort->getPortName((unsigned)at); }
            }
            if (to.empty()) { std::printf("clock out: no MIDI output called '%s' (try --list). No clock is sent.\n", clockOutName.c_str()); clockOut = false; }
            else {
                e.setClockOut(true);
                RtMidiOut* port = clockOutPort.get();
                clockSender.send = [port](uint8_t b) { if (port) { try { port->sendMessage(&b, 1); } catch (RtMidiError&) {} } };
                std::printf("clock out: to %s. 24 ticks to the beat from Canyon's own pulse, Start on the first STRIKE.\n", to.c_str());
            }
        } catch (RtMidiError& err) { std::printf("clock out: %s\n", err.getMessage().c_str()); clockOut = false; }
    }
    if (clockIn) {
        try {
            clockInPort.reset(new RtMidiIn());
            std::string from;
            if (upper(clockInName) == "VIRTUAL") { clockInPort->openVirtualPort("Canyon clock in"); from = "a port of Canyon's own, \"Canyon clock in\" (send the other program's clock to it)"; }
            else {
                const int at = clockInName.empty() ? -1 : portLike(*clockInPort, clockInName);
                if (at >= 0) { clockInPort->openPort((unsigned)at, "Canyon clock in"); from = clockInPort->getPortName((unsigned)at); }
            }
            if (from.empty()) { std::printf("clock in: no MIDI input called '%s' (try --list). Canyon keeps its own time.\n", clockInName.c_str()); clockIn = false; }
            else {
                clockInPort->ignoreTypes(true, false, true);      // clock, Start, Stop and Continue are what is wanted here
                clockInPort->setCallback(clockCallback, &app);
                e.setFollow(true);
                e.setLatencySamples(latency * fs);
                std::printf("clock in: following %s whenever it ticks; its Start is the one, its Stop stops the strikes. PULSE is then its to set.\n", from.c_str());
            }
        } catch (RtMidiError& err) { std::printf("clock in: %s\n", err.getMessage().c_str()); clockIn = false; }
    }
    app.keepTime = true;     // (the Grid's lights are timed to what is heard, clock or no clock)
    if (clockOut || clockIn) std::printf("       (allowing %.1f ms for the sound card to turn samples into sound; --clock-offset MS adds to that)\n", latency * 1000.0);

    if (ma_device_start(&dev) != MA_SUCCESS) { std::printf("cannot start the sound card\n"); return 1; }
    if (clockOut) clockSender.start(&e, &app.timeMap, latency);
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
    std::signal(SIGPIPE, SIG_IGN);   // a browser tab closing mid-send is not a reason to stop playing

    // ---- what the engine shows of itself: for the screen, and for the Grid's lights ----
    Feed feed;
    feed.start(&e);

    // ---- the screen: for learning by ----
    Screen screen;
    if (serveScreen) {
        if (screen.start(&feed, kScreenPage, dataDir + "/screen.html", screenPort)) {
            app.screen = &screen;
            std::printf("screen: http://localhost:%d%s\n", screen.port(), openScreen ? "" : "   (open it in a browser, or start with --screen)");
            if (openScreen) {
#ifdef __APPLE__
                const std::string cmd = "open http://localhost:" + std::to_string(screen.port()) + " >/dev/null 2>&1 &";
#else
                const std::string cmd = "xdg-open http://localhost:" + std::to_string(screen.port()) + " >/dev/null 2>&1 &";
#endif
                if (std::system(cmd.c_str()) != 0) std::printf("        (could not open a browser; open that address yourself)\n");
            }
        } else {
            std::printf("screen: could not be served (ports %d to %d are taken)\n", screenPort, screenPort + 11);
        }
    }

    // ---- the Grid on Canyon's own profiles: asked to speak up, answered, lit ----
    std::atomic<bool> gridStop{false};
    std::thread gridThread([&] {
        std::vector<grid::Host::Bytes> out;
        Shown s;
        grid::Host::StepClock ck;
        while (!gridStop.load()) {
            const bool have = feed.latest(s);
            out.clear();
            const double now = app.now();
            const bool timed = have && app.timeMap.ready();
            if (timed) {
                // when the sample this picture was true at is HEARD, on the clock the host keeps
                ck.run = s.started != 0 && s.follow != 2;
                ck.pos = s.pos16;
                ck.period = s.per16 / fs;
                ck.at = now + (app.timeMap.wallOf(s.at) + lightLatency - steadyNow());
            }
            app.host.service(now, have ? &s : nullptr, out, timed ? &ck : nullptr);
            if (!out.empty()) app.sendOut(out);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    });
    int modulesIn = 0;
    if (port >= 0 && app.outOpen) {
        app.host.begin(app.now());
        // Modules answer within a moment of being asked. Wait for the six, or for long enough to know none will.
        for (int i = 0; i < 60 && !app.quit.load(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            modulesIn = app.host.modulesIn();
            if (modulesIn == grid::kRoles || (modulesIn == 0 && i >= 25)) break;
        }
        if (modulesIn > 0) std::this_thread::sleep_for(std::chrono::milliseconds(400));   // (the host says who came in)
    }

    // ---- the map: for a page of the Grid still on its factory profile ----
    const int known = loadMap(app, mapPath);
    if ((doMap || doLearn) && port >= 0) {
        if (modulesIn > 0) {
            std::printf("The Grid is on Canyon's own profiles: there is nothing to map. (--map and --learn are for a page on the factory profile.)\n");
        } else {
            const bool ok = doMap ? quickMap(app) : learnMap(app, learnTape, hires);
            if (ok && saveMap(app, mapPath)) {
                std::printf("map saved to %s\n", mapPath.c_str());
                { std::lock_guard<std::mutex> g(app.ctl); e.audition(GROUND); }   // one thump: it took
            }
        }
    } else if (modulesIn > 0) {
        // nothing to add
    } else if (known == 0 && !app.monitor) {
        std::printf("No module on Canyon's own profiles answered, and there is no map.\n"
                    "  Either load grid/profiles onto a page of the Grid (grid/README.md) and change to that page,\n"
                    "  or, on a page still on the factory profile, run 'canyon --map' (quick) or 'canyon --learn' (certain).\n");
    } else if (known > 0) {
        std::printf("map: %d controls (for a page on the factory profile)\n", known);
    }

    std::thread player;
    if (!playScore.empty() && !app.quit.load()) {
        auto sc = std::make_shared<Script>();
        std::ifstream f(playScore);
        if (!f || !sc->parse(f)) std::printf("%s: %s\n", playScore.c_str(), f ? sc->error.c_str() : "cannot open");
        else {
            std::printf("playing %s (%.0f s)\n", playScore.c_str(), sc->length);
            player = std::thread([&app, sc] {
                const double t0 = app.now();
                if (sc->autostart) { ControlEvent ev; ev.type = ControlEvent::Btn; ev.id = BTN_STRIKE; ev.down = 1; app.send(ev); }
                for (const auto& se : sc->events) {
                    while (!app.quit.load() && app.now() - t0 < se.time) std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    if (app.quit.load()) return;
                    app.send(se.ev);
                }
            });
        }
    }

    // ---- the session on tape ----
    auto sayLine = [&](const std::string& line) {
        std::printf("%s\n", line.c_str());
        if (Screen* sc = app.screen.load()) sc->say(line);
    };
    auto startRecording = [&] {
        std::string why;
        if (!app.recorder.start(sessionsDir, "Canyon " + Recorder::stamp(), (int)std::lround(fs), &why)) { sayLine("the session cannot be recorded: " + why); return; }
        app.sessionFlag(true);
        std::error_code pe;
        const std::string full = std::filesystem::absolute(app.recorder.paths().front(), pe).string();
        sayLine("recording the session: " + (pe ? app.recorder.paths().front() : full) + "   (hold PULSE's knob to stop)");
    };
    auto stopRecording = [&] {
        if (!app.recorder.recording()) return;
        const double sec = app.recorder.stop();
        app.sessionFlag(false);
        char b[160];
        std::snprintf(b, sizeof b, "session recorded: %d min %02d s", (int)(sec / 60.0), (int)std::fmod(sec, 60.0));
        std::string line = b;
        if (!app.recorder.paths().empty()) line += "  " + app.recorder.paths().front();
        if (app.recorder.paths().size() > 1) line += " and " + std::to_string(app.recorder.paths().size() - 1) + " more (one file every two hours or so; they join end to end)";
        sayLine(line);
        if (app.recorder.dropped() > 0) { std::snprintf(b, sizeof b, "   (the disk fell behind: %.2f s of it are missing)", (double)app.recorder.dropped() / fs); sayLine(b); }
    };
    if (recordAll && !app.quit.load()) startRecording();

    if (!app.quit.load()) std::printf("\nNothing sounds until the first STRIKE. Ctrl-C to stop.\n");
    char text[160];
    double lastSnap = app.now(), lastPortCheck = app.now();
    while (!app.quit.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        Note nt;
        while (e.popNote(nt)) {
            if (nt.kind == Note::Cycle) continue;
            if (nt.kind == Note::SessionAsk) {          // PULSE was held: the session's tape starts, or stops
                if (app.recorder.recording()) stopRecording(); else startRecording();
                continue;
            }
            std::printf("%s\n", noteText(nt, text, sizeof text));
            screen.say(text);
        }
        std::fflush(stdout);
        const double t = app.now();
        if (t - lastSnap > 20.0) { lastSnap = t; std::lock_guard<std::mutex> g(app.ctl); e.requestSnapshot(); }
        if (!portName.empty() && t - lastPortCheck > 2.0) {
            // a module that dropped off the bus and came back: pick the hands up again without a word of sound
            lastPortCheck = t;
            try {
                bool present = false;
                const unsigned n = midiIn->getPortCount();
                for (unsigned i = 0; i < n; ++i) if (midiIn->getPortName(i) == portName) present = true;
                if (!present && port >= 0) { midiIn->closePort(); closeOut(); port = -1; std::printf("the Grid has gone; still playing. Waiting for it to come back.\n"); }
                else if (present && port < 0) {
                    for (unsigned i = 0; i < n; ++i) if (midiIn->getPortName(i) == portName) { midiIn->openPort(i); port = (int)i; std::printf("the Grid is back.\n"); break; }
                    if (port >= 0 && openOut()) app.host.begin(app.now());
                }
            } catch (RtMidiError&) {}
        }
    }
    std::printf("\nstopping; the session is saved.\n");
    if (player.joinable()) player.join();
    stopRecording();
    clockSender.stop();             // (says Stop to whatever was following)
    if (clockInPort) { try { clockInPort->cancelCallback(); } catch (RtMidiError&) {} }
    app.host.end();                 // every hold let go, and the modules told: their lights fall now, not in four seconds
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    gridStop.store(true);
    gridThread.join();
    app.screen = nullptr;
    screen.stop();
    feed.stop();
    closeOut();
    ma_device_uninit(&dev);
    ma_context_uninit(&ctx);
    e.saveSession();
    return 0;
}
