// CANYON - MIDI clock, out and in.
//
// Out: Canyon's pulse as 24 ticks to the beat, with Start when time begins (the
// first STRIKE, or a STRIKE out of a CHOKE, which begins it again) and Stop when
// Canyon quits. The ticks are not made by a timer: the engine says at which of
// its own samples each one falls (Engine::popClock), and here each is sent at
// the moment that sample is heard. So the clock cannot drift from the sound,
// however long the night.
//
// In: every tick that arrives is stamped with the engine sample it arrived at
// and handed to the engine, whose pulse follows (Engine::clockTick).
//
// Both need to know how the computer's clock and the engine's samples lie
// against each other. TimeMap learns that from when the sound card asks for
// each buffer, smoothed, because those moments are ragged.
#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <thread>
#include <vector>
#ifdef __APPLE__
#include <pthread.h>
#include <pthread/qos.h>
#endif

#include "../engine/Engine.h"

namespace canyon {

inline double steadyNow() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// Which moment of the computer's clock goes with which sample of the engine's. A delay-locked loop on the
// times the sound card asked for buffers (after F. Adriaensen, "Using a DLL to filter time").
class TimeMap {
public:
    void reset(double sampleRate) { fs_ = sampleRate; have_ = false; seq_.store(0); }

    // The audio callback, before it asks the engine for samples [sample, sample + frames).
    void mark(long long sample, double now) {
        double t, spp;
        if (!have_) { t = now; spp = 1.0 / fs_; have_ = true; }
        else {
            const double n = (double)(sample - s_.load(std::memory_order_relaxed));
            if (n <= 0.0) return;
            const double spp0 = spp_.load(std::memory_order_relaxed);
            const double pred = t_.load(std::memory_order_relaxed) + n * spp0;
            const double e = now - pred;
            if (std::fabs(e) > 0.25) { t = now; spp = 1.0 / fs_; }      // the sound card stopped and started: begin again
            else {
                const double w = 6.283185307179586 * 0.4 * n / fs_;     // 0.4 Hz: seconds to settle, ragged callbacks ironed flat
                t = pred + 1.4142135623730951 * w * e;
                spp = spp0 + w * w * e / n;
            }
        }
        seq_.fetch_add(1, std::memory_order_acq_rel);     // odd: being written
        s_.store(sample, std::memory_order_relaxed);
        t_.store(t, std::memory_order_relaxed);
        spp_.store(spp, std::memory_order_relaxed);
        seq_.fetch_add(1, std::memory_order_release);
    }

    bool ready() const { return seq_.load(std::memory_order_acquire) >= 2; }
    // When the engine makes that sample (seconds of the steady clock). It is heard one output latency later.
    double wallOf(double sample) const { long long s; double t, spp; read(s, t, spp); return t + (sample - (double)s) * spp; }
    // The sample the engine is making at that moment.
    double sampleAt(double wall) const { long long s; double t, spp; read(s, t, spp); return (double)s + (wall - t) / spp; }

private:
    void read(long long& s, double& t, double& spp) const {
        for (;;) {
            const uint32_t a = seq_.load(std::memory_order_acquire);
            s = s_.load(std::memory_order_relaxed); t = t_.load(std::memory_order_relaxed); spp = spp_.load(std::memory_order_relaxed);
            if (!(a & 1u) && seq_.load(std::memory_order_acquire) == a) return;
        }
    }
    double fs_ = 48000.0;
    bool have_ = false;                    // (the audio thread's)
    std::atomic<uint32_t> seq_{0};
    std::atomic<long long> s_{0};
    std::atomic<double> t_{0.0}, spp_{1.0 / 48000.0};
};

// What to send and when. No thread, no port: collect() takes what the engine has said, due() gives back what
// should go out by a given moment. ClockOut below is this with a thread and a port; the tests use it bare.
class ClockPlan {
public:
    struct Out { uint8_t byte; double at; };          // a MIDI real-time byte, and the moment it was meant for

    void collect(Engine& e) {
        ClockMark m;
        while (e.popClock(m)) {
            if (m.epoch != epoch_) {
                // time began again: what was laid out for the old time and not yet said is void
                epoch_ = m.epoch;
                pending_.erase(std::remove_if(pending_.begin(), pending_.end(), [&](const ClockMark& p) { return p.epoch != m.epoch; }), pending_.end());
            }
            pending_.push_back(m);
        }
    }
    // Everything due at or before now, in order. latency: how long after the engine makes a sample it is heard.
    void due(const TimeMap& map, double latency, double now, std::vector<Out>& out) {
        size_t n = 0;
        while (n < pending_.size()) {
            const ClockMark& m = pending_[n];
            double at = map.wallOf(m.when) + latency;
            if (m.kind == ClockMark::Start) at -= kStartLead;        // Start goes a moment before the tick that is the one,
            else if (m.kind == ClockMark::Stop) at -= 2.0 * kStartLead;   // and a Stop before a Start that follows it at once
            if (at > now) break;
            if (m.kind == ClockMark::Tick) { if (running_) out.push_back({0xF8, at}); }
            else if (m.kind == ClockMark::Start) { out.push_back({0xFA, at}); running_ = true; }
            else if (m.kind == ClockMark::Continue) { out.push_back({0xFB, at}); running_ = true; }
            else { if (running_) out.push_back({0xFC, at}); running_ = false; }
            ++n;
        }
        pending_.erase(pending_.begin(), pending_.begin() + (long)n);
    }
    // When the next thing is due (a large number if nothing is waiting).
    double next(const TimeMap& map, double latency) const {
        if (pending_.empty()) return 1.0e18;
        const ClockMark& m = pending_.front();
        return map.wallOf(m.when) + latency - (m.kind == ClockMark::Start ? kStartLead : (m.kind == ClockMark::Stop ? 2.0 * kStartLead : 0.0));
    }
    bool running() const { return running_; }
    static constexpr double kStartLead = 0.0015;

private:
    std::vector<ClockMark> pending_;
    uint32_t epoch_ = 0;
    bool running_ = false;
};

// The thread that says it. send must be quick and safe to call from here (a MIDI port's send).
class ClockOut {
public:
    ~ClockOut() { stop(); }
    std::function<void(uint8_t)> send;

    void start(Engine* engine, const TimeMap* map, double latencySeconds) {
        engine_ = engine; map_ = map; latency_ = latencySeconds;
        if (run_.exchange(true)) return;
        thread_ = std::thread([this] { loop(); });
    }
    void stop() {
        if (!run_.exchange(false)) return;
        if (thread_.joinable()) thread_.join();
        if (plan_.running() && send) send(0xFC);          // Canyon is going: whatever follows it is told to stop
    }

private:
    void loop() {
#ifdef __APPLE__
        pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);   // woken on time, not when it suits the scheduler
#endif
        std::vector<ClockPlan::Out> out;
        while (run_.load()) {
            plan_.collect(*engine_);
            if (!map_->ready()) { std::this_thread::sleep_for(std::chrono::milliseconds(2)); continue; }
            out.clear();
            plan_.due(*map_, latency_, steadyNow(), out);
            for (const auto& o : out) if (send) send(o.byte);
            // Sleep to just short of the next one, then watch the clock for it; never longer than a millisecond,
            // because a Start is not known until it happens.
            const double wait = plan_.next(*map_, latency_) - steadyNow();
            if (wait > 0.0004) std::this_thread::sleep_for(std::chrono::duration<double>(std::min(wait - 0.0002, 0.001)));
            else if (wait > 0.0) { while (run_.load() && steadyNow() < plan_.next(*map_, latency_)) std::this_thread::yield(); }
        }
    }

    Engine* engine_ = nullptr;
    const TimeMap* map_ = nullptr;
    double latency_ = 0.0;
    ClockPlan plan_;
    std::atomic<bool> run_{false};
    std::thread thread_;
};

} // namespace canyon
