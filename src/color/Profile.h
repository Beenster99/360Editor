// Turns HDR and log footage into ordinary colour.
#pragma once

#include "color/Cube.h"
#include "media/ColorProfile.h"

#include <vector>

namespace e360 {

struct ProfileName {
    ColorProfile profile;
    const char* id;    // kept in project files, so it never changes
    const char* name;  // for people
};
const std::vector<ProfileName>& profiles();  // Normal first

// The light that a recorded value stands for: 0.18 is a grey card, 1 is white paper. Not for Normal and DLogM.
// `value` runs from 0 to 1 as the picture was decoded.
float lightOf(const Filmed& filmed, float value);

Rgb toNormal(const Filmed& filmed, const Rgb& colour);

// The same as a table. The last one is kept, because it takes far longer to make than a look does. Null for Normal.
std::shared_ptr<const Cube> profileCube(const Filmed& filmed);

}  // namespace e360
