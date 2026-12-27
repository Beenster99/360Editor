#include "slow/ExtraFrames.h"

#include <onnxruntime_cxx_api.h>
#ifdef _WIN32
#include <dml_provider_factory.h>
#endif

#include <algorithm>
#include <array>
#include <thread>

namespace e360 {

// Ready for pictures of one size, which lets the graphics card plan ahead.
struct ExtraFrames::Model {
    Ort::Env env{ORT_LOGGING_LEVEL_ERROR, "360Editor"};
    Ort::Session session{nullptr};
    QSize size;
    bool card;
    std::vector<float> pixels;

    Model(const std::filesystem::path& folder, QSize s, bool graphicsCard) : size(s), card(graphicsCard) {
        env.DisableTelemetryEvents();  // nothing about anyone's footage leaves the computer
        Ort::SessionOptions options;
        for (const auto& [name, side] : {std::pair{"height", s.height()}, {"width", s.width()}})
            Ort::ThrowOnError(Ort::GetApi().AddFreeDimensionOverrideByName(options, name, side));
        if (card) {
#ifdef _WIN32
            options.DisableMemPattern();  // DirectML asks for both of these
            options.SetExecutionMode(ORT_SEQUENTIAL);
            Ort::ThrowOnError(OrtSessionOptionsAppendExecutionProvider_DML(options, 0));
#else
            throw Ort::Exception("no graphics card support on this system", ORT_NOT_IMPLEMENTED);
#endif
        } else {
            options.SetIntraOpNumThreads(std::clamp(int(std::thread::hardware_concurrency()) - 1, 1, 12));
        }
        session = Ort::Session(env, (folder / "between.onnx").c_str(), options);
    }

    void find(const uint8_t* before, const uint8_t* after, float part, std::vector<float>& ways) {
        const size_t plane = size_t(size.width()) * size_t(size.height());
        pixels.resize(plane * 6);
        const uint8_t* const from[2] = {before, after};
        for (size_t k = 0; k < 2; ++k)
            for (size_t c = 0; c < 3; ++c) {
                float* to = pixels.data() + (k * 3 + c) * plane;
                for (size_t i = 0; i < plane; ++i) to[i] = float(from[k][i * 4 + c]) / 255;
            }
        const auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        const std::array<int64_t, 4> shape{1, 3, size.height(), size.width()}, one{1, 1, 1, 1};
        Ort::Value in[] = {Ort::Value::CreateTensor(memory, pixels.data(), plane * 3, shape.data(), shape.size()),
                           Ort::Value::CreateTensor(memory, pixels.data() + plane * 3, plane * 3, shape.data(), shape.size()),
                           Ort::Value::CreateTensor(memory, &part, 1, one.data(), one.size())};
        const char* names[] = {"before", "after", "when"};
        const char* outputs[] = {"ways"};
        const auto out = session.Run({}, names, in, std::size(in), outputs, 1);
        if (out[0].GetTensorTypeAndShapeInfo().GetElementCount() != plane * 5) throw Ort::Exception("an answer of the wrong size", ORT_FAIL);
        const float* p = out[0].GetTensorData<float>();
        ways.assign(p, p + plane * 5);
    }
};

ExtraFrames::ExtraFrames(std::filesystem::path folder, Device device) : m_folder(std::move(folder)), m_wanted(device) {}
ExtraFrames::~ExtraFrames() = default;

std::string ExtraFrames::note() const {
    std::lock_guard lock(m_mutex);
    return m_note;
}

std::string ExtraFrames::device() const {
    std::lock_guard lock(m_mutex);
    return !m_model ? "" : m_model->card ? "Graphics card" : "Processor";
}

bool ExtraFrames::find(const uint8_t* before, const uint8_t* after, QSize size, double part, std::vector<float>& ways) {
    std::lock_guard lock(m_mutex);
    if (m_broken) return false;
    if (!std::filesystem::exists(m_folder / "between.onnx")) {
        m_broken = true;
        m_note = "The extra frames could not be made, because a file is missing. Extract the whole zip again.";
        return false;
    }
    for (;;) {
        const bool card = m_wanted != Device::Processor;
        try {
            if (!m_model || m_model->size != size || m_model->card != card) {
                m_model.reset();
                m_model = std::make_unique<Model>(m_folder, size, card);
            }
            m_model->find(before, after, float(part), ways);
            return true;
        } catch (const std::exception& e) {
            m_model.reset();
            if (m_wanted == Device::Any) {
                m_wanted = Device::Processor;
                m_note = std::string("The graphics card could not be used for the extra frames, so the processor made them: ") + e.what();
                continue;
            }
            m_broken = true;
            m_note = std::string("The extra frames could not be made, so frames were shown twice instead: ") + e.what();
            return false;
        }
    }
}

}  // namespace e360
