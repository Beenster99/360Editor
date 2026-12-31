// Still pictures. ClipReader hands one out as a clip that shows the same picture for a while, so that everything made
// for clips works on photos too.
#pragma once

#include "media/ClipReader.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace e360 {

inline constexpr double kPhotoLength = 60;  // seconds a photo can show for
inline constexpr double kPhotoFps = 30;

// Empty space on the timeline: a clip that is not a file, black and silent, for as long as it is asked to be.
inline const std::filesystem::path kEmptyClip = "empty.360space";
inline constexpr double kEmptyLength = 36000;

// By its name. True as well for kinds that only get an explanation why they can't be opened.
bool isPhotoFile(const std::filesystem::path& file);

struct Photo {
    std::shared_ptr<const Picture> picture;  // NV12, full range BT.601, as in a JPEG
    int width = 0, height = 0;
    int rotation = 0;     // clockwise degrees that make it upright
    bool is360 = false;   // the whole sphere, twice as wide as high
    bool says360 = false; // because the file says so, and not only by its shape
    std::string codec;
};
// Larger pictures than a graphics card takes are made smaller. Nullopt with `error` set to a sentence fit to show a person.
std::optional<Photo> loadPhoto(const std::filesystem::path& file, std::string& error);

Photo emptyPhoto();  // the black of kEmptyClip

// What a JPEG knows about when and where it was taken, as the bytes that go behind its marker, starting with "Exif".
// It says the picture is upright, and has no small copy of it. Empty when there is nothing.
std::vector<uint8_t> takenInfo(const std::filesystem::path& file);
// Puts that into a finished JPEG and, for a photo of the whole sphere, marks it so that viewers let people look around.
std::vector<uint8_t> withInfo(const std::vector<uint8_t>& jpeg, const std::vector<uint8_t>& taken, int width, int height, bool sphere);

}  // namespace e360
