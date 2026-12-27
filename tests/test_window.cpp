// Uses the real window the way a person does: with the mouse on what is on screen, and the few usual keys.
#include "app/Help.h"
#include "app/Player.h"
#include "color/Colors.h"
#include "export/Exporter.h"
#include "project/Project.h"
#include "render/SphereView.h"
#include "track/Tracker.h"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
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

static QStringList complaints;
static QtMessageHandler before;
static void listen(QtMsgType type, const QMessageLogContext& context, const QString& text) {
    if (type != QtDebugMsg && text.contains("qrc:/ui")) complaints << text;
    before(type, context, text);
}

static QQuickWindow* window;

// The first item in sight whose words or tooltip are these.
static QQuickItem* find(QQuickItem* in, const QString& words) {
    if (!in->isVisible()) return nullptr;
    if (in->property("text").toString() == words || in->property("tip").toString() == words || in->property("label").toString() == words)
        return in;
    for (auto* child : in->childItems())
        if (auto* found = find(child, words)) return found;
    return nullptr;
}
static QQuickItem* find(const QString& words) { return find(window->contentItem()->parentItem() ? window->contentItem()->parentItem() : window->contentItem(), words); }
static QPoint middle(QQuickItem* item) { return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint(); }

static void click(const QString& words) {
    QQuickItem* item = nullptr;
    check(QTest::qWaitFor([&] { return (item = find(words)) != nullptr; }, 3000), "\"" + words + "\" is on screen");
    if (!item) return;
    check(item->isEnabled(), "\"" + words + "\" can be used");
    QTest::mouseMove(window, middle(item));
    QTest::mouseClick(window, Qt::LeftButton, {}, middle(item));
    QTest::qWait(60);
}
static void drag(QPoint from, QPoint to) {
    QTest::mousePress(window, Qt::LeftButton, {}, from);
    for (int i = 1; i <= 5; ++i) QTest::mouseMove(window, from + (to - from) * i / 5, 15);
    QTest::mouseRelease(window, Qt::LeftButton, {}, to);
    QTest::qWait(60);
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc < 2) return 2;
    before = qInstallMessageHandler(listen);
    QQuickStyle::setStyle("Basic");
    qmlRegisterType<SphereView>("E360", 1, 0, "SphereView");
    Player player;
    Project project(&player);
    Exporter exporter(&player);
    Tracker tracker(&player, &project);
    Colors colors(&player, &project);
    Help pages;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("player", &player);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("exporter", &exporter);
    engine.rootContext()->setContextProperty("tracker", &tracker);
    engine.rootContext()->setContextProperty("colors", &colors);
    engine.rootContext()->setContextProperty("help", &pages);
    engine.rootContext()->setContextProperty("appVersion", "test");
    engine.load(QUrl("qrc:/ui/Main.qml"));
    if (engine.rootObjects().isEmpty()) return 1;
    window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    window->requestActivate();
    if (!QTest::qWaitForWindowExposed(window)) return 2;
    QTest::qWaitForWindowActive(window, 3000);
    check(find("Open a clip") != nullptr, "an empty window offers to open a clip");

    project.open(QUrl::fromLocalFile(argv[1]));
    check(QTest::qWaitFor([&] { return player.loaded() && !player.loading() && player.view()->shown(); }, 20000), "clip opens: " + player.error());
    if (!player.loaded()) return 1;
    QTest::qWait(300);

    // Settings, one tab at a time.
    for (const auto& [tab, content] : {std::pair{"Track", "Pick a subject"}, {"Steady", "Remove shake"}, {"Colour", "Vivid"}, {"Clip", "Line up close objects"}, {"View", "Tiny planet"}}) {
        click(tab);
        check(find(content) != nullptr, QString("the %1 tab shows \"%2\"").arg(tab, content));
    }
    check(!find("Remove shake"), "only one tab shows");

    // Keyframes, from the button and from the menu.
    click("Add keyframe");
    check(project.keyCount() == 1, "the button adds a keyframe");
    click("Remove keyframe");
    check(project.keyCount() == 0, "the button removes it");
    click("Edit");
    click("Add keyframe");
    check(project.keyCount() == 1, "the menu adds a keyframe");
    QTest::qWait(200);
    click("Undo");
    check(project.keyCount() == 0, "the undo button");

    // The timeline: click to go somewhere, drag a handle to trim.
    QQuickItem* startHandle = find("Drag to trim the start");
    QQuickItem* endHandle = find("Drag to trim the end");
    check(startHandle && endHandle, "trim handles are on screen");
    if (!startHandle || !endHandle) return 1;
    const double left = startHandle->mapToScene({0, 0}).x(), right = endHandle->mapToScene({endHandle->width(), 0}).x();
    const int row = middle(startHandle).y(), ruler = row - 40;
    const auto xOf = [&](double t) { return int(std::lround(left + (right - left) * t / player.duration())); };
    QTest::mouseClick(window, Qt::LeftButton, {}, {xOf(2), ruler});
    check(QTest::qWaitFor([&] { return std::abs(player.position() - 2) < 0.05; }, 3000), QString("a click on the ruler goes to 2 s, not %1").arg(player.position()));
    drag({xOf(player.duration()) - 5, row}, {xOf(2.5) - 5, row});
    check(std::abs(project.trimEnd() - 2.5) < 0.05, QString("dragging the end handle trims to 2.5 s, not %1").arg(project.trimEnd()));
    QTest::mouseClick(window, Qt::LeftButton, {}, {xOf(1), ruler});
    QTest::qWaitFor([&] { return std::abs(player.position() - 1) < 0.05; }, 3000);
    click("Start here");
    check(std::abs(project.trimStart() - 1) < 0.05, QString("Start here trims to 1 s, not %1").arg(project.trimStart()));
    click("Clear trim");
    check(!project.trimmed(), "Clear trim");

    // Zooming in keeps the playhead where the person can see it.
    click("Show the timeline in more detail");
    check(startHandle->mapToScene({0, 0}).x() < left - 20, "zooming in stretches the timeline");
    click("Fit the whole clip");
    check(std::abs(startHandle->mapToScene({0, 0}).x() - left) < 1, "Fit shows all of it again");

    // Only the usual keys do something. A stray letter must never change the edit.
    window->requestActivate();
    for (auto key : {Qt::Key_K, Qt::Key_I, Qt::Key_O, Qt::Key_T, Qt::Key_R, Qt::Key_Comma, Qt::Key_Period}) QTest::keyClick(window, key);
    QTest::qWait(60);
    check(project.keyCount() == 0 && !project.trimmed() && !tracker.picking(), "single letters do nothing");
    QTest::keyClick(window, Qt::Key_Space);
    check(player.playing(), "Space plays");
    QTest::keyClick(window, Qt::Key_Space);
    check(!player.playing(), "Space pauses");
    QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
    QTest::qWait(60);
    check(project.trimmed(), "Ctrl+Z brings the trim back");
    click("Play");
    check(player.playing(), "the play button");
    click("Pause");

    // Everything fits at the smallest size, with the longest set of tools.
    click("Add keyframe");
    window->resize(window->minimumSize());
    QTest::qWait(300);
    for (const char* words : {"Export", "Clear trim", "Remove keyframe", "Next keyframe", "Fit the whole clip", "Clip"}) {
        QQuickItem* item = find(words);
        check(item != nullptr, QString("\"%1\" is still there in a small window").arg(words));
        if (!item) continue;
        const QRectF box = item->mapRectToScene({0, 0, item->width(), item->height()});
        check(QRectF(0, 0, window->width(), window->height()).contains(box),
              QString("\"%1\" fits in a small window: %2 to %3 of %4").arg(words).arg(box.left()).arg(box.right()).arg(window->width()));
    }

    // Nothing under the picture lies on top of anything else.
    const auto box = [](QQuickItem* i) { return i ? i->mapRectToScene({0, 0, i->width(), i->height()}) : QRectF(); };
    const QRectF last = box(find("Go to the end")), next = box(find("16:9 wide"));
    check(!last.isEmpty() && !next.isEmpty() && last.right() <= next.left(),
          QString("the last play button ends at %1, before the picture shape at %2").arg(last.right()).arg(next.left()));

    // An ordinary view must come back after an unreadable file.
    project.open(QUrl::fromLocalFile("/nonexistent.mp4"));
    QTest::qWaitFor([&] { return !player.loading(); }, 10000);
    check(find("Open a clip") != nullptr, "after a file that won't open, the window offers to open another");

    check(complaints.isEmpty(), "the window's own files complain:\n" + complaints.join('\n'));
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
