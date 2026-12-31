// Finds people, vehicles and animals in one picture: D-FINE, run on this computer by ONNX Runtime. It knows nothing of 360.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace e360 {

enum class Kind { Person, Rider, Vehicle, Animal };  // a rider is a two-wheeler, with or without someone on it
inline constexpr int kKindCount = 4;

struct Thing {
    Kind kind = Kind::Person;
    float sure = 0;                 // 0..1
    std::array<float, 4> box{};     // left, top, right, bottom, 0..1 of the picture
};

class ThingFinder {
public:
    static constexpr int kPicture = 640;  // pixels per side
    virtual ~ThingFinder() = default;
    virtual std::vector<Thing> find(const uint8_t* rgb) = 0;  // kPicture x kPicture x 3 bytes
    virtual std::string device() const = 0;
    // `folder` holds dfine-s.onnx. Null with `error` set when it can't.
    static std::unique_ptr<ThingFinder> load(const std::filesystem::path& folder, bool graphicsCard, std::string& error);
    // Whether a graphics card's numbers are close enough to the processor's.
    static bool sameAnswer(const std::vector<float>& right, const std::vector<float>& other);
};

}  // namespace e360
