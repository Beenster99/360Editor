// A table that turns one colour into another: what a .cube file (LUT) holds, and what every look is boiled down to
// before the graphics card applies it.
#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>

#include <QString>

namespace e360 {

using Rgb = std::array<float, 3>;  // 0..1, coded for BT.709 display unless a comment says otherwise

struct Cube {
    int size = 0;           // points along each side
    std::vector<Rgb> rgb;   // red changes quickest, then green, then blue
    Rgb low{0, 0, 0}, high{1, 1, 1};  // the colours at the first and last points

    Rgb at(const Rgb& colour) const;  // blended from the nearest points
};

// Reads a .cube file, either kind (1D or 3D). Null with `error` set to a sentence fit to show a person.
std::shared_ptr<const Cube> loadCube(const QString& file, QString& error);

// DJI D-Log M to ordinary BT.709 colour. Made by tools/make_log_table.py.
std::shared_ptr<const Cube> dlogmCube();

}  // namespace e360
