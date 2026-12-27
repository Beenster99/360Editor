// Takes the roar and rumble of wind out of a sound and keeps what has a pitch, such as an engine. Wind is a wide smear that is
// strongest at the bottom; an engine is a row of narrow peaks that stand out from it.
#pragma once

#include <cstddef>
#include <memory>
#include <vector>

struct AVTXContext;

namespace e360 {

// A real Fourier transform and its inverse, one after the other, on one piece of sound.
class Spectrum {
public:
    explicit Spectrum(int size);
    ~Spectrum();
    Spectrum(const Spectrum&) = delete;
    int bins() const { return m_size / 2 + 1; }
    float* time() { return m_time; }  // `size` samples
    float* bin(int i) { return m_bins + i * 2; }  // real and imaginary part
    void forward();
    void backward();  // back in time(), as loud as before; spoils the bins

private:
    int m_size;
    float *m_time, *m_bins;
    AVTXContext *m_forward = nullptr, *m_backward = nullptr;
    void (*m_run)(AVTXContext*, void*, void*, ptrdiff_t) = nullptr;
    void (*m_runBack)(AVTXContext*, void*, void*, ptrdiff_t) = nullptr;
};

// One channel at 48 kHz, piece by piece.
class WindFilter {
public:
    explicit WindFilter(double strength);
    // Adds what is ready to `out`. In all it gives back as much as it was given, but kLate samples later.
    void run(const float* samples, size_t count, std::vector<float>& out);
    static constexpr int kSize = 4096, kHop = kSize / 4, kLate = kSize;

private:
    void piece();
    double m_strength;
    std::shared_ptr<Spectrum> m_spectrum = std::make_shared<Spectrum>(kSize);  // copies of a filter take turns with it
    std::vector<float> m_window, m_in, m_sum;
    std::vector<double> m_power, m_gain, m_slope, m_fade, m_log, m_floor;
    int m_skip;  // samples of the run-up still to be left out
    bool m_fresh = true;
};

}  // namespace e360
