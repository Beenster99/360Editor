// Photos: reading them, cutting views out of them, and a batch of them from import to files. Needs a display.
#include "app/Session.h"
#include "media/PhotoFile.h"

#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QOffscreenSurface>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>
#include <cstdio>
#include <numbers>

using namespace e360;

static int failures = 0;
static void check(bool ok, const QString& what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", qPrintable(what));
}

static std::filesystem::path path(const QString& s) { return std::filesystem::path(s.toStdU16String()); }
static QByteArray bytesOf(const QString& file) {
    QFile f(file);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
static void write(const QString& file, const QByteArray& bytes) {
    QFile f(file);
    check(f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size(), "writes " + file);
}
static bool near(QRgb a, QRgb b, int within) {
    return std::abs(qRed(a) - qRed(b)) <= within && std::abs(qGreen(a) - qGreen(b)) <= within && std::abs(qBlue(a) - qBlue(b)) <= within;
}
static QString text(QRgb c) { return QColor(c).name(); }

// The colour of a direction, in degrees right of the front and up. It has no jump behind the camera.
static QRgb colourAt(double yaw, double pitch) {
    const double a = yaw * std::numbers::pi / 180;
    return qRgb(int(128 + 90 * std::sin(a)), int(128 + 90 * std::cos(a)), int(128 + pitch));
}
static QImage sphere(int height) {
    QImage image(height * 2, height, QImage::Format_RGB888);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < height * 2; ++x)
            image.setPixel(x, y, colourAt((x + 0.5) / height * 180 - 180, 90 - (y + 0.5) / height * 180));
    return image;
}

// A small Exif block: it says the picture must be turned and names the camera, and hangs a small copy behind.
static std::vector<uint8_t> exif(bool little, int orientation) {
    std::vector<uint8_t> b{'E', 'x', 'i', 'f', 0, 0};
    const auto put = [&](uint32_t v, int bytes) { for (int i = 0; i < bytes; ++i) b.push_back(uint8_t(v >> 8 * (little ? i : bytes - 1 - i))); };
    b.insert(b.end(), 2, little ? 'I' : 'M');
    put(42, 2);
    put(8, 4);
    put(2, 2);
    put(0x0110, 2); put(2, 2); put(8, 4); put(38, 4);  // the model, 38 bytes in
    put(0x0112, 2); put(3, 2); put(1, 4); put(uint32_t(orientation), 2); put(0, 2);
    put(38, 4);
    for (char c : std::string("TESTCAM")) b.push_back(uint8_t(c));
    b.push_back(0);
    return b;
}
static void putExif(const QString& file, const std::vector<uint8_t>& block) {
    const QByteArray b = bytesOf(file);
    const auto with = withInfo({b.begin(), b.end()}, block, 0, 0, false);
    write(file, QByteArray(reinterpret_cast<const char*>(with.data()), qsizetype(with.size())));
}

static void reading(const QTemporaryDir& dir) {
    std::string error;
    auto r = ClipReader::open(path(dir.filePath("a.jpg")), {}, error);
    check(r != nullptr, "a 360 photo opens: " + QString::fromStdString(error));
    if (!r) return;
    check(r->info().photo && r->info().projection == Projection::Equirect && r->info().width == 2048 && r->info().height == 1024, "and is known for what it is");
    const auto first = r->next(), second = r->next();
    check(first && second && first->picture[0] == second->picture[0] && first->time == 0 && std::abs(second->time - 1 / r->info().fps) < 1e-9, "it shows the same picture for every frame");
    check(r->seek(3.02, true), "seeks");
    const auto later = r->next();
    check(later && std::abs(later->time - 3.0333) < 0.02, "to the nearest frame");
    r->seek(1e9, true);
    int left = 0;
    while (r->next() && left < 100) ++left;
    check(left == 1, QString("the end is an end, %1 left").arg(left));
    double unused = 0;
    check(!r->info().hasAudio && r->takeAudio(unused).empty(), "no sound");

    for (const char* name : {"tall.jpg", "tall-mm.jpg"}) {
        r = ClipReader::open(path(dir.filePath(name)), {}, error);
        check(r && r->info().projection == Projection::Flat && r->info().rotation == 90, QString("%1 has to be turned").arg(name));
    }
    r = ClipReader::open(path(dir.filePath("flat.png")), {}, error);
    check(r && r->info().projection == Projection::Flat && r->info().width == 301 && r->info().height == 200, "a PNG with an odd width");
    for (const char* name : {"broken.jpg", "x.dng", "x.insp", "words.jpg", "not-there.jpg"}) {
        error.clear();
        check(!ClipReader::open(path(dir.filePath(name)), {}, error) && !error.empty(), QString("%1 is refused with a reason").arg(name));
    }
}

static void views(const QTemporaryDir& dir, QOffscreenSurface* surface) {
    const std::atomic<bool> go = false;
    int calls = 0;
    const auto progress = [&](int, int) { ++calls; };
    const QString out = dir.filePath("views");
    PhotoSettings s;
    s.folder = path(out);
    s.lines = 540;
    const auto photo = [&](const char* name, CameraPose pose) { return PhotoPart{path(dir.filePath(name)), pose, nullptr, {}}; };
    s.photos = {photo("a.jpg", {90, 0, 0, 60, 0}), photo("broken.jpg", {}), photo("a.jpg", {180, 40, 0, 60, 0}), photo("tall.jpg", {}), photo("flat.png", {})};
    s.photos[2].file = path(dir.filePath("b.jpg"));
    s.png = true;
    PhotoResult r = runPhotos(s, surface, go, progress);
    check(r.written == 4 && r.problems.size() == 1 && r.problems[0].startsWith("broken.jpg: ") && calls == 6, "one bad photo doesn't stop the others: " + r.problems.join("; "));
    const QImage a(out + "/a reframed.png"), b(out + "/b reframed.png"), tall(out + "/tall reframed.png"), flat(out + "/flat reframed.png");
    check(a.size() == QSize(960, 540), "the size asked for");
    if (a.isNull() || b.isNull() || tall.isNull()) return check(false, "the files are there");
    check(near(a.pixel(480, 270), colourAt(90, 0), 3), "the view to the right shows " + text(a.pixel(480, 270)) + ", not " + text(colourAt(90, 0)));
    check(near(a.pixel(2, 270), colourAt(60, 0), 4) && near(a.pixel(957, 270), colourAt(120, 0), 4), "as wide as it should be");
    check(near(b.pixel(480, 270), colourAt(180, 40), 3), "behind and up, across the edge of the photo: " + text(b.pixel(480, 270)));
    // Red on the left as stored, which is the top once it is upright.
    check(tall.size() == QSize(200, 300), QString("an ordinary photo keeps its shape and is not made larger: %1 x %2").arg(tall.width()).arg(tall.height()));
    check(near(tall.pixel(100, 20), qRgb(200, 40, 40), 6) && near(tall.pixel(100, 280), qRgb(40, 40, 200), 6), "and is upright: " + text(tall.pixel(100, 20)));
    check(near(flat.pixel(20, 100), qRgb(200, 40, 40), 6), "colours of a PNG: " + text(flat.pixel(20, 100)));

    // Without room to draw it twice as large.
    s.photos = {s.photos[0]};
    s.lines = 2400;
    runPhotos(s, surface, go, progress);
    const QImage large(out + "/a reframed 2.png");
    check(large.width() == 4266 || large.width() == 4268, QString("a taken name gets a number, %1 wide").arg(large.width()));
    check(!large.isNull() && near(large.pixel(2133, 1200), colourAt(90, 0), 3) && near(large.pixel(8, 1200), colourAt(60, 0), 4), "a large one looks the same");

    // As JPEGs, which keep when and where.
    s.lines = 540;
    s.png = false;
    s.photos = {photo("tagged.jpg", {})};
    runPhotos(s, surface, go, progress);
    const QString kept = out + "/tagged reframed.jpg";
    check(bytesOf(kept).contains("TESTCAM") && !bytesOf(kept).contains("GPano"), "keeps what the camera wrote, and is no 360 photo any more");
    const auto again = loadPhoto(path(kept), *std::make_unique<std::string>());
    check(again && again->rotation == 0 && !again->is360, "and is upright");

    // Whole 360 photos.
    s.sphere = true;
    s.photos = {photo("a.jpg", {90, 0, 0, 60, 0}), photo("tagged.jpg", {})};
    LookSettings look;
    look.filter = "mono";
    s.photos[1].look = bakeLook(look);
    r = runPhotos(s, surface, go, progress);
    check(r.written == 2 && bytesOf(out + "/a 360.jpg") == bytesOf(dir.filePath("a.jpg")), "one without changes is copied as it is");
    const QImage grey(out + "/tagged 360.jpg");
    check(grey.size() == QSize(2048, 1024), "the whole photo");
    if (grey.isNull()) return;
    const QRgb before = colourAt(90, 0);
    const Rgb wanted = applyLook(look, {qRed(before) / 255.0f, qGreen(before) / 255.0f, qBlue(before) / 255.0f});
    check(near(grey.pixel(1536, 512), qRgb(int(wanted[0] * 255), int(wanted[1] * 255), int(wanted[2] * 255)), 4), "in its new colours: " + text(grey.pixel(1536, 512)));
    check(bytesOf(out + "/tagged 360.jpg").contains("equirectangular") && bytesOf(out + "/tagged 360.jpg").contains("TESTCAM"), "marked as a 360 photo");
    const auto marked = loadPhoto(path(out + "/tagged 360.jpg"), *std::make_unique<std::string>());
    check(marked && marked->says360, "which we read back");

    const std::atomic<bool> stop = true;
    r = runPhotos(s, surface, stop, progress);
    check(r.cancelled && r.written == 0, "stops when asked");
}

static void batch(const QTemporaryDir& dir, const QString& clip) {
    Session session;
    Player& player = session.player;
    Project& project = session.project;
    PhotoExporter& photos = session.photos;
    QQuickWindow window;
    window.resize(640, 360);
    SphereView view(window.contentItem());
    view.setSize({640, 360});
    player.setView(&view);
    window.show();
    check(QTest::qWaitForWindowExposed(&window), "a window");
    const auto url = [&](const char* name) { return QUrl::fromLocalFile(dir.filePath(name)); };
    const auto settled = [&] { return QTest::qWaitFor([&] { return player.loaded() && player.settled() && player.view()->shown() && player.view()->shown()->frames.picture[0]; }, 10000); };
    const auto look = [&](int i) { project.lookAt(i); check(settled() && project.previewing(), QString("looks at photo %1").arg(i + 1)); };

    project.open(url("a.jpg"));
    check(settled() && player.photo() && player.is360(), "a photo opens: " + player.error());
    check(project.sectionCount() == 0 && project.previewing() && project.photoCount() == 1, "for its own sake, not on the timeline");
    check(near(window.grabWindow().pixel(320, 180), colourAt(0, 0), 4), "and shows: " + text(window.grabWindow().pixel(320, 180)));

    project.importClips({url("b.jpg"), url("tagged.jpg"), url("flat.png"), QUrl::fromLocalFile(clip)});
    check(project.mediaCount() == 5 && project.photoCount() == 4, "more come in, with a clip among them");
    check(QTest::qWaitFor([&] { return photos.ready() && photos.count() == 4 && project.media()[4].toMap()["length"].toDouble() > 0; }, 20000), "all are looked at");
    session.light.setLarge(1);
    check(session.light.large() == 1, "a light copy is for the clip, never for a photo");
    const auto entry = project.media()[1].toMap();
    check(entry["photo"].toBool() && entry["is360"].toBool() && !entry["picture"].toString().isEmpty() && !project.media()[4].toMap()["photo"].toBool(), "with a small picture each");
    check(photos.current() == "a.jpg", "knows which one is on screen");
    photos.setSphere(true);
    check(photos.count() == 3 && photos.leftOut() == 1, "ordinary ones can't be saved as 360");
    photos.setSphere(false);

    // One is set up, and the rest follow.
    view.setYaw(90);
    session.colors.set("filter", "mono");
    project.setSetting("effect.vignette", 0.4);
    project.setSetting("volume", 0.5);
    look(1);
    check(view.yaw() == 0 && project.setting("color.filter").toString().isEmpty(), "each photo has settings of its own");
    project.setSetting("effect.grain", 0.2);
    look(0);
    check(view.yaw() == 90, "which it keeps");
    project.photosLikeThis(true, false);
    look(1);
    check(std::abs(view.yaw() - 90) < 1e-6 && project.setting("color.filter").toString().isEmpty(), "the view alone");
    project.undo();
    look(1);
    check(view.yaw() == 0, "is undone as one change");
    look(0);
    project.photosLikeThis(false, true);
    look(1);
    check(view.yaw() == 0 && project.setting("color.filter").toString() == "mono" && project.setting("effect.vignette").toDouble() == 0.4, "colours and effects alone");
    check(!project.setting("effect.grain").isValid() && !project.setting("volume").isValid(), "in place of its own, and nothing else");
    check(!project.state().media[4].settings.contains("color.filter"), "clips are left alone");
    look(0);
    project.setSetting("effect.vignette", 0);
    project.photosLikeThis(true, true);

    // All of them to files.
    const QString out = dir.filePath("batch");
    photos.setFolder(QUrl::fromLocalFile(out));
    photos.setSize(3);
    project.setShape("1:1");
    photos.run();
    check(photos.running() && QTest::qWaitFor([&] { return photos.finished(); }, 60000), "exports");
    check(photos.written() == 4 && photos.problems().isEmpty() && photos.done() == 4, "every photo: " + photos.problems().join("; "));
    const QImage b(out + "/b reframed.jpg");
    check(b.size() == QSize(1080, 1080), "in the shape of the project");
    if (!b.isNull()) {
        const QRgb c = b.pixel(540, 540);
        check(std::abs(qRed(c) - qBlue(c)) < 5 && near(c, view.window()->grabWindow().pixel(320, 180), 6), "looking as it does on screen: " + text(c));
    }
    photos.setOnlyCurrent(true);
    photos.run();
    check(QTest::qWaitFor([&] { return photos.finished(); }, 60000) && photos.written() == 1 && QFile::exists(out + "/a reframed 2.jpg"), "or only the one on screen");

    // On the timeline it is a clip like any other.
    project.dropMedia(0, 0, 0, 0.1);
    check(project.sectionCount() == 1 && std::abs(project.timelineLength() - 5) < 0.01, "shows for five seconds");
    project.addToTimeline(4);
    check(std::abs(project.mainFps() - project.media()[4].toMap()["fps"].toDouble()) < 1e-6, "and leaves the frame rate to the clips");
    project.backToTimeline(0);
    check(settled() && !project.previewing() && photos.current().isEmpty() && photos.count() == 4, "off to the timeline");
    project.addKeyframe();
    project.goTo(2);
    check(settled(), "goes on");
    view.setYaw(0);
    project.goTo(1);
    check(settled() && QTest::qWaitFor([&] { return std::abs(view.yaw() - 45) < 1; }, 3000), QString("the view travels across a photo, now at %1").arg(view.yaw()));
    project.goTo(4.5);
    settled();
    player.play();
    check(QTest::qWaitFor([&] { return project.sectionIndex() == 1; }, 15000), "plays on into the next clip");
    player.pause();

    // And comes out in a video.
    project.removeSection(1);
    check(settled(), "back to the photo");
    project.setTrimEnd(1);
    project.setTrack({});
    session.exporter.setSize(2);
    session.exporter.setEncoder("mpeg4");
    check(QTest::qWaitFor([&] { return session.exporter.ready(); }, 5000), "a photo can be exported as video");
    session.exporter.run(QUrl::fromLocalFile(dir.filePath("out.mp4")));
    check(QTest::qWaitFor([&] { return !session.exporter.running(); }, 60000) && session.exporter.error().isEmpty(), "exports: " + session.exporter.error());
    std::string why;
    int frames = 0;
    if (auto video = ClipReader::open(path(dir.filePath("out.mp4")), {}, why))
        while (video->next()) ++frames;
    check(frames == 30, QString("one second of it, not %1 frames").arg(frames));

    const QString file = dir.filePath("photos.360project");
    check(project.saveAs(QUrl::fromLocalFile(file)), "saves");
    QString error;
    const auto back = loadProject(file, error);
    check(back && *back == project.state(), "and comes back the same");
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QGuiApplication app(argc, argv);
    if (argc < 2) return 2;
    QTemporaryDir dir;
    const QImage whole = sphere(1024);
    for (const char* name : {"a.jpg", "b.jpg", "tagged.jpg"}) check(whole.save(dir.filePath(name), "JPG", 97), "writes a photo");
    putExif(dir.filePath("tagged.jpg"), exif(false, 1));
    QImage flat(301, 200, QImage::Format_RGB888);
    for (int y = 0; y < 200; ++y)
        for (int x = 0; x < 301; ++x) flat.setPixel(x, y, x < 150 ? qRgb(200, 40, 40) : qRgb(40, 40, 200));
    flat.save(dir.filePath("flat.png"));
    for (const char* name : {"tall.jpg", "tall-mm.jpg"}) {
        flat.copy(0, 0, 300, 200).save(dir.filePath(name), "JPG", 97);
        putExif(dir.filePath(name), exif(QString(name) == "tall.jpg", 6));
    }
    write(dir.filePath("broken.jpg"), QByteArray("\xff\xd8\xff\xe0 nothing more"));
    write(dir.filePath("words.jpg"), "words");
    write(dir.filePath("x.dng"), "II*");
    write(dir.filePath("x.insp"), bytesOf(dir.filePath("a.jpg")));

    QOffscreenSurface surface;
    surface.create();
    reading(dir);
    views(dir, &surface);
    batch(dir, argv[1]);
    if (failures == 0) std::printf("ok\n");
    return failures ? 1 : 0;
}
