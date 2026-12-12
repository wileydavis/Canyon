// canyon-render: play a score through the instrument, write a WAV.
#include <cstdio>
#include <cstring>
#include <string>

#include "../engine/Reel.h"
#include "../engine/Wav.h"
#include "Script.h"

using namespace canyon;

static void loadStarter(Engine& e, double fs) {
    std::vector<float> buf;
    for (int v = 0; v < kVoices; ++v) { makeStarterTape(v, fs, buf); e.setTapeFromAudio(v, buf.data(), buf.size(), fs, 120.0f); }
}

int main(int argc, char** argv) {
    double fs = 48000.0;
    bool quiet = false, sixteen = false, loops = false;
    float trim = 0.0f;
    std::string scriptPath, outPath, reelOut, stemTape, solo;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--rate" && i + 1 < argc) fs = std::atof(argv[++i]);
        else if (a == "--quiet") quiet = true;
        else if (a == "--16") sixteen = true;
        else if (a == "--write-reel" && i + 1 < argc) reelOut = argv[++i];
        else if (a == "--dump-tapes" && i + 1 < argc) stemTape = argv[++i];
        else if (a == "--solo" && i + 1 < argc) solo = argv[++i];
        else if (a == "--trim" && i + 1 < argc) trim = (float)std::atof(argv[++i]);
        else if (a == "--loops") loops = true;
        else if (scriptPath.empty()) scriptPath = a;
        else if (outPath.empty()) outPath = a;
    }
    if (!reelOut.empty()) {
        std::vector<float> buf;
        for (int v = 0; v < kVoices; ++v) {
            makeStarterTape(v, fs, buf);
            std::string name = voiceDef(v).name;
            for (auto& c : name) c = (char)std::tolower((unsigned char)c);
            if (!writeWavFloat(reelOut + "/" + name + ".wav", buf.data(), buf.size(), 1, (int)fs)) { std::fprintf(stderr, "cannot write to %s\n", reelOut.c_str()); return 1; }
        }
        std::printf("starter reel written to %s\n", reelOut.c_str());
        return 0;
    }
    if (scriptPath.empty() || outPath.empty()) {
        std::fprintf(stderr, "usage: canyon-render score.txt out.wav [--rate 48000] [--16] [--quiet]\n       canyon-render --write-reel <folder>\n");
        return 2;
    }
    Script sc;
    {
        std::ifstream f(scriptPath);
        if (!f) { std::fprintf(stderr, "cannot open %s\n", scriptPath.c_str()); return 1; }
        if (!sc.parse(f)) { std::fprintf(stderr, "%s: %s\n", scriptPath.c_str(), sc.error.c_str()); return 1; }
    }
    Engine eng;
    eng.setSynchronous(true);
    eng.prepare(fs, "");
    if (sc.reel == "starter" || sc.reel.empty()) loadStarter(eng, fs);
    else if (sc.reel != "blank" && !eng.loadReel(sc.reel)) { std::fprintf(stderr, "no tapes found in %s\n", sc.reel.c_str()); return 1; }
    if (!solo.empty()) eng.setSolo(findVoice(solo));
    if (trim > 0.0f) eng.setMasterTrim(trim);
    if (sc.autostart) eng.button(BTN_STRIKE, true);
    TestInput input;
    if (!input.prepare(sc.inputKind, sc.inputArg, fs)) { std::fprintf(stderr, "cannot read input %s\n", sc.inputKind.c_str()); return 1; }

    const int block = 32;
    const long long total = (long long)(sc.length * fs);
    std::vector<float> out((size_t)total * 2);
    float in[block], l[block], r[block];
    size_t ei = 0;
    char buf[160];
    double grSum = 0.0, grMin = 0.0, limSum = 0.0, limMin = 0.0;
    long long grN = 0;
    for (long long pos = 0; pos < total; pos += block) {
        int nfr = (int)std::min<long long>(block, total - pos);
        double tEnd = (double)(pos + nfr) / fs;
        while (ei < sc.events.size() && sc.events[ei].time < tEnd) { eng.control(sc.events[ei].ev); ++ei; }
        for (int i = 0; i < nfr; ++i) in[i] = input.next();
        eng.process(in, l, r, nfr);
        for (int i = 0; i < nfr; ++i) { out[(size_t)(pos + i) * 2] = l[i]; out[(size_t)(pos + i) * 2 + 1] = r[i]; }
        { const double gr = (double)eng.gainReductionDb(), lm = (double)eng.limiterDb(); grSum += gr; grMin = std::min(grMin, gr); limSum += lm; limMin = std::min(limMin, lm); ++grN; }
        Note nt;
        while (eng.popNote(nt)) if (!quiet && nt.kind != Note::Cycle) std::printf("[%7.2f] %s\n", (double)pos / fs, noteText(nt, buf, sizeof buf));
    }
    bool ok = sixteen ? writeWav16(outPath, out.data(), (size_t)total, 2, (int)fs) : writeWavFloat(outPath, out.data(), (size_t)total, 2, (int)fs);
    if (!ok) { std::fprintf(stderr, "cannot write %s\n", outPath.c_str()); return 1; }
    if (!stemTape.empty()) {
        for (int v = 0; v < kVoices; ++v) {
            const TapeData* t = eng.voiceTape(v);
            std::string name = voiceDef(v).name;
            for (auto& c : name) c = (char)std::tolower((unsigned char)c);
            writeWavFloat(stemTape + "/" + name + ".wav", t->sig.data(), (size_t)t->n, 1, (int)fs);
        }
    }
    if (loops) {
        // each voice's echo loop as it stands at the end: its length and the gap between its strikes, in
        // sixteenths, and what comes back each trip (and as dB a trip)
        Shown sh; bool got = false;
        while (eng.popShown(sh)) got = true;
        if (got) for (int v = 0; v < kVoices; ++v)
            std::printf("%-7s loop %5.2f  gap %5.2f  return %.3f  (%.1f dB a trip)\n", voiceDef(v).name, (double)sh.loop16[v], (double)sh.gap[v], (double)sh.ret[v], 20.0 * std::log10(std::max(1e-6, (double)sh.ret[v])));
    }
    std::printf("wrote %s (%.1f s); glue and limiter together %.1f dB on average, %.1f at most; limiter alone %.1f on average, %.1f at most\n", outPath.c_str(), sc.length, grSum / (double)std::max<long long>(grN, 1), grMin, limSum / (double)std::max<long long>(grN, 1), limMin);
    return 0;
}
