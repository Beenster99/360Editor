#include "words/SpeechReader.h"

#include "speech/Microphones.h"

#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <fstream>
#include <numbers>
#include <stdexcept>
#include <thread>

namespace e360 {
namespace {

// Fixed by the model: how it wants sound measured, as in NVIDIA's NeMo.
constexpr int kWindow = 400, kHop = 160, kFft = 512, kBands = 128;
constexpr double kFrame = 0.08;  // seconds for each of its answers
constexpr int64_t kEncoded = 1024, kMemory = 640;

void fft(std::array<std::complex<float>, kFft>& a) {
    static const auto turns = [] {
        std::array<std::complex<float>, kFft / 2> t;
        for (int i = 0; i < kFft / 2; ++i) t[size_t(i)] = std::polar(1.f, float(-2 * std::numbers::pi * i / kFft));
        return t;
    }();
    for (size_t i = 1, j = 0; i < kFft; ++i) {
        size_t bit = kFft >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t n = 2; n <= kFft; n *= 2)
        for (size_t from = 0; from < kFft; from += n)
            for (size_t k = 0; k < n / 2; ++k) {
                const auto x = a[from + k], y = a[from + k + n / 2] * turns[k * (kFft / n)];
                a[from + k] = x + y;
                a[from + k + n / 2] = x - y;
            }
}

// How much of each frequency goes into each band. Bands are evenly spaced up to 1 kHz and then ever wider (Slaney's scale).
const std::vector<std::array<float, kFft / 2 + 1>>& bands() {
    static const auto made = [] {
        const auto toMel = [](double hz) { return hz < 1000 ? hz * 3 / 200 : 15 + std::log(hz / 1000) * 27 / std::log(6.4); };
        const auto toHz = [](double mel) { return mel < 15 ? mel * 200 / 3 : 1000 * std::exp((mel - 15) * std::log(6.4) / 27); };
        std::vector<std::array<float, kFft / 2 + 1>> out(kBands);
        const double top = toMel(kHearRate / 2.0);
        for (int b = 0; b < kBands; ++b) {
            const double low = toHz(top * b / (kBands + 1)), middle = toHz(top * (b + 1) / (kBands + 1)), high = toHz(top * (b + 2) / (kBands + 1));
            for (int i = 0; i <= kFft / 2; ++i) {
                const double hz = double(i) * kHearRate / kFft;
                out[size_t(b)][size_t(i)] = float(std::max(0.0, std::min((hz - low) / (middle - low), (high - hz) / (high - middle))) * 2 / (high - low));
            }
        }
        return out;
    }();
    return made;
}

// Loudness in each band for each hundredth of a second, evened out over the piece: bands by time.
std::vector<float> measure(std::span<const float> x, int64_t& count) {
    static const auto window = [] {
        std::array<float, kWindow> w;
        for (int i = 0; i < kWindow; ++i) w[size_t(i)] = float(0.5 - 0.5 * std::cos(2 * std::numbers::pi * i / (kWindow - 1)));
        return w;
    }();
    const auto n = int64_t(x.size());
    count = n / kHop;
    std::vector<float> out(size_t(kBands * count));
    const auto sample = [&](int64_t i) { return i < 0 || i >= n ? 0.f : i == 0 ? x[0] : x[size_t(i)] - 0.97f * x[size_t(i - 1)]; };
    std::array<std::complex<float>, kFft> a;
    std::array<float, kFft / 2 + 1> power;
    for (int64_t t = 0; t < count; ++t) {
        a.fill(0);
        for (int i = 0; i < kWindow; ++i) a[size_t(i + (kFft - kWindow) / 2)] = window[size_t(i)] * sample(t * kHop - kWindow / 2 + i);
        fft(a);
        for (size_t i = 0; i < power.size(); ++i) power[i] = std::norm(a[i]);
        for (size_t b = 0; b < kBands; ++b) {
            float sum = 0;
            const auto& band = bands()[b];
            for (size_t i = 0; i < power.size(); ++i) sum += band[i] * power[i];
            out[b * size_t(count) + size_t(t)] = std::log(sum + 0x1p-24f);
        }
    }
    for (int64_t b = 0; b < kBands; ++b) {
        const auto row = std::span(out).subspan(size_t(b * count), size_t(count));
        double mean = 0, spread = 0;
        for (float v : row) mean += v;
        mean /= double(count);
        for (float v : row) spread += (v - mean) * (v - mean);
        spread = std::sqrt(spread / double(std::max<int64_t>(1, count - 1))) + 1e-5;
        for (float& v : row) v = float((v - mean) / spread);
    }
    return out;
}

// From `from` up to `to`, both in steps of kHeardStep.
struct Stretch { size_t from, to; };

constexpr double kMargin = 0.4, kLongest = 24;  // seconds
constexpr uint8_t kMaybe = 50;  // of 255. Low, because the reader itself is hard to fool with noise.

// The parts worth reading, each short enough to read at once.
std::vector<Stretch> worthReading(const Heard& heard) {
    const auto steps = [](double seconds) { return size_t(std::lround(seconds / kHeardStep)); };
    std::vector<Stretch> out;
    for (size_t i = 0; i < heard.size(); ++i) {
        if (heard[i] < kMaybe) continue;
        const Stretch s{i - std::min(i, steps(kMargin)), std::min(heard.size(), i + 1 + steps(kMargin))};
        if (!out.empty() && s.from <= out.back().to) out.back().to = std::max(out.back().to, s.to);
        else out.push_back(s);
    }
    for (size_t i = 0; i < out.size(); ++i) {
        if (out[i].to - out[i].from <= steps(kLongest)) continue;
        // Cut where it is quietest, in the last third of what fits.
        const auto first = heard.begin() + ptrdiff_t(out[i].from + steps(kLongest * 2 / 3)), last = heard.begin() + ptrdiff_t(out[i].from + steps(kLongest));
        const size_t cut = size_t(std::min_element(first, last) - heard.begin()) + 1;
        const Stretch rest{cut, out[i].to};
        out[i].to = cut;
        out.insert(out.begin() + ptrdiff_t(i) + 1, rest);
    }
    return out;
}

constexpr uint8_t kSure = 200;
constexpr double kMissed = 0.6;  // seconds

// Speech in the part that none of the words lies in. After a pause the reader sometimes leaves out a whole sentence.
std::vector<Stretch> unread(const Heard& heard, Stretch part, const std::vector<Word>& words) {
    std::vector<Stretch> out;
    const auto flush = [&](size_t from, size_t to) {
        if (double(to - from) * kHeardStep >= kMissed - 1e-6) out.push_back({from, to});
    };
    size_t from = part.from;
    for (size_t i = part.from; i < part.to; ++i) {
        const double a = double(i) * kHeardStep, b = a + kHeardStep;
        const bool said = std::any_of(words.begin(), words.end(), [&](const Word& w) { return w.end + 0.2 > a && w.start - 0.2 < b; });
        if (said || i >= heard.size() || heard[i] < kSure) {
            flush(from, i);
            from = i + 1;
        }
    }
    flush(from, std::max(from, part.to));
    return out;
}

}  // namespace

struct SpeechReader::Parts {
    Ort::Env env{ORT_LOGGING_LEVEL_ERROR, "360Editor"};
    std::unique_ptr<Ort::Session> encoder, decoder, joiner;
    std::vector<std::string> tokens;
};

const std::vector<std::string>& SpeechReader::files() {
    static const std::vector<std::string> names{"encoder.int8.onnx", "decoder.int8.onnx", "joiner.int8.onnx", "tokens.txt"};
    return names;
}

SpeechReader::SpeechReader(const std::filesystem::path& folder) : m(std::make_unique<Parts>()) {
    m->env.DisableTelemetryEvents();  // nothing about anyone's footage leaves the computer
    const auto open = [&](size_t file, int threads) {
        Ort::SessionOptions options;
        options.SetIntraOpNumThreads(threads);
        return std::make_unique<Ort::Session>(m->env, (folder / files()[file]).c_str(), options);
    };
    // Leaves the window something to run on.
    m->encoder = open(0, std::clamp(int(std::thread::hardware_concurrency()) / 2, 1, 8));
    m->decoder = open(1, 1);
    m->joiner = open(2, 1);
    std::ifstream in(folder / files()[3]);
    for (std::string line; std::getline(in, line);)
        if (const auto gap = line.rfind(' '); gap != std::string::npos) m->tokens.push_back(line.substr(0, gap));
    if (m->tokens.size() < 2) throw std::runtime_error("the list of words is damaged");
}

SpeechReader::~SpeechReader() = default;

std::vector<Word> SpeechReader::read(std::span<const float> samples) {
    int64_t count = 0;
    std::vector<float> sound = measure(samples, count);
    if (count < 10) return {};
    const auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    const auto numbers = [&](std::vector<float>& v, std::initializer_list<int64_t> shape) {
        return Ort::Value::CreateTensor(memory, v.data(), v.size(), shape.begin(), shape.size());
    };
    const int64_t one = 1;
    std::vector<Ort::Value> in;
    in.push_back(numbers(sound, {1, kBands, count}));
    in.push_back(Ort::Value::CreateTensor(memory, &count, 1, &one, 1));
    const char* encoderIn[] = {"audio_signal", "length"};
    const char* encoderOut[] = {"outputs", "encoded_lengths"};
    const auto encoded = m->encoder->Run({}, encoderIn, in.data(), in.size(), encoderOut, 2);
    const float* codes = encoded[0].GetTensorData<float>();
    const int64_t wide = encoded[0].GetTensorTypeAndShapeInfo().GetShape()[2], length = std::min(wide, encoded[1].GetTensorData<int64_t>()[0]);

    // Goes along the sound. Each step gives the next piece of a word or none (`blank`), and how far to go on.
    const auto blank = int32_t(m->tokens.size()) - 1;
    std::vector<float> code(kEncoded), said(kMemory), state(size_t(2 * kMemory)), cell(size_t(2 * kMemory));
    const auto remember = [&](int32_t token) {
        const int64_t shape[] = {1, 1};
        int32_t lengthOne = 1;
        std::vector<Ort::Value> v;
        v.push_back(Ort::Value::CreateTensor(memory, &token, 1, shape, 2));
        v.push_back(Ort::Value::CreateTensor(memory, &lengthOne, 1, &one, 1));
        v.push_back(numbers(state, {2, 1, kMemory}));
        v.push_back(numbers(cell, {2, 1, kMemory}));
        const char* names[] = {"targets", "target_length", "states.1", "onnx::Slice_3"};
        const char* outputs[] = {"outputs", "states", "162"};
        const auto out = m->decoder->Run({}, names, v.data(), v.size(), outputs, 3);
        std::copy_n(out[0].GetTensorData<float>(), said.size(), said.begin());
        std::copy_n(out[1].GetTensorData<float>(), state.size(), state.begin());
        std::copy_n(out[2].GetTensorData<float>(), cell.size(), cell.begin());
    };
    remember(blank);
    std::vector<Word> words;
    int here = 0;  // pieces at this moment; a faulty answer must not go on for ever
    for (int64_t t = 0; t < length;) {
        for (int64_t i = 0; i < kEncoded; ++i) code[size_t(i)] = codes[i * wide + t];
        std::vector<Ort::Value> v;
        v.push_back(numbers(code, {1, kEncoded, 1}));
        v.push_back(numbers(said, {1, kMemory, 1}));
        const char* names[] = {"encoder_outputs", "decoder_outputs"};
        const char* outputs[] = {"outputs"};
        const auto out = m->joiner->Run({}, names, v.data(), v.size(), outputs, 1);
        const float* sure = out[0].GetTensorData<float>();
        const auto all = int64_t(out[0].GetTensorTypeAndShapeInfo().GetElementCount());
        const auto token = int32_t(std::max_element(sure, sure + blank + 1) - sure);
        int64_t step = std::max_element(sure + blank + 1, sure + all) - (sure + blank + 1);
        if (token != blank) {
            const std::string& piece = m->tokens[size_t(token)];
            static const std::string gap = "\u2581";
            const bool begins = piece.starts_with(gap);
            const std::string letters = begins ? piece.substr(gap.size()) : piece;
            const double now = double(t) * kFrame, until = now + double(std::max<int64_t>(1, step)) * kFrame;
            const bool mark = !letters.empty() && letters.find_first_not_of(".,?!;:") == std::string::npos;
            if (letters != "<unk>") {
                if ((begins && !mark) || words.empty()) words.push_back({now, until, letters});
                else words.back().text += letters;
                if (!mark) words.back().end = std::max(words.back().end, until);
            }
            remember(token);
        }
        if (step == 0 && (token == blank || ++here > 9)) step = 1;
        if (step > 0) here = 0;
        t += step;
    }
    std::erase_if(words, [](const Word& w) { return w.text.find_first_not_of(" .,?!;:-") == std::string::npos; });
    for (size_t i = 0; i + 1 < words.size(); ++i) words[i].end = std::max(words[i].start + 0.02, std::min(words[i].end, words[i + 1].start));
    return words;
}

std::optional<std::vector<Word>> readSpeech(const std::filesystem::path& clip, const std::filesystem::path& folder, std::span<const char> finder,
                                            const std::atomic<bool>& cancel, const std::function<void(double)>& progress, std::string& error) try {
    constexpr double kFinding = 0.15;  // part of the work, roughly
    const auto each = findSpeechEach(clip, finder, cancel, [&](double p) { progress(p * kFinding); }, error);
    if (!each) return {};
    const std::vector<Stretch> parts = worthReading(surest(*each));
    std::vector<Word> words;
    if (parts.empty()) return words;
    SpeechReader reader(folder);

    // The number of the microphone that is surest of each part.
    std::vector<size_t> best;
    size_t whole = 0, read = 0;
    for (const Stretch& p : parts) {
        const auto sum = [&](const Heard& h) {
            int64_t s = 0;
            for (size_t i = p.from; i < std::min(p.to, h.size()); ++i) s += h[i];
            return s;
        };
        best.push_back(size_t(std::max_element(each->begin(), each->end(), [&](const Heard& a, const Heard& b) { return sum(a) < sum(b); }) - each->begin()));
        whole += p.to - p.from;
    }
    const auto sampleOf = [](size_t step) { return int64_t(std::llround(double(step) * kHeardStep * kHearRate)); };
    const auto readPart = [&](size_t i, std::span<float> sound) {
        float most = 1e-4f;
        for (float v : sound) most = std::max(most, std::abs(v));
        for (float& v : sound) v *= 0.9f / most;
        const auto readAt = [&](Stretch s) {
            const int64_t first = sampleOf(s.from) - sampleOf(parts[i].from), last = std::min(int64_t(sound.size()), sampleOf(s.to) - sampleOf(parts[i].from));
            std::vector<Word> found = first < last ? reader.read(sound.subspan(size_t(first), size_t(last - first))) : std::vector<Word>();
            for (Word& w : found) w.start += double(s.from) * kHeardStep, w.end += double(s.from) * kHeardStep;
            return found;
        };
        std::vector<Word> found = readAt(parts[i]);
        for (const Stretch& gap : unread((*each)[best[i]], parts[i], found)) {
            const auto margin = size_t(std::lround(kMargin / kHeardStep));
            const Stretch again{std::max(parts[i].from + margin, gap.from) - margin, std::min(parts[i].to, gap.to + margin)};
            if (again.from == parts[i].from && again.to == parts[i].to) continue;
            for (Word& w : readAt(again)) {
                const double middle = (w.start + w.end) / 2 / kHeardStep;
                if (middle >= double(gap.from) && middle <= double(gap.to)) found.push_back(std::move(w));
            }
        }
        // A lone word where hardly anyone seems to speak is noise that sounds like one.
        const Heard& h = (*each)[best[i]];
        const auto surestHere = h.size() > parts[i].from ? *std::max_element(h.begin() + ptrdiff_t(parts[i].from), h.begin() + ptrdiff_t(std::min(h.size(), parts[i].to))) : 0;
        if (found.size() < 3 && surestHere < 150) found.clear();
        std::stable_sort(found.begin(), found.end(), [](const Word& a, const Word& b) { return a.start < b.start; });
        for (Word& w : found)
            if (words.empty() || w.start >= words.back().start) words.push_back(std::move(w));
        read += parts[i].to - parts[i].from;
        progress(kFinding + (1 - kFinding) * double(read) / double(whole));
    };
    // Tracks take turns in the file, so the parts of one may come before earlier parts of another. Each is kept until it
    // is whole, and read in order.
    std::vector<std::vector<float>> kept(parts.size());
    std::vector<int64_t> at;  // samples so far, for each microphone
    size_t next = 0;
    std::atomic<bool> stop{false};
    const auto readWhole = [&](bool rest) {
        for (; next < parts.size() && !cancel && (rest || int64_t(kept[next].size()) >= sampleOf(parts[next].to) - sampleOf(parts[next].from)); ++next) {
            readPart(next, kept[next]);
            std::vector<float>().swap(kept[next]);
        }
        if (cancel || next == parts.size()) stop = true;
    };
    std::string trouble;
    hearMicrophones(clip, stop, [](double) {}, trouble, [&](size_t first, const std::vector<std::span<const float>>& microphones) {
        if (at.size() < first + microphones.size()) at.resize(first + microphones.size());
        const int64_t from = at[first], to = from + int64_t(microphones[0].size());
        for (size_t i = next; i < parts.size() && sampleOf(parts[i].from) < to; ++i) {
            if (best[i] < first || best[i] >= first + microphones.size()) continue;
            const int64_t a = std::max(from, sampleOf(parts[i].from)), b = std::min(to, sampleOf(parts[i].to));
            if (a >= b) continue;
            const auto piece = microphones[best[i] - first].subspan(size_t(a - from), size_t(b - a));
            kept[i].insert(kept[i].end(), piece.begin(), piece.end());
        }
        for (size_t c = 0; c < microphones.size(); ++c) at[first + c] = to;
        readWhole(false);
    });
    if (!cancel && next < parts.size()) readWhole(true);  // the last one may end a moment early
    if (cancel) return {};
    return words;
} catch (const std::exception& e) {
    error = std::string("Writing down what is said stopped because of a fault: ") + e.what();
    return {};
}

}  // namespace e360
