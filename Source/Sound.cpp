// CANYON, the app - sounds from files and to files. The one place the app reads audio files (WAV, AIFF, FLAC, MP3,
// through miniaudio's decoders, as the command-line Canyon does) and writes a set of tapes out as WAVs. Kept apart
// from everything that includes JUCE.
#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_DEVICE_IO
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#include "../third_party/miniaudio.h"

#include "../engine/Engine.h"
#include "../engine/Wav.h"
#include "../app/Samples.h"
#include "Sound.h"
#include <fstream>

namespace canyon {

int loadSet(Engine& e, const std::string& dir, double fs, std::vector<std::string>& lines, bool live, std::vector<int>* bodies) {
    // (the bodies the voices played into when the set was saved, if it says: "bodies.txt", a line a voice)
    if (bodies != nullptr) {
        bodies->assign(kVoices, -1);
        std::ifstream f(dir + "/bodies.txt");
        std::string voice, body;
        while (f >> voice >> body)
            for (int v = 0; v < kVoices; ++v) {
                std::string n = voiceDef(v).name;
                for (auto& c : n) c = (char)std::tolower((unsigned char)c);
                if (n != voice) continue;
                for (int b = 0; b < kBodyAlts; ++b) { std::string bn = bodyName(v, b); for (auto& c : bn) if (c == ' ') c = '_'; if (bn == body || (b == BODY_OWN && body == "own")) (*bodies)[(size_t)v] = b; }
            }
    }
    return samples::load(e, dir, 8.0, fs, lines, live);
}

bool soundFile(const std::string& fileName) { return samples::supported(fileName); }

std::string loadOne(Engine& e, int voice, const std::string& path, double fs, bool live, std::string& line) {
    if (voice < 0 || voice >= kVoices) return "no such voice";
    std::vector<float> mono;
    double rate = 48000.0, seconds = 0.0;
    std::string why;
    if (!samples::decode(path, 8.0, mono, rate, seconds, &why)) return why.empty() ? "it could not be read" : why;
    const std::string name = std::filesystem::path(path).filename().string();
    const float bpm = samples::tempoInName(name);
    if (live) e.loadTapeNow(voice, mono.data(), mono.size(), rate, bpm);
    else e.setTapeFromAudio(voice, mono.data(), mono.size(), rate, bpm);
    const double on = (double)mono.size() / rate;
    char b[400];
    std::string note;
    if (on > kTapeSeconds * 1.01) { char c[120]; std::snprintf(c, sizeof c, ", laid on slow: top end about %.1f kHz", std::min(20.0, 0.45 * fs * kTapeSeconds / on / 1000.0)); note += c; }
    if (seconds > on + 0.05 && on >= 8.0 - 0.05) { char c[80]; std::snprintf(c, sizeof c, " (the first %.0f s of %.0f)", on, seconds); note += c; }
    std::snprintf(b, sizeof b, "%s <- %s   %.2f s%s", voiceDef(voice).name, name.c_str(), on, note.c_str());
    line = b;
    return {};
}

// What is on the eight strips, as eight files a set is made of: "1 ground.wav" ... "8 haze.wav". A file is as long
// as the sound on its strip (silence at the end of a strip is left off).
int saveSet(const Engine& e, const std::string& dir, double fs, std::vector<std::string>& lines) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    int n = 0;
    for (int v = 0; v < kVoices; ++v) {
        std::vector<float> mono;
        if (!e.copyTape(v, mono)) continue;
        size_t end = mono.size();
        while (end > 0 && std::fabs(mono[end - 1]) < 1.0e-4f) --end;
        if (end < 64) continue;                         // an empty strip
        mono.resize(std::min(mono.size(), end + (size_t)(0.02 * fs)));
        float peak = 0.0f;
        for (float x : mono) peak = std::max(peak, std::fabs(x));
        if (peak > 0.98f) for (float& x : mono) x *= 0.98f / peak;
        std::string name = voiceDef(v).name;
        for (auto& c : name) c = (char)std::tolower((unsigned char)c);
        const std::string path = dir + "/" + std::to_string(v + 1) + " " + name + ".wav";
        if (writeWavFloat(path, mono.data(), mono.size(), 1, (int)std::lround(fs))) { ++n; lines.push_back("  " + std::string(voiceDef(v).name) + " -> " + std::to_string(v + 1) + " " + name + ".wav"); }
    }
    // and the body each voice plays into, so the set comes back sounding as it was saved
    std::ofstream f(dir + "/bodies.txt");
    for (int v = 0; v < kVoices; ++v) {
        std::string name = voiceDef(v).name, body = e.bodyOf(v) == BODY_OWN ? "own" : bodyName(v, e.bodyOf(v));
        for (auto& c : name) c = (char)std::tolower((unsigned char)c);
        f << name << " " << body << "\n";
    }
    return n;
}

} // namespace canyon
