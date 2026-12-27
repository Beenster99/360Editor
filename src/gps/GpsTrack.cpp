#include "gps/GpsTrack.h"

#include "gps/FitFile.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QTimeZone>
#include <QXmlStreamReader>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace e360 {
namespace {

constexpr double kStopped = 300;     // seconds without a point, after which nobody knows where the rider was...
constexpr double kStillThere = 100;  // ...unless they turn up again this close
constexpr double kFastestRide = 140;  // metres a second

QString tr(const char* text) { return QCoreApplication::translate("Gps", text); }

std::optional<double> number(const QString& text) {
    bool ok = false;
    const double v = text.trimmed().toDouble(&ok);
    return ok && std::isfinite(v) ? std::optional(v) : std::nullopt;
}

std::optional<double> timeOf(const QString& text) {
    QDateTime t = QDateTime::fromString(text.trimmed(), Qt::ISODateWithMs);
    if (!t.isValid()) return {};
    // Both formats use UTC, also when the file forgets to say so.
    if (t.timeSpec() == Qt::LocalTime) t = QDateTime(t.date(), t.time(), QTimeZone::UTC);
    return double(t.toMSecsSinceEpoch()) / 1000;
}

struct Found {
    std::vector<GpsPoint> points;
    bool untimed = false;  // there were places without a time
};

// GPX and TCX say the same things in other words. Names are compared without their namespace, which differs from maker to maker.
Found readXml(QIODevice& in) {
    Found out;
    QXmlStreamReader xml(&in);
    GpsPoint p;
    std::optional<double> time, lat, lon;
    bool inside = false, fresh = false;
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        const auto name = xml.name();
        const bool point = name == u"trkpt" || name == u"Trackpoint";
        if (token == QXmlStreamReader::StartElement) {
            if (name == u"trkseg" || name == u"Track") fresh = true;
            else if (name == u"rtept") out.untimed = true;
            else if (point) {
                p = {};
                time.reset();
                lat = number(xml.attributes().value("lat").toString());
                lon = number(xml.attributes().value("lon").toString());
                inside = true;
            } else if (inside) {
                const bool wanted = name == u"time" || name == u"Time" || name == u"ele" || name == u"AltitudeMeters" || name == u"speed" || name == u"Speed" ||
                                    name == u"LatitudeDegrees" || name == u"LongitudeDegrees";
                if (!wanted) continue;
                const QChar first = name.front().toLower(), second = name.at(1);
                const QString text = xml.readElementText(QXmlStreamReader::SkipChildElements);
                if (first == u't') time = timeOf(text);
                else if (first == u's') p.speed = number(text);
                else if (first == u'e' || first == u'a') p.elevation = number(text);
                else if (second == u'a') lat = number(text);
                else lon = number(text);
            }
        } else if (token == QXmlStreamReader::EndElement && point) {
            inside = false;
            if (!lat || !lon || std::abs(*lat) > 90 || std::abs(*lon) > 180) continue;
            if (!time) {
                out.untimed = true;
                continue;
            }
            p.time = *time;
            p.lat = *lat;
            p.lon = *lon;
            p.fresh = std::exchange(fresh, false);
            if (p.speed && *p.speed < 0) p.speed.reset();
            out.points.push_back(p);
        }
    }
    return out;
}

}  // namespace

double metresBetween(double lat1, double lon1, double lat2, double lon2) {
    constexpr double rad = std::numbers::pi / 180;
    const double a = std::sin((lat2 - lat1) * rad / 2), b = std::sin((lon2 - lon1) * rad / 2);
    return 2 * 6371000 * std::asin(std::min(1.0, std::sqrt(a * a + std::cos(lat1 * rad) * std::cos(lat2 * rad) * b * b)));
}

std::shared_ptr<const GpsTrack> GpsTrack::read(const QString& file, QString& error) {
    QFile in(file);
    if (!in.open(QIODevice::ReadOnly)) {
        error = QFileInfo::exists(file) ? tr("The file could not be opened: %1.").arg(in.errorString()) : tr("The file is not where it was. Add it again.");
        return nullptr;
    }
    Found found;
    if (in.peek(12).mid(8) == ".FIT") found.points = readFit(in.readAll());
    else found = readXml(in);
    auto track = from(std::move(found.points));
    if (!track)
        error = found.untimed ? tr("This is a planned route, without times. Choose the recording of the ride itself.")
                              : tr("There is no recorded ride in this file. Choose a .gpx, .fit or .tcx file.");
    return track;
}

std::shared_ptr<const GpsTrack> GpsTrack::from(std::vector<GpsPoint> points) {
    std::stable_sort(points.begin(), points.end(), [](const GpsPoint& a, const GpsPoint& b) { return a.time < b.time; });
    std::shared_ptr<GpsTrack> t(new GpsTrack);
    auto& kept = t->m_points;
    int odd = 0;
    for (const GpsPoint& p : points) {
        if (!kept.empty()) {
            const GpsPoint& last = kept.back();
            if (p.time <= last.time) continue;
            // One wild point is a fault of the receiver. Many in a row are the truth, and the one before was the fault.
            const bool wild = metresBetween(last.lat, last.lon, p.lat, p.lon) > kFastestRide * (p.time - last.time) + 50;
            if (wild && ++odd < 5) continue;
        }
        kept.push_back(p);
        if (odd >= 5) kept.back().fresh = true;
        odd = 0;
    }
    if (kept.size() < 2) return nullptr;

    t->m_distance.push_back(0);
    size_t high = 0;
    for (size_t i = 0; i < kept.size(); ++i) {
        high += kept[i].elevation.has_value();
        if (i == 0) continue;
        const double gap = kept[i].time - kept[i - 1].time, metres = metresBetween(kept[i - 1].lat, kept[i - 1].lon, kept[i].lat, kept[i].lon);
        kept[i].fresh = metres > kStillThere && ((kept[i].fresh && gap > 10) || gap > kStopped);
        t->m_distance.push_back(t->m_distance.back() + (kept[i].fresh ? 0 : metres));  // only what was recorded
    }
    if (high * 2 > kept.size()) {
        // Heights from satellites wander, so each is the mean of the ten seconds on either side.
        std::vector<double> raw;
        double last = std::find_if(kept.begin(), kept.end(), [](const GpsPoint& p) { return p.elevation.has_value(); })->elevation.value();
        for (const GpsPoint& p : kept) raw.push_back(last = p.elevation.value_or(last));
        size_t a = 0, b = 0;
        double sum = 0;
        for (size_t i = 0; i < kept.size(); ++i) {
            while (b < kept.size() && kept[b].time <= kept[i].time + 10) sum += raw[b++];
            while (kept[a].time < kept[i].time - 10) sum -= raw[a++];
            t->m_elevation.push_back(sum / double(b - a));
        }
    }
    bool standing = false;
    double still = kept.front().time, since = kept.front().time;  // the end and the start of standing still
    for (size_t i = 0; i + 1 < kept.size(); ++i) {
        const double v = kept[i + 1].fresh ? 0 : kept[i].speed && kept[i + 1].speed ? (*kept[i].speed + *kept[i + 1].speed) / 2
                       : (t->m_distance[i + 1] - t->m_distance[i]) / (kept[i + 1].time - kept[i].time);
        if (v < 1) {
            if (!standing) since = kept[i].time;
            standing = true;
            still = kept[i + 1].time;
        } else if (v >= 1.5) {
            if (standing && still - since >= 3) t->m_departures.push_back(still);
            standing = false;
        }
    }
    double west = 0, east = 0;  // from the first point
    for (const GpsPoint& p : kept) {
        const double lon = std::remainder(p.lon - kept.front().lon, 360);
        west = std::min(west, lon), east = std::max(east, lon);
        t->m_south = std::min(t->m_south, p.lat), t->m_north = std::max(t->m_north, p.lat);
    }
    t->m_west = kept.front().lon + west, t->m_east = kept.front().lon + east;
    // As it is drawn: flat, and true in the middle.
    constexpr double metre = 6371000 * std::numbers::pi / 180;
    t->m_reach = metre * std::max(t->m_north - t->m_south, (east - west) * std::cos((t->m_south + t->m_north) / 2 * std::numbers::pi / 180));
    for (const GpsPoint& p : kept) t->m_top = std::max(t->m_top, t->speedAt(p.time));
    return t;
}

size_t GpsTrack::before(double time) const {
    const auto after = std::upper_bound(m_points.begin(), m_points.end(), time, [](double t, const GpsPoint& p) { return t < p.time; });
    return after == m_points.begin() ? 0 : size_t(after - m_points.begin()) - 1;
}

double GpsTrack::distanceAt(double time) const {
    const size_t i = before(time);
    if (i + 1 >= m_points.size() || time <= m_points[i].time || m_points[i + 1].fresh) return m_distance[i];
    return std::lerp(m_distance[i], m_distance[i + 1], (time - m_points[i].time) / (m_points[i + 1].time - m_points[i].time));
}

double GpsTrack::speedAt(double time) const {
    const size_t i = before(time), j = std::min(i + 1, m_points.size() - 1);
    const GpsPoint &a = m_points[i], &b = m_points[j];
    if (a.speed && b.speed && b.time - a.time <= 10) return j == i ? *a.speed : std::lerp(*a.speed, *b.speed, (time - a.time) / (b.time - a.time));
    // From the way covered in the two seconds on either side. A receiver that stands still wanders a little.
    const double from = std::max(start(), time - 2), to = std::min(end(), time + 2);
    const double speed = to > from ? (distanceAt(to) - distanceAt(from)) / (to - from) : 0;
    return speed < 0.7 ? 0 : speed;
}

std::optional<GpsTrack::Moment> GpsTrack::at(double time) const {
    if (!covers(time)) return {};
    const size_t i = before(time), j = std::min(i + 1, m_points.size() - 1);
    const GpsPoint &a = m_points[i], &b = m_points[j];
    if (j != i && b.fresh && time > a.time) return {};
    const double part = j == i ? 0 : (time - a.time) / (b.time - a.time);
    Moment m;
    m.lat = std::lerp(a.lat, b.lat, part);
    m.lon = a.lon + std::remainder(b.lon - a.lon, 360) * part;
    m.speed = speedAt(time);
    m.distance = std::lerp(m_distance[i], m_distance[j], part);
    if (hasElevation()) m.elevation = std::lerp(m_elevation[i], m_elevation[j], part);
    m.index = i;
    return m;
}

double GpsTrack::elevationAt(double distance) const {
    if (!hasElevation()) return 0;
    const auto after = std::upper_bound(m_distance.begin(), m_distance.end(), distance);
    if (after == m_distance.begin()) return m_elevation.front();
    if (after == m_distance.end()) return m_elevation.back();
    const size_t j = size_t(after - m_distance.begin()), i = j - 1;
    return std::lerp(m_elevation[i], m_elevation[j], (distance - m_distance[i]) / (m_distance[j] - m_distance[i]));
}

}  // namespace e360
