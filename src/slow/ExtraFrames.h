// Finds where things move between two pictures with RIFE 4.26, run on this computer by ONNX Runtime. The export uses it to
// make the frames that slow motion lacks. tools/export_between.py makes its file.
#pragma once

#include "render/InBetween.h"

#include <filesystem>
#include <mutex>

namespace e360 {

class ExtraFrames : public MotionFinder {
public:
    enum class Device { Any, Card, Processor };  // Any tries the graphics card first
    // `folder` holds between.onnx, which is loaded when it is first needed.
    explicit ExtraFrames(std::filesystem::path folder, Device device = Device::Any);
    ~ExtraFrames() override;

    bool find(const uint8_t* before, const uint8_t* after, QSize size, double part, std::vector<float>& ways) override;
    std::string note() const override;
    std::string device() const;  // empty until it has worked

private:
    struct Model;
    std::filesystem::path m_folder;
    mutable std::mutex m_mutex;
    Device m_wanted;
    std::unique_ptr<Model> m_model;
    std::string m_note;
    bool m_broken = false;
};

}  // namespace e360
