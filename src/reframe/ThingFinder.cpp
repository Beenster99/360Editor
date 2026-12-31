#include "reframe/ThingFinder.h"

#include <onnxruntime_cxx_api.h>
#ifdef _WIN32
#include <dml_provider_factory.h>
#endif

#include <algorithm>
#include <cmath>
#include <optional>
#include <thread>

namespace e360 {
namespace {

constexpr float kLeastSure = 0.45f;

// The model's numbers for things (COCO) that are worth looking at.
std::optional<Kind> kindOf(int64_t number) {
    if (number == 0) return Kind::Person;
    if (number == 1 || number == 3) return Kind::Rider;
    if (number == 2 || number == 5 || number == 7) return Kind::Vehicle;
    if (number >= 14 && number <= 23) return Kind::Animal;
    return {};
}

class DFine : public ThingFinder {
public:
    DFine(const std::filesystem::path& folder, bool graphicsCard) : m_env(ORT_LOGGING_LEVEL_ERROR, "360Editor") {
        m_env.DisableTelemetryEvents();  // nothing about anyone's footage leaves the computer
        Ort::SessionOptions options;
        for (const auto& [name, size] : {std::pair{"batch_size", 1}, {"height", kPicture}, {"width", kPicture}})
            Ort::ThrowOnError(Ort::GetApi().AddFreeDimensionOverrideByName(options, name, size));
        if (graphicsCard) {
#ifdef _WIN32
            options.DisableMemPattern();  // DirectML asks for both of these
            options.SetExecutionMode(ORT_SEQUENTIAL);
            Ort::ThrowOnError(OrtSessionOptionsAppendExecutionProvider_DML(options, 0));
            m_device = "Graphics card";
#else
            throw Ort::Exception("no graphics card support on this system", ORT_NOT_IMPLEMENTED);
#endif
        } else {
            options.SetIntraOpNumThreads(std::clamp(int(std::thread::hardware_concurrency()) - 1, 1, 12));
            m_device = "Processor";
        }
        m_model = Ort::Session(m_env, (folder / "dfine-s.onnx").c_str(), options);
    }

    // What the model says about a made-up picture, to compare a graphics card with the processor.
    std::vector<float> answer() {
        std::vector<uint8_t> rgb(size_t(kPicture) * kPicture * 3);
        for (size_t i = 0; i < rgb.size(); ++i) {
            const size_t x = i / 3 % kPicture, y = i / 3 / kPicture;
            rgb[i] = uint8_t((x / 80 + y / 80) % 2 ? 40 + i % 3 * 60 : (x + y) * 255 / (2 * kPicture));
        }
        const auto out = run(rgb.data());
        const auto sizes = out[0].GetTensorTypeAndShapeInfo().GetShape();
        const float* p = out[0].GetTensorData<float>();
        std::vector<float> best;
        for (int64_t i = 0; i < sizes[1]; ++i, p += sizes[2]) best.push_back(*std::max_element(p, p + sizes[2]));
        // Rounding can swap two that are nearly as sure, so their order says nothing.
        std::sort(best.begin(), best.end(), [](float a, float b) { return std::isnan(b) ? !std::isnan(a) : a > b; });
        return best;
    }

    std::string device() const override { return m_device; }

    std::vector<Thing> find(const uint8_t* rgb) override {
        const auto out = run(rgb);
        const auto sizes = out[0].GetTensorTypeAndShapeInfo().GetShape();
        const float* sure = out[0].GetTensorData<float>();
        const float* box = out[1].GetTensorData<float>();
        std::vector<Thing> things;
        for (int64_t i = 0; i < sizes[1]; ++i, sure += sizes[2], box += 4) {
            const int64_t best = std::max_element(sure, sure + sizes[2]) - sure;
            const float p = 1 / (1 + std::exp(-sure[best]));
            const auto kind = kindOf(best);
            if (!(p >= kLeastSure) || !kind) continue;
            things.push_back({*kind, p, {box[0] - box[2] / 2, box[1] - box[3] / 2, box[0] + box[2] / 2, box[1] + box[3] / 2}});
        }
        std::sort(things.begin(), things.end(), [](const Thing& a, const Thing& b) { return a.sure > b.sure; });
        return things;
    }

private:
    std::vector<Ort::Value> run(const uint8_t* rgb) {
        constexpr size_t plane = size_t(kPicture) * kPicture;
        m_pixels.resize(plane * 3);
        for (size_t i = 0; i < plane; ++i)
            for (size_t c = 0; c < 3; ++c) m_pixels[c * plane + i] = float(rgb[i * 3 + c]) / 255;
        const auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        const std::array<int64_t, 4> shape{1, 3, kPicture, kPicture};
        Ort::Value in = Ort::Value::CreateTensor(memory, m_pixels.data(), m_pixels.size(), shape.data(), shape.size());
        const char* names[] = {"pixel_values"};
        const char* outputs[] = {"logits", "pred_boxes"};
        return m_model.Run({}, names, &in, 1, outputs, 2);
    }

    Ort::Env m_env;
    Ort::Session m_model{nullptr};
    std::vector<float> m_pixels;
    std::string m_device;
};

}  // namespace

bool ThingFinder::sameAnswer(const std::vector<float>& right, const std::vector<float>& other) {
    if (right.size() != other.size()) return false;
    double apart = 0, size = 0;
    for (size_t i = 0; i < right.size(); ++i) {
        apart += std::pow(double(right[i]) - other[i], 2);
        size += std::pow(double(right[i]), 2);
    }
    return apart <= size * 0.0025;  // 5 per cent; false too when an answer is not a number
}

std::unique_ptr<ThingFinder> ThingFinder::load(const std::filesystem::path& folder, bool graphicsCard, std::string& error) try {
    if (!std::filesystem::exists(folder / "dfine-s.onnx")) {
        error = "The files for finding people and vehicles are missing. Extract the whole zip again.";
        return nullptr;
    }
    auto finder = std::make_unique<DFine>(folder, graphicsCard);
    // Some cards accept the model and then give wrong answers without a word, which looks like an empty street.
    if (graphicsCard && !sameAnswer(DFine(folder, false).answer(), finder->answer())) {
        error = "The graphics card gives wrong answers when it looks for people and vehicles.";
        return nullptr;
    }
    return finder;
} catch (const std::exception& e) {
    error = std::string("Finding people and vehicles could not start: ") + e.what();
    return nullptr;
}

}  // namespace e360
