// CANYON - the instrument. One object: controls in, audio out.
#pragma once
#include <string>
#include <mutex>
#include <thread>

#include "Blocks.h"
#include "Tables.h"
#include "Tape.h"
#include "Voice.h"

namespace canyon {

// Something the instrument wants a human to know. Fixed size, lock free.
struct Note {
    enum Kind {
        Armed, Disarmed, Rolling, PassEnded, Printed, NothingWritten, Busy,
        Kept, KeepHold, Back, BackUndone, Started, Struck, Cycle, Muted, Unmuted,
        Chord,                                        // the chord moved, or the scale under it (voice: the degree; a: the scale)
        SessionAsk,                                   // PULSE was held: start or stop recording the session
        ClockFound, ClockLost, ClockStart, ClockStop, ClockContinue,  // another machine's clock (a = its tempo)
        BodyChosen                                    // a voice's RING was pressed: a is the body it has now (BodyAlt)
    };
    Kind kind = Cycle;
    int voice = -1;
    float a = 0.0f, b = 0.0f, c = 0.0f;
};

struct ControlEvent {
    // Abs: a fader or pot.  EncTicks: clicks of an endless knob.  EncPush / Btn: a press.
    // Set, Audition and Snapshot are for scripts, tests and the app shell. SessionRec tells the engine whether
    // the app is recording the session (so it can be shown). Clock*: MIDI clock from another machine; a tick's
    // time is when it arrived, in samples of the engine's own time.
    // Body: give voice id the body numbered value (BodyAlt), as a press of its RING knob would, by name and not by turn.
    enum Type : uint8_t { Abs, EncTicks, EncPush, Btn, Set, Audition, Snapshot, SessionRec, ClockTick, ClockStart, ClockStop, ClockContinue, Body };
    Type type = Abs;
    uint8_t down = 0;
    int16_t id = 0;       // parameter id; button id for Btn; voice for Audition
    float value = 0.0f;   // Abs: 0..1.  EncTicks: signed clicks (127 to the turn; parts of one allowed).
    double time = 0.0;    // seconds, any steady clock; used to read the speed of the hand
};

// The bottom of every tape fader is exactly the start of the strip, so a
// nudge cannot shave the attack off a sound parked there.
constexpr float kDeadZone = 0.04f;
// Where on its strip (0..1) a TAPE fader at a given height (0..1) puts the head.
inline float stripPos(float fader) { return clampf((fader - kDeadZone) / (1.0f - kDeadZone), 0.0f, 1.0f); }

// One thing for a MIDI clock to say, and when: in samples of the engine's own time, the moment the engine
// makes the sound it belongs with. A Start or Stop begins a new epoch: marks of an older one not yet said are void.
struct ClockMark {
    enum Kind : uint8_t { Tick, Start, Stop, Continue };
    Kind kind = Tick;
    uint32_t epoch = 0;
    double when = 0.0;
};

// A kept world: everything the endless knobs hold, plus the eight tapes.
struct Place {
    bool used = false;
    float kept[kNumParams] = {0};
    const TapeData* tape[kVoices] = {nullptr};
    uint8_t body[kVoices] = {0};      // each voice's body (BodyAlt)
};
// Seven places along the TRAIL pot, so that noon is one of them.
constexpr int kPlaces = 7;

// What a screen needs in order to draw the instrument. The audio thread fills
// one of these about sixty times a second; one other thread may collect them
// with popShown(). Nothing here is needed to play: it is for learning.
struct Shown {
    float value[kNumParams] = {0};    // every control's setting, 0..1 (TAPE: the fader itself)
    uint8_t seen[kNumParams] = {0};   // faders and pots: 0 until the hand has been felt since start
    // voices
    float cue[kVoices] = {0};         // where the head is parked on the strip, 0..1
    float pickupAt[kVoices] = {0};    // after a take the fader is loose until it comes here (-1: it has the tape)
    float gap[kVoices] = {0};         // sixteenths between this voice's strikes, as ENERGY has it now
    float loop16[kVoices] = {0};      // length of its echo loop now, in sixteenths
    float loopHz[kVoices] = {0};      // if the loop has melted into a note, its pitch; else 0
    float ret[kVoices] = {0};         // what the loop gives back each trip
    float t60[kVoices] = {0};         // how long the body rings, seconds
    uint8_t body[kVoices] = {0};      // which body the tape plays into (BodyAlt: 0 its own)
    uint32_t strikes[kVoices] = {0};  // strikes so far: a change is a flash
    uint8_t muted[kVoices] = {0};
    uint8_t timeLocked[kVoices] = {0};
    const TapeData* tape[kVoices] = {nullptr};   // read only; lives as long as the engine
    // the strip in record
    int8_t armed = -1;                // which voice, or -1
    uint8_t rolling = 0;
    int8_t recDir = 0;                // +1 forward, -1 laid backwards
    float recFrom = 0.0f, recEdge = 0.0f;   // the stretch this pass has covered so far
    // time and pitch
    uint8_t started = 0, choke = 0;
    float bpm = 120.0f, subHz = 48.0f;
    double pos16 = 0.0;               // sixteenths since the cycle's one
    int cycleTicks = 128;
    float ceiling = 5.0f, gear = 1.0f;
    uint8_t gearLocked = 1;
    float lean = 0.0f;                // tension held right now, 0..1
    // worlds
    uint8_t placeUsed[kPlaces] = {0};
    int8_t trailLo = -1, trailHi = -1;   // the kept places either side of TRAIL (-1: none kept)
    float trailMix = 0.0f;
    int8_t keepPlace = 0;             // where KEEP would put the world
    uint8_t keepHeld = 0, keepReady = 0;
    uint8_t backKnobs = 0, backTapes = 0, undo = 0;   // what BACK would drop; whether BACK again restores
    // output
    float glueDb = 0.0f, limitDb = 0.0f;
    // the session on tape (the app records; the engine only shows), and whose clock this is
    uint8_t sessionRec = 0;
    float sessionSeconds = 0.0f;
    uint8_t follow = 0;               // 0 Canyon's own pulse; 1 following another machine's clock; 2 following, and it has said Stop
    // when this picture was true (the engine's own count of samples), and how long a sixteenth is now, in samples:
    // with pos16 they say when any sixteenth is made, so lights elsewhere can be lined up with what is heard
    double at = 0.0, per16 = 6000.0;
    // harmony (v0.5): the scale the pot has picked, the degree the chord stands on, and which way home is nearer
    // (-1 FALL, +1 RISE, 2 either, 0 it is home); whether the kept worlds of v0.1 to v0.4 are on (they are not)
    uint8_t scale = kScaleHome, degree = 0;
    int8_t homeward = 0;
    uint8_t worlds = 0;
};

class Engine {
public:
    Engine();
    ~Engine();

    // Call once before audio starts. dataDir is where tapes and kept worlds live ("" = nowhere).
    void prepare(double sampleRate, const std::string& dataDir = "");
    // Run tape printing inline instead of on the worker (offline rendering, tests).
    void setSynchronous(bool s) { synchronous_ = s; }

    // ---- controls: any one thread, lock free ----
    void control(const ControlEvent& e) { ctl_.push(e); }
    void setAbs(int paramId, float v01, double time = 0.0) { control({ControlEvent::Abs, 0, (int16_t)paramId, v01, time}); }
    void encoderTicks(int paramId, float ticks, double time = 0.0) { control({ControlEvent::EncTicks, 0, (int16_t)paramId, ticks, time}); }
    void encoderPush(int paramId, bool down, double time = 0.0) { control({ControlEvent::EncPush, (uint8_t)(down ? 1 : 0), (int16_t)paramId, 0.0f, time}); }
    void button(int btn, bool down, double time = 0.0) { control({ControlEvent::Btn, (uint8_t)(down ? 1 : 0), (int16_t)btn, 0.0f, time}); }
    // Put any control at a value outright (stepped ones take their position number).
    void setValue(int paramId, float v, double time = 0.0) { control({ControlEvent::Set, 0, (int16_t)paramId, v, time}); }
    // One strike of one voice, now, whether or not the pulse is running.
    void audition(int voice) { control({ControlEvent::Audition, 0, (int16_t)voice, 0.0f, 0.0}); }
    // Ask for the session to be written to disk (cheap; the worker does it).
    void requestSnapshot() { control({ControlEvent::Snapshot, 0, 0, 0.0f, 0.0}); }
    // The app records the session (PULSE held asks for it: Note::SessionAsk); this tells the engine so it can be shown.
    void sessionRecording(bool on) { control({ControlEvent::SessionRec, (uint8_t)(on ? 1 : 0), 0, 0.0f, 0.0}); }

    // ---- MIDI clock ----
    // Out: with this on (set before audio starts) the engine says when each of the 24 ticks to the beat falls, and
    // when time starts again; one other thread collects them with popClock() and sends them at those moments.
    void setClockOut(bool on) { clockOut_ = on; }
    bool popClock(ClockMark& m) { return clockQ_.pop(m); }
    // In: with this on (set before audio starts) the pulse follows the ticks it is given. atSample is the moment
    // the tick arrived, in samples of the engine's own time (the app knows how its clock and the engine's lie).
    void setFollow(bool on) { follow_ = on; }
    void clockTick(double atSample) { control({ControlEvent::ClockTick, 0, 0, 0.0f, atSample}); }
    void clockStart() { control({ControlEvent::ClockStart, 0, 0, 0.0f, 0.0}); }
    void clockStop() { control({ControlEvent::ClockStop, 0, 0, 0.0f, 0.0}); }
    void clockContinue() { control({ControlEvent::ClockContinue, 0, 0, 0.0f, 0.0}); }
    // How long after the engine makes a sample it is heard (the sound card's buffers), in samples: a followed
    // clock is anticipated by this much, so Canyon lands with the other machine and not behind it.
    void setLatencySamples(double n) { comp_ = n; }
    bool following() const { return slaved_; }

    // ---- audio thread ----
    // in may be null. Mono input, stereo output.
    void process(const float* in, float* outL, float* outR, int frames);

    // ---- watchers (approximate when read from another thread; for status only) ----
    bool popNote(Note& n) { return notes_.pop(n); }
    bool popShown(Shown& s) { return shownQ_.pop(s); }   // one reader only
    float param(int id) const { return value_[id]; }
    int steppedIndex(int id) const;
    static int steppedIndexOf(int id, float value);
    float bpm() const { return bpm_; }
    float subHz() const { return subHz_; }
    bool started() const { return started_; }
    int armedVoice() const { return rec_.st != Rec::Idle ? rec_.voice : -1; }
    bool rolling() const { return rec_.st == Rec::Rolling; }
    bool muted(int v) const { return voices_[v].muted; }
    bool placeUsed(int i) const { return places_[i].used; }
    int scale() const { return scaleIdx_ < 0 ? kScaleHome : scaleIdx_; }
    int degree() const { return degree_; }
    const Chord& chord() const { return chordNow_; }
    // The kept worlds along TRAIL, with KEEP and BACK (v0.1 to v0.4). Off since v0.5: that pot and those buttons
    // are SCALE, RISE and FALL. The code is still here, and its tests run with this on. Set before audio starts.
    void setWorlds(bool on) { worlds_ = on; }
    float cue(int v) const { return voices_[v].strip.cue01(); }
    uint32_t worldVersion() const { return worldVersion_.load(std::memory_order_relaxed); }
    float gainReductionDb() const { return master_.gainReductionDb(); }
    float limiterDb() const { return master_.limiterDb(); }
    static const char* paramName(int id);
    static bool paramIsEncoder(int id);
    static bool paramIsStepped(int id, int* steps = nullptr);
    static bool isKept(int id);

    // ---- tapes and worlds: call before audio starts ----
    // bpmRecorded is the tempo the audio belongs to (0 = the tempo now); tape speed follows the pulse from there.
    void setTapeFromAudio(int voice, const float* mono, size_t frames, double fileRate, float bpmRecorded = 0.0f);
    // The same while Canyon plays: a sound from a file onto a voice's strip, from one other thread (never the audio
    // thread; one caller at a time). The strip takes it at once, as it takes a finished take. False: there was no
    // room to hand it over (try again), or nothing to lay on.
    bool loadTapeNow(int voice, const float* mono, size_t frames, double fileRate, float bpmRecorded = 0.0f);
    // What is on a voice's strip now, as sound at the engine's rate (for saving a set). Any thread but the audio thread.
    bool copyTape(int voice, std::vector<float>& mono) const;
    bool loadReel(const std::string& dir);
    bool saveSession();
    bool loadSession();
    const TapeData* voiceTape(int v) const { return voices_[v].strip.tape(); }
    void setMasterTrim(float g) { master_.setTrim(g); }
    // Tools only: hear one voice alone (-1 = all). The others still run, so the kick still ducks it.
    void setSolo(int v) { solo_ = v; }
    // which body voice v plays into now (BodyAlt); any thread, a moment's staleness aside
    int bodyOf(int v) const { return v >= 0 && v < kVoices ? voices_[v].dsp.body() : 0; }

private:
    struct Event {
        enum Kind : uint8_t { Strike, Ghost, Damp, Duck };
        double when; float vel; Kind kind; uint8_t rung;
    };
    struct Voice {
        TapeStrip strip;
        EchoLoop echo;
        VoiceDsp dsp;
        Lpg lpg;
        Leveller lev;
        Event q[64];
        int qn = 0;
        bool muted = false;
        // the hand on the fader
        float faderPos = 0.0f;                // where on the strip the fader says the head is
        float fFrom = 0.0f, fTo = 0.0f;
        double fStart = 0.0, fDur = 1.0, fLast = -1.0;
        bool faderSeen = false;
        bool pickup = false;                  // after a take: the fader does nothing until parked at pickupAt
        float pickupAt = 0.0f;
        int printsPending = 0;
        // what a strike sets going
        int stepsLeft = 0;                    // LINE: echoes still to climb
        double stepTimer = 0.0;
        float bendA = 0.0f, bendB = 0.0f, bendDecA = 0.999f, bendDecB = 0.9999f;   // GROUND: the sweep, fast part and slow part
        bool bending = false;
        float press = 0.0f, pressDec = 0.999f;   // a hard touch presses the tape closer for a moment (octaves)
        // control-rate results
        VoiceTune tune;
        double delaySamples = 18000.0;
        float gap = 4.0f;                     // sixteenths between this voice's strikes, as ENERGY has it now
        float g = 0.0f;                       // what the loop returns each trip
        float direct = 1.0f, echoPres = 1.0f, restHz = 18000.0f;
        float head2 = 0.0f, head3 = 0.0f;
        float send = 0.0f, duckDepth = 0.0f, wowE = 1.0f, wowS = 1.0f;
        float timeLocked = 0.0f;
        bool melt = false;                    // the loop is fast enough to be a note
        const TapeData* nextTape = nullptr;   // swap in on the next strike
    };

    void drainControls();
    void drainResults();
    void applyAbs(int id, float v, double time);
    void applyTicks(int id, float ticks);
    void applyPush(int id, bool down);
    void applyButton(int btn, bool down);
    void setStepped(int id, int index);
    void updateControlRate();
    void restartTime();
    void clockIn(const ControlEvent& e);
    void slave();
    void scheduleTick(long long k, double T);
    void schedule(int v, double when, float vel, Event::Kind kind, int rung);
    void fire(int v, const Event& e);
    void levelTape(int voice, TapeData* t);
    // tape
    void faderMoved(int v, float raw, double time);
    void recMove(int v, float prev, float pos, bool known);
    void arm(int v);
    void disarm();
    void startPass(int v, int dir, float from, float pos);
    void finishPass();
    Capture* freeCapture();
    // worlds
    bool trailAt(float u, int& lo, int& hi, float& mix, float& pos) const;
    void applyTrail(float u, bool forceTapes);
    void publish();
    void keep();
    void back();
    void snapshot();
    void note(Note::Kind k, int voice = -1, float a = 0, float b = 0, float c = 0) { notes_.push({k, voice, a, b, c}); }
    void workerLoop();
    void runPrint(PrintJob job);
    void setDefaults();
    float glide(const Voice& V) const;
    float hand(int gp) const { return smooth_[globalParamId(gp)]; }

    // ---- state ----
    double fs_ = 48000.0;
    std::string dataDir_;
    bool synchronous_ = false;
    long long clock_ = 0;
    int ctlCount_ = 0;
    int solo_ = -1;

    float value_[kNumParams] = {0};     // what each control currently means, 0..1
    float base_[kNumParams] = {0};      // where the trail says the kept ones should be
    float smooth_[kNumParams] = {0};    // slewed copy used by the audio
    float slew_[kNumParams] = {0};      // per control tick; hand controls glide, knobs step
    float glideOff_[kNumParams] = {0};  // first touch: the gap to the real position closes over a beat
    bool seen_[kNumParams] = {false};
    double lastAbsTime_[kNumParams] = {0};

    Voice voices_[kVoices];
    VoiceDsp ref_[kVoices];             // offline copies, for levelling a take (worker and setup only)
    Space space_;
    Rumble rumble_;
    Master master_;
    Rng hissRng_{0xCA17B0u};
    // the kick pushes the rest down from its trigger, not from its sound
    float duck_ = 0.0f, duckPeak_ = 0.0f, duckAtk_ = 0.01f, duckDec_ = 0.999f;
    int duckHold_ = 0;
    // bodies hearing each other (only when HEAT is nearly full), and tiring of it
    OnePole sympLp_, sympHp_;
    float sympPrev_ = 0.0f, sympGain_ = 0.0f, sympEnv_ = 0.0f;
    float lowsEnv_ = 0.0f, relax_ = 0.0f;
    float wowAll_ = 1.0f, rumbleGain_ = 0.0f, spaceSend_ = 0.0f, retDuck_ = 0.0f;
    float chokeGain_ = 1.0f, chokeTarget_ = 1.0f;
    bool chokeHeld_ = false;

    // the clock
    bool started_ = false;
    float bpm_ = 120.0f, bpmTarget_ = 120.0f, subHz_ = 48.0f;
    double tickPeriod_ = 6000.0, schedTime_ = 0.0;   // time of the next tick to be scheduled (one tick ahead of the sound)
    long long schedTick_ = 0;
    int cycleTicks_ = 64;
    float ceiling_ = 6.0f, gear_ = 1.0f, gearLocked_ = 1.0f;
    float tensionE_ = 0.0f;
    double schedPeriod_ = 6000.0;          // samples between sixteenths as they are being laid out (the followed clock's, when following)
    // MIDI clock out
    bool clockOut_ = false;
    uint32_t clockEpoch_ = 0;
    // MIDI clock in: a second-order loop on the ticks as they arrive
    bool follow_ = false, slaved_ = false, extHold_ = false, extStartPending_ = false, extGrid_ = false;
    double extT_ = 0.0, extP_ = 0.0, extRaw_ = -1.0e18, comp_ = 0.0;   // the last tick as believed, the tick period, the last as it arrived
    long long extN_ = 0, extBase_ = 0, extOff_ = 0, extStopN_ = 0, extLastAt_ = 0;   // tick count; the master's one; Canyon's sixteenth 0
    int extSeen_ = 0;                      // ticks since the clock (re)appeared
    // the session recorder's state, as the app has told it
    bool sessionRec_ = false;
    long long sessionRecStart_ = 0;

    // recording: one strip at a time
    struct Rec {
        int voice = -1;
        enum State { Idle, Armed, Rolling } st = Idle;
        Capture* cap = nullptr;
        long long armedAt = 0, start = 0, lastMove = 0;
        int dir = 0;             // +1 forward, -1 laid backwards
        float from = 0.0f;       // where this pass began
        float edge = 0.0f;       // the furthest it has reached
        float takeLo = 1.0f;     // lowest point any pass of this arming has written
        int passes = 0;          // printed since arming: the first replaces, later ones layer
        bool endReached = false;
        bool moved = false;      // the tape has moved since arming
    } rec_;
    Capture caps_[2];
    OnePole monitorHp_;
    // hold to arm, hold to keep
    int holdId_ = -1;            // the knob being held down (a parameter id), or -1
    long long holdStart_ = 0;
    bool holdTurned_ = false;
    bool keepDown_ = false, keepReady_ = false, keepTrailMoved_ = false;
    long long keepStart_ = 0;

    // worlds
    Place places_[kPlaces];
    float trailU_ = 0.0f;
    bool worlds_ = false;
    // harmony
    int scaleIdx_ = -1, degree_ = 0;        // (-1: the pot has not been read yet)
    bool fallDown_ = false, riseDown_ = false;
    Chord chordNow_ = bareFifths();
    void walk(int dir);
    int trailLo_ = -1, trailHi_ = -1, trailSide_ = 0;
    // The tape the trail last asked each strip for (as base_ is for the knobs). A strip follows the trail only
    // when the trail itself asks for another tape there: a take made since rides along until BACK, as a turned knob does.
    const TapeData* baseTape_[kVoices] = {nullptr};
    uint8_t baseBody_[kVoices] = {0};   // the bodies the trail chose last
    const TapeData* homeTape_[kVoices] = {nullptr};
    float homeKept_[kNumParams] = {0};
    float undo_[kNumParams] = {0};
    const TapeData* undoTape_[kVoices] = {nullptr};
    bool undoValid_ = false;
    std::atomic<uint32_t> worldVersion_{0};
    int shownCount_ = 0;
    uint32_t strikes_[kVoices] = {0};

    // threads
    struct Job { enum Kind { Print, Persist } kind = Print; PrintJob print; int place = 0; Place placeCopy; };
    struct Result { PrintResult r; Capture* cap = nullptr; };
    Spsc<ControlEvent, 4096> ctl_;
    Spsc<Note, 512> notes_;
    Spsc<Shown, 8> shownQ_;
    Spsc<ClockMark, 1024> clockQ_;
    Spsc<Job, 64> jobs_;
    Spsc<Result, 64> results_;
    struct Loaded { int voice = 0; TapeData* tape = nullptr; };
    Spsc<Loaded, 32> loads_;                 // tapes laid on from files while it plays (loadTapeNow)
    std::mutex offline_;                     // levelling a tape and owning it: the worker and loadTapeNow, one at a time
    std::thread worker_;
    std::atomic<bool> running_{false};
    std::vector<TapeData*> allTapes_;        // owned here, freed at shutdown (worker and setup only)
    TapeData* lastPrinted_[kVoices] = {nullptr};   // worker's view: the newest pass of each voice
};

} // namespace canyon
