// The thumbnail: choosing good moments, and the picture itself through the real renderer, from the project to the file.
#include "app/Session.h"
#include "render/SphereView.h"
#include "thumbnail/FrameScore.h"

#include <QGuiApplication>
#include <QImageReader>
#include <QQuickWindow>
#include <QSettings>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <cstdio>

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

// The mean difference between two pictures of the same size, out of 255.
static double apart(const QImage& a, const QImage& b) {
    if (a.size() != b.size() || a.isNull()) return 255;
    double sum = 0;
    for (int y = 0; y < a.height(); y += 3)
        for (int x = 0; x < a.width(); x += 3) {
            const QRgb p = a.pixel(x, y), q = b.pixel(x, y);
            sum += std::abs(qRed(p) - qRed(q)) + std::abs(qGreen(p) - qGreen(q)) + std::abs(qBlue(p) - qBlue(q));
        }
    return sum / 3 / (std::ceil(a.height() / 3.0) * std::ceil(a.width() / 3.0));
}

static void scores() {
    const auto drawn = [](auto pixel) {
        QImage p(96, 54, QImage::Format_RGB888);
        for (int y = 0; y < p.height(); ++y)
            for (int x = 0; x < p.width(); ++x) p.setPixelColor(x, y, pixel(x, y));
        return p;
    };
    const auto sharp = looksOf(drawn([](int x, int y) { return (x / 3 + y / 3) % 2 ? QColor(220, 90, 40) : QColor(40, 110, 200); }));
    const auto soft = looksOf(drawn([](int x, int) { return QColor(90 + x / 2, 90 + x / 2, 90 + x / 2); }));
    const auto dark = looksOf(drawn([](int x, int y) { return (x + y) % 2 ? QColor(9, 5, 5) : QColor(0, 0, 0); }));
    CHECK(sharp.sharp > soft.sharp && sharp.colourful > 5 * soft.colourful && sharp.contrast > 5, "detail and colour count");
    CHECK(dark.lost > 0.99 && sharp.lost < 0.01, "black pictures are found out");
    const auto best = bestFrames({soft, sharp, sharp, dark, sharp}, {0, 10, 10.5, 20, 30}, 3, 2);
    CHECK(best.size() == 3 && best[0] == 1 && best[1] == 4 && best[2] == 0, "takes the best, not two of the same moment, and the dark one last");
    CHECK(bestFrames({}, {}, 3, 1).empty() && bestFrames({dark}, {4}, 3, 1).size() == 1, "works with nothing and with one");
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QGuiApplication app(argc, argv);
    if (argc < 3) return 2;
    app.setOrganizationName("360Editor-test");
    app.setApplicationName(QString("thumbnail-%1").arg(app.applicationPid()));
    const auto forget = qScopeGuard([] { QSettings().clear(); });
    scores();

    Session session;
    Project& project = session.project;
    ThumbnailMaker& maker = session.thumbnail;
    QQuickWindow window;
    window.resize(960, 540);  // the build server has no room for a window as large as the picture
    SphereView view(window.contentItem());
    view.setSize({960, 540});
    session.player.setView(&view);
    window.show();
    const QString still = QString::fromLocal8Bit(argv[1]), moving = QString::fromLocal8Bit(argv[2]);
    project.openAsVideo(QUrl::fromLocalFile(still));
    if (!QTest::qWaitFor([&] { return project.timelineReady() && session.player.settled(); }, 20000)) return std::printf("FAIL no clip\n"), 1;
    QTemporaryDir dir;

    // Opening it changes nothing, and shows what the video shows.
    maker.setActive(true);
    const auto drawn = [&](const char* what) {
        int count = 0;
        const auto link = QObject::connect(&maker, &ThumbnailMaker::pictureChanged, [&] { ++count; });
        (void)QTest::qWaitFor([&] { return count > 0; }, 20000);
        QTest::qWait(400);  // later ones, after quick changes
        QObject::disconnect(link);
        CHECK(count > 0 && maker.error().isEmpty() && !maker.picture().isNull(), "%s: %s", what, qPrintable(maker.error()));
        return maker.picture();
    };
    const QImage first = drawn("draws the first picture");
    CHECK(!project.dirty() || !project.state().thumbnail, "looking is not a change");
    CHECK(first.size() == ThumbnailMaker::kShown, "at the size for the window");
    const QImage window_ = window.grabWindow().convertToFormat(QImage::Format_RGB888).scaled(first.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    std::printf("against the preview: %.2f of 255\n", apart(first, window_));
    CHECK(apart(first, window_) < 3, "the same as the preview, the right way up: %.2f", apart(first, window_));

    // An angle of its own, which the video doesn't get and which stays while choosing a moment.
    CHECK(maker.canTurn() && !maker.turned(), "a 360 clip, not turned yet");
    const CameraPose video = view.pose();
    maker.turn(0.5, 0.2);
    const QImage aside = drawn("turns");
    CHECK(maker.turned() && apart(first, aside) > 5, "turns the picture");
    CHECK(view.pose() == video && project.keyCount() == 0, "but not the video");
    const CameraPose chosen = maker.now().pose;
    maker.setTime(project.timelineLength() * 0.6);
    CHECK(std::abs(maker.time() - project.timelineLength() * 0.6) < 0.05 && maker.now().pose == chosen, "another moment keeps the angle");
    maker.resetView();
    CHECK(!maker.turned() && maker.now().pose == tidyPose(project.camera()(maker.now().time)), "and back to the video's own");
    drawn("goes back");

    // The framing for 16:9 is part of what the video shows, and the one for phones is not.
    project.setSetting("frame.16:9.pan", 40);
    project.setSetting("frame.9:16.pan", -70);
    maker.resetView();
    const CameraPose framed_ = framed(project.camera()(maker.now().time), {.pan = 40});
    CHECK(maker.now().pose == tidyPose(framed_), "follows the framing for 16:9");
    CHECK(apart(drawn("draws the framing"), first) > 5, "and shows it");
    project.setSetting("frame.16:9.pan", 0);
    project.setSetting("frame.9:16.pan", 0);
    maker.resetView();
    drawn("without it again");

    // Words, effects and stronger colours each show.
    const QImage plain = maker.picture();
    maker.addWords();
    CHECK(maker.words().size() == 1 && maker.chosen() == 0, "adds words");
    maker.setWords(0, {{"text", "ALPS"}, {"x", 0.5}, {"y", 0.5}, {"align", 0}, {"size", 30}, {"color", QColor("#ff0000")}, {"back", 3}});
    const QImage worded = drawn("draws words");
    const QRect box = QRectF(maker.words()[0].toMap()["box"].toRectF().x() * worded.width(), maker.words()[0].toMap()["box"].toRectF().y() * worded.height(),
                             maker.words()[0].toMap()["box"].toRectF().width() * worded.width(), maker.words()[0].toMap()["box"].toRectF().height() * worded.height()).toRect();
    int red = 0, black = 0, outside = 0;
    for (int y = 0; y < worded.height(); y += 2)
        for (int x = 0; x < worded.width(); x += 2) {
            const QColor c = worded.pixelColor(x, y);
            const bool in = box.contains(x, y);
            red += in && c.red() > 240 && c.green() < 15 && c.blue() < 15;
            black += in && c.lightness() < 8;
            outside += !in && apart(worded.copy(x, y, 1, 1), plain.copy(x, y, 1, 1)) > 3;
        }
    CHECK(red > 2000 && black > 1000 && outside == 0, "clean red letters with a black outline, inside their box: %d %d %d", red, black, outside);
    maker.setEffect("vignette", 0.8);
    maker.setPop(1);
    const QImage strong = drawn("draws effects");
    CHECK(looksOf(strong.copy(0, 0, 200, 720)).contrast >= 0 && strong.pixelColor(4, 4).lightness() < worded.pixelColor(4, 4).lightness() - 20, "darker corners");
    maker.setEffect("vignette", 0);
    const QImage popped = drawn("draws strong colours");
    CHECK(looksOf(popped).colourful > looksOf(worded).colourful * 1.1, "stronger colours");
    CHECK(!project.here().settings.contains("effect.vignette"), "none of it touches the video");

    // Undo, and the project file.
    const Thumbnail before = maker.now();
    maker.removeWords(0);
    project.undo();
    CHECK(maker.now() == before, "undo brings the words back");
    const QString file = dir.filePath("With thumbnail.360project");
    CHECK(project.saveAs(QUrl::fromLocalFile(file)), "saves");
    QString error;
    const auto loaded = loadProject(file, error);
    CHECK(loaded && loaded->thumbnail && *loaded->thumbnail == before, "the project keeps the thumbnail");

    // Styles bring looks and keep the words.
    maker.useStyle(1);
    CHECK(maker.words().size() == 2 && maker.words()[0].toMap()["text"] == "ALPS", "a style keeps the person's words");
    maker.saveStyle("Mine");
    maker.saveStyle("mine");
    const auto styles = maker.styles();
    CHECK(styles.size() == 4 && styles[3].toMap()["own"].toBool(), "one of the same name is replaced: %d", int(styles.size()));
    const Thumbnail mine = maker.now();
    maker.useStyle(2);
    maker.useStyle(3);
    CHECK(maker.now().effects == mine.effects && maker.now().pop == mine.pop && maker.now().words == mine.words, "and brings everything back");
    maker.removeStyle(0);
    maker.removeStyle(3);
    CHECK(maker.styles().size() == 3, "own styles can go, ours can't");

    // The file.
    for (const char* name : {"out é.jpg", "out.png", "no ending"}) {
        const QImage shown = drawn("before saving");
        const QUrl to = QUrl::fromLocalFile(dir.filePath(QString::fromUtf8(name)));
        maker.save(to);
        CHECK(maker.saving(), "says that it saves");
        CHECK(QTest::qWaitFor([&] { return !maker.saving(); }, 60000) && maker.saveProblem().isEmpty(), "saves %s: %s", name, qPrintable(maker.saveProblem()));
        const QString path = maker.saved().toLocalFile();
        const QImage result(path);
        const double off = apart(shown, result.convertToFormat(QImage::Format_RGB888).scaled(shown.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        std::printf("%s: %d x %d, %.1f MB, %.2f of 255 from what was shown\n", qPrintable(path.section('/', -1)), result.width(), result.height(), double(QFileInfo(path).size()) / 1e6, off);
        CHECK(result.size() == QSize(3840, 2160) && QFileInfo(path).size() < 50'000'000 && off < 4, "%s", name);
        maker.setPop(maker.pop() > 0.5 ? 0.4 : 0.6);  // something to draw for the next round
        CHECK(maker.saved().isEmpty(), "a change makes the file old");
    }
    maker.save(QUrl::fromLocalFile(dir.filePath("no such folder/a.jpg")));
    CHECK(QTest::qWaitFor([&] { return !maker.saving(); }, 60000) && !maker.saveProblem().isEmpty() && maker.saved().isEmpty(), "says why it can't");

    // Suggestions.
    CHECK(QTest::qWaitFor([&] { return maker.searched() == 1; }, 60000) && !maker.suggestions().isEmpty(), "suggests moments");
    for (const auto& s : maker.suggestions()) {
        const double t = s.toMap()["time"].toDouble();
        CHECK(t >= 0 && t <= project.timelineLength() && !s.toMap()["picture"].value<QImage>().isNull(), "inside the video: %f", t);
    }

    // Several sections: a thumbnail stays with its picture, and falls back when that is gone.
    project.importClips({QUrl::fromLocalFile(moving)});
    (void)QTest::qWaitFor([&] { return project.mediaCount() == 2 && project.facts(moving).usable(); }, 20000);
    project.addToTimeline(1);
    (void)QTest::qWaitFor([&] { return project.sectionCount() == 2 && project.timelineReady(); }, 20000);
    project.backToTimeline();
    maker.setTime(project.timelineLength() - 0.5);
    CHECK(maker.now().clip == project.state().sections[1].clip, "a moment of the second section");
    const double at = maker.now().time;
    drawn("draws the other clip");
    project.moveSection(1, 0);
    CHECK(maker.now().time == at && maker.time() < project.endOfSection(0), "moves with its section");
    const auto words = maker.now().words;
    project.removeSection(0);
    CHECK(project.sectionCount() == 1 && maker.now().clip == project.state().sections[0].clip, "takes another picture when its own is gone");
    drawn("draws after that");
    maker.setActive(false);
    maker.setActive(true);
    CHECK(maker.now().words == words, "and keeps the words when opened again");
    drawn("draws when opened again");
    maker.setActive(false);

    std::printf(failures ? "FAILED\n" : "ok\n");
    return failures ? 1 : 0;
}
