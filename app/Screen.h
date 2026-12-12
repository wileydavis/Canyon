// CANYON - the screen. A page the app serves to this machine only, for learning
// the instrument: every control, what it is set to, what the tape is doing.
// It shows and cannot touch: the Grid stays the only way to play. Nothing in
// engine/ knows it exists beyond filling a small picture sixty times a second.
#pragma once
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>

#include "../engine/Engine.h"
#include "Feed.h"

namespace canyon {

// Controls as the screen numbers them: the engine's parameters, then the four buttons.
constexpr int kShownControls = kNumParams + BTN_COUNT;
inline int shownButton(int btn) { return kNumParams + btn; }

namespace screen {

enum Flag { F_UNSEEN = 1, F_LIT = 2, F_ALERT = 4, F_DIM = 8, F_LOCKED = 16 };

inline std::string fmt(const char* f, double a) { char b[64]; std::snprintf(b, sizeof b, f, a); return b; }
inline std::string pct(float x) { return fmt("%.0f", std::round((double)clampf(x, 0.0f, 1.0f) * 100.0)); }
inline std::string signedPct(float x) {   // -1..1 -> "+34" / "−60"
    const int n = (int)std::lround((double)x * 100.0);
    char b[24];
    std::snprintf(b, sizeof b, "%s%d", n > 0 ? "+" : (n < 0 ? "\xE2\x88\x92" : ""), std::abs(n));
    return b;
}
inline std::string titleCase(const std::string& s) {
    std::string o = s;
    for (size_t i = 0; i < o.size(); ++i) o[i] = (char)(i == 0 ? std::toupper((unsigned char)o[i]) : std::tolower((unsigned char)o[i]));
    return o;
}
inline std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if ((unsigned char)c < 0x20) o += ' ';
        else o += c;
    }
    return o;
}

// "G1 −36¢": the nearest note and how far off it is.
inline std::string noteName(double hz) {
    if (!(hz > 1.0)) return "";
    static const char* nm[12] = {"C", "C\xE2\x99\xAF", "D", "D\xE2\x99\xAF", "E", "F", "F\xE2\x99\xAF", "G", "G\xE2\x99\xAF", "A", "A\xE2\x99\xAF", "B"};
    const double m = 69.0 + 12.0 * std::log2(hz / 440.0);
    const int n = (int)std::lround(m), cents = (int)std::lround((m - (double)n) * 100.0);
    char b[48];
    if (cents == 0) std::snprintf(b, sizeof b, "%s%d", nm[((n % 12) + 12) % 12], n / 12 - 1);
    else std::snprintf(b, sizeof b, "%s%d %s%d\xC2\xA2", nm[((n % 12) + 12) % 12], n / 12 - 1, cents > 0 ? "+" : "\xE2\x88\x92", std::abs(cents));
    return b;
}

inline const char* levelName(int level) {
    static const char* n[kLevels] = {"cycle", "4 bars", "2 bars", "1 bar", "half", "beat", "eighth", "sixteenth"};
    return n[std::clamp(level, 0, kLevels - 1)];
}

// An echo length in sixteenths, as a note value where it is one.
inline std::string timeLabel(float t16) {
    struct Spot { float v; const char* n; };
    static const Spot sp[kTimeSpots] = {
        {0.25f, "1/64"}, {0.5f, "1/32"}, {2.0f / 3.0f, "1/16T"}, {0.75f, "3/64"}, {1.0f, "1/16"}, {4.0f / 3.0f, "1/8T"},
        {1.5f, "3/32"}, {2.0f, "1/8"}, {2.5f, "5/32"}, {3.0f, "3/16"}, {4.0f, "1/4"}, {5.0f, "5/16"}, {6.0f, "3/8"},
        {8.0f, "1/2"}, {10.0f, "5/8"}, {12.0f, "3/4"}, {16.0f, "1 bar"}};
    if (!(t16 > 0.0f)) return "";
    for (const auto& s : sp) if (std::fabs(std::log2(t16 / s.v)) < 0.02f) return s.n;
    return fmt(t16 >= 10.0f ? "~%.1f/16" : "~%.2f/16", (double)t16);
}

inline std::string ratioLabel(float r) {
    struct R { float v; const char* n; };
    static const R rs[] = {{0.5f, "\xC3\x97\xC2\xBD"}, {2.0f / 3.0f, "\xC3\x97\xE2\x85\x94"}, {0.75f, "\xC3\x97\xC2\xBE"}, {1.0f, "\xC3\x97" "1"},
                           {1.5f, "\xC3\x97" "1\xC2\xBD"}, {2.0f, "\xC3\x97" "2"}, {3.0f, "\xC3\x97" "3"}, {4.0f, "\xC3\x97" "4"},
                           {8.0f, "\xC3\x97" "8"}, {16.0f, "\xC3\x97" "16"}, {32.0f, "\xC3\x97" "32"}, {64.0f, "\xC3\x97" "64"}};
    for (const auto& x : rs) if (std::fabs(std::log2(r / x.v)) < 0.01f) return x.n;
    return std::string("\xC3\x97") + fmt(r >= 10.0f ? "%.0f" : "%.2f", (double)r);
}

inline std::string db(float x) {   // "−3 dB", and never "−0"
    const int n = (int)std::lround((double)x);
    char b[24];
    std::snprintf(b, sizeof b, "%s%d dB", n < 0 ? "\xE2\x88\x92" : "", std::abs(n));
    return b;
}

inline std::string seconds(float s) { return fmt(s < 1.0f ? "%.2f s" : (s < 10.0f ? "%.1f s" : "%.0f s"), (double)s); }

// What every control is set to, in the instrument's own terms.
struct Described {
    float v[kShownControls] = {0};
    std::string t[kShownControls], u[kShownControls];
    int f[kShownControls] = {0};
};

inline void describe(const Shown& s, Described& d) {
    for (int vo = 0; vo < kVoices; ++vo) {
        const bool rec = s.armed == vo;
        {   // WHEN
            const int id = voiceParamId(vo, VP_WHEN);
            const int idx = Engine::steppedIndexOf(id, s.value[id]);
            const WhenPos& w = whenPos(idx);
            d.v[id] = (float)idx / (float)(kWhenCount - 1);
            d.t[id] = w.name;
            if (w.level < 0) d.f[id] |= F_DIM;
            else {
                const float own = (float)levelPeriod(w.level, s.cycleTicks);
                const float now = strikeGap(w.level, s.ceiling, s.cycleTicks);
                // (a rung longer than the cycle comes round with the cycle: "4 bars" in a cycle of one bar is every bar)
                static const int asked[kLevels] = {0, 64, 32, 16, 8, 4, 2, 1};
                if (now > own * 1.02f) d.u[id] = std::string("Energy: ") + levelName(std::min(w.level, (int)std::floor(s.ceiling + 0.001f)));
                else if (w.level > 0 && asked[w.level] > s.cycleTicks) d.u[id] = "Cycle: " + std::to_string(s.cycleTicks / 16) + (s.cycleTicks / 16 == 1 ? " bar" : " bars");
            }
            if (rec) d.f[id] |= F_ALERT;
        }
        {   // TAPE
            const int id = voiceParamId(vo, VP_TAPE);
            d.v[id] = s.value[id];
            const bool seen = s.seen[id] != 0;
            if (!seen) d.f[id] |= F_UNSEEN;
            d.t[id] = "head " + pct(s.cue[vo]) + "%";
            if (rec && s.rolling) { d.t[id] = "rolling"; d.u[id] = s.recDir < 0 ? "backwards" : "recording"; d.f[id] |= F_ALERT | F_LIT; }
            else if (rec) { d.t[id] = "in record"; d.u[id] = s.recDir < 0 || s.value[id] > 0.995f ? "pull down to roll" : "push up to roll"; d.f[id] |= F_ALERT; }
            else if (s.pickupAt[vo] >= 0.0f) { d.t[id] = "loose"; d.u[id] = "bring to the ring"; }
            else if (!seen) d.u[id] = "not moved yet";
        }
        {   // TIME
            const int id = voiceParamId(vo, VP_TIME);
            float locked = 0.0f;
            const float t16 = timeSticky(s.value[id], &locked);
            d.v[id] = s.value[id];
            d.t[id] = timeLabel(t16);
            if (locked > 0.5f) d.f[id] |= F_LOCKED;
            if (s.loopHz[vo] > 0.0f) d.u[id] = "note " + noteName((double)s.loopHz[vo]);
            else if (s.loop16[vo] > 0.0f && std::fabs(std::log2(s.loop16[vo] / t16)) > 0.04f) d.u[id] = "loop " + timeLabel(s.loop16[vo]);
        }
        {   // RETURN
            const int id = voiceParamId(vo, VP_RETURN);
            const float x = s.value[id];
            d.v[id] = x;
            d.t[id] = pct(x);
            d.u[id] = x < 0.58f ? "fades" : (x < 0.78f ? "fills the gap" : (x < 0.82f ? "holds" : "blooms"));
        }
        {   // RING
            const int id = voiceParamId(vo, VP_RING);
            d.v[id] = s.value[id];
            // (its value is the body the tape plays into, and how long it rings: press RING for the next body)
            const std::string body = bodyName(vo, s.body[vo]);
            d.t[id] = body + " " + seconds(s.t60[vo]);
            d.u[id] = s.body[vo] == BODY_OWN ? "its own body: press for another" : "press for the next body";
            // (the lowest tenth of the knob: the body fades out, until the tape and its echo are all there is)
            if (s.body[vo] == BODY_TAPE) { d.t[id] = "tape"; d.u[id] = "no body: press for its own"; }
            else if (s.value[id] <= 0.004f) { d.t[id] = "no body"; d.u[id] = "the tape alone"; }
            else if (s.value[id] < kBodyOut) d.u[id] = body + " " + pct(s.value[id] / kBodyOut);
        }
        {   // PRESENCE
            const int id = voiceParamId(vo, VP_PRESENCE);
            const float x = s.value[id];
            d.v[id] = x;
            d.t[id] = pct(x);
            if (s.muted[vo]) { d.u[id] = "muted"; d.f[id] |= F_DIM; }
            else if (x <= 0.01f) d.u[id] = "silent";
            else if (x < 0.25f) d.u[id] = "echoes only";
        }
    }

    auto G = [&](int gp) { return globalParamId(gp); };
    auto abs01 = [&](int gp, float& x) {   // a fader or pot: its value, and whether the hand has been felt
        const int id = G(gp);
        x = s.value[id];
        d.v[id] = x;
        if (!s.seen[id]) { d.f[id] |= F_UNSEEN; d.u[id] = "not moved yet"; }
        return id;
    };
    const int rootIdx = Engine::steppedIndexOf(G(GP_ROOT), s.value[G(GP_ROOT)]);
    {   // PULSE: the tempo, and the pitch that tempo is
        const int id = G(GP_PULSE);
        const int bpm = 60 + Engine::steppedIndexOf(id, s.value[id]);
        d.v[id] = (float)(bpm - 60) / 120.0f;
        d.t[id] = fmt("%.0f bpm", (double)bpm);
        d.u[id] = "home " + noteName((double)bpm / 60.0 * (double)kSubMultiple);
        if (s.follow) d.u[id] = s.follow == 2 ? "the other clock: stopped" : "the other clock's";
        if (s.sessionRec) { d.u[id] = "recording: hold to stop"; d.f[id] |= F_ALERT; }      // red, as record always is
    }
    {   // ROOT
        const int id = G(GP_ROOT);
        const int k = rootIdx - kRootHome;
        d.v[id] = (float)rootIdx / (float)(kRootCount - 1);
        d.t[id] = k == 0 ? "home" : (std::string(k > 0 ? "+" : "\xE2\x88\x92") + fmt("%.0f", (double)std::abs(k)) + (std::abs(k) == 1 ? " fifth" : " fifths"));
        // (the key's own note: the chord may be standing on another degree of the scale)
        d.u[id] = noteName((double)s.subHz / (double)scaleAt(s.scale).r[std::min((int)s.degree, 6)]);
        if (k == 0) d.f[id] |= F_LOCKED;
    }
    {   // SHADE
        const int id = G(GP_SHADE);
        const int idx = Engine::steppedIndexOf(id, s.value[id]);
        d.v[id] = (float)idx / (float)(kShadeCount - 1);
        d.t[id] = shadeName(idx);
        if (idx == kShadeHome) d.f[id] |= F_LOCKED;
    }
    {   // CYCLE
        const int id = G(GP_CYCLE);
        const int idx = Engine::steppedIndexOf(id, s.value[id]);
        const int bars = cycleBars(idx);
        d.v[id] = (float)idx / (float)(kCycleCount - 1);
        d.t[id] = fmt(bars == 1 ? "%.0f bar" : "%.0f bars", (double)bars);
    }
    float x = 0.0f;
    {   // ENERGY
        const int id = abs01(GP_ENERGY, x);
        const float c = energyCeiling(x);
        d.t[id] = pct(x);
        if (d.u[id].empty()) {
            const int a = (int)std::floor(c + 0.001f);
            const float fr = c - (float)a;
            if (c < 0.05f) d.u[id] = "the one only";
            else if (a >= 7) d.u[id] = fr > 0.05f ? "16ths + ghosts" : "sixteenth";
            else d.u[id] = fr > 0.08f ? std::string(levelName(a)) + " \xE2\x86\x92 " + levelName(a + 1) : std::string(levelName(a));
        }
    }
    {   // WEIGHT, LIGHT: the middle leaves things alone
        int id = abs01(GP_WEIGHT, x);
        float c = centreFlat(x);
        d.t[id] = c == 0.5f ? "neutral" : signedPct((c - 0.5f) * 2.0f);
        if (d.u[id].empty() && c != 0.5f) d.u[id] = c < 0.5f ? "thinner" : "heavier";
        if (c == 0.5f) d.f[id] |= F_LOCKED;
        id = abs01(GP_LIGHT, x);
        c = centreFlat(x);
        d.t[id] = c == 0.5f ? "neutral" : signedPct((c - 0.5f) * 2.0f);
        if (d.u[id].empty() && c != 0.5f) d.u[id] = c < 0.5f ? "darker" : "air";
        if (c == 0.5f) d.f[id] |= F_LOCKED;
    }
    {   // TENSION
        const int id = abs01(GP_TENSION, x);
        d.t[id] = pct(x);
        if (d.u[id].empty() && x >= 0.9f) d.u[id] = "until Strike";
    }
    {   // FEEL
        const int id = abs01(GP_FEEL, x);
        d.t[id] = pct(x);
        if (d.u[id].empty()) d.u[id] = x < 0.02f ? "straight" : (x <= 0.5f ? "swing" : "swing + drag");
    }
    {   // GEAR
        const int id = abs01(GP_GEAR, x);
        float locked = 0.0f;
        d.t[id] = ratioLabel(gearSticky(x, &locked));
        if (locked > 0.5f) d.f[id] |= F_LOCKED;
    }
    {   // DRIFT
        const int id = abs01(GP_DRIFT, x);
        d.t[id] = pct(x);
        if (d.u[id].empty() && x >= 0.8f) d.u[id] = "free";
    }
    if (!s.worlds) {   // SCALE: the scale the pot has picked, and the chord standing on it
        const int id = abs01(GP_SCALE, x);
        const Scale& sc = scaleAt(s.scale);
        d.t[id] = sc.name;
        if (d.u[id].empty()) d.u[id] = std::string("chord ") + degreeName(sc, s.degree) + (s.degree == 0 ? ", home" : "");
        if (s.scale == kScaleHome) d.f[id] |= F_LOCKED;
    } else {   // TRAIL (the kept worlds of v0.1 to v0.4, when they are switched on)
        const int id = abs01(GP_TRAIL, x);
        d.t[id] = fmt("place %.0f", (double)(s.keepPlace + 1));
        if (d.u[id].empty()) {
            if (s.trailLo < 0) d.u[id] = "nothing kept";
            else if (s.trailLo == s.trailHi || s.trailMix <= 0.001f) d.u[id] = fmt("on kept %.0f", (double)(s.trailLo + 1));
            else if (s.trailMix >= 0.999f) d.u[id] = fmt("on kept %.0f", (double)(s.trailHi + 1));
            else d.u[id] = fmt("between %.0f", (double)(s.trailLo + 1)) + fmt(" and %.0f", (double)(s.trailHi + 1));
        }
    }
    {   // TOUCH
        const int id = abs01(GP_TOUCH, x);
        const float c = centreFlat(x);
        d.t[id] = c == 0.5f ? "neutral" : (c < 0.5f ? "soft " + pct((0.5f - c) * 2.0f) : "hard " + pct((c - 0.5f) * 2.0f));
        if (c == 0.5f) d.f[id] |= F_LOCKED;
    }
    {   // HEAT
        const int id = abs01(GP_HEAT, x);
        d.t[id] = pct(x);
        if (d.u[id].empty() && x > 0.9f) d.u[id] = "bodies sing";
    }
    {   // SPACE
        const int id = abs01(GP_SPACE, x);
        d.t[id] = pct(x);
    }
    {   // MEMORY
        const int id = abs01(GP_MEMORY, x);
        const float c = centreFlat(x);
        d.t[id] = c == 0.5f ? std::string("\xC3\x97" "1") : std::string("\xC3\x97") + fmt("%.2g", std::pow(4.0, ((double)c - 0.5) * 2.0));
        if (d.u[id].empty()) d.u[id] = x >= 0.9f ? "holds every loop" : (c == 0.5f ? "as written" : "");
        if (c == 0.5f) d.f[id] |= F_LOCKED;
    }

    // the four buttons
    {
        int id = shownButton(BTN_STRIKE);
        d.t[id] = s.started ? "running" : "start";
        if (s.started) { d.v[id] = 1.0f; d.f[id] |= F_LIT; }
        id = shownButton(BTN_CHOKE);
        d.t[id] = s.choke ? "held" : "";
        if (s.choke) { d.v[id] = 1.0f; d.f[id] |= F_LIT | F_ALERT; }
        if (!s.worlds) {
            // FALL and RISE: where a press would take the chord; lit when that is the shorter way home
            const Scale& sc = scaleAt(s.scale);
            const int ids[2] = {shownButton(BTN_FALL), shownButton(BTN_RISE)};
            for (int k = 0; k < 2; ++k) {
                const int dir = k == 0 ? -1 : 1, to = walkFrom(sc, s.degree, dir);
                d.t[ids[k]] = std::string("to ") + degreeName(sc, to);
                d.u[ids[k]] = to == 0 ? "home" : (dir < 0 ? "down the scale" : "up the scale");
                if (s.homeward == dir || s.homeward == 2) { d.v[ids[k]] = 1.0f; d.f[ids[k]] |= F_LIT; }
            }
            return;
        }
        id = shownButton(BTN_BACK);
        const int drops = (int)s.backKnobs + (int)s.backTapes;
        if (s.undo) { d.t[id] = "restores"; d.u[id] = "press again"; }
        else if (drops > 0) {
            d.t[id] = fmt("drops %.0f", (double)drops);
            std::string w;
            if (s.backKnobs) w = fmt(s.backKnobs == 1 ? "%.0f knob" : "%.0f knobs", (double)s.backKnobs);
            if (s.backTapes) w += std::string(w.empty() ? "" : ", ") + fmt(s.backTapes == 1 ? "%.0f tape" : "%.0f tapes", (double)s.backTapes);
            d.u[id] = w;
        } else d.t[id] = "nothing";
        id = shownButton(BTN_KEEP);
        if (s.keepReady) { d.t[id] = "let go"; d.u[id] = fmt("keeps place %.0f", (double)(s.keepPlace + 1)); d.v[id] = 1.0f; d.f[id] |= F_LIT; }
        else if (s.keepHeld) { d.t[id] = "holding"; d.v[id] = 1.0f; d.f[id] |= F_LIT; }
        else { d.t[id] = fmt("place %.0f", (double)(s.keepPlace + 1)); d.u[id] = "hold to keep"; }
    }
}

// Where everything sits on the page: the same six modules, in the same places, as on the desk.
inline std::string layoutJson() {
    auto paramWord = [](int p) {   // "GROUND WHEN" -> "When"
        std::string n = Engine::paramName(voiceParamId(0, p));
        const size_t sp = n.find(' ');
        return titleCase(sp == std::string::npos ? n : n.substr(sp + 1));
    };
    auto voiceRow = [&](int first, int p, const char* kind) {
        std::string j = std::string("{\"cap\":\"") + paramWord(p) + "\",\"kind\":\"" + kind + "\",\"ids\":[";
        for (int c = 0; c < 4; ++c) j += (c ? "," : "") + std::to_string(voiceParamId(first + c, p));
        return j + "]}";
    };
    auto globalRow = [&](const int* gp, const char* kind) {
        std::string ids, names;
        for (int c = 0; c < 4; ++c) {
            ids += (c ? "," : "") + std::to_string(globalParamId(gp[c]));
            names += std::string(c ? "," : "") + "\"" + titleCase(Engine::paramName(globalParamId(gp[c]))) + "\"";
        }
        return std::string("{\"kind\":\"") + kind + "\",\"ids\":[" + ids + "],\"names\":[" + names + "]}";
    };
    auto voiceModule = [&](int first, const char* group, bool ef44) {
        std::string heads, voices;
        for (int c = 0; c < 4; ++c) {
            heads += std::string(c ? "," : "") + "\"" + titleCase(voiceDef(first + c).name) + "\"";
            voices += (c ? "," : "") + std::to_string(first + c);
        }
        std::string j = std::string("{\"group\":\"") + group + "\",\"heads\":[" + heads + "],\"voices\":[" + voices + "],\"rows\":[";
        if (ef44) j += voiceRow(first, VP_WHEN, "knob") + "," + voiceRow(first, VP_TAPE, "tape");
        else j += voiceRow(first, VP_TIME, "knob") + "," + voiceRow(first, VP_RETURN, "knob") + "," + voiceRow(first, VP_RING, "knob") + "," + voiceRow(first, VP_PRESENCE, "knob");
        return j + "]}";
    };
    static const int knob[4] = {GP_PULSE, GP_ROOT, GP_SHADE, GP_CYCLE}, longF[4] = {GP_ENERGY, GP_WEIGHT, GP_LIGHT, GP_TENSION};
    static const int pot[4] = {GP_FEEL, GP_GEAR, GP_DRIFT, GP_TRAIL}, shortF[4] = {GP_TOUCH, GP_HEAT, GP_SPACE, GP_MEMORY};
    std::string j = "{\"modules\":[";
    j += voiceModule(0, "struck", true) + ",";
    j += "{\"group\":\"all\",\"strip\":\"cycle\",\"rows\":[" + globalRow(knob, "knob") + "," + globalRow(longF, "fader") + "]},";
    j += voiceModule(4, "sung", true) + ",";
    j += voiceModule(0, "struck", false) + ",";
    j += "{\"group\":\"all\",\"strip\":\"trail\",\"rows\":[" + globalRow(pot, "pot") + "," + globalRow(shortF, "fader") + ",{\"kind\":\"button\",\"ids\":[";
    for (int b = 0; b < BTN_COUNT; ++b) j += (b ? "," : "") + std::to_string(shownButton(b));
    j += "],\"names\":[\"Strike\",\"Choke\",\"Back\",\"Keep\"]}]},";
    j += voiceModule(4, "sung", false);
    return j + "]}";
}

} // namespace screen

class Screen {
public:
    ~Screen() { stop(); }

    // page is the built-in page; a file at overridePath is served instead if there is one.
    bool start(Feed* feed, const char* page, const std::string& overridePath, int port) {
        feed_ = feed; page_ = page; override_ = overridePath;
        for (int p = port; p < port + 12 && listen_ < 0; ++p) {
            const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
            if (fd < 0) return false;
            int one = 1;
            ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
            sockaddr_in a{};
            a.sin_family = AF_INET;
            a.sin_port = htons((uint16_t)p);
            a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   // this machine only
            if (::bind(fd, (sockaddr*)&a, sizeof a) == 0 && ::listen(fd, 8) == 0) { listen_ = fd; port_ = p; }
            else ::close(fd);
        }
        if (listen_ < 0) return false;
        {   // and the same door at ::1, because "localhost" can mean either
            const int fd = ::socket(AF_INET6, SOCK_STREAM, 0);
            if (fd >= 0) {
                int one = 1;
                ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
                ::setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &one, sizeof one);
                sockaddr_in6 a{};
                a.sin6_family = AF_INET6;
                a.sin6_port = htons((uint16_t)port_);
                a.sin6_addr = in6addr_loopback;
                if (::bind(fd, (sockaddr*)&a, sizeof a) == 0 && ::listen(fd, 8) == 0) listen6_ = fd;
                else ::close(fd);
            }
        }
        stop_.store(false);
        collector_ = std::thread([this] { collectLoop(); });
        acceptor_ = std::thread([this] { acceptLoop(); });
        return true;
    }

    void stop() {
        if (listen_ < 0) return;
        stop_.store(true);
        { std::lock_guard<std::mutex> g(m_); cv_.notify_all(); }
        if (acceptor_.joinable()) acceptor_.join();
        if (collector_.joinable()) collector_.join();
        ::close(listen_);
        listen_ = -1;
        if (listen6_ >= 0) { ::close(listen6_); listen6_ = -1; }
        for (int i = 0; i < 150 && active_.load() > 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }

    int port() const { return port_; }

    // Something the instrument said, for the top of the page.
    void say(const std::string& line) {
        std::lock_guard<std::mutex> g(m_);
        msg_ = line;
        ++msgN_;
        dirty_ = true;
    }
    // The control a mapping pass is waiting for (-1: none): the page rings it.
    void asking(int index) {
        std::lock_guard<std::mutex> g(m_);
        ask_ = index;
        dirty_ = true;
    }

    // One state of the instrument, as the page wants it.
    std::string stateJson(const Shown& s) {
        using namespace screen;
        Described d;
        describe(s, d);
        std::string j;
        j.reserve(9000);
        char b[96];
        j += "{\"v\":[";
        for (int i = 0; i < kShownControls; ++i) { std::snprintf(b, sizeof b, "%s%.3f", i ? "," : "", (double)clampf(d.v[i], 0.0f, 1.0f)); j += b; }
        j += "],\"t\":[";
        for (int i = 0; i < kShownControls; ++i) { j += i ? ",\"" : "\""; j += esc(d.t[i]); j += '"'; }
        j += "],\"s\":[";
        for (int i = 0; i < kShownControls; ++i) { j += i ? ",\"" : "\""; j += esc(d.u[i]); j += '"'; }
        j += "],\"f\":[";
        for (int i = 0; i < kShownControls; ++i) { std::snprintf(b, sizeof b, "%s%d", i ? "," : "", d.f[i]); j += b; }
        j += "],\"voice\":[";
        for (int v = 0; v < kVoices; ++v) {
            const Wave& w = waveOf(s.tape[v]);
            std::snprintf(b, sizeof b, "%s{\"k\":%u,\"m\":%d,\"cue\":%.3f,\"pick\":%.3f,\"arm\":%d,", v ? "," : "", (unsigned)s.strikes[v], (int)s.muted[v],
                          (double)s.cue[v], (double)s.pickupAt[v], s.armed == v ? (s.rolling ? 2 : 1) : 0);
            j += b;
            std::snprintf(b, sizeof b, "\"rf\":%.3f,\"re\":%.3f,\"w\":\"", (double)s.recFrom, (double)s.recEdge);
            j += b;
            j += w.bars;
            j += "\",\"o\":[";
            j += w.onsets;
            j += "]}";
        }
        // the top line
        const int bars = s.cycleTicks / 16;
        const int six = (int)std::floor(s.pos16);
        std::string line = s.choke ? "choked" : (s.follow == 2 ? "stopped by the other machine" : (s.started ? "running" : "stopped: press Strike"));
        if (s.follow == 1) line += " on the clock coming in";
        if (s.sessionRec) line += fmt("  \xC2\xB7  \xE2\x97\x8F recording %.0f", std::floor((double)s.sessionSeconds / 60.0)) + fmt(":%02.0f", std::floor(std::fmod((double)s.sessionSeconds, 60.0)));
        line += fmt("  \xC2\xB7  %.0f bpm", std::round((double)s.bpm));
        line += "  \xC2\xB7  root " + noteName((double)s.subHz) + fmt(" (%.1f Hz)", (double)s.subHz);
        std::string out;
        if (s.glueDb < -0.5f || s.limitDb < -0.5f) out = "glue " + db(s.glueDb) + "  \xC2\xB7  limiter " + db(s.limitDb);
        const std::string cyc = s.started ? fmt("bar %.0f", (double)(six / 16 + 1)) + fmt(" of %.0f", (double)bars) : fmt("%.0f-bar cycle", (double)bars);
        j += "],\"top\":{\"run\":";
        j += s.started ? "1" : "0";
        j += ",\"choke\":";
        j += s.choke ? "1" : "0";
        std::snprintf(b, sizeof b, ",\"six\":%d,", six % 16);
        j += b;
        j += "\"line\":\"" + esc(line) + "\",\"out\":\"" + esc(out) + "\",\"cycle\":\"" + esc(cyc) + "\"}";
        // the strip of seven places: the seven scales along the pot, the one in use marked, the pot's own place under them
        // (with the kept worlds switched on, as before: the places kept along TRAIL)
        std::string tt;
        int kept = 0;
        for (int i = 0; i < kPlaces; ++i) kept += s.placeUsed[i];
        if (!s.worlds) {
            const Scale& sc = scaleAt(s.scale);
            tt = std::string(sc.name) + ": chord " + degreeName(sc, s.degree) + (s.degree == 0 ? ", home" : "");
        } else tt = kept == 0 ? "trail: nothing kept" : fmt(kept == 1 ? "trail: %.0f place kept" : "trail: %.0f places kept", (double)kept);
        j += ",\"trail\":{\"used\":[";
        for (int i = 0; i < kPlaces; ++i) { j += i ? "," : ""; j += (!s.worlds || s.placeUsed[i]) ? "1" : "0"; }
        std::snprintf(b, sizeof b, "],\"keep\":%d,\"at\":%.3f,", s.worlds ? (int)s.keepPlace : (int)s.scale, (double)clampf(s.value[globalParamId(GP_TRAIL)], 0.0f, 1.0f));
        j += b;
        j += "\"text\":\"" + esc(tt) + "\"}";
        {
            std::lock_guard<std::mutex> g(m_);
            std::snprintf(b, sizeof b, ",\"ask\":%d,\"msgN\":%llu,", ask_, (unsigned long long)msgN_);
            j += b;
            j += "\"msg\":\"" + esc(msg_) + "\"}";
        }
        return j;
    }

private:
    struct Wave { std::string bars, onsets; };

    // A strip seen from far off: fifty-six slices of how much sound is where, and its attacks.
    const Wave& waveOf(const TapeData* t) {
        auto it = waves_.find(t);
        if (it != waves_.end()) return it->second;
        if (waves_.size() > 96) waves_.clear();
        Wave w;
        const int bins = 56;
        w.bars.assign((size_t)bins, '0');
        if (t && t->n > bins && (int)t->sig.size() >= t->n) {
            float peak[56] = {0}, top = 0.0f;
            for (int b = 0; b < bins; ++b) {
                const int a = (int)((long long)t->n * b / bins), e = (int)((long long)t->n * (b + 1) / bins);
                for (int i = a; i < e; i += 3) peak[b] = std::max(peak[b], std::fabs(t->sig[(size_t)i]));
                top = std::max(top, peak[b]);
            }
            if (top > 1e-4f)
                for (int b = 0; b < bins; ++b) w.bars[(size_t)b] = (char)('0' + std::clamp((int)std::lround(9.0 * std::sqrt((double)(peak[b] / top))), 0, 9));
            int n = 0;
            char buf[24];
            for (int o : t->onsets) {
                if (n >= 40) break;
                std::snprintf(buf, sizeof buf, "%s%.3f", n ? "," : "", (double)o / (double)(t->n - 1));
                w.onsets += buf;
                ++n;
            }
        }
        return waves_[t] = w;
    }

    void collectLoop() {
        using clock = std::chrono::steady_clock;
        auto lastBuilt = clock::now() - std::chrono::seconds(1);
        bool fresh = false;
        uint64_t seenSerial = 0;
        while (!stop_.load()) {
            Shown s;
            uint64_t serial = 0;
            if (feed_->latest(s, &serial) && serial != seenSerial) { latest_ = s; have_ = true; fresh = true; seenSerial = serial; }
            bool dirty;
            { std::lock_guard<std::mutex> g(m_); dirty = dirty_; }
            const auto now = clock::now();
            if (have_ && (fresh || dirty) && clients_.load() > 0 && now - lastBuilt >= std::chrono::milliseconds(33)) {
                { std::lock_guard<std::mutex> g(m_); dirty_ = false; }
                std::string j = stateJson(latest_);
                lastBuilt = now;
                fresh = false;
                std::lock_guard<std::mutex> g(m_);
                if (force_ || j != state_) { state_.swap(j); ++serial_; force_ = false; cv_.notify_all(); }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
    }

    void acceptLoop() {
        while (!stop_.load()) {
            pollfd p[2] = {{listen_, POLLIN, 0}, {listen6_, POLLIN, 0}};
            if (::poll(p, listen6_ >= 0 ? 2 : 1, 200) <= 0) continue;
            const int from = (p[0].revents & POLLIN) ? listen_ : ((listen6_ >= 0 && (p[1].revents & POLLIN)) ? listen6_ : -1);
            if (from < 0) continue;
            const int fd = ::accept(from, nullptr, nullptr);
            if (fd < 0) continue;
            int one = 1;
            ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
#ifdef SO_NOSIGPIPE
            ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
            timeval tv{2, 0};
            ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
            ++active_;
            std::thread([this, fd] { serve(fd); ::close(fd); --active_; }).detach();
        }
    }

    static bool sendAll(int fd, const std::string& s) {
        size_t done = 0;
        while (done < s.size()) {
#ifdef MSG_NOSIGNAL
            const ssize_t n = ::send(fd, s.data() + done, s.size() - done, MSG_NOSIGNAL);
#else
            const ssize_t n = ::send(fd, s.data() + done, s.size() - done, 0);
#endif
            if (n <= 0) return false;
            done += (size_t)n;
        }
        return true;
    }

    static void reply(int fd, const char* status, const char* type, const std::string& body) {
        std::string h = std::string("HTTP/1.1 ") + status + "\r\nContent-Type: " + type + "\r\nContent-Length: " + std::to_string(body.size()) +
                        "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
        if (sendAll(fd, h)) sendAll(fd, body);
    }

    void serve(int fd) {
        // the request: only its first line matters
        std::string req;
        char buf[1024];
        while (req.find("\r\n\r\n") == std::string::npos && req.size() < 8192) {
            pollfd p{fd, POLLIN, 0};
            if (::poll(&p, 1, 2000) <= 0) return;
            const ssize_t n = ::recv(fd, buf, sizeof buf, 0);
            if (n <= 0) return;
            req.append(buf, (size_t)n);
        }
        std::istringstream first(req);
        std::string method, path;
        first >> method >> path;
        if (method != "GET") { reply(fd, "405 Method Not Allowed", "text/plain", "this page only shows\n"); return; }
        const size_t q = path.find('?');
        if (q != std::string::npos) path = path.substr(0, q);

        if (path == "/" || path == "/index.html") {
            std::string page;
            if (!override_.empty()) {
                std::ifstream f(override_);
                if (f) { std::stringstream ss; ss << f.rdbuf(); page = ss.str(); }
            }
            if (page.empty()) page = page_;
            const std::string mark = "__LAYOUT__";
            const size_t at = page.find(mark);
            if (at != std::string::npos) page.replace(at, mark.size(), screen::layoutJson());
            reply(fd, "200 OK", "text/html; charset=utf-8", page);
        } else if (path == "/favicon.ico") {
            sendAll(fd, "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n");
        } else if (path == "/state") {
            ++clients_;   // so the collector builds one, now
            std::string js;
            {
                std::unique_lock<std::mutex> g(m_);
                const uint64_t was = serial_;
                force_ = dirty_ = true;
                cv_.wait_for(g, std::chrono::milliseconds(1200), [&] { return stop_.load() || serial_ != was; });
                js = state_;
            }
            --clients_;
            reply(fd, js.empty() ? "503 Service Unavailable" : "200 OK", "application/json; charset=utf-8", js.empty() ? "{}" : js);
        } else if (path == "/events") {
            if (!sendAll(fd, "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream; charset=utf-8\r\nCache-Control: no-store\r\nConnection: keep-alive\r\n\r\nretry: 1000\n\n")) return;
            ++clients_;
            uint64_t sent;
            { std::lock_guard<std::mutex> g(m_); sent = serial_; force_ = dirty_ = true; }   // a fresh picture for a new pair of eyes
            while (!stop_.load()) {
                std::string js;
                {
                    std::unique_lock<std::mutex> g(m_);
                    cv_.wait_for(g, std::chrono::milliseconds(1000), [&] { return stop_.load() || serial_ != sent; });
                    js = state_;
                    sent = serial_;
                }
                if (stop_.load()) break;
                if (js.empty()) continue;
                if (!sendAll(fd, "data: " + js + "\n\n")) break;   // unchanged for a second: sent again, so the page knows we are here
            }
            --clients_;
        } else {
            reply(fd, "404 Not Found", "text/plain", "nothing here\n");
        }
    }

    Feed* feed_ = nullptr;
    const char* page_ = "";
    std::string override_;
    int listen_ = -1, listen6_ = -1, port_ = 0;
    std::atomic<bool> stop_{true};
    std::atomic<int> clients_{0}, active_{0};
    std::thread collector_, acceptor_;
    Shown latest_;
    bool have_ = false;
    std::map<const TapeData*, Wave> waves_;   // collector only
    std::mutex m_;
    std::condition_variable cv_;
    std::string state_, msg_;
    uint64_t serial_ = 0, msgN_ = 0;
    int ask_ = -1;
    bool dirty_ = false, force_ = false;
};

} // namespace canyon
