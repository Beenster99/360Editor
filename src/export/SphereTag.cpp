#include "export/SphereTag.h"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

namespace e360 {
namespace {

constexpr unsigned char kId[16] = {0xff, 0xcc, 0x82, 0x63, 0xf8, 0x55, 0x4a, 0x93, 0x88, 0x14, 0x58, 0x7a, 0x02, 0x52, 0x1f, 0xdd};
constexpr const char* kNote =
    "<?xml version=\"1.0\"?><rdf:SphericalVideo xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\" "
    "xmlns:GSpherical=\"http://ns.google.com/videos/1.0/spherical/\"><GSpherical:Spherical>true</GSpherical:Spherical>"
    "<GSpherical:Stitched>true</GSpherical:Stitched><GSpherical:StitchingSoftware>360Editor</GSpherical:StitchingSoftware>"
    "<GSpherical:ProjectionType>equirectangular</GSpherical:ProjectionType></rdf:SphericalVideo>";

using Bytes = std::vector<char>;

uint32_t get(const char* p) {
    const auto* u = reinterpret_cast<const unsigned char*>(p);
    return uint32_t(u[0]) << 24 | uint32_t(u[1]) << 16 | uint32_t(u[2]) << 8 | u[3];
}
void put(char* p, uint32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = char(v >> (24 - 8 * i));
}

// The first box of this kind between two places that passes the test. Its place, or npos.
size_t box(const Bytes& b, size_t from, size_t to, const char* kind, const std::function<bool(size_t, size_t)>& test = {}) {
    while (from + 8 <= to) {
        const size_t size = get(&b[from]);
        if (size < 8 || size > to - from) break;
        if (!std::memcmp(&b[from + 4], kind, 4) && (!test || test(from + 8, from + size))) return from;
        from += size;
    }
    return std::string::npos;
}

}  // namespace

bool tagAsSphere(const std::filesystem::path& file) {
    std::fstream f(file, std::ios::in | std::ios::out | std::ios::binary);
    f.seekg(0, std::ios::end);
    const int64_t length = f.tellg();
    int64_t at = 0;
    for (; f && at + 8 <= length;) {
        char head[16];
        f.seekg(at);
        if (!f.read(head, 8)) return false;
        int64_t size = get(head);
        if (size == 1) {
            if (!f.read(head + 8, 8)) return false;
            size = int64_t(uint64_t(get(head + 8)) << 32 | get(head + 12));
        }
        if (!std::memcmp(head + 4, "moov", 4)) break;
        if (size < 8) return false;
        at += size;
    }
    // Only at the end can it grow without moving pictures that it points to.
    if (!f || at + 8 > length) return false;
    Bytes moov(size_t(length - at));
    f.seekg(at);
    if (!f.read(moov.data(), std::streamsize(moov.size())) || get(moov.data()) != moov.size()) return false;
    const auto isVideo = [&](size_t from, size_t to) {
        const size_t media = box(moov, from, to, "mdia");
        if (media == std::string::npos) return false;
        const size_t handler = box(moov, media + 8, media + get(&moov[media]), "hdlr");
        return handler != std::string::npos && get(&moov[handler]) >= 20 && !std::memcmp(&moov[handler + 16], "vide", 4);
    };
    const size_t track = box(moov, 8, moov.size(), "trak", isVideo);
    if (track == std::string::npos) return false;
    Bytes note(8);
    std::memcpy(&note[4], "uuid", 4);
    note.insert(note.end(), std::begin(kId), std::end(kId));
    note.insert(note.end(), kNote, kNote + std::strlen(kNote));
    put(note.data(), uint32_t(note.size()));
    const uint32_t trackSize = get(&moov[track]);
    moov.insert(moov.begin() + ptrdiff_t(track + trackSize), note.begin(), note.end());
    put(&moov[track], trackSize + uint32_t(note.size()));
    put(moov.data(), uint32_t(moov.size()));
    f.seekp(at);
    f.write(moov.data(), std::streamsize(moov.size()));
    f.flush();
    return f.good();
}

}  // namespace e360
