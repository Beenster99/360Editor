// How a camera wrote its colours down.
#pragma once

namespace e360 {

enum class ColorProfile {
    Normal,  // ready for an ordinary screen (BT.709)
    Hlg, Pq,  // HDR
    DLogM, DLog, AppleLog, CLog3, FLog2, NLog, SLog3, VLog
};

struct Filmed {
    ColorProfile profile = ColorProfile::Normal;  // as far as the file says; most log footage says nothing
    bool fullRange = false;                       // brightness uses every value a file can hold
    bool operator==(const Filmed&) const = default;
};

}  // namespace e360
