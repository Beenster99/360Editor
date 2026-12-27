#include "gps/FitFile.h"

#include <array>
#include <cstdint>

namespace e360 {
namespace {

constexpr double kFitEpoch = 631065600;  // 31 December 1989
constexpr int kRecord = 20;              // the message that holds a position
enum Field { Lat = 0, Lon = 1, Altitude = 2, SpeedField = 6, FineSpeed = 73, FineAltitude = 78, Timestamp = 253 };

struct FieldShape {
    int number = 0, size = 0;
};
struct Shape {
    bool known = false, bigEndian = false;
    int message = 0, extra = 0;  // `extra` bytes of fields other makers added
    std::vector<FieldShape> fields;
};

class Reader {
public:
    Reader(const QByteArray& data, qsizetype at, qsizetype end) : m_data(data), m_at(at), m_end(end) {}
    bool has(qsizetype n) const { return m_end - m_at >= n; }
    uint8_t byte() { return has(1) ? uint8_t(m_data[m_at++]) : 0; }
    void skip(qsizetype n) { m_at = has(n) ? m_at + n : m_end; }
    uint32_t number(int size, bool bigEndian) {
        uint32_t v = 0;
        for (int i = 0; i < size; ++i) {
            const uint32_t b = byte();
            v = bigEndian ? v << 8 | b : v | b << (8 * i);
        }
        return v;
    }

private:
    const QByteArray& m_data;
    qsizetype m_at, m_end;
};

void readPart(const QByteArray& file, qsizetype from, qsizetype to, std::vector<GpsPoint>& out) {
    std::array<Shape, 16> shapes;
    uint32_t clock = 0;
    Reader r(file, from, to);
    while (r.has(1)) {
        const uint8_t header = r.byte();
        const bool brief = header & 0x80;  // the time is in the header itself
        const int slot = brief ? header >> 5 & 3 : header & 15;
        Shape& s = shapes[size_t(slot)];
        if (!brief && header & 0x40) {
            s = {};
            r.skip(1);
            s.bigEndian = r.byte() == 1;
            s.message = int(r.number(2, s.bigEndian));
            const int count = r.byte();
            for (int i = 0; i < count; ++i) {
                const int number = r.byte(), size = r.byte();
                r.skip(1);
                s.fields.push_back({number, size});
            }
            if (header & 0x20)
                for (int i = r.byte(); i > 0; --i) {
                    r.skip(1);
                    s.extra += r.byte();
                    r.skip(1);
                }
            s.known = true;
            continue;
        }
        if (!s.known) return;  // damaged from here on
        qsizetype size = s.extra;
        for (const FieldShape& f : s.fields) size += f.size;
        if (!r.has(size)) return;
        if (brief) clock += ((header & 31) - (clock & 31)) & 31;
        std::optional<int32_t> lat, lon;
        GpsPoint p;
        for (const FieldShape& f : s.fields) {
            const bool wanted = f.number == Timestamp || s.message == kRecord;
            if (!wanted || (f.size != 4 && f.size != 2)) {
                r.skip(f.size);
                continue;
            }
            const uint32_t v = r.number(f.size, s.bigEndian);
            if (f.size == 4 && f.number == Timestamp && v != 0xffffffff) clock = v;
            if (s.message != kRecord) continue;
            if (f.size == 4) {
                if (f.number == Lat && v != 0x7fffffff) lat = int32_t(v);
                if (f.number == Lon && v != 0x7fffffff) lon = int32_t(v);
                if (f.number == FineAltitude && v != 0xffffffff) p.elevation = v / 5.0 - 500;
                if (f.number == FineSpeed && v != 0xffffffff) p.speed = v / 1000.0;
            } else if (v != 0xffff) {
                if (f.number == Altitude && !p.elevation) p.elevation = v / 5.0 - 500;
                if (f.number == SpeedField && !p.speed) p.speed = v / 1000.0;
            }
        }
        r.skip(s.extra);
        if (s.message != kRecord || !lat || !lon || !clock) continue;
        constexpr double kDegrees = 180.0 / 2147483648.0;
        p.time = kFitEpoch + clock;
        p.lat = *lat * kDegrees;
        p.lon = *lon * kDegrees;
        out.push_back(p);
    }
}

}  // namespace

std::vector<GpsPoint> readFit(const QByteArray& file) {
    std::vector<GpsPoint> out;
    // Several can follow one another in a single file.
    for (qsizetype at = 0; file.size() - at >= 12 && file.mid(at + 8, 4) == ".FIT";) {
        const int header = uint8_t(file[at]);
        if (header < 12) break;
        const qsizetype size = Reader(file, at + 4, at + 8).number(4, false), from = at + header;
        const size_t had = out.size();
        readPart(file, from, std::min(file.size(), from + size), out);
        if (had && out.size() > had) out[had].fresh = true;
        at = from + size + 2;
        if (at >= file.size()) break;
    }
    return out;
}

}  // namespace e360
