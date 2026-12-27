// GPS: reading each kind of file, working out when a clip was filmed, what the gauges show, and that the preview, a
// saved project and an export all have them.
#include "app/Session.h"
#include "gps/FitFile.h"

#include <QDateTime>
#include <QDir>
#include <QGuiApplication>
#include <QElapsedTimer>
#include <QImage>
#include <QPainter>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>
#include <cmath>
#include <cstdio>
#include <numbers>

using namespace e360;

static int failures = 0;
#define CHECK(cond, ...)                                              \
    do {                                                              \
        if (!(cond)) {                                                \
            ++failures;                                               \
            std::printf("FAIL %s:%d %s  ", __FILE__, __LINE__, #cond); \
            std::printf(__VA_ARGS__);                                 \
            std::printf("\n");                                        \
        }                                                             \
    } while (0)

static double at(int hour, int minute, int second) { return double(QDateTime(QDate(2026, 9, 30), QTime(hour, minute, second), QTimeZone::UTC).toSecsSinceEpoch()); }
static constexpr double kMetre = 180 / (6371000 * std::numbers::pi);  // degrees of latitude

// Stands for a minute, then goes round a circle 1 km across at 20 m/s, over a hill 100 m high. Stands again half way.
static std::vector<GpsPoint> ride(double start, int seconds) {
    std::vector<GpsPoint> out;
    double way = 0;
    for (int s = 0; s < seconds; ++s) {
        if (s > 60 && (s < 120 || s > 140)) way += 20;
        const double turn = way / 500;
        GpsPoint p;
        p.time = start + s;
        p.lat = 51.8 + 500 * std::sin(turn) * kMetre;
        p.lon = -3.4 + 500 * (1 - std::cos(turn)) * kMetre / std::cos(51.8 * std::numbers::pi / 180);
        p.elevation = 300 + 50 * (1 - std::cos(turn));
        out.push_back(p);
    }
    return out;
}

static QString isoOf(double t) { return QDateTime::fromSecsSinceEpoch(qint64(t), QTimeZone::UTC).toString(Qt::ISODate); }

static QByteArray gpx(const std::vector<GpsPoint>& points, bool times = true) {
    QString s = R"(<?xml version="1.0"?><gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1" xmlns:x="http://www.garmin.com/xmlschemas/TrackPointExtension/v2"><metadata><time>2020-01-01T00:00:00Z</time></metadata><trk><name>Ride</name><trkseg>)";
    for (const GpsPoint& p : points) {
        s += QString(R"(<trkpt lat="%1" lon="%2"><ele>%3</ele>)").arg(p.lat, 0, 'f', 8).arg(p.lon, 0, 'f', 8).arg(p.elevation.value_or(0));
        if (times) s += "<time>" + isoOf(p.time) + "</time>";
        if (p.speed) s += QString("<extensions><x:TrackPointExtension><x:speed>%1</x:speed></x:TrackPointExtension></extensions>").arg(*p.speed);
        s += "</trkpt>";
    }
    return (s + "</trkseg></trk></gpx>").toUtf8();
}

static QByteArray tcx(const std::vector<GpsPoint>& points) {
    QString s = "<TrainingCenterDatabase><Activities><Activity><Lap><Track>";
    for (const GpsPoint& p : points)
        s += QString("<Trackpoint><Time>%1</Time><Position><LatitudeDegrees>%2</LatitudeDegrees><LongitudeDegrees>%3</LongitudeDegrees></Position><AltitudeMeters>%4</AltitudeMeters></Trackpoint>")
                 .arg(isoOf(p.time)).arg(p.lat, 0, 'f', 8).arg(p.lon, 0, 'f', 8).arg(*p.elevation);
    return (s + "</Track></Lap></Activity></Activities></TrainingCenterDatabase>").toUtf8();
}

// With both byte orders, a message we don't know, a field from another maker, and times in the header of every other record.
static QByteArray fit(const std::vector<GpsPoint>& points, bool big) {
    QByteArray d;
    const auto put = [&](uint32_t v, int size, bool bigEndian) {
        for (int i = 0; i < size; ++i) d.append(char(v >> 8 * (bigEndian ? size - 1 - i : i)));
    };
    const auto shape = [&](int slot, int message, std::initializer_list<std::pair<int, int>> fields, bool extra) {
        d.append(char(0x40 | (extra ? 0x20 : 0) | slot)).append('\0').append(char(big));
        put(uint32_t(message), 2, big);
        d.append(char(fields.size()));
        for (const auto& [number, size] : fields) d.append(char(number)).append(char(size)).append('\0');
        if (extra) d.append(char(1)).append(char(0)).append(char(3)).append('\0');
    };
    shape(3, 0, {{0, 1}, {1, 2}}, false);
    d.append(char(3)).append("abc", 3);
    shape(0, 20, {{253, 4}, {0, 4}, {1, 4}, {2, 2}, {6, 2}, {3, 1}}, true);
    shape(1, 20, {{0, 4}, {1, 4}, {78, 4}, {73, 4}}, false);
    bool brief = false;
    for (const GpsPoint& p : points) {
        const auto time = uint32_t(p.time - 631065600);
        const auto half = [](double degrees) { return uint32_t(int32_t(std::lround(degrees / 180 * 2147483648.0))); };
        d.append(brief ? char(0x80 | 1 << 5 | (time & 31)) : char(0));
        if (!brief) put(time, 4, big);
        put(half(p.lat), 4, big);
        put(half(p.lon), 4, big);
        put(uint32_t(std::lround((*p.elevation + 500) * 5)), brief ? 4 : 2, big);
        put(uint32_t(std::lround(p.speed.value_or(0) * 1000)), brief ? 4 : 2, big);
        if (!brief) d.append("h", 1).append("xyz", 3);
        brief = !brief;
    }
    QByteArray body = std::exchange(d, {});
    d.append(char(14)).append(char(0x20)).append("ab", 2);
    put(uint32_t(body.size()), 4, false);
    return d.append(".FIT", 4).append("cc", 2) + body + "cc";
}

static bool same(const GpsTrack& a, const GpsTrack& b) {
    if (a.points().size() != b.points().size()) return false;
    for (size_t i = 0; i < a.points().size(); ++i) {
        const GpsPoint &p = a.points()[i], &q = b.points()[i];
        if (p.time != q.time || metresBetween(p.lat, p.lon, q.lat, q.lon) > 0.1 || std::abs(*p.elevation - *q.elevation) > 0.2) return false;
    }
    return true;
}

// How much of a gauge is drawn in the colour of the ride.
static int ridden(const QImage& i, QColor c) {
    int n = 0;
    for (int y = 0; y < i.height(); ++y)
        for (int x = 0; x < i.width(); ++x) {
            const QColor p = i.pixelColor(x, y);
            n += p.alpha() > 150 && std::abs(p.red() - c.red()) + std::abs(p.green() - c.green()) + std::abs(p.blue() - c.blue()) < 120;
        }
    return n;
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QGuiApplication app(argc, argv);
    if (argc < 2) return 2;
    QTemporaryDir dir;
    const auto write = [&](const QString& name, const QByteArray& data) {
        QFile f(dir.filePath(name));
        if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size()) std::exit(2);
        return dir.filePath(name);
    };
    QString error;

    // ---- files ----
    const double began = at(14, 30, 0);
    auto points = ride(began, 400);
    const auto plain = GpsTrack::read(write("ride.gpx", gpx(points)), error);
    if (!plain) return std::printf("FAIL %s\n", qPrintable(error)), 1;
    CHECK(plain->points().size() == 400 && plain->start() == began, "every point of the GPX file");
    const auto other = GpsTrack::read(write("ride.tcx", tcx(points)), error);
    CHECK(other && same(*plain, *other), "TCX says the same");
    for (GpsPoint& p : points) p.speed = p.time - began > 60 ? 21 : 0;
    for (bool big : {false, true}) {
        const QByteArray data = fit(points, big);
        const auto f = GpsTrack::read(write("ride.fit", data), error);
        CHECK(f && same(*plain, *f), "FIT says the same");
        CHECK(f && std::abs(f->at(began + 100)->speed - 21) < 0.01, "and gives the speed that was measured");
        CHECK(readFit(data.left(data.size() / 2)).size() > 150, "a file that was cut short gives what is there");
        for (qsizetype n = 0; n < 60; ++n) readFit(data.left(n));  // none of these may crash
        CHECK(readFit(data + data).size() == 800, "files joined together are read to the end");
    }
    const auto measured = GpsTrack::read(write("speed.gpx", gpx(points)), error);
    CHECK(measured && std::abs(measured->at(began + 100.5)->speed - 21) < 0.01, "the speed in a GPX file");
    CHECK(!GpsTrack::read(write("plan.gpx", gpx(points, false)), error) && error.contains("planned"), "%s", qPrintable(error));
    CHECK(!GpsTrack::read(write("junk.gpx", "nonsense"), error) && error.contains("no recorded ride"), "%s", qPrintable(error));
    CHECK(!GpsTrack::read(dir.filePath("gone.gpx"), error) && error.contains("not where it was"), "%s", qPrintable(error));

    // ---- what the ride says ----
    CHECK(std::abs(plain->at(began + 100)->speed - 20) < 0.1, "speed from the way covered: %.2f", plain->at(began + 100)->speed);
    CHECK(plain->at(began + 30)->speed == 0 && plain->at(began + 130)->speed == 0, "nothing while standing");
    CHECK(std::abs(plain->at(began + 100.5)->distance - 40.5 * 20) < 2, "distance: %.1f", plain->at(began + 100.5)->distance);
    CHECK(!plain->at(began - 1) && !plain->at(began + 400), "nothing outside the ride");
    CHECK(plain->departures().size() == 2 && std::abs(plain->departures()[0] - began - 60) <= 1 && std::abs(plain->departures()[1] - began - 140) <= 1, "set off twice");
    CHECK(std::abs(plain->elevationAt(500 * std::numbers::pi) - 400) < 6, "the top of the hill: %.1f", plain->elevationAt(500 * std::numbers::pi));
    {
        // A wild point, and a stop of ten minutes after which the ride goes on elsewhere.
        auto p = ride(began, 400);
        for (size_t i = 250; i < p.size(); ++i) p[i].time += 600, p[i].lat += 0.1;
        p[90].lat += 1;
        const auto t = GpsTrack::from(p);
        CHECK(t && t->points().size() == 399 && t->topSpeed() < 25, "leaves out a wild point: %zu, %.0f m/s", t->points().size(), t->topSpeed());
        CHECK(!t->at(began + 500) && t->at(began + 900), "says nothing about a stretch that was not recorded");
    }

    // ---- when a clip was filmed ----
    const double local = at(10, 34, 4);
    ClipClock c = readClock("CAM_20260930103404_0022_D.OSV", {}, 60);
    CHECK(c.local == local && !c.utc, "from the name");
    c = readClock("CAM_20260930103404_0022_D.OSV", local + 1, 60);
    CHECK(c.local == local && !c.utc, "the same time inside the file says nothing about the zone");
    c = readClock("CAM_20260930103404_0022_D.OSV", local + 4 * 3600 - 1, 60);
    CHECK(c.utc == local + 4 * 3600, "UTC inside the file");
    c = readClock("VID_20260930_103404.mp4", local - 5.5 * 3600 + 62, 60);
    CHECK(c.utc == local - 5.5 * 3600, "UTC of the end of the clip");
    CHECK(!readClock("GH010123.MP4", {}, 60).raw() && readClock("GH010123.MP4", local, 60).local == local, "names without a time");
    CHECK(!readClock("DJI_20269930103404.MP4", {}, 60).raw(), "not a date");
    {
        // A morning in Florida, edited in Britain. The camera shows Florida's time.
        auto p = ride(at(13, 0, 0), 5 * 3600);
        for (GpsPoint& q : p) q.lon -= 78, q.lat -= 24;
        const std::vector rides{GpsTrack::from(p)};
        const auto start = startOf({{}, local}, 60, rides, 1);
        CHECK(start && start->zone == -4 && start->utc == local + 4 * 3600, "zone %.1f", start ? start->zone.value_or(99) : 99);
        const std::vector wales{GpsTrack::from(ride(at(8, 0, 0), 5 * 3600))};
        CHECK(startOf({{}, local}, 60, wales, 1)->zone == 1, "at home, the computer's own zone");
        CHECK(startOf({{}, local}, 60, wales, -5)->zone == 1, "seen from America, British summer time");
        CHECK(startOf({local, {}}, 60, wales, 5)->utc == local, "a sure time is left alone");
    }

    // ---- gauges ----
    GpsLook look;
    look.dial = true;
    const RidePart part{10, 40, 5, Pace(), began + 50, plain};  // on the timeline from 10 to 40; clip second 5 is ride second 55
    const GaugeSet set(look, {part});
    const QSize full(1920, 1080);
    CHECK(set.at(9.9, full).empty() && set.at(40, full).empty(), "only on their part of the timeline");
    CHECK(set.at(10, full).size() == 3, "three gauges");
    for (int k = 0; k < kGaugeCount; ++k) {
        const auto now = set.at(35, full), soon = set.at(35.001, full), later = set.at(39, full);
        CHECK(now[size_t(k)] == soon[size_t(k)], "gauge %d isn't drawn again for nothing", k);
        CHECK(k == 0 || !(now[size_t(k)] == later[size_t(k)]), "gauge %d moves on", k);
        const QRectF r = now[size_t(k)].place;
        CHECK(r.left() >= 0 && r.top() >= 0 && r.right() <= 1.001 && r.bottom() <= 1.001, "gauge %d is inside", k);
        const QImage &a = *now[size_t(k)].image, &b = *set.at(11, full)[size_t(k)].image;
        CHECK(ridden(a, look.color) > ridden(b, look.color) + 20, "gauge %d fills up: %d, then %d", k, ridden(b, look.color), ridden(a, look.color));
    }
    for (double aspect : {16.0 / 9, 9.0 / 16, 1.0})
        for (int k = 0; k < kGaugeCount; ++k) {
            GpsLook l = look;
            l.gauges[size_t(k)] = {true, 1, 1, 60};
            const QRectF r = gaugeBox(GaugeKind(k), l, aspect);
            CHECK(r.left() >= -1e-9 && r.right() <= 1 + 1e-9 && r.bottom() <= 1 + 1e-9, "gauge %d never sticks out at %.2f", k, aspect);
        }
    {
        // Half speed: twice as long on the timeline, but the ride's true speed.
        const RidePart slow{0, 60, 5, Pace(5, 35, {0.5, 0.5}), began + 50, plain};
        CHECK(std::abs(slow.momentAt(40) - (began + 75)) < 1e-6, "slow motion: %.2f", slow.momentAt(40) - began);
    }
    {
        // A long day must not hold up the preview or an export.
        const auto day = GpsTrack::from(ride(began, 8 * 3600));
        for (bool nearby : {false, true}) {
            GpsLook l = look;
            l.nearby = nearby;
            const GaugeSet all(l, {{0, 8 * 3600, 0, Pace(), began, day}});
            QElapsedTimer t;
            t.start();
            constexpr int kTimes = 60;
            for (int i = 0; i < kTimes; ++i) CHECK(all.at(20000 + i / 30.0, {3840, 2160}).size() == 3, "a long day");
            const double each = double(t.elapsed()) / kTimes;
            std::printf("%.1f ms for a 4K picture%s\n", each, nearby ? ", close by" : "");
            CHECK(each < 250, "too slow: %.1f ms", each);
        }
    }
    if (argc > 2) {  // to look at
        QImage sheet(1280, 1440, QImage::Format_RGB32);
        sheet.fill(QColor("#5f7f6a"));
        QPainter p(&sheet);
        for (int i = 0; i < 4; ++i) {
            GpsLook l;
            l.dial = i & 1;
            l.nearby = l.box = i & 2;
            l.miles = i & 1;
            for (const Overlay& o : GaugeSet(l, {part}).at(35, {640, 720}))
                p.drawImage(QPointF((i & 1) * 640 + o.place.x() * 640, (i / 2) * 720 + o.place.y() * 720), *o.image);
        }
        p.end();
        sheet.save(argv[2]);
    }

    // ---- in a project ----
    const QString clip = dir.filePath("CAM_20260930143040_0001_D.OSV"), second = dir.filePath("CAM_20260930143200_0002_D.OSV");
    if (!QFile::copy(argv[1], clip) || !QFile::copy(argv[1], second)) return 2;
    QQuickWindow window;
    window.resize(640, 360);
    auto* view = new SphereView(window.contentItem());
    view->setSize({640, 360});
    window.show();
    if (!QTest::qWaitForWindowExposed(&window)) return 2;
    Session session;
    Project& project = session.project;
    GpsOverlay& gps = session.gps;
    session.player.setView(view);
    project.open(QUrl::fromLocalFile(clip));
    const auto ready = [&] { return QTest::qWaitFor([&] { return session.player.loaded() && !session.player.loading() && project.timelineReady() && view->shown() && view->shown()->clip == session.player.clip(); }, 20000); };
    CHECK(ready(), "clip opens");
    CHECK(view->overlays().empty(), "nothing at first");
    gps.add({QUrl::fromLocalFile(dir.filePath("ride.gpx"))});
    CHECK(gps.isOpen() && gps.files().size() == 1 && gps.files()[0].toMap()["problem"].toString().isEmpty(), "a ride is added");
    // The clip's name has no zone. The only one that puts it in this ride, 400 seconds long, is UTC.
    CHECK(gps.fits() && view->overlays().size() == 3, "%s", qPrintable(gps.about()));
    CHECK(gps.moment().startsWith("0:00:40"), "%s", qPrintable(gps.moment()));
    project.goTo(1);
    CHECK(QTest::qWaitFor([&] { return std::abs(session.player.position() - 1) < 0.02; }, 5000), "goes on a second");
    gps.setOffHere();
    CHECK(gps.lined() && gps.moment().startsWith("0:01:00"), "sets off where the person says: %s", qPrintable(gps.moment()));
    gps.setOffHere(1);
    CHECK(gps.moment().startsWith("0:02:20"), "the next time: %s", qPrintable(gps.moment()));
    gps.setOffHere(-1);
    gps.shift(10);
    CHECK(gps.moment().startsWith("0:01:10"), "and ten seconds later: %s", qPrintable(gps.moment()));
    project.importClips({QUrl::fromLocalFile(second)});
    CHECK(QTest::qWaitFor([&] { return project.media().value(1).toMap()["length"].toDouble() > 0; }, 20000), "is read");
    project.addToTimeline(1);
    if (project.sectionCount() != 2) return std::puts("FAIL no second section"), 1;
    CHECK(QTest::qWaitFor([&] { return project.timelineReady() && gps.others(); }, 20000), "a second clip");
    gps.useForOthers();
    const double moved = began + 69 - at(14, 30, 40);
    CHECK(std::abs(project.state().sections[1].settings["gps.start"].toDouble() - at(14, 32, 0) - moved) < 0.05, "gets the same correction");
    gps.setGauge(1, {{"x", 0.5}, {"size", 40}});
    gps.set({{"miles", true}, {"color", QColor("#00ff00")}});
    CHECK(project.saveAs(QUrl::fromLocalFile(dir.filePath("tour.360project"))), "saves");
    const auto loaded = loadProject(dir.filePath("tour.360project"), error);
    CHECK(loaded && loaded->gps == project.state().gps && loaded->sections == project.state().sections, "and comes back the same");
    {
        // Moved together with its files.
        QDir().mkpath(dir.filePath("moved"));
        for (const char* f : {"ride.gpx", "tour.360project"}) QFile::copy(dir.filePath(f), dir.filePath("moved/") + f);
        QFile::rename(dir.filePath("ride.gpx"), dir.filePath("away.gpx"));
        const auto there = loadProject(dir.filePath("moved/tour.360project"), error);
        CHECK(there && there->gps.files[0] == dir.filePath("moved/ride.gpx"), "the ride is found beside the project");
        QFile::rename(dir.filePath("away.gpx"), dir.filePath("ride.gpx"));
    }
    gps.setHidden(true);
    CHECK(!gps.gauges()[0].toMap()["there"].toBool(), "not in this section");
    project.undo();
    CHECK(gps.gauges()[0].toMap()["there"].toBool(), "undone");
    gps.automatic();
    CHECK(!gps.lined() && gps.fits(), "back to the clip's clock");

    // ---- in an export: with the gauges, less without them ----
    while (project.canUndo() && !gps.files().isEmpty()) project.undo();
    CHECK(gps.files().isEmpty() && view->overlays().empty(), "undone to the start");
    gps.add({QUrl::fromLocalFile(dir.filePath("ride.gpx"))});
    gps.set({{"box", true}});
    project.setTrimEnd(0.5);
    CHECK(ready(), "ready again");
    Exporter& exporter = session.exporter;
    std::string why;
    bool real = false;
    for (VideoCodec codec : {VideoCodec::H265, VideoCodec::H264}) {
        WriterOptions o;
        o.codec = codec;
        if (!real && VideoWriter::open(std::filesystem::path(dir.path().toStdU16String()) / "probe.mp4", o, why)) real = true, exporter.setCodec(codec);
    }
    if (!real) exporter.setEncoder("mpeg4");
    exporter.setSize(2);
    const QRectF box = gaugeBox(GaugeKind::Route, project.state().gps.look, project.aspect());
    // Brightness in a corner of the route's box, where only the dark box itself is.
    const auto corner = [&](const QString& name) {
        bool ended = false, ok = false;
        const auto link = QObject::connect(&exporter, &Exporter::finished, [&](bool success) { ok = success; ended = true; });
        exporter.run(QUrl::fromLocalFile(dir.filePath(name)));
        CHECK(QTest::qWaitFor([&] { return ended; }, 60000) && ok, "%s", qPrintable(exporter.error()));
        QObject::disconnect(link);
        const auto back = ClipReader::open(std::filesystem::path(dir.filePath(name).toStdU16String()), {}, why);
        const auto f = back ? back->next() : std::nullopt;
        if (!f) return -1.0;
        const Picture& p = *f->picture[0];
        double sum = 0;
        const int left = int(box.left() * p.width()) + 14, top = int(box.top() * p.height()) + 14;
        for (int y = top; y < top + 8; ++y)
            for (int x = left; x < left + 8; ++x)
                sum += p.tenBit() ? (reinterpret_cast<const uint16_t*>(p.plane(0) + ptrdiff_t(y) * p.stride(0))[x] >> 6) / 4.0 : p.plane(0)[ptrdiff_t(y) * p.stride(0) + x];
        return sum / 64 - 16;
    };
    const double with = corner("with.mp4");
    gps.setHidden(true);
    const double without = corner("without.mp4");
    std::printf("export: %.1f behind the route, %.1f without it\n", with, without);
    CHECK(without > 10 && with > 0 && with < 0.6 * without, "the export has the gauges");

    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
