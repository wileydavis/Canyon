#include "Engine.h"

#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>

#include "Wav.h"

namespace canyon {

namespace {
constexpr float kHiss = 0.0016f;          // blank tape, about -56 dBFS
// print-through: the ghost of a strike, one, two and three echo-times early (-15, -20, -25 dB)
constexpr float kGhostGain[3] = {0.18f, 0.10f, 0.056f};
// How late each voice sits when FEEL is pushed past swing into drag (ms).
constexpr float kDragMs[kVoices] = {6.0f, 13.0f, 20.0f, 0.0f, 9.0f, 10.0f, 8.0f, 12.0f};
// Small fixed disagreements between the loop motors (DRIFT scales them).
constexpr float kMotor[kVoices] = {0.0f, -0.6f, 0.9f, -0.4f, 0.3f, -0.8f, 0.7f, -1.0f};
constexpr double kHoldSeconds = 0.5;      // hold to arm, hold to keep

const char* kVoiceParamNames[VP_COUNT] = {"WHEN", "TAPE", "TIME", "RETURN", "RING", "PRESENCE"};
const char* kGlobalNames[GP_COUNT] = {"PULSE", "ROOT", "SHADE", "CYCLE", "ENERGY", "WEIGHT", "LIGHT", "TENSION",
                                      "FEEL", "GEAR", "DRIFT", "SCALE", "TOUCH", "HEAT", "SPACE", "MEMORY"};

// How hard a strike lands, by the level of the bar it falls on.
constexpr float kRungVel[kLevels] = {1.0f, 1.0f, 0.97f, 0.95f, 0.92f, 0.9f, 0.8f, 0.7f};

// Tapes are big and seldom change: remember what each file already holds.
std::map<std::string, const TapeData*>& savedTapes() {
    static std::map<std::string, const TapeData*> m;
    return m;
}

bool writePlaceFiles(const std::string& stem, const Place& p, double fs) {
    static std::mutex m;   // the worker and a quitting app may both be saving
    std::lock_guard<std::mutex> lock(m);
    for (int v = 0; v < kVoices; ++v) {
        const TapeData* t = p.tape[v];
        if (!t) continue;
        std::string wav = stem + "_tape_" + std::to_string(v) + ".wav";
        auto& cache = savedTapes();
        auto it = cache.find(wav);
        if (it != cache.end() && it->second == t) continue;
        if (!writeWavFloat(wav, t->sig.data(), (size_t)t->n, 1, (int)fs)) return false;
        cache[wav] = t;
    }
    // the small file last, and whole: write beside it, then swap it in
    std::string tmp = stem + ".txt.tmp";
    {
        std::ofstream f(tmp);
        if (!f) return false;
        f << "canyon-place 1\n";
        for (int id = 0; id < kNumParams; ++id) f << "param " << id << " " << p.kept[id] << "\n";
        for (int v = 0; v < kVoices; ++v) if (p.body[v] != BODY_OWN) f << "body " << v << " " << (int)p.body[v] << "\n";
        for (int v = 0; v < kVoices; ++v) {
            const TapeData* t = p.tape[v];
            if (!t) continue;
            f << "tape " << v << "\n";
            for (const auto& s : t->spans) f << "span " << v << " " << s.x0 << " " << s.x1 << " " << s.rate << " " << s.bpm << "\n";
        }
        if (!f) return false;
    }
    std::error_code ec;
    std::filesystem::rename(tmp, stem + ".txt", ec);
    return !ec;
}

bool readPlaceFiles(const std::string& stem, Place& p, double fs, int n, std::vector<TapeData*>& owner) {
    std::ifstream f(stem + ".txt");
    if (!f) return false;
    std::string line, word;
    if (!std::getline(f, line) || line.rfind("canyon-place", 0) != 0) return false;
    std::vector<TapeSpan> spans[kVoices];
    bool hasTape[kVoices] = {false};
    while (std::getline(f, line)) {
        std::istringstream ss(line);
        ss >> word;
        if (word == "param") { int id; float v; if (ss >> id >> v && id >= 0 && id < kNumParams) p.kept[id] = clampf(v, 0.0f, 1.0f); }
        else if (word == "tape") { int v; if (ss >> v && v >= 0 && v < kVoices) hasTape[v] = true; }
        else if (word == "body") { int v, b; if (ss >> v >> b && v >= 0 && v < kVoices && b >= 0 && b < kBodyAlts) p.body[v] = (uint8_t)b; }
        else if (word == "span") { int v; TapeSpan s; if (ss >> v >> s.x0 >> s.x1 >> s.rate >> s.bpm && v >= 0 && v < kVoices) spans[v].push_back(s); }
    }
    for (int v = 0; v < kVoices; ++v) {
        if (!hasTape[v]) continue;
        WavData w;
        std::string wav = stem + "_tape_" + std::to_string(v) + ".wav";
        if (!readWav(wav, w) || w.frames() < 8) continue;
        std::vector<float> mono(w.frames());
        for (size_t i = 0; i < mono.size(); ++i) { float a = 0; for (int c = 0; c < w.channels; ++c) a += w.samples[i * (size_t)w.channels + (size_t)c]; mono[i] = a / (float)w.channels; }
        TapeData* t = nullptr;
        bool spansOk = !spans[v].empty();
        for (const auto& s : spans[v]) spansOk = spansOk && s.x0 >= 0 && s.x1 <= n && s.x1 > s.x0 && s.rate > 0.0f && s.bpm > 1.0f;
        if ((int)mono.size() == n && w.sampleRate == (int)fs && spansOk) {
            t = makeBlankTape(n, 120.0f);
            t->sig = mono;
            t->spans = spans[v];
            findOnsets(*t, fs);
        } else {
            t = tapeFromAudio(mono.data(), mono.size(), (double)w.sampleRate, fs, 120.0f);
        }
        owner.push_back(t);
        p.tape[v] = t;
        savedTapes()[wav] = t;
    }
    p.used = true;
    return true;
}
} // namespace

// ----------------------------------------------------------------------------
Engine::Engine() {}

Engine::~Engine() {
    if (running_.load()) {
        running_.store(false);
        if (worker_.joinable()) worker_.join();
    }
    for (auto* t : allTapes_) delete t;
}

const char* Engine::paramName(int id) {
    static char buf[kNumParams][24];
    static bool init = false;
    if (!init) {
        for (int v = 0; v < kVoices; ++v)
            for (int p = 0; p < VP_COUNT; ++p) std::snprintf(buf[voiceParamId(v, p)], 24, "%s %s", voiceDef(v).name, kVoiceParamNames[p]);
        for (int g = 0; g < GP_COUNT; ++g) std::snprintf(buf[globalParamId(g)], 24, "%s", kGlobalNames[g]);
        init = true;
    }
    return (id >= 0 && id < kNumParams) ? buf[id] : "?";
}

bool Engine::paramIsEncoder(int id) {
    if (id < kVoices * VP_COUNT) return (id % VP_COUNT) != VP_TAPE;
    int g = id - kVoices * VP_COUNT;
    return g == GP_PULSE || g == GP_ROOT || g == GP_SHADE || g == GP_CYCLE;
}

bool Engine::paramIsStepped(int id, int* steps) {
    int n = 0;
    if (id < kVoices * VP_COUNT) { if ((id % VP_COUNT) == VP_WHEN) n = kWhenCount; }
    else {
        int g = id - kVoices * VP_COUNT;
        if (g == GP_PULSE) n = 121;
        else if (g == GP_ROOT) n = kRootCount;
        else if (g == GP_SHADE) n = kShadeCount;
        else if (g == GP_CYCLE) n = kCycleCount;
    }
    if (steps) *steps = n;
    return n > 0;
}

// What KEEP holds: every endless knob except the pulse. Faders and pots are
// your hands; they are wherever you left them.
bool Engine::isKept(int id) {
    if (id < kVoices * VP_COUNT) return (id % VP_COUNT) != VP_TAPE;
    int g = id - kVoices * VP_COUNT;
    return g == GP_ROOT || g == GP_SHADE || g == GP_CYCLE;
}

int Engine::steppedIndexOf(int id, float value) {
    int n = 0;
    if (!paramIsStepped(id, &n)) return 0;
    return std::clamp((int)std::lround(value * (float)(n - 1)), 0, n - 1);
}

int Engine::steppedIndex(int id) const { return steppedIndexOf(id, value_[id]); }

void Engine::setStepped(int id, int index) {
    int n = 0;
    if (!paramIsStepped(id, &n)) return;
    value_[id] = (float)std::clamp(index, 0, n - 1) / (float)(n - 1);
}

void Engine::setDefaults() {
    for (int v = 0; v < kVoices; ++v) {
        const VoiceDef& d = voiceDef(v);
        setStepped(voiceParamId(v, VP_WHEN), d.defWhen);
        value_[voiceParamId(v, VP_TAPE)] = 0.0f;
        value_[voiceParamId(v, VP_TIME)] = timeParamFor(d.defTime16);
        value_[voiceParamId(v, VP_RETURN)] = d.defReturn;
        value_[voiceParamId(v, VP_RING)] = d.defRing;
        value_[voiceParamId(v, VP_PRESENCE)] = d.defPresence;
    }
    auto g = [&](int gp) -> float& { return value_[globalParamId(gp)]; };
    setStepped(globalParamId(GP_PULSE), 60);       // 120 BPM
    setStepped(globalParamId(GP_ROOT), kRootHome);
    setStepped(globalParamId(GP_SHADE), kShadeHome);
    setStepped(globalParamId(GP_CYCLE), 3);        // 8 bars
    g(GP_ENERGY) = 0.65f;                          // the beat's flat spot
    g(GP_WEIGHT) = 0.5f;
    g(GP_LIGHT) = 0.5f;
    g(GP_TENSION) = 0.2f;
    g(GP_FEEL) = 0.1f;
    g(GP_GEAR) = 0.5f;
    g(GP_DRIFT) = 0.2f;
    g(GP_SCALE) = 0.5f;                           // Dorian, at noon
    g(GP_TOUCH) = 0.6f;
    g(GP_HEAT) = 0.35f;
    g(GP_SPACE) = 0.3f;
    g(GP_MEMORY) = 0.5f;
    for (int i = 0; i < kNumParams; ++i) { base_[i] = value_[i]; smooth_[i] = value_[i]; homeKept_[i] = value_[i]; }
}

void Engine::prepare(double sampleRate, const std::string& dataDir) {
    fs_ = sampleRate;
    dataDir_ = dataDir;
    const float fs = (float)fs_;
    setDefaults();
    for (int id = 0; id < kNumParams; ++id) {
        // knobs move in clicks and are followed closely; hands are followed at the pace they move
        double tau = paramIsEncoder(id) ? 0.008 : 0.15;
        slew_[id] = 1.0f - (float)std::exp(-32.0 / (tau * fs_));
        glideOff_[id] = 0.0f;
        seen_[id] = false;
        lastAbsTime_[id] = 0.0;
    }
    int n = (int)std::lround(kTapeSeconds * fs_);
    for (int v = 0; v < kVoices; ++v) {
        Voice& V = voices_[v];
        const VoiceDef& d = voiceDef(v);
        V.strip.prepare(fs_, 0x9E3779B9u * (uint32_t)(v + 1));
        TapeData* blank = makeBlankTape(n, 120.0f);
        allTapes_.push_back(blank);
        V.strip.setTape(blank);
        homeTape_[v] = blank;
        V.echo.prepare(fs_, 8.6, d.echoHP);
        V.dsp.prepare(fs_, v);
        ref_[v].prepare(fs_, v);
        ref_[v].setMeasuring(true);
        V.lpg.prepare(fs_);
        V.lev.prepare(fs_);
        V.qn = 0;
        V.pressDec = std::exp(-1.0f / (0.05f * fs));
    }
    space_.prepare(fs_);
    rumble_.prepare(fs_);
    master_.prepare(fs_);
    master_.setTrim(2.0f);   // about -13.5 LUFS for the default world, peaks at -1 dBFS
    duckAtk_ = 1.0f - std::exp(-1.0f / (0.0015f * fs));
    sympLp_.setCutoff(2500.0f, fs);
    sympHp_.setCutoff(120.0f, fs);
    monitorHp_.setCutoff(25.0f, fs);
    for (auto& c : caps_) {
        c.raw.assign((size_t)(kMaxTakeSeconds * fs_) + 16, 0.0f);
        c.events.assign(kMaxRecordEvents, RecordEvent{0.0, 0.0f});
        c.len = 0; c.nEvents = 0; c.busy = false;
    }
    clock_ = 0; schedTick_ = 0; schedTime_ = 0.0;
    started_ = false;
    bpm_ = bpmTarget_ = 120.0f;
    tickPeriod_ = schedPeriod_ = fs_ * 60.0 / 120.0 / 4.0;
    ctlCount_ = 0;
    updateControlRate();
    for (auto& V : voices_) V.echo.snapDelay();
    if (!running_.load()) {
        running_.store(true);
        worker_ = std::thread([this] { workerLoop(); });
    }
}

// ----------------------------------------------------------------------------
// Tapes and worlds on disk
// ----------------------------------------------------------------------------
void Engine::setTapeFromAudio(int voice, const float* mono, size_t frames, double fileRate, float bpmRecorded) {
    TapeData* t = tapeFromAudio(mono, frames, fileRate, fs_, bpmRecorded > 0.0f ? bpmRecorded : bpm_);
    levelTape(voice, t);
    allTapes_.push_back(t);
    voices_[voice].strip.setTape(t);
    homeTape_[voice] = t;
}

bool Engine::loadTapeNow(int voice, const float* mono, size_t frames, double fileRate, float bpmRecorded) {
    if (voice < 0 || voice >= kVoices || mono == nullptr || frames < 8) return false;
    TapeData* t = tapeFromAudio(mono, frames, fileRate, fs_, bpmRecorded > 0.0f ? bpmRecorded : bpm_);
    {
        std::lock_guard<std::mutex> g(offline_);
        levelTape(voice, t);
        allTapes_.push_back(t);
    }
    return loads_.push({voice, t});
}

bool Engine::copyTape(int voice, std::vector<float>& mono) const {
    if (voice < 0 || voice >= kVoices) return false;
    const TapeData* t = voices_[voice].nextTape ? voices_[voice].nextTape : voices_[voice].strip.tape();
    if (t == nullptr || t->n < 8) return false;
    mono.assign(t->sig.begin(), t->sig.begin() + std::min((size_t)t->n, t->sig.size()));
    for (auto& x : mono) x *= t->gain;
    return true;
}

bool Engine::loadReel(const std::string& dir) {
    bool any = false;
    for (int v = 0; v < kVoices; ++v) {
        std::string name = voiceDef(v).name;
        for (auto& c : name) c = (char)std::tolower((unsigned char)c);
        WavData w;
        if (!readWav(dir + "/" + name + ".wav", w) || w.frames() < 8) continue;
        std::vector<float> mono(w.frames());
        for (size_t i = 0; i < mono.size(); ++i) { float a = 0; for (int c = 0; c < w.channels; ++c) a += w.samples[i * (size_t)w.channels + (size_t)c]; mono[i] = a / (float)w.channels; }
        setTapeFromAudio(v, mono.data(), mono.size(), (double)w.sampleRate, 120.0f);   // reels are cut at 120
        any = true;
    }
    return any;
}

bool Engine::saveSession() {
    if (dataDir_.empty()) return false;
    std::error_code ec;
    std::filesystem::create_directories(dataDir_, ec);
    Place p;
    p.used = true;
    for (int i = 0; i < kNumParams; ++i) p.kept[i] = value_[i];
    for (int v = 0; v < kVoices; ++v) p.tape[v] = voices_[v].nextTape ? voices_[v].nextTape : voices_[v].strip.tape();
    for (int v = 0; v < kVoices; ++v) p.body[v] = (uint8_t)voices_[v].dsp.body();
    bool ok = writePlaceFiles(dataDir_ + "/session", p, fs_);
    for (int i = 0; i < kPlaces; ++i)
        if (places_[i].used) ok = writePlaceFiles(dataDir_ + "/place_" + std::to_string(i), places_[i], fs_) && ok;
    return ok;
}

bool Engine::loadSession() {
    if (dataDir_.empty()) return false;
    int n = (int)std::lround(kTapeSeconds * fs_);
    // Tapes that hold the same sound are one tape. Each kept world and the session are files of their own, so a
    // strip nobody has recorded on since comes back from disk once for each of them. Unless those are made one
    // again, every strip looks like a new take after a restart: to BACK, and to the trail.
    std::vector<const TapeData*> known[kVoices];
    for (int v = 0; v < kVoices; ++v) if (homeTape_[v]) known[v].push_back(homeTape_[v]);
    auto one = [&](int v, const TapeData* t) -> const TapeData* {
        for (const TapeData* k : known[v]) {
            if (k->n != t->n || k->sig.size() != t->sig.size()) continue;
            if (std::memcmp(k->sig.data(), t->sig.data(), t->sig.size() * sizeof(float)) != 0) continue;
            for (auto& file : savedTapes()) if (file.second == t) file.second = k;   // (that file already holds this sound)
            return k;
        }
        levelTape(v, const_cast<TapeData*>(t));
        known[v].push_back(t);
        return t;
    };
    for (int i = 0; i < kPlaces; ++i) {
        Place p;
        for (int k = 0; k < kNumParams; ++k) p.kept[k] = homeKept_[k];
        if (readPlaceFiles(dataDir_ + "/place_" + std::to_string(i), p, fs_, n, allTapes_)) {
            for (int v = 0; v < kVoices; ++v) p.tape[v] = p.tape[v] ? one(v, p.tape[v]) : homeTape_[v];
            places_[i] = p;
        }
    }
    Place s;
    for (int k = 0; k < kNumParams; ++k) s.kept[k] = value_[k];
    if (!readPlaceFiles(dataDir_ + "/session", s, fs_, n, allTapes_)) return false;
    for (int id = 0; id < kNumParams; ++id) {
        if (!isKept(id)) continue;      // faders and pots are wherever the hands left them
        value_[id] = base_[id] = smooth_[id] = homeKept_[id] = s.kept[id];
    }
    for (int v = 0; v < kVoices; ++v) if (s.tape[v]) {
        const TapeData* t = one(v, s.tape[v]);
        voices_[v].strip.setTape(t);
        homeTape_[v] = t;
    }
    for (int v = 0; v < kVoices; ++v) voices_[v].dsp.setBody(s.body[v]);
    // The trail is where it was. TRAIL's pot is a hand, and until it is felt the world it last chose stands under
    // the session. What the session holds beyond that world is wander, exactly as it was when Canyon stopped:
    // BACK drops it, the trail carries it, and nothing is lost by a pot being read where it stands.
    {
        const int tr = globalParamId(GP_TRAIL);
        trailU_ = value_[tr] = smooth_[tr] = s.kept[tr];
        int lo = -1, hi = -1;
        float mix = 0.0f, pos = 0.0f;
        if (trailAt(trailU_, lo, hi, mix, pos)) {
            trailLo_ = lo; trailHi_ = hi; trailSide_ = mix < 0.5f ? 0 : 1;
            const Place& A = places_[lo];
            const Place& B = places_[hi];
            const Place& T = trailSide_ ? B : A;
            for (int id = 0; id < kNumParams; ++id) {
                if (!isKept(id)) continue;
                base_[id] = paramIsStepped(id) ? T.kept[id] : A.kept[id] + (B.kept[id] - A.kept[id]) * mix;
            }
            for (int v = 0; v < kVoices; ++v) { baseTape_[v] = T.tape[v]; baseBody_[v] = T.body[v]; }
        }
    }
    updateControlRate();
    for (auto& V : voices_) V.echo.snapDelay();
    return true;
}

// ----------------------------------------------------------------------------
// Worker thread: everything that allocates or touches the disk
// ----------------------------------------------------------------------------
void Engine::runPrint(PrintJob job) {
    if (job.chain && lastPrinted_[job.voice]) job.old = lastPrinted_[job.voice];
    PrintResult r = printTape(job);
    {
        std::lock_guard<std::mutex> g(offline_);
        if (r.wroteAnything) levelTape(job.voice, r.tape);
        allTapes_.push_back(r.tape);
    }
    lastPrinted_[job.voice] = r.tape;
    results_.push({r, job.cap});
}

void Engine::workerLoop() {
    while (running_.load()) {
        Job j;
        bool did = false;
        while (jobs_.pop(j)) {
            did = true;
            if (j.kind == Job::Print) runPrint(j.print);
            else if (j.kind == Job::Persist && !dataDir_.empty()) {
                std::error_code ec;
                std::filesystem::create_directories(dataDir_, ec);
                writePlaceFiles(dataDir_ + (j.place < 0 ? std::string("/session") : "/place_" + std::to_string(j.place)), j.placeCopy, fs_);
            }
        }
        if (!did) std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }
}

// Any sound, through any body, at its voice's level. A click put through a
// string and a drone put through a hi-hat excite them very differently, so the
// take is played once, offline, through a copy of its own voice, and the tape
// is given whatever gain puts the result where that voice sits in the mix.
void Engine::levelTape(int voice, TapeData* t) {
    const VoiceDef& d = voiceDef(voice);
    VoiceDsp& dsp = ref_[voice];
    dsp.reset();
    VoiceTune tu;
    tu.sub = 48.0f;
    tu.chord = &bareFifths();
    tu.t60 = d.t60Min * std::pow(d.t60Max / d.t60Min, d.defRing);
    dsp.strike(tu, 0);
    const int n = t->n;
    int start = t->onsets.empty() ? 0 : t->onsets[0];
    float rate = 1.0f;
    for (const auto& sp : t->spans) if (start >= sp.x0 && start < sp.x1) rate = sp.rate;
    const int len = (int)(1.0 * fs_), tail = (int)(0.4 * fs_), win = (int)(0.3 * fs_);
    // loudness as an ear has it: the K weighting of BS.1770 (a shelf up from 1.7 kHz, and the lows rolled away)
    Biquad kShelf, kHp;
    {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        const double K = std::tan(kPi * f0 / fs_), Vh = std::pow(10.0, G / 20.0), Vb = std::pow(Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        kShelf.setRaw((Vh + Vb * K / Q + K * K) / a0, 2.0 * (K * K - Vh) / a0, (Vh - Vb * K / Q + K * K) / a0, 1.0, 2.0 * (K * K - 1.0) / a0, (1.0 - K / Q + K * K) / a0);
        const double f1 = 38.13547087602444, Q1 = 0.5003270373238773, K1 = std::tan(kPi * f1 / fs_), a1 = 1.0 + K1 / Q1 + K1 * K1;
        kHp.setRaw(1.0 / a1, -2.0 / a1, 1.0 / a1, 1.0, 2.0 * (K1 * K1 - 1.0) / a1, (1.0 - K1 / Q1 + K1 * K1) / a1);
    }
    std::vector<float> sq((size_t)(len + tail));
    float peak = 0.0f;
    double pos = (double)start;
    for (int i = 0; i < len + tail; ++i) {
        float x = 0.0f;
        if (i < len && pos < (double)(n - 2)) {
            const int k = (int)pos;
            const float f = (float)(pos - (double)k);
            x = t->sig[(size_t)k] + (t->sig[(size_t)k + 1] - t->sig[(size_t)k]) * f;
            pos += (double)rate;
        }
        float L, R;
        dsp.process(x, 0.0f, L, R);
        peak = std::max(peak, std::max(std::fabs(L), std::fabs(R)));
        const float m = kHp.process(kShelf.process(0.5f * (L + R)));
        sq[(size_t)i] = m * m;
    }
    double acc = 0.0, best = 0.0;
    for (int i = 0; i < len + tail; ++i) {
        acc += (double)sq[(size_t)i];
        if (i >= win) acc -= (double)sq[(size_t)(i - win)];
        best = std::max(best, acc);
    }
    const float loud = (float)std::sqrt(best / (double)win);
    const float level = std::max(peak / d.tgtPeak, loud / d.tgtRms);
    // +24 dB at most: past that the take is silence, and the body sings on the hiss instead
    t->gain = level > 1e-9f ? clampf(1.0f / level, 0.1f, 15.85f) : 15.85f;
    if (std::getenv("CANYON_DEBUG")) std::fprintf(stderr, "level %-6s peak %.4f loud %.4f -> gain %.2f (%s decides)\n", d.name, (double)peak, (double)loud, (double)t->gain, peak / d.tgtPeak > loud / d.tgtRms ? "peak" : "loudness");
}

void Engine::drainResults() {
    Result res;
    while (results_.pop(res)) {
        const PrintResult& r = res.r;
        Voice& V = voices_[r.voice];
        if (V.printsPending > 0) --V.printsPending;
        if (r.wroteAnything) {
            V.strip.setTape(r.tape);
            V.nextTape = nullptr;
            undoValid_ = false;
            note(Note::Printed, r.voice, r.seconds, r.bandwidthHz, r.coverage);
            snapshot();     // a take is on disk as soon as it exists
        } else {
            note(Note::NothingWritten, r.voice);
        }
        if (res.cap) res.cap->busy.store(false);
    }
    // tapes laid on from files while it plays: taken as a take is
    Loaded ld;
    while (loads_.pop(ld)) {
        Voice& V = voices_[ld.voice];
        if (rec_.st != Rec::Idle && rec_.voice == ld.voice) V.nextTape = ld.tape;     // (in record: it waits for the take to end)
        else { V.strip.setTape(ld.tape); V.nextTape = nullptr; }
        homeTape_[ld.voice] = ld.tape;
        snapshot();
    }
}

void Engine::snapshot() {
    if (dataDir_.empty() || synchronous_) return;
    Job j;
    j.kind = Job::Persist;
    j.place = -1;
    j.placeCopy.used = true;
    for (int i = 0; i < kNumParams; ++i) j.placeCopy.kept[i] = value_[i];
    for (int v = 0; v < kVoices; ++v) j.placeCopy.tape[v] = voices_[v].nextTape ? voices_[v].nextTape : voices_[v].strip.tape();
    jobs_.push(j);
}

// ----------------------------------------------------------------------------
// Controls
// ----------------------------------------------------------------------------
void Engine::drainControls() {
    ControlEvent e;
    while (ctl_.pop(e)) {
        switch (e.type) {
            case ControlEvent::Abs: applyAbs(e.id, e.value, e.time); break;
            case ControlEvent::EncTicks: applyTicks(e.id, e.value); break;
            case ControlEvent::EncPush: applyPush(e.id, e.down != 0); break;
            case ControlEvent::Btn: applyButton(e.id, e.down != 0); break;
            case ControlEvent::SessionRec: sessionRec_ = e.down != 0; sessionRecStart_ = clock_; break;
            case ControlEvent::ClockTick: case ControlEvent::ClockStart: case ControlEvent::ClockStop: case ControlEvent::ClockContinue:
                clockIn(e); break;
            case ControlEvent::Set:
                if (e.id >= 0 && e.id < kNumParams) {
                    if (paramIsStepped(e.id)) setStepped(e.id, (int)std::lround(e.value));
                    else if (paramIsEncoder(e.id)) value_[e.id] = clampf(e.value, 0.0f, 1.0f);
                    else applyAbs(e.id, e.value, e.time);
                }
                break;
            case ControlEvent::Audition:
                if (e.id >= 0 && e.id < kVoices) fire(e.id, Event{0.0, 0.9f, Event::Strike, 3});
                break;
            case ControlEvent::Snapshot: snapshot(); break;
            case ControlEvent::Body:
                if (e.id >= 0 && e.id < kVoices) { voices_[e.id].dsp.setBody((int)e.value); note(Note::BodyChosen, e.id, e.value); }
                break;
        }
    }
}

void Engine::applyAbs(int id, float v, double time) {
    if (id < 0 || id >= kNumParams) return;
    v = clampf(v, 0.0f, 1.0f);
    if (id < kVoices * VP_COUNT && (id % VP_COUNT) == VP_TAPE) { faderMoved(id / VP_COUNT, v, time); return; }
    if (!seen_[id]) {
        // The instrument could not know where this control was left. Close the
        // gap over about a beat instead of jumping.
        seen_[id] = true;
        glideOff_[id] = smooth_[id] - v;
    } else if (time > lastAbsTime_[id]) {
        // Follow at the pace of the hand: a slam is followed at once, a slow
        // push glides between the steps of the fader so a long build never zippers.
        // (The time since the last message is the pace only while the hand is
        // moving: the first message after a rest says nothing of it, and is
        // followed as closely as a fast hand. Until 0.8 that first step of a
        // move was followed over 150 ms, the length of a rest.)
        double steps = std::max(1.0, (double)std::fabs(v - value_[id]) * 127.0);
        double gap = std::min(time - lastAbsTime_[id], 0.045);
        double tau = clampd(1.5 * gap / steps, 0.004, 0.06);
        slew_[id] = 1.0f - (float)std::exp(-32.0 / (tau * fs_));
    }
    lastAbsTime_[id] = time;
    value_[id] = v;
    if (id == globalParamId(GP_TRAIL) && worlds_) {
        trailU_ = v;
        if (keepDown_) keepTrailMoved_ = true;   // KEEP is held: the world stands still while you choose where it goes
        else applyTrail(v, false);
    }
}

void Engine::applyTicks(int id, float ticks) {
    if (id < 0 || id >= kNumParams || ticks == 0.0f) return;
    if (holdId_ == id) holdTurned_ = true;   // turned while held down: that was not a hold
    if (isKept(id)) undoValid_ = false;
    int steps = 0;
    if (paramIsStepped(id, &steps)) {
        // One message, one step, however hard the knob was spun: a ladder you
        // cannot see must never skip a rung. The pulse is the exception.
        const bool pulse = id == globalParamId(GP_PULSE);
        if (pulse && slaved_) return;     // following another machine's clock: the tempo is not this knob's to set
        setStepped(id, steppedIndex(id) + (pulse ? (int)std::lround(ticks) : (ticks > 0.0f ? 1 : -1)));
        return;
    }
    // (a part of a click is a turn too: Canyon's own Grid profiles weigh each detent by the speed of the hand)
    value_[id] = clampf(value_[id] + ticks / 127.0f, 0.0f, 1.0f);
}

void Engine::applyPush(int id, bool down) {
    if (id < 0 || id >= kNumParams) return;
    if (id < kVoices * VP_COUNT) {
        const int v = id / VP_COUNT, p = id % VP_COUNT;
        if (p == VP_WHEN) {
            if (down) {
                // A short press only ever takes a strip out of record. Putting one in takes a hold.
                if (rec_.st != Rec::Idle && rec_.voice == v) { disarm(); holdId_ = -1; }
                else { holdId_ = id; holdStart_ = clock_; holdTurned_ = false; }
            } else if (holdId_ == id) {
                holdId_ = -1;
            }
        } else if (down && p == VP_TIME) {
            value_[id] = timeNearestSpotParam(value_[id]);   // fall into the nearest clean ratio
            undoValid_ = false;
        } else if (down && p == VP_RING) {
            // the next body: its own, bell, string, metal, wood, the tape alone, and round again
            Voice& V = voices_[v];
            const int b = (V.dsp.body() + 1) % kBodyAlts;
            V.dsp.setBody(b);
            note(Note::BodyChosen, v, (float)b);
        } else if (down && p == VP_PRESENCE) {
            // Stop striking; what is already in the loops rings out. Again: back on its next strike.
            Voice& V = voices_[v];
            V.muted = !V.muted;
            if (V.muted) { V.qn = 0; V.strip.release(); }
            note(V.muted ? Note::Muted : Note::Unmuted, v);
        }
        return;
    }
    // ROOT and SHADE: a hold (not a press, which a turning hand can make by accident) goes home.
    // PULSE: a hold starts recording the session, and a hold stops it.
    const int g = id - kVoices * VP_COUNT;
    if (g != GP_ROOT && g != GP_SHADE && g != GP_PULSE) return;
    if (down) { holdId_ = id; holdStart_ = clock_; holdTurned_ = false; }
    else if (holdId_ == id) holdId_ = -1;
}

void Engine::applyButton(int btn, bool down) {
    switch (btn) {
        case BTN_STRIKE:
            if (!down) break;
            if (!started_ || chokeHeld_ || extHold_) {
                // The first strike starts time. A strike out of a held choke
                // restarts it: the one is exactly where the finger landed.
                const bool first = !started_;
                if (slaved_) {
                    // Following another machine's clock, the one goes on that clock: on its own sixteenth nearest
                    // the finger if it has said where its bar began, else on its tick nearest the finger.
                    const double tickNow = (double)extN_ + ((double)clock_ + comp_ - extT_) / extP_;
                    extOff_ = extGrid_ ? extBase_ + 6 * (long long)std::llround((tickNow - (double)extBase_) / 6.0) : (long long)std::llround(tickNow);
                }
                extHold_ = false;
                restartTime();
                if (chokeHeld_) {
                    chokeHeld_ = false;
                    chokeTarget_ = 1.0f;
                    chokeGain_ = 1.0f;
                    for (auto& V : voices_) V.echo.restoreRegen();
                }
                note(first ? Note::Started : Note::Struck);
            } else {
                // Otherwise the grid never moves: the nearest beat is renamed the one.
                const double pos = (double)schedTick_ - (schedTime_ - (double)clock_) / schedPeriod_;
                const long long b = 4 * (long long)std::llround(pos / 4.0);
                const long long cyc = cycleTicks_;
                const long long was = schedTick_;
                schedTick_ = (((schedTick_ - b) % cyc) + cyc) % cyc;
                extOff_ += 6 * (was - schedTick_);   // (the same moments, under their new names)
                tensionE_ = 0.0f;   // whatever was being held is let go here
                note(Note::Struck);
            }
            break;
        case BTN_CHOKE:
            if (down) {
                chokeHeld_ = true;
                chokeTarget_ = 0.0f;
                for (auto& V : voices_) V.echo.killRegen();
            } else if (chokeHeld_) {
                chokeHeld_ = false;
                chokeTarget_ = 1.0f;
                for (auto& V : voices_) V.echo.restoreRegen();
            }
            break;
        case BTN_BACK:
            if (!worlds_) {
                // FALL: the chord walks down the scale. With RISE already down: home.
                fallDown_ = down;
                if (down) { if (riseDown_) { degree_ = 0; note(Note::Chord, 0, (float)scale()); } else walk(-1); }
                break;
            }
            if (down) back();
            break;
        case BTN_KEEP:
            if (!worlds_) {
                // RISE: the chord walks up the scale. With FALL already down: home.
                riseDown_ = down;
                if (down) { if (fallDown_) { degree_ = 0; note(Note::Chord, 0, (float)scale()); } else walk(+1); }
                break;
            }
            if (down) {
                keepDown_ = true; keepReady_ = false; keepTrailMoved_ = false; keepStart_ = clock_;
            } else if (keepDown_) {
                keepDown_ = false;
                if (keepReady_) keep();
                else if (keepTrailMoved_) applyTrail(trailU_, false);   // let go early: nothing kept, the trail catches up
            }
            break;
        default: break;
    }
}

// ----------------------------------------------------------------------------
// The tape fader: cue, scrub, record
// ----------------------------------------------------------------------------
float Engine::glide(const Voice& V) const {
    double x = ((double)clock_ - V.fStart) / V.fDur;
    if (x >= 1.0) return V.fTo;
    if (x <= 0.0) return V.fFrom;
    return V.fFrom + (V.fTo - V.fFrom) * (float)x;
}

void Engine::faderMoved(int v, float raw, double time) {
    Voice& V = voices_[v];
    const float pos = stripPos(raw);
    const float prev = V.faderPos;
    const bool known = V.faderSeen;
    value_[voiceParamId(v, VP_TAPE)] = raw;
    V.faderPos = pos;
    V.faderSeen = true;
    const double gap = (V.fLast >= 0.0 && time > V.fLast) ? time - V.fLast : 0.03;
    V.fLast = time;

    if (rec_.st != Rec::Idle && rec_.voice == v) { recMove(v, prev, pos, known); return; }

    if (!known) {
        // first sight of this fader: the head is simply there, without a sound
        V.fFrom = V.fTo = pos;
        V.fStart = (double)clock_; V.fDur = 1.0;
        V.strip.snapCue(pos);
        return;
    }
    if (V.pickup) {
        // After a take the strip plays from the start of the take. The fader
        // does nothing until the hand brings it there, as you would rewind.
        const bool reached = std::fabs(pos - V.pickupAt) <= 0.025f || (prev - V.pickupAt) * (pos - V.pickupAt) <= 0.0f;
        if (!reached) return;
        V.pickup = false;
        V.fFrom = V.fTo = V.pickupAt;
        V.fStart = (double)clock_ - 1.0; V.fDur = 1.0;
    }
    // Messages arrive in steps. Glide between them at the pace of the hand,
    // so a slow push is a slow push and not a staircase.
    V.fFrom = glide(V);
    V.fTo = pos;
    V.fStart = (double)clock_;
    // (a glide as long as the gap while the hand moves; after a rest, the
    // first step is taken at once: the head is where the fader is)
    V.fDur = (gap > 0.025 ? 0.002 : clampd(gap, 0.002, 0.025)) * fs_;
}

// The fader of the armed strip. Along the take's direction the tape rolls and
// records; against it the lifters are up and it rewinds in silence.
void Engine::recMove(int v, float prev, float pos, bool known) {
    Voice& V = voices_[v];
    rec_.lastMove = clock_;
    if (!known) { V.strip.snapCue(pos); return; }
    if (rec_.st == Rec::Rolling) {
        const float along = (float)rec_.dir * (pos - rec_.edge);
        if (along >= -0.03f) {
            Capture* c = rec_.cap;
            if (c->nEvents < (int)c->events.size()) c->events[(size_t)c->nEvents++] = {(double)(clock_ - rec_.start) / fs_, pos};
            if (along > 0.0f) rec_.edge = pos;
            rec_.endReached = rec_.dir > 0 ? pos >= 0.995f : pos <= 0.005f;
            return;
        }
        finishPass();   // the hand has turned back: that pass is over, and this is the rewind
    }
    const float d = pos - prev;
    if (rec_.dir == 0) {
        // nothing recorded yet: up rolls forward; down from the very top lays it backwards
        if (d > 0.0f) { rec_.dir = +1; startPass(v, +1, prev, pos); return; }
        if (d < 0.0f && prev >= 0.995f) { rec_.dir = -1; startPass(v, -1, prev, pos); return; }
    } else if ((float)rec_.dir * d > 0.0f) {
        startPass(v, rec_.dir, prev, pos);
        return;
    }
    V.strip.snapCue(pos);
    rec_.moved = true;
}

Capture* Engine::freeCapture() {
    for (auto& c : caps_) if (!c.busy.load()) return &c;
    return nullptr;
}

void Engine::arm(int v) {
    if (rec_.st != Rec::Idle) disarm();
    Voice& V = voices_[v];
    V.strip.release();   // tape off the play head
    V.qn = 0;            // this voice is not struck again until the strip is out of record: that silence is the tell
    V.pickup = false;
    rec_ = Rec{};
    rec_.voice = v;
    rec_.st = Rec::Armed;
    rec_.armedAt = rec_.lastMove = clock_;
    note(Note::Armed, v);
}

void Engine::startPass(int v, int dir, float from, float pos) {
    Capture* c = freeCapture();
    if (!c) { note(Note::Busy, v); return; }
    c->busy.store(true);
    c->len = 0;
    c->events[0] = {0.0, from};
    c->events[1] = {1e-4, pos};
    c->nEvents = 2;
    rec_.cap = c;
    rec_.st = Rec::Rolling;
    rec_.from = from;
    rec_.edge = pos;
    rec_.start = clock_;
    rec_.endReached = dir > 0 ? pos >= 0.995f : pos <= 0.005f;
    rec_.moved = true;
    note(Note::Rolling, v, (float)dir);
}

void Engine::finishPass() {
    if (rec_.st != Rec::Rolling) return;
    const int v = rec_.voice;
    Voice& V = voices_[v];
    Capture* c = rec_.cap;
    const float lo = std::min(rec_.from, rec_.edge), hi = std::max(rec_.from, rec_.edge);
    if (c->nEvents >= 3 && c->len > 64 && hi - lo > 0.012f) {
        PrintJob job;
        job.voice = v;
        job.old = V.nextTape ? V.nextTape : V.strip.tape();
        job.cap = c;
        job.fs = fs_;
        job.bpm = bpm_;
        job.keepOld = rec_.passes > 0 ? 0.85f : 0.0f;   // the first pass replaces; passes after it layer
        job.dir = rec_.dir;
        job.chain = V.printsPending > 0;
        ++V.printsPending;
        ++rec_.passes;
        rec_.takeLo = std::min(rec_.takeLo, lo);
        note(Note::PassEnded, v, (float)((double)c->len / fs_));
        if (synchronous_) runPrint(job);
        else { Job j; j.kind = Job::Print; j.print = job; if (!jobs_.push(j)) { c->busy.store(false); --V.printsPending; } }
    } else {
        c->busy.store(false);
        note(Note::NothingWritten, v);
    }
    rec_.st = Rec::Armed;
    rec_.cap = nullptr;
}

void Engine::disarm() {
    if (rec_.st == Rec::Idle) return;
    if (rec_.st == Rec::Rolling) finishPass();
    const int v = rec_.voice;
    Voice& V = voices_[v];
    // The head goes to the start of what was just recorded, wherever the fader is.
    const float at = rec_.passes > 0 ? rec_.takeLo : V.faderPos;
    V.strip.snapCue(at);
    V.fFrom = V.fTo = at;
    V.fStart = (double)clock_ - 1.0; V.fDur = 1.0;
    V.pickup = V.faderSeen && std::fabs(V.faderPos - at) > 0.02f;
    V.pickupAt = at;
    note(Note::Disarmed, v, (float)rec_.passes);
    rec_ = Rec{};
}

// ----------------------------------------------------------------------------
// The trail: kept worlds along one pot
// ----------------------------------------------------------------------------
// Which kept places lie either side of a TRAIL position, and how far between
// them it is. False when nothing has been kept.
// The chord walks to the next degree of the scale it can stand on. What is ringing is retuned where it rings, as
// a turn of ROOT retunes it: the next strike is in the new chord and so are the tails of the last.
void Engine::walk(int dir) {
    degree_ = walkFrom(scaleAt(scale()), degree_, dir);
    note(Note::Chord, degree_, (float)scale());
}

bool Engine::trailAt(float u, int& lo, int& hi, float& mix, float& pos) const {
    if (!worlds_) return false;
    bool any = false;
    for (const auto& p : places_) any = any || p.used;
    lo = hi = -1; mix = 0.0f; pos = 0.0f;
    if (!any) return false;
    float x = clampf(u, 0.0f, 1.0f) * (float)(kPlaces - 1);
    int i0 = std::min((int)x, kPlaces - 2);
    float f = x - (float)i0;
    const float w = 0.28f;   // each place is a wide, flat spot on the pot
    float t = f < w ? 0.0f : (f > 1.0f - w ? 1.0f : (f - w) / (1.0f - 2.0f * w));
    pos = (float)i0 + t;
    for (int i = std::min((int)std::floor(pos), kPlaces - 1); i >= 0; --i) if (places_[i].used) { lo = i; break; }
    for (int i = (int)std::floor(pos) + 1; i < kPlaces; ++i) if (places_[i].used) { hi = i; break; }
    if (lo < 0) lo = hi;
    if (hi < 0) hi = lo;
    mix = (hi == lo) ? 0.0f : clampf((pos - (float)lo) / (float)(hi - lo), 0.0f, 1.0f);
    return true;
}

void Engine::applyTrail(float u, bool forceTapes) {
    trailU_ = u;
    int lo = -1, hi = -1;
    float mix = 0.0f, pos = 0.0f;
    if (!trailAt(u, lo, hi, mix, pos)) return;
    // which side the tapes and the stepped knobs come from, with a dead band so a pot resting
    // near a midpoint cannot flip them back and forth
    if (lo != trailLo_ || hi != trailHi_) { trailLo_ = lo; trailHi_ = hi; trailSide_ = mix < 0.5f ? 0 : 1; }
    else if (mix > 0.6f) trailSide_ = 1;
    else if (mix < 0.4f) trailSide_ = 0;
    const Place& A = places_[lo];
    const Place& B = places_[hi];
    const Place& T = trailSide_ ? B : A;
    for (int id = 0; id < kNumParams; ++id) {
        if (!isKept(id)) continue;
        int steps = 0;
        if (paramIsStepped(id, &steps)) {
            float nb = T.kept[id];
            if (nb != base_[id]) value_[id] = nb;
            base_[id] = nb;
        } else {
            // whatever the knobs have wandered rides along as an offset, until BACK
            float nb = A.kept[id] + (B.kept[id] - A.kept[id]) * mix;
            value_[id] = clampf(value_[id] + (nb - base_[id]), 0.0f, 1.0f);
            base_[id] = nb;
        }
    }
    for (int v = 0; v < kVoices; ++v) {
        const TapeData* want = T.tape[v];
        if (!want) continue;
        // As with a stepped knob: the strip follows only when the trail itself asks for another tape here. A take
        // made since the trail is wander, and rides along (a pot that flickers by a step must never cost a take).
        const bool asks = forceTapes || want != baseTape_[v];
        baseTape_[v] = want;
        if (!asks) continue;
        if (rec_.st != Rec::Idle && rec_.voice == v) continue;
        voices_[v].nextTape = want == voices_[v].strip.tape() ? nullptr : want;   // on that voice's next strike
    }
    // the bodies as a stepped knob: changed only when the trail itself asks for another here
    for (int v = 0; v < kVoices; ++v) {
        const uint8_t want = T.body[v];
        if (want != baseBody_[v] || forceTapes) voices_[v].dsp.setBody(want);
        baseBody_[v] = want;
    }
    undoValid_ = false;
    worldVersion_.fetch_add(1, std::memory_order_relaxed);
}

void Engine::keep() {
    int idx = std::clamp((int)std::lround(trailU_ * (float)(kPlaces - 1)), 0, kPlaces - 1);
    Place& p = places_[idx];
    p.used = true;
    for (int id = 0; id < kNumParams; ++id) { p.kept[id] = value_[id]; if (isKept(id)) base_[id] = value_[id]; }
    for (int v = 0; v < kVoices; ++v) { p.tape[v] = voices_[v].nextTape ? voices_[v].nextTape : voices_[v].strip.tape(); baseTape_[v] = p.tape[v]; }
    for (int v = 0; v < kVoices; ++v) { p.body[v] = (uint8_t)voices_[v].dsp.body(); baseBody_[v] = p.body[v]; }
    trailLo_ = trailHi_ = -1;
    undoValid_ = false;
    note(Note::Kept, idx);
    if (!synchronous_ && !dataDir_.empty()) {
        Job j;
        j.kind = Job::Persist;
        j.place = idx;
        j.placeCopy = p;
        jobs_.push(j);
    }
    worldVersion_.fetch_add(1, std::memory_order_relaxed);
}

void Engine::back() {
    if (undoValid_) {
        // a second BACK before anything else moved: the wander comes back
        for (int id = 0; id < kNumParams; ++id) if (isKept(id)) value_[id] = undo_[id];
        for (int v = 0; v < kVoices; ++v) {
            if (rec_.st != Rec::Idle && rec_.voice == v) continue;
            voices_[v].nextTape = undoTape_[v] == voices_[v].strip.tape() ? nullptr : undoTape_[v];
        }
        undoValid_ = false;
        note(Note::BackUndone);
        worldVersion_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    for (int id = 0; id < kNumParams; ++id) undo_[id] = value_[id];
    for (int v = 0; v < kVoices; ++v) undoTape_[v] = voices_[v].nextTape ? voices_[v].nextTape : voices_[v].strip.tape();
    for (int id = 0; id < kNumParams; ++id) if (isKept(id)) value_[id] = base_[id];
    bool any = false;
    for (const auto& p : places_) any = any || p.used;
    if (any) applyTrail(trailU_, true);
    else for (int v = 0; v < kVoices; ++v) {
        if (rec_.st != Rec::Idle && rec_.voice == v) continue;
        voices_[v].nextTape = homeTape_[v] == voices_[v].strip.tape() ? nullptr : homeTape_[v];
    }
    undoValid_ = true;
    note(Note::Back);
    worldVersion_.fetch_add(1, std::memory_order_relaxed);
}

// ----------------------------------------------------------------------------
// Time: starting it, and following another machine's
// ----------------------------------------------------------------------------
// Time starts, or starts again: the next sixteenth is the one. Any clock Canyon is sending says so too.
void Engine::restartTime() {
    const bool was = started_;
    started_ = true;
    schedTick_ = 0;
    schedTime_ = (double)clock_;
    tensionE_ = 0.0f;
    for (auto& V : voices_) V.qn = 0;
    slave();
    if (clockOut_) {
        ++clockEpoch_;
        if (was) clockQ_.push({ClockMark::Stop, clockEpoch_, (double)clock_});
        clockQ_.push({ClockMark::Start, clockEpoch_, std::max(schedTime_, (double)clock_)});
    }
}

// While following: the sixteenths are where the other machine's ticks say they are. Canyon's sixteenth s is its
// tick 6 s + extOff_; a tick's moment is the loop's belief (extT_, extP_), not the last arrival, which jitters.
void Engine::slave() {
    if (!slaved_) { schedPeriod_ = tickPeriod_; return; }
    schedPeriod_ = 6.0 * extP_;
    if (started_) schedTime_ = extT_ + (double)(6 * schedTick_ + extOff_ - extN_) * extP_ - comp_;
}

void Engine::clockIn(const ControlEvent& e) {
    if (!follow_) return;
    if (e.type == ControlEvent::ClockStart) { extStartPending_ = true; return; }   // the tick after it is the one
    if (e.type == ControlEvent::ClockStop) {
        if (!extHold_) { extHold_ = true; extStopN_ = extN_; note(Note::ClockStop); if (clockOut_) clockQ_.push({ClockMark::Stop, ++clockEpoch_, (double)clock_}); }
        return;
    }
    if (e.type == ControlEvent::ClockContinue) {
        if (extHold_) {
            extHold_ = false;
            extOff_ += extN_ - extStopN_;      // ticks that came while stopped moved nothing
            if (!slaved_) schedTime_ = (double)clock_;   // (its ticks stopped too: carry on from here, and slide onto them as they come)
            slave();
            note(Note::ClockContinue);
            if (clockOut_) clockQ_.push({ClockMark::Continue, ++clockEpoch_, (double)clock_});
        }
        return;
    }
    // a tick
    const double m = e.time;
    const double gap = m - extRaw_;
    extRaw_ = m;
    extLastAt_ = clock_;
    ++extN_;
    if (extSeen_ == 0 || gap <= 0.0 || gap > 0.5 * fs_) {
        // the first, or the first after a silence: nothing to measure it against yet
        extSeen_ = 1;
        extT_ = m;
        if (!(extP_ > 0.0)) extP_ = tickPeriod_ / 6.0;
    } else {
        // An expanding-memory filter that settles into a fixed one: the first few ticks are believed outright
        // (the second gives the period exactly), later ones only nudge, so arrival jitter is averaged away.
        const int k = extSeen_++;
        const double a = std::max(0.10, 2.0 * (2.0 * k + 1.0) / ((k + 1.0) * (k + 2.0)));
        const double b = std::max(0.004, 6.0 / ((k + 1.0) * (k + 2.0)));
        const double pred = extT_ + extP_;
        const double err = m - pred;
        extT_ = pred + a * err;
        extP_ = clampd(extP_ + b * err, fs_ * 60.0 / (24.0 * 400.0), fs_ * 60.0 / (24.0 * 20.0));
        if (!slaved_ && extSeen_ >= 3) {
            // Locked. If Canyon is already running on its own pulse it slides onto the nearest tick: at most half a
            // tick's move (ten milliseconds at 120), and from there it is the clock's.
            slaved_ = true;
            if (started_) extOff_ = (long long)std::llround((double)extN_ + (schedTime_ + comp_ - extT_) / extP_) - 6 * schedTick_;
            note(Note::ClockFound, -1, (float)(fs_ * 60.0 / (24.0 * extP_)));
        }
    }
    if (extStartPending_) {
        // the other machine's Start: this tick is its one, and Canyon's
        extStartPending_ = false;
        extHold_ = false;
        extGrid_ = true;
        extBase_ = extOff_ = extN_;
        extT_ = m;
        slaved_ = true;                // (a Start is obeyed even before the tempo is known well: the next tick gives it)
        restartTime();
        note(Note::ClockStart);
    }
    slave();
}

// ----------------------------------------------------------------------------
// Control rate: turn what the controls mean into numbers for the audio
// ----------------------------------------------------------------------------
void Engine::updateControlRate() {

    // held presses
    if (holdId_ >= 0 && !holdTurned_ && clock_ - holdStart_ >= (long long)(kHoldSeconds * fs_)) {
        const int id = holdId_;
        holdId_ = -1;
        if (id < kVoices * VP_COUNT) arm(id / VP_COUNT);
        else if (id == globalParamId(GP_ROOT)) { setStepped(id, kRootHome); undoValid_ = false; }
        else if (id == globalParamId(GP_SHADE)) { setStepped(id, kShadeHome); undoValid_ = false; }
        else if (id == globalParamId(GP_PULSE)) note(Note::SessionAsk);
    }
    if (keepDown_ && !keepReady_ && clock_ - keepStart_ >= (long long)(kHoldSeconds * fs_)) {
        keepReady_ = true;
        note(Note::KeepHold);
    }
    // a strip left in record lets go by itself
    if (rec_.st != Rec::Idle) {
        const long long idle = clock_ - rec_.lastMove;
        if (rec_.st == Rec::Rolling) {
            const Capture* c = rec_.cap;
            if (c->len >= c->raw.size() - 1) { finishPass(); disarm(); }
            else if (rec_.endReached && idle > (long long)(0.12 * fs_)) { finishPass(); disarm(); }   // end of the strip: done
            else if (idle > (long long)(3.0 * fs_)) { finishPass(); disarm(); }
        } else if (rec_.moved ? idle > (long long)(3.0 * fs_) : clock_ - rec_.armedAt > (long long)(15.0 * fs_)) {
            disarm();
        }
    }

    // the capstan: Canyon's own, or another machine's clock that is being followed
    if (follow_) {
        if (slaved_ && clock_ - extLastAt_ > (long long)(0.75 * fs_)) {
            // The ticks have stopped coming. If the other machine said Stop, Canyon stays stopped for it; if it
            // simply went away, Canyon carries on at the tempo it had.
            slaved_ = false;
            extSeen_ = 0;
            note(Note::ClockLost);
        }
        if (slaved_) {
            const float ext = (float)(fs_ * 60.0 / (24.0 * extP_));
            bpmTarget_ = clampf(ext, 30.0f, 300.0f);
            const int at = std::clamp((int)std::lround(ext) - 60, 0, 120);     // PULSE shows it, and holds it if the clock goes
            if (at != steppedIndex(globalParamId(GP_PULSE))) setStepped(globalParamId(GP_PULSE), at);
        }
    }
    if (!slaved_) bpmTarget_ = 60.0f + (float)steppedIndex(globalParamId(GP_PULSE));
    bpm_ += 0.004f * (bpmTarget_ - bpm_);
    tickPeriod_ = fs_ * 60.0 / (double)bpm_ / 4.0;
    slave();
    const double tickSec = tickPeriod_ / fs_;

    // follow the controls: stepped ones jump, knobs are followed closely, hands at their own pace
    const float glideDecay = (float)std::exp(-32.0 / (fs_ * 60.0 / (double)bpm_ / 3.0));
    for (int id = 0; id < kNumParams; ++id) {
        if (paramIsStepped(id)) { smooth_[id] = value_[id]; continue; }
        smooth_[id] += slew_[id] * (value_[id] + glideOff_[id] - smooth_[id]);
        if (glideOff_[id] != 0.0f) {
            glideOff_[id] *= glideDecay;
            if (std::fabs(glideOff_[id]) < 1e-4f) glideOff_[id] = 0.0f;
        }
    }

    cycleTicks_ = 16 * cycleBars(steppedIndex(globalParamId(GP_CYCLE)));
    // Harmony: ROOT is the key, the pot picks the scale on it, the chord stands on a degree of that scale and
    // SHADE fills it in. The pot has seven places; it has to be moved well past the line between two before the
    // scale changes, so a pot left near a line never flutters between two scales.
    {
        const float u = clampf(value_[globalParamId(GP_SCALE)], 0.0f, 1.0f) * (float)(kScaleCount - 1);
        const int was = scaleIdx_;
        if (scaleIdx_ < 0 || std::fabs(u - (float)scaleIdx_) > 0.62f) scaleIdx_ = std::clamp((int)std::lround(u), 0, kScaleCount - 1);
        const Scale& sc = scaleAt(scaleIdx_);
        const int stood = degree_;
        if (!degreeStands(sc, degree_)) degree_ = walkFrom(sc, degree_, -1);    // the new scale has no chord here: the one below
        if (was >= 0 && (was != scaleIdx_ || stood != degree_)) note(Note::Chord, degree_, (float)scaleIdx_);
    }
    const Scale& scale = scaleAt(scaleIdx_);
    const float rootR = rootRatio(steppedIndex(globalParamId(GP_ROOT))) * scale.r[degree_];
    subHz_ = (bpm_ / 60.0f) * kSubMultiple * rootR;
    chordNow_ = chordOn(scale, degree_, steppedIndex(globalParamId(GP_SHADE)));
    const Chord& chord = chordNow_;
    ceiling_ = energyCeiling(hand(GP_ENERGY));
    gear_ = gearSticky(hand(GP_GEAR), &gearLocked_);

    const float ten = hand(GP_TENSION), drift = hand(GP_DRIFT), heat = hand(GP_HEAT);
    const float spaceP = hand(GP_SPACE), touchRaw = hand(GP_TOUCH), memRaw = hand(GP_MEMORY);
    const float weight = centreFlat(hand(GP_WEIGHT)), light = centreFlat(hand(GP_LIGHT));
    const double tsec = (double)clock_ / fs_;

    // Where we are in the cycle: tension grows toward the next big strike and
    // lets go on it. With the fader in its top tenth it does not let go: it
    // holds at the peak until STRIKE, or until the hand comes down.
    if (started_) {
        const double pos = (double)schedTick_ - (schedTime_ - (double)clock_) / tickPeriod_;
        double ph = std::fmod(pos, (double)cycleTicks_);
        if (ph < 0.0) ph += (double)cycleTicks_;
        ph /= (double)cycleTicks_;
        const float e = (float)(ph * ph);
        tensionE_ = ten >= 0.9f ? std::max(tensionE_, e) : e;
    } else {
        tensionE_ = 0.0f;
    }
    const float lean = ten * tensionE_;

    // MEMORY: how long everything remembers. Centre is as written; the top tenth holds every loop.
    const float memC = centreFlat(memRaw);
    const float memReach = std::pow(4.0f, (memC - 0.5f) * 2.0f);
    const float memRing = std::pow(2.0f, (memC - 0.5f) * 2.0f);
    const float memHold = smoothstep(0.9f, 0.97f, memRaw);

    // all the motors together: the whole instrument breathes in pitch, and the ratios stay pure
    wowAll_ = 1.0f + (0.001f + 0.005f * drift) * std::sin((float)(kTwoPi * 0.6 * tsec))
                   + (0.0003f + 0.0007f * drift) * std::sin((float)(kTwoPi * 9.0 * tsec));

    // when the kick and the bass are silent, the rest may come down into the space they left
    relax_ = 1.0f - smoothstep(0.004f, 0.03f, lowsEnv_);

    // how many loops are being asked to hold: they share one budget
    int holding = 0;
    for (int v = 0; v < kVoices; ++v) if (voices_[v].g > 0.95f) ++holding;
    const float budget = holding > 3 ? std::sqrt(3.0f / (float)holding) : 1.0f;

    const float roomT60 = 1.5f * std::pow(8.0f, spaceP);
    spaceSend_ = std::pow(spaceP, 0.8f) * std::sqrt(1.5f / roomT60) * 2.2f * (1.0f + 1.2f * lean);

    for (int v = 0; v < kVoices; ++v) {
        Voice& V = voices_[v];
        const VoiceDef& d = voiceDef(v);
        const WhenPos& w = whenPos(steppedIndex(voiceParamId(v, VP_WHEN)));

        // how far apart this voice's strikes are now
        // (a muted voice keeps the gap it had: its echoes ring out as they were going to, not longer)
        const float gapNow = w.level < 0 ? (float)cycleTicks_ : strikeGap(w.level, ceiling_, cycleTicks_);
        if (!V.muted) V.gap += 0.05f * (gapNow - V.gap);

        // GEAR reaches the voices by register: the highs first, GROUND last
        float vr = 1.0f;
        if (gear_ > 1.001f && gear_ >= d.gearUp - 0.001f) vr = gear_;
        else if (gear_ < 0.999f && gear_ <= d.gearDown + 0.001f) vr = gear_;

        // the loop
        const float t16 = timeSticky(smooth_[voiceParamId(v, VP_TIME)], &V.timeLocked);
        double loopSec = (double)t16 / (double)vr * tickSec;
        // DRIFT: the motors disagree. Kept under 8 ms a trip, so echoes smear before they flam; the last fifth is free.
        double off = (double)kMotor[v] * 0.006 * (double)drift * loopSec;
        const double cap = 0.008 * std::min(1.0, (double)drift / 0.8);
        if (drift < 0.8f) off = clampd(off, -cap, cap);
        else off = clampd(off, -cap, cap) + (double)kMotor[v] * 0.024 * (double)((drift - 0.8f) / 0.2f) * loopSec;
        loopSec += off;
        // a loop fast enough to be a note joins the tuning: folded into the voice's register, on the nearest chord tone
        const double loopHz = 1.0 / loopSec;
        V.melt = loopHz > (V.melt ? 16.0 : 20.0);
        if (V.melt) {
            const float lo = v == GROUND ? 43.0f : d.lo;
            float best = lo, bd = 1e9f;
            const float want = std::log2(foldInto((float)loopHz * rootR, lo) / lo);
            for (int i = 0; i <= chord.n; ++i) {
                const float c = foldInto(subHz_ * (i < chord.n ? chord.r[i] : 1.5f), lo);
                const float dd = std::fabs(std::log2(c / lo) - want);
                if (dd < bd) { bd = dd; best = c; }
            }
            loopSec = 1.0 / (double)(best * wowAll_);
        }
        V.delaySamples = loopSec * fs_;

        // RETURN is reach: how far the echoes get toward this voice's next strike.
        // 60% just fills the gap, 80% holds, above that the loop blooms.
        const float ret = smooth_[voiceParamId(v, VP_RETURN)];
        const float loopTicks = (float)(V.delaySamples / tickPeriod_);
        float A;   // dB lost per gap
        if (ret < 0.6f) { const float q = 0.6f / std::max(ret, 0.03f); A = 20.0f * q * q / memReach; }
        else if (ret < 0.8f) A = 20.0f * (0.8f - ret) / 0.2f / memReach;
        else A = -6.0f * (ret - 0.8f) / 0.2f;
        // (A loop longer than the gap is lost over three trips at least, not one gap. Until 0.10 a loop of a
        // bar under a voice struck every beat lost four times A on each trip, 80 dB at RETURN 60: echoes longer
        // than the gap between strikes, the ones that make a polyrhythm, were not heard at all.)
        float g = std::pow(10.0f, -A / 20.0f * loopTicks / std::max({V.gap, 0.25f, 3.0f * loopTicks}));
        if (g < 1.0f) g = std::min(1.0f, g * (1.0f + 0.15f * lean));
        g = lerpf(g, std::max(g, 1.0f), memHold);
        g = std::min(g, 1.2f);
        if (v == GROUND || v == DEEP) g = std::min(g, 0.9f + 0.3f * std::max(0.0f, weight - 0.5f));   // the lows hold only if WEIGHT asks
        if (g > 0.95f) g *= budget > 0.999f ? 1.0f : lerpf(1.0f, budget, clampf((g - 0.95f) / 0.05f, 0.0f, 1.0f));
        V.g = g;
        // How much of a new strike gets onto the loop. (Until 0.10 it was sqrt(1 - g^2), which keeps a loop's
        // level the same whatever RETURN is: turning RETURN up to hear more echoes made each one quieter, -29 dB
        // under the strike at RETURN 80 against -13 at 60. Now the strike goes on whole until the loop starts to
        // hold, and at most half a strike is taken off as it does; the loop's own level hold, kHold, keeps a
        // holding loop from piling up.)
        const float inScale = 1.0f - 0.5f * smoothstep(0.75f, 1.0f, std::min(g, 1.0f));
        const float lpHz = clampf(6000.0f * std::pow((float)(loopSec / 0.125), -0.4f), 2600.0f, 8000.0f);   // (long loops darken, to 2.6 kHz: was 1.5, too dull to hear)
        V.echo.set(V.delaySamples, g, lpHz, 1.0f + 3.0f * heat * heat, inScale);
        V.head2 = 0.5f * smoothstep(0.35f, 0.8f, spaceP);     // SPACE: more play heads, unevenly placed
        V.head3 = 0.35f * smoothstep(0.5f, 1.0f, spaceP);

        // wow and flutter of this voice's own transport, no dice
        const float wow = std::sin((float)(kTwoPi * (0.37 + 0.05 * v) * tsec + 1.7 * v)) * 0.0018f
                        + std::sin((float)(kTwoPi * (0.11 + 0.013 * v) * tsec + 0.9 * v)) * 0.0012f
                        + std::sin((float)(kTwoPi * (6.7 + 0.31 * v) * tsec)) * 0.0004f;
        V.wowE = 1.0f + wow * drift * 1.4f;
        V.wowS = 1.0f + wow * drift * 0.7f;

        // the body
        const float ring = smooth_[voiceParamId(v, VP_RING)];
        V.tune.sub = subHz_;
        V.tune.chord = &chord;
        V.tune.t60 = d.t60Min * std::pow(d.t60Max / d.t60Min, ring) * (v == GROUND ? std::sqrt(memRing) : memRing);
        V.tune.mul = wowAll_;
        V.tune.beatHz = (v == BED || v == HAZE) ? lean * (bpm_ / 60.0f) : 0.0f;   // partner tones beat in time
        V.tune.slotRelax = relax_;
        V.tune.choked = chokeHeld_;
        V.tune.body = clampf(ring / kBodyOut, 0.0f, 1.0f);     // the lowest tenth of RING: the body fades out, the tape alone is left
        if (!V.bending) V.dsp.tune(V.tune);

        // PRESENCE: tape against the head. From the top the strike recedes and darkens;
        // the bottom third is the echoes alone; the bottom is silence.
        const float pr = smooth_[voiceParamId(v, VP_PRESENCE)];
        V.direct = smoothstep(0.25f, 0.7f, pr);
        V.echoPres = smoothstep(0.0f, 0.3f, pr);
        const float slow = std::sin((float)(kTwoPi * tsec / (60.0 / bpm_ * 4.0 * (double)(cycleTicks_ / 16) * (double)(2 << (v & 3))) + v));
        V.restHz = 250.0f * std::pow(72.0f, clampf((pr - 0.15f) / 0.85f, 0.0f, 1.0f)) * (1.0f + 0.18f * drift * slow);
        V.lev.update(d.tgtPeak * 1.1f);

        // the room, and the kick's shadow
        V.send = d.sendDb > -90.0f ? dbToLin(d.sendDb) * spaceSend_ : 0.0f;
        V.duckDepth = 1.0f - dbToLin(d.duckDb);

        // the hand: TOUCH is how heavy the reels are, DRIFT lets the head wander on the strip
        V.strip.setCoast(lerpf(0.010f, 0.002f, touchRaw));   // (the head is where the fader is; TOUCH only shades how heavy)
        V.strip.setWalk(d.walk * drift * drift * slow);
        const bool inRecord = rec_.st != Rec::Idle && rec_.voice == v;
        if (V.faderSeen && !V.pickup && !inRecord) V.strip.setCueTarget(glide(V));
    }

    // the room
    space_.set(spaceP, roomT60, 7000.0f - 3000.0f * spaceP, (float)(tickSec * 0.25), lerpf(250.0f, 90.0f, relax_));
    space_.updateGains();
    retDuck_ = 1.0f - dbToLin(-8.0f);
    // the desk
    const float kickHz = voices_[GROUND].dsp.fundamental();
    master_.setTone(weight, light, kickHz, -6.0f * lean);     // tension withholds the lows, gently; WEIGHT owns the sweep
    master_.setHeat(heat);
    rumble_.set(tickPeriod_, 1.8f * kickHz);
    rumbleGain_ = dbToLin(lerpf(-16.0f, -8.0f, clampf((weight - 0.5f) * 2.0f, 0.0f, 1.0f)));
    // bodies hear each other only when HEAT is nearly full, and they tire of it
    sympGain_ = 0.12f * smoothstep(0.9f, 1.0f, heat) / (1.0f + (sympEnv_ / 0.05f) * (sympEnv_ / 0.05f));
    duckDec_ = (float)std::exp(-1.0 / (0.22 * 4.0 * tickPeriod_));
}

// ----------------------------------------------------------------------------
// The clock and the strikes. Ticks are scheduled one sixteenth ahead of the
// sound, so a soft strike can start early and still land on the grid.
// ----------------------------------------------------------------------------
void Engine::schedule(int v, double when, float vel, Event::Kind kind, int rung) {
    Voice& V = voices_[v];
    if (V.qn < (int)(sizeof(V.q) / sizeof(V.q[0]))) V.q[V.qn++] = {when, vel, kind, (uint8_t)rung};
}

void Engine::scheduleTick(long long k, double T) {
    const int cyc = cycleTicks_;
    const long long t = ((k % cyc) + cyc) % cyc;
    if (t == 0) note(Note::Cycle);
    const float feel = hand(GP_FEEL);
    const float ten = hand(GP_TENSION);
    const float swing = clampf(feel / 0.6f, 0.0f, 1.0f);
    const float drag = clampf((feel - 0.5f) / 0.5f, 0.0f, 1.0f);
    const double P = tickPeriod_;
    const double swingSamples = (double)swing * 0.34 * P;
    const int rung = tickRung(k, cyc);
    // TOUCH below centre: the transport takes time to come up, so it is started early
    const float soft = clampf((0.5f - centreFlat(hand(GP_TOUCH))) * 2.0f, 0.0f, 1.0f);

    // off-beat voices folded onto a coarser rung by ENERGY all land on the same tick: share it
    int folded = 0;
    for (int v = 0; v < kVoices; ++v) {
        const WhenPos& w = whenPos(steppedIndex(voiceParamId(v, VP_WHEN)));
        if (w.level >= 0 && w.off && !voices_[v].muted && (float)w.level > ceiling_ && hitGain(w.level, true, k, ceiling_, cyc) > 0.02f) ++folded;
    }
    const float share = folded > 1 ? 1.0f / std::sqrt((float)folded) : 1.0f;
    const float extra = clampf(ceiling_ - 7.0f, 0.0f, 1.0f);   // the top tenth of ENERGY: one rung deeper than asked

    for (int v = 0; v < kVoices; ++v) {
        Voice& V = voices_[v];
        if (V.muted) continue;
        if (rec_.st != Rec::Idle && rec_.voice == v) continue;   // a strip in record is not struck
        const WhenPos& w = whenPos(steppedIndex(voiceParamId(v, VP_WHEN)));
        if (w.level < 0) continue;
        const double gapSec = (double)V.gap * P / fs_;
        const double spin = soft > 0.0f ? std::min(0.003 + 0.42 * (double)(soft * soft), 0.4 * gapSec) : 0.0;
        const double pre = std::min(spin * 0.7 * fs_, 0.9 * P);
        const double late = (double)(kDragMs[v] * drag) * 0.001 * fs_;
        const double at = T + ((k & 1) ? swingSamples : 0.0) + late - pre;

        float g = hitGain(w.level, w.off, k, ceiling_, cyc);
        if (w.off && (float)w.level > ceiling_) g *= share;
        if (g <= 0.02f && extra > 0.0f && w.level < 7) {
            // the ghost rung
            const float gg = hitGain(w.level + 1, w.off, k, 8.0f, cyc);
            if (gg > 0.02f) g = 0.42f * extra;
        }
        if (g > 0.02f) {
            const float vel = g * kRungVel[rung];
            schedule(v, at, vel, Event::Strike, rung);
            if (v == GROUND) {
                schedule(v, at - 0.003 * fs_, vel, Event::Damp, rung);   // lay a hand on the old tail just before the new blow
                schedule(v, at - 0.005 * fs_, vel, Event::Duck, rung);   // and start pushing everything else down
            }
        }
        // print-through: the ghost of a strike arrives one, two and three echo-times early
        const double D = V.delaySamples;
        if (ten > 0.02f && D > P * 0.45 && !V.melt) {
            for (int j = 1; j <= 3; ++j) {
                const double m = (double)j * D / P;
                const double mc = std::ceil(m - 1e-6);
                const long long kk = k + (long long)mc;
                const float hg = hitGain(w.level, w.off, kk, ceiling_, cyc);
                if (hg <= 0.02f) continue;
                const long long tt = ((kk % cyc) + cyc) % cyc;
                const float e = (float)tt / (float)cyc;
                const float E = tt == 0 ? 1.0f : e * e;
                const double gt = T + (mc - m) * P + ((kk & 1) ? swingSamples : 0.0) + late;
                schedule(v, gt, hg * ten * kGhostGain[j - 1] * (0.3f + 0.7f * E), Event::Ghost, rung);
            }
        }
    }
}

void Engine::fire(int v, const Event& e) {
    Voice& V = voices_[v];
    const float fs = (float)fs_;
    if (e.kind == Event::Damp) { V.dsp.damp((int)(0.003f * fs)); return; }
    if (e.kind == Event::Duck) {
        duckPeak_ = clampf(e.vel, 0.0f, 1.0f) * V.direct;
        duckHold_ = (int)(0.012f * fs);
        return;
    }
    if (V.nextTape) { V.strip.setTape(V.nextTape); V.nextTape = nullptr; }
    if (e.kind == Event::Ghost) {
        // print-through is always soft and dull, and takes the tone that is already there
        V.strip.ghost(e.vel);
        return;
    }
    ++strikes_[v];
    const float touch = centreFlat(hand(GP_TOUCH));
    const float soft = clampf((0.5f - touch) * 2.0f, 0.0f, 1.0f), hard = clampf((touch - 0.5f) * 2.0f, 0.0f, 1.0f);
    const double gapSec = (double)V.gap * tickPeriod_ / fs_;
    const float spin = soft > 0.0f ? (float)std::min(0.003 + 0.42 * (double)(soft * soft), 0.4 * gapSec) : 0.0f;
    // a yank bends the low voices in pitch; the high ones it only presses closer to the head
    static const float kYank[kVoices] = {0.25f, 0.5f, 0.2f, 0.0f, 0.25f, 0.0f, 0.0f, 0.0f};
    V.strip.strike(e.vel, spin, kYank[v] * hard);
    V.dsp.strike(V.tune, e.rung);
    V.press = 1.5f * hard;
    if (v == GROUND) {
        // the sweep of a kick: far and fast, then a slow settling
        const float k = lerpf(0.55f, 1.0f, hard) * (1.0f - 0.85f * soft) * (0.7f + 0.3f * e.vel);
        V.bendA = 2.5f * k;
        V.bendB = 0.12f * k;
        V.bendDecA = std::exp(-1.0f / (0.015f * fs));
        V.bendDecB = std::exp(-1.0f / (0.120f * fs));
        V.bending = true;
    }
    if (v == LINE) {
        // each echo that can still be heard climbs one more tone
        const float g = std::min(V.g, 0.97f);
        V.stepsLeft = g > 0.05f ? std::min(12, (int)std::ceil(std::log(0.06f) / std::log(g))) : 0;
        V.stepTimer = V.delaySamples - 0.002 * fs_;
    }
}

// ----------------------------------------------------------------------------
// The picture a screen draws from. Audio thread; plain copies and a few sums.
// ----------------------------------------------------------------------------
void Engine::publish() {
    Shown s;
    for (int id = 0; id < kNumParams; ++id) {
        s.value[id] = value_[id];
        s.seen[id] = (paramIsEncoder(id) || seen_[id]) ? 1 : 0;
    }
    for (int v = 0; v < kVoices; ++v) {
        const Voice& V = voices_[v];
        s.seen[voiceParamId(v, VP_TAPE)] = V.faderSeen ? 1 : 0;
        s.cue[v] = V.strip.cue01();
        s.pickupAt[v] = V.pickup ? V.pickupAt : -1.0f;
        s.gap[v] = V.gap;
        s.loop16[v] = (float)(V.delaySamples / tickPeriod_);
        s.loopHz[v] = V.melt ? (float)(fs_ / V.delaySamples) : 0.0f;
        s.ret[v] = V.g;
        s.t60[v] = V.tune.t60;
        s.body[v] = (uint8_t)V.dsp.body();
        s.strikes[v] = strikes_[v];
        s.muted[v] = V.muted ? 1 : 0;
        s.timeLocked[v] = V.timeLocked > 0.5f ? 1 : 0;
        s.tape[v] = V.nextTape ? V.nextTape : V.strip.tape();
    }
    s.armed = (int8_t)(rec_.st != Rec::Idle ? rec_.voice : -1);
    s.rolling = rec_.st == Rec::Rolling ? 1 : 0;
    s.recDir = (int8_t)rec_.dir;
    s.recFrom = rec_.from;
    s.recEdge = rec_.edge;

    s.started = started_ ? 1 : 0;
    s.choke = chokeHeld_ ? 1 : 0;
    s.bpm = bpm_;
    s.subHz = subHz_;
    s.cycleTicks = cycleTicks_;
    s.sessionRec = sessionRec_ ? 1 : 0;
    s.sessionSeconds = sessionRec_ ? (float)((double)(clock_ - sessionRecStart_) / fs_) : 0.0f;
    s.follow = (uint8_t)(extHold_ ? 2 : (slaved_ ? 1 : 0));
    s.at = (double)clock_;
    s.per16 = schedPeriod_;
    s.scale = (uint8_t)scale();
    s.degree = (uint8_t)degree_;
    s.homeward = (int8_t)homeward(scaleAt(scale()), degree_);
    s.worlds = worlds_ ? 1 : 0;
    if (started_) {
        double ph = std::fmod((double)schedTick_ - (schedTime_ - (double)clock_) / schedPeriod_, (double)cycleTicks_);
        if (ph < 0.0) ph += (double)cycleTicks_;
        s.pos16 = ph;
    }
    s.ceiling = ceiling_;
    s.gear = gear_;
    s.gearLocked = gearLocked_ > 0.5f ? 1 : 0;
    s.lean = hand(GP_TENSION) * tensionE_;

    // the trail, and what BACK would do from here
    for (int i = 0; i < kPlaces; ++i) s.placeUsed[i] = places_[i].used ? 1 : 0;
    int lo = -1, hi = -1;
    float mix = 0.0f, pos = 0.0f;
    const bool any = trailAt(trailU_, lo, hi, mix, pos);
    s.trailLo = (int8_t)lo; s.trailHi = (int8_t)hi; s.trailMix = mix;
    s.keepPlace = (int8_t)std::clamp((int)std::lround(trailU_ * (float)(kPlaces - 1)), 0, kPlaces - 1);
    s.keepHeld = keepDown_ ? 1 : 0;
    s.keepReady = (keepDown_ && keepReady_) ? 1 : 0;
    s.undo = undoValid_ ? 1 : 0;
    int side = 0;
    if (any) side = (lo == trailLo_ && hi == trailHi_) ? (mix > 0.6f ? 1 : (mix < 0.4f ? 0 : trailSide_)) : (mix < 0.5f ? 0 : 1);
    int knobs = 0, tapes = 0;
    for (int id = 0; id < kNumParams; ++id) {
        if (!isKept(id)) continue;
        float want = base_[id];
        if (any) {
            const Place& A = places_[lo];
            const Place& B = places_[hi];
            want = paramIsStepped(id) ? (side ? B : A).kept[id] : A.kept[id] + (B.kept[id] - A.kept[id]) * mix;
        }
        if (std::fabs(value_[id] - want) > 0.004f) ++knobs;
    }
    for (int v = 0; v < kVoices; ++v) {
        if (rec_.st != Rec::Idle && rec_.voice == v) continue;
        const TapeData* want = any ? places_[side ? hi : lo].tape[v] : homeTape_[v];
        if (want && want != s.tape[v]) ++tapes;
    }
    s.backKnobs = (uint8_t)knobs;
    s.backTapes = (uint8_t)tapes;

    s.glueDb = master_.gainReductionDb();
    s.limitDb = master_.limiterDb();
    shownQ_.push(s);   // if nobody is collecting, the queue is full and this is dropped
}

// ----------------------------------------------------------------------------
// Audio
// ----------------------------------------------------------------------------
void Engine::process(const float* in, float* outL, float* outR, int frames) {
    drainControls();
    drainResults();
    for (int i = 0; i < frames; ++i) {
        if ((ctlCount_ & 31) == 0) updateControlRate();
        if (--shownCount_ <= 0) { shownCount_ = (int)(fs_ / 60.0); publish(); }
        const bool lpgTick = (ctlCount_ & 15) == 0;
        ++ctlCount_;
        if (started_ && !extHold_ && (double)clock_ - schedTime_ > 2.0 * schedPeriod_) {
            // Time went by with nothing laid out (a followed clock stopped and carried on). It is not played now.
            const long long skip = (long long)(((double)clock_ - schedTime_) / schedPeriod_);
            schedTick_ += skip;
            schedTime_ += (double)skip * schedPeriod_;
        }
        if (started_ && !extHold_) while ((double)clock_ >= schedTime_ - schedPeriod_) {
            if (clockOut_) for (int j = 0; j < 6; ++j) clockQ_.push({ClockMark::Tick, clockEpoch_, schedTime_ + (double)j * schedPeriod_ / 6.0});
            scheduleTick(schedTick_, schedTime_);
            ++schedTick_;
            schedTime_ += schedPeriod_;
        }

        // what the record head hears, kept inside the tape's limits
        float inS = monitorHp_.hp(in ? in[i] : 0.0f);
        inS = std::tanh(inS * 0.9f) * 1.111f;
        float mon = 0.0f;
        if (rec_.st == Rec::Rolling) {
            Capture* c = rec_.cap;
            if (c->len < c->raw.size()) c->raw[c->len++] = inS;
            mon = inS * 0.5f;   // record head down: you hear what is going onto the tape
        }

        // the kick's shadow
        if (duckHold_ > 0) { --duckHold_; duck_ += duckAtk_ * (duckPeak_ - duck_); }
        else duck_ *= duckDec_;

        chokeGain_ += 0.004f * (chokeTarget_ - chokeGain_);
        const float hiss = hissRng_.bi() * 0.000126f;   // -78 dBFS, never the same twice: the long bodies breathe on it
        const float symp = sympPrev_ * sympGain_;
        float drumL = 0.0f, drumR = 0.0f, musL = 0.0f, musR = 0.0f, send = 0.0f, ground = 0.0f, lows = 0.0f;
        for (int v = 0; v < kVoices; ++v) {
            Voice& V = voices_[v];
            const VoiceDef& d = voiceDef(v);
            while (V.qn > 0) {
                // the earliest thing that is due, so a hand laid on the old tail never lands after the new blow
                int best = -1;
                for (int k = 0; k < V.qn; ++k)
                    if (V.q[k].when <= (double)clock_ && (best < 0 || V.q[k].when < V.q[best].when)) best = k;
                if (best < 0) break;
                const Event e = V.q[best];
                V.q[best] = V.q[--V.qn];
                fire(v, e);
            }
            // lifters up (CHOKE): nothing reaches the loops, so they empty
            float src = V.strip.tick(bpm_, V.wowS, kHiss) * chokeGain_;
            if (rec_.voice == v) src += mon;
            const float r = V.echo.process(src, V.wowE);
            float ret = r;
            if (V.head2 > 0.0f) ret += V.head2 * V.echo.head(0.6667f);
            if (V.head3 > 0.0f) ret += V.head3 * V.echo.head(1.25f);
            const float echo = V.echoPres * std::min(V.g, 1.0f) * ret;
            float x = V.direct * src + (v == GROUND ? 0.0f : echo);
            if (!d.drum) x += hiss * V.echoPres;
            V.lpg.drive(x + (v == GROUND ? echo : 0.0f));

            if (V.stepsLeft > 0) {
                V.stepTimer -= 1.0;
                if (V.stepTimer <= 0.0) { V.dsp.echoStep(V.tune); V.stepsLeft--; V.stepTimer += V.delaySamples; }
            }
            if (V.bending) {
                V.bendA *= V.bendDecA;
                V.bendB *= V.bendDecB;
                V.dsp.sweep(1.0f + V.bendA + V.bendB, wowAll_);
                if (V.bendA + V.bendB < 0.0015f) { V.bending = false; V.dsp.sweep(1.0f, wowAll_); }
            }

            float L, R;
            V.dsp.process(x + symp, v == GROUND ? echo * 2.0f : 0.0f, L, R);
            if (lpgTick) { V.lpg.update(V.restHz, V.press); V.press *= V.pressDec; }
            V.lpg.process(L, R);
            V.lev.feed(std::max(std::fabs(L), std::fabs(R)));
            L *= V.lev.g; R *= V.lev.g;
            if (v == GROUND) ground = 0.5f * (L + R);
            else { const float dk = 1.0f - V.duckDepth * duck_; L *= dk; R *= dk; }
            if (v == GROUND || v == DEEP) lows += std::fabs(L) + std::fabs(R);
            if (solo_ >= 0 && solo_ != v) continue;
            if (d.drum) { drumL += L; drumR += R; } else { musL += L; musR += R; }
            send += 0.5f * (L + R) * V.send;
        }
        lowsEnv_ += (lows > lowsEnv_ ? 0.002f : 0.000004f) * (lows - lowsEnv_);

        // the kick's own echo, a sixteenth behind it and far below it
        float rum = rumble_.process(ground) * rumbleGain_ * (1.0f - 0.874f * duck_);
        if (solo_ >= 0 && solo_ != GROUND) rum = 0.0f;
        drumL += rum; drumR += rum;

        // the room: returns stay out of the way of the hits
        float wl = 0.0f, wr = 0.0f;
        space_.process(send, wl, wr);
        const float rd = 1.0f - retDuck_ * duck_;
        musL += wl * rd;
        musR += wr * rd;

        const float sy = sympHp_.hp(sympLp_.lp(0.5f * (musL + musR + drumL + drumR)));
        sympPrev_ = sy;
        sympEnv_ += 0.00001f * (std::fabs(sy) - sympEnv_);   // tiring takes bars, and so does recovering

        float l, r2;
        master_.process(drumL * chokeGain_, drumR * chokeGain_, musL * chokeGain_, musR * chokeGain_, l, r2);
        outL[i] = l;
        outR[i] = r2;
        ++clock_;
    }
}

} // namespace canyon
