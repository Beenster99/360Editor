// Writes a plain .wav file for a test: stereo, 48 kHz, with `sample(i)` in both channels.
#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>

template <class F> void writeWav(const std::filesystem::path& file, int64_t samples, F&& sample) {
    std::ofstream out(file, std::ios::binary);
    const auto put = [&](uint32_t v, int bytes) { for (int i = 0; i < bytes; ++i) out.put(char(v >> (8 * i))); };
    out << "RIFF";
    put(uint32_t(36 + samples * 4), 4);
    out << "WAVEfmt ";
    put(16, 4), put(1, 2), put(2, 2), put(48000, 4), put(48000 * 4, 4), put(4, 2), put(16, 2);
    out << "data";
    put(uint32_t(samples * 4), 4);
    for (int64_t i = 0; i < samples; ++i) put(uint16_t(sample(i)), 2), put(uint16_t(sample(i)), 2);
}
