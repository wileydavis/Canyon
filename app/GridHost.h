// CANYON - the Grid, spoken to directly. The six profiles in grid/ put a
// small program on each module; this is the other end of their conversation.
//
// Why it exists: on the Grid's factory profile the numbers a control sends
// depend on the page, on which module the USB cable is in, and the knobs are
// counters that start again at zero with every power cycle; nothing says
// where a fader stands until it is moved. With Canyon's profiles a module
// says who it is, where its faders and pots stand, sends knob turns as
// turns, and takes its lights from here. No map, no page to remember.
//
// The wire is SF-000's Grid frame with Canyon's own identity (see
// grid/cywire.py), so the two instruments can each have a page of the same
// Grid and neither hears the other. Nothing here touches MIDI ports or
// threads: bytes in, bytes out, control events to the engine. Main.cpp does
// the plumbing; tools/tests.cpp and grid/tests drive this as it stands.
#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <mutex>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "../engine/Engine.h"
#include "GridWire.h"
#include "Surface.h"

namespace canyon {
namespace grid {
using namespace gridwire;

// ---------------------------------------------------------------------------
// The frame:  F0 7D 43 59 | version | op | role | session(3) | seq(2) | length | payload | check | F7
// ---------------------------------------------------------------------------
struct Frame {
    int op = 0, role = 0, session = 0, seq = 0, length = 0;
    std::array<uint8_t, kMaxPayload> payload{};
};

inline bool startsAs(const uint8_t* d, size_t size, const uint8_t id[3]) {
    return d != nullptr && size >= 4 && d[0] == 0xF0 && d[1] == id[0] && d[2] == id[1] && d[3] == id[2];
}
inline bool isCanyon(const uint8_t* d, size_t size) { return startsAs(d, size, kId); }
inline bool isSf000(const uint8_t* d, size_t size) { return startsAs(d, size, kSf000Id); }

// A whole, sound frame, or nothing. With version given, a frame of another protocol version still decodes.
inline bool decode(const uint8_t* d, size_t size, Frame& f, int* version = nullptr) {
    if (!isCanyon(d, size) || size < 15 || size > (size_t)kMaxFrame || d[size - 1] != 0xF7) return false;
    for (size_t i = 1; i + 1 < size; ++i) if (d[i] > 127) return false;
    const int len = d[12];
    if (len > kMaxPayload || size != (size_t)(15 + len)) return false;
    int c = 0;
    for (int i = 4; i <= 12 + len; ++i) c += d[i];
    if ((c & 127) != d[13 + len]) return false;
    if (version != nullptr) *version = d[4];
    else if (d[4] != kVersion) return false;
    f.op = d[5]; f.role = d[6];
    f.session = d[7] | (d[8] << 7) | (d[9] << 14);
    f.seq = d[10] | (d[11] << 7);
    f.length = len;
    for (int i = 0; i < len; ++i) f.payload[(size_t)i] = d[13 + i];
    return true;
}

// out must hold kMaxFrame bytes. Returns the frame's length.
inline int encode(const Frame& f, uint8_t* o) {
    const int len = f.length < 0 ? 0 : (f.length > kMaxPayload ? kMaxPayload : f.length);
    int n = 0;
    o[n++] = 0xF0; o[n++] = kId[0]; o[n++] = kId[1]; o[n++] = kId[2];
    o[n++] = (uint8_t)kVersion;
    o[n++] = (uint8_t)(f.op & 127);
    o[n++] = (uint8_t)(f.role & 127);
    o[n++] = (uint8_t)(f.session & 127); o[n++] = (uint8_t)((f.session >> 7) & 127); o[n++] = (uint8_t)((f.session >> 14) & 127);
    o[n++] = (uint8_t)(f.seq & 127); o[n++] = (uint8_t)((f.seq >> 7) & 127);
    o[n++] = (uint8_t)len;
    for (int i = 0; i < len; ++i) o[n++] = (uint8_t)(f.payload[(size_t)i] & 127);
    int c = 0;
    for (int i = 4; i < n; ++i) c += o[i];
    o[n++] = (uint8_t)(c & 127);
    o[n++] = 0xF7;
    return n;
}

inline const char* opName(int op) {
    switch (op) {
        case opHello: return "HELLO"; case opObserve: return "OBSERVE"; case opReady: return "READY";
        case opInput: return "INPUT"; case opBeat: return "BEAT"; case opWelcome: return "WELCOME";
        case opReject: return "REJECT"; case opFeedback: return "FEEDBACK"; case opAck: return "ACK";
        case opResync: return "RESYNC"; default: return "?";
    }
}

// ---------------------------------------------------------------------------
// The host
// ---------------------------------------------------------------------------
class Host {
public:
    using Bytes = std::vector<uint8_t>;

    // Where control events go (the engine). Called with this host's lock held: it must not call back in.
    std::function<void(const ControlEvent&)> control;
    // A line worth a human's eye. Same rule.
    std::function<void(const std::string&)> say;
    // Detents for the whole turn of a continuous knob, turned without hurry. A hand in a hurry gets up to three
    // times as far for each (SF-000's law, so the same knobs feel the same in both instruments).
    float knobCounts = 80.0f;

    // The lights that keep time. A module steps its own lights; it only needs to be told where the bar is and when
    // the next sixteenth will be HEARD (not made: the sound card's buffers lie between the two). Whoever calls
    // service() works that out and hands it over: time was at `pos` sixteenths past the cycle's one at the moment
    // `at` (on the clock `now` is read from), and a sixteenth lasts `period` seconds.
    struct StepClock { bool run = false; double pos = 0.0, at = 0.0, period = 0.125; };
    // How bright (0..127): a step at rest, the pass, a step that strikes, one that half strikes, a strike landing;
    // then how much green there is in amber. Sent to each module as it comes in.
    int look[6] = {kLook[0], kLook[1], kLook[2], kLook[3], kLook[4], kLook[5]};

    explicit Host(const std::vector<Control>& surface) {
        for (auto& m : turnId_) m.fill(-1);
        for (auto& m : pushId_) m.fill(-1);
        for (auto& m : absId_) m.fill(-1);
        for (auto& m : btnId_) m.fill(-1);
        for (const Control& c : surface) {
            if (c.module < 0 || c.module >= kRoles || c.element < 0 || c.element >= 16) continue;
            switch (c.kind) {
                case K_TURN: turnId_[(size_t)c.module][(size_t)c.element] = c.id; break;
                case K_PUSH: pushId_[(size_t)c.module][(size_t)c.element] = c.id; break;
                case K_ABS: absId_[(size_t)c.module][(size_t)c.element] = c.id; break;
                case K_BUTTON: btnId_[(size_t)c.module][(size_t)c.element] = c.id; break;
            }
        }
        wrote_.fill(-1);
        wroteAt_.fill(-1.0e9);
        placeSaid_.fill(-1);
        std::random_device rd;
        rng_.seed(rd() ^ 0xCA17B0u);
    }

    // ---- lifecycle -----------------------------------------------------------------------------
    // Canyon has just started listening: every module on Canyon's page is asked to say HELLO now.
    void begin(double now) {
        std::lock_guard<std::mutex> g(m_);
        (void)now;
        stopping_ = false;
        reply(kAllRoles, opResync, {}, 0, 0);
    }
    // Canyon is stopping: every hold is let go, and the modules are told, so their lights fall at once.
    void end() {
        std::lock_guard<std::mutex> g(m_);
        for (int r = 0; r < kRoles; ++r) { letGo(r, 0.0); lease_[(size_t)r] = Lease(); }
        stopping_ = true;
        reply(kAllRoles, opResync, {}, 0, 0);
    }

    // ---- from the Grid (the MIDI thread) --------------------------------------------------------
    // A SysEx message. True if it was addressed as Canyon's (whole or broken); anything else is not ours.
    bool receive(const uint8_t* d, size_t size, double now) {
        if (isSf000(d, size)) {
            std::lock_guard<std::mutex> g(m_);
            sawSf000();
            return false;
        }
        if (!isCanyon(d, size)) return false;
        Frame f;
        int version = 0;
        std::lock_guard<std::mutex> g(m_);
        if (!decode(d, size, f, &version)) { ++dropped_; return true; }
        if (!stopping_) take(f, version, now);
        return true;
    }

    // A plain controller. True if it was one of the eight TAPE faders of a module that is in (see grid/canyon.lua:
    // those send every step as it happens, because a take is drawn from those moments).
    bool plain(int channel, int number, int value, double now) {
        if (channel != kTapeChannel || number < kTapeCc || number >= kTapeCc + kVoices) return false;
        std::lock_guard<std::mutex> g(m_);
        const int voice = number - kTapeCc, r = voice < 4 ? 0 : 2, e = 4 + (voice & 3);
        const Lease& L = lease_[(size_t)r];
        if (!L.held || !L.ready) return false;      // none of ours is saying so: leave it to the map
        move(r, e, value & 127, now);
        return true;
    }

    // ---- the service (one thread, every few milliseconds) ---------------------------------------
    // Lets go of modules that have fallen silent, works out the lights, and hands over every frame waiting to be
    // sent, in order. shown is the engine's newest picture of itself (null until there is one).
    void service(double now, const Shown* shown, std::vector<Bytes>& out, const StepClock* clock = nullptr) {
        std::lock_guard<std::mutex> g(m_);
        if (shown != nullptr) { shown_ = *shown; haveShown_ = true; }
        if (clock != nullptr) { clock_ = *clock; haveClock_ = true; }
        if (!stopping_) {
            std::string gone;
            int goneN = 0;
            for (int r = 0; r < kRoles; ++r) {
                Lease& L = lease_[(size_t)r];
                if (!L.held || now - L.heard <= kExpiry) continue;
                letGo(r, now);
                L = Lease();
                gone += (goneN++ ? ", " : "") + std::string(kRoleTable[r].name);
            }
            if (goneN > 0) {
                if (heldCount() == 0) tell("the Grid has gone quiet (on another page, or unplugged): everything it held is let go, and Canyon plays on.");
                else tell("gone quiet: " + gone + ". What it held is let go.");
                sf000Said_ = false;
            }
            if (!joined_.empty() && now - joinedAt_ > 0.3) announce();
            if (haveShown_) {
                lookAtTapes();
                // (the Grid takes only so many frames at once: the lights that keep time go first, the rest after)
                const int feeds = keepTime(now) >= kTimeFramesPerService ? 1 : kFeedsPerService;
                for (int q = 0, sent = 0; q < kRoles && sent < feeds; ++q) {
                    const int r = (feedTurn_ + q) % kRoles;
                    Lease& L = lease_[(size_t)r];
                    if (!L.held || !L.ready) continue;
                    if (!L.feedAll && L.fedAt >= 0.0 && now - L.fedAt < kFeedGap) continue;
                    const bool all = L.feedAll;
                    L.feedAll = false;
                    if (feed(r, all, now)) { ++sent; feedTurn_ = (r + 1) % kRoles; }
                }
            }
        }
        for (auto& b : pending_) out.push_back(std::move(b));
        pending_.clear();
    }

    // ---- what is known --------------------------------------------------------------------------
    int modulesIn() { std::lock_guard<std::mutex> g(m_); int n = 0; for (const auto& L : lease_) n += (L.held && L.ready) ? 1 : 0; return n; }
    bool in(int role) { std::lock_guard<std::mutex> g(m_); return role >= 0 && role < kRoles && lease_[(size_t)role].held && lease_[(size_t)role].ready; }
    int page(int role) { std::lock_guard<std::mutex> g(m_); return role >= 0 && role < kRoles && lease_[(size_t)role].held ? lease_[(size_t)role].page : -1; }
    int session(int role) { std::lock_guard<std::mutex> g(m_); return role >= 0 && role < kRoles ? lease_[(size_t)role].session : 0; }
    bool caught(int role, int element) { std::lock_guard<std::mutex> g(m_); return lease_[(size_t)role].ctl[(size_t)element].caught; }
    // what the light of an element was last told to be: (state, level), or (-1, -1)
    std::pair<int, int> fed(int role, int element) { std::lock_guard<std::mutex> g(m_); const Ctl& c = lease_[(size_t)role].ctl[(size_t)element]; return {c.fedState, c.fedLevel}; }
    long dropped() { std::lock_guard<std::mutex> g(m_); return dropped_; }
    // What the wire has done, counted since the start: frames that would not decode; frames that came late or
    // twice; frames of a session that is over (a module that has not yet heard it was let go, or welcomed anew).
    struct Wire { long broken = 0, late = 0, otherSession = 0; };
    Wire wire() { std::lock_guard<std::mutex> g(m_); return {dropped_, late_, otherSession_}; }
    // What an element's light is told to be now, whether or not its module is there to be told: (state, level).
    // (A screen that draws the modules shows the same lights. An EN16's are not told this way: see bar().)
    std::pair<int, int> light(int role, int element, double now) {
        std::lock_guard<std::mutex> g(m_);
        if (role < 0 || role >= kRoles || element < 0 || element >= elements(role) || !haveShown_) return {stOff, 0};
        return want(role, element, now);
    }
    // a hand on the screen is a hand: the voice it touched is the one its side's EN16 shows
    void touch(int paramId) { std::lock_guard<std::mutex> g(m_); touched(paramId); }
    // the voice each side's EN16 is showing (0: the struck side, 1: the sung side)
    int selected(int side) { std::lock_guard<std::mutex> g(m_); return sel_[side & 1]; }
    // the sixteenths of a bar of the cycle on which a voice strikes, and half strikes, as the lights are told
    std::pair<int, int> bar(int voice, int barOfCycle) { std::lock_guard<std::mutex> g(m_); const Bar b = barOf(voice, barOfCycle); return {b.strike, b.half}; }

    // One line saying what a SysEx message is, for --monitor. Empty if it is neither instrument's.
    static std::string describe(const uint8_t* d, size_t size) {
        char b[200];
        if (isSf000(d, size)) return "an SF-000 frame (the Grid is on an SF-000 page)";
        if (!isCanyon(d, size)) return "";
        Frame f;
        int version = 0;
        if (!decode(d, size, f, &version)) return "a Canyon frame, broken (dropped)";
        const char* who = f.role >= 0 && f.role < kRoles ? kRoleTable[f.role].name : (f.role == kAllRoles ? "all" : "?");
        const auto& p = f.payload;
        if (f.op == opHello && f.length == 15)
            std::snprintf(b, sizeof b, "HELLO    %-11s page %d, at column %d row %d, revision %d%s", who, p[11] + 1, p[13] - 64, -(p[14] - 64), p[5], (p[12] & kHelloTapePlain) ? ", tapes plain" : "");
        else if (f.op == opInput && f.length == 3) {
            const int cc = p[1], v = p[2];
            const int mod = f.role >= 0 && f.role < kRoles ? (int)kRoleTable[f.role].module : -1;
            if (cc >= kTurnCc && cc < kTurnCc + 16 && mod != modPBF4) std::snprintf(b, sizeof b, "INPUT    %-11s knob %d turned %+d", who, cc - kTurnCc + 1, v < 64 ? v : v - 128);
            else if (cc >= kPotCc && cc < kPotCc + 4) std::snprintf(b, sizeof b, "INPUT    %-11s pot %d at %d", who, cc - kPotCc + 1, v);
            else if (cc >= kMoveCc && cc < kMoveCc + 4) std::snprintf(b, sizeof b, "INPUT    %-11s fader %d at %d", who, cc - kMoveCc + 1, v);
            else if (cc >= kPressCc && cc < kPressCc + 16) std::snprintf(b, sizeof b, "INPUT    %-11s %s %d %s", who, mod == modPBF4 ? "button" : "knob", cc - kPressCc + 1, v >= 64 ? "pressed" : "let go");
            else std::snprintf(b, sizeof b, "INPUT    %-11s %d %d", who, cc, v);
        }
        else if (f.op == opObserve) std::snprintf(b, sizeof b, "OBSERVE  %-11s %d places", who, f.length > 0 ? p[0] : 0);
        else std::snprintf(b, sizeof b, "%-8s %-11s", opName(f.op), who);
        return b;
    }

    // Timing, as the profiles and SF-000's host have it.
    static constexpr double kExpiry = kHostExpiryMs / 1000.0;   // a module silent this long has gone
    static constexpr double kFeedGap = 0.060;                   // at most one frame of lights to a module in this long
    static constexpr int kFeedsPerService = 2;                  // and to at most this many modules in one service
    // The lights that keep time. A module is told of a sixteenth at least kClockLead before it is heard; of a bar
    // that has changed at most once in kShapeGap; and all of it again now and then, in case a frame was lost.
    static constexpr double kClockLead = 0.030, kShapeGap = 0.060, kShapeAgain = 4.0, kLookAgain = 15.0;
    static constexpr int kTimeFramesPerService = 2;
    // A module is asked to say HELLO again at most once in kAskGap, and one that has just been welcomed is not
    // welcomed again for a HELLO that comes within kHelloGap (it says HELLO once a second while it waits).
    static constexpr double kAskGap = 0.9, kHelloGap = 0.3;
    // A module that beats on without having come in ready (what it answered its WELCOME with was lost) is asked to
    // begin again once it has had this long.
    static constexpr double kReadyBy = 1.0;

private:
    struct Ctl {
        int phys = -1;              // a fader or pot: where it stands, as last heard (0..127; -1: not yet)
        bool caught = false;        //   the hand has it: its moves are passed on
        bool down = false;          // a press passed on and not yet let go
        double lastTurn = -1.0e9;   // an encoder: when it last turned
        int fedState = -1, fedLevel = -1;   // what its light was last told
        int anchor = -1;            // a fader: where it was when it last counted as touched (see move)
    };
    // Which sixteenths of a bar a module's time-keeping lights act on. An EN16 has one, its bar: the steps that
    // strike and those that half strike. A side EF44 has its four WHEN knobs, and the PBF4 has STRIKE: the steps
    // they flash on.
    struct Shape {
        int a[4] = {-1, -1, -1, -1}, b[4] = {-1, -1, -1, -1};
        bool told() const { return a[0] >= 0; }
        bool operator==(const Shape& o) const { for (int i = 0; i < 4; ++i) if (a[i] != o.a[i] || b[i] != o.b[i]) return false; return true; }
    };
    struct Lease {
        bool held = false, ready = false, feedAll = false;
        bool observed = false;          // it has said where its faders and pots stand
        bool tapePlain = false, strangerSaid = false;
        int stale = 0;                  // heartbeats that came on another count (see take)
        int staleSeq = -1;              //   the number of the last of them
        double staleAt = -1.0e9;
        int session = 0, pseq = -1, hseq = 0, page = 0, x = 0, y = 0, rot = 0;
        long long instance = 0;
        double heard = 0.0, fedAt = -1.0;
        double welcomedAt = -1.0e9;     // when it was sent its WELCOME
        // the last few frames taken from it: number, kind, a sum of what they said, when (see echo)
        struct Taken { int seq = -1, op = 0; uint32_t sum = 0; double at = -1.0e9; };
        std::array<Taken, 8> last{};
        int lastAt = 0;
        static uint32_t sumOf(const Frame& f) { uint32_t h = 2166136261u ^ (uint32_t)f.length; for (int i = 0; i < f.length; ++i) h = (h ^ f.payload[(size_t)i]) * 16777619u; return h; }
        void taken(const Frame& f, double now) { last[(size_t)lastAt] = {f.seq, f.op, sumOf(f), now}; lastAt = (lastAt + 1) % (int)last.size(); }
        bool took(int seq) const { for (const auto& t : last) if (t.seq == seq) return true; return false; }
        // Is this frame one just taken, come again by another way round?
        bool echo(const Frame& f, double now) const {
            const uint32_t sum = sumOf(f);
            for (const auto& t : last) if (t.seq == f.seq && t.op == f.op && t.sum == sum && now - t.at < 0.25) return true;
            return false;
        }
        std::array<Ctl, 16> ctl{};
        // the lights that keep time: what this module was last told, and when
        bool clockSent = false, clockRun = false;
        double clockAt = -1.0e9, cWhen = 0.0, cPer = 0.0, cSwing = 0.0;
        long long cN = 0;
        int cCyc = 0;
        double lookAt = -1.0e9, shapeAt = -1.0e9;
        Shape shape[2];                 // by the bar's parity
    };
    struct Heard { long long instance = -1; int place[2] = {-1, -1}; double at[2] = {-1.0e9, -1.0e9}; };   // where a profile has said HELLO from
    struct TapeView { const TapeData* t = nullptr; std::array<uint8_t, 128> env{}; std::vector<float> onsets; };

    static char kindOf(int r, int e) {
        const char* k = kKinds[(int)kRoleTable[r].module];
        return e >= 0 && e < (int)std::strlen(k) ? k[e] : 0;
    }
    static int elements(int r) { return (int)std::strlen(kKinds[(int)kRoleTable[r].module]); }
    static std::array<double, kRoles> filled(double v) { std::array<double, kRoles> a; a.fill(v); return a; }
    static bool isTape(int id) { return id >= 0 && id < kVoices * VP_COUNT && (id % VP_COUNT) == VP_TAPE; }
    int heldCount() const { int n = 0; for (const auto& L : lease_) n += L.held ? 1 : 0; return n; }
    void tell(const std::string& line) { if (say) say(line); }
    void emit(const ControlEvent& e) { if (control) control(e); }

    // ---- frames out ----------------------------------------------------------------------------
    void push(const Frame& f) {
        Bytes b((size_t)kMaxFrame);
        b.resize((size_t)encode(f, b.data()));
        pending_.push_back(std::move(b));
    }
    void reply(int role, int op, std::initializer_list<int> payload, int session, int seq) {
        Frame f;
        f.op = op; f.role = role; f.session = session; f.seq = seq;
        for (int v : payload) if (f.length < kMaxPayload) f.payload[(size_t)f.length++] = (uint8_t)(v & 127);
        push(f);
    }

    // ---- frames in -----------------------------------------------------------------------------
    void take(const Frame& f, int version, double now) {
        const auto& p = f.payload;
        if (version != kVersion) {
            // a profile of another protocol: told so, and nothing else
            if (f.op == opHello && f.length >= 5) {
                reply(f.role, opReject, {p[0], p[1], p[2], p[3], p[4], rjProtocolVersion}, 0, 0);
                if (!versionSaid_) { versionSaid_ = true; tell("a module is speaking another version of Canyon's Grid protocol: load the profiles that came with this Canyon (grid/profiles)."); }
            }
            return;
        }
        if (f.op == opHello) { hello(f, now); return; }
        if (f.op >= 64 || f.role < 0 || f.role >= kRoles) return;      // a host's frame, heard back; or no such module
        const int r = f.role;
        Lease& L = lease_[(size_t)r];
        // a module still beating in a session this Canyon does not know (Canyon was restarted): asked to say HELLO now.
        // (Asked once, and again only if it is still beating a little later: it answers each asking with a HELLO, and
        // a module made to answer a run of them at once overruns what it can send.)
        if (!L.held && f.op == opBeat && f.session != 0) {
            if (now - askedAt_[(size_t)r] >= kAskGap) { askedAt_[(size_t)r] = now; reply(r, opResync, {}, 0, 0); }
            return;
        }
        if (!L.held || f.session != L.session) { ++otherSession_; return; }     // another session's: stale
        if (L.pseq >= 0) {
            const int d = (f.seq - L.pseq) & 16383;
            if (d == 0 || d >= kSeqWindow) {                           // old, or said twice
                // A frame that comes late, or comes twice, is the wire's doing: a busy Grid drops a message on one
                // way round and it arrives by another, after the one that followed it. It is left out, as SF-000
                // leaves it out, and nothing is held against the module. (Until 0.7 four of these in six seconds
                // were taken for a second module on the same profile, and the module was refused for three seconds:
                // a hand busy on a control could bring that about by itself.)
                ++late_;
                // (The two frames a module comes in with are taken whenever they come, once: it answers its WELCOME
                // with both at once, and on a busy Grid its next frame can reach Canyon before them.)
                if (f.op == opObserve && !L.observed) { L.heard = now; observed(r, f, now); return; }
                if (f.op == opReady && !L.ready) { L.heard = now; nowReady(r, now); return; }
                // Only heartbeats are evidence of a second module. Two that were both let in on one profile (the
                // second was loaded while Canyon ran) each count for themselves, so one of the two is behind in
                // every heartbeat it sends, twice a second, for as long as it is there. Its numbers are another
                // count's: far behind this one's, or numbers this one has used already. A heartbeat of this module's
                // own that is only late carries a number that was passed over, just behind; and the echo of one
                // just taken is the same number and the same bytes a moment later. Neither of those counts.
                if (f.op == opBeat && !L.echo(f, now)) {
                    const int behind = (L.pseq - f.seq) & 16383;
                    if ((behind > (int)L.last.size() || L.took(f.seq)) && f.seq != L.staleSeq) {
                        L.staleSeq = f.seq;
                        // (twelve in eight seconds: a second module gives sixteen, every heartbeat it has. One
                        // module's own would have to arrive nine frames late three times in four to reach that.)
                        if (now - L.staleAt > 8.0) { L.staleAt = now; L.stale = 0; }
                        if (++L.stale >= 12) twice(r, nullptr, now);
                    }
                }
                return;
            }
        }
        L.pseq = f.seq;
        L.heard = now;
        L.taken(f, now);
        switch (f.op) {
            case opObserve: observed(r, f, now); return;
            case opReady: nowReady(r, now); return;
            case opInput:
                if (L.ready && f.length == 3 && p[0] == r) input(r, p[1], p[2], now);
                return;
            case opBeat:
                L.hseq = (L.hseq + 1) & 16383;
                reply(r, opAck, {}, L.session, L.hseq);
                if (!L.ready) {
                    // It beats in the session it was welcomed to: it has its WELCOME, answered it, and takes itself
                    // for in. What it answered with did not all arrive. Its READY alone lost: it is in. Where its
                    // faders stand lost as well: it is asked to begin again (it would never say so by itself, and
                    // would sit there beating, lit by nothing and heard by nobody).
                    if (L.observed) nowReady(r, now);
                    else if (now - L.welcomedAt > kReadyBy && now - askedAt_[(size_t)r] >= kAskGap) { askedAt_[(size_t)r] = now; reply(r, opResync, {}, 0, 0); }
                }
                return;
            default: return;
        }
    }

    // Where a module's faders and pots stand as it comes in (its OBSERVE).
    void observed(int r, const Frame& f, double now) {
        const auto& p = f.payload;
        const int n = f.length > 0 ? p[0] : 0;
        if (f.length != 1 + 2 * n) return;
        lease_[(size_t)r].observed = true;
        for (int i = 0; i < n; ++i) {
            const int e = p[(size_t)(1 + 2 * i)], v = p[(size_t)(2 + 2 * i)];
            if (e >= elements(r)) continue;
            const char k = kindOf(r, e);
            if (k == 'f' || k == 'p') stands(r, e, v, now);
            // (a press held as the module came in was never passed on as a press: its let-go will find
            // nothing down and be dropped, so it does nothing either)
        }
    }
    // A module is in: its controls are live and its lights are Canyon's to set (its READY; or see opBeat).
    void nowReady(int r, double now) {
        Lease& L = lease_[(size_t)r];
        if (L.ready) return;
        L.ready = true;
        L.feedAll = true;
        twiceSaid_[(size_t)r] = false;
        joined_.push_back(r);
        joinedAt_ = now;
        sf000Said_ = false;
        places();
    }

    void hello(const Frame& f, double now) {
        const auto& p = f.payload;
        if (f.length != 15) return;
        const long long inst = (long long)p[0] | ((long long)p[1] << 7) | ((long long)p[2] << 14) | ((long long)p[3] << 21) | ((long long)p[4] << 28);
        auto refuse = [&](int why) { reply(f.role, opReject, {p[0], p[1], p[2], p[3], p[4], why}, 0, 0); };
        const int r = f.role;
        if (r < 0 || r >= kRoles) { refuse(rjUnknownRole); return; }
        Lease& L = lease_[(size_t)r];
        const char* name = kRoleTable[r].name;
        if (p[5] != kProfileRevision || p[10] != (int)kRoleTable[r].module) {
            refuse(rjProfileMismatch);
            if (!mismatchSaid_[(size_t)r]) {
                mismatchSaid_[(size_t)r] = true;
                char b[200];
                std::snprintf(b, sizeof b, "%s: its profile is revision %d and this Canyon speaks revision %d. Load the profiles that came with this Canyon (grid/profiles).", name, (int)p[5], kProfileRevision);
                tell(b);
            }
            return;
        }
        const int x = p[13] - 64, y = p[14] - 64;
        const bool alive = L.held && now - L.heard <= kExpiry;
        if (alive && L.instance != inst) {
            // another module's profile says it is this one: refused, and it shows FAULT
            refuse(rjRoleTaken);
            if (!L.strangerSaid) { L.strangerSaid = true; tell(std::string(name) + ": a second module says it is the " + name + " too, and is refused. One of the two has the wrong profile."); }
            return;
        }
        // One profile on two modules. They cannot be told apart on the wire (same module name, same instance), so
        // neither can be let in: both are refused, and both blink red until one of them is given its own profile.
        // The giveaway is the same profile saying HELLO from two places within moments. (A Grid whose cable was
        // moved also comes back from other places, since every place is counted from the cabled module, but then
        // the old place is never heard from again.)
        Heard& H = heard_[(size_t)r];
        if (H.instance != inst) { H = Heard(); H.instance = inst; }
        const int place = (x + 64) * 128 + (y + 64);
        if (place == H.place[0]) H.at[0] = now;
        else if (place == H.place[1]) H.at[1] = now;
        else { const int k = H.at[0] <= H.at[1] ? 0 : 1; H.place[k] = place; H.at[k] = now; }
        if (H.place[0] >= 0 && H.place[1] >= 0 && now - std::min(H.at[0], H.at[1]) < 3.0) { twice(r, p.data(), now); return; }
        // The same module saying HELLO again while its WELCOME is still on the way (it was asked twice, or said it
        // twice): the WELCOME it has coming stands. Another would void that one and have it say everything again.
        // (One that never got its WELCOME says HELLO again a second later, and is welcomed then.)
        if (L.held && !L.ready && L.instance == inst && now - L.welcomedAt < kHelloGap) return;
        if (L.held) letGo(r, now);          // the same module again (a new page, a restart): what it held is let go
        L = Lease();
        L.welcomedAt = now;
        L.held = true; L.instance = inst; L.page = p[11]; L.rot = p[12] & 3; L.tapePlain = (p[12] & kHelloTapePlain) != 0;
        L.x = x; L.y = y;
        L.pseq = f.seq; L.heard = now;
        L.session = 1 + (int)(rng_() % ((1u << 21) - 1u));
        const uint32_t hash = (uint32_t)(p[6] | (p[7] << 7) | (p[8] << 14) | (p[9] << 21));
        if (hash != kRoleTable[r].hash && !hashSaid_[(size_t)r]) {
            hashSaid_[(size_t)r] = true;
            tell(std::string(name) + ": its helper is not the one this Canyon was built with (an edited or older profile). It is let in; if anything misbehaves, load grid/profiles again.");
        }
        Frame w;
        w.op = opWelcome; w.role = r; w.session = L.session; w.seq = L.hseq = 1;
        for (int i = 0; i < 5; ++i) w.payload[(size_t)w.length++] = p[(size_t)i];
        push(w);
    }

    // ---- the engine's side of a fader or pot ----------------------------------------------------
    // Has the engine a value for this control that came from a hand?
    bool known(int id) const { return wrote_[(size_t)id] >= 0 || (haveShown_ && shown_.seen[id] != 0); }
    // That value, as a fader counts (0..127).
    int target(int id, double now) const {
        if (wrote_[(size_t)id] >= 0 && now - wroteAt_[(size_t)id] < 0.15) return wrote_[(size_t)id];   // (the engine's picture may not show it yet)
        if (haveShown_ && shown_.seen[id] != 0) return (int)std::lround(clampf(shown_.value[id], 0.0f, 1.0f) * 127.0f);
        return wrote_[(size_t)id];
    }
    void touched(int id) {
        if (id < 0 || id >= kVoices * VP_COUNT) return;
        const int v = id / VP_COUNT;
        sel_[v < 4 ? 0 : 1] = v;
    }
    void write(int id, int v, double now) {
        wrote_[(size_t)id] = v;
        wroteAt_[(size_t)id] = now;
        ControlEvent e;
        e.type = ControlEvent::Abs; e.id = (int16_t)id; e.value = (float)v / 127.0f; e.time = now;
        emit(e);
    }

    // Where a fader or pot stands as its module comes in. The first time Canyon hears of a control, that is its
    // value: the instrument is where the hands are. If Canyon already holds a value from a hand and the control
    // comes back somewhere else (the Grid has been on another page, where the same fader was something else),
    // nothing jumps: it waits to be brought back through that value, and its light says which way.
    void stands(int r, int e, int v, double now) {
        Ctl& c = lease_[(size_t)r].ctl[(size_t)e];
        c.phys = v;
        const int id = absId_[(size_t)r][(size_t)e];
        if (id < 0) return;
        if (!known(id)) { c.caught = true; write(id, v, now); }
        else c.caught = std::abs(v - target(id, now)) <= 1;
    }

    // A fader or pot has moved.
    void move(int r, int e, int v, double now) {
        Ctl& c = lease_[(size_t)r].ctl[(size_t)e];
        const int id = absId_[(size_t)r][(size_t)e];
        if (id < 0) return;
        const int was = c.phys;
        c.phys = v;
        // (a fader at rest between two steps says so now and then: that is not a hand, and chooses nothing)
        if (c.anchor < 0) c.anchor = was >= 0 ? was : v;
        if (std::abs(v - c.anchor) >= 2) { c.anchor = v; touched(id); }
        // a strip in record takes its fader from wherever it is: the fader is the transport now
        if (!c.caught && isTape(id) && haveShown_ && shown_.armed == id / VP_COUNT) c.caught = true;
        if (!c.caught) {
            const int t = target(id, now);
            const bool near = std::abs(v - t) <= 1;
            const bool crossed = was >= 0 && ((was - t) < 0) != ((v - t) < 0);
            if (!near && !crossed) return;
            c.caught = true;
        }
        write(id, v, now);
    }

    void input(int r, int cc, int v, double now) {
        const int mod = (int)kRoleTable[r].module;
        int e = -1, what = 0;                   // 1 turn, 2 press, 3 move
        if (mod == modEF44) {
            if (cc >= kTurnCc && cc < kTurnCc + 4) { e = cc - kTurnCc; what = 1; }
            else if (cc >= kPressCc && cc < kPressCc + 4) { e = cc - kPressCc; what = 2; }
            else if (cc >= kMoveCc && cc < kMoveCc + 4) { e = 4 + cc - kMoveCc; what = 3; }
        } else if (mod == modEN16) {
            if (cc >= kTurnCc && cc < kTurnCc + 16) { e = cc - kTurnCc; what = 1; }
            else if (cc >= kPressCc && cc < kPressCc + 16) { e = cc - kPressCc; what = 2; }
        } else {
            if (cc >= kPotCc && cc < kPotCc + 4) { e = cc - kPotCc; what = 3; }
            else if (cc >= kMoveCc && cc < kMoveCc + 4) { e = 4 + cc - kMoveCc; what = 3; }
            else if (cc >= kPressCc && cc < kPressCc + 4) { e = 8 + cc - kPressCc; what = 2; }
        }
        if (e < 0) return;
        Lease& L = lease_[(size_t)r];
        Ctl& c = L.ctl[(size_t)e];
        if (what == 3) {
            if (isTape(absId_[(size_t)r][(size_t)e]) && !framesSaid_[(size_t)r]) {
                framesSaid_[(size_t)r] = true;
                tell(std::string(kRoleTable[r].name) + ": its TAPE faders are arriving in 40 ms frames, not step by step (this module's firmware would not send plain MIDI). They play; a take made this way wobbles more than the hand did.");
            }
            move(r, e, v, now);
            return;
        }
        if (what == 1) {
            const int delta = v < 64 ? v : v - 128;
            const int id = turnId_[(size_t)r][(size_t)e];
            if (delta == 0 || id < 0) return;
            touched(id);
            ControlEvent ev;
            ev.type = ControlEvent::EncTicks; ev.id = (int16_t)id; ev.time = now;
            if (Engine::paramIsStepped(id)) {
                // A ladder: each detent felt is one rung, however fast they came. (The pulse counts in beats a minute.)
                if (id == globalParamId(GP_PULSE)) { ev.value = (float)delta; emit(ev); }
                else for (int i = 0; i < std::abs(delta); ++i) { ev.value = delta > 0 ? 1.0f : -1.0f; emit(ev); }
                return;
            }
            // A module sends an encoder's turns at most once in 40 ms, summed: three or more in one frame are a fast
            // turn, as three detents 30 ms apart would be.
            const double dt = now - c.lastTurn;
            c.lastTurn = now;
            const int mult = (dt < 0.030 || std::abs(delta) >= 3) ? 3 : (dt < 0.080 ? 2 : 1);
            ev.value = (float)(delta * mult) * 127.0f / (knobCounts > 8.0f ? knobCounts : 80.0f);
            emit(ev);
            return;
        }
        const bool down = v >= 64;
        if (down == c.down) return;             // an edge said twice; or the let-go of a press that was down as the module came
        c.down = down;
        press(r, e, down, now);
    }

    void press(int r, int e, bool down, double now) {
        ControlEvent ev;
        ev.down = down ? 1 : 0; ev.time = now;
        if (down) touched(pushId_[(size_t)r][(size_t)e]);
        if (pushId_[(size_t)r][(size_t)e] >= 0) { ev.type = ControlEvent::EncPush; ev.id = (int16_t)pushId_[(size_t)r][(size_t)e]; emit(ev); }
        else if (btnId_[(size_t)r][(size_t)e] >= 0) { ev.type = ControlEvent::Btn; ev.id = (int16_t)btnId_[(size_t)r][(size_t)e]; emit(ev); }
    }

    // The same profile is on two modules: both refused (they share the one name the refusal can be sent to).
    void twice(int r, const uint8_t* instance5, double now) {
        Lease& L = lease_[(size_t)r];
        uint8_t i5[5];
        for (int i = 0; i < 5; ++i) i5[i] = instance5 ? instance5[i] : (uint8_t)((L.instance >> (7 * i)) & 127);
        reply(r, opReject, {i5[0], i5[1], i5[2], i5[3], i5[4], rjRoleTaken}, 0, 0);
        if (L.held) { letGo(r, now); L = Lease(); }
        if (!twiceSaid_[(size_t)r]) {
            twiceSaid_[(size_t)r] = true;
            tell(std::string(kRoleTable[r].name) + ": the same profile is on two modules. Neither can be let in: both blink red until each has its own (grid/profiles has one for each of the six).");
        }
        // (once both are refused each asks again every second, from its own place, and is refused again)
        Heard& H = heard_[(size_t)r];
        if (!instance5) { H.place[0] = 0; H.place[1] = 1; H.at[0] = H.at[1] = now; }
    }

    // Whatever a module held down is let go: it has gone, or come again.
    void letGo(int r, double now) {
        Lease& L = lease_[(size_t)r];
        for (int e = 0; e < 16; ++e) {
            Ctl& c = L.ctl[(size_t)e];
            if (!c.down) continue;
            c.down = false;
            press(r, e, false, now);
        }
    }

    // ---- things worth saying -------------------------------------------------------------------
    void announce() {
        std::string names;
        int page = -1, in = 0, waiting = 0;
        bool pages = true, frames = false;
        for (size_t i = 0; i < joined_.size(); ++i) {
            const int r = joined_[i];
            const Lease& L = lease_[(size_t)r];
            names += (i ? ", " : "") + std::string(kRoleTable[r].name);
            if (page < 0) page = L.page; else if (page != L.page) pages = false;
            if ((r == 0 || r == 2) && L.held && !L.tapePlain) frames = true;
            for (int e = 0; e < elements(r); ++e) if (L.held && L.ctl[(size_t)e].phys >= 0 && !L.ctl[(size_t)e].caught) ++waiting;
        }
        for (const auto& L : lease_) in += (L.held && L.ready) ? 1 : 0;
        char at[32] = "", n[48];
        if (pages && page >= 0) std::snprintf(at, sizeof at, " (page %d)", page + 1);
        if (in == kRoles && (int)joined_.size() == kRoles && !everAll_)
            tell(std::string("hands: all six modules are in on Canyon's own profiles") + at + ". Every control is live where it stands; no map is needed.");
        else if (in == kRoles && (int)joined_.size() == kRoles) tell(std::string("hands: the Grid is back: all six modules are in") + at + ".");
        else if (in == kRoles) tell("hands: " + names + " back in" + at + ". All six are in.");
        else { std::snprintf(n, sizeof n, " %d of 6 are in.", in); tell("hands: " + names + (joined_.size() > 1 ? " have come in" : " has come in") + at + "." + n); }
        if (in == kRoles) everAll_ = true;
        if (waiting > 0) {
            std::snprintf(n, sizeof n, "%d", waiting);
            tell(std::string("       ") + n + (waiting == 1 ? " fader or pot stands" : " faders and pots stand") + " somewhere else than when Canyon last heard: each waits, its light ramping the way to go, until it is brought back.");
        }
        if (frames) tell("       (a TAPE module reports it cannot send plain MIDI: its faders will come in 40 ms frames, and takes will be rougher)");
        joined_.clear();
    }

    // Every module says where it sits, counted from the one the cable is in. Whatever that origin is, the six
    // belong in fixed places relative to each other: one that disagrees with the rest has another module's profile.
    void places() {
        int n = 0, bestN = 0, bx = 0, by = 0;
        for (int r = 0; r < kRoles; ++r) {
            const Lease& L = lease_[(size_t)r];
            if (!L.held) continue;
            ++n;
            const int dx = L.x - kRoleTable[r].col, dy = L.y + kRoleTable[r].row;
            int votes = 0;
            for (int q = 0; q < kRoles; ++q) {
                const Lease& Q = lease_[(size_t)q];
                if (Q.held && Q.x - kRoleTable[q].col == dx && Q.y + kRoleTable[q].row == dy) ++votes;
            }
            if (votes > bestN) { bestN = votes; bx = dx; by = dy; }
        }
        if (n < 3 || bestN * 2 <= n) return;        // too few to say who is right
        for (int r = 0; r < kRoles; ++r) {
            Lease& L = lease_[(size_t)r];
            if (!L.held) continue;
            const int col = L.x - bx, row = -(L.y - by);
            if (col == kRoleTable[r].col && row == kRoleTable[r].row) continue;
            const int code = (col + 64) * 128 + (row + 64);
            if (placeSaid_[(size_t)r] == code) continue;         // (said already, for this place)
            placeSaid_[(size_t)r] = code;
            std::string where = "somewhere it does not belong";
            for (int q = 0; q < kRoles; ++q) if (kRoleTable[q].col == col && kRoleTable[q].row == row) where = std::string("where the ") + kRoleTable[q].name + " belongs";
            tell(std::string("check: the ") + kRoleTable[r].name + " profile is on the module that sits " + where + ", going by where the modules say they are. Its controls will be another module's.");
        }
    }

    void sawSf000() {
        if (sf000Said_ || heldCount() > 0) return;
        sf000Said_ = true;
        tell("the Grid is speaking to SF-000: it is on an SF-000 page. The side button changes page; Canyon's profiles answer on theirs.");
    }

    // ---- lights --------------------------------------------------------------------------------
    static int level(float v) { return 4 + (int)std::lround(clampf(v, 0.0f, 1.0f) * 40.0f); }

    // A strip as one light can tell it: how much sound is where, and where its attacks are.
    void lookAtTapes() {
        for (int v = 0; v < kVoices; ++v) {
            TapeView& w = view_[(size_t)v];
            const TapeData* t = shown_.tape[v];
            if (t == w.t) continue;
            w.t = t;
            w.env.fill(0);
            w.onsets.clear();
            const int bins = (int)w.env.size();
            if (t == nullptr || t->n <= bins || (int)t->sig.size() < t->n) continue;
            std::array<float, 128> peak{};
            float top = 0.0f;
            for (int b = 0; b < bins; ++b) {
                const int a = (int)((long long)t->n * b / bins), z = (int)((long long)t->n * (b + 1) / bins);
                for (int i = a; i < z; i += 3) peak[(size_t)b] = std::max(peak[(size_t)b], std::fabs(t->sig[(size_t)i]));
                top = std::max(top, peak[(size_t)b]);
            }
            if (top > 1e-4f) for (int b = 0; b < bins; ++b) w.env[(size_t)b] = (uint8_t)std::lround(255.0 * std::sqrt((double)(peak[(size_t)b] / top)));
            for (int o : t->onsets) w.onsets.push_back((float)o / (float)(t->n - 1));
        }
    }
    // What is under the head of a voice: dark where the strip is empty, a glow where there is sound, bright on
    // an attack a strike would fall into. Slide the fader and the light reads the tape to you.
    int underHead(int v) const {
        const TapeView& w = view_[(size_t)v];
        const float cue = clampf(shown_.cue[v], 0.0f, 1.0f);
        const float reach = (float)(0.028 / kTapeSeconds);     // how far a strike reaches for an attack (Tape.cpp)
        for (float o : w.onsets) if (std::fabs(o - cue) <= reach) return 44;
        const int b = std::min((int)w.env.size() - 1, (int)(cue * (float)w.env.size()));
        return 6 + (int)std::lround(24.0 * (double)w.env[(size_t)b] / 255.0);
    }

    // ---- the lights that keep time ---------------------------------------------------------------
    int whenOf(int v) const { return Engine::steppedIndexOf(voiceParamId(v, VP_WHEN), shown_.value[voiceParamId(v, VP_WHEN)]); }
    // How hard a voice strikes on a sixteenth of the cycle (0: it does not), by the scheduler's own rule
    // (Engine::scheduleTick): WHEN under ENERGY's ceiling, offbeat voices sharing a tick they were folded onto,
    // the rung of ghosts at the top of ENERGY; never a muted voice, nor a strip in record. What the lights say
    // will strike is held against what the engine does strike in tools/tests.cpp.
    float strikeGain(int v, long long k) const {
        const Shown& s = shown_;
        if (s.muted[v] || s.armed == v) return 0.0f;
        const int cyc = std::max(16, s.cycleTicks);
        const WhenPos& w = whenPos(whenOf(v));
        if (w.level < 0) return 0.0f;
        float g = hitGain(w.level, w.off, k, s.ceiling, cyc);
        if (w.off && (float)w.level > s.ceiling) {
            int folded = 0;
            for (int u = 0; u < kVoices; ++u) {
                const WhenPos& x = whenPos(whenOf(u));
                if (x.level >= 0 && x.off && !s.muted[u] && (float)x.level > s.ceiling && hitGain(x.level, true, k, s.ceiling, cyc) > 0.02f) ++folded;
            }
            if (folded > 1) g *= 1.0f / std::sqrt((float)folded);
        }
        const float extra = clampf(s.ceiling - 7.0f, 0.0f, 1.0f);
        if (g <= 0.02f && extra > 0.0f && w.level < 7 && hitGain(w.level + 1, w.off, k, 8.0f, cyc) > 0.02f) g = 0.42f * extra;
        return g > 0.02f ? g : 0.0f;
    }
    struct Bar { int strike = 0, half = 0; };
    Bar barOf(int v, long long barOfCycle) const {
        Bar b;
        const int cyc = std::max(16, shown_.cycleTicks);
        for (int i = 0; i < 16; ++i) {
            const float g = strikeGain(v, (barOfCycle * 16 + i) % cyc);
            if (g >= 0.5f) b.strike |= 1 << i;
            else if (g > 0.0f) b.half |= 1 << i;
        }
        return b;
    }
    void sendTo(int r, int op, const std::vector<int>& payload) {
        Lease& L = lease_[(size_t)r];
        Frame f;
        f.op = op; f.role = r; f.session = L.session;
        L.hseq = (L.hseq + 1) & 16383;
        f.seq = L.hseq;
        for (int v : payload) if (f.length < kMaxPayload) f.payload[(size_t)f.length++] = (uint8_t)(v & 127);
        push(f);
    }
    static void sevens(std::vector<int>& p, int v, int n) { for (int i = 0; i < n; ++i) p.push_back((v >> (7 * i)) & 127); }
    static long long wrap(long long v, long long m) { return ((v % m) + m) % m; }
    Shape shapeOf(int r, long long barOfCycle) const {
        Shape w;
        for (int i = 0; i < 4; ++i) w.a[i] = w.b[i] = 0;
        const int mod = (int)kRoleTable[r].module;
        if (mod == modEN16) { const Bar x = barOf(sel_[r == 3 ? 0 : 1], barOfCycle); w.a[0] = x.strike; w.b[0] = x.half; }
        else if (mod == modEF44) for (int i = 0; i < 4; ++i) { const Bar x = barOf((r == 0 ? 0 : 4) + i, barOfCycle); w.a[i] = x.strike | x.half; }
        else w.a[0] = 0x1111;                                    // STRIKE: every beat
        return w;
    }

    // Tell each module what it needs to step its own lights: where the bar is and when the next sixteenth is
    // heard, how bright, and which sixteenths strike. A module is told where the bar is again once a beat, so its
    // own timer never drifts far; at once when time starts, stops, is struck anew or changes pace. Returns how
    // many frames it sent (never more than kTimeFramesPerService: what is left over goes at the next service).
    int keepTime(double now) {
        const Shown& s = shown_;
        const int cyc = std::max(16, s.cycleTicks), bars = cyc / 16;
        const bool run = haveClock_ && clock_.run && s.started && s.follow != 2 && clock_.period > 0.01;
        const double per = run ? clock_.period : 0.125;
        const float feel = s.value[globalParamId(GP_FEEL)];
        const double swing = (double)clampf(feel / 0.6f, 0.0f, 1.0f) * 0.34 * per;    // the offbeat sixteenths come this much later
        long long n = 0;            // the next sixteenth of the cycle
        long long cur = 0;          // the one sounding now (stopped: the one time would begin with)
        double when = 0.0;          // when the next is heard (without the swing)
        double since = 0.0;         // how long ago the one sounding now began
        // A module is only told of the sixteenth it is already waiting for, and only while there is time for the
        // telling to arrive: told any later it would be given the one after.
        bool window = false, before = false;
        if (run) {
            const double x = clock_.pos + (now - clock_.at) / per;      // where time is now, in sixteenths past the one
            const double fl = std::floor(x), known = std::floor(clock_.pos);
            when = clock_.at + (fl + 1.0 - clock_.pos) * per;
            since = (x - fl) * per;
            window = when - now >= kClockLead;
            n = wrap((long long)fl + 1, cyc);
            // (the engine's picture is of a moment not yet heard, so `now` can lie before it: nothing is said of
            // sixteenths before that picture's own, which, if time has just begun, never were)
            before = fl >= known && since < 0.12;
            cur = wrap((long long)std::max(fl, known), cyc);
        }
        const long long bar = cur / 16;
        const int par = bars > 1 ? (int)(bar & 1) : 0;
        const bool crossing = run && bars > 1 && cur % 16 == 0;     // a module may not be over the bar line yet
        const int nstep = (int)(n % 16), npar = bars > 1 ? (int)((n / 16) & 1) : 0;
        int sent = 0;
        const int turn = timeTurn_;
        timeTurn_ = (timeTurn_ + 1) % kRoles;

        // where the bar is
        for (int q = 0; q < kRoles && sent < kTimeFramesPerService; ++q) {
            const int r = (turn + q) % kRoles;
            Lease& L = lease_[(size_t)r];
            if (!L.held || !L.ready || r == 1) continue;        // (the middle EF44 keeps no time of its own)
            bool tell = !L.clockSent || L.clockRun != run, anew = tell;
            if (run && !tell) {
                // is the module, by what it was last told, about to step where and when it should?
                const double k = std::round((when - L.cWhen) / L.cPer);
                const long long expect = wrap(L.cN + (long long)k, L.cCyc);
                const double off = L.cWhen + k * L.cPer - when;
                if (L.cCyc != cyc || expect != n) tell = anew = true;                    // time was struck anew
                else if (std::fabs(off) > 0.004 || std::fabs(L.cPer - per) > 0.002 * per || std::fabs(L.cSwing - swing) > 0.001)
                    tell = now - L.clockAt >= 0.05;                                      // a new pace
                else if (now - L.clockAt >= 4.0 * per) tell = true;                      // once a beat
            }
            if (!tell || (run && !window)) continue;
            L.clockSent = true; L.clockRun = run; L.clockAt = now;
            L.cWhen = when; L.cPer = per; L.cSwing = swing; L.cN = n; L.cCyc = cyc;
            const double heard = when + ((nstep & 1) ? swing : 0.0);
            // (4: time has just begun, or begun again, and the sixteenth before this one is sounding: show it at once)
            std::vector<int> p = {(run ? 1 : 0) | (npar << 1) | (run && anew && before ? 4 : 0), nstep};
            sevens(p, run ? std::clamp((int)std::lround((heard - now) * 1000.0), 1, 16383) : 0, 2);
            sevens(p, std::clamp((int)std::lround(per * 64000.0), 1, (1 << 21) - 1), 3);
            sevens(p, std::clamp((int)std::lround(swing * 64000.0), 0, (1 << 21) - 1), 3);
            sendTo(r, opClock, p);
            ++sent;
        }
        // how bright
        for (int q = 0; q < kRoles && sent < kTimeFramesPerService; ++q) {
            const int r = (turn + q) % kRoles;
            Lease& L = lease_[(size_t)r];
            if (!L.held || !L.ready || now - L.lookAt <= kLookAgain) continue;
            L.lookAt = now;
            sendTo(r, opLook, {look[0], look[1], look[2], look[3], look[4], look[5]});
            ++sent;
        }
        // which sixteenths: the bar sounding now, and the next one, so a module has that before the bar line
        for (int q = 0; q < kRoles && sent < kTimeFramesPerService; ++q) {
            const int r = (turn + q) % kRoles;
            Lease& L = lease_[(size_t)r];
            if (!L.held || !L.ready || r == 1 || now - L.shapeAt < kShapeGap) continue;
            Shape w[2];
            w[par] = shapeOf(r, bar);
            // (in the first sixteenth of a bar a module may still be showing the bar before: that one is left be)
            w[1 - par] = crossing && L.shape[1 - par].told() ? L.shape[1 - par] : shapeOf(r, (bar + 1) % bars);
            if (w[0] == L.shape[0] && w[1] == L.shape[1] && now - L.shapeAt <= kShapeAgain) continue;
            L.shape[0] = w[0]; L.shape[1] = w[1]; L.shapeAt = now;
            std::vector<int> p;
            if ((int)kRoleTable[r].module == modEN16) {
                for (int z = 0; z < 2; ++z) { sevens(p, w[z].a[0], 3); sevens(p, w[z].b[0], 3); }
                sendTo(r, opGrid, p);
            } else {
                const bool side = (int)kRoleTable[r].module == modEF44;
                const int count = side ? 4 : 1, first = side ? 0 : 8;       // the WHEN knobs; STRIKE
                p.push_back(count);
                for (int i = 0; i < count; ++i) { p.push_back(first + i); sevens(p, w[0].a[i], 3); sevens(p, w[1].a[i], 3); }
                sendTo(r, opSteps, p);
            }
            ++sent;
        }
        return sent;
    }

    // What the light of an element should be now: (state, level).
    std::pair<int, int> want(int r, int e, double now) const {
        typedef std::pair<int, int> P;
        const Lease& L = lease_[(size_t)r];
        const Ctl& c = L.ctl[(size_t)e];
        const Shown& s = shown_;
        const char k = kindOf(r, e);
        if (k == 'f' || k == 'p') {
            const int id = absId_[(size_t)r][(size_t)e];
            if (id < 0) return P(stOff, 0);
            const int v = id / VP_COUNT;
            if (isTape(id) && s.armed == v) return P(s.rolling ? stTaking : stArmed, 0);
            if (!c.caught && c.phys >= 0) return P(c.phys < target(id, now) ? stPickupUp : stPickupDown, 0);
            if (isTape(id)) {
                if (s.pickupAt[v] >= 0.0f) return P(stripPos(s.value[id]) < s.pickupAt[v] ? stPickupUp : stPickupDown, 0);
                const int u = underHead(v);
                return P(u >= 44 ? stSelected : stLevel, u);        // amber: a strike would fall into an attack here
            }
            if (r == 1) {
                // the middle EF44's four faders are the phrase: the cycle in quarters, the pass moving through it
                if (!s.started || s.follow == 2) return P(stLevel, look[0]);
                const int quarter = std::min(3, (int)(4.0 * s.pos16 / (double)std::max(16, s.cycleTicks)));
                return P(stLevel, e - 4 == quarter ? look[1] : look[0]);
            }
            return P(stLevel, level(s.value[id]));
        }
        if (k == 'b') {
            switch (btnId_[(size_t)r][(size_t)e]) {
                case BTN_STRIKE: {
                    if (!s.started || s.choke || s.follow == 2) return P(stWait, 0);   // waiting for the strike (or the other machine's Start) that starts time
                    return P(stLevel, 5);                                   // (the module flashes it on each beat itself)
                }
                case BTN_CHOKE: return s.choke ? P(stFull, 0) : P(stLevel, 5);
                // FALL and RISE: amber on the one that is the shorter way home (both, from the far side of the scale)
                case BTN_BACK: if (!s.worlds) return (s.homeward == -1 || s.homeward == 2) ? P(stSelected, 40) : P(stLevel, 5);
                    return s.undo ? P(stUndo, 0) : P(stLevel, s.backKnobs + s.backTapes > 0 ? 30 : 5);
                case BTN_KEEP:
                    if (!s.worlds) return (s.homeward == 1 || s.homeward == 2) ? P(stSelected, 40) : P(stLevel, 5);
                    if (s.keepHeld) return P(s.keepReady ? stReady : stWait, 0);
                    return P(stLevel, s.placeUsed[std::min(std::max((int)s.keepPlace, 0), kPlaces - 1)] ? 30 : 5);
                default: return P(stOff, 0);
            }
        }
        const int id = turnId_[(size_t)r][(size_t)e];
        if (id < 0) return P(stOff, 0);
        if (id < kVoices * VP_COUNT) {
            const int v = id / VP_COUNT, p = id % VP_COUNT;
            if (p == VP_WHEN) {
                if (s.armed == v) return P(s.rolling ? stTaking : stArmed, 0);
                if (s.muted[v]) return P(stMuted, 0);                    // blue: waiting to be let back in
                const int at = Engine::steppedIndexOf(id, s.value[id]);
                if (at == 0) return P(stOff, 0);                         // dark: this voice has no place in the bar
                return P(sel_[v < 4 ? 0 : 1] == v ? stSelected : stLevel, 4 + (int)std::lround(40.0 * at / (kWhenCount - 1)));   // amber: the voice its side's EN16 is showing
            }
        }
        // RING: red on its own body, amber on another (pressed to choose it), dark at "tape"
        if (id < kVoices * VP_COUNT && id % VP_COUNT == VP_RING) {
            const int b = s.body[id / VP_COUNT];
            if (b == BODY_TAPE) return P(stLevel, 3);
            if (b != BODY_OWN) return P(stSelected, std::max(12, level(s.value[id])));
        }
        if (id == globalParamId(GP_PULSE) && s.sessionRec) return P(stArmed, 0);      // the session is being recorded: blinking, as record does
        return P(stLevel, level(s.value[id]));
    }

    // Tell a module every light that has changed (or every light). True if anything was sent.
    bool feed(int r, bool all, double now) {
        Lease& L = lease_[(size_t)r];
        if ((int)kRoleTable[r].module == modEN16) return false;       // an EN16 is a bar of sixteen steps: it lights itself (keepTime)
        bool sentAny = false;
        Frame f;
        f.op = opFeedback; f.role = r; f.session = L.session;
        int n = 0;
        f.length = 1;
        auto flush = [&] {
            if (f.length <= 1) return;
            L.hseq = (L.hseq + 1) & 16383;
            f.seq = L.hseq;
            f.payload[0] = (uint8_t)n;
            push(f);
            L.fedAt = now;
            sentAny = true;
            f.length = 1; n = 0;
        };
        for (int e = 0; e < elements(r); ++e) {
            Ctl& c = L.ctl[(size_t)e];
            const std::pair<int, int> w = want(r, e, now);
            const int lv = w.second < 0 ? 0 : (w.second > 127 ? 127 : w.second);
            if (!all && w.first == c.fedState && lv == c.fedLevel) continue;
            c.fedState = w.first; c.fedLevel = lv;
            f.payload[(size_t)f.length++] = (uint8_t)e;
            f.payload[(size_t)f.length++] = (uint8_t)w.first;
            f.payload[(size_t)f.length++] = (uint8_t)lv;
            if (++n == 33) flush();
        }
        flush();
        return sentAny;
    }

    // ---- state ---------------------------------------------------------------------------------
    std::mutex m_;
    std::array<Lease, kRoles> lease_{};
    std::array<std::array<int, 16>, kRoles> turnId_{}, pushId_{}, absId_{}, btnId_{};
    std::array<int, kNumParams> wrote_{};          // a fader's or pot's place as last passed on (-1: never)
    std::array<double, kNumParams> wroteAt_{};
    std::vector<Bytes> pending_;
    Shown shown_;
    bool haveShown_ = false, haveClock_ = false;
    StepClock clock_;
    int sel_[2] = {GROUND, DEEP};
    std::array<TapeView, kVoices> view_{};
    int feedTurn_ = 0, timeTurn_ = 0;
    std::vector<int> joined_;
    double joinedAt_ = 0.0;
    std::array<bool, kRoles> mismatchSaid_{}, hashSaid_{}, framesSaid_{}, twiceSaid_{};
    std::array<double, kRoles> askedAt_ = filled(-1.0e9);       // when each was last asked to say HELLO again
    std::array<Heard, kRoles> heard_{};
    std::array<int, kRoles> placeSaid_{};
    bool versionSaid_ = false, sf000Said_ = false, stopping_ = false, everAll_ = false;
    long dropped_ = 0, late_ = 0, otherSession_ = 0;
    std::mt19937 rng_;
};

} // namespace grid
} // namespace canyon
