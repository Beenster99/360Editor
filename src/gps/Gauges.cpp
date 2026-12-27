#include "gps/Gauges.h"

#include <QFont>
#include <QFontMetricsF>
#include <QLineF>
#include <QLocale>
#include <QMutexLocker>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace e360 {
namespace {

// Every gauge is laid out 100 high, whatever its size in the picture.
constexpr double kHigh = 100;
constexpr double kNearRoute = 1000, kNearHills = 3000;  // metres on either side of the rider
constexpr double kMile = 1609.344, kFoot = 0.3048;

double widthOf(GaugeKind kind, const GpsLook& look) { return kind == GaugeKind::Elevation ? 260 : kind == GaugeKind::Speed && !look.dial ? 140 : 100; }

double inUnits(double metresASecond, bool miles) { return metresASecond * 3600 / (miles ? kMile : 1000); }

// The end of the dial: the first round number above the fastest moment.
double dialEnd(const GpsTrack& ride, bool miles) {
    for (double end : {10, 20, 30, 40, 60, 80, 100, 120, 140, 160, 180, 200, 240, 280, 320, 400})
        if (inUnits(ride.topSpeed(), miles) <= end) return end;
    return 600;
}

// Pale things on any picture need something dark round them, unless there is a box.
class Pen {
public:
    Pen(QPainter& p, const GpsLook& look) : m_p(p), m_look(look) {}

    void line(const QPainterPath& path, const QColor& color, double width) {
        m_p.setBrush(Qt::NoBrush);
        if (!m_look.box) {
            m_p.setPen(QPen(QColor(0, 0, 0, 110), width + 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            m_p.drawPath(path);
        }
        m_p.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        m_p.drawPath(path);
    }
    // `at` is the middle of its foot, or its left end.
    void words(const QString& text, QPointF at, double size, bool centred) {
        QFont font;
        font.setPixelSize(int(size));
        font.setBold(true);
        font.setHintingPreference(QFont::PreferNoHinting);
        font.setFeature("tnum", 1);  // digits of one width, so that nothing trembles
        QPainterPath path;
        path.addText(centred ? at - QPointF(QFontMetricsF(font).horizontalAdvance(text) / 2, 0) : at, font, text);
        if (!m_look.box) m_p.strokePath(path, QPen(QColor(0, 0, 0, 130), size * 0.09, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        m_p.fillPath(path, Qt::white);
    }
    void dot(QPointF at, double r) {
        m_p.setPen(QPen(QColor(0, 0, 0, 130), 1.2));
        m_p.setBrush(Qt::white);
        m_p.drawEllipse(at, r, r);
        m_p.setPen(Qt::NoPen);
        m_p.setBrush(m_look.color);
        m_p.drawEllipse(at, r * 0.62, r * 0.62);
    }

private:
    QPainter& m_p;
    const GpsLook& m_look;
};

// A long line, drawn by how far each pixel is from it. QPainter takes half a second for the winding line of a day's ride.
class LineMask {
public:
    LineMask(QSize size, double scale, double width) : m_image(size, QImage::Format_Alpha8), m_scale(scale), m_radius(width * scale / 2) { m_image.fill(0); }

    void segment(QPointF a, QPointF b) {
        a *= m_scale, b *= m_scale;
        const double reach = m_radius + 1;
        const int left = std::max(0, int(std::min(a.x(), b.x()) - reach)), right = std::min(m_image.width() - 1, int(std::max(a.x(), b.x()) + reach));
        const int top = std::max(0, int(std::min(a.y(), b.y()) - reach)), bottom = std::min(m_image.height() - 1, int(std::max(a.y(), b.y()) + reach));
        const float ax = float(a.x()), ay = float(a.y()), wx = float(b.x() - a.x()), wy = float(b.y() - a.y());
        const float each = wx * wx + wy * wy > 0 ? 1 / (wx * wx + wy * wy) : 0, edge = float(m_radius) + 0.5f;
        for (int y = top; y <= bottom; ++y) {
            uchar* row = m_image.scanLine(y);
            const float py = float(y) + 0.5f - ay;
            for (int x = left; x <= right; ++x) {
                const float px = float(x) + 0.5f - ax, part = std::clamp((px * wx + py * wy) * each, 0.0f, 1.0f);
                const float dx = px - wx * part, dy = py - wy * part, square = dx * dx + dy * dy;
                if (square >= edge * edge) continue;
                row[x] = std::max(row[x], uchar(std::min(1.0f, edge - std::sqrt(square)) * 255));
            }
        }
    }
    // Lays lines over one another, the first at the bottom.
    static void paint(QPainter& p, std::initializer_list<std::pair<const LineMask*, QColor>> lines) {
        QImage out(lines.begin()->first->m_image.size(), QImage::Format_RGBA8888_Premultiplied);
        out.fill(Qt::transparent);
        for (const auto& [line, color] : lines) {
            const int ink[4] = {color.red(), color.green(), color.blue(), 255};
            for (int y = 0; y < out.height(); ++y) {
                const uchar* from = line->m_image.constScanLine(y);
                uchar* to = out.scanLine(y);
                for (int x = 0; x < out.width(); ++x) {
                    if (!from[x]) continue;
                    const int cover = from[x] * color.alpha() / 255;
                    for (int i = 0; i < 4; ++i) to[x * 4 + i] = uchar((ink[i] * cover + to[x * 4 + i] * (255 - cover)) / 255);
                }
            }
        }
        p.save();
        p.resetTransform();
        p.drawImage(0, 0, out);
        p.restore();
    }

private:
    QImage m_image;
    double m_scale, m_radius;
};

using Moment = std::optional<GpsTrack::Moment>;

void drawSpeed(QPainter& p, const GpsLook& look, const GpsTrack& ride, const Moment& m) {
    Pen pen(p, look);
    const double speed = m ? inUnits(m->speed, look.miles) : 0;
    const QString number = m ? QString::number(std::lround(speed)) : QStringLiteral("–"), unit = look.miles ? QStringLiteral("mph") : QStringLiteral("km/h");
    if (!look.dial) {
        pen.words(number, {70, 66}, 66, true);
        pen.words(unit, {70, 90}, 20, true);
        return;
    }
    const QRectF ring(9, 9, 82, 82);
    const double part = std::clamp(speed / dialEnd(ride, look.miles), 0.0, 1.0);
    QPainterPath all, done;
    all.arcMoveTo(ring, 225);
    all.arcTo(ring, 225, -270);
    pen.line(all, QColor(255, 255, 255, 110), 7);
    if (part > 0) {
        done.arcMoveTo(ring, 225);
        done.arcTo(ring, 225, -270 * part);
        p.setPen(QPen(look.color, 7, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawPath(done);
    }
    pen.words(number, {50, 61}, 34, true);
    pen.words(unit, {50, 78}, 12, true);
}

void drawRoute(QPainter& p, const GpsLook& look, const GpsTrack& ride, const Moment& m) {
    Pen pen(p, look);
    const auto& points = ride.points();
    const double lon0 = look.nearby && m ? m->lon : (ride.west() + ride.east()) / 2;
    // Flat is good enough for a drawing this small: metres east and south of somewhere on the ride.
    const double lat0 = look.nearby && m ? m->lat : (ride.south() + ride.north()) / 2, metre = 6371000 * std::numbers::pi / 180;
    const double narrow = std::cos(lat0 * std::numbers::pi / 180);
    const auto place = [&](double lat, double lon) { return QPointF(std::remainder(lon - lon0, 360) * metre * narrow, (lat0 - lat) * metre); };
    double scale = 0;
    QPointF centre;
    if (look.nearby) {
        if (!m) return;
        scale = 46 / kNearRoute;
        QPainterPath round;
        round.addEllipse(QPointF(50, 50), 48, 48);
        p.fillPath(round, QColor(0, 0, 0, look.box ? 160 : 70));
        p.setPen(QPen(QColor(255, 255, 255, 120), 1));
        p.setBrush(Qt::NoBrush);
        p.drawPath(round);
        p.setClipPath(round);
    } else {
        centre = place((ride.south() + ride.north()) / 2, (ride.west() + ride.east()) / 2);
        scale = 84 / std::max(20.0, ride.reach());
    }
    const auto on = [&](QPointF at) { return QPointF(50, 50) + (at - centre) * scale; };
    const QSize size(p.device()->width(), p.device()->height());
    const double pixels = size.height() / kHigh;
    LineMask dark(size, pixels, 4.8), all(size, pixels, 2.4), done(size, pixels, 3);
    bool passed = m.has_value();
    const auto line = [&](QPointF a, QPointF b) {
        if (!look.box) dark.segment(a, b);
        all.segment(a, b);
        if (passed) done.segment(a, b);
    };
    QPointF drawn, last, reached;
    bool away = true;
    // Points closer together than anyone can see are left out: a day's ride has tens of thousands. So are laps over
    // what is there already.
    constexpr double kCell = 0.3;
    constexpr int kCells = 400;
    std::vector<bool> filled(size_t(kCells) * kCells);
    const auto fill = [&](QPointF at) {
        const int x = int((at.x() + 10) / kCell), y = int((at.y() + 10) / kCell);
        if (x < 0 || y < 0 || x >= kCells || y >= kCells) return false;
        const bool was = filled[size_t(y) * kCells + size_t(x)];
        filled[size_t(y) * kCells + size_t(x)] = true;
        return was;
    };
    for (size_t i = 0; i < points.size(); ++i) {
        const QPointF at = on(place(points[i].lat, points[i].lon));
        const bool far = look.nearby && (std::abs(at.x() - 50) > 60 || std::abs(at.y() - 50) > 60);
        const bool turn = m && i == m->index;
        const bool fresh = i == 0 || points[i].fresh, ends = turn || i + 1 == points.size() || points[i + 1].fresh;
        if (fresh) drawn = at;
        else if (!(far && away)) {
            if (away) drawn = last;
            const double length = QLineF(drawn, at).length();
            if (away || ends || length >= kCell) {
                if (const bool seen = fill(at); !seen || length > 2 || ends) line(drawn, at);
                drawn = at;
            }
        }
        away = far;
        last = at;
        if (turn) {
            passed = false;
            reached = at;
        }
    }
    const QPointF here = m ? on(place(m->lat, m->lon)) : QPointF();
    if (m) done.segment(reached, here);
    LineMask::paint(p, {{&dark, QColor(0, 0, 0, 110)}, {&all, QColor(255, 255, 255, 170)}, {&done, look.color}});
    if (m) pen.dot(here, 4.6);
}

void drawElevation(QPainter& p, const GpsLook& look, const GpsTrack& ride, const Moment& m) {
    if (look.nearby && !m) return;
    Pen pen(p, look);
    const double left = 8, right = 252, top = 42, bottom = 92;
    const double from = look.nearby ? m->distance - kNearHills : 0, to = look.nearby ? m->distance + kNearHills : std::max(1.0, ride.length());
    constexpr int kSteps = 244;
    std::vector<QPointF> line;
    double low = 1e9, high = -1e9;
    for (int i = 0; i <= kSteps; ++i) {
        const double d = std::lerp(from, to, double(i) / kSteps);
        if (d < 0 || d > ride.length()) continue;
        const double e = ride.elevationAt(d);
        low = std::min(low, e), high = std::max(high, e);
        line.push_back({std::lerp(left, right, double(i) / kSteps), e});
    }
    // A flat road must not look like the Alps.
    const double middle = (low + high) / 2, span = std::max(high - low, 40.0);
    const auto yOf = [&](double e) { return std::lerp(bottom - 4, top, (e - middle) / span + 0.5); };
    if (line.size() >= 2) {
        QPainterPath hills, done;
        for (QPointF& q : line) q.setY(yOf(q.y()));
        hills.moveTo(line.front());
        for (const QPointF& q : line) hills.lineTo(q);
        QPainterPath under = hills;
        under.lineTo(line.back().x(), bottom);
        under.lineTo(line.front().x(), bottom);
        under.closeSubpath();
        p.fillPath(under, look.box ? QColor(255, 255, 255, 60) : QColor(0, 0, 0, 90));
        if (m) {
            const double x = std::lerp(left, right, (m->distance - from) / (to - from));
            p.save();
            p.setClipRect(QRectF(0, 0, x, kHigh), Qt::IntersectClip);
            QColor shade = look.color;
            shade.setAlpha(190);
            p.fillPath(under, shade);
            p.restore();
            pen.line(hills, Qt::white, 1.8);
            pen.dot({x, yOf(ride.elevationAt(m->distance))}, 4.2);
        } else pen.line(hills, Qt::white, 1.8);
    }
    const QString number = m ? QLocale().toString(qlonglong(std::llround(m->elevation / (look.miles ? kFoot : 1)))) : QStringLiteral("–");
    pen.words(number + (look.miles ? QStringLiteral(" ft") : QStringLiteral(" m")), {left, 28}, 26, false);
}

// What decides the drawing, so that it is made again only when that changes. Lengths are rounded to less than a pixel.
std::vector<double> keyOf(GaugeKind kind, const GpsLook& look, const GpsTrack& ride, const Moment& m, double pixels) {
    if (!m) return {-1};
    const auto rounded = [](double v) { return std::round(v); };
    const double fine = pixels / kHigh * 4;  // quarter pixels for one unit of the layout
    switch (kind) {
        case GaugeKind::Speed: {
            const double v = inUnits(m->speed, look.miles);
            return {rounded(v), look.dial ? rounded(v / dialEnd(ride, look.miles) * 193 * fine) : 0};
        }
        case GaugeKind::Route: {
            if (look.nearby) {
                const double metre = 6371000 * std::numbers::pi / 180 * 46 / kNearRoute * fine;
                return {rounded(m->lat * metre), rounded(m->lon * metre)};
            }
            // The rider is never further along the drawing than along the road.
            return {rounded(m->distance / std::max(20.0, ride.reach()) * 84 * fine)};
        }
        case GaugeKind::Elevation:
            return {rounded(m->distance * 244 * fine / (look.nearby ? 2 * kNearHills : std::max(1.0, ride.length()))), rounded(m->elevation / (look.miles ? kFoot : 1))};
    }
    return {};
}

}  // namespace

QString speedWords(double metresASecond, bool miles) {
    return QStringLiteral("%1 %2").arg(std::lround(inUnits(metresASecond, miles))).arg(miles ? QStringLiteral("mph") : QStringLiteral("km/h"));
}

QRectF gaugeBox(GaugeKind kind, const GpsLook& look, double aspect) {
    const Gauge& g = look.gauges[size_t(kind)];
    const double shape = widthOf(kind, look) / kHigh, wide = std::max(1.0, aspect), high = std::max(1.0, 1 / aspect);  // the shorter side is 1
    double h = g.size / 100 / high, w = g.size / 100 * shape / wide;
    const double left = 0.015 / wide, top = 0.015 / high;  // the least it keeps from the edges
    if (const double fit = std::min({1.0, (1 - 2 * left) / w, (1 - 2 * top) / h}); fit < 1) w *= fit, h *= fit;
    return {std::clamp(g.x - w / 2, left, std::max(left, 1 - left - w)), std::clamp(g.y - h / 2, top, std::max(top, 1 - top - h)), w, h};
}

std::vector<Overlay> GaugeSet::at(double seconds, QSize picture) const {
    std::vector<Overlay> out;
    if (picture.isEmpty()) return out;
    // Times of pictures are rounded; one belongs to the part it begins in.
    const double t = seconds + 1e-4;
    const auto part = std::find_if(m_parts.begin(), m_parts.end(), [&](const RidePart& p) { return t >= p.from && t < p.to; });
    if (part == m_parts.end() || !part->ride) return out;
    const double when = part->momentAt(seconds);
    const GpsTrack& ride = *part->ride;
    if (!ride.covers(when)) return out;
    const Moment m = ride.at(when);
    const QMutexLocker lock(&m_mutex);
    if (m_size != picture) {
        m_size = picture;
        m_drawn = {};
    }
    for (int k = 0; k < kGaugeCount; ++k) {
        const auto kind = GaugeKind(k);
        if (!m_look.gauges[size_t(k)].on || (kind == GaugeKind::Elevation && !ride.hasElevation())) continue;
        const QRectF box = gaugeBox(kind, m_look, double(picture.width()) / picture.height());
        const QSize size(int(std::ceil(box.width() * picture.width())), int(std::ceil(box.height() * picture.height())));
        Drawn& d = m_drawn[size_t(k)];
        if (auto key = keyOf(kind, m_look, ride, m, size.height()); !d.overlay.image || d.ride != &ride || d.key != key) {
            QImage image(size, QImage::Format_RGBA8888_Premultiplied);
            if (image.isNull()) continue;
            image.fill(Qt::transparent);
            QPainter p(&image);
            p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
            p.scale(size.height() / kHigh, size.height() / kHigh);
            if (m_look.box && !(kind == GaugeKind::Route && m_look.nearby)) {
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(0, 0, 0, 160));
                p.drawRoundedRect(QRectF(0, 0, widthOf(kind, m_look), kHigh), 9, 9);
            }
            if (kind == GaugeKind::Speed) drawSpeed(p, m_look, ride, m);
            else if (kind == GaugeKind::Route) drawRoute(p, m_look, ride, m);
            else drawElevation(p, m_look, ride, m);
            p.end();
            // Whole pixels, so that nothing is resampled.
            const int left = int(std::lround(box.x() * picture.width())), top = int(std::lround(box.y() * picture.height()));
            d = {std::move(key), &ride, {std::make_shared<const QImage>(std::move(image)),
                 {double(left) / picture.width(), double(top) / picture.height(), double(size.width()) / picture.width(), double(size.height()) / picture.height()}, 1}};
        }
        out.push_back(d.overlay);
    }
    return out;
}

}  // namespace e360
