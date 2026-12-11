// CANYON - minimal WAV reading and writing. Header only.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace canyon {

struct WavData {
    int sampleRate = 48000;
    int channels = 1;
    std::vector<float> samples; // interleaved
    size_t frames() const { return channels ? samples.size() / (size_t)channels : 0; }
};

inline bool writeWavFloat(const std::string& path, const float* interleaved, size_t frames, int channels, int sampleRate) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    uint32_t dataBytes = (uint32_t)(frames * (size_t)channels * 4);
    auto w32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto w16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); w32(36 + dataBytes); std::fwrite("WAVE", 1, 4, f);
    std::fwrite("fmt ", 1, 4, f); w32(16); w16(3); w16((uint16_t)channels); w32((uint32_t)sampleRate);
    w32((uint32_t)(sampleRate * channels * 4)); w16((uint16_t)(channels * 4)); w16(32);
    std::fwrite("data", 1, 4, f); w32(dataBytes);
    std::fwrite(interleaved, 4, frames * (size_t)channels, f);
    std::fclose(f);
    return true;
}

inline bool writeWav16(const std::string& path, const float* interleaved, size_t frames, int channels, int sampleRate) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    uint32_t dataBytes = (uint32_t)(frames * (size_t)channels * 2);
    auto w32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto w16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); w32(36 + dataBytes); std::fwrite("WAVE", 1, 4, f);
    std::fwrite("fmt ", 1, 4, f); w32(16); w16(1); w16((uint16_t)channels); w32((uint32_t)sampleRate);
    w32((uint32_t)(sampleRate * channels * 2)); w16((uint16_t)(channels * 2)); w16(16);
    std::fwrite("data", 1, 4, f); w32(dataBytes);
    std::vector<int16_t> buf(frames * (size_t)channels);
    for (size_t i = 0; i < buf.size(); ++i) {
        float v = interleaved[i];
        if (v > 1.0f) v = 1.0f;
        if (v < -1.0f) v = -1.0f;
        buf[i] = (int16_t)(v * 32767.0f);
    }
    std::fwrite(buf.data(), 2, buf.size(), f);
    std::fclose(f);
    return true;
}

// Reads PCM 16/24/32 and float 32 WAV files.
inline bool readWav(const std::string& path, WavData& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char id[4];
    uint32_t sz = 0;
    if (std::fread(id, 1, 4, f) != 4 || std::memcmp(id, "RIFF", 4) != 0) { std::fclose(f); return false; }
    if (std::fread(&sz, 4, 1, f) != 1) { std::fclose(f); return false; }
    if (std::fread(id, 1, 4, f) != 4 || std::memcmp(id, "WAVE", 4) != 0) { std::fclose(f); return false; }
    uint16_t fmt = 0, ch = 0, bits = 0;
    uint32_t sr = 0;
    bool haveFmt = false;
    while (std::fread(id, 1, 4, f) == 4 && std::fread(&sz, 4, 1, f) == 1) {
        if (std::memcmp(id, "fmt ", 4) == 0) {
            std::vector<uint8_t> b(sz);
            if (std::fread(b.data(), 1, sz, f) != sz || sz < 16) { std::fclose(f); return false; }
            std::memcpy(&fmt, &b[0], 2); std::memcpy(&ch, &b[2], 2); std::memcpy(&sr, &b[4], 4); std::memcpy(&bits, &b[14], 2);
            if (fmt == 0xFFFE && sz >= 26) std::memcpy(&fmt, &b[24], 2); // extensible
            haveFmt = true;
        } else if (std::memcmp(id, "data", 4) == 0 && haveFmt) {
            std::vector<uint8_t> b(sz);
            size_t got = std::fread(b.data(), 1, sz, f);
            size_t bytesPer = bits / 8;
            if (!bytesPer || !ch) { std::fclose(f); return false; }
            size_t n = got / bytesPer;
            out.sampleRate = (int)sr; out.channels = ch; out.samples.resize(n);
            for (size_t i = 0; i < n; ++i) {
                const uint8_t* p = &b[i * bytesPer];
                float v = 0.0f;
                if (fmt == 3 && bits == 32) { std::memcpy(&v, p, 4); }
                else if (bits == 16) { int16_t s; std::memcpy(&s, p, 2); v = s / 32768.0f; }
                else if (bits == 24) { int32_t s = (p[0] | (p[1] << 8) | (p[2] << 16)); if (s & 0x800000) s |= ~0xFFFFFF; v = s / 8388608.0f; }
                else if (bits == 32) { int32_t s; std::memcpy(&s, p, 4); v = (float)(s / 2147483648.0); }
                out.samples[i] = v;
            }
            std::fclose(f);
            return true;
        } else {
            std::fseek(f, (long)(sz + (sz & 1)), SEEK_CUR);
        }
    }
    std::fclose(f);
    return false;
}

} // namespace canyon
