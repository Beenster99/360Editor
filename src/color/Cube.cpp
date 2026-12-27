#include "color/Cube.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <cmath>

namespace e360 {
namespace {
QString tr(const char* text) { return QCoreApplication::translate("Cube", text); }
}  // namespace

Rgb Cube::at(const Rgb& colour) const {
    int from[3];
    float part[3];
    for (size_t c = 0; c < 3; ++c) {
        const float p = std::clamp((colour[c] - low[c]) / (high[c] - low[c]), 0.0f, 1.0f) * float(size - 1);
        from[c] = std::min(int(p), size - 2);
        part[c] = p - float(from[c]);
    }
    Rgb out{};
    for (int i = 0; i < 8; ++i) {
        const int r = i & 1, g = i >> 1 & 1, b = i >> 2;
        const float w = (r ? part[0] : 1 - part[0]) * (g ? part[1] : 1 - part[1]) * (b ? part[2] : 1 - part[2]);
        const Rgb& v = rgb[size_t(((from[2] + b) * size + from[1] + g) * size + from[0] + r)];
        for (size_t c = 0; c < 3; ++c) out[c] += w * v[c];
    }
    return out;
}

std::shared_ptr<const Cube> loadCube(const QString& file, QString& error) {
    const QString name = QFileInfo(file).fileName();
    QFile in(file);
    if (!in.open(QIODevice::ReadOnly)) {
        error = tr("%1 could not be opened: %2").arg(name, in.errorString());
        return nullptr;
    }
    const auto bad = [&] {
        error = tr("%1 is not a LUT that 360Editor can read. Choose a .cube file.").arg(name);
        return nullptr;
    };
    if (in.size() > 200'000'000) return bad();
    Cube cube;
    int curve = 0;  // points in a 1D table
    while (!in.atEnd()) {
        const QByteArray line = in.readLine(1024).simplified();
        if (line.isEmpty() || line.startsWith('#')) continue;
        const auto words = line.split(' ');
        const auto three = [&](qsizetype first, Rgb& to) {
            if (words.size() < first + 3) return false;
            for (qsizetype i = 0; i < 3; ++i) {
                bool ok = false;
                to[size_t(i)] = words[first + i].toFloat(&ok);
                if (!ok || !std::isfinite(to[size_t(i)])) return false;
            }
            return true;
        };
        const QByteArray& key = words[0];
        if (key == "LUT_3D_SIZE" && words.size() > 1) cube.size = words[1].toInt();
        else if (key == "LUT_1D_SIZE" && words.size() > 1) curve = words[1].toInt();
        else if (key == "DOMAIN_MIN") { if (!three(1, cube.low)) return bad(); }
        else if (key == "DOMAIN_MAX") { if (!three(1, cube.high)) return bad(); }
        else if ((key == "LUT_3D_INPUT_RANGE" || key == "LUT_1D_INPUT_RANGE") && words.size() > 2) {
            cube.low.fill(words[1].toFloat());
            cube.high.fill(words[2].toFloat());
        } else if ((key[0] >= '0' && key[0] <= '9') || key[0] == '-' || key[0] == '+' || key[0] == '.') {
            Rgb v{};
            if (!three(0, v) || cube.rgb.size() > 256 * 256 * 256) return bad();
            cube.rgb.push_back(v);
        }  // anything else is a title or a note
    }
    for (size_t c = 0; c < 3; ++c)
        if (!(cube.high[c] > cube.low[c])) return bad();
    if (curve >= 2 && cube.size == 0 && cube.rgb.size() == size_t(curve)) {
        // One curve for each channel. Spread it into a cube, which is all the rest knows.
        Cube full;
        full.size = 65;
        full.low = cube.low;
        full.high = cube.high;
        std::vector<Rgb> along(size_t(full.size));
        for (int i = 0; i < full.size; ++i) {
            const float p = float(i) / float(full.size - 1) * float(curve - 1);
            const int from = std::min(int(p), curve - 2);
            for (size_t c = 0; c < 3; ++c)
                along[size_t(i)][c] = std::lerp(cube.rgb[size_t(from)][c], cube.rgb[size_t(from) + 1][c], p - float(from));
        }
        for (const Rgb& b : along)
            for (const Rgb& g : along)
                for (const Rgb& r : along) full.rgb.push_back({r[0], g[1], b[2]});
        return std::make_shared<Cube>(std::move(full));
    }
    if (cube.size < 2 || cube.size > 256 || cube.rgb.size() != size_t(cube.size) * size_t(cube.size) * size_t(cube.size)) return bad();
    return std::make_shared<Cube>(std::move(cube));
}

std::shared_ptr<const Cube> dlogmCube() {
    static const std::shared_ptr<const Cube> cube = [] {
        // 33 x 33 x 33 colours of three little-endian 16-bit numbers.
        QFile f(":/color/dlogm.bin");
        auto c = std::make_shared<Cube>();
        c->size = 33;
        c->rgb.resize(33 * 33 * 33);
        const QByteArray data = f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        if (data.size() != qsizetype(c->rgb.size() * 6)) qFatal("the D-Log M table is missing");
        const auto* in = reinterpret_cast<const uchar*>(data.constData());
        for (Rgb& v : c->rgb)
            for (float& x : v) {
                x = float(in[0] | in[1] << 8) / 65535.0f;
                in += 2;
            }
        return c;
    }();
    return cube;
}

}  // namespace e360
