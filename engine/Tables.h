// CANYON - the fixed facts of the instrument: voices, ladders, ratios, curves.
#pragma once
#include "Dsp.h"

namespace canyon {

constexpr int kVoices = 8;
enum VoiceId { GROUND = 0, KNOCK, SNAP, DUST, DEEP, BED, LINE, HAZE };

// ----------------------------------------------------------------------------
// Parameters. Every physical control maps to exactly one of these.
// ----------------------------------------------------------------------------
enum VoiceParam { VP_WHEN = 0, VP_TAPE, VP_TIME, VP_RETURN, VP_RING, VP_PRESENCE, VP_COUNT };
enum GlobalParam {
    GP_PULSE = 0, GP_ROOT, GP_SHADE, GP_CYCLE,          // clicking knobs
    GP_ENERGY, GP_WEIGHT, GP_LIGHT, GP_TENSION,         // long faders
    GP_FEEL, GP_GEAR, GP_DRIFT, GP_TRAIL,               // pots (GP_TRAIL is SCALE since v0.5)
    GP_TOUCH, GP_HEAT, GP_SPACE, GP_MEMORY,             // short faders
    GP_COUNT
};
enum Button { BTN_STRIKE = 0, BTN_CHOKE, BTN_BACK, BTN_KEEP, BTN_COUNT };
// Since v0.5 the pot that was TRAIL picks the scale, and the buttons that were BACK and KEEP walk the chord down
// and up it. (The old names are still the kept worlds', which are switched off: Engine::setWorlds.)
constexpr int GP_SCALE = GP_TRAIL, BTN_FALL = BTN_BACK, BTN_RISE = BTN_KEEP;

constexpr int kNumParams = kVoices * VP_COUNT + GP_COUNT;
inline int voiceParamId(int voice, int vp) { return voice * VP_COUNT + vp; }
inline int globalParamId(int gp) { return kVoices * VP_COUNT + gp; }

// ----------------------------------------------------------------------------
// Rhythm.
// ----------------------------------------------------------------------------
// Levels of the bar. Period in sixteenth-note ticks; level 0 is the cycle.
constexpr int kLevels = 8;
inline int levelPeriod(int level, int cycleTicks) {
    static const int p[kLevels] = {0, 64, 32, 16, 8, 4, 2, 1};
    if (level <= 0) return cycleTicks;
    return std::min(p[level], cycleTicks);
}

// WHEN ladder: 13 positions.
struct WhenPos { int level; bool off; const char* name; };
constexpr int kWhenCount = 13;
inline const WhenPos& whenPos(int i) {
    static const WhenPos t[kWhenCount] = {
        {-1, false, "off"},
        {0, false, "cycle"}, {1, false, "4 bars"}, {2, false, "2 bars"}, {3, false, "1 bar"},
        {3, true, "1 bar off"}, {4, false, "half"}, {4, true, "half off"},
        {5, false, "beat"}, {5, true, "beat off"}, {6, false, "eighth"}, {6, true, "eighth off"},
        {7, false, "sixteenth"}};
    return t[std::clamp(i, 0, kWhenCount - 1)];
}

// How loud a voice strikes at a given tick (0 = no strike).
// ceiling is ENERGY expressed as a level, 0..7, fractional between levels.
inline float hitGain(int level, bool off, long long tick, float ceiling, int cycleTicks) {
    if (level < 0) return 0.0f;
    long long t = ((tick % cycleTicks) + cycleTicks) % cycleTicks;
    if (!off) {
        for (int l = 0; l <= level; ++l) {
            int p = levelPeriod(l, cycleTicks);
            if (t % p == 0) {
                if (l == 0) return 1.0f;
                return clampf(ceiling - (float)(l - 1), 0.0f, 1.0f);
            }
        }
        return 0.0f;
    }
    auto pat = [&](int l) {
        int p = levelPeriod(l, cycleTicks);
        if (p < 2) return false;
        return (t % p) == (p / 2);
    };
    int a = std::min((int)std::floor(ceiling), level);
    if (a >= level) return pat(level) ? 1.0f : 0.0f;
    float f = ceiling - (float)a;
    float g = 0.0f;
    if (pat(a)) g = std::max(g, 1.0f - f);
    if (pat(a + 1)) g = std::max(g, f);
    return g;
}

// The coarsest level of the bar a tick belongs to: 0 = the cycle's one ... 7 = a sixteenth.
inline int tickRung(long long tick, int cycleTicks) {
    long long t = ((tick % cycleTicks) + cycleTicks) % cycleTicks;
    for (int l = 0; l < kLevels; ++l) if (t % levelPeriod(l, cycleTicks) == 0) return l;
    return kLevels - 1;
}

// How far apart a voice's strikes are right now, in sixteenths. ENERGY moves
// it smoothly: this is what lets the echoes reach exactly as far as the next strike.
inline float strikeGap(int level, float ceiling, int cycleTicks) {
    if (level < 0) return (float)cycleTicks;
    float L = std::min((float)level, std::min(ceiling, 7.0f));
    int a = (int)std::floor(L);
    float f = L - (float)a;
    float pa = (float)levelPeriod(a, cycleTicks), pb = (float)levelPeriod(std::min(a + 1, kLevels - 1), cycleTicks);
    return pa * std::pow(pb / pa, f);
}

// ENERGY as a level of the bar. The beat has a wide flat spot at two thirds
// of the travel, because four to the floor is home; the top tenth goes one
// rung deeper than any voice asked for.
inline float energyCeiling(float e) {
    struct Pt { float x, y; };
    static const Pt p[] = {{0.0f, 0.0f}, {0.34f, 3.0f}, {0.60f, 5.0f}, {0.68f, 5.0f}, {0.90f, 7.0f}, {1.0f, 8.0f}};
    e = clampf(e, 0.0f, 1.0f);
    for (int i = 0; i < 5; ++i)
        if (e <= p[i + 1].x) return p[i].y + (p[i + 1].y - p[i].y) * (e - p[i].x) / (p[i + 1].x - p[i].x);
    return 8.0f;
}

// TIME: echo loop length in sixteenths, sticky at clean ratios.
// Twos and threes, and three places for five: an echo five sixteenths long
// makes a motif against the bar instead of a train along it.
constexpr int kTimeSpots = 17;
inline const float* timeSpots() {
    static const float s[kTimeSpots] = {0.25f, 0.5f, 2.0f / 3.0f, 0.75f, 1.0f, 4.0f / 3.0f, 1.5f,
                                        2.0f, 2.5f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f, 10.0f, 12.0f, 16.0f};
    return s;
}
inline float timeRaw(float p) { return 0.25f * std::pow(2.0f, 6.0f * clampf(p, 0.0f, 1.0f)); }
inline float timeParamFor(float sixteenths) { return clampf(std::log2(sixteenths / 0.25f) / 6.0f, 0.0f, 1.0f); }
// Plateaus around each clean ratio; smooth travel between them.
inline float timeSticky(float p, float* lockedOut = nullptr) {
    float lr = std::log2(timeRaw(p));
    const float* s = timeSpots();
    int best = 0; float bd = 1e9f;
    for (int i = 0; i < kTimeSpots; ++i) { float d = std::fabs(lr - std::log2(s[i])); if (d < bd) { bd = d; best = i; } }
    float ls = std::log2(s[best]);
    // half-width of the plateau: a third of the distance to the nearer neighbour, capped
    float nb = 1e9f;
    if (best > 0) nb = std::min(nb, ls - std::log2(s[best - 1]));
    if (best < kTimeSpots - 1) nb = std::min(nb, std::log2(s[best + 1]) - ls);
    float w = std::min(nb * 0.33f, 0.09f);
    float d = lr - ls;
    float ad = std::fabs(d);
    if (lockedOut) *lockedOut = ad <= w ? 1.0f : 0.0f;
    if (ad <= w) return s[best];
    // outside the plateau, remap so travel stays continuous
    float half = nb * 0.5f;
    if (ad >= half || half <= w) return std::pow(2.0f, lr);
    float t = (ad - w) / (half - w);
    float nd = t * half;
    return std::pow(2.0f, ls + (d > 0 ? nd : -nd));
}
inline float timeNearestSpotParam(float p) {
    float lr = std::log2(timeRaw(p));
    const float* s = timeSpots();
    int best = 0; float bd = 1e9f;
    for (int i = 0; i < kTimeSpots; ++i) { float d = std::fabs(lr - std::log2(s[i])); if (d < bd) { bd = d; best = i; } }
    return timeParamFor(s[best]);
}

// GEAR: one pot for the speed of every echo loop. Each ratio is a flat spot you
// can find without looking; noon is the widest. Between flats the ratio glides.
inline float gearSticky(float p, float* lockedOut = nullptr) {
    struct Flat { float lo, hi, ratio; };
    static const Flat fl[] = {
        {0.000f, 0.030f, 0.5f},  {0.130f, 0.170f, 2.0f / 3.0f}, {0.260f, 0.300f, 0.75f},
        {0.430f, 0.570f, 1.0f},  {0.630f, 0.665f, 1.5f},        {0.710f, 0.745f, 2.0f},
        {0.775f, 0.800f, 3.0f},  {0.830f, 0.860f, 4.0f},        {0.885f, 0.905f, 8.0f},
        {0.925f, 0.945f, 16.0f}, {0.960f, 0.975f, 32.0f},       {0.992f, 1.000f, 64.0f}};
    const int n = sizeof(fl) / sizeof(fl[0]);
    p = clampf(p, 0.0f, 1.0f);
    for (int i = 0; i < n; ++i) {
        if (p <= fl[i].hi) {
            if (p >= fl[i].lo || i == 0) { if (lockedOut) *lockedOut = 1.0f; return fl[i].ratio; }
            float t = (p - fl[i - 1].hi) / (fl[i].lo - fl[i - 1].hi);
            if (lockedOut) *lockedOut = 0.0f;
            float la = std::log2(fl[i - 1].ratio), lb = std::log2(fl[i].ratio);
            return std::pow(2.0f, la + (lb - la) * t);
        }
    }
    if (lockedOut) *lockedOut = 1.0f;
    return fl[n - 1].ratio;
}

// A control whose middle means "leave it alone" gets a wide flat middle, so a
// hand can come back to neutral without looking.
inline float centreFlat(float x, float half = 0.07f) {
    x = clampf(x, 0.0f, 1.0f);
    if (x < 0.5f - half) return 0.5f * x / (0.5f - half);
    if (x > 0.5f + half) return 0.5f + 0.5f * (x - 0.5f - half) / (0.5f - half);
    return 0.5f;
}

constexpr int kCycleCount = 7;
inline int cycleBars(int i) { static const int b[kCycleCount] = {1, 2, 4, 8, 16, 32, 64}; return b[std::clamp(i, 0, kCycleCount - 1)]; }

// ----------------------------------------------------------------------------
// Pitch. One clock: the sub root is the beat rate times 24 (48 Hz at 120 BPM).
// ----------------------------------------------------------------------------
constexpr float kSubMultiple = 24.0f;
constexpr int kRootCount = 12;
constexpr int kRootHome = 5;
// Pure fifths either side of home, folded so the sub stays in kick territory.
inline float rootRatio(int i) {
    static const float r[kRootCount] = {
        1.053498f,  // -5
        1.580247f,  // -4
        1.185185f,  // -3
        0.888889f,  // -2
        1.333333f,  // -1
        1.0f,       //  0 home
        1.5f,       // +1
        1.125f,     // +2
        0.84375f,   // +3
        1.265625f,  // +4
        0.949219f,  // +5
        1.423828f}; // +6
    return r[std::clamp(i, 0, kRootCount - 1)];
}

// RING: below this much of its travel the body fades out, until at the bottom there is none: the tape and its echo
// alone. (For a voice on the tape, or anything else that wants no ringing.) Above it RING is the body's ring time.
constexpr float kBodyOut = 0.1f;

// ---------------------------------------------------------------------------
// Scales, and the chords that stand on them (v0.5)
// ---------------------------------------------------------------------------
// Harmony has four parts. ROOT is the key: where home is. SCALE (the pot) is the scale built on it. RISE and FALL
// walk a chord up and down that scale, one degree a press. SHADE is how the chord on that degree is filled in.
//
// Seven scales along the pot, dark to bright, each one note away from the one beside it, Dorian at noon.
// r: each degree against the key, in pure intervals. semi: the same in semitones, which is what tells a minor
// third from a major one.
constexpr int kScaleCount = 7;
constexpr int kScaleHome = 3;
struct Scale { const char* name; float r[7]; int semi[7]; };
inline const Scale& scaleAt(int i) {
    static const Scale s[kScaleCount] = {
        {"Hijaz",      {1.0f, 16.0f / 15.0f, 5.0f / 4.0f, 4.0f / 3.0f, 1.5f, 8.0f / 5.0f, 16.0f / 9.0f},     {0, 1, 4, 5, 7, 8, 10}},
        {"Phrygian",   {1.0f, 16.0f / 15.0f, 6.0f / 5.0f, 4.0f / 3.0f, 1.5f, 8.0f / 5.0f, 16.0f / 9.0f},     {0, 1, 3, 5, 7, 8, 10}},
        {"Aeolian",    {1.0f, 9.0f / 8.0f,   6.0f / 5.0f, 4.0f / 3.0f, 1.5f, 8.0f / 5.0f, 16.0f / 9.0f},     {0, 2, 3, 5, 7, 8, 10}},
        {"Dorian",     {1.0f, 9.0f / 8.0f,   6.0f / 5.0f, 4.0f / 3.0f, 1.5f, 5.0f / 3.0f, 16.0f / 9.0f},     {0, 2, 3, 5, 7, 9, 10}},
        {"Mixolydian", {1.0f, 9.0f / 8.0f,   5.0f / 4.0f, 4.0f / 3.0f, 1.5f, 5.0f / 3.0f, 16.0f / 9.0f},     {0, 2, 4, 5, 7, 9, 10}},
        {"Ionian",     {1.0f, 9.0f / 8.0f,   5.0f / 4.0f, 4.0f / 3.0f, 1.5f, 5.0f / 3.0f, 15.0f / 8.0f},     {0, 2, 4, 5, 7, 9, 11}},
        {"Lydian",     {1.0f, 9.0f / 8.0f,   5.0f / 4.0f, 45.0f / 32.0f, 1.5f, 5.0f / 3.0f, 15.0f / 8.0f},   {0, 2, 4, 6, 7, 9, 11}}};
    return s[std::clamp(i, 0, kScaleCount - 1)];
}
// How many semitones lie between degree d of a scale and the degree `steps` scale steps above it.
inline int scaleSpan(const Scale& s, int d, int steps) {
    const int a = ((d % 7) + 7) % 7, b = (a + steps) % 7;
    return (s.semi[b] - s.semi[a] + 12) % 12;
}
// A chord stands on a degree if the scale has a perfect fifth above it. Every voice leans on that fifth, so the
// one or two degrees of each scale without it (the diminished one, Hijaz's augmented one) are walked past.
inline bool degreeStands(const Scale& s, int d) { return scaleSpan(s, d, 4) == 7; }
inline int standingCount(const Scale& s) { int n = 0; for (int d = 0; d < 7; ++d) n += degreeStands(s, d) ? 1 : 0; return n; }
// The next degree a chord stands on, walking up (+1) or down (-1); the scale goes round.
inline int walkFrom(const Scale& s, int d, int dir) {
    for (int i = 0; i < 7; ++i) { d = (((d + dir) % 7) + 7) % 7; if (degreeStands(s, d)) break; }
    return d;
}
// Which way home is nearer from a degree, in presses: -1 FALL, +1 RISE, 2 either, 0 it is home.
inline int homeward(const Scale& s, int d) {
    if (d == 0) return 0;
    int up = 0, down = 0;
    for (int x = d; x != 0 && up < 8; ++up) x = walkFrom(s, x, +1);
    for (int x = d; x != 0 && down < 8; ++down) x = walkFrom(s, x, -1);
    return up == down ? 2 : (up < down ? 1 : -1);
}

// SHADE: how the chord on that degree is filled in. Home is bare fifths, which is the same on every degree of
// every scale. To the left the chord hangs open, with a second or a fourth where its third would be, so it is
// neither major nor minor; to the right it is filled in, with its third as the scale has it. The far side of
// each adds one more tone on top. A chord is tuned pure against its own root, whatever the degree.
//   r[0] the root, r[1] the colour, r[2] the fifth, r[3] the tone on top (or the octave): the voices count on that order.
constexpr int kShadeCount = 9;
constexpr int kShadeHome = 4;
struct Chord { int n; float r[4]; const char* name; };
inline const Chord& bareFifths() {
    static const Chord c = {2, {1.0f, 1.5f, 2.0f, 3.0f}, "bare fifths"};
    return c;
}
inline const char* shadeName(int i) {
    static const char* n[kShadeCount] = {"seventh sus four", "seventh sus two", "sus four", "sus two", "bare fifths",
                                         "triad", "sixth", "seventh", "add nine"};
    return n[std::clamp(i, 0, kShadeCount - 1)];
}
inline Chord chordOn(const Scale& s, int degree, int shade) {
    shade = std::clamp(shade, 0, kShadeCount - 1);
    if (shade == kShadeHome) return bareFifths();
    const int d = ((degree % 7) + 7) % 7;
    auto second = [&] { const int k = scaleSpan(s, d, 1); return k <= 1 ? 16.0f / 15.0f : (k == 2 ? 9.0f / 8.0f : 7.0f / 6.0f); };
    auto third = [&] { return scaleSpan(s, d, 2) <= 3 ? 6.0f / 5.0f : 5.0f / 4.0f; };
    auto fourth = [&] { const int k = scaleSpan(s, d, 3); return k <= 4 ? 5.0f / 4.0f : (k == 5 ? 4.0f / 3.0f : 45.0f / 32.0f); };
    auto sixth = [&] { return scaleSpan(s, d, 5) <= 8 ? 8.0f / 5.0f : 5.0f / 3.0f; };
    // (a minor seventh: 7/4 over a major third or an open second, the seventh partial; 9/5 over a minor third,
    // a pure fifth above it; 16/9 over a fourth, a pure fourth above that)
    auto seventh = [&](float minor) { return scaleSpan(s, d, 6) >= 11 ? 15.0f / 8.0f : minor; };
    Chord c = {3, {1.0f, 1.0f, 1.5f, 2.0f}, shadeName(shade)};
    switch (shade) {
        case 0: c.n = 4; c.r[1] = fourth(); c.r[3] = seventh(16.0f / 9.0f); break;
        case 1: c.n = 4; c.r[1] = second(); c.r[3] = seventh(7.0f / 4.0f); break;
        case 2: c.r[1] = fourth(); break;
        case 3: c.r[1] = second(); break;
        case 5: c.r[1] = third(); break;
        case 6: c.n = 4; c.r[1] = third(); c.r[3] = sixth(); break;
        case 7: c.n = 4; c.r[1] = third(); c.r[3] = seventh(c.r[1] > 1.22f ? 7.0f / 4.0f : 9.0f / 5.0f); break;
        default: c.n = 4; c.r[1] = third(); c.r[3] = 2.0f * second(); break;
    }
    return c;
}
// What a chord on that degree is called: its place in the key, small letters when its third is minor.
inline const char* degreeName(const Scale& s, int degree) {
    static const char* major[12] = {"I", "bII", "II", "bIII", "III", "IV", "#IV", "V", "bVI", "VI", "bVII", "VII"};
    static const char* minor[12] = {"i", "bii", "ii", "biii", "iii", "iv", "#iv", "v", "bvi", "vi", "bvii", "vii"};
    const int d = ((degree % 7) + 7) % 7;
    return (scaleSpan(s, d, 2) <= 3 ? minor : major)[s.semi[d]];
}

// ----------------------------------------------------------------------------
// Voices. One signal path in every lane; these numbers are what makes each a role.
// ----------------------------------------------------------------------------
enum BodyKind { BODY_MODAL = 0, BODY_COMB };

// What a voice's tape plays into, chosen by pressing its RING knob: its own body (as it was made), or one of
// the others any voice may take. RING still sets how long it rings.
//   BELL    modes on the chord's tones, each with a partial above: struck glass, bells
//   STRING  two strings at pitch, root and fifth: plucked, bowed, a sitar's buzz with HEAT
//   METAL   six partials that belong to no chord, each a pair a hair apart: plate, gong, cymbal
//   WOOD    a bar's three modes, damped hard: a knock, a log, a skin
//   TAPE    nothing: the tape and its echoes alone, whatever RING says
enum BodyAlt { BODY_OWN = 0, BODY_BELL, BODY_STRING, BODY_METAL, BODY_WOOD, BODY_TAPE, kBodyAlts };
inline const char* bodyName(int voice, int alt) {
    static const char* own[8] = {"kick", "drum", "crack", "shimmer", "sub string", "strum", "arp", "glass"};
    static const char* other[kBodyAlts] = {"", "bell", "string", "metal", "wood", "tape"};
    if (alt <= BODY_OWN || alt >= kBodyAlts) return own[std::clamp(voice, 0, 7)];
    return other[alt];
}

struct VoiceDef {
    const char* name;
    BodyKind kind;        // struck things ring in modes; sung things are loops at pitch rate
    bool drum;            // drum bus (hit hard) or music bus (kept clean)
    float lo;             // the body's fundamental is folded into [lo, 2 lo)
    float t60Min, t60Max; // body decay range, seconds (RING)
    float slotHP, slotLP; // the voice's place in the spectrum
    float echoHP;         // lows the echo loop refuses to carry
    float pan, width;     // -1..1, and how far its parts spread
    float sendDb;         // to the room (-100 = none)
    float duckDb;         // how far the kick pushes it down
    float dryDb, dryHP;   // the raw tape beside the body
    float gearUp, gearDown; // the GEAR ratio at which this voice's loop joins in: highs first, GROUND last
    float walk;           // how far DRIFT may move the head along this strip
    float tgtPeak, tgtRms;// where a committed take is levelled to: a ceiling, and a loudness as an ear has it
    int defWhen; float defTime16, defReturn, defRing, defPresence;
};

inline const VoiceDef& voiceDef(int v) {
    static const VoiceDef d[kVoices] = {
        //  name     kind        drum   lo      t60 min/max   slot HP/LP        echoHP  pan    width  send    duck    dry dB/HP        gear up/down   walk   target pk/rms  when time ret   ring  pres
        {"GROUND", BODY_MODAL, true,  43.0f,  0.20f, 0.70f, 30.0f,   6000.0f,  70.0f,  0.0f,  0.0f,  -100.f, 0.0f,   -9.0f, 180.0f,   8.0f, 0.5f,    0.0f,  0.75f, 0.40f,  8, 3.0f,  0.50f, 0.55f, 0.85f},
        {"KNOCK",  BODY_MODAL, true,  150.0f, 0.12f, 0.50f, 110.0f,  5000.0f,  110.0f, -0.25f, 0.2f, -18.0f, -3.0f,  -6.0f, 150.0f,   2.0f, 0.667f,  0.01f, 0.45f, 0.080f,  5, 3.0f,  0.58f, 0.40f, 0.75f},
        {"SNAP",   BODY_MODAL, true,  230.0f, 0.04f, 0.40f, 180.0f,  11000.0f, 180.0f, 0.15f, 0.3f,  -9.0f,  -2.0f,  -3.0f, 300.0f,   2.0f, 0.667f,  0.01f, 0.65f, 0.140f,  7, 6.0f,  0.62f, 0.30f, 0.75f},
        {"DUST",   BODY_MODAL, true,  4100.0f, 0.025f, 0.90f, 3500.0f, 13000.0f, 2000.0f, 0.3f, 0.5f, -20.0f, -3.0f,  -6.0f, 3500.0f, 1.5f, 0.75f,   0.015f, 0.42f, 0.080f,  9, 1.0f, 0.62f, 0.25f, 0.70f},
        {"DEEP",   BODY_COMB,  false, 62.0f,  0.30f, 4.00f, 40.0f,   700.0f,   60.0f,  0.0f,  0.0f,  -100.f, -18.0f, -16.0f, 120.0f,  4.0f, 0.5f,    0.01f, 0.50f, 0.130f, 10, 2.0f,  0.66f, 0.45f, 0.80f},
        {"BED",    BODY_COMB,  false, 190.0f, 2.00f, 30.0f, 180.0f,  5500.0f,  180.0f, 0.0f,  0.45f, -12.0f, -6.0f,  -22.0f, 250.0f,  2.0f, 0.667f,  0.10f, 0.34f, 0.055f,  3, 8.0f,  0.60f, 0.70f, 0.70f},
        {"LINE",   BODY_COMB,  false, 380.0f, 0.40f, 6.00f, 350.0f,  8000.0f,  300.0f, 0.2f,  0.35f, -10.0f, -6.0f,  -14.0f, 400.0f,  1.5f, 0.75f,   0.03f, 0.36f, 0.050f,  2, 6.0f,  0.60f, 0.55f, 0.68f},
        {"HAZE",   BODY_MODAL, false, 1000.0f, 3.00f, 20.0f, 700.0f, 10000.0f, 700.0f, -0.15f, 0.7f, -6.0f,  -6.0f,  -14.0f, 1000.0f, 1.5f, 0.75f,   0.10f, 0.24f, 0.015f,  1, 16.0f, 0.60f, 0.85f, 0.66f}};
    return d[std::clamp(v, 0, kVoices - 1)];
}

} // namespace canyon
