// CANYON - your own sounds from a folder. Each file becomes one voice's strip
// of tape, laid on as if recorded with a perfectly steady hand.
//
// Which file goes to which voice: a file with a voice's name in its own name
// (ground, knock, snap, dust, deep, bed, line, haze: as a word, any case) goes
// to that voice; the rest fill the voices still empty, in the order a person
// would sort them ("2 hat" before "10 crash"). Voices left over keep their
// starter sound.
//
// What fits: a strip holds two seconds at full quality. A longer sound is laid
// on slower, as a slow pass of the fader would lay it, and keeps less top end
// (eight seconds keeps about a quarter of it); past maxSeconds the rest of the
// file is left off. Tape speed follows the pulse, so a sound plays at its own
// speed at the tempo it was loaded at (or the tempo in its name: "break 132bpm.wav").
//
// Include after miniaudio.h (decoding on): WAV, AIFF, FLAC and MP3 are read.
#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "../engine/Engine.h"

namespace canyon {
namespace samples {

inline std::string lower(std::string s) { for (auto& c : s) c = (char)std::tolower((unsigned char)c); return s; }

inline bool supported(const std::string& fileName) {
    if (fileName.empty() || fileName[0] == '.') return false;       // hidden files, and the "._x" twins a Mac leaves on other disks
    const size_t dot = fileName.rfind('.');
    if (dot == std::string::npos) return false;
    const std::string ext = lower(fileName.substr(dot + 1));
    for (const char* e : {"wav", "wave", "aif", "aiff", "aifc", "flac", "mp3"}) if (ext == e) return true;
    return false;
}

// "2 hat" before "10 crash"; case does not matter.
inline bool naturalLess(const std::string& a, const std::string& b) {
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        const unsigned char ca = (unsigned char)a[i], cb = (unsigned char)b[j];
        if (std::isdigit(ca) && std::isdigit(cb)) {
            size_t ia = i, jb = j;
            while (ia < a.size() && a[ia] == '0') ++ia;
            while (jb < b.size() && b[jb] == '0') ++jb;
            size_t ea = ia, eb = jb;
            while (ea < a.size() && std::isdigit((unsigned char)a[ea])) ++ea;
            while (eb < b.size() && std::isdigit((unsigned char)b[eb])) ++eb;
            if (ea - ia != eb - jb) return ea - ia < eb - jb;
            const int c = a.compare(ia, ea - ia, b, jb, eb - jb);
            if (c != 0) return c < 0;
            i = ea; j = eb;
        } else {
            const int la = std::tolower(ca), lb = std::tolower(cb);
            if (la != lb) return la < lb;
            ++i; ++j;
        }
    }
    return a.size() - i < b.size() - j;
}

// Is word in name as a word of its own (not inside a longer one: "background" is not GROUND's)?
inline bool hasWord(const std::string& name, const std::string& word) {
    const std::string n = lower(name), w = lower(word);
    for (size_t at = n.find(w); at != std::string::npos; at = n.find(w, at + 1)) {
        const bool before = at == 0 || !std::isalpha((unsigned char)n[at - 1]);
        const bool after = at + w.size() >= n.size() || !std::isalpha((unsigned char)n[at + w.size()]);
        if (before && after) return true;
    }
    return false;
}

// The tempo a file says it was made at ("break 132bpm.wav", "132 BPM loop.aif"), or 0.
inline float tempoInName(const std::string& name) {
    const std::string n = lower(name);
    for (size_t at = n.find("bpm"); at != std::string::npos; at = n.find("bpm", at + 1)) {
        size_t e = at;
        while (e > 0 && (n[e - 1] == ' ' || n[e - 1] == '_' || n[e - 1] == '-')) --e;
        size_t s = e;
        while (s > 0 && std::isdigit((unsigned char)n[s - 1])) --s;
        if (e - s >= 2 && e - s <= 3) {
            const int v = std::atoi(n.substr(s, e - s).c_str());
            if (v >= 40 && v <= 300) return (float)v;
        }
    }
    return 0.0f;
}

// Which of these file names goes to which voice: plan[v] is an index into names, or -1. left: files with no voice to go to.
inline std::vector<int> plan(const std::vector<std::string>& names, int* left = nullptr) {
    std::vector<int> order;
    for (int i = 0; i < (int)names.size(); ++i) if (supported(names[(size_t)i])) order.push_back(i);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return naturalLess(names[(size_t)a], names[(size_t)b]); });
    std::vector<int> out((size_t)kVoices, -1);
    std::vector<bool> used(names.size(), false);
    for (int v = 0; v < kVoices; ++v)
        for (int i : order) {
            if (used[(size_t)i]) continue;
            const std::string stem = names[(size_t)i].substr(0, names[(size_t)i].rfind('.'));
            if (hasWord(stem, voiceDef(v).name)) { out[(size_t)v] = i; used[(size_t)i] = true; break; }
        }
    int extra = 0;
    for (int i : order) {
        if (used[(size_t)i]) continue;
        int v = 0;
        while (v < kVoices && out[(size_t)v] >= 0) ++v;
        if (v == kVoices) { ++extra; continue; }
        out[(size_t)v] = i;
        used[(size_t)i] = true;
    }
    if (left) *left = extra;
    return out;
}

#ifdef miniaudio_h
// One file as mono floats at its own rate, silence at its head taken off, at most maxSeconds of it.
// seconds: how long the file is (0 if it cannot say).
inline bool decode(const std::string& path, double maxSeconds, std::vector<float>& mono, double& rate, double& seconds, std::string* why = nullptr) {
    ma_decoder_config cfg = ma_decoder_config_init(ma_format_f32, 0, 0);     // its own channels, its own rate
    ma_decoder dec;
    if (ma_decoder_init_file(path.c_str(), &cfg, &dec) != MA_SUCCESS) { if (why) *why = "not a sound file this can read"; return false; }
    const int ch = (int)dec.outputChannels;
    rate = (double)dec.outputSampleRate;
    if (ch < 1 || rate < 1000.0) { ma_decoder_uninit(&dec); if (why) *why = "no audio in it"; return false; }
    ma_uint64 total = 0;
    seconds = ma_decoder_get_length_in_pcm_frames(&dec, &total) == MA_SUCCESS ? (double)total / rate : 0.0;
    const size_t want = (size_t)(maxSeconds * rate);
    mono.clear();
    std::vector<float> buf((size_t)4096 * (size_t)ch);
    bool begun = false;
    size_t lead = 0;
    const size_t pre = (size_t)(0.002 * rate);                  // two milliseconds of leader, as the starter reel has
    std::vector<float> tail;                                    // the last few quiet samples, in case sound follows
    while (mono.size() < want) {
        ma_uint64 got = 0;
        ma_decoder_read_pcm_frames(&dec, buf.data(), 4096, &got);
        if (got == 0) break;
        for (ma_uint64 i = 0; i < got && mono.size() < want; ++i) {
            float a = 0.0f;
            for (int c = 0; c < ch; ++c) a += buf[(size_t)i * (size_t)ch + (size_t)c];
            a /= (float)ch;
            if (!begun) {
                if (std::fabs(a) < 0.0003f) {                   // under -70 dB: not begun yet
                    if (pre > 0) { tail.push_back(a); if (tail.size() > pre) tail.erase(tail.begin()); }
                    ++lead;
                    if (lead > (size_t)(600.0 * rate)) break;   // ten minutes of nothing: give up
                    continue;
                }
                begun = true;
                mono.insert(mono.end(), tail.begin(), tail.end());
            }
            mono.push_back(a);
        }
    }
    ma_decoder_uninit(&dec);
    if (seconds <= 0.0) seconds = (double)(lead + mono.size()) / rate;
    if (mono.size() < 8) { if (why) *why = "silent"; return false; }
    return true;
}

// Lays the folder's sounds on the voices (call before audio starts). Each line is something worth printing.
// Returns how many voices were given a sound.
// live: Canyon is playing (the tapes are handed to the audio thread as a take is; see Engine::loadTapeNow).
inline int load(Engine& e, const std::string& dir, double maxSeconds, double fs, std::vector<std::string>& lines, bool live = false) {
    std::error_code ec;
    std::vector<std::string> names;
    for (const auto& it : std::filesystem::directory_iterator(dir, ec)) {
        if (!it.is_regular_file(ec)) continue;
        names.push_back(it.path().filename().string());
    }
    if (ec && names.empty()) { lines.push_back("  cannot read the folder " + dir); return 0; }
    struct Sound { std::vector<float> mono; double rate = 48000.0, seconds = 0.0; };
    std::vector<Sound> sound(names.size());
    std::vector<int> state(names.size(), 0);        // 0 not tried, 1 read, 2 no use
    char b[400];
    // A file that turns out to be silent or unreadable gives its place to the next one, so plan again without it.
    std::vector<int> p;
    int extra = 0;
    for (;;) {
        std::vector<std::string> usable = names;
        for (size_t i = 0; i < names.size(); ++i) if (state[i] == 2) usable[i].clear();
        p = plan(usable, &extra);
        bool again = false;
        for (int v = 0; v < kVoices && !again; ++v) {
            const int i = p[(size_t)v];
            if (i < 0 || state[(size_t)i] != 0) continue;
            std::string why;
            Sound& s = sound[(size_t)i];
            if (decode(dir + "/" + names[(size_t)i], maxSeconds, s.mono, s.rate, s.seconds, &why)) state[(size_t)i] = 1;
            else {
                state[(size_t)i] = 2;
                std::snprintf(b, sizeof b, "  (%s: %s; left out)", names[(size_t)i].c_str(), why.c_str());
                lines.push_back(b);
                again = true;
            }
        }
        if (!again) break;
    }
    int n = 0;
    for (int v = 0; v < kVoices; ++v) {
        if (p[(size_t)v] < 0) continue;
        const std::string& name = names[(size_t)p[(size_t)v]];
        const Sound& s = sound[(size_t)p[(size_t)v]];
        const float bpm = tempoInName(name);
        if (live) e.loadTapeNow(v, s.mono.data(), s.mono.size(), s.rate, bpm);
        else e.setTapeFromAudio(v, s.mono.data(), s.mono.size(), s.rate, bpm);
        ++n;
        const double on = (double)s.mono.size() / s.rate;
        std::string note;
        if (on > kTapeSeconds * 1.01) {
            char c[120];
            std::snprintf(c, sizeof c, ", laid on slow: top end about %.1f kHz", std::min(20.0, 0.45 * fs * kTapeSeconds / on / 1000.0));
            note += c;
        }
        if (s.seconds > on + 0.05 && on >= maxSeconds - 0.05) { char c[80]; std::snprintf(c, sizeof c, " (the first %.0f s of %.0f)", on, s.seconds); note += c; }
        if (bpm > 0.0f) { char c[60]; std::snprintf(c, sizeof c, ", at %.0f bpm", (double)bpm); note += c; }
        std::snprintf(b, sizeof b, "  %-6s <- %s   %.2f s%s", voiceDef(v).name, name.c_str(), on, note.c_str());
        lines.push_back(b);
    }
    if (n < kVoices) {
        std::snprintf(b, sizeof b, "  (%d voice%s no file: %s the starter sound)", kVoices - n, kVoices - n == 1 ? " had" : "s had", kVoices - n == 1 ? "it keeps" : "they keep");
        lines.push_back(b);
    }
    if (extra > 0) { std::snprintf(b, sizeof b, "  (%d more file%s in the folder than there are voices: left out)", extra, extra == 1 ? "" : "s"); lines.push_back(b); }
    return n;
}
#endif

// A fresh start must not write over the session before it. Its files are moved into a folder of their own beside
// the others; moving them back up returns to it. Returns that folder, or "" if there was nothing to set aside.
inline std::string setAside(const std::string& dataDir, const std::string& stamp) {
    namespace fs = std::filesystem;
    std::error_code ec;
    std::vector<fs::path> mine;
    for (const auto& it : fs::directory_iterator(dataDir, ec)) {
        if (!it.is_regular_file(ec)) continue;
        const std::string n = it.path().filename().string();
        const bool session = n == "session.txt" || n.rfind("session_tape_", 0) == 0;
        const bool place = n.rfind("place_", 0) == 0;
        if (session || place) mine.push_back(it.path());
    }
    if (mine.empty()) return "";
    const fs::path to = fs::path(dataDir) / ("set aside " + stamp);
    fs::create_directories(to, ec);
    if (ec) return "";
    for (const auto& f : mine) fs::rename(f, to / f.filename(), ec);
    return to.string();
}

} // namespace samples
} // namespace canyon
