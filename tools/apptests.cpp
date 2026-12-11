// canyon-apptests: the parts of the app that are not the engine and not the
// Grid: the session recorder, sounds from a folder, and the clockwork that
// lines MIDI clock up with the sound. No sound card and no MIDI port: files in
// a scratch folder, and time that is simulated wherever it can be.
#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_DEVICE_IO
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#include "../third_party/miniaudio.h"

#define private public
#include "../engine/Engine.h"
#undef private
#include "../engine/Reel.h"
#include "../engine/Wav.h"
#include "../app/Screen.h"
#include "../app/Clock.h"
#include "../app/Recorder.h"
#include "../app/Samples.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>

using namespace canyon;
namespace fs = std::filesystem;

static int failures = 0, checks = 0;
#define CHECK(cond, ...) do { ++checks; if (!(cond)) { ++failures; std::printf("  FAIL: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static std::string scratch() {
    const fs::path p = fs::temp_directory_path() / ("canyon-apptests-" + std::to_string((long long)std::time(nullptr)) + "-" + std::to_string(std::rand()));
    fs::create_directories(p);
    return p.string();
}

int main() {
    const std::string dir = scratch();

    std::printf("1. the session recorder writes what it was given, as 24-bit stereo, and keeps the file true as it goes\n");
    {
        Recorder rec;
        std::string why;
        CHECK(rec.start(dir + "/sessions", "Canyon test", 48000, &why), "the recorder would not start: %s", why.c_str());
        std::vector<float> l(48000 * 3), r(l.size());
        for (size_t i = 0; i < l.size(); ++i) { l[i] = 0.7f * (float)std::sin(0.01 * (double)i); r[i] = (float)((double)(i % 1000) / 1000.0 - 0.5); }
        for (size_t at = 0; at < l.size(); at += 128) rec.push(l.data() + at, r.data() + at, (int)std::min<size_t>(128, l.size() - at));
        std::this_thread::sleep_for(std::chrono::milliseconds(2600));
        {   // while it is still recording, the file on disk already says how long it is
            WavData w;
            CHECK(readWav(rec.paths().front(), w) && w.frames() == l.size(), "the file is not true while recording is under way (%zu frames on disk)", w.frames());
        }
        const double sec = rec.stop();
        CHECK(std::fabs(sec - 3.0) < 1e-6 && rec.dropped() == 0 && rec.paths().size() == 1, "three seconds in did not give three seconds out (%.3f s, %lld lost)", sec, rec.dropped());
        WavData w;
        CHECK(readWav(rec.paths().front(), w) && w.channels == 2 && w.sampleRate == 48000 && w.frames() == l.size(), "the finished file is not 48 kHz stereo of the right length");
        double worst = 0.0;
        for (size_t i = 0; i < l.size() && i < w.frames(); ++i) worst = std::max({worst, (double)std::fabs(w.samples[i * 2] - l[i]), (double)std::fabs(w.samples[i * 2 + 1] - r[i])});
        CHECK(worst < 1.0 / 4000000.0, "what was written is not what was played (off by %.2e)", worst);
        CHECK(fs::file_size(rec.paths().front()) == 44 + l.size() * 6, "the file is not 24-bit");
        CHECK(rec.stop() == 0.0 && !rec.recording(), "stopping twice did something");

        // a long session is cut into files that butt together
        Recorder cut;
        cut.setSplitBytes(48000 * 6);              // one second a file, for the test
        cut.start(dir + "/sessions", "Canyon long", 48000);
        for (size_t at = 0; at < l.size(); at += 480) { cut.push(l.data() + at, r.data() + at, 480); if (at % 48000 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(30)); }
        cut.stop();
        CHECK(cut.paths().size() == 3 && cut.paths()[1].find("Canyon long part 2.wav") != std::string::npos, "three seconds at a second a file did not make three files (%zu)", cut.paths().size());
        std::vector<float> joined;
        for (const auto& p : cut.paths()) { WavData x; if (readWav(p, x)) joined.insert(joined.end(), x.samples.begin(), x.samples.end()); }
        bool same = joined.size() == l.size() * 2;
        for (size_t i = 0; same && i < l.size(); ++i) same = std::fabs(joined[i * 2] - l[i]) < 1e-6f && std::fabs(joined[i * 2 + 1] - r[i]) < 1e-6f;
        CHECK(same, "the files of one session do not join end to end");

        // a disk that cannot keep up: what is lost is counted, and what is written is whole
        Recorder slow;
        slow.start(dir + "/sessions", "Canyon flood", 48000);
        long long pushed = 0;
        for (int k = 0; k < 40; ++k) for (size_t at = 0; at + 128 <= 48000; at += 128) { slow.push(l.data() + at, r.data() + at, 128); pushed += 128; }   // forty seconds at once
        const double got = slow.stop();
        CHECK(slow.dropped() > 0 && (long long)std::llround(got * 48000.0) + slow.dropped() == pushed, "a flood was not counted: %lld in, %.0f written, %lld lost", pushed, got * 48000.0, slow.dropped());
        Recorder nowhere;
        CHECK(!nowhere.start("/proc/no/such/place", "x", 48000, &why) && !why.empty(), "a folder that cannot be written to was not refused");
    }

    std::printf("2. sounds from a folder: which file goes to which voice\n");
    {
        using namespace samples;
        CHECK(naturalLess("2 hat.wav", "10 crash.wav") && !naturalLess("10 crash.wav", "2 hat.wav") && naturalLess("a.wav", "B.wav") && naturalLess("kick 02.wav", "kick 2b.wav"), "files are not sorted as a person would");
        CHECK(hasWord("my GROUND take", "ground") && hasWord("ground", "GROUND") && hasWord("01_bed-2", "bed") && !hasWord("background", "ground") && !hasWord("bassline", "line") && !hasWord("bedroom", "bed"), "a voice's name is not found as a word of its own");
        CHECK(tempoInName("break 132bpm") == 132.0f && tempoInName("132 BPM loop") == 132.0f && tempoInName("loop_98-bpm_x") == 98.0f && tempoInName("bpm") == 0.0f && tempoInName("take 7bpm") == 0.0f && tempoInName("kick 01") == 0.0f, "the tempo in a name is misread");
        CHECK(supported("a.WAV") && supported("b.aiff") && supported("c.flac") && supported("d.Mp3") && !supported("._a.wav") && !supported(".hidden.wav") && !supported("notes.txt") && !supported("wav"), "the wrong files are taken for sounds");
        int extra = 0;
        const std::vector<std::string> names = {"10 crash.wav", "2 hat.wav", "notes.txt", "1 kick.wav", "Haze wash.aif", "my line.flac", "._1 kick.wav", "background.wav"};
        const std::vector<int> p = plan(names, &extra);
        // HAZE and LINE by name; the rest in order: 1 kick, 2 hat, 10 crash, background
        CHECK(p[HAZE] == 4 && p[LINE] == 5 && p[GROUND] == 3 && p[KNOCK] == 1 && p[SNAP] == 0 && p[DUST] == 7 && p[DEEP] == -1 && p[BED] == -1 && extra == 0, "files went to the wrong voices");
        std::vector<std::string> many;
        for (int i = 1; i <= 11; ++i) many.push_back("s" + std::to_string(i) + ".wav");
        const std::vector<int> q = plan(many, &extra);
        CHECK(q[GROUND] == 0 && q[HAZE] == 7 && extra == 3, "more files than voices are not left out in order");
    }

    std::printf("3. sounds from a folder: read, trimmed, laid on the strips\n");
    {
        const std::string sdir = dir + "/set";
        fs::create_directories(sdir);
        const int R = 44100;
        auto tone = [&](double hz, double seconds, double lead, int ch) {
            std::vector<float> x((size_t)((seconds + lead) * R) * (size_t)ch, 0.0f);
            for (size_t i = (size_t)(lead * R); i < x.size() / (size_t)ch; ++i)
                for (int c = 0; c < ch; ++c) x[i * (size_t)ch + (size_t)c] = (c == 0 ? 0.6f : 0.2f) * (float)std::sin(6.283185307 * hz * (double)i / R);
            return x;
        };
        auto x = tone(100.0, 0.5, 0.3, 1);  writeWav16(sdir + "/1 thump.wav", x.data(), x.size(), 1, R);
        x = tone(800.0, 1.0, 0.0, 2);       writeWavFloat(sdir + "/snap two channels.wav", x.data(), x.size() / 2, 2, R);
        x = tone(300.0, 20.0, 0.0, 1);      writeWav16(sdir + "/2 long 90bpm.wav", x.data(), x.size(), 1, R);
        x.assign(R, 0.0f);                  writeWav16(sdir + "/0 nothing.wav", x.data(), x.size(), 1, R);
        { std::ofstream f(sdir + "/3 broken.wav"); f << "this is not audio"; }
        { std::ofstream f(sdir + "/._1 thump.wav"); f << "junk"; }

        std::vector<float> mono;
        double rate = 0.0, seconds = 0.0;
        std::string why;
        CHECK(samples::decode(sdir + "/1 thump.wav", 8.0, mono, rate, seconds, &why) && rate == R && std::fabs(seconds - 0.8) < 0.01, "a WAV could not be read (%s)", why.c_str());
        CHECK(std::fabs((double)mono.size() / R - 0.502) < 0.004, "the silence at a sound's head was not taken off (%.3f s left)", (double)mono.size() / R);
        CHECK(samples::decode(sdir + "/snap two channels.wav", 8.0, mono, rate, seconds, &why), "a two-channel float WAV could not be read");
        float pk = 0.0f; for (float v : mono) pk = std::max(pk, std::fabs(v));
        CHECK(std::fabs(pk - 0.4f) < 0.01f, "two channels were not mixed to one (peak %.3f)", (double)pk);
        CHECK(samples::decode(sdir + "/2 long 90bpm.wav", 8.0, mono, rate, seconds, &why) && std::fabs((double)mono.size() / R - 8.0) < 0.01 && std::fabs(seconds - 20.0) < 0.01, "a long file was not cut at eight seconds");
        CHECK(!samples::decode(sdir + "/0 nothing.wav", 8.0, mono, rate, seconds, &why) && why == "silent", "a silent file was taken for a sound");
        CHECK(!samples::decode(sdir + "/3 broken.wav", 8.0, mono, rate, seconds, &why), "a file that is not audio was read");

        Engine e;
        e.setSynchronous(true);
        e.prepare(48000.0, "");
        std::vector<float> buf;
        const TapeData* was[kVoices];
        for (int v = 0; v < kVoices; ++v) { makeStarterTape(v, 48000.0, buf); e.setTapeFromAudio(v, buf.data(), buf.size(), 48000.0, 120.0f); was[v] = e.voiceTape(v); }
        std::vector<std::string> lines;
        const int n = samples::load(e, sdir, 8.0, 48000.0, lines);
        CHECK(n == 3, "three usable files did not give three voices their sounds (%d)", n);
        // SNAP by name; "1 thump" and "2 long" to the first two voices; the silent and the broken left out without costing a voice
        CHECK(e.voiceTape(GROUND) != was[GROUND] && e.voiceTape(KNOCK) != was[KNOCK] && e.voiceTape(SNAP) != was[SNAP], "the sounds did not reach their voices");
        int kept = 0; for (int v = DUST; v < kVoices; ++v) kept += e.voiceTape(v) == was[v] ? 1 : 0;
        CHECK(kept == 5, "voices with no file did not keep their starter sound");
        const TapeData* k = e.voiceTape(KNOCK);
        CHECK(k->spans.size() == 1 && std::fabs(k->spans[0].rate - 0.25f) < 0.001f && std::fabs(k->spans[0].bpm - 90.0f) < 0.01f, "eight seconds were not laid on at a quarter speed, at the tempo in the file's name");
        const TapeData* g = e.voiceTape(GROUND);
        CHECK(!g->spans.empty() && std::fabs(g->spans[0].rate - 1.0f) < 0.001f && std::fabs((double)g->spans[0].x1 / 48000.0 - 0.502) < 0.005, "a short sound is not at full speed from the start of the strip");
        bool said = false; for (const auto& l : lines) said = said || l.find("0 nothing.wav: silent") != std::string::npos;
        CHECK(said, "a file left out is not said");
        // it plays: a strike of GROUND sounds the thump
        e.setValue(voiceParamId(GROUND, VP_TAPE), 0.0f);
        e.button(BTN_STRIKE, true);
        float in[64] = {0}, l[64], r[64], peak = 0.0f;
        for (int i = 0; i < 750 * 2; ++i) { e.process(in, l, r, 64); for (int j = 0; j < 64; ++j) peak = std::max(peak, std::fabs(l[j])); }
        CHECK(peak > 0.05f && peak <= 0.8915f, "a loaded sound does not play (peak %.3f)", (double)peak);

        // other formats, if this machine can make them to test with
        if (std::system("command -v ffmpeg >/dev/null 2>&1") == 0) {
            const std::string base = "ffmpeg -hide_banner -loglevel error -y -f lavfi -i \"sine=frequency=440:duration=1\" -af volume=0.5 ";
            const bool made = std::system((base + "-ar 48000 -ac 2 -c:a pcm_s24be -f aiff \"" + sdir + "/t.aif\"").c_str()) == 0 &&
                              std::system((base + "-ar 96000 -ac 1 -c:a flac \"" + sdir + "/t.flac\"").c_str()) == 0 &&
                              std::system((base + "-ar 44100 -ac 2 -c:a libmp3lame \"" + sdir + "/t.mp3\"").c_str()) == 0 &&
                              std::system((base + "-ar 192000 -ac 6 -c:a pcm_s32le \"" + sdir + "/t.wav\"").c_str()) == 0;
            if (made) {
                for (const char* f : {"t.aif", "t.flac", "t.mp3", "t.wav"}) {
                    why.clear();
                    const bool ok = samples::decode(sdir + "/" + f, 8.0, mono, rate, seconds, &why);
                    // (how loud depends on how ffmpeg spread one channel over several; that it is a second of a 440 Hz tone does not)
                    int crossings = 0;
                    for (size_t i = 1; i < mono.size(); ++i) crossings += (mono[i - 1] < 0.0f) != (mono[i] < 0.0f) ? 1 : 0;
                    const double hz = mono.empty() ? 0.0 : 0.5 * crossings * rate / (double)mono.size();
                    CHECK(ok && std::fabs((double)mono.size() / rate - 1.0) < 0.06 && std::fabs(hz - 440.0) < 25.0, "%s was not read as a second of 440 Hz (%s; %.2f s of %.0f Hz)", f, why.c_str(), rate > 0 ? (double)mono.size() / rate : 0.0, hz);
                }
            } else std::printf("   (ffmpeg here could not make the AIFF, FLAC and MP3 to test with: not checked)\n");
        } else std::printf("   (no ffmpeg on this machine to make AIFF, FLAC and MP3 with: only WAV checked)\n");
    }

    std::printf("4. a fresh start sets the last session aside instead of writing over it\n");
    {
        const std::string d = dir + "/data";
        fs::create_directories(d);
        for (const char* n : {"session.txt", "session_tape_0.wav", "session_tape_7.wav", "place_2.txt", "place_2_tape_3.wav", "map.txt", "screen.html"}) { std::ofstream f(d + "/" + n); f << n; }
        const std::string to = samples::setAside(d, "2026-12-10 15-00-00");
        CHECK(!to.empty() && fs::exists(to + "/session.txt") && fs::exists(to + "/session_tape_7.wav") && fs::exists(to + "/place_2_tape_3.wav"), "the session's files were not set aside");
        CHECK(!fs::exists(d + "/session.txt") && !fs::exists(d + "/place_2.txt") && fs::exists(d + "/map.txt") && fs::exists(d + "/screen.html"), "the wrong files were moved, or the session was left in place");
        CHECK(samples::setAside(d, "2026-12-10 15-00-01").empty(), "with no session there was still something to set aside");
    }

    std::printf("5. the computer's clock against the engine's samples, through ragged callbacks\n");
    {
        // a sound card running 40 parts in a million fast, asking for 128 samples at a time, each ask up to 1.5 ms late
        TimeMap map;
        map.reset(48000.0);
        Rng rng(77u);
        const double rate = 48000.0 * (1.0 + 40e-6), t0 = 1000.0;
        long long s = 0;
        double worst = 0.0;
        for (int i = 0; i < 6000; ++i) {              // sixteen seconds
            const double truth = t0 + (double)s / rate;
            map.mark(s, truth + 0.0015 * (double)rng.uni());
            if (i > 2400) {
                // the map is of when buffers are asked for: on average 0.75 ms after the truth here
                const double e = map.wallOf((double)s + 64.0) - (t0 + ((double)s + 64.0) / rate) - 0.00075;
                worst = std::max(worst, std::fabs(e));
            }
            s += 128;
        }
        std::printf("   callbacks up to 1.5 ms late: the map is within %.3f ms\n", worst * 1000.0);
        CHECK(worst < 0.00015, "the time map is %.3f ms out", worst * 1000.0);
        CHECK(std::fabs(map.sampleAt(map.wallOf(123456.5)) - 123456.5) < 1e-3, "the map does not run the same both ways");
    }

    std::printf("6. clock out, said at the moment the sound is heard; and a second Canyon following the first\n");
    {
        // Two engines on two sound cards that do not quite agree about a second. A sends clock, B follows it.
        struct Box {
            Engine e;
            TimeMap map;
            double rate, t0;
            long long s = 0;
            Rng rng;
            Box(double ppm, double start, uint32_t seed) : rate(48000.0 * (1.0 + ppm * 1e-6)), t0(start), rng(seed) {
                e.setSynchronous(true);
                e.prepare(48000.0, "");
                std::vector<float> buf;
                for (int v = 0; v < kVoices; ++v) { makeStarterTape(v, 48000.0, buf); e.setTapeFromAudio(v, buf.data(), buf.size(), 48000.0, 120.0f); }
                map.reset(48000.0);
            }
            double truth(double sample) const { return t0 + sample / rate; }       // when that sample is really made
            // run until the wall clock reads `until`
            void run(double until) {
                float in[128] = {0}, l[128], r[128];
                while (truth((double)s) < until) {
                    map.mark(s, truth((double)s) + 0.0008 * (double)rng.uni());
                    e.process(in, l, r, 128);
                    s += 128;
                }
            }
        };
        const double L = 0.006;                      // both sound cards: six milliseconds from sample to sound
        Box A(+35.0, 50.0, 3u), B(-20.0, 50.0003, 9u);
        A.e.setClockOut(true);
        B.e.setFollow(true);
        B.e.setLatencySamples(L * 48000.0);
        ClockPlan plan;
        std::vector<ClockPlan::Out> sent, all;
        Rng wire(5u);
        std::vector<std::pair<double, uint8_t>> onWire;       // (arrival at B, byte)
        double now = 50.0;
        auto step = [&](double until) {
            while (now < until) {
                now += 0.00025;
                A.run(now); B.run(now);
                plan.collect(A.e);
                sent.clear();
                plan.due(A.map, L, now, sent);
                for (const auto& o : sent) { all.push_back({o.byte, now}); onWire.push_back({now + 0.0003 + 0.0007 * (double)wire.uni(), o.byte}); }   // a millisecond of USB
                for (size_t i = 0; i < onWire.size();) {
                    if (onWire[i].first > now) { ++i; continue; }
                    const uint8_t b = onWire[i].second;
                    if (b == 0xF8) B.e.clockTick(B.map.sampleAt(onWire[i].first));
                    else if (b == 0xFA) B.e.clockStart();
                    else if (b == 0xFC) B.e.clockStop();
                    else if (b == 0xFB) B.e.clockContinue();
                    onWire.erase(onWire.begin() + (long)i);
                }
            }
        };
        step(51.0);
        CHECK(all.empty(), "clock was sent before time had started");
        const double struck = A.truth((double)A.s);
        A.e.button(BTN_STRIKE, true);
        step(56.0);
        CHECK(all.size() > 3 && all[0].byte == 0xFA && all[1].byte == 0xF8, "Start and then a tick were not the first things sent");
        // the one is heard at the strike plus the card's latency; that is when its tick went, give or take the stepping here and the map
        CHECK(std::fabs(all[1].at - (struck + L)) < 0.0015, "the first tick did not go when the one was heard (%.2f ms off)", (all[1].at - struck - L) * 1000.0);
        CHECK(all[1].at - all[0].at > 0.0009, "Start was not given its moment before the first tick (%.2f ms)", (all[1].at - all[0].at) * 1000.0);
        double lo = 1e9, hi = 0.0;
        for (size_t i = 3; i < all.size(); ++i) { const double d = all[i].at - all[i - 1].at; lo = std::min(lo, d); hi = std::max(hi, d); }
        const double want = 1000.0 / A.rate;          // 1000 samples of A's own time
        CHECK(std::fabs(lo - want) < 0.0006 && std::fabs(hi - want) < 0.0006, "ticks at 120 did not go 20.8 ms apart (%.2f to %.2f ms)", lo * 1000.0, hi * 1000.0);
        // B: started by A's Start, at A's tempo, and its sixteenths are heard with A's
        CHECK(B.e.started() && B.e.following() && std::fabs(B.e.bpm() - 120.0f) < 0.1f, "the second Canyon did not start and follow (%.2f bpm)", (double)B.e.bpm());
        auto apart = [&] {
            const double heardA = A.truth(A.e.schedTime_) + L, heardB = B.truth(B.e.schedTime_) + L, six = 6.0 * want;
            double x = std::fmod(heardB - heardA, six);
            if (x < 0.0) x += six;
            return x > six / 2.0 ? x - six : x;       // B after A is positive
        };
        double worst = 0.0, mean = 0.0;
        int n = 0;
        for (int i = 0; i < 200; ++i) { step(now + 0.05); const double x = apart(); worst = std::max(worst, std::fabs(x)); mean += x; ++n; }
        std::printf("   a second Canyon following the first over a millisecond of wire: heard %.2f ms apart on average, never more than %.2f ms\n", mean / n * 1000.0, worst * 1000.0);
        CHECK(worst < 0.0015, "the follower is heard %.2f ms from the leader", worst * 1000.0);
        // A's tempo is turned up; B goes with it
        A.e.encoderTicks(globalParamId(GP_PULSE), 17);
        step(now + 6.0);
        CHECK(std::fabs(B.e.bpm() - 137.0f) < 0.15f && std::fabs(apart()) < 0.0015, "the follower did not go with a change of tempo (%.2f bpm, %.2f ms apart)", (double)B.e.bpm(), apart() * 1000.0);
        // A chokes and strikes: time begins again, for both
        const size_t before = all.size();
        A.e.button(BTN_CHOKE, true);
        step(now + 0.7);
        A.e.button(BTN_STRIKE, true);
        const double again = A.truth((double)A.s);
        step(now + 0.01);
        size_t stopAt = 0, startAt = 0;
        for (size_t i = before; i < all.size(); ++i) { if (all[i].byte == 0xFC && !stopAt) stopAt = i; if (all[i].byte == 0xFA && !startAt) startAt = i; }
        CHECK(stopAt && startAt == stopAt + 1 && startAt + 1 < all.size() && all[startAt + 1].byte == 0xF8, "time beginning again was not sent as Stop, Start, tick");
        CHECK(std::fabs(all[startAt + 1].at - (again + L)) < 0.0015, "the new one's tick did not go when the new one was heard");
        // ticks that had been laid out for the old time were not sent after the Stop
        step(now + 3.0);
        lo = 1e9;
        for (size_t i = startAt + 2; i < all.size(); ++i) lo = std::min(lo, all[i].at - all[i - 1].at);
        CHECK(lo > 0.015, "ticks of the old time leaked into the new (two %.2f ms apart)", lo * 1000.0);
        CHECK(B.e.schedTick_ < 60 && std::fabs(apart()) < 0.0015, "the follower did not begin again with the leader (sixteenth %lld, %.2f ms apart)", B.e.schedTick_, apart() * 1000.0);
    }

    // ---- the screen: a WHEN rung longer than the cycle says so ----
    {
        std::printf("the screen's note under WHEN when CYCLE is shorter than the rung\n");
        Shown s;
        const int id = voiceParamId(GROUND, VP_WHEN);
        s.ceiling = 5.0f;
        auto note = [&](int rungAt, int cycleTicks) { s.value[id] = (float)rungAt / (float)(kWhenCount - 1); s.cycleTicks = cycleTicks; screen::Described d; screen::describe(s, d); return d.u[id]; };
        CHECK(note(2, 16) == "Cycle: 1 bar", "'4 bars' in a cycle of one bar does not say the cycle holds it ('%s')", note(2, 16).c_str());
        CHECK(note(2, 32) == "Cycle: 2 bars" && note(3, 32).empty(), "'4 bars' and '2 bars' in a cycle of two bars are not told apart ('%s', '%s')", note(2, 32).c_str(), note(3, 32).c_str());
        CHECK(note(2, 128).empty() && note(1, 16).empty() && note(8, 16).empty(), "a rung the cycle has room for, 'cycle' itself or the beat is given a note");
        s.ceiling = 2.0f;
        CHECK(note(8, 128) == "Energy: 2 bars", "ENERGY's own note is gone ('%s')", note(8, 128).c_str());
    }

    std::error_code ec;
    fs::remove_all(dir, ec);
    std::printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
