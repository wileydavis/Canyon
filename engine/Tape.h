// CANYON - the strip of tape. One per voice. It is the only sound source.
//
// A strip is a fixed buffer in the *position* domain: kTapeSeconds of audio at
// full rate. Recording slowly squeezes more time into the same buffer, so the
// top end goes; that is the whole fidelity law, and it falls out of the data
// structure instead of being simulated.
#pragma once
#include "Dsp.h"

namespace canyon {

constexpr double kTapeSeconds = 2.0;       // length of a strip at full fidelity
constexpr double kMaxTakeSeconds = 64.0;   // longest pass the hand may take
constexpr int kMaxRecordEvents = 8192;

// A stretch of tape and the speed it should be played at.
struct TapeSpan {
    int x0, x1;     // [x0, x1) in strip samples
    float rate;     // strip samples per output sample, at the tempo it was recorded
    float bpm;      // tempo when it was recorded (one capstan: tempo is tuning)
};

struct TapeData {
    int n = 0;
    std::vector<float> sig;         // what has been recorded
    std::vector<TapeSpan> spans;    // sorted, covering [0, n)
    std::vector<int> onsets;        // where attacks begin; a strike near one falls into it
    float gain = 1.0f;              // set when the tape is committed, so any sound sits at its voice's level
};

TapeData* makeBlankTape(int n, float bpm);
TapeData* cloneTape(const TapeData* t);
// Find the attacks on a strip (worker or setup only; allocates).
void findOnsets(TapeData& t, double fs);
// Lay a finished piece of audio onto a blank strip from the start, as if it had
// been recorded with a perfectly steady hand. Longer than the strip holds at
// full fidelity means it is squeezed and loses top end, like any slow pass.
TapeData* tapeFromAudio(const float* mono, size_t frames, double audioRate, double fs, float bpm);

// What the audio thread hands to the worker when a pass ends.
struct RecordEvent { double time; float pos; };   // seconds from capture start; fader 0..1
struct Capture {
    std::vector<float> raw;                  // input, mono, preallocated
    size_t len = 0;
    std::vector<RecordEvent> events;         // preallocated
    int nEvents = 0;
    std::atomic<bool> busy{false};
};

struct PrintJob {
    int voice = 0;
    const TapeData* old = nullptr;
    Capture* cap = nullptr;
    double fs = 48000.0;
    float bpm = 120.0f;
    float keepOld = 0.0f;    // sound on sound: how much of the old layer survives
    int dir = 0;             // +1: only the upward stroke prints, -1: only the downward, 0: both
    bool chain = false;      // print on top of this voice's previous pass, which is still on its way
};

struct PrintResult {
    TapeData* tape = nullptr;
    int voice = 0;
    float seconds = 0.0f;       // length of the pass
    float bandwidthHz = 0.0f;   // top end that survived
    float coverage = 0.0f;      // fraction of the strip written
    bool reversed = false;
    bool wroteAnything = false;
};

// Runs on the worker thread. Allocates. Never call from the audio thread.
PrintResult printTape(const PrintJob& job);

// Real-time side: reads the strip for strikes and for the hand.
class TapeStrip {
public:
    void prepare(double fs, uint32_t seed);
    void setTape(const TapeData* t);
    const TapeData* tape() const { return tape_; }

    // The fader. Position 0..1 along the strip. The reels follow it with inertia:
    // they are grabbed in about 30 ms and coast to rest over coastSeconds.
    void setCueTarget(float pos01) { cueTarget_ = clampf(pos01, 0.0f, 1.0f); }
    void snapCue(float pos01);
    // Lift the tape off the play head: whatever is sounding fades in a few milliseconds.
    void release();
    void setCoast(float coastSeconds);
    // DRIFT lets the head wander a little from where it was left (strip fraction, signed).
    void setWalk(float w) { walk_ = w; }
    float cue01() const { return n_ > 1 ? (float)(spos_ / (double)(n_ - 1)) : 0.0f; }

    // A strike: play from where the head was left. spinSeconds is how long the
    // transport takes to come up to speed (0 = it is already running);
    // overshootOct is a yank that starts fast and settles in 30 ms.
    void strike(float velocity, float spinSeconds, float overshootOct);
    // Print-through: a faint, dull copy from the same place, on its own head, so it never cuts the real pass.
    void ghost(float velocity);

    // One sample of tape: strikes plus scrub. bpm is the capstan now.
    float tick(float bpm, float wow, float hiss);

    bool anyReaderOn() const { return r_[0].on || r_[1].on || r_[2].on; }

private:
    struct Reader {
        bool on = false;
        double pos = 0.0;
        float gain = 0.0f, fade = 0.0f, fadeInc = 0.0f;
        float spd = 1.0f, spdCoef = 1.0f;
        int span = 0;
        int life = 0;          // print-through only: samples left before it fades
        OnePole lp;
        Biquad aa1, aa2;       // a slow take holds less than the full band: keep the images out
        bool aa = false, aaPending = false;
    };
    float readSig(double pos) const;
    float readNoise(double pos) const;
    float rateAt(double pos, int& spanIdx, float bpm) const;

    const TapeData* tape_ = nullptr;
    std::vector<float> noise_;
    int n_ = 0;
    double fs_ = 48000.0;
    Reader r_[3];   // two for strikes (one fading out under the other), one for print-through
    // scrub
    float cueTarget_ = 0.0f;
    double spos_ = 0.0, svel_ = 0.0, coast_ = 7200.0, grab_ = 0.0007;
    float walk_ = 0.0f;
    int sspan_ = 0;
    OnePole scrubLp_;
    float scrubAmp_ = 0.0f;
};

} // namespace canyon
