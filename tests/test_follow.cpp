// The whole of tracking as the person uses it: click in the preview, watch, stop, pick again, undo, export's camera.
#include "track/Tracker.h"

#include <QFile>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QTest>
#include <cmath>
#include <cstdio>

using namespace e360;

static int failures = 0;
static void check(bool ok, const QString& what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", qPrintable(what));
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc < 5) {
        std::printf("usage: test_follow any any <subject clip> <model folder>\n");
        return 2;
    }
    std::vector<std::pair<double, Direction>> truth;
    QFile file(QString(argv[3]) + ".txt");
    check(file.open(QIODevice::ReadOnly), "truth");
    for (const QByteArray& line : file.readAll().split('\n'))
        if (const auto v = line.split(' '); v.size() == 5)
            truth.push_back({v[0].toDouble(), {v[1].toDouble(), v[2].toDouble(), v[3].toDouble()}});
    if (truth.empty()) return 1;

    QQuickWindow window;
    window.resize(800, 450);
    auto* view = new SphereView(window.contentItem());
    view->setSize({800, 450});
    window.show();
    check(QTest::qWaitForWindowExposed(&window), "window");
    Player player;
    player.setView(view);
    Project project(&player);
    Tracker tracker(&player, &project);
    tracker.setModelFolder(argv[4]);
    tracker.useProcessor(true);
    project.openAsVideo(QUrl::fromLocalFile(argv[3]));
    check(QTest::qWaitFor([&] { return tracker.ready() && view->shown(); }, 20000), "clip opens");
    if (!tracker.ready()) return 1;

    // Where the ball is in the preview. Found by asking the view about every point, so it also tests directionAt.
    const auto place = [&](size_t i) {
        QPointF best;
        double least = 9;
        for (int y = 5; y < 450; y += 10)
            for (int x = 5; x < 800; x += 10)
                if (const auto d = view->directionAt(x, y); d && angleBetween(*d, truth[i].second) < least) {
                    least = angleBetween(*d, truth[i].second);
                    best = {double(x), double(y)};
                }
        check(least < 0.03, "the ball is in view");
        return best;
    };
    const auto offCentre = [&](size_t i) { return angleBetween(*view->directionAt(400, 225), truth[i].second) * 180 / M_PI; };
    const auto finished = [&](int ms) { return QTest::qWaitFor([&] { return !tracker.running(); }, ms); };
    view->setYaw(30);

    tracker.pick(400, 225, 400, 225);
    check(!tracker.running(), "a click does nothing unless picking");
    tracker.setPicking(true);
    check(tracker.picking(), "picking");
    const QPointF at = place(0);
    tracker.pick(at.x(), at.y(), at.x(), at.y());
    check(tracker.running() && !tracker.picking(), "starts");
    int updates = 0;
    double last = 0;
    QObject::connect(&tracker, &Tracker::progressChanged, [&] { ++updates; last = std::max(last, player.position()); });
    check(QTest::qWaitFor([&] { return tracker.progress() > 0.3; }, 60000), "makes progress");
    check(!project.following(), "the project changes only at the end");
    check(offCentre(size_t(std::lround(player.position() * 12))) < 3, "the preview keeps up with the ball");
    tracker.stop();
    check(finished(20000), "stops");
    check(project.following() && !tracker.failed() && updates > 3 && last > 1, "keeps what it has");
    const double stopped = project.followEnd();
    check(stopped > 1 && stopped < 2.5, QString("stopped at %1").arg(stopped));

    // A second go from later on carries the path further, and is one undo.
    player.seek(truth[12].first);
    check(QTest::qWaitFor([&] { return view->shown() && std::abs(view->shown()->frames.time - truth[12].first) < 0.01; }, 5000), "seek");
    QTest::qWait(100);
    check(offCentre(12) < 2, QString("the view follows: %1").arg(offCentre(12)));
    project.setTrimEnd(1.85);
    tracker.setPicking(true);
    const QPointF b = place(12);
    tracker.pick(b.x() - 55, b.y() - 55, b.x() + 55, b.y() + 55);  // a box this time
    check(finished(60000), "finishes");
    const auto path = project.here().follow->path;
    check(std::abs(project.followStart()) < 0.01 && std::abs(path->end - truth[21].first) < 0.05, "corrects from there on, to the trim");
    double worst = 0;
    for (const auto& p : path->points)
        worst = std::max(worst, angleBetween(p.direction, truth[size_t(std::lround(p.time * 12))].second) * 180 / M_PI);
    std::printf("%zu sightings, %.2f degrees off at worst\n", path->points.size(), worst);
    check(path->points.size() >= 20 && worst < 1.5, "the path is right");
    project.undo();
    check(project.following() && project.followEnd() == stopped, "undo goes back to the first path");

    // Someone who speaks is followed for voice tracking. The view's own subject stays as it was.
    std::shared_ptr<const SubjectPath> person;
    int whose = 0;
    QObject::connect(&tracker, &Tracker::trackedPerson, [&](int who, std::shared_ptr<const SubjectPath> p) { whose = who, person = std::move(p); });
    player.seek(truth[12].first);
    check(QTest::qWaitFor([&] { return view->shown() && std::abs(view->shown()->frames.time - truth[12].first) < 0.01; }, 5000), "seek for a person");
    QTest::qWait(100);
    tracker.setPicking(true);
    tracker.pickFor(2);
    check(tracker.picking() && tracker.person() == 2, "picking for person 2");
    const QPointF c = place(12);
    tracker.pick(c.x(), c.y(), c.x(), c.y());
    check(finished(60000) && whose == 2 && person && person->points.size() > 5, "person 2 is followed");
    check(person && angleBetween(person->points.back().direction, truth[size_t(std::lround(person->points.back().time * 12))].second) * 180 / M_PI < 1.5, "to the right place");
    check(project.followEnd() == stopped, "and the view's subject is still the old one");
    tracker.setPicking(true);
    check(tracker.person() == 0, "the next pick is for the view again");
    tracker.setPicking(false);

    // Opening another clip ends tracking quietly.
    tracker.setPicking(true);
    tracker.pick(at.x(), at.y(), at.x(), at.y());
    project.openAsVideo(QUrl::fromLocalFile(argv[1]));
    check(finished(30000) && QTest::qWaitFor([&] { return player.loaded() && !player.loading(); }, 20000), "another clip");
    check(!project.following() && tracker.message().isEmpty(), "nothing is left of the old clip");
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
