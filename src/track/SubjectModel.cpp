#include "track/SubjectModel.h"

#include <onnxruntime_cxx_api.h>
#ifdef _WIN32
#include <dml_provider_factory.h>
#endif

#include <algorithm>
#include <cmath>
#include <deque>
#include <thread>

namespace e360 {
namespace {

// These sizes are fixed in tools/export_tracker.py.
constexpr int64_t kSide = SubjectModel::kPicture / 16;
constexpr size_t kMemories = 7, kPointers = 16, kPointerSize = 256;
constexpr size_t kMemorySize = size_t(64 * kSide * kSide);
constexpr size_t kMaskSize = size_t(SubjectModel::kMask) * SubjectModel::kMask;

class Sam2 : public SubjectModel {
public:
    Sam2(const std::filesystem::path& folder, bool graphicsCard) : m_env(ORT_LOGGING_LEVEL_ERROR, "360Editor") {
        m_env.DisableTelemetryEvents();  // nothing about anyone's footage leaves the computer
        Ort::SessionOptions options;
        options.SetGraphOptimizationLevel(ORT_ENABLE_ALL);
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
        const auto open = [&](const char* name) {
            return Ort::Session(m_env, (folder / (std::string("sam2-") + name + ".onnx")).c_str(), options);
        };
        m_see = open("see");
        m_attend = open("attend");
        m_mark = open("mark");
        m_remember = open("remember");
    }

    std::string device() const override { return m_device; }

    Look pick(const uint8_t* rgb, const Prompt& prompt) override {
        m_first = {};
        m_recent.clear();
        m_time = 0;
        see(rgb);
        std::array<float, 4> points = prompt.points;
        std::array<int32_t, 2> labels{2, 3};  // corners of a box
        if (!prompt.box) {
            points[2] = points[3] = 0;
            labels = {1, -1};  // a point on the subject, and nothing
        }
        m_picking = true;
        return mark(m_seen[1], points, labels);
    }

    Look find(const uint8_t* rgb) override {
        ++m_time;
        see(rgb);
        std::vector<float> memories(kMemories * kMemorySize), pointers(kPointers * kPointerSize);
        std::array<float, kMemories> memoryUsed{};
        std::array<float, kPointers> age{}, pointerUsed{};
        const auto put = [&](const Memory& m, size_t slot, size_t pointer) {
            if (slot < kMemories) {
                std::copy(m.picture.begin(), m.picture.end(), memories.begin() + ptrdiff_t(slot * kMemorySize));
                memoryUsed[slot] = 1;
            }
            std::copy(m.pointer.begin(), m.pointer.end(), pointers.begin() + ptrdiff_t(pointer * kPointerSize));
            // The model was never shown an older pointer than this.
            age[pointer] = float(std::min<int64_t>(m_time - m.time, kPointers - 1));
            pointerUsed[pointer] = 1;
        };
        // The picture the person pointed at is always remembered. After it come the latest ones, newest last.
        if (m_first.picture.empty()) throw Ort::Exception("find before pick", ORT_FAIL);
        put(m_first, 0, 0);
        for (size_t i = 0; i < m_recent.size(); ++i)
            put(m_recent[m_recent.size() - 1 - i], i < kMemories - 1 ? kMemories - 1 - i : kMemories, i + 1);

        const std::array<int64_t, 4> memoryShape{kMemories, 64, kSide, kSide};
        const std::array<int64_t, 2> pointerShape{kPointers, kPointerSize};
        const std::array<int64_t, 1> memoryCount{kMemories}, pointerCount{kPointers};
        const char* names[] = {"features", "memories", "memory_used", "pointers", "pointer_age", "pointer_used"};
        const char* outputs[] = {"conditioned"};
        Ort::Value in[] = {share(m_seen[0]), tensor(memories, memoryShape), tensor(memoryUsed, memoryCount),
                           tensor(pointers, pointerShape), tensor(age, pointerCount), tensor(pointerUsed, pointerCount)};
        auto known = m_attend.Run({}, names, in, std::size(in), outputs, 1);
        m_picking = false;
        return mark(known[0], {}, {-1, -1});
    }

    void remember(int choice) override {
        std::vector<float> mask = m_last.mask[size_t(choice)];
        // What the person picked is certain, so its edge is made hard.
        if (m_picking) for (float& v : mask) v = v > 0 ? 1000.f : -1000.f;
        std::array<float, 1> present{m_last.present};
        const std::array<int64_t, 4> maskShape{1, 1, kMask, kMask};
        const std::array<int64_t, 2> one{1, 1};
        const char* names[] = {"features", "mask", "present"};
        const char* outputs[] = {"memory"};
        Ort::Value in[] = {share(m_seen[0]), tensor(mask, maskShape), tensor(present, one)};
        auto out = m_remember.Run({}, names, in, std::size(in), outputs, 1);
        Memory m;
        const float* p = out[0].GetTensorData<float>();
        m.picture.assign(p, p + kMemorySize);
        const float* pointer = m_pointers.data() + size_t(choice) * kPointerSize;
        m.pointer.assign(pointer, pointer + kPointerSize);
        m.time = m_time;
        if (m_picking) {
            m_first = std::move(m);
            return;
        }
        m_recent.push_back(std::move(m));
        if (m_recent.size() > kPointers - 1) m_recent.pop_front();
    }

private:
    struct Memory {
        std::vector<float> picture, pointer;
        int64_t time = 0;
    };

    template <class Data, class Shape> Ort::Value tensor(Data& data, const Shape& shape) {
        return Ort::Value::CreateTensor(m_cpu, data.data(), data.size(), shape.data(), shape.size());
    }
    // The same numbers again, without a copy.
    Ort::Value share(Ort::Value& v) {
        const auto info = v.GetTensorTypeAndShapeInfo();
        const auto shape = info.GetShape();
        return Ort::Value::CreateTensor<float>(m_cpu, v.GetTensorMutableData<float>(), info.GetElementCount(), shape.data(), shape.size());
    }

    void see(const uint8_t* rgb) {
        const std::array<int64_t, 4> shape{1, kPicture, kPicture, 3};
        const char* names[] = {"picture"};
        const char* outputs[] = {"features", "first_features", "fine", "middle"};
        Ort::Value in = Ort::Value::CreateTensor<uint8_t>(m_cpu, const_cast<uint8_t*>(rgb), size_t(kPicture) * kPicture * 3,
                                                          shape.data(), shape.size());
        m_seen = m_see.Run({}, names, &in, 1, outputs, std::size(outputs));
    }

    Look mark(Ort::Value& features, std::array<float, 4> points, std::array<int32_t, 2> labels) {
        const std::array<int64_t, 3> pointShape{1, 2, 2};
        const std::array<int64_t, 2> labelShape{1, 2};
        const char* names[] = {"features", "fine", "middle", "points", "labels"};
        const char* outputs[] = {"masks", "quality", "present", "pointers"};
        Ort::Value in[] = {share(features), share(m_seen[2]), share(m_seen[3]), tensor(points, pointShape),
                           tensor(labels, labelShape)};
        auto out = m_mark.Run({}, names, in, std::size(in), outputs, std::size(outputs));
        const float* masks = out[0].GetTensorData<float>();
        for (size_t i = 0; i < kChoices; ++i) {
            m_last.mask[i].assign(masks + i * kMaskSize, masks + (i + 1) * kMaskSize);
            m_last.quality[i] = out[1].GetTensorData<float>()[i];
        }
        m_last.present = out[2].GetTensorData<float>()[0];
        const float* pointers = out[3].GetTensorData<float>();
        m_pointers.assign(pointers, pointers + kChoices * kPointerSize);
        return m_last;
    }

    Ort::Env m_env;
    Ort::MemoryInfo m_cpu = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    Ort::Session m_see{nullptr}, m_attend{nullptr}, m_mark{nullptr}, m_remember{nullptr};
    std::string m_device;
    std::vector<Ort::Value> m_seen;  // the current picture as features, plain and with "nothing remembered" added
    Look m_last;
    std::vector<float> m_pointers;
    Memory m_first;
    std::deque<Memory> m_recent;
    int64_t m_time = 0;
    bool m_picking = false;
};

// Picks a bright disc on a grey picture and finds it again a little further on.
SubjectModel::Look tryOut(SubjectModel& model) {
    constexpr int side = SubjectModel::kPicture;
    const auto disc = [](int x0) {
        std::vector<uint8_t> rgb(size_t(side) * side * 3, 90);
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x)
                if ((x - x0) * (x - x0) + (y - side / 2) * (y - side / 2) < 60 * 60) rgb[(size_t(y) * side + x) * 3] = 230;
        return rgb;
    };
    const auto look = model.pick(disc(side / 2).data(), {false, {side / 2.f, side / 2.f}});
    model.remember(int(std::max_element(look.quality.begin(), look.quality.end()) - look.quality.begin()));
    return model.find(disc(side / 2 + 20).data());
}

}  // namespace

bool SubjectModel::sameSubject(const Look& right, const Look& other) {
    if (!std::isfinite(other.present) || (right.present > 0) != (other.present > 0)) return false;
    const size_t best = size_t(std::max_element(right.quality.begin(), right.quality.end()) - right.quality.begin());
    if (!(std::abs(right.quality[best] - other.quality[best]) < 0.05f)) return false;  // also when it is not a number
    const auto &a = right.mask[best], &b = other.mask[best];
    if (a.size() != b.size()) return false;
    size_t inside = 0, differ = 0;
    for (size_t i = 0; i < a.size(); ++i) inside += a[i] > 0, differ += (a[i] > 0) != (b[i] > 0);
    return differ * 20 <= inside;
}

std::unique_ptr<SubjectModel> SubjectModel::load(const std::filesystem::path& folder, bool graphicsCard,
                                                 std::string& error) {
    for (const char* name : {"see", "attend", "mark", "remember"})
        if (!std::filesystem::exists(folder / (std::string("sam2-") + name + ".onnx"))) {
            error = "The tracker's files are missing. Extract the whole zip again.";
            return nullptr;
        }
    try {
        auto model = std::make_unique<Sam2>(folder, graphicsCard);
        // Some cards accept the model and then fail to run it, or give wrong answers without a word. Better to find out now.
        if (graphicsCard && !sameSubject(tryOut(*std::make_unique<Sam2>(folder, false)), tryOut(*model))) {
            error = "The graphics card gives wrong answers when it follows a subject.";
            return nullptr;
        }
        return model;
    } catch (const std::exception& e) {
        error = std::string("The tracker could not start: ") + e.what();
        return nullptr;
    }
}

}  // namespace e360
