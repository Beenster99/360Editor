// The tracks as the window shows them, used with the mouse: names, hide, lock, add, remove, order, and dragging things between
// them. Needs a display. With E360_SHOTS set to a folder, it leaves pictures of the steps there.
#include "app/Help.h"
#include "app/Session.h"
#include "Hands.h"
#include "Wav.h"

#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>

using namespace e360;

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QGuiApplication app(argc, argv);
    if (argc < 3) return 2;
    before = qInstallMessageHandler(listen);
    app.setOrganizationName("360Editor-test");
    app.setApplicationName(QString("rows-%1").arg(app.applicationPid()));
    const auto forget = qScopeGuard([] { QSettings().clear(); });
    QQuickStyle::setStyle("Basic");
    qmlRegisterType<SphereView>("E360", 1, 0, "SphereView");
    Session session;
    Player& player = session.player;
    Project& project = session.project;
    Help pages;
    QQmlApplicationEngine engine;
    session.give(engine.rootContext());
    engine.rootContext()->setContextProperty("help", &pages);
    engine.rootContext()->setContextProperty("appVersion", "test");
    engine.load(QUrl("qrc:/ui/Main.qml"));
    if (engine.rootObjects().isEmpty()) return 1;
    window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    window->requestActivate();
    if (!QTest::qWaitForWindowExposed(window)) return 2;
    QTest::qWaitForWindowActive(window, 3000);
    // As large as the window of the build server.
    const QStringList size = qEnvironmentVariable("E360_SIZE", "1028x749").split('x');
    window->resize(size[0].toInt(), size[1].toInt());

    QTemporaryDir dir;
    const QString one = QString::fromLocal8Bit(argv[1]), two = QString::fromLocal8Bit(argv[2]), leaf = dir.filePath("leaf.png"), tune = dir.filePath("tune.wav");
    QImage photo(1280, 720, QImage::Format_RGB888);
    {
        QPainter p(&photo);
        QLinearGradient sky(0, 0, 0, 720);
        sky.setColorAt(0, QColor(90, 150, 210)), sky.setColorAt(0.6, QColor(230, 200, 150)), sky.setColorAt(0.61, QColor(50, 110, 60)), sky.setColorAt(1, QColor(20, 60, 30));
        p.fillRect(photo.rect(), sky);
    }
    check(photo.save(leaf), "makes a photo");
    writeWav(tune.toStdU16String(), 48000 * 3, [](int64_t i) { return int16_t(i % 100 * 100); });

    const auto idle = [&] { check(QTest::qWaitFor([&] { return !player.loading() && player.settled(); }, 15000), "settles"); QTest::qWait(150); };
    const auto shot = [&](const QString& name) {
        const QString to = qEnvironmentVariable("E360_SHOTS");
        if (!to.isEmpty()) QTest::qWait(700), window->grabWindow().save(to + "/" + name + ".png");
    };
    const auto box = [](QQuickItem* i) { return i->mapRectToScene({0, 0, i->width(), i->height()}); };
    const auto named = [&] { QStringList out; for (const auto& t : project.tracks()) out << t.toMap()["name"].toString(); return out.join(", "); };
    const auto trackAt = [&](int section) { return project.sections().value(section).toMap()["track"].toInt(); };
    const auto idOf = [&](const QString& name) { for (const auto& t : project.tracks()) if (t.toMap()["name"] == name) return t.toMap()["id"].toInt(); return 0; };
    const auto rowOf = [&](const QString& track) { return box(need("Hide " + track)); };  // its button to hide, for its height

    project.importClips({QUrl::fromLocalFile(one)});
    idle();
    project.importClips({QUrl::fromLocalFile(two), QUrl::fromLocalFile(leaf), QUrl::fromLocalFile(tune)});
    check(QTest::qWaitFor([&] { return project.mediaCount() == 3 && project.media()[1].toMap()["length"].toDouble() > 0 && !project.media()[2].toMap()["picture"].toString().isEmpty(); }, 15000), "imports");
    // Nothing is on the timeline yet. Its tracks are there all the same, and take what is dragged to them.
    check(project.sectionCount() == 0 && project.previewing() && find("Preview") && find("Text 1") && find("Video 1"), "an empty timeline shows its tracks");
    shot("0 empty");
    if (!find("Import")) click("Show the media base");
    const auto card = [&](const QString& name) { return middle(need(name)); };
    drag(card(QFileInfo(one).fileName()), QPoint(window->width() / 2, int(rowOf("Video 1").center().y())));
    idle();
    check(project.sectionCount() == 1 && !project.previewing(), QString("the first clip is dragged there: %1").arg(project.sectionCount()));
    if (find("Fold the media base away")) click("Fold the media base away");

    for (const QString name : {"Text 1", "Photo 1", "Video 1", "Audio 1"}) check(find(name) != nullptr, name + " has a heading");
    check(box(need("Text 1")).top() < box(need("Photo 1")).top() && box(need("Photo 1")).top() < box(need("Video 1")).top() && box(need("Video 1")).top() < box(need("Audio 1")).top(), "from the top down");
    shot("1 four tracks");

    // Looking at a clip: it lies in a strip of its own, above the tracks with the video.
    project.lookAt(1);
    idle();
    check(find("Preview") && find("Timeline") && box(need("Preview")).top() < box(need("Text 1")).top(), "a clip that is looked at lies above the tracks");
    check(box(need("Go to section 1")).center().y() > box(need("Timeline")).bottom(), "and the video so far on its track");
    shot("2 looking at a clip");
    project.backToTimeline();
    idle();

    // From the media base onto a track.
    if (!find("Import")) click("Show the media base");
    const QRectF first = box(need("Section 1"));
    QPoint to(int(first.left() + first.width() * 0.3), int(rowOf("Photo 1").center().y()));
    QTest::mousePress(window, Qt::LeftButton, {}, card("leaf.png"));
    for (int i = 1; i <= 6; ++i) QTest::mouseMove(window, card("leaf.png") + (to - card("leaf.png")) * i / 6, 15);
    shot("3 dragging a photo");
    QTest::mouseRelease(window, Qt::LeftButton, {}, to);
    idle();
    int photoAt = int(project.sectionCount()) - 1;
    check(trackAt(photoAt) == kPhotoTrack && project.mainCount() + 1 == project.sectionCount(), "a photo dragged to its track lies there");
    const double whole = project.timelineLength();
    check(std::abs(project.sections()[photoAt].toMap()["start"].toDouble() - 0.3 * project.sections()[0].toMap()["end"].toDouble()) < 0.15, QString("where it was let go: %1").arg(project.sections()[photoAt].toMap()["start"].toDouble()));

    // A new track for video, from the button, and a clip dragged up to it.
    click("Add track");
    click("Video track");
    check(named() == "Text 1, Photo 1, Video 2, Video 1, Audio 1", "a new track: " + named());
    QTest::qWait(200);
    to = QPoint(int(box(need("Section 1")).left() + box(need("Section 1")).width() * 0.4), int(rowOf("Video 2").center().y()));
    drag(card(QFileInfo(two).fileName()), to);
    idle();
    const auto onTwo = [&] { int n = 0; for (int i = 0; i < project.sectionCount(); ++i) n += trackAt(i) == idOf("Video 2"); return n; };
    check(onTwo() == 1, "a clip can be dragged there");
    if (find("Fold the media base away") && window->width() < 1100) click("Fold the media base away");
    project.addTitle();
    project.addMusic({QUrl::fromLocalFile(tune)});
    idle();
    shot("4 all kinds");

    // Clicking what is covered shows it, and says that it isn't in the video there.
    int over = -1;
    for (int i = 0; i < project.sectionCount(); ++i) if (trackAt(i) == idOf("Video 2")) over = i;
    const QString mark = QString("Section %1").arg(project.sections()[over].toMap()["number"].toInt());
    const QRectF top = box(need(mark)), below = box(need("Section 1"));
    check(top.bottom() < below.top(), "it lies above the main track");
    QTest::mouseClick(window, Qt::LeftButton, {}, QPoint(int(top.center().x()), int(below.center().y())));
    idle();
    check(project.covered() && project.sectionIndex() == 0, "a click on a covered clip goes to that clip");
    check(find("Drag to trim the end") && std::abs(box(need("Drag to trim the end")).center().y() - below.center().y()) < 3, "with its own ends to drag");
    shot("5 covered");
    click(mark);
    idle();
    check(project.sectionIndex() == over, "a click on the one above to that one");
    check(std::abs(box(need("Drag to trim the start")).center().y() - top.center().y()) < 3, "whose ends are on its track");
    // Its start can be trimmed; its end stays.
    const double ended = project.sections()[over].toMap()["end"].toDouble(), began = project.sections()[over].toMap()["start"].toDouble();
    drag(middle(need("Drag to trim the start")), middle(need("Drag to trim the start")) + QPoint(20, 0));
    idle();
    check(std::abs(project.sections()[over].toMap()["end"].toDouble() - ended) < 0.02 && project.sections()[over].toMap()["start"].toDouble() > began + 0.02, "trimming the start leaves the end");

    // Hide and lock.
    click("Hide Video 2");
    check(find("Show Video 2") != nullptr, "the eye hides a track");
    click("Show Video 2");
    click("Lock Video 1");
    const ProjectState locked = project.state();
    QTest::mouseClick(window, Qt::LeftButton, {}, QPoint(int(below.left() + 30), int(box(need("Section 1")).top() + 6)));
    idle();
    check(!find("Drag to trim the end"), "on a locked track there is nothing to trim");
    click("Cut this section in two at the playhead");
    check(project.state() == locked && find("Video 1 is locked. Click its lock to change what is on it"), "it can't be cut, and the window says why");
    shot("6 locked");
    click("Unlock Video 1");

    // Order, by dragging the heading and from its menu.
    drag(middle(need("Photo 1")), QPoint(middle(need("Photo 1")).x(), int(rowOf("Video 1").center().y())));
    check(named() == "Text 1, Video 2, Photo 1, Video 1, Audio 1", "a heading dragged down: " + named());
    rightClick("Photo 1");
    shot("7 track menu");
    click("Move up");
    check(named() == "Text 1, Photo 1, Video 2, Video 1, Audio 1", "moved up from its menu: " + named());

    // A title goes to another text track by dragging it down onto it.
    click("Add track");
    click("Text track");
    QTest::qWait(200);
    const int from = project.titles()[0].toMap()["track"].toInt(), other = idOf("Text 2");
    check(other && other != from, "a second text track");
    project.selectTitle(-1);
    project.selectTitle(0);  // brings it into sight
    QTest::qWait(200);
    drag(middle(need("Title 1")), QPoint(middle(need("Title 1")).x(), int(rowOf("Text 2").center().y())));
    check(project.titles()[0].toMap()["track"].toInt() == other, "a title can be dragged to it");
    project.goToSection(0, 0.2);
    idle();
    // And a clip down to the main track.
    const int count = project.mainCount();
    drag(middle(need(mark)), QPoint(int(box(need("Section 1")).right() - 6), int(box(need("Section 1")).center().y())));
    idle();
    check(onTwo() == 0 && project.mainCount() == count + 1, "a clip can be dragged down to the main track");
    project.undo();
    idle();

    rightClick("Video 2");
    click("Remove this track and what is on it");
    idle();
    check(!find("Video 2") && onTwo() == 0, "a track can be removed");
    rightClick("Video 1");
    check(!need("The main track always stays")->isEnabled(), "but not the main one");
    QTest::keyClick(window, Qt::Key_Escape);
    QTest::qWait(300);
    check(whole > 0 && complaints.isEmpty(), "no complaints from the window: " + complaints.join("\n"));

    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
