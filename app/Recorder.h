// CANYON - the session on tape: what comes out of the instrument, written to
// disk as it is played. 24-bit stereo WAV at the sound card's rate. The audio
// thread only ever drops samples into a ring; a thread of its own writes them,
// keeps the file's header true every couple of seconds (so a crash or a pulled
// plug costs seconds, not the session), and starts a new file before one grows
// past what a WAV can say about itself (four gigabytes; this splits well short
// of two, about two hours at 48 kHz). The files of one session butt together
// sample for sample.
#pragma once
#include <atomic>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

namespace canyon {

class Recorder {
public:
    ~Recorder() { stop(); }

    // Files are named "<stem>.wav", then "<stem> part 2.wav" and so on, in dir (made if it is not there).
    // False, with the reason, if the first file cannot be opened.
    bool start(const std::string& dir, const std::string& stem, int sampleRate, std::string* why = nullptr) {
        stop();
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        dir_ = dir; stem_ = stem; rate_ = sampleRate;
        part_ = 0; frames_ = 0; dropped_.store(0); paths_.clear();
        ring_.assign((size_t)(sampleRate > 0 ? sampleRate : 48000) * 2 * 8, 0.0f);   // eight seconds of slack
        w_.store(0); r_.store(0);
        if (!open()) { if (why) *why = "cannot write to " + dir; return false; }
        quit_.store(false);
        writer_ = std::thread([this] { loop(); });
        active_.store(true);
        return true;
    }

    // The audio thread. Never waits: if the disk has fallen eight seconds behind, what does not fit is lost and counted.
    void push(const float* l, const float* r, int n) {
        if (!active_.load(std::memory_order_relaxed)) return;
        const size_t cap = ring_.size();
        size_t w = w_.load(std::memory_order_relaxed);
        const size_t rd = r_.load(std::memory_order_acquire);
        const size_t room = cap - (w - rd);
        const size_t want = (size_t)n * 2;
        if (want > room) { dropped_.fetch_add(n, std::memory_order_relaxed); return; }
        for (int i = 0; i < n; ++i) { ring_[w % cap] = l[i]; ++w; ring_[w % cap] = r[i]; ++w; }
        w_.store(w, std::memory_order_release);
    }

    // Finishes the file. Returns the seconds recorded (0 if it was not recording).
    double stop() {
        if (!writer_.joinable()) return 0.0;
        active_.store(false);
        quit_.store(true);
        writer_.join();
        return seconds();
    }

    bool recording() const { return active_.load(); }
    double seconds() const { return rate_ > 0 ? (double)frames_.load() / (double)rate_ : 0.0; }
    long long dropped() const { return dropped_.load(); }
    const std::vector<std::string>& paths() const { return paths_; }   // (after stop, or from the thread that started it)

    // Now, as a file name can carry it: "2026-12-10 15-42-07".
    static std::string stamp() {
        const std::time_t t = std::time(nullptr);
        std::tm tm{};
        localtime_r(&t, &tm);
        char b[64];
        std::strftime(b, sizeof b, "%Y-%m-%d %H-%M-%S", &tm);
        return b;
    }

    // Tests only: split after this many bytes of audio instead of 1.9 GB.
    void setSplitBytes(uint64_t n) { splitBytes_ = n - n % 6; }

private:
    static void put32(FILE* f, uint32_t v) { const uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)}; std::fwrite(b, 1, 4, f); }
    static void put16(FILE* f, uint16_t v) { const uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)}; std::fwrite(b, 1, 2, f); }

    void header(uint32_t dataBytes) {
        std::fseek(f_, 0, SEEK_SET);
        std::fwrite("RIFF", 1, 4, f_); put32(f_, 36 + dataBytes); std::fwrite("WAVE", 1, 4, f_);
        std::fwrite("fmt ", 1, 4, f_); put32(f_, 16); put16(f_, 1); put16(f_, 2); put32(f_, (uint32_t)rate_);
        put32(f_, (uint32_t)rate_ * 6); put16(f_, 6); put16(f_, 24);
        std::fwrite("data", 1, 4, f_); put32(f_, dataBytes);
    }
    bool open() {
        ++part_;
        std::string name = stem_;
        if (part_ > 1) name += " part " + std::to_string(part_);
        const std::string path = dir_ + "/" + name + ".wav";
        f_ = std::fopen(path.c_str(), "wb");
        if (!f_) return false;
        paths_.push_back(path);
        bytes_ = 0;
        header(0);
        std::fflush(f_);
        return true;
    }
    void close() {
        if (!f_) return;
        header((uint32_t)bytes_);
        std::fclose(f_);
        f_ = nullptr;
    }
    void loop() {
        std::vector<uint8_t> out;
        auto lastTrue = std::chrono::steady_clock::now();
        for (;;) {
            const bool last = quit_.load();
            const size_t cap = ring_.size();
            size_t r = r_.load(std::memory_order_relaxed);
            const size_t w = w_.load(std::memory_order_acquire);
            size_t n = w - r;                       // floats waiting (always whole frames)
            while (n > 0 && f_) {
                size_t take = std::min<size_t>(n, 16384);
                if (bytes_ + take * 3 > splitBytes_) take = (size_t)((splitBytes_ - bytes_) / 3);
                if (take == 0) { close(); if (!open()) break; continue; }
                out.resize(take * 3);
                for (size_t i = 0; i < take; ++i) {
                    float v = ring_[(r + i) % cap];
                    v = v > 1.0f ? 1.0f : (v < -1.0f ? -1.0f : v);
                    const int32_t s = (int32_t)std::lrint((double)v * 8388607.0);
                    out[i * 3] = (uint8_t)s; out[i * 3 + 1] = (uint8_t)(s >> 8); out[i * 3 + 2] = (uint8_t)(s >> 16);
                }
                std::fwrite(out.data(), 1, out.size(), f_);
                bytes_ += out.size();
                frames_.fetch_add((long long)(take / 2));
                r += take; n -= take;
                r_.store(r, std::memory_order_release);
            }
            const auto now = std::chrono::steady_clock::now();
            if (f_ && now - lastTrue > std::chrono::seconds(2)) {
                // make the file true as it stands, so that losing power loses only what came after
                header((uint32_t)bytes_);
                std::fseek(f_, 0, SEEK_END);
                std::fflush(f_);
                lastTrue = now;
            }
            if (last) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        close();
    }

    std::string dir_, stem_;
    std::vector<std::string> paths_;
    int rate_ = 48000, part_ = 0;
    FILE* f_ = nullptr;
    uint64_t bytes_ = 0, splitBytes_ = 1900000000ull - 1900000000ull % 6;
    std::vector<float> ring_;
    std::atomic<size_t> w_{0}, r_{0};
    std::atomic<bool> active_{false}, quit_{false};
    std::atomic<long long> frames_{0}, dropped_{0};
    std::thread writer_;
};

} // namespace canyon
