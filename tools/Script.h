// CANYON - a tiny score format, so the instrument can be played without hands:
// by the offline renderer, by the tests, and by you when you want to hear an
// idea before reaching for the Grid.
//
//   <seconds> <command> [arguments]        # comment
//
//   len 32                    total length in seconds (no time in front)
//   reel starter | <dir>      load the starter reel or a folder of ground.wav ... haze.wav
//   input tone 220 | sweep | noise | pluck | hum | <file.wav>
//   0    set ENERGY 0.8       put a control at a value (stepped controls take a position number;
//                             PULSE takes BPM)
//   2    ramp SPACE 0.2 0.9 8 move a control from one value to another over 8 seconds
//   4    turn LINE.TIME 6 0.5 six encoder clicks spread over half a second
//   4    push GROUND.TIME     press an encoder
//   6    arm LINE             hold the knob above LINE's tape fader until the strip is in record
//   6.8  fader LINE 0 1 1.5 [lin|ease|wobble]   move a tape fader like a hand, in fader steps
//   9    tap LINE             a short press of the same knob: out of record
//   9    mute LINE            press LINE's PRESENCE knob (again to bring it back)
//   9    body HAZE string     give a voice a body: own bell string metal wood tape (as pressing its RING does)
//   10   btn STRIKE [hold]    press a button, optionally holding it for some seconds
//   12   keep                 hold KEEP long enough to store the world at the nearest place
//
// The pulse starts by itself at time zero unless the score says "nostart".
#pragma once
#include <cctype>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../engine/Engine.h"
#include "../engine/Wav.h"

namespace canyon {

struct ScriptEvent {
    double time = 0.0;
    ControlEvent ev;
};

inline std::string upper(std::string s) { for (auto& c : s) c = (char)std::toupper((unsigned char)c); return s; }

inline int findVoice(const std::string& name) {
    std::string u = upper(name);
    for (int v = 0; v < kVoices; ++v) if (u == voiceDef(v).name) return v;
    return -1;
}

// "GROUND.WHEN", "LINE.TIME", "ENERGY" ... -> parameter id, or -1.
inline int findParam(const std::string& name) {
    std::string u = upper(name);
    for (auto& c : u) if (c == '.') c = ' ';
    if (u == "TRAIL") u = "SCALE";              // (its name until v0.5)
    for (int id = 0; id < kNumParams; ++id) if (u == Engine::paramName(id)) return id;
    return -1;
}

inline int findButton(const std::string& name) {
    static const char* n[BTN_COUNT] = {"STRIKE", "CHOKE", "FALL", "RISE"};
    static const char* was[BTN_COUNT] = {"STRIKE", "CHOKE", "BACK", "KEEP"};      // (their names until v0.5)
    std::string u = upper(name);
    for (int i = 0; i < BTN_COUNT; ++i) if (u == n[i] || u == was[i]) return i;
    return -1;
}

struct Script {
    double length = 16.0;
    std::string reel;                 // "", "starter", or a folder
    std::string inputKind;            // "", tone, sweep, noise, pluck, hum, or a file
    double inputArg = 220.0;
    int faderBits = 7;
    bool autostart = true;
    std::vector<ScriptEvent> events;  // sorted by time
    std::string error;

    void add(double t, ControlEvent e) { e.time = t; events.push_back({t, e}); }

    static ControlEvent mk(ControlEvent::Type type, int id, float value, bool down = false) {
        ControlEvent e;
        e.type = type; e.id = (int16_t)id; e.value = value; e.down = down ? 1 : 0;
        return e;
    }

    // A hand on a fader: a path in time, reported only when it crosses a step.
    void fader(double t0, int id, double from, double to, double dur, const std::string& shape) {
        const int steps = (1 << faderBits) - 1;
        int last = -1;
        const double dt = 0.001;
        for (double t = 0.0; t <= dur + 1e-9; t += dt) {
            double u = dur > 0.0 ? std::min(t / dur, 1.0) : 1.0;
            double s = u;
            if (shape == "ease") s = u * u * (3.0 - 2.0 * u);
            else if (shape == "wobble") s = u + 0.035 * std::sin(kTwoPi * 2.3 * u) * std::sin(kPi * u) + 0.012 * std::sin(kTwoPi * 7.1 * u) * std::sin(kPi * u);
            double x = from + (to - from) * s;
            int q = (int)std::lround(clampd(x, 0.0, 1.0) * (double)steps);
            if (q != last) { add(t0 + t, mk(ControlEvent::Abs, id, (float)q / (float)steps)); last = q; }
        }
    }

    bool parse(std::istream& in) {
        std::string line;
        int ln = 0;
        while (std::getline(in, line)) {
            ++ln;
            auto hash = line.find('#');
            if (hash != std::string::npos) line = line.substr(0, hash);
            std::istringstream ss(line);
            std::string first;
            if (!(ss >> first)) continue;
            auto fail = [&](const std::string& why) { error = "line " + std::to_string(ln) + ": " + why; return false; };
            std::string f = upper(first);
            if (f == "LEN") { ss >> length; continue; }
            if (f == "REEL") { ss >> reel; continue; }
            if (f == "BITS") { ss >> faderBits; faderBits = std::clamp(faderBits, 7, 14); continue; }
            if (f == "NOSTART") { autostart = false; continue; }
            if (f == "INPUT") { ss >> inputKind; ss >> inputArg; continue; }
            double t = 0.0;
            try { t = std::stod(first); } catch (...) { return fail("expected a time or a directive, got '" + first + "'"); }
            std::string cmd, a;
            if (!(ss >> cmd)) return fail("no command");
            cmd = upper(cmd);
            if (cmd == "SET" || cmd == "RAMP" || cmd == "TURN" || cmd == "PUSH") {
                if (!(ss >> a)) return fail("no control named");
                int id = findParam(a);
                if (id < 0) return fail("no control called '" + a + "'");
                bool pulse = id == globalParamId(GP_PULSE);
                if (cmd == "SET") {
                    double v; if (!(ss >> v)) return fail("no value");
                    add(t, mk(ControlEvent::Set, id, (float)(pulse ? v - 60.0 : v)));
                } else if (cmd == "RAMP") {
                    double v0, v1, dur; if (!(ss >> v0 >> v1 >> dur)) return fail("ramp needs from, to, seconds");
                    if (Engine::paramIsEncoder(id)) {
                        for (double x = 0.0; x <= dur + 1e-9; x += 0.01) {
                            double v = v0 + (v1 - v0) * (dur > 0 ? x / dur : 1.0);
                            add(t + x, mk(ControlEvent::Set, id, (float)(pulse ? v - 60.0 : v)));
                        }
                    } else {
                        fader(t, id, v0, v1, dur, "lin");
                    }
                } else if (cmd == "TURN") {
                    int ticks; double dur = 0.0; if (!(ss >> ticks)) return fail("turn needs a number of clicks");
                    ss >> dur;
                    int nabs = std::abs(ticks);
                    for (int k = 0; k < nabs; ++k) add(t + (nabs > 1 ? dur * (double)k / (double)(nabs - 1) : 0.0), mk(ControlEvent::EncTicks, id, ticks > 0 ? 1.0f : -1.0f));
                } else {
                    add(t, mk(ControlEvent::EncPush, id, 0.0f, true));
                    add(t + 0.08, mk(ControlEvent::EncPush, id, 0.0f, false));
                }
            } else if (cmd == "ARM" || cmd == "TAP" || cmd == "MUTE") {
                if (!(ss >> a)) return fail("no voice named");
                int v = findVoice(a);
                if (v < 0) return fail("no voice called '" + a + "'");
                int id = voiceParamId(v, cmd == "MUTE" ? VP_PRESENCE : VP_WHEN);
                add(t, mk(ControlEvent::EncPush, id, 0.0f, true));
                add(t + (cmd == "ARM" ? 0.62 : 0.08), mk(ControlEvent::EncPush, id, 0.0f, false));
            } else if (cmd == "BODY") {
                std::string b;
                if (!(ss >> a >> b)) return fail("body needs a voice and a body (own bell string metal wood tape)");
                int v = findVoice(a);
                if (v < 0) return fail("no voice called '" + a + "'");
                static const char* names[kBodyAlts] = {"OWN", "BELL", "STRING", "METAL", "WOOD", "TAPE"};
                int k = -1;
                for (int i = 0; i < kBodyAlts; ++i) if (upper(b) == names[i]) k = i;
                if (k < 0) return fail("no body called '" + b + "'");
                ControlEvent e; e.type = ControlEvent::Body; e.id = (int16_t)v; e.value = (float)k;
                add(t, e);
            } else if (cmd == "KEEP") {
                add(t, mk(ControlEvent::Btn, BTN_KEEP, 0.0f, true));
                add(t + 0.7, mk(ControlEvent::Btn, BTN_KEEP, 0.0f, false));
            } else if (cmd == "FADER") {
                double v0, v1, dur; std::string shape = "lin";
                if (!(ss >> a >> v0 >> v1 >> dur)) return fail("fader needs voice, from, to, seconds");
                ss >> shape;
                int v = findVoice(a);
                if (v < 0) return fail("no voice called '" + a + "'");
                fader(t, voiceParamId(v, VP_TAPE), v0, v1, dur, shape);
            } else if (cmd == "BTN") {
                double hold = 0.1;
                if (!(ss >> a)) return fail("no button named");
                ss >> hold;
                int b = findButton(a);
                if (b < 0) return fail("no button called '" + a + "'");
                add(t, mk(ControlEvent::Btn, b, 0.0f, true));
                add(t + hold, mk(ControlEvent::Btn, b, 0.0f, false));
            } else {
                return fail("unknown command '" + cmd + "'");
            }
        }
        std::stable_sort(events.begin(), events.end(), [](const ScriptEvent& x, const ScriptEvent& y) { return x.time < y.time; });
        return true;
    }
};

// Something to record when there is no microphone: plain test sources.
struct TestInput {
    std::string kind;
    double arg = 220.0, fs = 48000.0;
    std::vector<float> file;
    size_t pos = 0;
    double ph = 0.0, t = 0.0;
    Rng rng{12345u};
    OnePole lp;
    bool prepare(const std::string& k, double a, double sampleRate) {
        kind = k; arg = a; fs = sampleRate;
        lp.setCutoff(3000.0f, (float)fs);
        if (kind.empty() || kind == "tone" || kind == "sweep" || kind == "noise" || kind == "pluck" || kind == "hum") return true;
        WavData w;
        if (!readWav(kind, w) || w.frames() < 2) return false;
        // crude rate match: linear resample is enough for a test source
        double ratio = (double)w.sampleRate / fs;
        size_t n = (size_t)((double)w.frames() / ratio);
        file.resize(n);
        for (size_t i = 0; i < n; ++i) {
            double x = (double)i * ratio;
            size_t i0 = (size_t)x, i1 = std::min(i0 + 1, w.frames() - 1);
            float fr = (float)(x - (double)i0), a0 = 0, a1 = 0;
            for (int c = 0; c < w.channels; ++c) { a0 += w.samples[i0 * (size_t)w.channels + (size_t)c]; a1 += w.samples[i1 * (size_t)w.channels + (size_t)c]; }
            file[i] = (a0 + (a1 - a0) * fr) / (float)w.channels;
        }
        kind = "file";
        return true;
    }
    float next() {
        float v = 0.0f;
        if (kind == "tone") { v = 0.5f * (float)std::sin(kTwoPi * ph); ph += arg / fs; }
        else if (kind == "sweep") { double u = std::fmod(t, 2.0) / 2.0; double f = 40.0 * std::pow(400.0, u); v = 0.5f * (float)std::sin(kTwoPi * ph); ph += f / fs; }
        else if (kind == "noise") { v = 0.4f * rng.bi(); }
        else if (kind == "pluck") {
            // a struck string every half second: bright at first, then round
            double u = std::fmod(t, 0.5);
            double e = std::exp(-u / 0.12);
            double f = arg > 20.0 ? arg : 220.0;
            float s = 0.0f;
            for (int h = 1; h <= 8; ++h) s += (float)(std::sin(kTwoPi * f * h * t) * std::exp(-u * h / 0.2) / h);
            v = 0.45f * (float)e * s;
        }
        else if (kind == "hum") {
            // a voice-like drone with slow vibrato
            double f = (arg > 20.0 ? arg : 140.0) * (1.0 + 0.006 * std::sin(kTwoPi * 5.1 * t));
            ph += f / fs;
            float s = 0.0f;
            for (int h = 1; h <= 12; ++h) s += (float)(std::sin(kTwoPi * ph * h) / h);
            v = 0.3f * lp.lp(s) * (float)(0.6 + 0.4 * std::sin(kTwoPi * 0.4 * t));
        }
        else if (kind == "file") { v = file.empty() ? 0.0f : file[pos % file.size()]; ++pos; }
        if (ph > 1e6) ph -= 1e6;
        t += 1.0 / fs;
        return v;
    }
};

inline const char* noteText(const Note& n, char* buf, size_t len) {
    const char* vn = (n.voice >= 0 && n.voice < kVoices) ? voiceDef(n.voice).name : "";
    switch (n.kind) {
        case Note::Armed: std::snprintf(buf, len, "%s in record - push its fader up to roll tape", vn); break;
        case Note::Rolling: std::snprintf(buf, len, "%s rolling%s", vn, n.a < 0.0f ? " (laying it backwards)" : ""); break;
        case Note::PassEnded: std::snprintf(buf, len, "%s pass ended after %.2f s", vn, (double)n.a); break;
        case Note::Disarmed: std::snprintf(buf, len, "%s out of record", vn); break;
        case Note::Printed: std::snprintf(buf, len, "%s printed: %.2f s of sound, top end %.1f kHz, %.0f%% of the strip", vn, (double)n.a, (double)n.b / 1000.0, (double)n.c * 100.0); break;
        case Note::NothingWritten: std::snprintf(buf, len, "%s: nothing written", vn); break;
        case Note::Busy: std::snprintf(buf, len, "%s: still printing the last pass", vn); break;
        case Note::Kept: std::snprintf(buf, len, "kept at place %d of %d", n.voice + 1, kPlaces); break;
        case Note::BodyChosen: std::snprintf(buf, len, "%s plays into: %s", vn, bodyName(n.voice, (int)n.a)); break;
        case Note::KeepHold: std::snprintf(buf, len, "KEEP held - turn TRAIL to choose the place, let go to keep"); break;
        case Note::Back: std::snprintf(buf, len, "back to the trail (BACK again to undo)"); break;
        case Note::BackUndone: std::snprintf(buf, len, "wander restored"); break;
        case Note::Chord: {
            const Scale& sc = scaleAt((int)n.a);
            if (n.voice == 0) std::snprintf(buf, len, "chord: %s, home (%s)", degreeName(sc, 0), sc.name);
            else std::snprintf(buf, len, "chord: %s (%s)", degreeName(sc, n.voice), sc.name);
            break;
        }
        case Note::Started: std::snprintf(buf, len, "the pulse is running"); break;
        case Note::Struck: std::snprintf(buf, len, "this is the one"); break;
        case Note::Cycle: std::snprintf(buf, len, "cycle"); break;
        case Note::Muted: std::snprintf(buf, len, "%s silent - its echoes ring out", vn); break;
        case Note::Unmuted: std::snprintf(buf, len, "%s back on its next strike", vn); break;
        case Note::SessionAsk: std::snprintf(buf, len, "PULSE held"); break;
        case Note::ClockFound: std::snprintf(buf, len, "following the clock coming in: %.1f bpm. PULSE is its to set", (double)n.a); break;
        case Note::ClockLost: std::snprintf(buf, len, "the clock coming in has stopped: carrying on at this tempo, and PULSE is the knob's again"); break;
        case Note::ClockStart: std::snprintf(buf, len, "the other machine has started: this is its one, and Canyon's"); break;
        case Note::ClockStop: std::snprintf(buf, len, "the other machine has stopped: Canyon strikes nothing more until it starts again, or STRIKE"); break;
        case Note::ClockContinue: std::snprintf(buf, len, "the other machine carries on, and Canyon with it"); break;
    }
    return buf;
}

} // namespace canyon
