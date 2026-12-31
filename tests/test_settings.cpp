// The settings of the program: kept between runs, handed on to the parts they are for, and changed in the real window with a
// mouse. Saves pictures of the window in the folder E360_PICTURES names, if that is set.
#include "app/Help.h"
#include "app/Session.h"
#include "Hands.h"

#include <QDir>
#include <QGuiApplication>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>

using namespace e360;

static void picture(const QString& name) {
    const QString folder = qEnvironmentVariable("E360_PICTURES");
    if (folder.isEmpty()) return;
    QTest::mouseMove(window, {window->width() / 2, 30});
    QTest::qWait(700);
    check(window->grabWindow().save(QDir(folder).filePath(name + ".jpg"), "JPG", 88), "writes " + name);
}
static void choose(const QString& box, const QString& entry) {
    reveal(box);
    click(box);
    QTest::qWait(150);
    click(entry);
    QTest::qWait(150);
}
// Everything with words on it has to be inside the window.
static void fits(QQuickItem* in, const QString& when) {
    if (!in->isVisible()) return;
    const QRectF r = in->mapRectToScene({0, 0, in->width(), in->height()});
    if (!in->property("text").toString().isEmpty() && in->width() > 0) check(r.left() >= -0.5 && r.right() <= window->width() + 0.5, QString("\"%1\" fits, %2").arg(in->property("text").toString().left(60), when));
    for (auto* c : in->childItems()) fits(c, when);
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QGuiApplication app(argc, argv);
    if (argc < 3) return 2;
    before = qInstallMessageHandler(listen);
    app.setOrganizationName("360Editor-test");
    app.setApplicationName(QString("settings-%1").arg(app.applicationPid()));
    const auto forget = qScopeGuard([] { QSettings().clear(); });
    const QUrl clip = QUrl::fromLocalFile(QString::fromLocal8Bit(argv[1])), motion = QUrl::fromLocalFile(QString::fromLocal8Bit(argv[2]));
    QTemporaryDir dir;
    const auto in = [&](const char* name) { QDir(dir.path()).mkpath(name); return QUrl::fromLocalFile(dir.filePath(name)); };

    // On their own.
    {
        AppSettings s;
        check(!s.openLast() && s.shape() == "16:9" && s.lines() == 2160 && s.steady() && s.level() && s.playMemory() == 750 && s.graphics() == 0, "begins with the usual ones");
        s.setShape("9:16");
        s.setPlayMemory(100000);
        s.setKeepOpen(-3);
        s.setGraphics(9);
        s.setLines(7);
        check(s.shape() == "9:16" && s.playMemory() == AppSettings::kMostMemory && s.keepOpen() == 0 && s.graphics() == 0 && s.lines() == 2160, "stays within what is possible");
        check(s.folder("photos").endsWith("/360Editor") && s.wanted("videos").isEmpty(), "the usual folders");
        s.setFolder("videos", in("Films"));
        AppSettings again;
        check(again.shape() == "9:16" && again.playMemory() == AppSettings::kMostMemory && again.folder("videos") == dir.filePath("Films"), "and is kept");
        QDir(dir.path()).rmdir("Films");
        check(again.folder("videos") != dir.filePath("Films") && again.wanted("videos") == dir.filePath("Films") && again.folders()[2].toMap()["missing"].toBool(), "a folder that is gone is not used, nor forgotten");
        again.reset();
        check(AppSettings().shape() == "16:9" && AppSettings().wanted("videos").isEmpty(), "back to the usual ones");
        QSettings().setValue("app/playMemory", "a lot");
        QSettings().setValue("app/shape", 5);
        check(AppSettings().playMemory() == AppSettings::kLeastMemory && AppSettings().shape() == "16:9", "nonsense does no harm");
        QSettings().clear();
        const QVariantMap has = Machine().look();
        check(has["memory"].toDouble() > 500 && has["used"].toDouble() > 5 && has["used"].toDouble() < has["memory"].toDouble(), "knows the computer's memory");
    }

    // What the parts make of them.
    QQuickStyle::setStyle("Basic");
    qmlRegisterType<SphereView>("E360", 1, 0, "SphereView");
    Session session;
    AppSettings& settings = session.settings;
    Project& project = session.project;
    Player& player = session.player;
    Help pages;
    QQmlApplicationEngine engine;
    session.give(engine.rootContext());
    engine.rootContext()->setContextProperty("help", &pages);
    engine.rootContext()->setContextProperty("appVersion", "0.9.0");
    engine.load(QUrl("qrc:/ui/Main.qml"));
    if (engine.rootObjects().isEmpty()) return 1;
    window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    window->requestActivate();
    if (!QTest::qWaitForWindowExposed(window)) return 2;
    const auto until = [](auto&& f) { return QTest::qWaitFor(f, 20000); };
    const auto settled = [&] { return until([&] { return project.timelineReady() && player.loaded() && player.settled(); }); };

    // In the window, from the button at the top, without a clip.
    click("App settings");
    need("When 360Editor starts");
    QTest::qWait(300);
    picture("1-general");
    click("Open the project I worked on last");
    check(settings.openLast(), "a tick");
    choose("Usual export format", "ProRes 422 HQ: for editing, very large");
    check(settings.format() == 3 && session.exporter.format() == 3, "exports start with it");
    choose("Usual export quality", "Smaller file");
    check(settings.quality() == 0 && session.exporter.quality() == 0, "and with the quality");

    click("Default project settings");
    need("The finished video");
    choose("Shape of new projects", "1:1 square");
    choose("Frame size of new projects", "1080p");
    choose("Frame rate of new projects", "25 fps");
    click("Keep the horizon level");
    check(settings.shape() == "1:1" && settings.lines() == 1080 && settings.fps() == 25 && !settings.level(), "what new projects start with");
    picture("2-project");

    click("Memory and GPU");
    need("In use now");
    QTest::qWait(300);
    picture("3-memory");
    QQuickItem* slider = nullptr;
    const auto seek = [&](auto&& self, QQuickItem* i) -> void { if (!slider && i->inherits("QQuickSlider")) slider = i; for (auto* c : i->childItems()) self(self, c); };
    seek(seek, need("Memory for pictures that wait to be played"));
    check(slider, "has a slider");
    if (slider) {
        drag(slider->mapToScene({slider->width() * 0.14, slider->height() / 2}).toPoint(), slider->mapToScene({2, slider->height() / 2}).toPoint());
        check(settings.playMemory() == 250, QString("drags to the least: %1").arg(settings.playMemory()));
    }
    reveal("Video only");
    click("Video only");
    check(settings.graphics() == 1 && ClipReader::cardIsAllowed(), "video stays on the card");
    reveal("As little as possible");
    click("As little as possible");
    check(settings.graphics() == 2 && !ClipReader::cardIsAllowed(), "decodes without the card");

    click("Media storage");
    need("Finished videos");
    QTest::qWait(200);
    settings.setFolder("videos", in("Finished"));
    settings.setFolder("projects", in("Projects"));
    settings.setFolder("photos", in("Stills"));
    QTest::qWait(200);
    check(find(QDir::toNativeSeparators(dir.filePath("Finished"))) != nullptr, "shows the folder");
    picture("4-storage");
    check(session.photos.folder() == in("Stills") && session.publish.place() == in("Finished"), "for photos, and for YouTube");
    click("Use the usual folder for Finished photos");
    check(settings.wanted("photos").isEmpty() && session.photos.folder() != in("Stills"), "back to the usual one");

    click("AI and accounts");
    need("Your Claude key");
    QTest::qWait(200);
    check(find("Your ElevenLabs key") && find("Choose the key file…"), "every key in one place");
    picture("5-accounts");
    click("About");
    need("Version 0.9.0");
    QTest::qWait(300);
    check(pages.release("0.9.0").contains("Clean up the sound") && !pages.release("0.9.0").contains("Several clips on one timeline", Qt::CaseInsensitive) && !pages.release("99").isEmpty(), "what this version brings, and only that");
    picture("6-about");

    window->resize(window->minimumWidth(), window->minimumHeight());
    QTest::qWait(400);
    for (const char* page : {"General", "Default project settings", "Memory and GPU", "Media storage", "AI and accounts", "About"}) {
        click(page);
        QTest::qWait(150);
        fits(window->contentItem()->parentItem() ? window->contentItem()->parentItem() : window->contentItem(), page);
    }
    picture("small");
    click("Close");
    check(until([] { return !find("Default project settings"); }), "closes");
    window->resize(1360, 820);
    QTest::qWait(300);

    // A new project asks with those choices filled in.
    click("New project");
    need("Create project");
    QTest::qWait(300);
    click("Create project");
    check(project.shape() == "1:1" && project.lines() == 1080 && project.fps() == 25, "a new project starts with them");
    check(project.suggestedFile().toLocalFile() == dir.filePath("Projects") + "/New project.360project", "and is saved in the folder for projects: " + project.suggestedFile().toLocalFile());
    project.importClips({clip});
    check(until([&] { return player.loaded() && player.settled() && project.sectionCount() == 0; }) && !project.state().media[0].stabilize.level && project.state().media[0].stabilize.steady, "so does a clip");
    check(player.details().contains("Decoder: Software"), "decoded by the processor");

    // A clip that is only opened, and one that is added.
    project.openAll({clip});
    check(until([&] { return player.loaded() && player.settled(); }) && project.sectionCount() == 0 && project.shape() == "1:1" && !player.level() && !project.dirty(), "a clip that is only opened starts with them too, and nothing counts as changed");
    project.importClips({motion});
    check(until([&] { return project.mediaCount() == 2 && project.facts(project.state().media[1].clip).known; }) && !project.state().media[1].stabilize.level, "and one that is added");
    check(session.exporter.suggestedFile().toLocalFile().startsWith(dir.filePath("Finished") + '/'), "exports go to their folder");
    settings.setLevel(true);
    settings.setShape("16:9");
    check(!player.level() && project.shape() == "1:1", "the open project keeps its own");

    // Playing with the least and the most of everything, over a cut and back to a clip from before.
    project.addToTimeline(0);
    check(settled(), "one section");
    project.addToTimeline(1);
    check(settled() && project.sectionCount() == 2, "two sections");
    for (const auto& [memory, open] : {std::pair{AppSettings::kLeastMemory, 0}, {AppSettings::kMostMemory, AppSettings::kMostOpen}, {AppSettings::kPlayMemory, AppSettings::kKeepOpen}}) {
        settings.setPlayMemory(memory);
        settings.setKeepOpen(open);
        project.goTo(std::max(0.0, project.startOfSection(1) - 0.4));
        settled();
        project.togglePlay();
        check(until([&] { return project.sectionIndex() == 1 && project.now() > project.startOfSection(1) + 0.3; }), QString("plays over the cut with %1 MB").arg(memory));
        player.pause();
        project.goTo(0.1);
        check(settled() && project.sectionIndex() == 0, "and goes back");
    }

    // Changing what the card does while a clip is on screen shows the same moment again.
    project.goTo(0.5);
    settled();
    settings.setGraphics(AppSettings::Everything);
    check(settled() && std::abs(project.now() - 0.5) < 0.05 && player.view()->shown(), QString("stays where it was: %1").arg(project.now()));

    // The person's choice for one export is not undone by a change of something else.
    session.exporter.setFormat(1);
    settings.setOpenLast(false);
    check(session.exporter.format() == 1, "leaves this export alone");
    click("File");
    click("App settings…");
    need("General");
    QTest::qWait(300);
    click("General");
    reveal("Back to the original settings…");
    click("Back to the original settings…");
    need("Put them back");
    QTest::qWait(100);
    reveal("Put them back");
    click("Put them back");
    check(settings.shape() == "16:9" && settings.format() == 0 && settings.wanted("videos").isEmpty(), "back to the original ones");

    check(complaints.isEmpty(), "the window's own files complain:\n" + complaints.join('\n'));
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
