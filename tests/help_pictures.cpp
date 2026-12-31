// Takes the pictures in help/pictures, by using the real window. Not a test. See "Help" in docs/ARCHITECTURE.md.
#include "app/Help.h"
#include "app/Session.h"
#include "Hands.h"
#include "keys/KeyStore.h"

#include <QDateTime>
#include <QDir>
#include <QGuiApplication>
#include <QImage>
#include <QLocale>
#include <QPainter>
#include <QPalette>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QTcpServer>

using namespace e360;

static QDir out;

static QImage grab(QRectF part = {}) {
    QTest::mouseMove(window, {window->width() - 3, window->height() - 3});  // off every button
    QTest::qWait(500);
    const QImage all = window->grabWindow();
    return part.isEmpty() ? all : all.copy(part.toAlignedRect().intersected(all.rect()));
}
static void save(const QImage& image, const QString& name) {
    check(!image.isNull() && image.save(out.filePath(name + ".jpg"), "JPG", 86), "writes " + name);
}
static QRectF box(const QString& words) {
    QQuickItem* i = need(words);
    return i->mapRectToScene({0, 0, i->width(), i->height()});
}

int main(int argc, char** argv) {
    QLocale::setDefault(QLocale("en_GB"));
    QGuiApplication app(argc, argv);
    if (argc < 5) return std::puts("help_pictures ride.osv other.mp4 music.wav help/pictures [eventful.osv] [360 photos]"), 2;
    before = qInstallMessageHandler(listen);
    out = QDir(argv[4]);
    app.setOrganizationName("360Editor-test");
    app.setApplicationName("help-pictures");
    QSettings().clear();
    QQuickStyle::setStyle("Basic");
    QPalette palette = app.palette();
    palette.setColor(QPalette::Link, QColor("#4c9ffe"));
    app.setPalette(palette);
    qmlRegisterType<SphereView>("E360", 1, 0, "SphereView");
    // Signed in to a channel, at an address that never answers.
    keepKey("youtube", R"({"id":"test","secret":"test","refresh":"test","channel":"Coast rides"})");
    const auto forget = qScopeGuard([] { forgetKey("youtube"); });
    QTcpServer silent;
    silent.listen(QHostAddress::LocalHost);
    const QUrl nowhere(QString("http://127.0.0.1:%1").arg(silent.serverPort()));
    Session session;
    session.youtube.setPlaces({nowhere, nowhere, nowhere, nowhere.toString()});
    Player& player = session.player;
    Project& project = session.project;
    Help pages;
    QQmlApplicationEngine engine;
    session.give(engine.rootContext());
    engine.rootContext()->setContextProperty("help", &pages);
    engine.rootContext()->setContextProperty("appVersion", "");
    engine.load(QUrl("qrc:/ui/Main.qml"));
    if (engine.rootObjects().isEmpty()) return 1;
    window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    window->requestActivate();
    if (!QTest::qWaitForWindowExposed(window)) return 2;
    const auto settle = [&] {
        QTest::qWaitFor([&] { return player.loaded() && !player.loading() && player.view()->shown(); }, 20000);
        QTest::qWait(700);
    };
    const auto at = [&](double t) { project.goTo(t); settle(); };
    const auto look = [&](double yaw, double pitch, double fov) {
        player.view()->setYaw(yaw); player.view()->setPitch(pitch); player.view()->setFov(fov);
        QTest::qWait(150);
    };

    // The ready-made views, side by side.
    project.openAsVideo(QUrl::fromLocalFile(argv[1]));
    settle();
    session.steps.begin();
    QTest::qWait(300);
    save(grab(player.view()->mapRectToScene({0, 0, player.view()->width(), player.view()->height()})), "first-steps");
    session.steps.close();
    const QStringList views{"Linear", "Dewarp", "Ultra wide", "Tiny planet", "Crystal ball"};
    const QSize cell(400, 225);
    QImage sheet(cell.width() * 3 + 16, (cell.height() + 26) * 2, QImage::Format_RGB32);
    sheet.fill(QColor("#121417"));
    {
        QPainter p(&sheet);
        QFont font = app.font();
        font.setPixelSize(14);
        p.setFont(font);
        p.setPen(QColor("#e8eaed"));
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        for (int i = 0; i < views.size(); ++i) {
            click(views[i]);
            QTest::qWait(300);
            QQuickItem* v = player.view();
            const QPoint corner((i % 3) * (cell.width() + 8), (i / 3) * (cell.height() + 26));
            p.drawImage(QRect(corner, cell), grab(v->mapRectToScene({0, 0, v->width(), v->height()})).scaled(cell, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
            p.drawText(corner + QPoint(2, cell.height() + 18), views[i]);
        }
    }
    save(sheet, "views");
    while (project.canUndo()) project.undo();

    // A part of a clip on its own.
    project.importClips({QUrl::fromLocalFile(argv[2])});
    QTest::qWaitFor([&] { return project.mediaCount() == 2 && project.media()[1].toMap()["length"].toDouble() > 0; }, 20000);
    settle();
    click(QFileInfo(argv[2]).fileName());
    settle();
    at(2);
    click("Start here");
    at(9);
    click("End here");
    at(5);
    save(grab(), "choose-a-part");
    click("Add to timeline");
    click("Back to timeline");
    settle();

    // Three sections: the ride, the other camera, the ride again.
    at(0);
    project.trimStartHere();
    at(18);
    click("Cut this section in two at the playhead");
    settle();
    at(30);
    project.trimEndHere();
    settle();
    project.moveSection(1, 2);
    settle();
    at(1);
    look(-15, 0, 85);
    click("Add keyframe");
    at(7);
    look(35, -3, 80);
    at(13);
    look(-60, 0, 95);
    project.setEntrance(1, 1, 1.0);
    at(2.5);
    click("Add a title at the playhead");
    project.setTitle(0, {{"text", "Day one: the coast road"}, {"seconds", 5.0}});
    click("Name");
    player.seek(3.5);  // it fades in; going there through the project would put the title aside
    settle();
    save(grab(), "title");
    {
        // A made-up ride through hills, with the clip twenty minutes in.
        QTemporaryDir dir;
        QFile f(dir.filePath("Coast road.gpx"));
        check(f.open(QIODevice::WriteOnly), "a ride");
        f.write("<gpx><trk><trkseg>");
        double lat = -34.19, lon = 18.43, way = 0.6;
        for (int s = 0; s < 3000; ++s) {
            way += 0.012 * std::sin(s * 0.021) + 0.009 * std::sin(s * 0.0083) + 0.0004;
            const double speed = s < 20 ? 0 : 17 + 6 * std::sin(s * 0.017) + 3 * std::sin(s * 0.05);
            lat += speed * std::cos(way) / 111195;
            lon += speed * std::sin(way) / 92000;
            f.write(QString("<trkpt lat=\"%1\" lon=\"%2\"><ele>%3</ele><time>%4</time></trkpt>").arg(lat, 0, 'f', 7).arg(lon, 0, 'f', 7)
                        .arg(120 + 70 * std::sin(s * 0.004) + 30 * std::sin(s * 0.013)).arg(QDateTime::fromSecsSinceEpoch(1790000000 + s, QTimeZone::UTC).toString(Qt::ISODate)).toUtf8());
        }
        f.write("</trkseg></trk></gpx>");
        f.close();
        session.gps.add({QUrl::fromLocalFile(f.fileName())});
        session.gps.setOffHere();
        session.gps.shift(1200);
        session.gps.set({{"dial", true}, {"miles", true}});
        at(8);
        save(grab(), "gps");
        while (!session.gps.files().isEmpty()) project.undo();
    }
    {
        // The sound of the first ride split from its picture, cut in two, and the second half shifted.
        at(12);
        rightClick("Section 1");
        click("Split the sound to its own track");
        QTest::qWaitFor([&] { return !project.musics()[0].toMap()["reading"].toBool(); }, 20000);
        project.cutMusic(0, 7);
        project.setMusic(1, {{"start", 9.0}, {"fadeIn", 1.0}});
        at(6);
        QTest::qWait(500);
        save(grab(), "split-sound");
        while (!project.musics().isEmpty()) project.undo();
        settle();
    }
    project.addMusic({QUrl::fromLocalFile(argv[3])});
    QTest::qWait(1000);
    click("Beat");
    click("Find the beat");
    QTest::qWaitFor([&] { return session.rhythm.found(); }, 60000);
    click("To the bar");
    settle();
    save(grab(), "beat");
    click("Undo");
    click("Music 1");
    project.setMusic(0, {{"beat", false}});
    QTest::qWait(1500);
    click("Back to the settings of the clip");
    at(4);

    // The whole window, with a number on each part.
    QImage whole = grab();
    {
        QPainter p(&whole);
        p.setRenderHint(QPainter::Antialiasing);
        QFont font = app.font();
        font.setPixelSize(17);
        font.setBold(true);
        p.setFont(font);
        const QList<QPointF> places{{box("Help").right() + 28, 23}, {112, box("Import").bottom() + 330}, {window->width() * 0.42, 180}, {box("Go to the start").left() - 40, box("Go to the start").center().y()},
                                    {window->width() - 30.0, box("Track").top() - 12}, {window->width() * 0.87, box("Start here").center().y()}, {window->width() * 0.62, window->height() - 60.0}};
        for (int i = 0; i < places.size(); ++i) {
            const QRectF spot(places[i] - QPointF(15, 15), QSizeF(30, 30));
            p.setPen(QPen(QColor("#121417"), 2));
            p.setBrush(QColor("#f0b35a"));
            p.drawEllipse(spot);
            p.drawText(spot, Qt::AlignCenter, QString::number(i + 1));
        }
    }
    save(whole, "window");

    // The choices that open from the timeline.
    click("Move from keyframe 1 to 2: Smooth");
    QTest::qWait(300);
    const double lower = box("Play it").top() - 330;
    save(grab({0, lower, window->width() * 0.62, window->height() - lower}), "moves");
    QTest::keyClick(window, Qt::Key_Escape);
    QTest::qWait(300);
    click("Transition from section 1 to 2");
    QTest::qWait(300);
    const QRectF play = box("Play it");
    save(grab({std::max(0.0, play.left() - 420), play.top() - 390, 900, window->height() - play.top() + 390}), "transitions");
    QTest::keyClick(window, Qt::Key_Escape);
    QTest::qWait(300);

    // The two libraries on the left, side by side.
    {
        QList<QImage> panels;
        for (const auto& [name, hint] : {std::pair{"Transitions", "Search transitions"}, {"Effects", "Search effects"}}) {
            click(name);
            QTest::qWait(1500);  // their small pictures
            QTest::mouseMove(window, {window->width() - 3, window->height() - 3});
            QQuickItem* field = nullptr;
            for (auto* i : window->findChildren<QQuickItem*>())
                if (i->isVisible() && i->property("placeholderText").toString() == hint) field = i;
            check(field, QString("the panel ") + name);
            if (!field) continue;
            const QRectF top = field->mapRectToScene({0, 0, field->width(), field->height()});
            panels << grab({0, top.top() - 42, top.right() + 8, box("Go to the start").bottom() + 8 - top.top() + 42});
        }
        if (panels.size() == 2) {
            QImage both(panels[0].width() + panels[1].width() + 16, panels[0].height(), QImage::Format_RGB32);
            both.fill(QColor("#121417"));
            QPainter p(&both);
            p.drawImage(0, 0, panels[0]);
            p.drawImage(panels[0].width() + 16, 0, panels[1]);
            p.end();
            save(both, "libraries");
        }
        click("Media base");
    }

    // A photo and another camera on tracks above the ride. The photo is a picture of the ride itself.
    {
        QTemporaryDir dir;
        const QUrl photo = QUrl::fromLocalFile(dir.filePath("Viewpoint.jpg"));
        QQuickItem* v = player.view();
        check(grab(v->mapRectToScene({0, 0, v->width(), v->height()})).save(photo.toLocalFile(), "JPG", 92), "a photo");
        project.importClips({photo});
        QTest::qWaitFor([&] { return project.mediaCount() == 3 && project.media()[2].toMap()["length"].toDouble() > 0; }, 20000);
        settle();
        const int before = project.sectionCount();
        const auto rows = project.tracks().size();
        project.dropMedia(1, 9, 9, 0, project.addTrack(int(TrackKind::Video)));
        at(20);
        project.addToTimeline(2);
        check(project.sectionCount() == before + 2, "a photo and a clip above the ride");
        const QPoint edge(window->width() / 2, int(box("Undo").top()) - 6);
        drag(edge, edge - QPoint(0, 50));  // room for all the tracks
        at(5);
        save(grab({0, box("Start here").top() - 8, double(window->width()), window->height() - box("Start here").top() + 8}), "tracks");
        drag(edge - QPoint(0, 50), edge);
        while (project.canUndo() && project.tracks().size() > rows) { project.undo(); settle(); }  // nothing is undone while a clip opens
        project.removeMedia(2);
        check(project.sectionCount() == before && project.mediaCount() == 2, "as it was");
        settle();
    }

    // What is said, some of it chosen, with a caption in the picture.
    std::string said;
    double t = 1;
    for (const char* sentence : {"Right, we are finally on the coast road.", "The sun is out and there is hardly any traffic.", "Um, I think the turning was back there.", "No, it is fine, this goes to the harbour as well.", "Look at that view!"}) {
        for (const QString& w : QString(sentence).split(' ')) {
            said += QString("%1 %2 %3\n").arg(int(t * 100)).arg(int(t * 100) + 25).arg(w).toStdString();
            t += 0.3;
        }
        t += 0.35;
    }
    project.editSettings({}, [&](const Section& s, QVariantMap& settings) { settings["words.said"] = s.clip == project.here().clip ? QString::fromStdString(said) : QString(); });
    project.setCaptions({{"show", true}});
    project.removeTitle(0);
    click("Add");
    click("Transcript and captions");
    at(5.2);
    QQuickItem* text = need("What is said");
    const auto from = session.transcript.text().indexOf("Um,"), to = session.transcript.text().indexOf("No,") - 1;
    QMetaObject::invokeMethod(text, "select", Q_ARG(int, int(from)), Q_ARG(int, int(to)));
    save(grab({window->width() * 0.3, 40, window->width() * 0.7, box("Undo").top() - 55}), "transcript");
    while (session.project.captions()["show"].toBool()) project.undo();
    click("Back to the settings of the clip");

    click("Thumbnail");
    QTest::qWaitFor([&] { return session.thumbnail.searched() == 1; }, 60000);
    session.thumbnail.setTime(3);
    session.thumbnail.turn(-0.3, 0.1);
    click("Adventure");
    session.thumbnail.setWords(0, {{"text", "THE COAST ROAD"}, {"size", 17}});
    session.thumbnail.setWords(1, {{"text", "Day one"}});
    QTest::qWait(1500);
    save(grab(), "thumbnail");
    click("Close");
    QTest::qWait(300);

    for (const auto& [at, called] : {std::pair{12.0, "Along the coast"}, {25.0, "Into the hills"}}) {
        project.goTo(at);
        QTest::qWait(500);
        project.setChapter(project.addChapter(), {{"name", called}});
    }
    session.publish.setTitle("The coast road, day one");
    session.publish.setDescription("Two days along the coast by motorbike, filmed with one 360 camera.\n\n{chapters}\n\nThe route is on my website.");
    session.publish.setTags("motorbike, coast road, 360 camera");
    session.publish.setPlaylist("Coast tour");
    session.publish.saveTemplate("Motorbike tour");
    click("Publish");
    QTest::qWait(2500);
    save(grab(), "publish");
    click("Upload…");
    QTest::qWait(500);
    click("Who can watch the video");
    click("Everyone, from a day I choose");
    QTest::qWait(500);
    const QRectF upload = box("Upload to YouTube");
    save(grab({upload.left() - 40, upload.top() - 40, 680, 470}), "upload");
    QTest::keyClick(window, Qt::Key_Escape);
    QTest::qWait(300);
    click("Close");
    QTest::qWait(300);

    click("Export");
    QTest::qWait(500);
    const QRectF name = box("Export video");
    save(grab({name.left() - 40, name.top() - 40, 600, 590}), "export");
    click("For YouTube");
    QTest::qWait(300);
    const QRectF tube = box("Export video");
    save(grab({tube.left() - 40, tube.top() - 40, 600, 420}), "youtube");
    click("Finished video");
    QTest::keyClick(window, Qt::Key_Escape);
    QTest::qWait(300);

    // A batch of photos, the first as a tiny planet.
    QList<QUrl> files;
    QString eventful;
    for (int i = 5; i < argc; ++i) {
        const QString path = QFileInfo(argv[i]).absoluteFilePath();
        if (path.endsWith(".osv", Qt::CaseInsensitive)) eventful = path;
        else files << QUrl::fromLocalFile(path);
    }
    if (!files.isEmpty()) {
        project.openAll(files);
        QTest::qWaitFor([&] { return session.photos.ready(); }, 60000);
        settle();
        click("View");
        click("Tiny planet");
        save(grab({0, 0, double(window->width()), box("Go to the start").bottom() + 10}), "photos");
    }

    // A ride where something happens, looked through for real. Set E360_TRACKER_DIR.
    if (!eventful.isEmpty()) {
        project.create("16:9", 2160, 0);
        project.openAsVideo(QUrl::fromLocalFile(eventful));
        settle();
        QTest::qWaitFor([&] { return session.highlights.ready(); }, 20000);
        session.highlights.set("each", 5);
        session.highlights.set("together", 40);
        click("Find highlights…");
        click("Find the best moments");
        QTest::qWaitFor([&] { return !session.highlights.running(); }, 300000);
        QTest::qWait(4000);  // its small pictures
        click("Highlight 2");
        QTest::qWait(2500);
        click("Pause this highlight");
        click("Add this one to the timeline");
        click("Choose highlight 1");
        const QRectF title = box("Find highlights"), foot = box("Put them on the timeline");
        save(grab({title.left() - 16, title.top() - 16, foot.right() - title.left() + 32, foot.bottom() - title.top() + 32}), "highlights");
        click("Open in its clip");
        settle();
        save(grab(), "highlights-row");
    }
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
