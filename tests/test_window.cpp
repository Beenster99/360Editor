// Uses the real window the way a person does: with the mouse on what is on screen, and the few usual keys.
#include "app/Help.h"
#include "app/Session.h"
#include "Band.h"
#include "Hands.h"
#include "keys/KeyStore.h"
#include "Wav.h"

#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSet>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>
#include <cmath>

using namespace e360;

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);  // a crash must not swallow what was found before it
    QGuiApplication app(argc, argv);
    if (argc < 2) return 2;
    before = qInstallMessageHandler(listen);
    // Recent projects of its own, not those of the person whose computer this is.
    app.setOrganizationName("360Editor-test");
    app.setApplicationName(QString("window-%1").arg(app.applicationPid()));
    // Signed in to a channel, at an address where nobody answers.
    keepKey("youtube", R"({"id":"test","secret":"test","refresh":"test","channel":"Coast rides"})");
    const auto forget = qScopeGuard([] { forgetKey("youtube"); QSettings().clear(); });
    QQuickStyle::setStyle("Basic");
    qmlRegisterType<SphereView>("E360", 1, 0, "SphereView");
    Session session;
    session.youtube.setPlaces({QUrl("http://127.0.0.1:1/"), QUrl("http://127.0.0.1:1/"), QUrl("http://127.0.0.1:1/"), "http://127.0.0.1:1"});
    Player& player = session.player;
    Project& project = session.project;
    Tracker& tracker = session.tracker;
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
    check(find("Open clips or a project") && find("New project") && find("Drop your clips here"), "an empty window offers ways to begin");
    check(!find("Recent projects"), "no recent projects yet");

    // The help: contents, search, links between pages, and the ways into it from the window.
    {
        const auto all = pages.pages();
        QSet<QString> ids;
        for (const auto& p : all) ids << p.toMap()["id"].toString();
        const auto files = QDir(":/help").entryList({"*.md"}, QDir::Files);
        check(files.size() == all.size() && ids.size() == all.size(), "contents.txt names every page once");
        const auto goes = [&](const QString& where) {
            if (!ids.contains(where.section('#', 0, 0))) return false;
            const QString anchor = where.section('#', 1);
            const auto pieces = pages.pieces(where.section('#', 0, 0));
            return anchor.isEmpty() || std::any_of(pieces.begin(), pieces.end(), [&](const QVariant& i) { return i.toMap()["anchor"].toString() == anchor; });
        };
        static const QRegularExpression link(R"(\]\(([^)]+)\))");
        for (const auto& p : all) {
            const QString id = p.toMap()["id"].toString();
            check(!p.toMap()["title"].toString().isEmpty() && !p.toMap()["group"].toString().isEmpty(), id + " has a title and a group");
            for (const auto& i : pages.pieces(id)) {
                const QString text = i.toMap()["text"].toString(), picture = i.toMap()["picture"].toString();
                check(picture.isEmpty() || !QImage(picture.mid(3)).isNull(), id + " shows a picture that is there: " + picture);
                check(!text.contains("<!--") && !text.contains("!["), id + " has nothing that would show as code");
                for (auto m = link.globalMatch(text); m.hasNext();) {
                    const QString to = m.next().captured(1);
                    check(to.startsWith("http") || goes(to), id + " links to something that is there: " + to);
                }
            }
        }
        const auto first = [&](const QString& words) { return pages.search(words).value(0).toMap()["id"].toString(); };
        for (const auto& [words, page] : {std::pair{"slow motion", "15-speed"}, {"stitching", "10-join"}, {"stabilize", "05-stabilise"}, {"shortcuts", "22-keys"}, {"subtitle", "25-transcript"}, {"crossfade", "12-timeline"}, {"speedometer", "25-gps"}, {"wind noise", "14-sound"}, {"hashtags", "26-publish"}, {"narration", "27-ai"}, {"tutorial", "19-first-video"}})
            check(first(words) == page, QString("a search for \"%1\" finds %2 first, not %3").arg(words, page, first(words)));
        check(pages.search("disk full")[0].toMap()["anchor"].toString() == "when-an-export-fails", "a search finds the place in the page");
        check(pages.search("qwertyuiop").isEmpty() && pages.search(" ").isEmpty(), "and nothing where there is nothing");

        QQuickWindow* const editor = window;
        QQuickWindow* reader = nullptr;
        for (auto* w : app.topLevelWindows())
            if (w != editor && w->title() == "Help") reader = qobject_cast<QQuickWindow*>(w);
        check(reader != nullptr, "the help has a window");
        if (reader) {
            const auto shown = [&] { return reader->property("page").toString(); };
            click("Your first video, step by step");
            check(QTest::qWaitForWindowExposed(reader) && shown() == "19-first-video", "the empty window leads to the walkthrough");
            window = reader;
            click("The window, button by button");
            check(shown() == "20-window", "the contents open a page");
            click("Back");
            check(shown() == "19-first-video", "Back");
            click("Forward again");
            check(shown() == "20-window", "Forward");
            QMetaObject::invokeMethod(reader, "go", Q_ARG(QVariant, "06-export#when-an-export-fails"));
            QTest::qWait(300);
            QQuickItem* heading = nullptr;
            for (const auto& i : pages.pieces("06-export"))
                if (i.toMap()["anchor"].toString() == "when-an-export-fails") heading = find(i.toMap()["text"].toString());
            check(heading && heading->mapToScene({0, 0}).y() > 40 && heading->mapToScene({0, 0}).y() < reader->height() - 200, "a link goes to the heading it names");
            click("Search help");
            for (char c : std::string("slow motion")) QTest::keyClick(reader, c);
            QTest::qWait(100);
            check(!find("Looking around a 360 clip"), "typing leaves only what was found");
            QTest::keyClick(reader, Qt::Key_Return);
            check(shown() == "15-speed", "Enter opens the best one");
            QTest::keyClick(reader, Qt::Key_Escape);
            QTest::qWait(100);
            check(reader->isVisible() && find("Looking around a 360 clip"), "Escape clears the search first");
            QTest::keyClick(reader, Qt::Key_Escape);
            QTest::qWait(100);
            check(!reader->isVisible(), "and then closes the help");
            window = editor;
            window->requestActivate();
            QTest::qWaitForWindowActive(window, 3000);
        }
    }

    // A new project with settings of its own, saved before it has a clip.
    click("New project");
    need("Create project");
    QTest::qWait(300);
    click("Shape of the project");
    click("9:16 phone");
    click("Frame size of the project");
    click("1080p (1080 × 1920)");
    click("Create project");
    check(project.begun() && project.shape() == "9:16" && project.lines() == 1080, "makes a project with those settings");
    check(find("Import clips") != nullptr, "and asks for clips");
    QTemporaryDir folder;
    check(project.saveAs(QUrl::fromLocalFile(folder.filePath("Holiday.360project"))), "saves");
    QTest::qWait(300);
    click("Holiday");  // its name, at the top
    need("Project settings");
    QTest::qWait(300);
    click("Frame rate of the project");
    click("25 fps");
    click("Use these settings");
    check(project.fps() == 25 && project.lines() == 1080 && project.shape() == "9:16", "the name opens the settings, which change it");
    project.undo();
    QTest::qWait(300);
    click("File");
    check(need("Open recent")->isEnabled(), "the menu has recent projects");
    click("Project settings…");
    need("Use these settings");
    QTest::qWait(300);
    QTest::keyClick(window, Qt::Key_Escape);
    check(QTest::qWaitFor([] { return !find("Use these settings"); }, 3000), "Escape closes the settings the menu opened");
    QTest::qWait(300);

    project.openAsVideo(QUrl::fromLocalFile(argv[1]));
    check(QTest::qWaitFor([&] { return player.loaded() && !player.loading() && player.view()->shown(); }, 20000), "clip opens: " + player.error());
    if (!player.loaded()) return 1;
    QTest::qWait(300);

    // Settings, one tab at a time.
    check(find("Barrel roll") && find("Look where I'm going") && find("Blur while the view moves"), "the View tab, which shows first, has the ready-made moves");
    for (const auto& [tab, content] : {std::pair{"Track", "Pick a subject"}, {"Track", "Start voice tracking"}, {"Track", "Suggest moves"}, {"Steady", "Remove shake"}, {"Colour", "Vivid"}, {"Effects", "Vignette"}, {"Effects", "Take out picture noise"}, {"Effects", "Take out a shadow"}, {"Sound", "Mute"}, {"Sound", "Take out wind"}, {"Clip", "Line up close objects"}, {"View", "Tiny planet"}}) {
        clickRight(tab);
        check(find(content) != nullptr, QString("the %1 tab shows \"%2\"").arg(tab, content));
    }
    check(!find("Remove shake"), "only one tab shows");
    for (const auto& [tab, page] : {std::pair{"Colour", "11-colour"}, {"Clip", "15-speed"}, {"Track", "09-track"}}) {
        click(tab);
        click("Help with this");
        QQuickWindow* reader = nullptr;
        for (auto* w : app.topLevelWindows())
            if (w != window && w->title() == "Help") reader = qobject_cast<QQuickWindow*>(w);
        check(reader && reader->isVisible() && reader->property("page").toString() == page, QString("help with the %1 tab").arg(tab));
        if (reader) reader->close();
    }
    window->requestActivate();
    QTest::qWaitForWindowActive(window, 3000);

    // An effect goes on with a button, has a strength, and comes off again.
    clickRight("Effects");
    click("Vignette");
    check(player.view()->effects()[Effect::Vignette] == 0.5, "a button adds an effect to the picture");
    check(find("Strength") != nullptr, "with a slider for how strong it is");
    click("Film grain");
    click("Vignette");
    check(player.view()->effects()[Effect::Vignette] == 0 && player.view()->effects()[Effect::Grain] > 0, "only that one goes");
    click("Undo");
    check(player.view()->effects()[Effect::Vignette] == 0.5, "undo brings it back");
    reveal("Remove all effects");  // the timeline leaves the panel little room
    click("Remove all effects");
    check(!player.view()->effects().any() && !find("Strength"), "all can go at once");

    // A shadow: a button, then a box dragged in the picture.
    reveal("Take out a shadow");
    click("Take out a shadow");
    const auto inPicture = [&](double x, double y) { return player.view()->mapToScene({player.view()->width() * x, player.view()->height() * y}).toPoint(); };
    const double yawBefore = player.view()->yaw();
    QTest::mouseClick(window, Qt::LeftButton, {}, inPicture(0.5, 0.5));
    check(find("Drag a box round the whole shadow.") && find("Cancel"), "a click is not a box");
    drag(inPicture(0.4, 0.5), inPicture(0.6, 0.8));
    check(player.view()->shadow().any() && find("Mark it here too"), "a box marks the shadow");
    check(player.view()->yaw() == yawBefore, "and the view stays where it is");
    const ShadowBox marked = player.view()->shadow().box;
    check(marked.halfWidth > 0.05 && marked.halfHeight > 0.05 && marked.halfWidth < 1, "of about that size");
    reveal("Leave the shadow in");
    click("Leave the shadow in");
    check(!player.view()->shadow().any() && find("Take out a shadow"), "and it can stay after all");
    click("Undo");
    check(player.view()->shadow().any(), "undo brings the mark back");
    while (project.canUndo()) project.undo();
    click("View");

    // The transcript: choose words with the mouse, cut and correct them, and show them as captions.
    click("Sound");
    reveal("Open the transcript");
    click("Open the transcript");
    check(find("Mute") == nullptr && find(session.transcript.files()->ready() ? "Write down what is said" : "Download the speech reader") != nullptr, "the transcript takes the place of the tabs and says how to begin");
    project.setSetting("words.said", "40 70 One\n80 110 two\n120 150 three\n160 190 four.\n");
    QTest::qWait(100);
    QQuickItem* text = need("What is said");
    check(!need("Cut from the video")->isEnabled(), "nothing to cut before words are chosen");
    const auto placeOf = [&](int at) {
        QRectF r;
        QMetaObject::invokeMethod(text, "positionToRectangle", Q_RETURN_ARG(QRectF, r), Q_ARG(int, at));
        return text->mapToScene(r.center()).toPoint();
    };
    QTest::mouseClick(window, Qt::LeftButton, {}, placeOf(10));
    check(QTest::qWaitFor([&] { return session.transcript.current() == 2; }, 3000), "a click on a word goes there");
    drag(placeOf(4) + QPoint(1, 0), placeOf(13) - QPoint(1, 0));
    check(find("2 words, 0.7 s") != nullptr, "dragging chooses words");
    const double said = project.timelineLength();
    click("Cut from the video");
    check(QTest::qWaitFor([&] { return project.sectionCount() == 2 && !player.loading(); }, 5000) && std::abs(said - project.timelineLength() - 0.8) < 0.02, "the button cuts them");
    check(session.transcript.text() == "One four.", session.transcript.text());
    click("Undo");
    check(QTest::qWaitFor([&] { return project.sectionCount() == 1 && !player.loading(); }, 5000), "undo");
    QTest::mouseDClick(window, Qt::LeftButton, {}, placeOf(5));
    QTest::qWait(60);
    click("Correct…");
    for (char c : std::string("too")) QTest::keyClick(window, c);
    QTest::keyClick(window, Qt::Key_Return);
    check(session.transcript.text() == "One too three four.", "corrects a word: " + session.transcript.text());
    QTest::mouseDClick(window, Qt::LeftButton, {}, placeOf(5));
    QTest::qWait(60);
    QTest::keyClick(window, Qt::Key_Delete);
    check(QTest::qWaitFor([&] { return session.transcript.text() == "One three four." && !player.loading(); }, 5000), "Delete cuts: " + session.transcript.text());
    click("Captions");
    click("Show captions in the video");
    project.goTo(0.5);
    check(QTest::qWaitFor([&] { return player.view()->overlays().size() == 1; }, 3000), "a caption shows in the picture");
    click("Box");
    check(project.captions()["back"].toInt() == 2, "in a box");
    click("Transcript");
    click("Back to the settings of the clip");
    check(find("Mute") != nullptr, "back to the tabs");
    click("Add");
    click("Transcript and captions");
    check(QTest::qWaitFor([] { return find("What is said") != nullptr; }, 3000), "the menu opens it too");
    click("Back to the settings of the clip");
    while (project.canUndo()) project.undo();
    check(QTest::qWaitFor([&] { return project.sectionCount() == 1 && !player.loading(); }, 5000), "all undone");
    QTest::qWait(200);
    click("View");

    // Keyframes, from the button and from the menu.
    click("Add keyframe");
    check(project.keyCount() == 1, "the button adds a keyframe");
    click("Remove keyframe");
    check(project.keyCount() == 0, "the button removes it");
    click("Add");
    click("Keyframe");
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
    click("Cut everything before the playhead");
    check(std::abs(project.trimStart() - 1) < 0.05, QString("Start here trims to 1 s, not %1").arg(project.trimStart()));
    click("Use the whole clip again");
    check(!project.trimmed(), "Clear trim");

    // How the view travels between keyframes: the marker on a move, ready-made ways, and a curve pulled into shape.
    project.goTo(0.5);
    QTest::qWaitFor([&] { return std::abs(player.position() - 0.5) < 0.05; }, 3000);
    click("Add keyframe");
    project.goTo(2);
    QTest::qWaitFor([&] { return std::abs(player.position() - 2) < 0.05; }, 3000);
    player.view()->setYaw(90);
    check(project.keyCount() == 2 && project.moves().size() == 1, "two keyframes, one move");
    project.goTo(1);
    QTest::qWaitFor([&] { return std::abs(player.position() - 1) < 0.05; }, 3000);
    QTest::qWait(100);
    const double smoothYaw = player.view()->yaw();
    const auto move = [&] { return project.moves().value(0).toMap(); };
    click("Move from keyframe 1 to 2: Smooth");
    const QRectF room(0, 0, window->width(), window->height());
    QQuickItem* pull = need("Drag to change how the move starts");
    check(room.contains(middle(need("Play it"))) && room.contains(middle(need("Jump"))), "the ways to move fit in the window");
    click("Gentle start");
    check(move()["ease"].toInt() == int(Ease::EaseIn), "a ready-made way");
    check(player.view()->yaw() < smoothYaw - 1, "shows at once in the picture");
    pull = need("Drag to change how the move starts");
    const QPoint grip = middle(pull);
    drag(grip, grip - QPoint(0, 50));
    check(move()["ease"].toInt() == int(Ease::Curve) && move()["curve"].toList()[1].toDouble() > 0.3, "dragging a handle draws a curve");
    check((middle(need("Drag to change how the move starts")) - (grip - QPoint(0, 50))).manhattanLength() < 5, "the handle stays under the mouse");
    project.undo();
    check(move()["ease"].toInt() == int(Ease::EaseIn), "one drag is one undo");
    click("Overshoot");
    check(find("Goes a little too far and comes back.") != nullptr, "says what it does");
    click("Play it");
    check(player.playing(), "plays the move");
    player.pause();
    QTest::keyClick(window, Qt::Key_Escape);
    QTest::qWait(300);
    check(!find("Snap") && move()["ease"].toInt() == int(Ease::Curve), "Escape closes it and keeps the change");
    project.goTo(1);
    QTest::qWaitFor([&] { return std::abs(player.position() - 1) < 0.05; }, 3000);
    click("How the view moves to the next keyframe");
    check(find("Snap") != nullptr, "the button above the timeline opens it too");
    QTest::keyClick(window, Qt::Key_Escape);
    QTest::qWait(300);
    while (project.keyCount() > 0) project.undo();  // the steps before are needed further down

    // Zooming in keeps the playhead where the person can see it.
    click("Show the timeline in more detail");
    check(startHandle->mapToScene({0, 0}).x() < left - 20, "zooming in stretches the timeline");
    click("Fit the whole timeline");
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
    for (const char* words : {"Export", "Use the whole clip again", "Remove keyframe", "Next keyframe", "Fit the whole timeline", "Clip"}) {
        QQuickItem* item = find(words);
        check(item != nullptr, QString("\"%1\" is still there in a small window").arg(words));
        if (!item) continue;
        const QRectF box = item->mapRectToScene({0, 0, item->width(), item->height()});
        check(QRectF(0, 0, window->width(), window->height()).contains(box),
              QString("\"%1\" fits in a small window: %2 to %3 of %4").arg(words).arg(box.left()).arg(box.right()).arg(window->width()));
    }

    // Nothing under the picture lies on top of anything else.
    const auto box = [](QQuickItem* i) { return i ? i->mapRectToScene({0, 0, i->width(), i->height()}) : QRectF(); };
    const QRectF last = box(find("Go to the end")), next = box(find("Picture shape"));
    check(!last.isEmpty() && !next.isEmpty() && last.right() <= next.left(),
          QString("the last play button ends at %1, before the picture shape at %2").arg(last.right()).arg(next.left()));

    // Several clips: choose parts in the panel, put them on the timeline, arrange and cut them.
    if (argc > 2) {
        window->resize(1360, 820);
        while (project.canUndo()) project.undo();
        const QString other = QFileInfo(QString::fromLocal8Bit(argv[2])).fileName(), one = QFileInfo(QString::fromLocal8Bit(argv[1])).fileName();
        project.importClips({QUrl::fromLocalFile(argv[2])});
        const auto ready = [&] { return QTest::qWaitFor([&] { return project.mediaCount() == 2 && project.media()[1].toMap()["length"].toDouble() > 0 && !player.loading(); }, 10000); };
        check(ready(), "imports a clip");
        QTest::qWait(300);
        // On a small screen the window can't be that wide, and the clips begin folded away.
        const bool folded = !find("Import");
        if (folded) click("Show the media base");
        click(other);
        const auto shows = [&](const QString& name) { return QTest::qWaitFor([&] { return player.title() == name && !player.loading(); }, 5000) && (QTest::qWait(150), true); };
        check(shows(other) && project.previewing(), "a click on a clip shows it");
        check(!find("Cut this section in two at the playhead"), "no cutting while looking at a clip");
        // Mark a part with the handle, then add it with the button above the picture.
        QQuickItem* mark = need("Drag to trim the end");
        const double wide = mark->mapToScene({mark->width(), 0}).x() - need("Drag to trim the start")->mapToScene({0, 0}).x();
        const int before = middle(mark).x();
        drag(middle(mark), middle(mark) - QPoint(int(wide / 2), 0));
        check(std::abs(middle(mark).x() - (before - int(wide / 2))) < 4, "the end mark stays under the mouse");
        const double part = project.trimEnd();
        click("Add to timeline");
        check(project.sectionCount() == 2 && project.previewing(), "adds the marked part");
        check(find("Go to section 2") != nullptr, "the video so far shows under the clip");
        click("Back to timeline");
        check(shows(one) && project.sectionIndex() == 0, "back to the timeline");
        QTest::qWait(200);
        check(std::abs(project.timelineLength() - player.duration() - part) < 0.05, "both sections are on it");

        // Colours of all clips at once, from the menu and from the Colour tab.
        click("Tools");
        click("Even out colour across clips…");
        click("Match all clips");
        check(QTest::qWaitFor([&] { return !session.colors.evening(); }, 30000), "the clips are compared");
        check(find("The others follow this one") != nullptr && find("Remove all matches") != nullptr, "the list says which leads, and offers a way back");
        check(session.colors.clips()[1].toMap()["matchedTo"].toString() == one, "the other clip is matched");
        const QRectF even = box(need("Match again"));
        check(QRectF(0, 0, window->width(), window->height()).contains(even), "the list fits in the window");
        click("Remove all matches");
        click("Close");
        QTest::qWait(300);
        click("Colour");
        click("Even out all clips…");
        check(find("Match all clips") != nullptr, "the tab opens it too");
        QTest::keyClick(window, Qt::Key_Escape);
        QTest::qWait(300);
        for (int i = 0; i < 2; ++i) project.undo();

        // Highlights of all clips, from the menu and from below the list of clips.
        if (!folded) click("Fold the media base away");  // the button there has the same words
        click("Tools");
        click("Find highlights…");
        check(find("New scenery") && find("Look through all 2 clips"), "the menu opens it");
        click("Close");
        QTest::qWait(300);
        click("Show the media base");
        QTest::qWait(300);
        click("Find highlights…");
        check(QRectF(0, 0, window->width(), window->height()).contains(box(need("Find the best moments"))), "it fits in the window");
        if (argc > 4) {
            session.highlights.setModelFolder(std::filesystem::path(QString::fromLocal8Bit(argv[4]).toStdU16String()));
            session.highlights.useProcessor(true);
            session.highlights.set("each", 2.0);
            session.highlights.set("together", 60.0);
            click("Find the best moments");
            check(QTest::qWaitFor([&] { return !session.highlights.running(); }, 60000) && session.highlights.count() > 0, "finds something: " + session.highlights.message());
            const int all = session.highlights.count(), had = project.sectionCount();
            auto& viewer = session.momentViewer;
            check(QTest::qWaitFor([&] { return viewer.index() == 0 && !viewer.loading(); }, 5000) && !viewer.playing(), "the first one shows, and waits");
            check(viewer.view()->height() > window->height() * 0.5, "in a big picture");
            const auto wanted = session.highlights.moments();
            const int last = all - 1;
            const auto place = [&] { return viewer.view()->shown() ? viewer.view()->shown()->frames.time : -1.0; };
            check(QTest::qWaitFor([&] { return std::abs(place() - wanted[0].toMap()["start"].toDouble()) < 0.1; }, 5000), "at its start");
            const double was = player.position();
            const ProjectState before = project.state();
            click(QString("Highlight %1").arg(all));
            check(QTest::qWaitFor([&] { return viewer.index() == last && viewer.playing() && viewer.now() > 0.3; }, 10000), "a click plays another");
            const double from = wanted[last].toMap()["start"].toDouble(), to = wanted[last].toMap()["end"].toDouble();
            check(place() >= from - 0.1 && place() < to, "its own part of the clip");
            check(QTest::qWaitFor([&] { return !viewer.playing(); }, 30000) && place() > to - 0.3 && place() < to + 0.05, QString("it stops at its end, %1 of %2").arg(place()).arg(to));
            click("Play this highlight");
            check(QTest::qWaitFor([&] { return viewer.playing() && viewer.now() < viewer.length() / 2; }, 3000), "and starts again");
            click("Pause this highlight");
            check(!viewer.playing() && project.state() == before && player.position() == was, "the project stays as it was");
            check(session.highlights.chosen() == 0 && !need("Put them on the timeline")->isEnabled(), "watching is not choosing");
            click("Add this one to the timeline");
            check(session.highlights.chosen() == 1 && session.highlights.moments()[last].toMap()["on"].toBool(), "a tick chooses it");
            QTest::keyClick(window, Qt::Key_Return);
            check(session.highlights.chosen() == 0, "Enter does so too");
            QTest::keyClick(window, Qt::Key_Return);
            if (all > 1) {
                QTest::keyClick(window, Qt::Key_Up);
                check(viewer.index() == last - 1, "the arrows go through them");
            }
            if (!qEnvironmentVariable("E360_SHOT").isEmpty()) QTest::qWait(1500), window->grabWindow().save(qEnvironmentVariable("E360_SHOT"));
            click("What counts");
            check(find("New scenery") && !find("Highlight 1"), "what counts is a page of its own");
            click(QString("Highlights (%1)").arg(all));
            click("Put them on the timeline");
            check(QTest::qWaitFor([&] { return !player.loading(); }, 5000) && !project.previewing() && project.sectionCount() == had + 1, "only the chosen one is added");
            check(std::abs(project.state().sections.back().trimStart - from) < 0.05, "at the end of the timeline");
            check(viewer.index() == -1 && !viewer.playing(), "the viewer lets go");
            project.undo();
            QTest::qWaitFor([&] { return !player.loading(); }, 5000);
            click("Find highlights…");
            QTest::qWaitFor([&] { return viewer.index() == 0 && !viewer.loading(); }, 5000);
            click("Open in its clip");
            check(QTest::qWaitFor([&] { return project.previewing() && !player.loading(); }, 5000) && project.trimEnd() - project.trimStart() > 0.5, "shows it in its clip");
            QTest::qWait(300);
            check(find("Highlights") != nullptr, "with a row for the highlights");
            click("Find highlights…");
            click("Tick all");
            click("Put them on the timeline");
            check(QTest::qWaitFor([&] { return !player.loading(); }, 5000) && !project.previewing() && project.sectionCount() == had + all, "they go on the timeline, each as its own section");
            for (int i = 1; i < all; ++i) check(std::abs(project.startOfSection(had + i) - project.startOfSection(had + i - 1) - (project.endOfSection(had + i - 1) - project.state().sections[size_t(had + i - 1)].trimStart)) < 0.01, "one right after the other");
            project.undo();  // the sections
            QTest::qWaitFor([&] { return !player.loading(); }, 5000);
            project.undo();  // the marks
            QTest::qWaitFor([&] { return !player.loading(); }, 5000);
            check(project.sectionCount() == had, "and come off again");
            if (project.previewing()) project.backToTimeline(0);
            else project.goTo(0);
            check(shows(one), "back at the start");
        } else {
            click("Close");
        }
        QTest::qWait(300);
        if (folded) click("Fold the media base away");
        QTest::qWait(300);

        click("Section 2");
        check(shows(other) && project.sectionIndex() == 1, "a click on a section goes there");
        // A section's start can be dragged both ways, and the rest closes up afterwards.
        QQuickItem* start = need("Drag to trim the start");
        const int at = middle(start).x();
        const double whole = project.timelineLength();
        drag(middle(start), middle(start) + QPoint(40, 0));
        check(project.trimStart() > 0.05 && project.timelineLength() < whole - 0.05, "trims the start of a section");
        check(std::abs(middle(start).x() - at) < 2, "the gap closes when the mouse lets go");
        project.undo();
        QTest::qWait(1100);

        // The marker on a cut opens the ways to get from one section to the next.
        click("Transition from section 1 to 2");
        click("Dissolve");
        check(project.joint(1).both(), "the marker sets a dissolve");
        const QRectF choices = box(need("Play it"));
        check(QRectF(0, 0, window->width(), window->height()).contains(choices), "the choices fit in the window");
        QTest::keyClick(window, Qt::Key_Escape);
        QTest::qWait(300);
        check(!find("Dissolve") && project.joint(1).both(), "Escape closes the choices and keeps the change");
        click("How the video ends");
        click("Fade out to black");
        check(project.fadeHalf() > 0, "and one at the end");
        QTest::keyClick(window, Qt::Key_Escape);
        QTest::qWait(300);
        project.goTo(0);
        QTest::qWait(300);
        click("Edit");
        click("Transition at the nearest cut…");
        check(find("Fade in from black") != nullptr, "the menu opens the same choices");
        QTest::keyClick(window, Qt::Key_Escape);
        check(QTest::qWaitFor([&] { return !find("Fade in from black"); }, 3000), "Escape closes them here too");
        project.undo();
        check(QTest::qWaitFor([&] { return !player.loading(); }, 5000), "undo arrives");
        project.undo();
        check(!project.joint(1).both() && project.fadeOut() == 0, QString("undo: %1 s at the cut, %2 s at the end").arg(project.joint(1).half).arg(project.fadeOut()));
        project.goTo(project.timelineLength());
        check(shows(other), "back at the end");
        QTest::qWait(300);

        // How fast a section plays.
        project.goTo(0.5);
        check(shows(one), "at the start");
        QTest::qWait(300);
        click("Clip");
        const double normal = project.timelineLength();
        click("2×");
        check(project.speed() == 2 && project.timelineLength() < normal - 0.5, "a button makes it twice as fast");
        click("Speed up or slow down on the way");
        check(find("At the end") != nullptr, "a second slider for the speed at the end");
        click("1×");
        check(project.speed() == 1 && std::abs(project.timelineLength() - normal) < 1e-6 && !find("At the end"), "back to normal");
        click("Make extra frames for slow motion");
        check(project.setting("extraFrames").toBool(), "slow motion gets extra frames");
        project.undo();
        check(!project.setting("extraFrames").toBool(), "undone");

        // Light copies, further down the same tab.
        QTemporaryDir copies;
        session.light.setFolder(QUrl::fromLocalFile(copies.path()));
        session.light.setEncoder("mpeg4");
        const auto reach = [&](const QString& words) {
            QQuickItem* item = need(words);
            for (QQuickItem* up = item->parentItem(); up; up = up->parentItem())
                if (up->property("contentY").isValid() && up->property("contentHeight").toDouble() > up->height()) {
                    const double most = up->property("contentHeight").toDouble() - up->height();
                    up->setProperty("contentY", std::clamp(up->property("contentY").toDouble() + item->mapToItem(up, {0, 0}).y() - up->height() / 2, 0.0, most));
                    QTest::qWait(60);
                    break;
                }
            click(words);
        };
        check(find("The clips of this project are small enough without them.") && !find("Folder…"), "small clips are not offered copies");
        session.light.setLarge(1);
        QTest::qWait(60);
        reach(session.light.large() == 1 ? "Make a light copy" : QString("Make %1 light copies").arg(session.light.large()));
        check(session.light.making(), "a button makes light copies");
        check(QTest::qWaitFor([&] { return !session.light.making() && player.usingLight() && player.settled(); }, 60000), "and the player uses them: " + session.light.error());
        reach("Play from light copies");
        check(QTest::qWaitFor([&] { return player.usingOriginal() && player.settled(); }, 10000), "a tick goes back to the originals");
        reach("Delete all…");
        check(session.light.ready() > 0, "deleting asks first");
        reach("Delete copies");
        check(QTest::qWaitFor([&] { return !session.light.deleting(); }, 15000) && session.light.ready() == 0 && session.light.megabytes() == 0, "and then deletes");
        session.light.setUse(true);
        session.light.setLarge(8'000'000);
        click("Sound");
        const QPointF top = need("Mute")->mapToScene({0, 0});
        check(top.y() > 0 && top.y() < window->height() / 2.0, "another tab starts at its top");

        // A title: add it, type, drag it in the picture and along the timeline.
        project.goTo(0.5);
        check(shows(one), "at the start");
        QTest::qWait(300);
        click("Add a title at the playhead");
        for (char c : std::string("My day")) QTest::keyClick(window, c);
        QTest::qWait(60);
        const auto title = [&] { return project.titles().value(0).toMap(); };
        check(title()["text"].toString() == "My day" && !player.playing(), "typing replaces the words: " + title()["text"].toString());
        const auto strength = [&] { const auto all = player.view()->overlays(); return all.size() == 1 ? all[0].strength : -1; };
        check(strength() == 1, QString("the new title shows while it is typed, not at %1").arg(strength()));
        project.selectTitle(-1);
        check(strength() >= 0 && strength() < 0.1, QString("unchosen, it has only begun to fade in: %1").arg(strength()));
        project.selectTitle(0);
        QQuickItem* shown = need("Title 1 in the picture");
        drag(middle(shown), middle(shown) + QPoint(0, 90));
        check(title()["y"].toDouble() > 0.6 && std::abs(title()["x"].toDouble() - 0.5) < 1e-6, "dragging it in the picture moves it, held in the middle");
        QQuickItem* strip = need("Title 1");
        const double began = title()["start"].toDouble(), lasts = title()["seconds"].toDouble();
        drag(middle(strip), middle(strip) + QPoint(50, 0));
        check(title()["start"].toDouble() > began + 0.1 && std::abs(title()["seconds"].toDouble() - lasts) < 1e-6, "dragging its block moves it in time");
        click("Name");
        check(title()["back"].toInt() == 2, "a box behind it");
        click("Back to the settings of the clip");
        check(find("Track") != nullptr && project.title() == -1, "back to the settings of the clip");
        click("Title 1");
        click("Edit");
        choose("Remove this title");
        check(project.titles().empty(), "removes it");
        click("Add");
        click("Title");
        check(QTest::qWaitFor([&] { return project.title() == 0; }, 3000), "the menu adds one too");
        QTest::qWait(100);
        QTest::keyClick(window, 'A');
        check(title()["text"].toString() == "A", "and typing replaces its words: " + title()["text"].toString());
        QTest::keyClick(window, Qt::Key_Escape);
        project.addKeyframe();
        click("Edit");
        choose("Remove this title");
        check(project.titles().empty() && project.keyCount() == 1, "what is chosen goes, not the keyframe under the playhead");
        project.undo();
        project.undo();
        project.selectTitle(0);
        project.removeTitle(0);

        // The beat of the music: found, and held on to by what is dragged.
        {
            const QString tune = folder.filePath("tune.wav");
            writeWav(tune.toStdU16String(), 48000 * 16, [](int64_t i) { return int16_t(std::clamp(band(double(i) / 48000, 0.2, 0.5), -1.0, 1.0) * 28000); });
            const ProjectState as = project.state();
            project.addMusic({QUrl::fromLocalFile(tune)});
            click("Beat");
            click("Find the beat");
            check(QTest::qWaitFor([&] { return session.rhythm.found(); }, 60000), "finds the beat: " + session.rhythm.problem());
            QTest::qWait(100);
            check(find("120 beats a minute, 4 in a bar") != nullptr, "says how fast it is");
            project.setMusic(0, {{"beatRate", -1}});
            check(QTest::qWaitFor([&] { return find("60 beats a minute, 2 in a bar") != nullptr; }, 3000), "half as many");
            project.setMusic(0, {{"beatRate", 0}});
            const auto cut = [&](int i) { return project.onTimelineOf(i, project.endOfSection(i)); };
            const auto off = [&](double t) { return std::abs(session.rhythm.snap(t, 0.3) - t); };
            const double first = cut(0);
            click("To the beat");
            check(off(cut(0)) < 1e-3, QString("the cut at %1 goes to a beat, and lies at %2").arg(first).arg(cut(0)));
            click("Undo");
            check(std::abs(cut(0) - first) < 1e-6, "one undo takes it back");
            project.goTo(0.5);
            check(shows(one), "in the first section");
            QTest::qWait(300);
            const double wide = need("Music 1")->width() / project.musics()[0].toMap()["seconds"].toDouble();
            QQuickItem* handle = need("Drag to trim the end");
            const double to = session.rhythm.snap(first - 0.6, 0.3);
            drag(middle(handle), middle(handle) + QPoint(int((to - first) * wide) + 4, 0));
            check(off(cut(0)) < 1e-3 && std::abs(cut(0) - to) < 1e-3, QString("the end that is dragged holds on to the beat at %1, not %2").arg(to).arg(cut(0)));
            for (int i = 0; i < 9 && !(project.state().sections == as.sections); ++i) project.undo();  // a slow drag is more than one
            click("Music 1");
            click("120 beats a minute, 4 in a bar");
            check(find("Find the beat") != nullptr && session.rhythm.snap(first, 1) == first, "and is put away");
            click("Volume and fades");
            check(find("Remove music") != nullptr, "back to its other settings");
            project.removeMusic(0);
            QTest::qWait(300);
            check(project.state().sections == as.sections && project.state().music.empty(), "all as it was");
        }

        // Music in the media base: imported there, put under the video with its plus, and in sight even in a low timeline.
        {
            for (const QString& file : QStringList(project.state().sounds)) project.removeSound(file);
            const ProjectState as = project.state();
            const QString tune = folder.filePath("Our song.wav");
            writeWav(tune.toStdU16String(), 48000 * 3, [](int64_t i) { return int16_t(i % 100 * 100); });
            if (!find("Import")) click("Show the media base");
            check(find("Media base") != nullptr, "the panel has its name");
            project.importClips({QUrl::fromLocalFile(tune)});
            QTest::qWait(300);
            check(find("Our song.wav") && project.musics().empty() && !find("Music 1"), "an imported sound file shows in the media base");
            check(QTest::qWaitFor([&] { return find("0:03") != nullptr; }, 5000), "with its length");
            // Lower the timeline by its handle, as far as it goes.
            const auto under = [&] { return QPoint(window->width() / 2, box(need("Undo")).toRect().top() - 9); };
            QPoint handle = under();
            drag(handle, handle + QPoint(0, 90));
            QTest::qWait(200);
            check(under().y() > handle.y() + 60, "the timeline can be made lower");
            project.lookAt(1);
            check(shows(other) && project.previewing(), "looking at a clip");
            click("Put this music under the video");
            check(QTest::qWaitFor([&] { return !project.previewing() && !player.loading(); }, 5000) && project.musics().size() == 1, "the plus puts it under the video, and the timeline shows");
            QTest::qWait(400);
            const QRectF block = box(need("Music 1"));
            check(block.bottom() <= window->height() && block.top() > box(need("Undo")).bottom(), QString("its block is in sight, from %1 to %2 of %3").arg(block.top()).arg(block.bottom()).arg(window->height()));
            check(find("Remove music") != nullptr, "with its settings");
            // Back at the top of the low timeline, the row lies out of sight until the music is chosen.
            const QPoint heading = middle(need("Undo")) + QPoint(300, 70);
            QTest::wheelEvent(window, heading, QPoint(0, 3000));
            QTest::qWait(200);
            check(box(need("Music 1")).bottom() > window->height(), QString("a low timeline hides the music: %1 of %2").arg(box(need("Music 1")).bottom()).arg(window->height()));
            project.selectMusic(-1);
            if (!find("Import")) click("Show the media base");
            click("Our song.wav");
            QTest::qWait(200);
            check(project.music() == 0 && box(need("Music 1")).bottom() <= window->height(), "a click on it in the media base finds it on the timeline");
            drag(middle(need("Our song.wav")), QPoint(middle(need("Section 2")).x(), middle(need("Music 1")).y()));
            QTest::qWait(300);
            check(project.musics().size() == 2 && std::abs(project.musics()[1].toMap()["start"].toDouble() - (project.startOfSection(1) + project.timelineLength()) / 2) < 0.2 && project.sounds().size() == 1,
                  QString("dragged onto the timeline, it starts where it is let go: %1 pieces, the last at %2").arg(project.musics().size()).arg(project.musics().last().toMap()["start"].toDouble()));
            project.undo();
            handle = under();
            drag(handle, handle - QPoint(0, 90));
            project.undo();
            check(QTest::qWaitFor([&] { return !player.loading(); }, 5000) && project.state().music.empty() && find("Our song.wav"), "undo takes it off the timeline");
            project.undo();
            check(QTest::qWaitFor([&] { return !player.loading(); }, 5000) && !find("Our song.wav") && project.state().sections == as.sections, "and once more out of the media base");
            project.backToTimeline();
            check(shows(one), "back where it began");
            if (folded && find("Fold the media base away")) click("Fold the media base away");
        }

        // A ride from a GPS file: a button, the settings, and gauges to drag in the picture.
        click("Show speed, route and elevation from a GPS file");
        check(find("Add a ride…") && !find("I set off here"), "asks for a ride first");
        {
            QFile f(folder.filePath("ride.gpx"));
            check(f.open(QIODevice::WriteOnly), "a file to write");
            f.write("<gpx><trk><trkseg>");
            for (int i = 0; i < 600; ++i)
                f.write(QString("<trkpt lat=\"%1\" lon=\"-3.4\"><ele>%2</ele><time>2026-09-30T10:%3:%4Z</time></trkpt>").arg(51.8 + std::max(0, i - 60) * 0.0002, 0, 'f', 6).arg(200 + i % 90).arg(i / 60, 2, 10, QChar('0')).arg(i % 60, 2, 10, QChar('0')).toUtf8());
            f.write("</trkseg></trk></gpx>");
        }
        session.gps.add({QUrl::fromLocalFile(folder.filePath("ride.gpx"))});
        QTest::qWait(200);
        click("I set off here");
        check(session.gps.lined() && session.gps.fits(), "a clip without a clock is lined up by hand");
        click("+1 min");
        check(session.gps.moment().startsWith("0:02:0"), "and moved: " + session.gps.moment());
        const QRectF was = session.gps.gauges()[0].toMap()["box"].toRectF();
        const QPoint speed = middle(need("Speed in the picture"));
        drag(speed, speed + QPoint(60, -50));
        const QRectF is = session.gps.gauges()[0].toMap()["box"].toRectF();
        check(is.x() > was.x() + 0.03 && is.y() < was.y() - 0.03, "a gauge can be dragged");
        click("Back to the settings of the clip");
        check(!find("I set off here"), "the settings of the clip come back");
        while (!session.gps.files().isEmpty()) project.undo();
        project.goTo(project.timelineLength());
        check(shows(other), "back at the end");
        QTest::qWait(300);

        QQuickItem* second = need("Section 2");
        drag(middle(second), middle(need("Section 1")) - QPoint(120, 0));
        check(project.sections()[0].toMap()["name"].toString() == other, "dragging a section changes the order");
        check(project.sectionIndex() == 0, "the playhead goes with it");
        click("Undo");
        check(project.sections()[0].toMap()["name"].toString() == one, "undo puts it back");
        QTest::qWait(300);
        // Out past the end there is room, to see and to put a clip out of the way.
        {
            const ProjectState as = project.state();
            const auto idle = [&] { QTest::qWaitFor([&] { return !player.loading(); }, 5000); QTest::qWait(200); };
            const double fits = box(need("Section 1")).width();
            for (int i = 0; i < 3; ++i) click("Show more of the timeline");
            check(box(need("Section 1")).width() < fits * 0.4, "it zooms out past the end");
            const QRectF last = box(need("Section 2"));
            const double scale = last.width() / (project.timelineLength() - project.startOfSection(1));
            drag(middle(need("Section 1")), middle(need("Section 1")) + QPoint(int(last.right() - box(need("Section 1")).left()) + 80, 0));
            idle();
            check(project.sectionCount() == 3 && project.sections()[1].toMap()["empty"].toBool() && project.sections()[2].toMap()["name"].toString() == one, "a section can be parked past the end");
            check(std::abs(project.sections()[2].toMap()["start"].toDouble() - project.sections()[0].toMap()["end"].toDouble() - 80 / scale) < 4 / scale, "where it was let go");
            const QPoint space = middle(need("Empty space"));
            QTest::mouseClick(window, Qt::LeftButton, {}, space);
            idle();
            check(project.inSpace() && find("Drag to change how long the empty space is") && !find("Colour"), "the gap has a length and no settings");
            QTest::keyClick(window, Qt::Key_Delete);
            idle();
            check(project.sectionCount() == 2, "Delete closes the gap");
            for (int i = 0; i < 9 && !(project.state() == as); ++i) { project.undo(); idle(); }
            click("Fit the whole timeline");
            check(std::abs(box(need("Section 1")).width() - fits) < 2, "and back to where it fits");

            // From the list of clips to between two sections.
            const bool folded = !find("Fold the media base away");
            if (folded) click("Show the media base");
            QTest::qWait(300);
            const QPoint card = middle(need(other)), cut(int(box(need("Section 2")).left()) + 20, middle(need("Section 2")).y());
            const double from = box(need("Section 2")).left(), wide = box(need("Section 1")).width() / project.sections()[0].toMap()["end"].toDouble();
            QTest::mousePress(window, Qt::LeftButton, {}, card);
            for (int i = 1; i <= 6; ++i) QTest::mouseMove(window, card + (cut - card) * i / 6, 20);
            QTest::qWait(400);
            const double aside = box(need("Section 2")).left() - from;
            QTest::mouseRelease(window, Qt::LeftButton, {}, cut);
            idle();
            const QVariantMap put = project.sections()[1].toMap();
            check(std::abs(aside - (put["end"].toDouble() - put["start"].toDouble()) * wide) < 4, "the clips make room while one is held over them");
            check(project.sectionCount() == 3 && project.sections()[1].toMap()["name"].toString() == other && !project.previewing(), "a clip from the list goes where it is dropped");
            click("Undo");
            idle();
            check(project.state() == as, "as one change");
            // While a clip is looked at, the timeline comes back for it.
            click(other);
            idle();
            check(project.previewing(), "a click still shows the clip");
            if (!find("Fold the media base away")) click("Show the media base");  // choosing a clip folds it in a narrow window
            QTest::qWait(300);
            drag(middle(need(other)), cut);
            idle();
            check(!project.previewing() && project.sectionCount() == 3, "it can be dropped from there too");
            click("Undo");
            idle();
            if (find("Fold the media base away")) drag(middle(need(other)), middle(need(other)) + QPoint(200, -40));
            idle();
            check(project.state() == as && !project.previewing(), "let go elsewhere, nothing happens");
            if (folded && find("Fold the media base away")) click("Fold the media base away");
            QTest::qWait(300);
            project.goTo(0);
            idle();
        }
        const QPoint mid = middle(need("Section 1"));
        QTest::mouseClick(window, Qt::LeftButton, {}, mid);
        check(shows(one), "goes to the first section");
        QTest::qWait(300);
        check(project.now() > 0.5, "to the place that was clicked");
        click("Cut this section in two at the playhead");
        check(project.sectionCount() == 3 && project.sectionIndex() == 1, "splits");
        click("Take this section off the timeline");
        check(project.sectionCount() == 2, "removes");
        QTest::qWait(300);

        // The right mouse button on the timeline: what can be done with what lies there. And Delete, for what was clicked.
        {
            const ProjectState as = project.state();
            const auto settled = [&] { return QTest::qWaitFor([&] { return !player.loading(); }, 5000) && (QTest::qWait(200), true); };
            const auto del = [&] { QTest::keyClick(window, Qt::Key_Delete); return settled(); };
            const auto put = [&] { while (project.canUndo() && !(project.state() == as)) { project.undo(); settled(); } check(project.state() == as, "undo puts all of it back"); };
            const auto shut = [&] { QTest::keyClick(window, Qt::Key_Escape); QTest::qWait(200); };

            project.goTo(0);
            settled();
            rightClick("Section 2");
            check(settled() && project.sectionIndex() == 1, "the right button goes to another section");
            check(QRectF(0, 0, window->width(), window->height()).contains(box(need("Remove from the media base"))) && QRectF(0, 0, window->width(), window->height()).contains(box(need("Split at the playhead"))), "its menu fits in the window");
            const double stays = project.now();
            shut();
            rightClick("Section 2");
            check(settled() && std::abs(project.now() - stays) < 1e-6, "in the same section the playhead stays");
            click("Split at the playhead");
            check(settled() && project.sectionCount() == 3, "splits from the menu");
            put();
            rightClick("Section 2");
            click("Move earlier");
            check(settled() && project.sections()[0].toMap()["name"].toString() == other, "moves a section from the menu");
            put();
            rightClick("Section 1");
            click("Settings");
            QTest::qWait(300);
            click("Speed");
            check(settled() && find("2×") != nullptr, "the menu leads to the speed");
            rightClick("Section 1");
            click("Transition after it…");
            check(find("Dissolve") != nullptr, "and to the transition");
            click("Dissolve");
            shut();
            check(del() && !project.joint(1).both() && project.sectionCount() == 2, "Delete takes off the transition that was just changed, not a section");
            project.setEntrance(1, 1, 0.5);
            rightClick("Transition from section 1 to 2");
            click("Remove this transition");
            check(project.state().sections[1].entrance == Blend::None, "a transition goes from its menu");
            project.setEntrance(1, 1, 0.5);
            click("Transition from section 1 to 2");
            shut();
            check(del() && project.state().sections[1].entrance == Blend::None && project.sectionCount() == 2, "and with Delete once clicked");
            put();

            click("Section 2");
            settled();
            check(del() && project.sectionCount() == 1, "Delete takes off the section that was clicked");
            put();
            rightClick("Section 1");
            click("Delete");
            check(settled() && project.sectionCount() == 1 && project.sections()[0].toMap()["name"].toString() == other, "so does its menu");
            // The only section left has no neighbours to change places with, but goes in the same way.
            click("Section 1");
            check(settled() && del() && project.sectionCount() == 0, "the last one too");
            put();
            project.goTo(0);
            settled();

            // Keyframes: the click decides, not what was chosen before.
            project.addKeyframe();
            project.goTo(0.8);
            settled();
            project.addKeyframe();
            project.addTitle();
            settled();
            click("Keyframe 1");
            check(settled() && del() && project.keyCount() == 1 && project.titles().size() == 1, "Delete takes the keyframe that was clicked, not the title chosen before");
            project.undo();
            settled();
            rightClick("Keyframe 2");
            click("Remove this keyframe");
            check(settled() && project.keyCount() == 1, "from the menu too");
            project.undo();
            settled();
            rightClick("Keyframe 1");
            click("How it moves to the next one…");
            check(find("Overshoot") != nullptr, "the menu opens the move");
            shut();
            rightClick("Keyframe 1");
            click("Remove all keyframes of the section");
            check(settled() && project.keyCount() == 0, "or all at once");
            project.goTo(1);
            settled();
            const double end = project.titles()[0].toMap()["end"].toDouble();
            rightClick("Title 1");
            check(project.title() == 0, "the right button chooses a title");
            click("Start at the playhead");
            check(std::abs(project.titles()[0].toMap()["start"].toDouble() - 1) < 0.05 && std::abs(project.titles()[0].toMap()["end"].toDouble() - end) < 1e-6, "a title begins at the playhead and ends where it did");
            rightClick("Title 1");
            click("Change the words");
            QTest::keyClick(window, 'B');
            check(project.titles()[0].toMap()["text"].toString() == "B", "the menu leads to its words");
            click("Title 1");
            check(del() && project.titles().isEmpty(), "Delete takes off a title that was clicked, not its words");
            project.undo();
            settled();
            rightClick("Title 1");
            click("Delete");
            check(project.titles().isEmpty(), "a title goes from its menu");
            put();

            project.goTo(0.8);
            settled();
            project.addChapter();
            settled();
            rightClick("Chapter 2");
            click("Rename…");
            check(find("Name of the chapter") != nullptr, "a chapter can be renamed");
            shut();
            click("Chapter 2");
            shut();
            check(del() && project.chapters().size() == 1, "Delete takes off the chapter that was clicked");
            put();

            auto path = std::make_shared<SubjectPath>();
            for (int i = 0; i < 20; ++i) path->points.push_back({i * 0.1, {std::sin(i * 0.02), std::cos(i * 0.02), 0}, 10});
            path->end = 2;
            project.goTo(0.5);
            settled();
            project.setPath(path);
            settled();
            check(project.following(), "follows a subject");
            rightClick("The view follows the subject here");
            click("Stop following the subject");
            check(settled() && !project.following(), "the menu of the green bar ends that");
            put();

            // The sound of a clip on a row of its own.
            rightClick("Section 1");
            click("Split the sound to its own track");
            check(settled() && project.music() == 0, "the menu of a section splits its sound");
            check(need("Sound 1")->mapToScene({0, 0}).y() > need("Section 1")->mapToScene({0, 0}).y() + 50 && box(need("Sound 1")).left() < box(need("Section 1")).left() + 2, "it lies under its picture");
            check(find("Take out wind") && find("Remove sound") && !find("Beat"), "with settings of its own");
            const double was = project.musics()[0].toMap()["start"].toDouble();
            drag(middle(need("Sound 1")), middle(need("Sound 1")) + QPoint(60, 0));
            check(project.musics()[0].toMap()["start"].toDouble() > was + 0.05 && project.state().sections.size() == as.sections.size(), "dragging it leaves the picture");
            project.undo();
            const auto sound = project.musics()[0].toMap();
            project.goTo(sound["start"].toDouble() + sound["seconds"].toDouble() / 2);
            settled();
            click("Cut this sound in two at the playhead");
            check(settled() && project.musics().size() == 2 && project.sectionCount() == int(as.sections.size()), "Split cuts the sound that is chosen, not the picture");
            click("Sound 2");
            check(del() && project.musics().size() == 1, "Delete takes off the piece that was clicked");
            click("Section 1");
            settled();
            click("Sound");
            check(find("This sound is on a row of its own under the video. Click it there to change it.") != nullptr, "the clip says where its sound is");
            click("Put the sound back into the clip");
            check(settled() && project.state().music.empty() && !find("Sound 1"), "and takes it back");
            put();
            click("View");

            // The cut tool cuts what is clicked, where it is clicked.
            project.goTo(0);
            settled();
            click("Cut tool: click a clip where you want to cut it");
            QQuickItem* whole = need("Section 2");
            const QPoint there(int(box(whole).left() + box(whole).width() * 0.4), middle(whole).y());
            QTest::mouseMove(window, there);
            QTest::qWait(60);
            check(find("Click to cut here") != nullptr && project.sectionCount() == int(as.sections.size()), "shows where it would cut");
            const double middleOf = project.sections()[1].toMap()["start"].toDouble() + 0.4 * (project.sections()[1].toMap()["end"].toDouble() - project.sections()[1].toMap()["start"].toDouble());
            QTest::mouseClick(window, Qt::LeftButton, {}, there);
            check(settled() && project.sectionCount() == int(as.sections.size()) + 1, "a click with the cut tool cuts");
            check(std::abs(project.sections()[1].toMap()["end"].toDouble() - middleOf) < 0.08 && project.now() < 0.1, "at the mouse, not at the playhead");
            QTest::mouseMove(window, middle(need("Section 1")));
            QTest::mouseClick(window, Qt::LeftButton, {}, middle(need("Section 1")));
            check(settled() && project.sectionCount() == int(as.sections.size()) + 2, "it stays until it is put away");
            QTest::keyClick(window, Qt::Key_Escape);
            QTest::qWait(100);
            click("Section 2");
            check(settled() && project.sectionCount() == int(as.sections.size()) + 2 && project.sectionIndex() == 1, "Escape puts it away");
            put();
            project.addTitle();
            click("Cut tool: click a clip where you want to cut it");
            QTest::mouseClick(window, Qt::LeftButton, {}, middle(need("Title 1")));
            check(settled() && project.titles().size() == 2 && project.sectionCount() == int(as.sections.size()), "it cuts a title too");
            click("Put the cut tool away");
            put();

            // Cut, copy and paste, from the menu and with the keys everybody knows.
            rightClick("Section 1");
            click("Copy");
            settled();
            rightClick("Section 2");
            click("Paste");
            check(settled() && project.sectionCount() == int(as.sections.size()) + 1, "a copy of a section");
            put();
            click("Section 1");
            settled();
            QTest::keyClick(window, Qt::Key_X, Qt::ControlModifier);
            check(settled() && project.sectionCount() == int(as.sections.size()) - 1, "Ctrl+X");
            QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier);
            check(settled() && project.sectionCount() == int(as.sections.size()), "Ctrl+V");
            put();

            // Speed, length and colour.
            rightClick("Section 1");
            click("Change speed");
            click("2×");
            check(settled() && project.state().sections[0].speed.start == 2, "a speed from the menu");
            put();
            rightClick("Section 1");
            click("Change length…");
            QTest::qWait(200);
            const auto type = [&](const char* words) { for (const char* c = words; *c; ++c) QTest::keyClick(window, *c); };
            type("0.5");
            QTest::keyClick(window, Qt::Key_Return);
            check(settled() && std::abs(project.lengthOfThing("section", 0) - 0.5) < 0.04, "a length that is typed");
            put();
            const double full = project.lengthOfThing("section", 0);
            rightClick("Section 1");
            click("Change length…");
            QTest::qWait(200);
            type("0:00.5");
            click("Keep all of it and change its speed");
            click("Change");
            check(settled() && std::abs(project.state().sections[0].speed.start - full / 0.5) < 0.01, "or by its speed");
            put();
            rightClick("Section 1");
            click("Clip colour");
            click("Teal");
            check(settled() && project.sections()[0].toMap()["label"].toString() == "teal", "a colour for a clip");
            put();

            // Out of the media base. A clip that is there more than once is asked about.
            project.cutAt("section", 0, project.lengthOfThing("section", 0) / 2);
            settled();
            const ProjectState twice = project.state();
            rightClick("Section 1");
            click("Remove from the media base");
            check(settled() && project.state() == twice, "asks first");
            click("Cancel");
            QTest::qWait(200);
            rightClick("Section 1");
            click("Remove from the media base");
            click("Remove all of them");
            check(settled() && project.mediaCount() == int(as.media.size()) - 1, "and takes out all of them");
            put();

            // Where nothing lies: what can be added.
            const QPoint clear = middle(need("Section 1")) + QPoint(0, 60);
            QTest::mouseClick(window, Qt::RightButton, {}, clear);
            QTest::qWait(150);
            click("Add a keyframe at the playhead");
            check(settled() && project.keyCount() == 1, "an empty place offers what can be added");
            put();
            if (need("Fit the whole timeline")->isEnabled()) click("Fit the whole timeline");  // dragging and choosing leave the scale alone
        }
        if (folded) click("Show the media base");
        click("Fold the media base away");
        check(!find("Import"), "the clips fold away");
        click("Show the media base");
        check(find("Import") != nullptr, "and come back");
        if (folded) click("Fold the media base away");
        // The buttons above the timeline fit at every width where some of them get words, also while a part is marked.
        const ProjectState plain = project.state();
        project.setTrimEnd(project.trimEnd() - 0.2);
        for (int wide : {945, 1020, 1060, 1130, 1230, 1290, 1370, 1400, 1520, 1575}) {
            window->resize(wide, 800);
            QTest::qWait(150);
            check(box(need("Fit the whole timeline")).right() <= window->width(), QString("the buttons above the timeline fit in %1 pixels, up to %2").arg(window->width()).arg(box(need("Fit the whole timeline")).right()));
        }
        while (project.canUndo() && !(project.state() == plain)) project.undo();
        window->resize(window->minimumSize());
        QTest::qWait(300);
        for (const char* words : {"Export", "Show the media base", "Cut tool: click a clip where you want to cut it", "Take this section off the timeline", "Fit the whole timeline", "Picture shape"}) {
            QQuickItem* item = find(words);
            check(item && QRectF(0, 0, window->width(), window->height()).contains(item->mapRectToScene({0, 0, item->width(), item->height()})),
                  QString("\"%1\" fits in a small window with several clips").arg(words));
        }
    }

    // The thumbnail, made with the mouse.
    {
        ThumbnailMaker& maker = session.thumbnail;
        if (project.previewing()) project.backToTimeline();
        QTest::qWaitFor([&] { return project.timelineReady() && player.settled(); }, 20000);
        const int before_ = project.keyCount();
        click("Make the picture people see before they play your video");
        need("Make a thumbnail");
        check(QTest::qWaitFor([&] { return !maker.picture().isNull() && maker.searched() == 1; }, 60000), "draws the picture and suggests moments");
        click("Good moment 1");
        check(std::abs(maker.time() - maker.suggestions()[0].toMap()["time"].toDouble()) < 0.05, "a suggestion can be clicked");
        click("Add words");
        check(maker.words().size() == 1 && find("Words 1 in the picture"), "words can be added");
        QTest::qWait(100);
        for (char c : std::string("Go")) QTest::keyClick(window, c);
        check(maker.words()[0].toMap()["text"] == "Go", "and typed over: " + maker.words()[0].toMap()["text"].toString());
        const double x = maker.words()[0].toMap()["x"].toDouble();
        drag(middle(need("Words 1 in the picture")), middle(need("Words 1 in the picture")) + QPoint(90, -60));
        check(maker.words()[0].toMap()["x"].toDouble() > x + 0.05, "and dragged");
        click("Bold");
        const double yaw = maker.now().pose.yaw;
        QQuickItem* slider = need("Moment of the video");
        const QPoint sky = slider->mapToScene({slider->width() * 0.6, -120}).toPoint();
        drag(sky, sky + QPoint(-80, 0));
        check(!maker.canTurn() || maker.now().pose.yaw != yaw, "the picture can be turned");
        check(project.keyCount() == before_, "without touching the video");
        for (const char* words : {"Close", "Save picture…", "Moment of the video", "Styles"}) {
            QQuickItem* item = find(words);
            check(item && QRectF(0, 0, window->width(), window->height()).contains(item->mapRectToScene({0, 0, item->width(), item->height()})), QString("\"%1\" fits in a small window").arg(words));
        }
        click("Close");
        QTest::qWait(300);
        check(!maker.active() && !find("Make a thumbnail"), "closes");
    }

    // Publishing: a chapter on the timeline, then the details and the check.
    {
        project.goTo(project.timelineLength() * 0.5);
        QTest::qWait(300);
        click("Add");
        click("Chapter");
        need("Name of the chapter");
        QTest::qWait(300);
        for (char c : std::string("Pass")) QTest::keyClick(window, c);
        QTest::keyClick(window, Qt::Key_Return);
        QTest::qWait(300);
        check(project.chapters().size() == 2 && project.chapters()[1].toMap()["name"] == "Pass", "a chapter, and one at the start");
        const double was = project.chapters()[1].toMap()["start"].toDouble();
        const QPoint flag = middle(need("Chapter 2"));
        drag(flag, flag + QPoint(-40, 0));
        check(project.chapters()[1].toMap()["start"].toDouble() < was, "it can be dragged");
        click("Get everything ready for YouTube");
        need("Publish to YouTube");
        QTest::qWait(300);
        check(!session.publish.ready() && find("Your video needs a title."), "says what is missing");
        click("Title of the video");
        for (char c : std::string("Alps")) QTest::keyClick(window, c);
        check(session.publish.title() == "Alps" && session.publish.ready(), "the title is typed: " + session.publish.title());
        click("Keep as a template");
        for (char c : std::string("Tour")) QTest::keyClick(window, c);
        QTest::keyClick(window, Qt::Key_Return);
        check(session.publish.templates() == QStringList("Tour") && find("Tour"), "a template is kept");
        for (const char* words : {"Make the folder", "Upload…", "Close", "Size", "Title of the video", "Playlist"}) {
            QQuickItem* item = find(words);
            check(item && QRectF(0, 0, window->width(), window->height()).contains(item->mapRectToScene({0, 0, item->width(), item->height()})), QString("\"%1\" fits in a small window").arg(words));
        }
        // Not sent anywhere: only what the window offers.
        click("Upload…");
        need("Your channel: Coast rides");
        QTest::qWait(300);
        check(find("Only me (private)") && !find("Day"), "private to begin with");
        click("Who can watch the video");
        click("Everyone, from a day I choose");
        QTest::qWait(300);
        QQuickItem* send = find("Make the video and upload it");
        check(find("Day") && find("Time") && send && send->isEnabled(), "a day and a time, tomorrow at first");
        check(send && QRectF(0, 0, window->width(), window->height()).contains(send->mapRectToScene({0, 0, send->width(), send->height()})), "the button to upload fits");
        QTest::keyClick(window, Qt::Key_Escape);
        QTest::qWait(300);
        check(!find("Who can watch it") && find("Publish to YouTube"), "back to the details");
        click("Close");
        QTest::qWait(300);
        check(!find("Publish to YouTube"), "closes");
        while (!project.chapters().isEmpty() || !session.publish.title().isEmpty()) project.undo();
        QTest::qWait(300);
    }

    // Exporting: several shapes at once, waiting in the queue, then made while the window can be used.
    {
        project.goTo(0);
        project.setShape("16:9");
        QTest::qWait(300);
        Exporter& exporter = session.exporter;
        check(QTest::qWaitFor([&] { return exporter.ready(); }, 10000), "ready to export");
        exporter.setCodec(VideoCodec::H264);
        exporter.setEncoder("mpeg4");
        const auto fits = [&](const char* words) {
            QQuickItem* item = need(words);
            check(QRectF(0, 0, window->width(), window->height()).contains(item->mapRectToScene({0, 0, item->width(), item->height()})), QString("\"%1\" fits in a small window").arg(words));
        };
        click("Export");
        need("Export video");
        QTest::qWait(300);
        click("9:16 phone");
        click("360 video");
        check(exporter.shapes() == QStringList({project.shape(), "9:16", "360"}), "ticks add shapes: " + exporter.shapes().join(' '));
        fits("Add to queue");
        fits("Export video");
        click("360 video");
        // For YouTube nearly everything is chosen, and the next time too.
        click("For YouTube");
        QTest::qWait(300);
        check(exporter.youtube() && exporter.shapes() == QStringList("16:9") && !find("Format") && !find("9:16 phone") && find("Size"), "only size and rate to choose for YouTube");
        fits("Add to queue");
        click("Cancel");
        QTest::qWait(300);
        click("Export");
        QTest::qWait(300);
        check(exporter.youtube(), "remembered");
        click("Finished video");
        QTest::qWait(300);
        check(!exporter.youtube() && find("Format"), "and off again");
        click("9:16 phone");
        // For another editor there is one folder, in the project's own shape.
        click("For another editor");
        QTest::qWait(300);
        check(exporter.handoff() && exporter.shapes() == QStringList(project.shape()) && !find("9:16 phone"), "no shapes to choose for another editor");
        fits("Add to queue");
        click("Finished video");
        QTest::qWait(300);
        click("9:16 phone");
        const int before_ = exporter.waiting();
        click("Add to queue");
        need("Export queue");
        QTest::qWait(300);
        check(exporter.waiting() == before_ + 2 && !exporter.running() && find("Waiting"), "they wait in the queue");
        fits("Start");
        click("Take it out of the queue");
        check(exporter.waiting() == 1, "one can be taken out");
        click("Close");
        QTest::qWait(300);
        // Closing the program would lose what waits.
        window->close();
        need("Close the program");
        QTest::qWait(300);
        click("Stay");
        QTest::qWait(300);
        check(window->isVisible() && exporter.waiting() == 1, "asks before the queue is lost");
        click("Show the export queue");
        QTest::qWait(300);
        const QUrl made = exporter.queue()[0].toMap()["file"].toUrl();
        click("Start");
        check(exporter.running(), "starts");
        click("Close");
        QTest::qWait(300);
        click("Add keyframe");
        check(project.keyCount() > 0, "the edit goes on meanwhile");
        click("Undo");
        check(QTest::qWaitFor([&] { return !exporter.running(); }, 60000) && exporter.error().isEmpty(), "makes it: " + exporter.error());
        click("Show the export queue");
        need("Finished");
        QTest::qWait(300);
        click("Clear finished");
        check(exporter.queue().isEmpty(), "and the list can be cleared");
        click("Close");
        QTest::qWait(300);
        QFile::remove(made.toLocalFile());

        // Framing for one shape only.
        window->resize(1360, 820);
        QTest::qWait(200);
        QQuickItem* tab = find(need("Track")->parentItem(), "View");  // not the menu of that name
        QTest::mouseClick(window, Qt::LeftButton, {}, middle(tab));
        need("Framing for 16:9 only");
        project.setShape("9:16");
        QTest::qWait(100);
        need("Framing for 9:16 only");
        project.setSetting("frame.9:16.pan", 30);
        check(player.view()->framing().pan == 30, "the preview shows it");
        project.setShape("16:9");
        check(player.view()->framing().pan == 0, "and the other shape is left alone");
    }

    // Photos: a batch of them, from the button that makes them alike to the files.
    {
        window->resize(1360, 820);
        QImage photo(1024, 512, QImage::Format_RGB888);
        photo.fill(QColor(90, 140, 60));
        QList<QUrl> files;
        for (const char* name : {"one.jpg", "two.jpg"}) {
            check(photo.save(folder.filePath(name)), "writes a photo");
            files << QUrl::fromLocalFile(folder.filePath(name));
        }
        project.openAll(files);
        check(QTest::qWaitFor([&] { return player.loaded() && player.settled() && player.photo() && session.photos.ready(); }, 10000), "photos open");
        QTest::qWait(300);
        check(!find("Track") && !find("Steady") && !find("Sound") && find("View") && find("Colour"), "only the tabs that make sense for a photo");
        click("View");
        check(!find("Open as planet") && !find("Motion blur"), "and no camera moves for a still picture");
        click("Tiny planet");
        const double fov = player.view()->fov();
        click("Same for all");
        QTest::qWait(300);
        click("Use this view for all photos");
        QTest::qWait(300);
        if (!find("two.jpg")) click("Show the media base");  // folded away on a small screen
        click("two.jpg");
        check(QTest::qWaitFor([&] { return player.settled() && player.title() == "two.jpg"; }, 5000) && std::abs(player.view()->fov() - fov) < 1e-6, "the other photo is a tiny planet too");
        session.photos.setFolder(QUrl::fromLocalFile(folder.filePath("photos")));
        click("Export photos");
        need("Which photos");
        QTest::qWait(300);
        click("Size of the photos");
        click("1080p (1920 × 1080)");
        click("What to save");
        click("The whole 360 photo, with your colours");
        check(!find("Size of the photos") && session.photos.sphere(), "a whole photo keeps its size");
        click("What to save");
        click("The view you chose for each");
        QQuickItem* go = nullptr;  // the button in the dialog, not the one at the top of the window
        for (auto* item : window->findChildren<QQuickItem*>())
            if (item->isVisible() && item->property("text").toString() == "Export" && item->property("highlighted").toBool()) go = item;
        check(go != nullptr, "the dialog can export");
        if (go) QTest::mouseClick(window, Qt::LeftButton, {}, middle(go));
        check(QTest::qWaitFor([&] { return session.photos.finished(); }, 30000), "and does");
        QTest::qWait(200);
        check(session.photos.written() == 2 && find("Export finished") && QImage(folder.filePath("photos/two reframed.jpg")).size() == QSize(1920, 1080), "both photos are there");
        click("Close");
        QTest::qWait(300);
    }

    // Work left behind by a run that ended badly.
    check(QDir(folder.path()).mkdir("left") && project.saveCopy(folder.filePath("left/unsaved.360project")), "a copy");
    session.recovery.start(folder.filePath("left"), 50);
    need("Carry on with your unsaved work?");
    QTest::qWait(300);
    click("Delete it");
    check(session.recovery.found().isEmpty() && !QFile::exists(folder.filePath("left/unsaved.360project")), "is deleted when asked");
    QTest::qWait(300);

    // An ordinary view must come back after an unreadable file.
    project.openAsVideo(QUrl::fromLocalFile("/nonexistent.mp4"));
    QTest::qWaitFor([&] { return !player.loading(); }, 10000);
    check(find("Open clips or a project") != nullptr, "after a file that won't open, the window offers to open another");

    // From there, back into the project of the start.
    click("Holiday");
    check(QTest::qWaitFor([&] { return project.name() == "Holiday"; }, 3000) && project.lines() == 1080 && project.mediaCount() == 0,
          "a recent project opens from the empty window");

    // A project whose clip is gone: opened without it, and found from the empty picture or its card.
    const QString one = QFileInfo(argv[1]).absoluteFilePath();
    const auto shows = [&](const QString& clip) { return QTest::qWaitFor([&] { return player.loaded() && !player.loading() && project.clip() == clip && player.settled(); }, 10000); };
    {
        ProjectState lost;
        for (const QString& clip : {QString("/nowhere/gone.osv"), one}) lost.media.emplace_back().clip = clip;
        lost.sections = {lost.media[0], lost.media[1]};
        lost.sections[0].trimEnd = 1;
        QString error;
        const QString file = folder.filePath("lost.360project");
        check(saveProject(file, lost, error), "written");
        project.open(QUrl::fromLocalFile(file));
        need("A clip has moved");
        QTest::qWait(300);
        click("Open without it");
        check(shows(one) && project.sectionCount() == 2, "opens at the clip that is there");
        project.goTo(0);
        need("Find this clip");
        project.goTo(1.2);
        check(shows(one), "and goes on");
        QTest::qWait(200);
        // Someone else saves the same project.
        project.addKeyframe();
        lost.sections.pop_back();
        check(saveProject(file, lost, error), "written elsewhere");
        QTest::keyClick(window, Qt::Key_S, Qt::ControlModifier);
        need("Replace the newer project?");
        QTest::qWait(300);
        click("Replace it");
        check(!project.dirty(), "replaces it when asked");
        QTest::qWait(300);
    }

    // The media base: searched, narrowed down, sorted and drawn in other ways, with the mouse.
    {
        QImage green(640, 480, QImage::Format_RGB888);
        green.fill(QColor(70, 120, 60));
        QList<QUrl> files{QUrl::fromLocalFile(one)};
        for (const char* name : {"Harbour 10.jpg", "Harbour 9.jpg", "Bridge.bmp"}) {
            check(green.save(folder.filePath(name)), "writes a photo");
            files << QUrl::fromLocalFile(folder.filePath(name));
        }
        const QString tune = folder.filePath("Ending.wav");
        writeWav(tune.toStdU16String(), 48000 * 2, [](int64_t i) { return int16_t(i % 100 * 100); });
        files << QUrl::fromLocalFile(tune);
        project.openAll(files);
        check(shows(one) && project.sectionCount() == 0, "all kinds of media open together, none of them on the timeline");
        const bool folded = !find("Import");
        if (folded) click("Show the media base");
        const auto place = [&](const QString& words) { return box(need(words)).topLeft(); };
        const auto pick = [&](const char* menu, const char* entry) {
            click(menu);
            QTest::qWait(200);
            click(entry);
            QTest::qWait(300);
        };
        check(QTest::qWaitFor([&] { return project.media()[3].toMap()["length"].toDouble() > 0; }, 10000) && find("Harbour 10.jpg") && find("Harbour 9.jpg"), "all are listed");
        check(place("Harbour 10.jpg").y() < place("Harbour 9.jpg").y(), "as they came in");
        pick("Sort", "Name");
        check(place("Bridge.bmp").y() < place("Harbour 9.jpg").y() && place("Harbour 9.jpg").y() < place("Harbour 10.jpg").y(), "sorted by name");
        pick("Sort", "The other way round");
        check(place("Harbour 10.jpg").y() < place("Harbour 9.jpg").y(), "and the other way round");
        pick("Sort", "The other way round");
        pick("List or pictures", "Small pictures");
        check(std::abs(place("Bridge.bmp").y() - place("Ending.wav").y()) > 20 || place("Bridge.bmp").x() < place("Ending.wav").x(), "small pictures lie side by side");
        check(place("Harbour 9.jpg").x() != place("Harbour 10.jpg").x(), "in columns");
        pick("Choose what to show", "Photos");
        check(!find("Ending.wav") && find("Bridge.bmp") && find("3 of 5"), "only photos");
        click("Show all");
        QTest::qWait(200);
        check(find("Ending.wav") != nullptr, "all again");
        click("Search the media base");
        for (const char c : {'h', 'a', 'r', 'b'}) QTest::keyClick(window, c);
        QTest::qWait(200);
        check(find("2 of 5") && !find("Bridge.bmp") && find("Harbour 9.jpg"), "typing finds");
        // The card, not the clip that comes first in the project, is what a click and the plus act on.
        click("Harbour 9.jpg");
        check(QTest::qWaitFor([&] { return player.settled() && player.title() == "Harbour 9.jpg"; }, 5000), "a click on a card shows that one");
        if (!find("Import")) click("Show the media base");
        QTest::keyClick(window, Qt::Key_X);
        check(session.shelf.search() == "harb", "after which keys no longer go to the search");
        click("Clear the search");
        QTest::qWait(200);
        check(find("Bridge.bmp") && !session.shelf.narrowed(), "the cross clears it");
        for (const char* look : {"Large pictures", "List"}) {
            pick("List or pictures", look);
            for (const char* words : {"Import", "Choose what to show", "List or pictures", "Bridge.bmp"})
                check(QRectF(0, 0, window->width(), window->height()).contains(box(need(words))), QString("%1: %2 is in sight").arg(look, words));
        }
        pick("Sort", "As imported");
        if (folded && find("Fold the media base away")) click("Fold the media base away");
    }

    // The first steps: one after the other, each ticked off by doing it.
    {
        check(!find("First steps: 1 of 6"), "not shown before they are begun");
        project.open(QUrl::fromLocalFile(one));
        check(shows(one) && project.sectionCount() == 0 && project.previewing(), "a clip that is opened goes in the media base, not on the timeline");
        session.steps.begin();
        QTest::qWait(200);
        need("First steps: 1 of 6");
        const QPoint picture = middle(need("More about this")) + QPoint(300, -60);
        drag(picture, picture + QPoint(60, 0));
        need("First steps: 2 of 6");
        need("Put it in your video");
        click("Add to timeline");
        check(shows(one) && project.sectionCount() == 1 && !project.previewing(), "from there it goes on the timeline, which then shows");
        need("First steps: 3 of 6");
        project.setTrimEnd(1);
        need("Make the view move");
        click("Skip");
        need("Save your project");
        check(project.saveAs(QUrl::fromLocalFile(folder.filePath("first"))), "saved");
        need("Make the video");
        click("Skip");
        need("That's all you need");
        click("Done");
        check(!session.steps.showing() && !find("That's all you need"), "put away");
        session.steps.begin();
        check(!session.steps.showing(), "for good");
        click("Help");
        click("First steps");
        check(session.steps.showing() && session.steps.step()["number"].toInt() > 0, "until asked for");
        session.steps.close();
    }

    // The buttons at the top have room in the smallest window.
    {
        const QSize was = window->size();
        window->resize(window->minimumSize());
        QTest::qWait(400);
        check(box(need("Help")).right() < box(need("Open clips or a project")).left(), "the menus end before the buttons begin");
        window->resize(was);
        QTest::qWait(400);
    }

    // After a crash the window says so once, and offers a report.
    {
        QDir().mkpath(folder.filePath("journal"));
        QFile run(folder.filePath("journal/run-20260101-000000-000-1.txt"));
        check(run.open(QIODevice::WriteOnly) && run.write("00:00 360Editor\nCRASHED: signal 0xb\n") > 0, "written");
        run.close();
        session.keepJournal(folder.filePath("journal"), "test");
        QMetaObject::invokeMethod(engine.rootObjects().first()->property("dialogs").value<QObject*>(), "tellCrash");
        need("360Editor crashed last time");
        QTest::qWait(300);
        click("Close");
        check(!session.journal.crashed() && session.journal.report().contains("CRASHED"), "said once, and kept for the report");
    }

    check(complaints.isEmpty(), "the window's own files complain:\n" + complaints.join('\n'));
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
