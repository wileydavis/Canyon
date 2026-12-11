// CANYON - the feed: the one reader of what the engine shows of itself.
// The engine hands its picture to a single collector (Engine::popShown); the
// screen and the Grid's lights both want it, so this collects and both look here.
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstddef>
#include <mutex>
#include <thread>

#include "../engine/Engine.h"

namespace canyon {

class Feed {
public:
    ~Feed() { stop(); }

    // Without the thread (tests and the self-test collect by hand, with pump()).
    void attach(Engine* engine) { engine_ = engine; }

    void start(Engine* engine) {
        engine_ = engine;
        if (run_.exchange(true)) return;
        thread_ = std::thread([this] { while (run_.load()) { pump(); std::this_thread::sleep_for(std::chrono::milliseconds(4)); } });
    }
    void stop() {
        if (!run_.exchange(false)) return;
        if (thread_.joinable()) thread_.join();
    }
    // Collect what the engine has published since the last call (the thread does this; tests may do it by hand).
    void pump() {
        if (!engine_) return;
        Shown s;
        bool got = false;
        while (engine_->popShown(s)) got = true;
        if (!got) return;
        std::lock_guard<std::mutex> g(m_);
        latest_ = s;
        have_ = true;
        ++serial_;
    }
    // The newest picture, and a number that changes with each new one. False until there has been one.
    bool latest(Shown& s, uint64_t* serial = nullptr) {
        std::lock_guard<std::mutex> g(m_);
        if (serial) *serial = serial_;
        if (!have_) return false;
        s = latest_;
        return true;
    }

private:
    Engine* engine_ = nullptr;
    std::atomic<bool> run_{false};
    std::thread thread_;
    std::mutex m_;
    Shown latest_;
    bool have_ = false;
    uint64_t serial_ = 0;
};

} // namespace canyon
