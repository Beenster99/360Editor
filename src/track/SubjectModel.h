// Finds one subject in a series of pictures: SAM 2.1, run on this computer by ONNX Runtime.
// tools/export_tracker.py makes its files. It works on whatever pictures it is given and knows nothing of 360.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace e360 {

class SubjectModel {
public:
    static constexpr int kPicture = 512;  // pixels per side of a picture it is shown
    static constexpr int kMask = 128;     // and of an outline it gives back
    static constexpr int kChoices = 3;

    // Where the subject may be: three outlines, for example a hand, an arm and a whole person.
    struct Look {
        std::array<std::vector<float>, kChoices> mask;  // kMask x kMask, above 0 inside the subject
        std::array<float, kChoices> quality{};          // how good the model thinks each one is, 0..1
        float present = 0;                              // above 0 when the subject can be seen
    };
    // A click (inside), or two opposite corners of a box. In pixels of the picture.
    struct Prompt {
        bool box = false;
        std::array<float, 4> points{};  // x, y, x, y
    };

    virtual ~SubjectModel() = default;
    // Starts afresh with the subject the person pointed at. rgb is kPicture x kPicture x 3 bytes.
    virtual Look pick(const uint8_t* rgb, const Prompt& prompt) = 0;
    // Looks for the same subject in the next picture.
    virtual Look find(const uint8_t* rgb) = 0;
    // Tells the model which outline of the last look was right, so it learns how the subject looks now.
    virtual void remember(int choice) = 0;
    virtual std::string device() const = 0;

    // `folder` holds the sam2-*.onnx files. Slow: a second or more. Null with `error` set when it can't.
    static std::unique_ptr<SubjectModel> load(const std::filesystem::path& folder, bool graphicsCard, std::string& error);
    // Whether a graphics card sees the same subject as the processor.
    static bool sameSubject(const Look& right, const Look& other);
};

}  // namespace e360
